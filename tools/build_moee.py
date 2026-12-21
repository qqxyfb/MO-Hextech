"""Build the in-tree MOEE companion and package fixed release bundles."""
import argparse
import datetime
import hashlib
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
RELEASE = ROOT / "build" / "release"
ART = RELEASE / "artifacts" / "integrated"
MOEE_SRC = ROOT / "third_party" / "moee"
DEFAULT_MINGW = r"C:\Tools\msys64\mingw32\bin"
LOCAL_MINGW = Path.home() / ".h3caiwork" / "binaries" / "mingw-i686" / "mingw32" / "bin"

FORMAL_LABEL = "release"
QA_LABEL = "release-qa"
EXPECTED_ENTRIES = 22
CORE_FILES = (
    "HEXCore.dll", "HEXCore.mix", "HEXCore.ini", "MOExperience.dll", "MOExperience.ini",
    "MOExperienceResources/en-US.ini", "MOExperienceResources/zh-CN.ini",
)
AUDIO_FILES = ("appear_all", "appear_notify", "select_common", "select_rare", "select_epic", "select_prismatic")

# The official distribution calls its launcher Syringe.exe. Keep the
# original MO launcher intact by installing the verified build separately.
LAUNCHER_VERSION = "v0.1.0.4"
LAUNCHER_ZIP = "Syringe-" + LAUNCHER_VERSION + ".zip"
LAUNCHER_HASH = "0cbc8723c7f0c6ba0c91bf6f0cd6945f6afe533b7a60c0c09c625c10bb2d9f88"
LAUNCHER_EXE_HASH = "cda64be81b86d99ebefa4fe21b54bf71158f639f9f4baa9b3c92d9de5f22b972"


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha256_file(path):
    return sha256_bytes(Path(path).read_bytes())


def resolve_mingw(compiler=None):
    candidates = [compiler, os.environ.get("MOE_MINGW"), str(LOCAL_MINGW), DEFAULT_MINGW]
    for candidate in candidates:
        if candidate and (Path(candidate) / "g++.exe").is_file():
            return Path(candidate).resolve()
    raise ValueError("MinGW i686 not found; set MOE_MINGW to its bin directory")


def build(compiler=None):
    if not (MOEE_SRC / "build-full.bat").is_file():
        raise ValueError("third_party/moee is missing; see third_party/README.md")
    exports = ART.parent / "integrated-exports.txt"
    if not exports.is_file() or "HX_GetDisplayApiV1" not in exports.read_text(errors="ignore"):
        raise ValueError("Build a compatible HEXCore first (run tools\\build_runtime.cmd)")
    compiler = resolve_mingw(compiler)
    gcc = compiler / "g++.exe"
    machine = subprocess.check_output([gcc, "-dumpmachine"]).strip()
    if machine != b"i686-w64-mingw32":
        raise ValueError("MOE_MINGW must point to a 32-bit MinGW bin directory")
    dist = MOEE_SRC / "dist"
    dll = dist / "MOExperience.dll"
    before = dll.stat().st_mtime_ns if dll.exists() else None
    (RELEASE / "logs").mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, MOE_MINGW=str(compiler))
    with (RELEASE / "logs" / "moee.log").open("wb") as log:
        subprocess.run(["cmd.exe", "/d", "/c", "build-full.bat"], cwd=MOEE_SRC, env=env,
                       stdout=log, stderr=subprocess.STDOUT, check=True)
    if not dll.is_file() or dll.stat().st_mtime_ns == before:
        raise ValueError("MOEE build did not produce a fresh MOExperience.dll")
    info = subprocess.check_output([compiler / "objdump.exe", "-p", str(dll)])
    (RELEASE / "logs" / "moee-pe.txt").write_bytes(info)
    if not all(token in info for token in (b"pei-i386", b"MOEE_HexDisplayV1", b"SyringeHandshake")):
        raise ValueError("MOEE ABI check failed")
    dependents = ART.parent / "integrated-dependents.txt"
    if b"hexcore.dll" in info.lower() or (
            dependents.is_file() and b"moexperience.dll" in dependents.read_bytes().lower()):
        raise ValueError("Unexpected hard dependency")
    for file in ("MOExperience.dll", "MOExperience.ini", "MOExperienceResources/en-US.ini",
                 "MOExperienceResources/zh-CN.ini"):
        target = ART / file
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(dist / file, target)
    source = ("third_party/moee\n"
              "upstream=MagicShiba/MO_ExperienceEnhancements v1.05.796 "
              "a529eeea932ac778df6b30516fe3b068926833ac\n"
              "modified=in-tree\n").encode()
    (RELEASE / "logs" / "moee-source.txt").write_bytes(
        source + subprocess.check_output([gcc, "--version"]))
    print("Built MOEE into", ART.relative_to(ROOT))


