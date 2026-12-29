"""Offline fixture upgrades. Optional --live checks public metadata without downloading assets."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import time
import zipfile

import build_bridge as bb
import build_moee as bm


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--live', action='store_true')
    args = parser.parse_args()
    csc = bb.find_csharp_compiler()
    app = bb.ROOT / 'src/launcher_app'
    tests = bb.ROOT / 'tests/bridge'
    old, tag = 'v1.0.0-beta.2', 'v1.0.0-beta.10'
    with tempfile.TemporaryDirectory(prefix='hex_update_') as td:
        base = Path(td)
        game = base / '心灵终结 MO'
        metadata = base / 'Package.cs'
        checks = base / 'checks.exe'
        helper = base / 'helper.exe'
        common = [csc, '/nologo', '/platform:x64', '/codepage:65001', '/langversion:5',
                  '/reference:System.IO.Compression.dll', '/reference:System.Runtime.Serialization.dll',
                  '/reference:System.Drawing.dll', '/reference:System.Windows.Forms.dll']
        sources = [str(metadata), *map(str, app.glob('*.cs'))]
        bb.run_csc_args([*common, f'/out:{helper}', str(tests / 'LauncherFixture.cs')], [])

        def payload(version):
            bb.launcher_metadata(metadata, version)
            play = base / bb.PLAY_EXE
            bb.run_csc_args([*common, '/target:winexe', f'/out:{play}', *sources], [])
            files = {name: version.encode() for name in bm.expected_package_paths()}
            files[bb.PLAY_EXE] = play.read_bytes()
            files['MO-Hextech/Bridge/HEX.LauncherInjector.exe'] = helper.read_bytes()
            files['MO-Hextech/SHA256SUMS'] = ''.join(f'{sha(v)}  {k}\n' for k,v in files.items()).encode()
            return files

        before = payload(old)
        after = payload(tag)
        bb.run_csc_args([*common, f'/out:{checks}', '/main:UpdateChecks', *sources, str(tests/'UpdateChecks.cs')], [])
        if args.live:
            subprocess.run([checks, '--live'], cwd=base, check=True, timeout=24)
        before['HEXCore.ini'] = b'customized'
        official = {p: b'official' for p in ['Resources/clientdx.exe', 'MentalOmegaClient.exe', 'gamemd.exe',
                                           'Ares.dll', 'cncnet5.dll', 'cncnet5mo.dll', 'fixture.done']}
        official['Resources/ClientDefinitions.ini'] = b'GameLauncherExecutableName=Syringe.exe\n'
        official['MO-Hextech-Play.cmd'] = b'user-owned script'
        for name, data in {**before, **official}.items():
            path = game / name
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(data)

        def release(v):
            return dict(tag_name=v, assets=[dict(name='MO-Hextech.zip', size=100, digest='sha256:'+'a'*64,
                browser_download_url=f'https://github.com/qqxyfb/MO-Hextech/releases/download/{v}/MO-Hextech.zip')])
        (base/'releases.json').write_text(json.dumps([dict(release('v2.0.0'), draft=True), release(tag), release(old)]))
        archive = base/'fixture.zip'
        for mode, files in [('reject', {**after, '../escape': b'bad'}), ('reject', {**after, 'HEXCore.ini': b'bad'}),
                            ('reject', {**after, 'MO-Hextech-Play.cmd': b'extra'}),
                            ('rollback', after), ('worker', after), ('console', after)]:
            if mode == 'console':
                (game/'fixture.started').unlink()
                for name, data in before.items():
                    (game/name).write_bytes(data)
            with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as z:
                for name, data in files.items():
                    z.writestr(name, data)
            subprocess.run([checks, game, tag, sha(archive.read_bytes()), mode], cwd=base, check=True, timeout=15)
            if mode in ('worker', 'console'):
                until = time.monotonic()+12
                while not (game/'fixture.started').exists() and time.monotonic() < until:
                    time.sleep(.05)
                assert (game/'fixture.started').exists(), 'new launcher did not start mock helper'
                assert any(p.read_bytes() == b'customized' for p in game.glob('MO-Hextech/update-*/backup/HEXCore.ini'))
                time.sleep(.3)
            expected = after if mode in ('worker', 'console') else before
            assert all((game / k).read_bytes() == v for k,v in {**expected, **official}.items())
            assert not (game/'MO-Hextech/update.pending').exists()
            print('[PASS]', mode, 'with unchanged official files')


if __name__ == '__main__':
    main()
