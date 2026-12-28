"""Bridge panel integration test against a DTAClient-named mock host and real Harmony.

Compiles tests/bridge fixtures into a temp directory and loads the compiled
HEX.SkirmishBridge.dll (run python tools/build_bridge.py first). Never touches a game
directory or build/release; all logs, INI files and outputs live in a temp directory.

By default a lightweight test IniFile (tests/bridge/MockIni.cs) is compiled as
Rampastring.Tools.dll so the test runs on any machine with .NET Framework csc. Pass
--tools-dll <path-to-Rampastring.Tools.dll> to run against the game's real IniFile.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_bridge as bb  # noqa: E402

FIXTURES = ROOT / "tests" / "bridge"


def run_checked(args):
    proc = subprocess.run(args, capture_output=True, text=True, errors="replace", timeout=120)
    if proc.returncode != 0:
        raise RuntimeError(f"command failed ({proc.returncode}): {args}\n{proc.stdout}\n{proc.stderr}")
    return proc


def main():
    parser = argparse.ArgumentParser(description="Run launcher bridge integration assertions")
    parser.add_argument("--bridge-dir", default=str(ROOT / "build" / "release" / "bridge"),
                        help="Directory containing compiled HEX.SkirmishBridge.dll and 0Harmony.dll")
    parser.add_argument("--tools-dll", default=None, help="Optional real Rampastring.Tools.dll for real IniFile")
    args = parser.parse_args()

    bridge_src = Path(args.bridge_dir)
    for name in ("HEX.SkirmishBridge.dll", "0Harmony.dll"):
        if not (bridge_src / name).is_file():
            raise FileNotFoundError(f"Missing {bridge_src / name}; run python tools/build_bridge.py first")

    csc = bb.find_csharp_compiler()
    with tempfile.TemporaryDirectory(prefix="mo_hex_panel_test_") as tmp:
        d = Path(tmp)
        refs_ini = []
        if args.tools_dll:
            tools_dll = Path(args.tools_dll).resolve()
            if not tools_dll.is_file():
                raise FileNotFoundError(f"Rampastring.Tools.dll not found: {tools_dll}")
            shutil.copyfile(tools_dll, d / tools_dll.name)
            refs_ini = [f"/reference:{d / tools_dll.name}"]
        else:
            run_checked([csc, "/nologo", "/target:library", f"/out:{d / 'Rampastring.Tools.dll'}", str(FIXTURES / "MockIni.cs")])
            refs_ini = [f"/reference:{d / 'Rampastring.Tools.dll'}"]

        run_checked([csc, "/nologo", "/target:library", f"/out:{d / 'Rampastring.XNAUI.dll'}", str(FIXTURES / "MockXna.cs")])
        xna_ref = f"/reference:{d / 'Rampastring.XNAUI.dll'}"
        run_checked([csc, "/nologo", "/target:library", *refs_ini, xna_ref,
                     f"/out:{d / 'ClientCore.dll'}", str(FIXTURES / "MockCore.cs")])
        core_ref = f"/reference:{d / 'ClientCore.dll'}"
        # Output file is DTAClient.dll so AssemblyName matches real MO ('DTAClient').
        run_checked([csc, "/nologo", "/target:library", *refs_ini, xna_ref,
                     f"/out:{d / 'DTAClient.dll'}", str(FIXTURES / "MockClient.cs")])
        dta_ref = f"/reference:{d / 'DTAClient.dll'}"
        run_checked([csc, "/nologo", "/target:exe", *refs_ini, xna_ref, core_ref, dta_ref,
                     f"/out:{d / 'Runner.exe'}", str(FIXTURES / "Runner.cs"), str(ROOT / "src/launcher_bridge/BridgeStatus.cs")])

        try:
            proc = run_checked([str(d / "Runner.exe"), str(bridge_src.resolve()), str(d / "run")])
        except RuntimeError as exc:
            log_file = d / "run" / "game" / "Bridge" / "bridge.log"
            extra = log_file.read_text(encoding="utf-8", errors="replace") if log_file.is_file() else "<no bridge.log>"
            raise RuntimeError(f"{exc}\n--- bridge.log ---\n{extra}") from exc
        print(proc.stdout.strip())
        print("[ALL OK] bridge panel integration test passed." + (" (real Rampastring.Tools.IniFile)" if args.tools_dll else " (mock IniFile)"))


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(1)