def launcher_files(out):
    archive = out / LAUNCHER_ZIP
    if not archive.exists():
        preset = []
        if os.environ.get("HEX_SYRINGE_ZIP"):
            preset.append(Path(os.environ["HEX_SYRINGE_ZIP"]))
        preset.append(ROOT / "build" / "cache" / LAUNCHER_ZIP)
        for candidate in preset:
            if candidate.is_file():
                shutil.copyfile(candidate, archive)
                break
    if not archive.exists():
        with tempfile.TemporaryDirectory(dir=out) as temp:
            candidate = Path(temp) / LAUNCHER_ZIP
            subprocess.run(["gh", "release", "download", LAUNCHER_VERSION, "--repo",
                            "Phobos-developers/SyringeEx", "--pattern", LAUNCHER_ZIP,
                            "--output", str(candidate)], check=True)
            if sha256_file(candidate) != LAUNCHER_HASH:
                raise ValueError("Unexpected SyringeEx download")
            candidate.replace(archive)
    if sha256_file(archive) != LAUNCHER_HASH:
        raise ValueError("SyringeEx archive checksum mismatch: " + str(archive))
    with zipfile.ZipFile(archive) as upstream:
        exe = upstream.read("Syringe.exe")
        if sha256_bytes(exe) != LAUNCHER_EXE_HASH:
            raise ValueError("Unexpected SyringeEx executable")
        return {"SyringeEx.exe": exe,
                "MO-Hextech/SyringeEx/LICENSE": upstream.read("LICENSE"),
                "MO-Hextech/SyringeEx/NOTICE.txt": (ROOT / "config/overlay/SyringeEx-NOTICE.txt").read_bytes()}


def package(label, ini_path=None):
    """Build a ZIP that can be extracted directly beside MentalOmegaClient.exe."""
    if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_.-]{0,60}", label):
        raise ValueError("Invalid package label")
    if ini_path is None:
        ini_path = ART / "HEXCore.ini"
    else:
        ini_path = Path(ini_path)
        if not ini_path.is_absolute():
            ini_path = ROOT / ini_path
    if not ini_path.is_file():
        raise ValueError("HEXCore.ini not found: " + str(ini_path))
    ini_bytes = ini_path.read_bytes()
    ini_hash = sha256_bytes(ini_bytes)
    # Explicitly switch the shared artifact INI before packaging so each bundle
    # embeds the exact configuration it was requested with.
    ART.mkdir(parents=True, exist_ok=True)
    (ART / "HEXCore.ini").write_bytes(ini_bytes)
    if sha256_file(ART / "HEXCore.ini") != ini_hash:
        raise ValueError("Failed to switch artifact HEXCore.ini")
    bundle = RELEASE / ("MO-Hextech-" + label + ".zip")
    entries = {f: ART / f for f in CORE_FILES}
    for sound in AUDIO_FILES:
        path = "MO-Hextech/Audio/" + sound + ".wav"
        entries[path] = ART / path
    client = "Resources/ClientDefinitions.ini"
    entries[client] = ROOT / "config/overlay" / client
    # Keep generic license and manifest names out of the game's root.
    entries.update({"MO-Hextech/README.md": ROOT / "docs/27_MOEE整合与显示接口.md",
                    "MO-Hextech/LICENSE": ROOT / "LICENSE", "MO-Hextech/COPYING": ROOT / "COPYING",
                    "MO-Hextech/MOEE-version.txt": RELEASE / "logs/moee-source.txt"})
    missing = [str(source) for source in entries.values() if not source.is_file()]
    if missing:
        raise ValueError("Missing package input: " + ", ".join(missing))
    files = {path: source.read_bytes() for path, source in entries.items()}
    files.update(launcher_files(RELEASE))
    settings = files[client].splitlines()
    for line in (b"GameLauncherExecutableName=SyringeEx.exe",
                 b'ExtraCommandLineParams= --args="-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:255" --nodetach'):
        key = line.split(b"=", 1)[0] + b"="
        if [s for s in settings if s.startswith(key)] != [line]:
            raise ValueError("Unexpected launcher settings in " + client)
    if sha256_bytes(files["HEXCore.ini"]) != ini_hash:
        raise ValueError("Packaged HEXCore.ini differs from requested source")
    if len(files) + 1 != EXPECTED_ENTRIES:
        raise ValueError("Unexpected package entry count: " + str(len(files) + 1))
    hashes = [sha256_bytes(data) + "  " + path for path, data in files.items()]
    files["MO-Hextech/SHA256SUMS"] = ("\n".join(hashes) + "\n").encode()
    with zipfile.ZipFile(bundle, "w", zipfile.ZIP_DEFLATED) as z:
        for path, data in files.items():
            z.writestr(path, data)
    digest = sha256_file(bundle)
    verify_bundle(bundle, ini_hash)
    (RELEASE / "logs" / ("package-" + label + ".txt")).write_text(
        "\n".join(("label=" + label,
                   "ini_source=" + str(ini_path),
                   "ini_sha256=" + ini_hash,
                   "zip=" + str(bundle.relative_to(ROOT)),
                   "zip_sha256=" + digest,
                   "entries=" + str(EXPECTED_ENTRIES))) + "\n", encoding="utf-8")
    bundles = sorted(RELEASE.glob("MO-Hextech-*.zip"))
    sums = "".join(f"{sha256_file(item)}  {item.name}\n" for item in bundles)
    (RELEASE / "SHA256SUMS.txt").write_text(sums, encoding="ascii")
    print("Packaged", bundle.relative_to(ROOT), digest, "HEXCore.ini", ini_hash)
    return bundle


