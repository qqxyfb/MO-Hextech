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


def package(name):
    out = ROOT / "build" / name
    art = out / "artifacts/integrated"
    bundle = out / ("MO-Hextech-" + name + ".zip")
    entries = {"files/" + f: art / f for f in (
        "HEXCore.dll", "HEXCore.mix", "HEXCore.ini", "MOExperience.dll", "MOExperience.ini",
        "MOExperienceResources/en-US.ini", "MOExperienceResources/zh-CN.ini")}
    entries.update({"check_install.ps1": ROOT / "tools/check_install.ps1",
                    "install_bundle.ps1": ROOT / "tools/install_bundle.ps1",
                    "README.md": ROOT / "docs/27_MOEE整合与显示接口.md",
                    "LICENSE": ROOT / "LICENSE", "COPYING": ROOT / "COPYING",
                    "MOEE-version.txt": out / "logs/moee-source.txt"})
    hashes = []
    with zipfile.ZipFile(bundle, "w", zipfile.ZIP_DEFLATED) as z:
        for path, file in entries.items():
            data = file.read_bytes()
            hashes.append(hashlib.sha256(data).hexdigest() + "  " + path)
            z.writestr(path, data)
        z.writestr("SHA256SUMS", "\n".join(hashes) + "\n")
    print("Verified MOEE companion and packaged", bundle.relative_to(ROOT))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("name")
    parser.add_argument("--mingw", default=os.environ.get("MOE_MINGW", r"C:\Tools\msys64\mingw32\bin"))
    args = parser.parse_args()
    build(args.name, args.mingw)
