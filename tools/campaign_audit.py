"""Read-only MO 3.3.6 campaign evidence. Never enables a card or edits the game.

python tools/campaign_audit.py "path/to/Mental Omega" --json ../maps.json --markdown ../maps.md
Python 3.9+. The optional report contains map facts, not extracted game files.
"""

import argparse
import csv
from collections import Counter, defaultdict, deque
import json
from pathlib import Path
import re
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
PILOT = 'AREDDAWN.MAP'
# Production checks from docs/34 §3–4 also cover types not named by TargetModels.
PILOT_TYPES = ('E1 GGI ADOG ENGINEER AMEDIC AHMV ETNK ETNK2 FV CMIN ABRM AERO AERO2 CARRIER '
               'GACNST GAPILE GAWEAP GAPOWR GADEPO GAREFN GAPILL NASAM GAWALL GAGUN GAGATE_C GAGATE_D').split()
KINDS = {'Infantry': 8, 'Units': 7, 'Aircraft': 7, 'Structures': 6}  # attached tag column
# Map Editor/fadata.ini [ActionsRA2]. Action 4 only groups existing units.
TEAM_ACTIONS = {4: 'assemble', 7: 'reinforce', 80: 'reinforceAt', 107: 'chronoReinforce'}
HOUSE_ACTIONS = {1: 'winner', 2: 'loser', 14: 'moveTaggedTo', 36: 'moveAllTo',
                 123: 'controlBuildingsOf', 124: 'releaseBuildings', 146: 'extraPower'}
OTHER_ACTIONS = {46: 'lock', 47: 'unlock', 106: 'setTech', 125: 'spawnBuilding'}
RULE_KEYS = {'TechLevel', 'Owner', 'RequiredHouses', 'ForbiddenHouses', 'Factory',
             'Cost', 'BuildLimit', 'Power', 'Powered', 'Strength', 'NegativePrerequisite'}


def check(ok, message):
    if not ok:
        raise ValueError(message)


def parse_ini(data):
    # Read relevant sections without interpreting % or rejecting FA2's repeated keys.
    sections = {}
    section = {}
    for line in data.decode('utf-8-sig', errors='replace').splitlines():
        line = line.partition(';')[0].strip()
        if line.startswith('[') and line.endswith(']'):
            section = sections.setdefault(line[1:-1], {})
        elif '=' in line:
            key, value = line.split('=', 1)
            section[key.strip()] = value.strip()
    return sections


def mix_id(name):
    data = name.upper().encode('ascii')
    tail = len(data) % 4
    if tail:
        data += bytes([tail]) + data[-tail:][:1] * (3 - tail)
    return zlib.crc32(data)


def index_mix(path):
    # MO expandmo96..99 use the 10-byte plain index. The declared aggregate size
    # and some unrelated entries are not reliable. Bound each requested read.
    with path.open('rb') as f:
        header = f.read(10)
        check(len(header) == 10, f'{path}: short header')
        flags, count, _ = struct.unpack('<IHI', header)
        check(flags == 0 and count, f'{path}: unsupported MIX index')
        table = f.read(12 * count)
        check(len(table) == 12 * count, f'{path}: short index')
        base = f.tell()
    index = {key: (base + offset, length)
             for key, offset, length in struct.iter_unpack('<III', table)}
    check(len(index) == count, f'{path}: duplicate entry IDs')
    return index


def read_asset(indexes, name):
    check(re.fullmatch(r'[A-Za-z0-9_-]+\.(?:MAP|ini)', name), f'bad asset name {name}')
    key = mix_id(name)
    sources = [path for path, index in indexes.items() if key in index]
    check(sources, f'{name}: missing from MIX files')
    path = max(sources)
    check(not (path.parent / name).exists(), f'{name}: loose override in game directory')
    offset, length = indexes[path][key]
    check(0 < length <= 16 * 1024**2 and offset + length <= path.stat().st_size,
          f'{path.name}/{name}: invalid extent')
    with path.open('rb') as f:
        f.seek(offset)
        data = f.read(length)
    check(len(data) == length, f'{path.name}/{name}: truncated')
    return parse_ini(data), {
        'archive': path.name, 'shadowed': sorted(p.name for p in sources if p != path),
        'bytes': length, 'crc32': f'{zlib.crc32(data):08X}',
    }


def document_rows(doc32, doc34):
    rows = {}
    for block in re.split(r'(?m)^### ', doc32)[1:]:
        title, _, body = block.partition('\n')
        match = re.search(r'`([A-Z0-9_-]+\.MAP)`', title)
        if not match:
            continue
        name = match[1]
        facts = re.search(r'(?m)^- \*\*地图\*\*.*$', body)
        options = re.search(r'(?m)^- \*\*候选\*\*.*$', body)
        check(name not in rows and facts and options, f'{name}: check docs/32 fields')
        player = re.search(r'主控\s*`([^`]+)`', facts[0])
        check(player, f'{name}: missing player in docs/32')
        row = {'title': title.split('·')[0].strip(), 'player': player[1] + ' House'}
        stage = re.search(r'(?m)^- \*\*发牌\*\*\s*([^。\n]+)', body)
        if name != PILOT:
            check(stage, f'{name}: missing review stage in docs/32')
            row['stage'] = stage[1]
        for label, key in [('预置', 'placed'), ('编队', 'teams')]:
            m = re.search(label + r'\s*`([^`]+)`', facts[0])
            row[key] = m[1].split('、') if m else []
        row['candidates'] = re.findall(r'`(HX_[A-Z0-9_]+)`', options[0])
        if name == PILOT:
            row['candidates'] = re.findall(
                r'(?m)^\|\s*(?:开局|兵营|基地|增援)\s*\|\s*`(HX_[A-Z0-9_]+)`', doc34)
            check(len(row['candidates']) == 23, 'check docs/34 pilot candidate table')
        check(row['candidates'] and len(set(row['candidates'])) == len(row['candidates']),
              f'{name}: empty or duplicate candidates')
        rows[name] = row
    return rows


def watched_models(raw):
    # EventsRA2 60/61/81/82/86 name a type, not a specific instance. Never
    # treat every instance as a protected objective based on this alone.
    fields = raw.split(',')
    pos = 1
    for _ in range(int(fields[0])):
        check(pos + 2 < len(fields), f'truncated event: {raw[:60]}')
        code, kind = fields[pos:pos + 2]
        if kind == '2':
            check(pos + 3 < len(fields), f'missing event type: {raw[:60]}')
            if code in ('60', '61', '81', '82', '86'):
                yield fields[pos + 3]
            pos += 4
        else:
            pos += 3


def objects(scene, player):
    placed = {section: Counter() for section in KINDS}
    tagged = defaultdict(list)
    watched = defaultdict(list)
    for key, raw in scene['Events'].items():
        for model in set(watched_models(raw)):
            watched[model].append(key)
    instances = defaultdict(list)
    for section, column in KINDS.items():
        for key, raw in scene.get(section, {}).items():
            parts = raw.split(',')
            check(len(parts) > column, f'{section}/{key}: missing tag field')
            owner, model, _, x, y = parts[:5]
            if owner == player:
                placed[section][model] += 1
            if model in watched:
                instances[model].append([owner, int(x), int(y)])
            tag = scene.get('Tags', {}).get(parts[column])
            if tag:
                trigger = tag.rsplit(',', 1)[-1]
                tagged[trigger].append({'owner': owner, 'model': model, 'xy': [int(x), int(y)]})
    monitors = {model: {'triggers': watched[model], 'placements': instances[model]}
                for model in sorted(watched)}
    return placed, tagged, monitors


def teams_for(scene, country):
    teams = {}
    for key in scene.get('TeamTypes', {}).values():
        team = scene[key]
        if team['House'] != country:
            continue
        units = Counter()
        for slot, raw in scene[team['TaskForce']].items():
            if slot.isdigit():
                count, model = raw.split(',', 1)
                units[model] += int(count)
        teams[key] = dict(units)
    return teams


