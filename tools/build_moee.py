"""Build the approved MOEE companion from a pinned, unmodified checkout."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
PIN = "a529eeea932ac778df6b30516fe3b068926833ac"


def build(name, compiler):
    if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_-]{0,60}", name):
        raise ValueError("Invalid build name")
    out = ROOT / "build" / name
    art = out / "artifacts/integrated"
    if "HX_GetDisplayApiV1" not in (art.parent / "integrated-exports.txt").read_text(errors="ignore"):
        raise ValueError("Build a compatible HEXCore first")
    compiler = Path(compiler).resolve()
    gcc = compiler / "g++.exe"
    if subprocess.check_output([gcc, "-dumpmachine"]).strip() != b"i686-w64-mingw32":
        raise ValueError("MOE_MINGW must point to a 32-bit MinGW bin directory")
    patches = ROOT / "patches/moee"
    with tempfile.TemporaryDirectory(prefix="hxmoee-") as stage:
        src = Path(stage) / "source"
        archive = Path(stage) / "moee.zip"
        subprocess.run(["git", "-C", ROOT / "repos/MOEE", "archive", "-o", archive, PIN], check=True)
        with zipfile.ZipFile(archive) as z:
            z.extractall(src)
        for patch in sorted(patches.glob("*.patch")):
            subprocess.run(["git", "apply", "--whitespace=error", patch], cwd=src, check=True)
        for header in (ROOT / "src/hex/integration/DisplayApi.h", patches / "HexDisplay.h"):
            shutil.copyfile(header, src / "src" / header.name)
        env = dict(os.environ, MOE_MINGW=str(compiler))
        with (out / "logs/moee.log").open("wb") as log:
            subprocess.run(["cmd.exe", "/d", "/c", "build-full.bat"], cwd=src, env=env,
                           stdout=log, stderr=subprocess.STDOUT, check=True)
        dist = src / "dist"
        dll = dist / "MOExperience.dll"
        info = subprocess.check_output([compiler / "objdump.exe", "-p", dll])
        (out / "logs/moee-pe.txt").write_bytes(info)
        if not all(token in info for token in (b"pei-i386", b"MOEE_HexDisplayV1", b"SyringeHandshake")):
            raise ValueError("MOEE ABI check failed")
        if b"hexcore.dll" in info.lower() or b"moexperience.dll" in (art.parent / "integrated-dependents.txt").read_bytes().lower():
            raise ValueError("Unexpected hard dependency")
        for file in ("MOExperience.dll", "MOExperience.ini", "MOExperienceResources/en-US.ini",
                     "MOExperienceResources/zh-CN.ini"):
            (art / file).parent.mkdir(exist_ok=True)
            shutil.copyfile(dist / file, art / file)
        (out / "logs/moee-source.txt").write_bytes(PIN.encode() + b"\n" + subprocess.check_output([gcc, "--version"]))
    package(name)


def package(name, version=None):
    """Build a ZIP that can be extracted directly beside MentalOmegaClient.exe."""
    for label in (name, version or name):
        if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_.-]{0,60}", label):
            raise ValueError("Invalid package label")
    out = ROOT / "build" / name
    art = out / "artifacts/integrated"
    bundle = out / ("MO-Hextech-" + (version or name) + ".zip")
    entries = {f: art / f for f in (
        "HEXCore.dll", "HEXCore.mix", "HEXCore.ini", "MOExperience.dll", "MOExperience.ini",
        "MOExperienceResources/en-US.ini", "MOExperienceResources/zh-CN.ini")}
    client = "Resources/ClientDefinitions.ini"
    entries[client] = ROOT / "config/overlay" / client
    # Keep generic license and manifest names out of the game's root.
    entries.update({"MO-Hextech/README.md": ROOT / "docs/27_MOEE整合与显示接口.md",
                    "MO-Hextech/LICENSE": ROOT / "LICENSE", "MO-Hextech/COPYING": ROOT / "COPYING",
                    "MO-Hextech/MOEE-version.txt": out / "logs/moee-source.txt"})
    files = {path: source.read_bytes() for path, source in entries.items()}
    settings = files[client].splitlines()
    for line in (b"GameLauncherExecutableName=SyringeEx.exe",
                 b'ExtraCommandLineParams= --args="-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:4095" --nodetach'):
        key = line.split(b"=", 1)[0] + b"="
        if [s for s in settings if s.startswith(key)] != [line]:
            raise ValueError("Unexpected launcher settings in " + client)
    hashes = [hashlib.sha256(data).hexdigest() + "  " + path for path, data in files.items()]
    files["MO-Hextech/SHA256SUMS"] = ("\n".join(hashes) + "\n").encode()
    with zipfile.ZipFile(bundle, "w", zipfile.ZIP_DEFLATED) as z:
        for path, data in files.items():
            z.writestr(path, data)
    digest = hashlib.sha256(bundle.read_bytes()).hexdigest()
    (out / "SHA256SUMS.txt").write_text(f"{digest}  {bundle.name}\n", encoding="ascii")
    print("Packaged", bundle.relative_to(ROOT), digest)
    return bundle


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("name")
    parser.add_argument("--mingw", default=os.environ.get("MOE_MINGW", r"C:\Tools\msys64\mingw32\bin"))
    parser.add_argument("--package-only", metavar="VERSION",
                        help="Package existing integrated artifacts under this release version")
    args = parser.parse_args()
    if args.package_only:
        package(args.name, args.package_only)
    else:
        build(args.name, args.mingw)
