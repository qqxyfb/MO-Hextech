"""Build the in-tree MOEE companion and package the single test bundle."""
import argparse
import datetime
import hashlib
import os
from pathlib import Path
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

BUNDLE_NAME = "MO-Hextech.zip"
# 28 payload files + MO-Hextech/SHA256SUMS = 29 entries. Zero official files overwritten.
EXPECTED_ENTRIES = 29
CORE_FILES = (
    "HEXCore.dll", "HEXCore.mix", "HEXCore.ini", "MOExperience.dll", "MOExperience.ini",
    "MOExperienceResources/en-US.ini", "MOExperienceResources/zh-CN.ini",
)
# The two Syringe-hook DLLs are packaged at game root with non-.dll extension (.syx):
# 1) Syringe.exe FindDLLs("*.dll") never matches *.syx, so vanilla launches stay pure with zero root .dll.
# 2) SyringeEx -i= disables the default *.dll scan AND FindDLLs opens/loads cFileName relative to CWD,
#    so subdirectories cannot be used via -i=; the bridge passes -i=Ares.dll -i=cncnet5.dll -i=cncnet5mo.dll
#    plus bare root names HEXCore.syx / MOExperience.syx (verified: .syx recognized and LoadLibraryA loads it).
RUNTIME_DLL_NAMES = ("HEXCore.dll", "MOExperience.dll")
RUNTIME_SYX_NAMES = {"HEXCore.dll": "HEXCore.syx", "MOExperience.dll": "MOExperience.syx"}


def core_zip_path(rel):
    return RUNTIME_SYX_NAMES.get(rel, rel)
AUDIO_FILES = ("appear_all", "appear_notify", "select_common", "select_rare", "select_epic", "select_prismatic")
BRIDGE_NAMES = (
    "HEX.SkirmishBridge.dll",
    "0Harmony.dll",
    "LICENSE-Harmony.txt",
    "HEX.Bootstrap.x64.dll",
    "HEX.LauncherInjector.exe",
)
BRIDGE_ZIP_FILES = tuple("MO-Hextech/Bridge/" + name for name in BRIDGE_NAMES)
PLAY_EXE = "MO-Hextech-Play.exe"
LAUNCH_CMDS = ("MO-Hextech-Uninstall.cmd",)
UNINSTALL_PS1_ZIP = "MO-Hextech/tools/uninstall_bundle.ps1"

HARMONY_DLL_SHA256 = "498ede1d20a87afaa6c7b1ed5b3beb505b01dc418b952c1be5c322204404b033"

# Official MO files that must NEVER appear in the bundle (pure zero-overwrite policy).
FORBIDDEN_OFFICIAL_PATHS = frozenset({
    "Resources/ClientDefinitions.ini",
    "Resources/GameOptions.ini",
    "Resources/SkirmishLobby.ini",
    "Resources/MultiplayerGameLobby.ini",
    "Resources/CnCNetLobby.ini",
    "Resources/DTACnCNetClient.ini",
    "Resources/clientdx.exe",
    "Resources/clientogl.exe",
    "Resources/clientxna.exe",
    "Resources/Binaries/Windows/ClientCore.dll",
    "Resources/Binaries/Windows/ClientGUI.dll",
    "Resources/Binaries/Windows/Rampastring.XNAUI.dll",
    "MentalOmegaClient.exe",
    "Syringe.exe",
    "gamemd.exe",
    "qres.dat",
    "Ares.dll",
})
FORBIDDEN_PREFIXES = ("Resources/Binaries/", "Resources/Binaries")

# The official distribution calls its launcher Syringe.exe. Keep the
# original MO launcher intact by installing the verified build separately.
LAUNCHER_VERSION = "v0.1.0.4"
LAUNCHER_ZIP = "Syringe-" + LAUNCHER_VERSION + ".zip"
LAUNCHER_URL = ("https://github.com/Phobos-developers/SyringeEx/releases/download/"
                + LAUNCHER_VERSION + "/" + LAUNCHER_ZIP)
LAUNCHER_HASH = "0cbc8723c7f0c6ba0c91bf6f0cd6945f6afe533b7a60c0c09c625c10bb2d9f88"
LAUNCHER_EXE_HASH = "cda64be81b86d99ebefa4fe21b54bf71158f639f9f4baa9b3c92d9de5f22b972"


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha256_file(path):
    return sha256_bytes(Path(path).read_bytes())