def actions(raw):
    parts = raw.split(',')
    check(8 * int(parts[0]) + 1 == len(parts), f'bad action count: {raw[:60]}')
    for i in range(1, len(parts), 8):
        yield int(parts[i]), parts[i + 2], parts[i + 7]


def trigger_evidence(scene, teams, tagged, keep=()):
    """Keep difficulty flags, conditions and references, without assuming actions fired."""
    result = {}
    references = defaultdict(list)
    for key, row in scene['Triggers'].items():
        country, link, label, disabled, easy, normal, hard, _ = row.split(',')
        effects = []
        for code, value, extra in actions(scene['Actions'][key]):
            if code in (22, 53, 54, 12):
                references[value].append([key, code])
            elif code in TEAM_ACTIONS and value in teams:
                effects.append([TEAM_ACTIONS[code], value, extra])
            elif code in HOUSE_ACTIONS:
                effects.append([HOUSE_ACTIONS[code], scene['Houses'].get(value, value), extra])
            elif code in OTHER_ACTIONS:
                effects.append([OTHER_ACTIONS[code], value, extra])
        if not (effects or key in tagged or key in keep or any(watched_models(scene['Events'][key]))):
            continue
        masks = zip(('easy', 'normal', 'hard'), (easy, normal, hard))
        result[key] = {
            'country': country, 'label': label, 'disabledAtStart': disabled == '1',
            'difficulties': [name for name, flag in masks if flag == '1'],
            'events': scene['Events'][key], 'effects': effects,
        }
        if key in tagged:
            result[key]['attached'] = tagged[key]
        if link != '<none>':
            result[key]['linked'] = link
    for key, info in result.items():
        if key in references:
            info['referencedBy'] = references[key]
    return result


def model_rules(scene, rules, models):
    # This describes static overrides only. No inferred buildability, even if
    # TechLevel and Prerequisite appear to match the initial placement.
    result = {}
    for model in sorted(models):
        base, override = rules.get(model, {}), scene.get(model, {})
        info = {k: v for k, v in (base | override).items()
                if k in RULE_KEYS or k.startswith('Prerequisite')}
        if info:
            info['mapKeys'] = sorted(info.keys() & override.keys())
            result[model] = info
    return result


def inspect_map(name, scene, doc, cards, rules, keep=()):
    player = scene['Basic']['Player']
    check(player == doc['player'] and player in scene['Houses'].values(),
          f'{name}: unexpected Basic.Player {player}')
    country = scene[player]['Country']
    controllers = [house for house in scene['Houses'].values()
                   if scene[house].get('PlayerControl', '').lower() in ('yes', 'true', '1')]
    placed, tagged, monitors = objects(scene, player)
    teams = teams_for(scene, country)
    placed_types = {model for section in placed.values() for model in section}
    team_types = {model for members in teams.values() for model in members}
    for key, actual in (('placed', placed_types), ('teams', team_types),
                        ('candidates', cards.keys())):
        missing = set(doc[key]) - actual
        check(not missing, f'{name}: missing {key} {sorted(missing)}')
    triggers = trigger_evidence(scene, teams, tagged, keep)
    targets = {t for card in doc['candidates']
               for t in cards[card].get('TargetModels', '').split(',') if t}
    models = targets | placed_types | team_types
    models.update(value for trigger in triggers.values() for op, value, _ in trigger['effects']
                  if op in ('setTech', 'spawnBuilding'))
    if name == PILOT:
        models.update(PILOT_TYPES)
    return {
        'title': doc['title'], 'player': player, 'country': country,
        'houseIndex': next(int(k) for k, v in scene['Houses'].items() if v == player),
        'side': scene.get(country, {}).get('Side', rules.get(country, {}).get('Side')),
        'techLevel': scene[player].get('TechLevel'),
        'playerControl': controllers, 'controlConflict': player not in controllers,
        'excludeHouses': [h for h in scene['Houses'].values() if h != player],
        'placed': placed, 'teamDefinitions': teams, 'triggers': triggers,
        'typeEventEvidence': monitors,
        'candidateCeiling': doc['candidates'], 'typeRules': model_rules(scene, rules, models),
    }


def check_config(maps, cards):
    """Check declared profiles against the installation. Inclusion is not runtime approval."""
    for section, profile in cards.items():
        if not section.startswith('HX.Campaign.'):
            continue
        name = profile['Map']
        check(name in maps, f'{section}: unknown map {name}')
        info = maps[name]
        check('profile' not in info, f'{name}: duplicate campaign profile')
        check(profile['MapVersion'].upper() == f"{info['bytes']},{info['crc32']}",
              f'{name}: profile/map version mismatch')
        check(profile['Controller'] == info['player'] and not info['controlConflict'],
              f'{name}: ambiguous controller')
        configured = [key for key in profile if key.startswith('HX_')]
        check(configured and set(configured) <= set(info['candidateCeiling']),
              f'{name}: check configured cards against the candidate ceiling')
        info['profile'] = section
        info['configuredCards'] = configured


# Review data never enters the runtime INI. Signals are paths to observe, not
# proven entry points. In particular, action 4 and TeamTypes do not spawn units.
DIFFICULTIES = ('easy', 'normal', 'hard')
KINDS_OF_CHECK = {'order', 'ammunition', 'pair', 'crew', 'infantry', 'vehicle', 'unit', 'miner', 'income'}
SIDES = {'GDI': 'Allied', 'Nod': 'Soviet', 'ThirdSide': 'Epsilon', 'FourthSide': 'Foehn'}
# Basic.Player, not PlayerControl, identifies the requested House on these
# two maps. The native runtime must still confirm the unique human instance.
CONFLICTS = {
    'EHUEHUE.MAP': (8, 'Headquaters House', 'Headquaters', 'ThirdSide', ['UnitedStates House']),
    'EBREED.MAP': (3, 'PsiCorps House', 'PsiCorps', 'ThirdSide', []),
}


def strict_identity(profile, info):
    expected = CONFLICTS.get(profile['map'])
    return bool(expected and (info['houseIndex'], info['player'], info['country'], info['side'],
                              info['playerControl']) == expected)


def review_data(key, file):
    with (ROOT / 'config/campaign' / file).open(encoding='utf-8-sig', newline='') as f:
        rows = list(csv.DictReader(f))
    indexed = {row[key]: row for row in rows}
    check(len(indexed) == len(rows) and all(None not in r and None not in r.values() for r in rows),
          f'{file}: duplicate key or invalid columns')
    return indexed


def script_paths(scene):
    """Trace difficulty-specific trigger activation, not completion of events.

    A disabled trigger needs an upstream enable (53) or a forced call (22).
    Trigger labels and shared team definitions do not make it reachable. The
    START 5 caption in ASTORM describes a possible editor change to debug mode;
    in the shipped map this is a normal link in the opening camera sequence.
    """
    rows = {}
    for key, raw in scene['Triggers'].items():
        _, _, label, disabled, easy, normal, hard, _ = raw.split(',')
        if 'debug' in label.lower() and not (key == '01000148' and label.startswith('[START]5/SKIP->DEBUG')):
            continue
        rows[key] = (disabled == '0', (easy, normal, hard), list(actions(scene['Actions'][key])))
    result = {}
    for column, level in enumerate(DIFFICULTIES):
        allowed = {k for k, (_, flags, _) in rows.items() if flags[column] == '1'}
        roots = [k for k, (initial, _, _) in rows.items() if initial and k in allowed]
        paths = {k: [k] for k in roots}
        pending = deque(roots)
        while pending:
            source = pending.popleft()
            for code, target, _ in rows[source][2]:
                if code in (22, 53) and target in allowed and target not in paths:
                    paths[target] = paths[source] + [target]
                    pending.append(target)
        # An end-of-mission lock must never be mistaken for an intro lock.
        # AWITHER, SRAVEN and SAWAKE start the lock through one extra action.
        immediate = {'1,8,0,0', '1,13,0,0'}
        starts = immediate | {'1,13,0,1', '1,13,0,2'}
        locks = [k for k, path in paths.items()
                 if len(path) <= 2 and scene['Events'][path[0]] in starts
                 and (len(path) == 1 or scene['Events'][k] in immediate)
                 and any(code == 46 for code, _, _ in rows[k][2])]
        result[level] = {'paths': paths, 'openingLocks': sorted(locks)}
    return result


