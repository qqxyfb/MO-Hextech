"""Synthetic regression tests for campaign_audit.py. No installation required."""

from pathlib import Path
import struct
import tempfile
import unittest

import campaign_audit as audit


class MixTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def archive(self, number, data, offset=0):
        path = self.root / f'expandmo{number}.mix'
        path.write_bytes(struct.pack('<IHIIII', 0, 1, len(data), 0x08694269, offset, len(data))
                         + data)
        return path

    def test_index_selection_and_raw_bytes(self):
        a = self.archive(97, b'[Basic]\nPlayer=old')
        b = self.archive(99, b'[Basic]\r\nPlayer=new')
        # Exercise remainder 0, 1 and 3 of the MIX filename padding rules.
        self.assertEqual(audit.mix_id('areddawn.map'), 0x08694269)
        self.assertEqual(audit.mix_id('AHAMARTIA.MAP'), 0xB1EDF14E)
        self.assertEqual(audit.mix_id('rulesmo.ini'), 0xE8DF0937)
        indexes = {p: audit.index_mix(p) for p in (b, a)}
        scene, info = audit.read_asset(indexes, audit.PILOT)
        self.assertEqual(scene['Basic']['Player'], 'new')
        self.assertEqual(info['shadowed'], [a.name])
        self.assertEqual(info['bytes'], len(b'[Basic]\r\nPlayer=new'))
        (self.root / audit.PILOT).write_bytes(b'[Basic]\nPlayer=custom')
        with self.assertRaisesRegex(ValueError, 'loose override'):
            audit.read_asset(indexes, audit.PILOT)

    def test_bad_index_and_out_of_range_entry(self):
        path = self.archive(97, b'data', offset=8)
        with self.assertRaisesRegex(ValueError, 'invalid extent'):
            audit.read_asset({path: audit.index_mix(path)}, audit.PILOT)
        path.write_bytes(path.read_bytes()[:16])
        with self.assertRaisesRegex(ValueError, 'short index'):
            audit.index_mix(path)