def display_path(path):
    p = Path(path).resolve()
    try:
        return str(p.relative_to(ROOT))
    except ValueError:
        return str(p)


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
    info = subprocess.check_output([compiler / "objdump.exe", "-p", "dist/MOExperience.dll"], cwd=MOEE_SRC)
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
            preset_path = Path(os.environ["HEX_SYRINGE_ZIP"])
            if not preset_path.is_file():
                raise ValueError("HEX_SYRINGE_ZIP points to a missing file: " + str(preset_path))
            preset.append(preset_path)
        preset.append(ROOT / "build" / "cache" / LAUNCHER_ZIP)
        for candidate in preset:
            if candidate.is_file():
                shutil.copyfile(candidate, archive)
                break
    if not archive.exists():
        print("Downloading SyringeEx " + LAUNCHER_VERSION + " (first build only)...")
        with tempfile.TemporaryDirectory(dir=out) as temp:
            candidate = Path(temp) / LAUNCHER_ZIP
            try:
                subprocess.run(["gh", "release", "download", LAUNCHER_VERSION, "--repo",
                                "Phobos-developers/SyringeEx", "--pattern", LAUNCHER_ZIP,
                                "--output", str(candidate)], check=True, timeout=180)
            except subprocess.TimeoutExpired:
                raise ValueError("SyringeEx download timed out. Download " + LAUNCHER_ZIP +
                                 " manually from " + LAUNCHER_URL + ", then place it in build/cache/"
                                 " or set HEX_SYRINGE_ZIP to its path")
            if sha256_file(candidate) != LAUNCHER_HASH:
                raise ValueError("Unexpected SyringeEx download")
            candidate.replace(archive)
            cache = ROOT / "build" / "cache"
            cache.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(archive, cache / LAUNCHER_ZIP)
    if sha256_file(archive) != LAUNCHER_HASH:
        raise ValueError("SyringeEx archive checksum mismatch: " + str(archive))
    with zipfile.ZipFile(archive) as upstream:
        exe = upstream.read("Syringe.exe")
        if sha256_bytes(exe) != LAUNCHER_EXE_HASH:
            raise ValueError("Unexpected SyringeEx executable")
        return {"SyringeEx.exe": exe,
                "MO-Hextech/SyringeEx/LICENSE": upstream.read("LICENSE"),
                "MO-Hextech/SyringeEx/NOTICE.txt": (ROOT / "config/overlay/SyringeEx-NOTICE.txt").read_bytes()}


def check_safe_relative_path(path):
    """Reject absolute paths, traversal, backslashes misuse and official MO files."""
    p = path.replace("\\", "/")
    if p.startswith("/") or ".." in p.split("/") or ":" in p or p != path:
        raise ValueError(f"Unsafe zip entry path: {path}")
    if p in FORBIDDEN_OFFICIAL_PATHS or p.startswith(FORBIDDEN_PREFIXES):
        raise ValueError(f"Official MO file is forbidden in zero-overwrite bundle: {path}")


def pe_info_bytes(data):
    """Return (machine, has_clr, is_dll) from raw PE bytes."""
    if len(data) < 0x40 or data[:2] != b"MZ":
        raise ValueError("Not an MZ PE file")
    offset = struct.unpack_from("<I", data, 0x3C)[0]
    if offset + 24 > len(data) or data[offset:offset + 4] != b"PE\0\0":
        raise ValueError("Bad PE signature")
    machine = struct.unpack_from("<H", data, offset + 4)[0]
    characteristics = struct.unpack_from("<H", data, offset + 22)[0]
    opt = offset + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    dir_base = opt + (112 if magic == 0x20B else 96)
    if dir_base + 15 * 8 > len(data):
        raise ValueError("Truncated PE optional header")
    com_rva = struct.unpack_from("<I", data, dir_base + 14 * 8)[0]
    is_dll = bool(characteristics & 0x2000)
    return machine, com_rva != 0, is_dll


def is_crlf_ascii(data):
    try:
        data.decode("ascii")
    except UnicodeDecodeError:
        return False
    return data.count(b"\n") == data.count(b"\r\n") and b"\r" not in data.replace(b"\r\n", b"")