# Witnesses that a paid line could exist. Never grant a purchase from any
# of these alone. A captured, powered, working producer still has to pass the
# engine's own side, build limit, tech level, and prerequisite checks.
FACILITIES = set('GAPILE GAWEAP GAYARD NAHAND NAWEAP NAYARD YABRCK YAWEAP YAYARD '
                 'GACNST NACNST YACNST AMCV SMCV PCV'.split())


def observations(scene, info, profile):
    """Partition authored signals and full player acquisition evidence by difficulty."""
    signals = profile['signals'].split()
    focus = set(profile['focus'].split())
    for key in signals:
        check(key in scene['Triggers'] and 'debug' not in scene['Triggers'][key].lower(),
              f'{profile["map"]}: unknown or debug signal {key}')
    placed = {model for group in info['placed'].values() for model in group}
    # Action 36 transfers a whole House. A player TeamType may subsequently
    # regroup these units (action 4), even if it never spawned any itself.
    by_country = defaultdict(list)
    for house in scene['Houses'].values():
        by_country[scene[house]['Country']].append(house)
    initial = defaultdict(Counter)
    for section in KINDS:
        for row in scene.get(section, {}).values():
            owner, model = row.split(',')[:2]
            initial[owner][model] += 1
    result = {}
    routes = script_paths(scene)
    for diff in DIFFICULTIES:
        paths = routes[diff]['paths']
        stage = [key for key in signals if key in paths]
        evidence = defaultdict(lambda: defaultdict(list))
        bulk = {}
        for key, trigger in info['triggers'].items():
            if key not in paths:
                continue
            for op, value, _ in trigger['effects']:
                if op in TEAM_ACTIONS.values():
                    kind = 'assembled' if op == 'assemble' else 'reinforcements'
                    for model in info['teamDefinitions'][value]:
                        evidence[kind][model].append(key)
                elif op == 'moveTaggedTo' and value == info['player']:
                    for obj in trigger.get('attached', []):
                        evidence['transfers'][obj['model']].append(key)
                elif op == 'moveAllTo' and value == info['player']:
                    houses = by_country[trigger['country']]
                    if len(houses) != 1 or houses[0] == value:
                        continue
                    source = houses[0]
                    counts = {m: n for m, n in initial[source].items() if m in focus or m in FACILITIES}
                    if counts:
                        bulk[key] = {'from': source, 'initial': counts}
                    for model in counts:
                        evidence['transfers'][model].append(key)
                elif op == 'spawnBuilding' and trigger['country'] == info['country']:
                    evidence['scriptedBuildings'][value].append(key)
        # Reachability is a necessary condition, not evidence that an event
        # has fired or that passengers have disembarked on this playthrough.
        known = placed | set(evidence['reinforcements']) | set(evidence['transfers'])
        locks = routes[diff]['openingLocks']
        facilities = {model: ['placed'] for model in sorted(placed & FACILITIES)}
        for kind in ('reinforcements', 'transfers', 'scriptedBuildings'):
            for model, keys in evidence[kind].items():
                if model in FACILITIES:
                    # ELORD's only barracks is transferred after the player
                    # completes the final objective. It cannot qualify a hand.
                    usable = [k for k in keys if not re.match(
                        r'(?i)^\[(?:win|lose|ending)\]', info['triggers'][k]['label'])]
                    if usable:
                        facilities.setdefault(model, []).extend(sorted(set(usable)))
        result[diff] = {
            'facilities': facilities,
            'signals': stage, 'openingLocks': locks,
            'activationPaths': {key: paths[key] for key in dict.fromkeys(locks + stage)},
            'wholeHouseTransfers': bulk,
            'preplaced': sorted(focus & placed),
            'unconfirmed': sorted(focus - known),
            **{k: {model: sorted(set(keys)) for model, keys in groups.items()}
               for k, groups in evidence.items()},
        }
    return result


def weapons(scene, rules, model, on_board=False, versus=None):
    def data(key):
        return rules.get(key, {}) | scene.get(key, {})
    found = []
    d = data(model)
    for slot in ('Primary', 'Secondary'):
        weapon = d.get(slot, '')
        gun = data(weapon)
        warhead = data(gun.get('Warhead', ''))
        if int(gun.get('Damage', '0')) <= 1 or any(
                warhead.get(key) == 'yes' for key in ('MindControl', 'Temporal')):
            continue
        if versus:
            # Only a ground weapon shortlist. Custom armor and actual native
            # targeting must still be checked on the campaign's live enemies.
            values = warhead.get('Verses', '').split(',')
            armor = values[:3] if versus == 'AntiInfantryAmmo' else values[3:6]
            if not any(float(v.rstrip('%') or '0') > 0 for v in armor):
                continue
        if on_board and gun.get('FireInTransport') == 'no':
            continue
        if data(gun.get('Projectile', '')).get('AG') == 'no':
            continue
        found.append(weapon)
    return found


def order_evidence(scene, rules, info, models):
    """Review potential paid orders and their actual requirements, not current permissions."""
    result = {}
    groups = rules.get('GenericPrerequisites', {}) | scene.get('GenericPrerequisites', {})
    general = rules['General'] | scene.get('General', {})
    groups.update({k[len('Prerequisite'):].upper(): v for k, v in general.items()
                   if k in ('PrerequisiteBarracks', 'PrerequisitePower')})
    for model, fields in model_rules(scene, rules, models).items():
        product = next((kind for kind in ('InfantryTypes', 'VehicleTypes', 'BuildingTypes')
                        if model in rules[kind].values()), None)
        factory_type = {'InfantryTypes': 'InfantryType', 'VehicleTypes': 'UnitType',
                        'BuildingTypes': 'BuildingType'}.get(product)
        requirements = fields.get('Prerequisite', '').split(',')
        # A construction yard produces the building, even if the product itself
        # is a factory. Resolve generic groups against the current map as well.
        required = {r: groups.get(r, r).split(',') for r in requirements if r}
        limits = []
        country = info['country']
        for field in ('Owner', 'RequiredHouses', 'ForbiddenHouses'):
            if fields.get(field) and ((country in fields[field].split(',')) == (field == 'ForbiddenHouses')):
                limits.append(field)
        level = int(fields.get('TechLevel', '-1'))
        if not 0 < level <= int(info['techLevel']):
            limits.append('TechLevel')
        if int(fields.get('Cost', '0')) <= 0 or not factory_type or 'AILOCK' in required:
            limits.append('no paid order')
        factories = [t for types in required.values() for t in types
                     if (rules.get(t, {}) | scene.get(t, {})).get('Factory') == factory_type]
        result[model] = {
            'factoryType': factory_type, 'factoryExamples': factories,
            'prerequisites': required, 'mapRule': fields, 'initialRestrictions': limits,
            'techEvents': {k: extra for k, item in info['triggers'].items()
                           for op, name, extra in item['effects'] if op == 'setTech' and name == model},
        }
    return result