def expected_package_paths():
    paths = set(CORE_FILES)
    paths.update("MO-Hextech/Audio/" + sound + ".wav" for sound in AUDIO_FILES)
    paths.update({
        "Resources/ClientDefinitions.ini",
        "MO-Hextech/README.md",
        "MO-Hextech/LICENSE",
        "MO-Hextech/COPYING",
        "MO-Hextech/MOEE-version.txt",
        "SyringeEx.exe",
        "MO-Hextech/SyringeEx/LICENSE",
        "MO-Hextech/SyringeEx/NOTICE.txt",
    })
    return paths


def verify_bundle(bundle, expected_ini_hash):
    with zipfile.ZipFile(bundle) as z:
        names = z.namelist()
        if len(names) != EXPECTED_ENTRIES or len(set(names)) != EXPECTED_ENTRIES:
            raise ValueError(f"{bundle.name}: expected {EXPECTED_ENTRIES} entries, got {len(names)}")
        expected = expected_package_paths()
        actual = set(names) - {"MO-Hextech/SHA256SUMS"}
        if actual != expected:
            missing = sorted(expected - actual)
            extra = sorted(actual - expected)
            raise ValueError(f"{bundle.name}: entry mismatch missing={missing} extra={extra}")
        if "MO-Hextech/SHA256SUMS" not in names:
            raise ValueError(f"{bundle.name}: SHA256SUMS missing")
        sums = z.read("MO-Hextech/SHA256SUMS").decode("ascii").splitlines()
        parsed = {}
        for line in sums:
            digest, path = line.split("  ", 1)
            if path in parsed:
                raise ValueError(f"{bundle.name}: duplicate SHA256SUMS entry {path}")
            parsed[path] = digest
        if set(parsed) != expected:
            raise ValueError(f"{bundle.name}: SHA256SUMS path list mismatch")
        for path, digest in parsed.items():
            if sha256_bytes(z.read(path)) != digest:
                raise ValueError(f"{bundle.name}: SHA256SUMS mismatch for {path}")
        ini_hash = sha256_bytes(z.read("HEXCore.ini"))
        if ini_hash != expected_ini_hash:
            raise ValueError(f"{bundle.name}: HEXCore.ini hash mismatch {ini_hash} != {expected_ini_hash}")
        for dll in ("HEXCore.dll", "MOExperience.dll"):
            if not is_pe32(z.read(dll)):
                raise ValueError(f"{bundle.name}: {dll} is not 32-bit PE")
    return ini_hash


