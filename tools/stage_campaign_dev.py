"""Stage an all-missions development overlay in build/, without running MO or writing to it.

Run after tools/build_runtime.cmd integrated and tools/test_campaign.cmd.
This is not an installer. No official binaries or game archives are included.
"""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'build/release/artifacts/integrated'
OUT = ROOT / 'build/campaign-dev'
ROSTER = ROOT / 'build/campaign-storage/roster_tests.exe'


def developer_ini(raw):
    expected = b'\nTrialMap=Off'
    if raw.count(expected) != 1:
        raise ValueError('Expected a single TrialMap=Off setting in the ordinary configuration')
    return raw.replace(expected, b'\nTrialMap=All', 1)


def stage():
    raw = (SOURCE / 'HEXCore.ini').read_bytes()
    if raw != (ROOT / 'config/HEXCore.ini').read_bytes():
        raise ValueError('Stale integrated build. Rebuild HEXCore first.')
    if not ROSTER.is_file():
        raise ValueError('Run tools/test_campaign.cmd first.')
    files = {'HEXCore.dll': 'HEXCore.syx', 'HEXCore.mix': 'HEXCore.mix'}
    for name in ('appear_all', 'appear_notify', 'select_common', 'select_rare', 'select_prismatic', 'select_epic'):
        wav = f'MO-Hextech/Audio/{name}.wav'
        files[wav] = wav
    for source in files:
        if not (SOURCE / source).is_file():
            raise FileNotFoundError(SOURCE / source)
    OUT.mkdir(parents=True, exist_ok=True)
    ini = OUT / 'HEXCore.ini'
    ini.write_bytes(developer_ini(raw))
    subprocess.run([ROSTER, ini], cwd=ROOT, check=True)
    for source, dest in files.items():
        path = OUT / dest
        path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(SOURCE / source, path)
        if path.read_bytes() != (SOURCE / source).read_bytes():
            raise OSError(f'Copy validation failed for {dest}')
    print('All-missions development files ready in', OUT)


if __name__ == '__main__':
    stage()