def combat_order_evidence(scene, rules, profile, info, review, models):
    """Validate the extra paid-unit probes, separately from price/time cards."""
    if not models:
        return {}
    name = profile['map']
    eligible = {m for c in review['candidates'].values() if not c['blocked']
                and c['kind'] in ('unit', 'miner', 'ammunition', 'infantry', 'vehicle', 'crew')
                for m in c['models'] + c['partners']}
    allowed = eligible.intersection(profile['focus'].split()) - set(profile['orders'].split())
    check(len(set(models)) == len(models) and set(models) <= allowed,
          f'{name}: invalid combat order scope {sorted(set(models) - allowed)}')
    # Mission-specific reinforcements, protagonists and paired characters are
    # never inferred from an apparent factory. A01 has its own audited policy.
    held_only = {
        'AWITHER.MAP': {'BASS', 'ABRM'}, 'AHAMARTIA.MAP': {'BASS', 'ABRM', 'AERO'},
        'ASTONE.MAP': {'THOR', 'HBIRD'}, 'SRED.MAP': {'AKULA'}, 'SRECH.MAP': {'AMC'},
        'FBEYOND.MAP': {'JACKAL'}, 'FEMPIRE.MAP': {'JACKAL'},
    }
    details = order_evidence(scene, rules, info, models)
    check(set(details) == set(models), f'{name}: combat order definition missing')
    for model, item in details.items():
        unit = rules.get(model, {}) | scene.get(model, {})
        check(model not in held_only.get(name, ()) and unit.get('Hero', '').lower() not in ('yes', '1', 'true')
              and item['factoryType'] in ('InfantryType', 'UnitType') and item['factoryExamples'],
              f'{name}: combat order requires a non-story unit and matching factory for {model}')
        for level, evidence in review['byDifficulty'].items():
            limits = set(item['initialRestrictions'])
            if any(k in evidence['signals'] and 0 < int(value) <= int(info['techLevel'])
                   for k, value in item['techEvents'].items()):
                limits.discard('TechLevel')
            check(not limits, f'{name}: combat order {model} restricted on {level}: {sorted(limits)}')
            origins = set(evidence['facilities'])
            if review['entry']['condition'] == 'recaptured' and 'yard' in review['nativeEvidence']:
                origins.add('YACNST')
            for mcv in ('AMCV', 'SMCV', 'PCV'):
                if mcv in origins:
                    origins.add((rules[mcv] | scene.get(mcv, {})).get('DeploysInto', ''))
            def possible(plant):
                if plant in origins:
                    return True
                factory = rules.get(plant, {}) | scene.get(plant, {})
                yards = {'GACNST', 'NACNST', 'YACNST'}.intersection(origins)
                return (0 < int(factory.get('TechLevel', '-1')) <= int(info['techLevel'])
                        and bool(yards.intersection(factory.get('Prerequisite', '').split(','))))
            check(any(possible(t) for t in item['factoryExamples']),
                  f'{name}: no factory evidence for {model} on {level}')
    return details


def candidate_review(card_id, card, spec, profile, info, scene, rules, observations_by_level):
    kind = spec['kind']
    check(kind in KINDS_OF_CHECK and spec['check'], f'{card_id}: unknown review condition')
    scope = set(profile['focus'].split())
    excluded = set(profile['excluded'].split())
    infantry = scope.intersection(rules['InfantryTypes'].values())
    vehicles = scope.intersection(rules['VehicleTypes'].values())
    pool = card['Pool']
    expected = {'UnitedStates': 'USA', 'Europeans': 'EU'}.get(info['country'], info['country'])
    check(pool in ('Universal', 'SubFaction:' + expected, 'Faction:' + SIDES[info['side']]),
          f'{profile["map"]}: {card_id} pool {pool} conflicts with {info["country"]}')
    targets = set(card.get('TargetModels', '').split(',')) - {''}
    if card_id == 'HX_F_V1R_15':
        targets = {'HUNTR', 'DEVI'}
    if card_id == 'HX_F_V1C_07':
        targets = {'JACKAL'}
    matched = targets & scope
    extra = set()
    detail = {}
    if kind == 'order':
        detail = order_evidence(scene, rules, info, profile['orders'].split())
        matched = {model for model, order in detail.items() if not order['initialRestrictions']}
    elif kind == 'ammunition':
        detail = {model: weapons(scene, rules, model, versus=card['Effect'])
                  for model in sorted(infantry | vehicles)}
        matched = {model for model, candidates in detail.items() if candidates}
    elif kind == 'infantry':
        matched = infantry
    elif kind == 'vehicle':
        matched = vehicles
    elif kind == 'income':
        matched = scope & {'CMIN'}
        extra = {'GAREFN'}
    elif kind == 'pair':
        extra = {'CHITZ'}
    elif kind == 'crew':
        for transport in sorted(matched):
            base = rules[transport] | scene.get(transport, {})
            for model in sorted(infantry):
                unit = rules[model] | scene.get(model, {})
                if int(unit.get('Size', '1')) > int(base.get('SizeLimit', '0')):
                    continue
                if transport == 'JACKAL':
                    guns = weapons(scene, rules, model, on_board=True)
                else:
                    gun = base.get('Weapon' + str(int(unit.get('IFVMode', '-1')) + 1), '')
                    weapon = rules.get(gun, {}) | scene.get(gun, {})
                    guns = [gun] if int(weapon.get('Damage', '0')) > 1 else []
                if guns:
                    detail[model] = guns
        extra = set(detail)
    # This chapter contains many story stand-ins. JUMPJET is an observed
    # ordinary type on the map, not evidence that it ever belongs to the player.
    # The runtime checks each instance, its weapon and its story exclusions.
    dynamic = profile['map'] == 'EREALITY.MAP' and card_id in ('HX_U_UNI_06', 'HX_U_UNI_01')
    if dynamic:
        kind = 'anyInfantry' if card_id == 'HX_U_UNI_06' else 'anyShooter'
        matched = {'JUMPJET'}
        detail = {'JUMPJET': weapons(scene, rules, 'JUMPJET', versus='AntiInfantryAmmo')}
        check(detail['JUMPJET'] and not (matched & excluded), 'EREALITY: invalid ordinary unit probe')
    runtime_partners = []
    if kind == 'pair' and profile['map'] == 'SOPEN.MAP' and 'CHITZ' not in excluded:
        runtime_partners = ['CHITZ']
    blocked = []
    if info['controlConflict'] and not strict_identity(profile, info):
        blocked.append('主控标记冲突')
    if targets & excluded:
        blocked.append('命中剧情保护型号 ' + '、'.join(sorted(targets & excluded)))
    if not matched:
        blocked.append('未找到可核准型号或订单')
    if kind == 'crew' and not extra:
        blocked.append('未确认同主武装乘员')
    if kind == 'pair' and not extra <= scope and not runtime_partners:
        blocked.append('未发现同主配对')
    if kind == 'income' and not extra <= scope:
        blocked.append('没有同主卸矿点')
    if kind == 'order':
        check(set(detail) == set(profile['orders'].split()) and detail,
              f"{profile['map']}: missing order definitions")
        expected_type = {'InfantryDiscount': 'InfantryType', 'Discount': 'UnitType',
                         'DefenseTime': 'BuildingType'}[card['Effect']]
        check(all(o['factoryType'] == expected_type for o in detail.values()),
              f"{profile['map']}: order type does not match {card_id}")
        if expected_type == 'BuildingType':
            for model in detail:
                building = rules[model] | scene.get(model, {})
                check(any(building.get(k) in ('yes', 'true', '1') for k in ('Gate', 'Wall', 'IsBaseDefense')),
                      f'{model}: not a defense, wall or gate')
    by_level = {}
    for level, e in observations_by_level.items():
        sources = set(e['preplaced']) | set(e['reinforcements']) | set(e['transfers'])
        by_level[level] = {
            'modelEvidence': sorted(matched & sources) if kind != 'order' else [],
            'partnerEvidence': sorted(extra & sources),
        }
    return {'kind': kind, 'pool': pool, 'rarity': card['Rarity'], 'verify': spec['check'],
            'models': sorted(matched), 'partners': sorted(extra), 'blocked': blocked,
            'runtimePartners': runtime_partners,
            'evidence': detail, 'byDifficulty': by_level}