def is_pe32(data):
    if len(data) < 0x40 or data[:2] != b"MZ":
        return False
    offset = struct.unpack_from("<I", data, 0x3C)[0]
    if offset + 6 > len(data) or data[offset:offset + 4] != b"PE\0\0":
        return False
    machine = struct.unpack_from("<H", data, offset + 4)[0]
    return machine == 0x14C


def verify_release():
    formal_zip = RELEASE / ("MO-Hextech-" + FORMAL_LABEL + ".zip")
    qa_zip = RELEASE / ("MO-Hextech-" + QA_LABEL + ".zip")
    formal_ini = ROOT / "config" / "HEXCore.ini"
    qa_ini = RELEASE / "HEXCore-qa.ini"
    for path in (formal_zip, qa_zip, formal_ini, qa_ini):
        if not path.is_file():
            raise ValueError("Missing release input: " + str(path))
    formal_hash = sha256_file(formal_ini)
    qa_hash = sha256_file(qa_ini)
    rows = []
    for bundle, expected_hash, label in (
            (formal_zip, formal_hash, "formal"), (qa_zip, qa_hash, "qa")):
        ini_hash = verify_bundle(bundle, expected_hash)
        rows.append((label, bundle, sha256_file(bundle), ini_hash))
    if b"MOEE_HexDisplayV1" not in (RELEASE / "logs" / "moee-pe.txt").read_bytes():
        raise ValueError("MOEE_HexDisplayV1 export missing from moee-pe.txt")
    for dll in ("HEXCore.dll", "MOExperience.dll"):
        if not is_pe32((ART / dll).read_bytes()):
            raise ValueError(dll + " is not 32-bit PE")
    now = datetime.datetime.now()
    sums = "".join(f"{digest}  {bundle.name}\n" for _, bundle, digest, _ in rows)
    (RELEASE / "SHA256SUMS.txt").write_text(sums, encoding="ascii")
    lines = [
        "MO-Hextech release manifest",
        "generated=" + now.isoformat(timespec="seconds"),
        f"formal_ini=config/HEXCore.ini sha256={formal_hash}",
        f"qa_ini=build/release/HEXCore-qa.ini sha256={qa_hash}",
        "--- artifacts ---",
    ]
    for name in ("HEXCore.dll", "HEXCore.mix", "MOExperience.dll"):
        lines.append(f"{name} sha256={sha256_file(ART / name)}")
    lines.append("--- packages ---")
    for label, bundle, digest, ini_hash in rows:
        lines.append(f"{bundle.name} sha256={digest} entries={EXPECTED_ENTRIES} "
                     f"ini_sha256={ini_hash} kind={label}")
    manifest = "\n".join(lines) + "\n"
    (RELEASE / "manifest.txt").write_text(manifest, encoding="utf-8")
    history = ROOT / "build" / "history" / now.strftime("%Y%m%d-%H%M%S")
    history.mkdir(parents=True, exist_ok=True)
    (history / "summary.txt").write_text(manifest, encoding="utf-8")
    (history / "SHA256SUMS.txt").write_text(sums, encoding="ascii")
    for label, bundle, digest, ini_hash in rows:
        print(f"[verify] {bundle.relative_to(ROOT)}: {EXPECTED_ENTRIES} entries, SHA256SUMS ok, "
              f"HEXCore.ini sha256={ini_hash}")
    print("[ok] manifest:", (RELEASE / "manifest.txt").relative_to(ROOT))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--mingw", default=None, help="MinGW i686 bin directory (default: MOE_MINGW)")
    parser.add_argument("--package-only", metavar="LABEL",
                        help="Package existing build/release artifacts under this label")
    parser.add_argument("--ini", metavar="PATH",
                        help="HEXCore.ini to embed with --package-only (default: artifact INI)")
    parser.add_argument("--verify-release", action="store_true",
                        help="Verify formal and QA bundles and write manifest")
    args = parser.parse_args()
    try:
        if args.verify_release:
            verify_release()
        elif args.package_only:
            package(args.package_only, args.ini)
        else:
            build(args.mingw)
    except Exception as exc:
        print("ERROR:", exc, file=sys.stderr)
        sys.exit(1)
