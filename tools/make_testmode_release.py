"""Build a test-mode-enabled zero-overwrite bundle without touching build/release.

Test mode is controlled by the bridge macro HEX_NO_TEST_MODE; core and MOEE binaries are
identical to the public build. By default this script reuses existing core/MOEE artifacts
from build/release/artifacts/integrated and only compiles a test-mode bridge into the
separate staging directory. Pass --rebuild-core to run core tests and rebuild HEXCore/MOEE.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import build_bridge as bb  # noqa: E402
import build_moee as bm  # noqa: E402

PUBLIC_RELEASE = ROOT / "build" / "release"
DEFAULT_OUT = ROOT / "build" / "release-testmode"
BUNDLE_NAME = "MO-Hextech-testmode.zip"


def core_inputs_ready():
    art = PUBLIC_RELEASE / "artifacts" / "integrated"
    required = [art / name for name in bm.CORE_FILES if name != "HEXCore.ini"]
    required += [PUBLIC_RELEASE / "logs" / "moee-pe.txt",
                 PUBLIC_RELEASE / "logs" / "moee-source.txt"]
    return all(p.is_file() for p in required)


def rebuild_core():
    for cmd in (
        ["cmd", "/c", "tools\\build_core.cmd"],
        ["cmd", "/c", "tools\\build_runtime.cmd", "integrated"],
        [sys.executable, "tools/build_moee.py"],
    ):
        subprocess.run(cmd, cwd=ROOT, stdin=subprocess.DEVNULL, check=True)


def stage_core_inputs(stage, force_rebuild=False):
    if force_rebuild or not core_inputs_ready():
        print("[testmode] building core tests, HEXCore and MOEE into build/release ...")
        rebuild_core()
    if not core_inputs_ready():
        raise RuntimeError("Core/MOEE build did not produce required artifacts and logs")

    for sub in ("artifacts", "bridge"):
        target = stage / sub
        if target.exists():
            shutil.rmtree(target)
    shutil.copytree(PUBLIC_RELEASE / "artifacts", stage / "artifacts")
    logs = stage / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    for name in ("moee-pe.txt", "moee-source.txt"):
        shutil.copyfile(PUBLIC_RELEASE / "logs" / name, logs / name)


def build_testmode_bridge(bridge_dir):
    saved_defines = os.environ.get("HEX_BRIDGE_DEFINES")
    try:
        tokens = [t for t in (saved_defines or "").split()
                  if t not in ("HEX_NO_TEST_MODE", "/define:HEX_NO_TEST_MODE")]
        if tokens:
            os.environ["HEX_BRIDGE_DEFINES"] = " ".join(tokens)
        else:
            os.environ.pop("HEX_BRIDGE_DEFINES", None)
        bb.build(out_dir=bridge_dir, no_test_mode=False, release=True)
    finally:
        if saved_defines is None:
            os.environ.pop("HEX_BRIDGE_DEFINES", None)
        else:
            os.environ["HEX_BRIDGE_DEFINES"] = saved_defines


def run_bridge_tests(bridge_dir):
    subprocess.run([sys.executable, "tools/test_bridge_panel.py", "--bridge-dir", str(bridge_dir)],
                   cwd=ROOT, check=True)


def package_and_verify(stage):
    saved = (bm.RELEASE, bm.ART, bm.BUNDLE_NAME)
    try:
        bm.RELEASE = stage
        bm.ART = stage / "artifacts" / "integrated"
        bm.BUNDLE_NAME = BUNDLE_NAME
        bundle = bm.package()
        bm.verify_release()
    finally:
        bm.RELEASE, bm.ART, bm.BUNDLE_NAME = saved

    with zipfile.ZipFile(bundle) as z:
        packed = z.read("MO-Hextech/Bridge/HEX.SkirmishBridge.dll")
    if packed != (stage / "bridge" / "HEX.SkirmishBridge.dll").read_bytes():
        raise RuntimeError("Packaged bridge DLL differs from tested test-mode bridge")
    return bundle


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", default=str(DEFAULT_OUT),
                        help="Output directory (default: build/release-testmode)")
    parser.add_argument("--rebuild-core", action="store_true",
                        help="Run core tests and rebuild HEXCore/MOEE even if artifacts exist")
    parser.add_argument("--skip-tests", action="store_true",
                        help="Skip bridge panel integration tests on the test-mode bridge")
    args = parser.parse_args()

    stage = Path(args.out).resolve()
    if stage == PUBLIC_RELEASE.resolve() or PUBLIC_RELEASE.resolve() in stage.parents:
        raise ValueError("--out must be outside build/release so the public bundle is never overwritten")
    stage.mkdir(parents=True, exist_ok=True)

    stage_core_inputs(stage, force_rebuild=args.rebuild_core)
    bridge_dir = stage / "bridge"
    build_testmode_bridge(bridge_dir)
    if not args.skip_tests:
        run_bridge_tests(bridge_dir)
    bundle = package_and_verify(stage)

    digest = bm.sha256_file(bundle)
    print(f"[ok] test-mode bundle: {bundle}")
    print(f"[ok] SHA-256: {digest} (test mode checkbox enabled, default off)")
    print("[note] In LAN/CnCNet, testMode is part of the protocol 10 handshake; "
          "test mode ON requires all players to enable it (public clients ignore host testFlag=1).")


if __name__ == "__main__":
    main()