def entry_review(profile, info, observed):
    """Review notation: A+B|C means A AND (B OR C). '!' requires an extra script signal.
    The mask describes evidence coverage only, never playtest approval.
    """
    expr = profile['entry']
    script = expr.startswith('!')
    condition = profile.get('condition', 'owned')
    trigger = profile.get('trigger', '')
    check(condition in ('owned', 'order', 'mining', 'trigger', 'reactors', 'spire', 'recaptured') and
          bool(trigger) == (condition == 'trigger'), f"{profile['map']}: invalid entry condition")
    native = {'reactors': 'EDILEMMA.MAP', 'spire': 'AHYST.MAP', 'recaptured': 'EBREED.MAP'}
    if condition in native:
        check(native[condition] == profile['map'], f'{condition}: wrong map')
    if trigger:
        target = info['triggers'].get(trigger, {})
        enablers = [k for k, op in target.get('referencedBy', []) if op == 53]
        check(trigger in profile['signals'].split() and target.get('disabledAtStart')
              and len(enablers) == 1 and enablers[0] in profile['signals'].split(),
              f"{profile['map']}: missing or ambiguous stage trigger")
    elif condition == 'order':
        check(bool(profile['orders'].split()), f"{profile['map']}: no paid order specified")
    elif condition == 'mining':
        check({'CMIN', 'GAREFN'} <= set(profile['focus'].split()), f"{profile['map']}: mining chain absent")
    requirements = expr.removeprefix('!')
    groups = [s.split('|') for s in requirements.split('+')] if requirements else []
    models = {m for group in groups for m in group}
    dynamic = profile['map'] == 'EREALITY.MAP' and trigger == '01000469'
    check((groups or script or dynamic) and models <= set(profile['focus'].split()) and profile['reason'],
          f"{profile['map']}: invalid entry requirements")
    mode = 'script_required' if script else 'unlock_owned'
    if info['controlConflict'] and not strict_identity(profile, info):
        mode = 'identity_blocked'
    levels = {}
    mask = 0
    for bit, level in enumerate(DIFFICULTIES):
        evidence = observed[level]
        unlock = [k for k in evidence['signals']
                  if any(op == 'unlock' for op, _, _ in info['triggers'].get(k, {}).get('effects', []))]
        sources = {}
        for model in sorted(models):
            ids = ['placed'] if model in evidence['preplaced'] else []
            for kind in ('reinforcements', 'transfers'):
                ids.extend(evidence[kind].get(model, []))
            if ids:
                sources[model] = ids
        levels[level] = {'unlock': unlock, 'sources': sources}
        signal_ok = not trigger or {trigger, enablers[0]} <= set(evidence['signals'])
        if (mode == 'unlock_owned' and unlock and signal_ok
                and all(set(group).intersection(sources) for group in groups)):
            mask |= 1 << bit
    return {'mode': mode, 'groups': groups, 'difficultyMask': mask,
            'condition': condition, 'trigger': trigger,
            'identity': 'strict_current_player',
            'reason': profile['reason'], 'byDifficulty': levels}


# A water image, unloading class or deployment alternate is not a new
# prerequisite, an independent arrival or evidence of production rights.
FORM_LINKS = (
    ('MARA', 'WaterImage', 'MARAW'), ('CMIN', 'UnloadingClass', 'CMON'),
    ('DEVO', 'Convert.Deploy', 'DEVOD'), ('AERO', 'Convert.Deploy', 'AERO2'),
    ('TRIKE', 'Convert.Deploy', 'TRIKE2'), ('SHADOW', 'Convert.Deploy', 'SHADOWF'),
)


def form_links(scene, rules, profile):
    focus = set(profile['focus'].split())
    excluded = set(profile['excluded'].split())
    links = {}
    for source, field, target in FORM_LINKS:
        if {source, target} & excluded:
            continue
        base = rules.get(source, {}) | scene.get(source, {})
        alternate = rules.get(target, {}) | scene.get(target, {})
        if not alternate or base.get(field) != target:
            continue
        if field == 'Convert.Deploy':
            if alternate.get(field) != source or any(
                    t.get('IsSimpleDeployer') == 'no' or t.get('Deployer') == 'no'
                    for t in (base, alternate)):
                continue
            if target in focus:
                links[target] = [source]
        if source in focus:
            links[source] = [target]
    return links


def pilot_paths(scene, info):
    """Verify the exact A01 actions sampled by the runtime, on every route."""
    result = {}
    base = list(actions(scene['Actions']['01000229']))
    check({model: value for op, model, value in base if op == 106} ==
          {'GAPOWR': '1', 'GAPILE': '1', 'GAREFN': '2', 'GADEPO': '3'} and
          (123, '1', 'A') in base and scene['Houses']['1'] == 'Europeans House',
          'A01: base handover script mismatch')
    for key, op, value in (('01000138', 47, '0'), ('01000236', 53, '01000243'),
                           ('01000236', 53, '01000644'), ('01000179', 1, '0'), ('01000467', 2, '0')):
        check((op, value, 'A') in actions(scene['Actions'][key]), f'A01: wrong action at {key}')
    for level, route in script_paths(scene).items():
        paths = route['paths']
        rescue = '01000238' if level == 'hard' else '01000153'
        required = ['01000543', '01000138', '01000229', '01000236', '01000243', '01000644',
                    '01000179', '01000242', '01000467', rescue]
        check('01000543' in route['openingLocks'] and set(required) <= paths.keys() and
              paths.keys() & {'01000238', '01000153'} == {rescue},
              f'A01: missing or cross-difficulty stage signal on {level}')
        troops = Counter()
        for op, team, _ in actions(scene['Actions'][rescue]):
            if op in (7, 80, 107) and team in info['teamDefinitions']:
                troops.update(info['teamDefinitions'][team])
        check(troops == {'ABRM': 3, 'AERO': 2}, f'A01: unexpected rescue team on {level}')
        result[level] = {'activationPaths': {k: paths[k] for k in required}, 'rescue': troops}
    return result