class EvidenceTests(unittest.TestCase):
    def setUp(self):
        self.scene = audit.parse_ini(b"""
[Basic]
Player=Main House
[Main House]
Country=Main
TechLevel=4
PlayerControl=yes
[Friend House]
Country=Friend
PlayerControl=yes
[Houses]
0=Main House
1=Friend House
[Structures]
0=Friend House,BASE,256,8,9,0,tag
[Units]
0=Main House,TANK,256,8,8,0,Guard,None
1=Friend House,TANK,256,8,7,0,Guard,None
[TeamTypes]
0=reserve
1=ally
[reserve]
House=Main
TaskForce=force
[ally]
House=Friend
TaskForce=other
[force]
0=2,SCOUT
[other]
0=4,ROCKET
[Tags]
tag=0,transfer,tx
[Triggers]
tx=Main,<none>,Takeover,1,1,1,0,0
res=Main,<none>,Arrival,1,0,0,1,0
loss=Main,<none>,Check,0,1,1,1,0
[Actions]
tx=2,14,0,0,0,0,0,0,A,106,9,BASE,0,0,0,0,3
res=3,4,1,reserve,0,0,0,0,A,7,1,reserve,0,0,0,0,A,7,1,ally,0,0,0,0,B
loss=1,53,2,tx,0,0,0,0,A
[Events]
tx=1,13,0,1
res=1,13,0,3
loss=3,61,2,0,BASE,13,0,0,81,2,1,TANK
[BASE]
TechLevel=11
""")
        self.doc = {'player': 'Main House', 'title': 'mission', 'placed': ['TANK'],
                    'teams': ['SCOUT'], 'candidates': ['CARD']}

    def inspect(self):
        return audit.inspect_map('mission', self.scene, self.doc,
                                 {'CARD': {'TargetModels': 'SCOUT'}},
                                 {'BASE': {'TechLevel': '1', 'Cost': '500'}})

    def test_no_implicit_ownership_or_production(self):
        info = self.inspect()
        self.assertEqual(info['excludeHouses'], ['Friend House'])
        self.assertEqual(info['placed']['Units'], {'TANK': 1})
        self.assertFalse(info['placed']['Structures'])
        self.assertEqual(info['teamDefinitions'], {'reserve': {'SCOUT': 2}})
        self.assertEqual(info['typeRules']['BASE'],
                         {'TechLevel': '11', 'Cost': '500', 'mapKeys': ['TechLevel']})
        tx = info['triggers']['tx']
        self.assertEqual(tx['effects'], [['moveTaggedTo', 'Main House', 'A'],
                                         ['setTech', 'BASE', '3']])
        self.assertEqual(tx['difficulties'], ['easy', 'normal'])
        self.assertEqual(tx['attached'][0]['owner'], 'Friend House')
        self.assertEqual(tx['referencedBy'], [['loss', 53]])
        self.assertEqual(info['triggers']['res']['effects'],
                         [['assemble', 'reserve', 'A'], ['reinforce', 'reserve', 'A']])
        self.assertEqual(info['typeEventEvidence']['BASE']['placements'], [['Friend House', 8, 9]])
        self.assertEqual(info['typeEventEvidence']['TANK']['triggers'], ['loss'])

    def test_wrong_player_control_and_missing_evidence(self):
        self.scene['Main House']['PlayerControl'] = 'no'
        self.assertTrue(self.inspect()['controlConflict'])
        for field, missing in [('placed', 'SCOUT'), ('teams', 'ROCKET'), ('candidates', 'MISSING')]:
            with self.subTest(field=field):
                self.doc[field].append(missing)
                with self.assertRaisesRegex(ValueError, 'missing ' + field):
                    self.inspect()
                self.doc[field].pop()
        self.scene['Basic']['Player'] = 'Friend House'
        with self.assertRaisesRegex(ValueError, 'unexpected Basic.Player'):
            self.inspect()

    def test_bad_actions_rejected(self):
        with self.assertRaisesRegex(ValueError, 'bad action count'):
            list(audit.actions('2,46,0,0,0,0,0,0,A'))

    def test_markdown_keeps_static_and_configured_cards_separate(self):
        sample = self.inspect()
        sample.update(archive='expandmo97.mix', bytes=1234, crc32='AABBCCDD')
        report = {'maps': {audit.PILOT: sample}, 'cardNames': {'CARD': '测试卡'}}
        text = '\n'.join(audit.markdown(report))
        self.assertIn('0 Main', text)
        self.assertIn('AABBCCDD', text)
        self.assertIn('测试卡', text)
        self.assertIn('未配置', text)
        self.assertNotIn('01000138', text)  # Never interpret a different A01 script.
        sample.update(bytes=427052, crc32='71EC8835', configuredCards=['CARD'])
        text = '\n'.join(audit.markdown(report))
        self.assertIn('01000138', text)
        self.assertNotIn('未配置', text)

    def test_profile_must_match_version_owner_and_ceiling(self):
        info = {'player': 'Main House', 'controlConflict': False, 'bytes': 100,
                'crc32': '1234ABCD', 'candidateCeiling': ['HX_CARD']}
        valid = {'Map': 'test', 'Controller': 'Main House', 'MapVersion': '100,1234ABCD',
                 'HX_CARD': '1,Combat,TANK'}
        for change in [{'MapVersion': '100,1234ABCE'}, {'Controller': 'Friend House'},
                       {'HX_OTHER': '1,Combat,TANK'}]:
            with self.subTest(change=change), self.assertRaises(ValueError):
                audit.check_config({'test': info}, {'HX.Campaign.Test': valid | change})
        audit.check_config({'test': info}, {'HX.Campaign.Test': valid})
        self.assertEqual(info['configuredCards'], ['HX_CARD'])

    def test_document_coverage(self):
        docs = audit.ROOT / 'docs'
        rows = audit.document_rows(*(next(docs.glob(f'{n}_*.md')).read_text('utf-8-sig')
                                     for n in (32, 34)))
        self.assertEqual(len(rows), 78)
        pilot = rows[audit.PILOT]
        self.assertEqual(len(pilot['candidates']), 23)
        self.assertIn('HX_A_IFV_03', pilot['candidates'])
        self.assertEqual(rows['AEAGLESFLY.MAP']['teams'], ['TANY'])
        self.assertEqual(len(rows['AGARDENER.MAP']['candidates']), 2)

    def test_nonpilot_inventory_is_complete_and_map_specific(self):
        profiles = audit.review_data('map', 'review.csv')
        checks = audit.review_data('id', 'card_checks.csv')
        docs = audit.ROOT / 'docs'
        rows = audit.document_rows(*(next(docs.glob(f'{n}_*.md')).read_text('utf-8-sig')
                                     for n in (32, 34)))
        self.assertEqual(profiles.keys(), rows.keys() - {audit.PILOT})
        self.assertEqual({c for name in profiles for c in rows[name]['candidates']}, checks.keys())
        self.assertEqual(sum(len(rows[name]['candidates']) for name in profiles), 226)
        self.assertEqual(len(checks), 51)
        for name, row in profiles.items():
            self.assertEqual(row['house'], rows[name]['player'])
            self.assertRegex(row['version'], r'^[1-9][0-9]*-[A-F0-9]{8}$')
            self.assertFalse(set(row['focus'].split()) & set(row['excluded'].split()))
            self.assertTrue(row['review'] and row['signals'] and row['reason'])
            self.assertFalse(row['entry'].startswith('!'))
            self.assertTrue(row['entry'] or name == 'EREALITY.MAP')
        self.assertEqual(profiles['AGARDENER.MAP']['focus'], 'GGI')
        self.assertEqual(profiles['ASIREN.MAP']['focus'], 'CLEG')
        self.assertIn('SCAV', profiles['ELIZARD.MAP']['excluded'].split())
        self.assertEqual(profiles['EREALITY.MAP']['trigger'], '01000469')
        self.assertEqual(profiles['AHYST.MAP']['condition'], 'spire')
        self.assertEqual(profiles['EDILEMMA.MAP']['condition'], 'reactors')
        self.assertEqual(profiles['EBREED.MAP']['condition'], 'recaptured')
        self.assertTrue({'ENFO', 'SHK'} <= set(profiles['FBEYOND.MAP']['focus'].split()))
        self.assertNotIn('01001026', profiles['ESING.MAP']['signals'].split())
        self.assertNotIn('01000026', profiles['SRED.MAP']['signals'].split())

    def test_story_entry_checks_survive_loss_of_the_previous_team(self):
        profiles = audit.review_data('map', 'review.csv')
        for key, signal, absent, present in (
                ('ELORD', '01000069', 'YENGINEER', 'ARTY'),
                ('SFIRE', '01000217', 'APOC', 'SDRN'),
                ('SRED', '01001029', 'AKULA', 'SCAR'),
                ('ESHIP', '01000020', 'YURI', 'SUB')):
            profile = profiles[key + '.MAP']
            self.assertEqual(profile['trigger'], signal)
            self.assertNotIn(absent, profile['entry'])
            self.assertIn(present, profile['entry'])
        self.assertEqual(profiles['FBEYOND.MAP']['trigger'], '01000097')
        self.assertEqual(profiles['AHAMARTIA.MAP']['trigger'], '01000982')

    def test_reviewed_combat_orders_are_separate_and_held_only_units_stay_excluded(self):
        profiles = audit.review_data('map', 'review.csv')
        combat = audit.review_data('map', 'combat_orders.csv')
        self.assertNotIn(audit.PILOT, combat)
        self.assertNotIn('ELORD.MAP', combat)  # The factory is acquired during the victory sequence.
        for name, row in combat.items():
            profile = profiles[name]
            models = set(row['models'].split())
            self.assertTrue(models and models <= set(profile['focus'].split()))
            self.assertFalse(models.intersection(profile['orders'].split()))
            self.assertFalse(models.intersection(profile['excluded'].split()))
        self.assertNotIn('BASS', combat['AWITHER.MAP']['models'].split())
        self.assertNotIn('AKULA', combat['SRED.MAP']['models'].split())
        self.assertIn('CMIN', combat['APANIC.MAP']['models'].split())
        self.assertIn('TELE', combat['EDIVER.MAP']['models'].split())

    def test_entry_requires_unlock_and_every_group_on_same_difficulty(self):
        self.scene['Actions']['loss'] = '3,47,0,0,0,0,0,0,A,53,2,tx,0,0,0,0,A,53,2,res,0,0,0,0,A'
        info = self.inspect()
        p = {'map': 'TEST', 'signals': 'tx res loss', 'focus': 'TANK BASE SCOUT',
             'entry': 'TANK+SCOUT', 'reason': 'test'}
        levels = audit.observations(self.scene, info, p)
        self.assertEqual(levels['normal']['transfers'], {'BASE': ['tx']})
        self.assertEqual(levels['hard']['reinforcements'], {'SCOUT': ['res']})
        self.assertNotIn('ROCKET', levels['hard']['reinforcements'])
        self.assertEqual(audit.entry_review(p, info, levels)['difficultyMask'], 4)
        p['entry'] = 'TANK+SCOUT|BASE'
        self.assertEqual(audit.entry_review(p, info, levels)['difficultyMask'], 7)
        p['entry'] = '!TANK'
        self.assertEqual(audit.entry_review(p, info, levels)['difficultyMask'], 0)
        p['entry'] = 'TANK'
        info['controlConflict'] = True
        self.assertEqual(audit.entry_review(p, info, levels)['difficultyMask'], 0)
        info['controlConflict'] = False
        p['signals'] = 'tx res'
        unconfirmed = audit.observations(self.scene, info, p)
        self.assertEqual(audit.entry_review(p, info, unconfirmed)['difficultyMask'], 0)

    def test_unreachable_and_cross_difficulty_triggers_do_not_spawn_units(self):
        p = {'map': 'TEST', 'signals': 'tx res', 'focus': 'SCOUT'}
        levels = audit.observations(self.scene, self.inspect(), p)
        self.assertNotIn('SCOUT', levels['hard']['reinforcements'])
        self.assertNotIn('res', levels['hard']['signals'])
        # The only enabler is easy/normal while the team is hard-only.
        self.scene['Actions']['tx'] = '1,53,2,res,0,0,0,0,A'
        levels = audit.observations(self.scene, self.inspect(), p)
        self.assertTrue(all('SCOUT' not in e['reinforcements'] for e in levels.values()))
        self.scene['Triggers']['tx'] = 'Main,<none>,Takeover,1,1,1,1,0'
        levels = audit.observations(self.scene, self.inspect(), p)
        self.assertEqual(levels['hard']['activationPaths']['res'], ['loss', 'tx', 'res'])
        self.assertEqual(levels['hard']['reinforcements']['SCOUT'], ['res'])
        self.scene['Actions']['loss'] = '1,47,0,0,0,0,0,0,A'
        self.scene['Actions']['res'] = '1,53,2,tx,0,0,0,0,A'
        self.assertNotIn('res', audit.script_paths(self.scene)['hard']['paths'])

    def test_intro_lock_cannot_be_inferred_from_an_end_sequence(self):
        self.scene['Actions']['tx'] = '1,46,0,0,0,0,0,0,A'
        self.assertEqual(audit.script_paths(self.scene)['easy']['openingLocks'], [])
        self.scene['Events']['loss'] = '1,8,0,0'
        self.scene['Events']['tx'] = '1,13,0,0'
        result = audit.script_paths(self.scene)
        self.assertEqual(result['easy']['openingLocks'], ['tx'])
        self.assertEqual(result['hard']['openingLocks'], [])

    def test_no_debug_or_assembly_as_arrival(self):
        self.scene['Actions']['loss'] = '1,53,2,res,0,0,0,0,A'
        self.scene['Actions']['res'] = '1,4,1,reserve,0,0,0,0,A'
        p = {'map': 'TEST', 'signals': 'tx res', 'focus': 'SCOUT'}
        evidence = audit.observations(self.scene, self.inspect(), p)
        self.assertEqual(evidence['hard']['assembled']['SCOUT'], ['res'])
        self.assertIn('SCOUT', evidence['hard']['unconfirmed'])
        self.scene['Triggers']['res'] = 'Main,<none>,[DEBUG]Arrival,1,0,0,1,0'
        with self.assertRaisesRegex(ValueError, 'debug signal'):
            audit.observations(self.scene, self.inspect(), p)

    def test_conflicting_controller_flags_require_the_exact_mission_identity(self):
        for name, (index, player, country, side, controls) in audit.CONFLICTS.items():
            info = dict(houseIndex=index, player=player, country=country, side=side,
                        playerControl=controls, controlConflict=True, triggers={'u': {'effects': [('unlock', '0', 'A')]}})
            profile = dict(map=name, focus='HARP', entry='HARP', reason='probe')
            levels = {d: dict(signals=['u'], preplaced=['HARP'], transfers={}, reinforcements={})
                      for d in audit.DIFFICULTIES}
            result = audit.entry_review(profile, info, levels)
            self.assertEqual(result['identity'], 'strict_current_player')
            self.assertEqual(result['difficultyMask'], 7)
            for field, bad in (('country', 'UnitedStates'), ('houseIndex', 0),
                               ('player', 'Other House'), ('side', 'GDI')):
                self.assertEqual(audit.entry_review(profile, info | {field: bad}, levels)['difficultyMask'], 0)

    def test_story_roles_are_not_runtime_unit_evidence(self):
        profile = audit.review_data('map', 'review.csv')['EREALITY.MAP']
        roles = set(profile['excluded'].split())
        self.assertTrue({'LIBRA', 'LIBRA5', 'ASSN', 'MDUMMY2', 'TALENT01', 'E1'} <= roles)
        info = self.inspect()
        info['side'] = 'ThirdSide'
        rules = {'InfantryTypes': {'0': 'JUMPJET'}, 'VehicleTypes': {},
                 'JUMPJET': {'Primary': '20mm'}, '20mm': {'Damage': '40', 'Warhead': 'AA'},
                 'AA': {'Verses': '100%,100%,100%,40%'}}
        levels = {d: dict(signals=[], preplaced=[], transfers={}, reinforcements={}) for d in audit.DIFFICULTIES}
        for key, kind in [('HX_U_UNI_06', 'anyInfantry'), ('HX_U_UNI_01', 'anyShooter')]:
            card = {'Pool': 'Universal', 'Rarity': 'Common', 'Effect': 'AntiInfantryAmmo'}
            spec = audit.review_data('id', 'card_checks.csv')[key]
            out = audit.candidate_review(key, card, spec, profile, info, self.scene, rules, levels)
            self.assertEqual(out['kind'], kind)
            self.assertEqual(out['blocked'], [])
            self.assertTrue(all(not d['modelEvidence'] for d in out['byDifficulty'].values()))
            self.assertFalse(set(out['models']) & roles)

    def test_spire_requires_the_complete_tagged_perimeter(self):
        scene = {'Structures': {'0': 'PsiCorps House,CARADI,256,142,97,0,tag'},
                 'Tags': {'tag': '0,Capture,01000083', '01000133': '0,Cross,01000132'},
                 'Events': {'01000132': '2,13,0,90,59,0,1'},
                 'CellTags': {str(y * 1000 + x): '01000133' for x in range(140, 146)
                              for y in range(95, 101) if x in (140, 145) or y in (95, 100)}}
        self.assertEqual(audit.native_evidence('AHYST.MAP', scene, {})['bounds'], [140, 95, 145, 100])
        scene['CellTags'].pop('95140')
        with self.assertRaisesRegex(ValueError, 'spire'):
            audit.native_evidence('AHYST.MAP', scene, {})

    def test_reactors_must_be_the_original_five(self):
        sites = ((148, 263), (149, 203), (175, 81), (217, 158), (222, 158))
        scene = {'Structures': {i: f'USSR House,NANRCT,256,{x},{y},0,tag'
                                for i, (x, y) in enumerate(sites)},
                 'Tags': {'tag': '0,reactor,01000087'}, 'Events': {'01000085': '1,61,2,0,NANRCT'},
                 'Actions': {'01000146': '1,53,2,01000158,0,0,0,0,A'}}
        self.assertEqual(audit.native_evidence('EDILEMMA.MAP', scene, {})['reactors'], list(sites))
        scene['Structures'][0] = 'USSR House,NANRCT,256,147,263,0,tag'
        with self.assertRaisesRegex(ValueError, 'two-stage evidence'):
            audit.native_evidence('EDILEMMA.MAP', scene, {})

    def test_recap_requires_the_mapped_yard_and_real_objective(self):
        scene = {'Structures': {'0': 'PsiCorps2 House,YACNST,256,65,66,0,tag'},
                 'Tags': {'tag': '0,Base,01000139'}, 'Countries': {'6': 'PsiCorps'},
                 'Events': {'01000159': '1,36,0,7'}, 'Actions': {'01000139': '1,56,0,7,0,0,0,0,A'}}
        self.assertEqual(audit.native_evidence('EBREED.MAP', scene, {})['localVariable'], 7)
        scene['Actions']['01000139'] = '1,56,0,6,0,0,0,0,A'
        with self.assertRaisesRegex(ValueError, 'recapture'):
            audit.native_evidence('EBREED.MAP', scene, {})

    def test_prototype_deletion_team_is_not_a_normal_reinforcement(self):
        scene = {'Units': {'32': 'ScorpionCell House,SCAV,256,181,123,128,Guard,tag'},
                 'Tags': {'tag': '0,Tunnel,01000203'},
                 'Events': {'01000057': '2,13,0,31,61,2,0,SCAV'},
                 'Actions': {'01000203': '1,4,1,01000206,0,0,0,0,A'},
                 '01000206': {'Script': 'delete'}, 'delete': {'0': '37,0'},
                 'SCAV': {'Primary': 'none', 'Secondary': 'none', 'TechLevel': '11'}}
        profile = {'excluded': 'SCAV'}
        self.assertEqual(audit.native_evidence('ELIZARD.MAP', scene, profile)['prototype'], [181, 123])
        scene['Actions']['01000203'] = '1,7,1,01000206,0,0,0,0,A'
        with self.assertRaisesRegex(ValueError, 'prototype'):
            audit.native_evidence('ELIZARD.MAP', scene, profile)

    def test_transferred_partner_has_no_static_presence(self):
        profile = audit.review_data('map', 'review.csv')['SOPEN.MAP']
        self.assertNotIn('CHITZ', profile['focus'].split())
        levels = {d: dict(preplaced=['VOLKOV'], transfers={}, reinforcements={})
                  for d in audit.DIFFICULTIES}
        info = dict(country='USSR', side='Nod', controlConflict=False)
        card = {'Pool': 'SubFaction:USSR', 'Rarity': 'Common', 'TargetModels': 'VOLKOV'}
        spec = {'kind': 'pair', 'check': 'test'}
        rules = {'InfantryTypes': {'0': 'VOLKOV', '1': 'CHITZ'}, 'VehicleTypes': {}}
        out = audit.candidate_review('HX_USR_VOLK_01', card, spec, profile, info, {}, rules, levels)
        self.assertEqual(out['runtimePartners'], ['CHITZ'])
        self.assertFalse(out['blocked'])
        self.assertTrue(all(not d['partnerEvidence'] for d in out['byDifficulty'].values()))

    def test_script_window_requires_one_known_enabler_and_a_live_difficulty(self):
        self.scene['Actions']['loss'] = '2,47,0,0,0,0,0,0,A,53,2,tx,0,0,0,0,A'
        info = self.inspect()
        p = {'map': 'TEST', 'signals': 'tx loss', 'focus': 'TANK BASE',
             'entry': 'TANK', 'condition': 'trigger', 'trigger': 'tx', 'reason': 'test'}
        levels = audit.observations(self.scene, info, p)
        self.assertEqual(audit.entry_review(p, info, levels)['difficultyMask'], 3)
        info['triggers']['tx']['disabledAtStart'] = False
        with self.assertRaisesRegex(ValueError, 'ambiguous'):
            audit.entry_review(p, info, levels)
        info['triggers']['tx']['disabledAtStart'] = True
        info['triggers']['tx']['referencedBy'].append(['res', 53])
        with self.assertRaisesRegex(ValueError, 'ambiguous'):
            audit.entry_review(p, info, levels)

    def test_paid_and_mining_signals_need_their_own_evidence(self):
        self.scene['Actions']['loss'] = '1,47,0,0,0,0,0,0,A'
        info = self.inspect()
        p = {'map': 'TEST', 'signals': 'loss', 'focus': 'TANK', 'orders': '',
             'entry': 'TANK', 'condition': 'order', 'reason': 'test'}
        levels = audit.observations(self.scene, info, p)
        with self.assertRaisesRegex(ValueError, 'no paid order'):
            audit.entry_review(p, info, levels)
        self.assertEqual(audit.entry_review(p | {'orders': 'SCOUT'}, info, levels)['condition'], 'order')
        p['condition'] = 'mining'
        with self.assertRaisesRegex(ValueError, 'mining chain absent'):
            audit.entry_review(p, info, levels)

    def test_forms_only_follow_whitelisted_native_links_and_map_overrides(self):
        p = {'focus': 'MARA CMIN DEVO AERO SHADOW TRIKE TANK', 'excluded': 'TRIKE2'}
        rules = {'TANK': {'Convert.Deploy': 'OTHER'}}
        for model, key, alternate in audit.FORM_LINKS:
            rules[model] = {key: alternate}
            rules[alternate] = {key: model}
        scene = {'MARA': {'WaterImage': 'OTHER'}, 'DEVO': {'IsSimpleDeployer': 'no'},
                 'SHADOWF': {'Convert.Deploy': 'OTHER'}}
        self.assertEqual(audit.form_links(scene, rules, p),
                         {'CMIN': ['CMON'], 'AERO': ['AERO2']})
        self.assertNotIn('TRIKE', audit.form_links({}, rules, p))
        self.assertEqual(audit.form_links({}, rules, p)['MARA'], ['MARAW'])

    def test_whole_house_transfer_is_conditional_and_does_not_change_preplacement(self):
        self.scene['Triggers']['tx'] = 'Friend,<none>,Switch,1,1,0,0,0'
        self.scene['Actions']['tx'] = '1,36,0,0,0,0,0,0,A'
        p = {'map': 'TEST', 'signals': 'tx', 'focus': 'BASE'}
        info = self.inspect()
        evidence = audit.observations(self.scene, info, p)
        self.assertEqual(evidence['easy']['wholeHouseTransfers']['tx'],
                         {'from': 'Friend House', 'initial': {'BASE': 1}})
        self.assertNotIn('BASE', evidence['easy']['preplaced'])
        self.assertNotIn('BASE', evidence['normal']['transfers'])
        self.assertFalse(info['placed']['Structures'])

    def test_noncombat_weapons_do_not_justify_ammo(self):
        rules = {'TEAM': {'Primary': 'Shot', 'Secondary': 'Paint'},
                 'Shot': {'Damage': '40', 'Warhead': 'hit', 'Projectile': 'ground'},
                 'hit': {'Verses': '100%,50%,75%,0%,0%,0%'}, 'ground': {'AG': 'yes'},
                 'Paint': {'Damage': '1', 'Warhead': 'hit', 'Projectile': 'ground'}}
        self.assertEqual(audit.weapons({}, rules, 'TEAM', versus='AntiInfantryAmmo'), ['Shot'])
        self.assertEqual(audit.weapons({}, rules, 'TEAM', versus='AntiArmorAmmo'), [])
        for override in ({'ground': {'AG': 'no'}}, {'hit': {'MindControl': 'yes'}},
                         {'hit': {'Temporal': 'yes'}}, {'Shot': {'FireInTransport': 'no'}}):
            self.assertEqual(audit.weapons(override, rules, 'TEAM', on_board=True), [])

    def test_paired_units_and_protected_models_are_fail_closed(self):
        p = {'map': 'TEST', 'signals': 'tx res', 'focus': 'SCOUT TANK',
             'orders': '', 'excluded': 'BASE'}
        info = self.inspect()
        info['side'] = 'GDI'
        evidence = audit.observations(self.scene, info, p)
        rules = {'InfantryTypes': {'0': 'SCOUT'}, 'VehicleTypes': {'0': 'TANK'},
                 'TANK': {'SizeLimit': '1'}, 'SCOUT': {'IFVMode': '2'}}
        for mode, target, reason in [('pair', 'SCOUT', '未发现同主配对'),
                                     ('crew', 'TANK', '未确认同主武装乘员'),
                                     ('unit', 'BASE', '命中剧情保护型号 BASE')]:
            spec = {'kind': mode, 'check': 'test'}
            card = {'Pool': 'Universal', 'Rarity': 'Common', 'TargetModels': target}
            out = audit.candidate_review('CARD', card, spec, p, info, self.scene, rules, evidence)
            self.assertIn(reason, out['blocked'])

    def test_combat_orders_require_matching_factory_and_tech_on_each_difficulty(self):
        info = self.inspect()
        rules = {'General': {}, 'InfantryTypes': {}, 'VehicleTypes': {'0': 'TANK'},
                 'BuildingTypes': {'0': 'GAWEAP'}, 'GenericPrerequisites': {},
                 'GAWEAP': {'Factory': 'UnitType', 'Prerequisite': 'GACNST', 'TechLevel': '3'},
                 'AMCV': {'DeploysInto': 'GACNST'},
                 'TANK': {'TechLevel': '2', 'Cost': '250', 'Owner': 'Main', 'Prerequisite': 'GAWEAP'}}
        profile = {'map': 'TEST', 'focus': 'TANK', 'orders': ''}
        review = {'entry': {'condition': 'owned'},
                  'candidates': {'C': {'models': ['TANK'], 'partners': [], 'kind': 'unit', 'blocked': []}},
                  'byDifficulty': {d: {'facilities': {'GAWEAP': ['placed']}, 'signals': []}
                                   for d in audit.DIFFICULTIES}}
        def check():
            return audit.combat_order_evidence(self.scene, rules, profile, info, review, ['TANK'])
        self.assertIn('TANK', check())
        hard = review['byDifficulty']['hard']
        hard['facilities'] = {'GAPILE': ['placed']}
        with self.assertRaisesRegex(ValueError, 'no factory evidence.*hard'):
            check()
        hard['facilities'] = {'AMCV': ['tx']}
        self.assertIn('TANK', check())
        self.scene['TANK'] = {'Hero': 'yes'}
        with self.assertRaisesRegex(ValueError, 'non-story'):
            check()
        self.scene['TANK'] = {'TechLevel': '11'}
        info['triggers']['tx']['effects'].append(['setTech', 'TANK', '2'])
        for d in ('easy', 'normal'):
            review['byDifficulty'][d]['signals'] = ['tx']
        with self.assertRaisesRegex(ValueError, 'restricted on hard'):
            check()
        hard['signals'] = ['tx']
        self.assertIn('TANK', check())
        profile['orders'] = 'TANK'
        with self.assertRaisesRegex(ValueError, 'scope'):
            check()

    def test_order_needs_paid_rule_and_real_factory_category(self):
        rules = {'General': {}, 'InfantryTypes': {}, 'VehicleTypes': {'0': 'TANK'},
                 'BuildingTypes': {'0': 'BASE'}, 'GenericPrerequisites': {'LINE': 'BASE'},
                 'BASE': {'Factory': 'UnitType'},
                 'TANK': {'TechLevel': '3', 'Cost': '250', 'Owner': 'Main', 'Prerequisite': 'LINE'}}
        info = self.inspect()
        line = audit.order_evidence({}, rules, info, ['TANK'])['TANK']
        self.assertEqual(line['factoryExamples'], ['BASE'])
        self.assertEqual(line['initialRestrictions'], [])
        for fields, reason in [({'Owner': 'Friend'}, 'Owner'), ({'TechLevel': '11'}, 'TechLevel'),
                               ({'ForbiddenHouses': 'Main'}, 'ForbiddenHouses'),
                               ({'RequiredHouses': 'Friend'}, 'RequiredHouses'),
                               ({'Cost': '0'}, 'no paid order')]:
            restricted = audit.order_evidence({'TANK': fields}, rules, info, ['TANK'])['TANK']
            self.assertIn(reason, restricted['initialRestrictions'])


if __name__ == '__main__':
    unittest.main()
