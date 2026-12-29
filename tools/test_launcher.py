"""Exercise the built GUI and preflight in temporary installations with a mock helper only."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

import build_bridge as bb

ROOT = Path(__file__).resolve().parents[1]


def main():
    app = ROOT / "build/release/bridge" / bb.PLAY_EXE
    csc = bb.find_csharp_compiler()
    with tempfile.TemporaryDirectory(prefix="hex_app_") as td:
        base = Path(td)
        game = base / "program Flie" / "心灵终结 MO\u200c"
        bridge = game / "MO-Hextech/Bridge"
        bridge.mkdir(parents=True)
        shutil.copyfile(app, game / app.name)
        fixture = bridge / "HEX.LauncherInjector.exe"
        checks = game / "Checks.exe"
        for target, source, references in [
            (fixture, "LauncherFixture.cs", []),
            (checks, "LauncherChecks.cs", [ROOT / "src/launcher_app/Launch.cs", ROOT / "src/launcher_bridge/BridgeStatus.cs"]),
        ]:
            bb.run_csc_args([csc, "/nologo", "/platform:x64", f"/out:{target}",
                             str(ROOT / "tests/bridge" / source), *map(str, references)], [])
        for path in ("MentalOmegaClient.exe", "gamemd.exe", "Resources/clientdx.exe",
                     "Ares.dll", "cncnet5.dll", "cncnet5mo.dll", "HEXCore.ini", "HEXCore.mix",
                     "MOExperience.ini", "MOExperienceResources/zh-CN.ini", "MOExperienceResources/en-US.ini",
                     "SyringeEx.exe", "HEXCore.syx", "MOExperience.syx", "MO-Hextech/Bridge/0Harmony.dll",
                     "MO-Hextech/Bridge/HEX.SkirmishBridge.dll", "MO-Hextech/Bridge/HEX.Bootstrap.x64.dll"):
            dest = game / path
            dest.parent.mkdir(exist_ok=True)
            dest.write_bytes(b"fixture")
        (game / "Resources/ClientDefinitions.ini").write_bytes(b"[Settings]\r\nGameLauncherExecutableName=SyringeEx.exe\r\n")
        (game / "MO-Hextech-Play.cmd").write_bytes(b"@exit /b 99\r\n")
        hashes = [hashlib.sha256(f.read_bytes()).hexdigest() + "  " + f.relative_to(game).as_posix()
                  for f in game.rglob("*") if f.is_file()]
        (game / "MO-Hextech/SHA256SUMS").write_text("\n".join(hashes), encoding="ascii")
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = subprocess.SW_HIDE
        args = [str(game / app.name)]
        with subprocess.Popen(args, cwd=base, startupinfo=startup, env=dict(os.environ, MO_HEXTECH_OFFLINE='1')) as first:
            try:
                stamp = game / "fixture.started"
                until = time.monotonic() + 10
                while not stamp.exists() and time.monotonic() < until and first.poll() is None:
                    time.sleep(0.02)
                assert stamp.exists(), "GUI did not launch the fixture"
                assert subprocess.run(args, cwd=base, startupinfo=startup, timeout=5).returncode == 12
                (game / "fixture.done").touch()
                assert first.wait(timeout=10) == 0 and stamp.read_bytes() == b""
            finally:
                if first.poll() is None:
                    first.terminate()
        print("[PASS] GUI with SyringeEx and legacy CMD, no prompts, foreign cwd, Unicode and duplicate launch")
        subprocess.run([str(checks)], cwd=base, check=True, timeout=12)


if __name__ == "__main__":
    main()