def native_evidence(name, scene, profile):
    """Cross-check the special native predicates used by the campaign hook."""
    def matches(section, model):
        return [v.split(',') for v in scene.get(section, {}).values() if v.split(',')[1] == model]

    def tag_matches(row, expected, section='Structures'):
        return scene['Tags'][row[KINDS[section]]].rsplit(',', 1)[-1] == expected

    def has_action(key, code, value):
        return any(op == code and target == value for op, target, _ in actions(scene['Actions'][key]))

    if name == 'SHAND.MAP':
        transitions = {}
        for key, team, alternate, standard in (('01002408', '01002413', 'TTNK2', 'TTNK'),
                                               ('01002415', '01002411', 'SCAR2', 'SCAR')):
            group = scene[team]
            check(has_action('01000187', 53, key) and has_action(key, 4, team)
                  and group['House'] == 'USSR' and scene[group['TaskForce']]['0'] == '1,' + alternate
                  and scene[group['Script']]['0'] == '9,0' and scene[alternate]['Convert.Deploy'] == standard
                  and alternate in profile['excluded'].split() and standard in profile['focus'].split(),
                  f'SHAND: invalid scripted conversion of {alternate}')
            transitions[alternate] = {'team': team, 'trigger': key, 'result': standard}
        return {'deployment': transitions}
    if name == 'AHYST.MAP':
        tower, = matches('Structures', 'CARADI')
        perimeter = {str(y * 1000 + x) for x in range(140, 146) for y in range(95, 101)
                     if x in (140, 145) or y in (95, 100)}
        check(tower[3:5] == ['142', '97'] and tag_matches(tower, '01000083')
              and all(scene['CellTags'].get(cell) == '01000133' for cell in perimeter)
              and scene['Tags']['01000133'].endswith(',01000132')
              and scene['Events']['01000132'].endswith(',59,0,1'), 'AHYST: spire area mismatch')
        return {'tower': [142, 97], 'bounds': [140, 95, 145, 100], 'tag': '01000133'}
    if name == 'EDILEMMA.MAP':
        reactors = matches('Structures', 'NANRCT')
        cells = sorted((int(row[3]), int(row[4])) for row in reactors)
        check(cells == [(148, 263), (149, 203), (175, 81), (217, 158), (222, 158)]
              and all(r[0] == 'USSR House' and tag_matches(r, '01000087') for r in reactors)
              and scene['Events']['01000085'] == '1,61,2,0,NANRCT'
              and has_action('01000146', 53, '01000158'), 'EDILEMMA: missing two-stage evidence')
        return {'reactors': cells, 'allGone': '01000085', 'resume': '01000146'}
    if name == 'EBREED.MAP':
        yard, = matches('Structures', 'YACNST')
        check(yard[3:5] == ['65', '66'] and tag_matches(yard, '01000139')
              and has_action('01000139', 56, '7') and scene['Events']['01000159'] == '1,36,0,7'
              and scene['Countries']['6'] == 'PsiCorps', 'EBREED: recapture mismatch')
        return {'yard': [65, 66], 'capture': '01000139', 'localVariable': 7, 'countryIndex': 6}
    if name in ('SMACHINE.MAP', 'EHUEHUE.MAP'):
        key, team, change = (('01000018', '01000017', '20,3') if name == 'SMACHINE.MAP'
                             else ('01000087', '01000035', '20,8'))
        check(scene[team]['House'] == 'Pacific' and change in scene[scene[team]['Script']].values()
              and has_action(key, 4 if name == 'SMACHINE.MAP' else 7, team),
              f'{name}: initial script handover mismatch')
        return {'team': team, 'trigger': key, 'scriptStep': change}
    if name == 'ELIZARD.MAP':
        prototype, = matches('Units', 'SCAV')
        check(prototype[3:5] == ['181', '123'] and tag_matches(prototype, '01000203', 'Units')
              and scene['Events']['01000057'].endswith(',61,2,0,SCAV')
              and has_action('01000203', 4, '01000206')
              and '37,0' in scene[scene['01000206']['Script']].values()
              and scene['SCAV']['Primary'] == scene['SCAV']['Secondary'] == 'none'
              and scene['SCAV']['TechLevel'] == '11' and 'SCAV' in profile['excluded'].split(),
              'ELIZARD: protected prototype mismatch')
        return {'prototype': [181, 123], 'tag': '01000204', 'loss': '01000057', 'deleteTeam': '01000206'}
    if name == 'EREALITY.MAP':
        excluded = set(profile['excluded'].split())
        story = {model for model, fields in scene.items()
                 if model.startswith(('LIBRA', 'TALENT')) or
                 fields.get('DeathWeapon', '').upper().startswith('SP_LIBRAHEAL')}
        # Only registered combat object types enter the exclusion list; the
        # map also contains weapons named after the story's actors.
        story &= {model for model in scene if 'Strength' in scene[model] or 'DeathWeapon' in scene[model]}
        check(story <= excluded and {'ASSN', 'MDUMMY2', 'LIBRA'} <= excluded
              and has_action('01000461', 53, '01000469'), 'EREALITY: story exclusion mismatch')
        # The campaign reserve path requires a real player team. The ordinary
        # JUMPJET probe must never be used as evidence of this handover.
        team = scene['01000459']
        check(has_action('01000457', 7, '01000459') and has_action('01000457', 53, '01000461')
              and team['House'] == scene[scene['Basic']['Player']]['Country'] == 'PsiCorps'
              and scene[team['TaskForce']]['0'] == '1,LIBRA', 'EREALITY: solo reserve handover mismatch')
        return {'scriptedTypes': sorted(story), 'opening': '01000461',
                'soloTeam': '01000459', 'soloReserves': ['B02', 'B04']}
    return {}


def mission_review(name, profile, info, scene, rules, cards, checks, doc):
    check(profile['version'] == f"{info['bytes']}-{info['crc32']}" and profile['house'] == info['player'],
          f'{name}: review fingerprint or controller mismatch')
    check(not set(profile['focus'].split()).intersection(profile['excluded'].split()),
          f'{name}: protected model in focus list')
    observed = observations(scene, info, profile)
    check(all(e['openingLocks'] for e in observed.values()), f'{name}: missing opening lock')
    known = {model for group in info['placed'].values() for model in group}
    known.update(model for team in info['teamDefinitions'].values() for model in team)
    known.update(model for e in observed.values() for model in e['transfers'])
    check(set(profile['focus'].split()) <= known, f'{name}: unsupported model in review focus')
    return {
        'status': 'static-evidence',
        'nativeEvidence': native_evidence(name, scene, profile),
        'entry': entry_review(profile, info, observed),
        'orderModels': profile['orders'].split(),
        'forms': form_links(scene, rules, profile),
        'stage': doc['stage'], 'scenarioCheck': profile['review'], 'nextCheck': profile['nextCheck'],
        'signalEvents': {k: scene['Events'][k] for k in profile['signals'].split()},
        'excluded': profile['excluded'].split(), 'byDifficulty': observed,
        'candidates': {k: candidate_review(k, cards[k], checks[k], profile, info, scene, rules, observed)
                       for k in info['candidateCeiling']},
    }


def audit(game):
    docs = ROOT / 'docs'
    rows = document_rows(*(next(docs.glob(f'{i}_*.md')).read_text('utf-8-sig') for i in (32, 34)))
    cards = parse_ini((ROOT / 'config/HEXCore.ini').read_bytes())
    profiles = review_data('map', 'review.csv')
    checks = review_data('id', 'card_checks.csv')
    combat = review_data('map', 'combat_orders.csv')
    check(combat.keys() <= profiles.keys() and all(v['models'].split() for v in combat.values()),
          'combat_orders.csv: unknown mission or empty authorization')
    check(profiles.keys() == rows.keys() - {PILOT}, 'review.csv must match the non-pilot maps')
    check(checks.keys() == {card for name in profiles for card in rows[name]['candidates']},
          'card_checks.csv must match all non-pilot candidates')
    client = parse_ini((game / 'INI/BattleClient.ini').read_bytes())
    indexes = {p: index_mix(p) for p in sorted(game.glob('expandmo9[6-9].mix'))}
    rules, source = read_asset(indexes, 'rulesmo.ini')
    maps = {}
    for i in range(1, 79):
        mission = client['Battles'][str(i)]
        name = client[mission]['Scenario']
        check(name in rows and name not in maps, f'Battle {i}: unexpected or repeated {name}')
        scene, info = read_asset(indexes, name)
        expected = 'expandmo99.mix' if name in ('AHAMARTIA.MAP', 'EMIGDAL.MAP') else 'expandmo97.mix'
        check(info['archive'] == expected, f'{name}: expected {expected}, got {info["archive"]}')
        keep = set(profiles[name]['signals'].split()) if name in profiles else set()
        maps[name] = {'battle': i, **info, **inspect_map(name, scene, rows[name], cards, rules, keep)}
        if name == PILOT:
            maps[name]['byDifficulty'] = pilot_paths(scene, maps[name])
        else:
            review = mission_review(name, profiles[name], maps[name], scene, rules, cards, checks, rows[name])
            review['combatOrders'] = combat_order_evidence(
                scene, rules, profiles[name], maps[name], review, combat.get(name, {}).get('models', '').split())
            maps[name]['review'] = review
    check(len(rows) == len(maps), 'docs/32 has extra scenarios')
    check_config(maps, cards)
    names = {c: cards[c]['Name'] for m in maps.values() for c in m['candidateCeiling']}
    return {'scope': 'static only; verify actual ownership, orders, objectives and difficulty in game',
            'rules': source, 'cardNames': names, 'maps': maps}


