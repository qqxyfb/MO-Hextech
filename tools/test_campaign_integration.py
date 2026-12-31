"""Offline campaign INI round trips. No client or game is launched.

python -B tools/test_campaign_integration.py
python -B tools/test_campaign_integration.py --harmony PATH/TO/0Harmony.dll
The mock-lobby check uses the verified local Harmony dependency when available.
"""
import argparse
import configparser
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / 'config' / 'HEXCore.ini'
HARMONY = ROOT / 'build' / 'release' / 'bridge' / '0Harmony.dll'


def read_ini(path):
    ini = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=(';',))
    ini.optionxform = str
    ini.read_string(path.read_text(encoding='utf-8-sig'))
    return ini


def write_ini(ini, path):
    with path.open('w', encoding='utf-8', newline='\r\n') as stream:
        ini.write(stream, space_around_delimiters=False)


class CampaignIntegration(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix='hex_campaign_')
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.settings = read_ini(CONFIG)
        self.assertEqual(self.settings['HX.Campaign']['TrialMap'], 'Off')
        self.assertEqual(self.settings['HX.Campaign.A01']['Map'], 'AREDDAWN.MAP')
        # Simulate a local developer override. Replacing the file with defaults
        # would lose this setting even if the A01 metadata happened to survive.
        self.settings['HX.Campaign']['TrialMap'] = 'AEAGLESFLY.MAP'

    def test_development_config(self):
        import stage_campaign_dev
        raw = CONFIG.read_bytes()
        modified = stage_campaign_dev.developer_ini(raw)
        self.assertEqual(modified.replace(b'TrialMap=All', b'TrialMap=Off'), raw)
        self.assertIn(b'TrialMap=All', modified)
        for invalid in (modified, raw + b'\nTrialMap=Off'):
            with self.assertRaises(ValueError):
                stage_campaign_dev.developer_ini(invalid)

    def test_catalog_regeneration(self):
        for subdir in ('config', 'tools', 'docs'):
            (self.folder / subdir).mkdir()
        for index in range(11, 17):
            shutil.copy(next((ROOT / 'docs').glob(f'{index}_*.md')), self.folder / 'docs')
        for csv in (ROOT / 'docs').glob('18_*.csv'):
            shutil.copyfile(csv, self.folder / 'docs' / csv.name)
        config = self.folder / 'config' / CONFIG.name
        write_ini(self.settings, config)
        # Spoil a real generated field so a generator that silently stops
        # writing cannot pass. Run both rewrites in order on the same file.
        for tool, card in [('epsilon_catalog.py', 'HX_E_MIND_01'),
                           ('foehn_catalog.py', 'HX_F_V1C_02'),
                           ('card_pool_audit.py', None)]:
            if card:
                broken = read_ini(config)
                broken[card]['Name'] = 'pending-regeneration'
                write_ini(broken, config)
            script = self.folder / 'tools' / tool
            shutil.copyfile(ROOT / 'tools' / tool, script)
            subprocess.run([sys.executable, '-B', script], cwd=self.folder,
                           check=True, timeout=90, stdout=subprocess.DEVNULL)
            actual = read_ini(config)
            self.assertEqual(actual.sections(), self.settings.sections(), tool)
            for key in self.settings.sections():
                self.assertEqual(dict(actual[key]), dict(self.settings[key]), f'{tool} [{key}]')

    def test_lobby_writes(self):
        if not HARMONY.is_file():
            self.skipTest('Build the bridge or supply --harmony to run the local C# fixtures')
        import build_bridge as bb
        self.assertEqual(bb.sha256_file(HARMONY), bb.HARMONY_DLL_SHA256)
        csc = bb.find_csharp_compiler()
        fixture = ROOT / 'tests' / 'bridge'
        source = ROOT / 'src' / 'launcher_bridge'
        local = self.folder
        # Keep Harmony out of the runner's application base. Resolving a second
        # copy there would give the managed hook generator conflicting types.
        payload = local / 'payload'
        payload.mkdir()
        shutil.copyfile(HARMONY, payload / '0Harmony.dll')
        version = local / 'Version.cs'
        bb.launcher_metadata(version, 'dev', include_paths=False)

        def compile_fixture(output, files, refs=(), flags=()):
            target = 'exe' if output.endswith('.exe') else 'library'
            bb.run_csc_args([str(csc), '/nologo', '/codepage:65001', f'/target:{target}',
                             f'/out:{local / output}', *flags, *[f'/reference:{local / ref}' for ref in refs],
                             *map(str, files)], [])

        # Reuse the existing Harmony runner, with a real HEXCore.ini already
        # installed in its otherwise disposable game directory.
        references = []
        for lib, src in [('Rampastring.Tools.dll', 'MockIni.cs'), ('Rampastring.XNAUI.dll', 'MockXna.cs'),
                         ('ClientCore.dll', 'MockCore.cs'), ('DTAClient.dll', 'MockClient.cs')]:
            compile_fixture(lib, [fixture / src], references)
            references.append(lib)
        compile_fixture('Runner.exe', [fixture / 'Runner.cs', source / 'BridgeStatus.cs'], references)
        for mode, flags in [('normal', ['/define:HEX_NO_TEST_MODE']), ('testmode', [])]:
            with self.subTest(mode=mode):
                compile_fixture('payload/HEX.SkirmishBridge.dll',
                                [source / 'HexBridge.cs', source / 'BridgeStatus.cs', version],
                                ['payload/0Harmony.dll'], flags)
                self.check_spawns(payload, local / mode / 'game')

    def check_spawns(self, payload, game):
        game.mkdir(parents=True)
        config = game / CONFIG.name
        write_ini(self.settings, config)
        original = config.read_bytes()
        result = subprocess.run([self.folder / 'Runner.exe', payload, game.parent], cwd=self.folder,
                                timeout=120, stdout=subprocess.DEVNULL)
        if result.returncode:
            log = game / 'Bridge' / 'bridge.log'
            self.fail(log.read_text(encoding='utf-8', errors='replace') if log.exists() else 'Bridge runner failed')
        self.assertEqual(config.read_bytes(), original)
        spawns = {path.stem: path for path in game.glob('spawn_*.ini')}
        self.assertTrue({'spawn_sk', 'spawn_cnc_host', 'spawn_lan_host'} <= spawns.keys())
        for path in spawns.values():
            ini = read_ini(path)
            self.assertIn('HexRerollCount', ini['Settings'])
            for section in ini.sections():
                self.assertFalse(section.startswith('HX.Campaign'), path)
                self.assertNotIn('TrialMap', ini[section])
                self.assertFalse(any(key.startswith('HX_') for key in ini[section]), path)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--harmony', type=Path, help='Verified 0Harmony.dll, read only')
    args = parser.parse_args()
    if args.harmony:
        HARMONY = args.harmony.resolve()
        if not HARMONY.is_file():
            parser.error(f'Harmony DLL not found: {HARMONY}')
    unittest.main(argv=[sys.argv[0]], verbosity=2)