def verify_bridge_payloads(files):
    """Validate bridge PE targets, Harmony hash and CRLF/ASCII scripts from a name->bytes map."""
    specs = (
        (PLAY_EXE, (0x8664, True, False)),
        ("MO-Hextech/Bridge/HEX.SkirmishBridge.dll", (0x014C, True, True)),
        ("MO-Hextech/Bridge/HEX.Bootstrap.x64.dll", (0x8664, False, True)),
        ("MO-Hextech/Bridge/HEX.LauncherInjector.exe", (0x8664, True, False)),
    )
    for path, expected_pe in specs:
        pe = pe_info_bytes(files[path])
        if pe != expected_pe:
            raise ValueError(f"{path}: unexpected PE info {pe}, expected {expected_pe}")
    play = files[PLAY_EXE]
    optional = struct.unpack_from("<I", play, 0x3C)[0] + 24
    if struct.unpack_from("<H", play, optional + 68)[0] != 2:
        raise ValueError("Launcher must use the Windows GUI subsystem")
    icon = (ROOT / "assets/brand/clienticon.ico").read_bytes()
    for n in range(struct.unpack_from("<H", icon, 4)[0]):
        length, start = struct.unpack_from("<II", icon, 6 + 16 * n + 8)
        if not length or icon[start:start + length] not in play:
            raise ValueError("Launcher brand icon missing or stale")
    harmony_hash = sha256_bytes(files["MO-Hextech/Bridge/0Harmony.dll"])
    if harmony_hash != HARMONY_DLL_SHA256:
        raise ValueError(f"0Harmony.dll hash mismatch: {harmony_hash}")
    for cmd in LAUNCH_CMDS:
        if not is_crlf_ascii(files[cmd]):
            raise ValueError(f"{cmd} must be ASCII with CRLF line endings")
    if not is_crlf_ascii(files[UNINSTALL_PS1_ZIP]):
        raise ValueError(f"{UNINSTALL_PS1_ZIP} must be ASCII with CRLF line endings")


def package():
    """Build a zero-overwrite ZIP that can be extracted directly beside MentalOmegaClient.exe."""
    ini_path = ROOT / "config" / "HEXCore.ini"
    if not ini_path.is_file():
        raise ValueError("HEXCore.ini not found: " + str(ini_path))
    ini_bytes = ini_path.read_bytes()
    ini_hash = sha256_bytes(ini_bytes)
    ART.mkdir(parents=True, exist_ok=True)
    (ART / "HEXCore.ini").write_bytes(ini_bytes)
    if sha256_file(ART / "HEXCore.ini") != ini_hash:
        raise ValueError("Failed to sync artifact HEXCore.ini")
    bundle = RELEASE / BUNDLE_NAME
    entries = {core_zip_path(f): ART / f for f in CORE_FILES}
    for sound in AUDIO_FILES:
        path = "MO-Hextech/Audio/" + sound + ".wav"
        entries[path] = ART / path
    bridge_dir = RELEASE / "bridge"
    for name in BRIDGE_NAMES:
        entries["MO-Hextech/Bridge/" + name] = bridge_dir / name
    # Keep generic license and manifest names out of the game's root.
    entries.update({"MO-Hextech/README.md": ROOT / "README.md",
                    "MO-Hextech/LICENSE": ROOT / "LICENSE", "MO-Hextech/COPYING": ROOT / "COPYING",
                    "MO-Hextech/MOEE-version.txt": RELEASE / "logs/moee-source.txt",
                    PLAY_EXE: bridge_dir / PLAY_EXE,
                    "MO-Hextech-Uninstall.cmd": ROOT / "tools/launcher/MO-Hextech-Uninstall.cmd",
                    UNINSTALL_PS1_ZIP: ROOT / "tools/uninstall_bundle.ps1"})
    missing = [str(source) for source in entries.values() if not source.is_file()]
    if missing:
        raise ValueError("Missing package input: " + ", ".join(missing))
    for path in entries:
        check_safe_relative_path(path)
    files = {path: source.read_bytes() for path, source in entries.items()}
    files.update(launcher_files(RELEASE))
    for path in files:
        check_safe_relative_path(path)
    if sha256_bytes(files["HEXCore.ini"]) != ini_hash:
        raise ValueError("Packaged HEXCore.ini differs from config/HEXCore.ini")
    if len(files) + 1 != EXPECTED_ENTRIES:
        raise ValueError("Unexpected package entry count: " + str(len(files) + 1))
    verify_bridge_payloads(files)
    hashes = [sha256_bytes(data) + "  " + path for path, data in files.items()]
    files["MO-Hextech/SHA256SUMS"] = ("\n".join(hashes) + "\n").encode()
    with zipfile.ZipFile(bundle, "w", zipfile.ZIP_DEFLATED) as z:
        for path, data in files.items():
            z.writestr(path, data)
    digest = sha256_file(bundle)
    verify_bundle(bundle, ini_hash)
    (RELEASE / "SHA256SUMS.txt").write_text(f"{digest}  {bundle.name}\n", encoding="ascii")
    print("Packaged", display_path(bundle), digest, "HEXCore.ini", ini_hash)
    return bundle