def pilot_notes(pilot):
    """Interpret the exact A01 script reviewed in docs/34, never a same-name variant."""
    if (pilot['bytes'], pilot['crc32']) != (427052, '71EC8835'):
        yield '赤色黎明地图版本变化，本表省略原版本的剧情节点解读。'
        return
    yield """## 盟 01 赤色黎明

地图 `AREDDAWN.MAP` 预期主控为 `UnitedStates House`，初始科技等级 5。五角大楼的 `CAWA2A`、`CAWA2B`、`CAWA2C`、`CAWA2D` 四座建筑均属 Europeans，须按对象排除。

| 核查节点 | 地图依据 | 运行时核验 |
|---|---|---|
| 玩家接管 | 三种难度均由 01000543 锁定，01000138 的动作 47 解锁 | 确认输入可用、简报结束且未进入胜负结算 |
| 兵营 | 01000013 转交首座，01000417 仅简单难度转交第二座 | 看实际归属和原生下单资格，单独兵营不触发第二轮 |
| 早期基地 | 01000140 仅简单及中等难度，关联维修厂、建造场、电厂 | 触发可能被取消，接管后也要检查产线存活 |
| 完整基地 | 01000229 的 14 针对 CMIN，123 针对 Europeans 建筑，106 将电厂、兵营、精炼厂、维修厂分别改为 1、1、2、3 级 | 心灵控制基地后逐对象核对归属和生产权 |
| 救援 | 简单及中等 01000153，困难 01000238。两条各含三辆 ABRM、两辆 AERO | 记录先到事件，发牌时重验存活与归属 |
| 反攻 | 01000236 的地格触发启用 01000243，后者包含六辆 ABRM 及两支步兵援军 | 两条路径只能发一次第三轮 |
| 结束 | 五角大楼 01000189 通向 01000242 和 01000467，胜利 01000177 通向 01000179 | 终局立即禁选，核实原生胜负 |

### 生产核对表

以下是地图覆盖后的初始静态值。遇到脚本修改、产线被摧毁、权限变化时，以原生生产检查为准。

| 型号 | 科技等级 | 前置 | 原始价格 | 本图覆盖字段 |
|---|---|---|---|---|"""
    for model in PILOT_TYPES:
        rule = pilot['typeRules'].get(model, {})
        yield (f"| {model} | {rule.get('TechLevel', '—')} | {rule.get('Prerequisite', '—')} "
               f"| {rule.get('Cost', '—')} | {'、'.join(rule.get('mapKeys', [])) or '—'} |")


def review_lines(info, names):
    review = info['review']
    entry = review['entry']
    marked = [h for h in info['playerControl'] if h != info['player']]
    risk = '主控标记存在冲突，仅当唯一真人实例与预期主控完全一致才处理' if info['controlConflict'] else '需比对真人实例'
    if marked:
        risk += '。排除额外可控方 ' + '、'.join(marked)
    yield f"- 主控　{info['player']}（{info['side']}，科技 {info['techLevel']}）。{risk}。"
    yield f"- 待验节点　{review['stage']}。{review['scenarioCheck']}"
    groups = ' 且 '.join(group[0] if len(group) == 1 else '（' + ' 或 '.join(group) + '）'
                         for group in entry['groups'])
    label = {'unlock_owned': '核对操作解锁和在场对象', 'script_required': '仍需独立剧情或生产信号',
             'identity_blocked': '主控未定'}[entry['mode']]
    reason = '详见前文的特殊关卡表。' if review['nextCheck'] else entry['reason']
    yield f"- 入场检查　{label}。待查对象为 {groups or '实际非剧情普通作战单位'}。{reason}"
    if entry['condition'] == 'trigger':
        signal = entry['trigger']
        upstream = next(k for k, op in info['triggers'][signal]['referencedBy'] if op == 53)
        yield f"- 剧情条件　{upstream} 启用 {signal} 时复核，过场锁控和过期信号均不得放行。"
    elif entry['condition'] == 'order':
        yield f"- 另查付费产线　{'、'.join(review['orderModels'])} 至少一种在本方可下单。"
    elif entry['condition'] == 'mining':
        yield '- 另查运营　确认己方 CMIN 或 CMON 有矿或正在开采，并有本方可用卸矿点。'
    yield f"- 保护与排除　{'、'.join(review['excluded']) or '没有确定的型号，按任务对象核查'}"
    if review['combatOrders']:
        yield ('- 战斗卡可另查付费订单　' + '、'.join(review['combatOrders'])
               + '。不替代剧情入场、增援持有、工时价格卡或采卸链。')
    if review['forms']:
        pairs = '、'.join(f"{k} → {v[0]}" for k, v in review['forms'].items())
        yield f"- 形态线索　{pairs}。只核对同一对象的变化，不据此发牌或推定可生产。"
    if 'prototype' in review['nativeEvidence']:
        yield ('- 暴君原型　唯一预置 SCAV 在 (181,123)，标签 01000204。01000203 用动作 4 组建'
               '删除队 01000206。地图将该型号的主副武器都设为 none，科技等级为 11，'
               '01000057 还按全型号不存在判负。因此整关排除此型号，不能把删除队当增援。')
    bulk = {k: e for diff in review['byDifficulty'].values() for k, e in diff['wholeHouseTransfers'].items()}
    for key, transfer in bulk.items():
        units = '、'.join(f'{k} ×{v}' for k, v in transfer['initial'].items())
        yield f"- 整方移交　{key}，来源 {transfer['from']}，原始预置 {units}。另验移交时的存活数量。"
    yield ''
    yield '| 难度 | 开场锁控 | 解锁线索 | 其他观测触发器 | 主控预置重点 | 增援动作 | 转交动作 | 其他待查来源 |'
    yield '|---|---|---|---|---|---|---|---|'
    focus = {model for card in review['candidates'].values()
             for model in card['models'] + card['partners'] if card['kind'] != 'order'}
    for level, label in zip(DIFFICULTIES, ('简单', '中等', '困难')):
        evidence = review['byDifficulty'][level]
        unlock = entry['byDifficulty'][level]['unlock']
        others = [signal for signal in evidence['signals'] if signal not in unlock]
        columns = [label, '、'.join(evidence['openingLocks']), '、'.join(unlock) or '未知', '、'.join(others) or '—',
                   '、'.join(evidence['preplaced']) or '无']
        for key in ('reinforcements', 'transfers'):
            columns.append('、'.join(sorted(focus.intersection(evidence[key]))) or '无')
        columns.append('、'.join(evidence['unconfirmed']) or '—')
        yield '| ' + ' | '.join(columns) + ' |'
    yield ''
    yield '| 候选卡 | 所需型号或订单 | 结论与验证 |'
    yield '|---|---|---|'
    tags = {'order': '付费订单', 'crew': '载具', 'unit': '实有或可生产', 'pair': '现持',
            'infantry': '步兵', 'vehicle': '载具', 'ammunition': '有效射手',
            'income': '运营矿车', 'miner': '矿车', 'anyInfantry': '实际普通步兵，示例',
            'anyShooter': '实际有效射手，示例'}
    for key, card in review['candidates'].items():
        targets = tags[card['kind']] + '　' + ('、'.join(card['models']) or '未知')
        if card['partners']:
            targets += '，须配合 ' + '、'.join(card['partners'])
        blocked = card['blocked']
        status = '**暂缓**　' + '，'.join(blocked) + '。' if blocked else '待实机　'
        yield f"| {names[key]} `{key}` | {targets} | {status}{card['verify']} |"
    for card in review['candidates'].values():
        if card['kind'] != 'order':
            continue
        yield ''
        yield '| 订单 | 科技 | 价格 | 前置 | 生产者线索 |'
        yield '|---|---:|---:|---|---|'
        for model, detail in card['evidence'].items():
            r = detail['mapRule']
            yield (f"| {model} | {r.get('TechLevel', '—')} | {r.get('Cost', '—')} | "
                   f"{r.get('Prerequisite', '未知')} | {'、'.join(detail['factoryExamples']) or '未知'} |")


def markdown(report):
    maps = report['maps']
    yield '# 心灵终结 3.3.6 主线战役逐关取证\n'
    yield ('本表仅核对静态数据。实际接管、生产下单、增援到场和任务胜负须在游戏中验证。'
           '使用 `--json` 可另存原始触发条件、转交对象坐标和分难度动作。\n')
    yield '## 本次核对结果\n'
    yield f'- 已核对 {len(maps)} 关的主控、文档列出的预置型号和编队型号。'
    reviews = [m['review'] for m in maps.values() if 'review' in m]
    if reviews:
        checks = [card for review in reviews for card in review['candidates'].values()]
        yield (f"- 其余 {len(reviews)} 关共 {len(checks)} 个待验候选位，"
               f"其中 {sum(bool(c['blocked']) for c in checks)} 个存在明确阻断项。运行时开关及验收结果另查。")
    for mix, count in Counter(m['archive'] for m in maps.values()).items():
        yield f'- {count} 关取自 `{mix}`。'
    yield f"- {sum(not any(m['placed'].values()) for m in maps.values())} 关没有主控预置对象。"
    yield f"- {sum(len(m['playerControl']) > 1 for m in maps.values())} 关标记多方可控。"
    for m in maps.values():
        if m['controlConflict']:
            control = '、'.join(m['playerControl'])
            detail = f'可控标记为 {control}' if control else '没有可控标记'
            yield f"- {m['title']}的预期主控为 {m['player']}，但{detail}。须核对真人身份。"
        if m['country'] in ('Player', 'PlayerEscort', 'PC-Player'):
            yield f"- {m['title']}的 {m['country']} 使用 {m['side']}，须单独核实子阵营。"
    yield ''
    yield from pilot_notes(maps[PILOT])
    if reviews:
        yield '\n## 非试点关卡的入场复核顺序\n'
        yield '仅表示地图提供了哪些线索。解锁须与真人实际持有各组中至少一个在场对象同时成立，不能用编队、可生产、过场、心控或未卸载对象替代。\n'
        checks_by_condition = defaultdict(list)
        for m in maps.values():
            if 'review' in m:
                gate = m['review']['entry']
                key = gate['condition'] if gate['mode'] == 'unlock_owned' else gate['mode']
                checks_by_condition[key].append(m['title'].split()[0])
        for condition, label in (('owned', '核对输入解锁和实有对象'),
                                 ('order', '还须核对本方付费产线'),
                                 ('mining', '还须核对本方采矿及卸矿'),
                                 ('trigger', '还须核对剧情触发器'),
                                 ('spire', '还须核对雷达旋塔区域'),
                                 ('reactors', '还须核对五炉早期状态与后段接管'),
                                 ('recaptured', '还须核对建造场夺回状态'),
                                 ('script_required', '入场节点尚未确定'),
                                 ('identity_blocked', '先解决主控冲突')):
            titles = checks_by_condition[condition]
            yield f"- {label}（{len(titles)} 关）　{'、'.join(titles) or '无'}"
        yield ''
        for bit, level in enumerate(('简单', '中等', '困难')):
            count = sum(bool(r['entry']['difficultyMask'] & (1 << bit)) for r in reviews)
            yield f'- {level}难度有 {count} 关完成入场条件静态核对，是否具备可选对象由实际场景决定。'
        pending = [m for m in maps.values() if m.get('review', {}).get('nextCheck')]
        if pending:
            yield f'\n## 特殊关卡表（{len(pending)} 关）\n'
            yield '以下判定来自地图脚本。仍需分难度验证实际主控与事件顺序，编队定义不能证明已经到场。\n'
            yield '| 关卡 | 运行时条件及脚本依据 | 待验证场景 |'
            yield '|---|---|---|'
            for item in pending:
                review = item['review']
                yield f"| {item['title']} | {review['entry']['reason']} | {review['nextCheck']} |"
    yield """
## 全主线索引

主控序号取自 [Houses]。多控栏列额外可控方，其余势力均应排除。预置只统计直接属于主控的对象。编队为主控国家名下定义数量，可能尚未出现。解锁列为含动作 47 的触发器数量。

| 关卡 | 地图 | 字节数 | CRC32 | 主控序号与国家 | 多控或冲突 | 预置 | 编队 | 解锁 |
|---|---|---:|---|---|---|---:|---:|---:|"""
    difficulty = {'easy': '简', 'normal': '中', 'hard': '难'}
    unlocks = defaultdict(list)
    for name, m in maps.items():
        for key, t in m['triggers'].items():
            if 'debug' not in t['label'].lower() and any(op[0] == 'unlock' for op in t['effects']):
                mask = ''.join(difficulty[d] for d in t['difficulties']) or '无难度'
                unlocks[name].append(f'{key}（{mask}）')
        others = '、'.join(h.removesuffix(' House') for h in m['playerControl'] if h != m['player'])
        if m['controlConflict']:
            others = '冲突，' + (others or '无标记')
        count = sum(sum(group.values()) for group in m['placed'].values())
        yield (f"| {m['title']} | {name} | {m['bytes']} | `{m['crc32']}` | {m['houseIndex']} "
               f"{m['country']} | {others or '—'} | {count} | {len(m['teamDefinitions'])} "
               f"| {len(unlocks[name])} |")
    yield """
## 逐关核查线索

候选上限使用 34 号文档的盟 01 表和 32 号文档的其他关卡列表。其余关卡的核查顺序如下。

1. 先核对场景指纹、真人主控实例、输入解锁及剧情节点。触发器编号只供观测，实际先后顺序未知。分难度沿动作 53 和 22 检查启用路径，未推演触发事件是否实际满足。
2. 预置数量来自原图。各难度表只列重点对象，增援和转交仅为动作定义。编队重组不证明到场。按现场存活、归属、心控和剧情身份再次排除，无法区分的对象禁用。
3. 纯折扣与工时卡检查当前生产者、科技、电力和合法付费订单。静态前置只能缩小复测范围，已有同名单位、脚本赠送、队列忙碌和余额不足分别记录。
4. 逐卡对照未选、持有、易主、返还和冷读状态。复合卡只对实际存在的技能、产线和目标兑现。没有明确依据的保留关闭，待胜负及事件回归后再审查。"""
    for name, m in maps.items():
        placed = '；'.join('、'.join(f'{k} ×{v}' for k, v in section.items())
                          for section in m['placed'].values() if section)
        teams = sorted({model for group in m['teamDefinitions'].values() for model in group})
        labels = [f"{report['cardNames'][c]} `{c}`" for c in m['candidateCeiling']]
        yield f"\n### {m['title']}\n"
        yield f"- 主控预置　{placed or '无'}"
        if 'review' in m:
            yield f"- 编队定义型号　{'、'.join(teams) or '无'}"
            yield from review_lines(m, report['cardNames'])
            continue
        yield f"- 编队定义型号　{'、'.join(teams) or '无'}"
        yield f"- 输入解锁　{'、'.join(unlocks[name]) or '未找到动作 47，须另查'}"
        yield f"- 型号事件　{'、'.join(m['typeEventEvidence']) or '无'}"
        yield f"- 候选上限　{'、'.join(labels)}"
        yield f"- 配置卡号　{'、'.join(m.get('configuredCards', [])) or '未配置'}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path)
    parser.add_argument('--json', type=Path, help='write report outside the game tree')
    parser.add_argument('--markdown', type=Path, help='write Chinese checklist outside the game tree')
    args = parser.parse_args()
    try:
        for path, suffix in ((args.json, '.json'), (args.markdown, '.md')):
            if path:
                check(path.suffix.lower() == suffix
                      and not path.resolve().is_relative_to(args.game.resolve()),
                      f'expected a {suffix} file outside the game tree')
        report = audit(args.game)
        maps = report['maps']
        if args.json:
            args.json.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', 'utf-8')
        if args.markdown:
            args.markdown.write_bytes(('\n'.join(markdown(report)) + '\n').encode('utf-8'))
        conflicts = [name for name, info in maps.items() if info['controlConflict']]
        print(f'{len(maps)} maps checked (static only).')
        print('No player placement:', sum(not any(m['placed'].values()) for m in maps.values()))
        print('Multiple PlayerControl:', sum(len(m['playerControl']) > 1 for m in maps.values()))
        print('PlayerControl conflicts:', ', '.join(conflicts) or 'none')
        print('Pilot:', PILOT, maps[PILOT]['bytes'], maps[PILOT]['crc32'])
    except (OSError, ValueError, KeyError, StopIteration) as exc:
        parser.error(f'audit failed: {exc}')


if __name__ == '__main__':
    main()