def expected_package_paths():
    """Return the 28 non-SHA256SUMS payload paths (29th entry is MO-Hextech/SHA256SUMS)."""
    paths = {core_zip_path(f) for f in CORE_FILES}
    paths.update("MO-Hextech/Audio/" + sound + ".wav" for sound in AUDIO_FILES)
    paths.update(BRIDGE_ZIP_FILES)
    paths.add(PLAY_EXE)
    paths.update(LAUNCH_CMDS)
    paths.update({
        UNINSTALL_PS1_ZIP,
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
        for name in names:
            check_safe_relative_path(name)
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
        for dll in (core_zip_path("HEXCore.dll"), core_zip_path("MOExperience.dll"), "SyringeEx.exe"):
            if not is_pe32(z.read(dll)):
                raise ValueError(f"{bundle.name}: {dll} is not 32-bit PE")
        verify_bridge_payloads({name: z.read(name) for name in expected_package_paths()})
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
    bundle = RELEASE / BUNDLE_NAME
    ini_path = ROOT / "config" / "HEXCore.ini"
    for path in (bundle, ini_path):
        if not path.is_file():
            raise ValueError("Missing release input: " + str(path))
    ini_hash = verify_bundle(bundle, sha256_file(ini_path))
    if b"MOEE_HexDisplayV1" not in (RELEASE / "logs" / "moee-pe.txt").read_bytes():
        raise ValueError("MOEE_HexDisplayV1 export missing from moee-pe.txt")
    for dll in ("HEXCore.dll", "MOExperience.dll"):
        if not is_pe32((ART / dll).read_bytes()):
            raise ValueError(dll + " is not 32-bit PE")
    digest = sha256_file(bundle)
    (RELEASE / "SHA256SUMS.txt").write_text(f"{digest}  {bundle.name}\n", encoding="ascii")
    lines = [
        "MO-Hextech build manifest",
        "generated=" + datetime.datetime.now().isoformat(timespec="seconds"),
        f"HEXCore.ini sha256={ini_hash}",
        "--- artifacts ---",
    ]
    for name in ("HEXCore.dll", "HEXCore.mix", "MOExperience.dll"):
        lines.append(f"{name} sha256={sha256_file(ART / name)}")
    lines.append("--- launcher bridge ---")
    for name in (*BRIDGE_NAMES, PLAY_EXE):
        lines.append(f"{name} sha256={sha256_file(RELEASE / 'bridge' / name)}")
    lines.append("--- package ---")
    lines.append(f"{bundle.name} sha256={digest} entries={EXPECTED_ENTRIES} ini_sha256={ini_hash}")
    (RELEASE / "manifest.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"[verify] {display_path(bundle)}: {EXPECTED_ENTRIES} entries, SHA256SUMS ok, "
          f"HEXCore.ini sha256={ini_hash}")
    print("[ok] manifest:", display_path(RELEASE / "manifest.txt"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--mingw", default=None, help="MinGW i686 bin directory (default: MOE_MINGW)")
    parser.add_argument("--package-only", action="store_true",
                        help="Package existing build/release artifacts")
    parser.add_argument("--verify-release", action="store_true",
                        help="Verify the bundle and write manifest")
    args = parser.parse_args()
    try:
        if args.verify_release:
            verify_release()
        elif args.package_only:
            package()
        else:
            build(args.mingw)
    except Exception as exc:
        print("ERROR:", exc, file=sys.stderr)
        sys.exit(1)
