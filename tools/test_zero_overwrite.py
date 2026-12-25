"""Isolated zero-overwrite package and uninstall round-trip tests.

Never touches D:\\soft\\Mental Omega, build\\release or the repository's build artifacts:
all packaging inputs/outputs and simulated game directories live in a temp directory.
"""
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_moee as bm  # noqa: E402


def fake_pe32():
    b = bytearray(512)
    b[:2] = b"MZ"
    struct.pack_into("<I", b, 0x3C, 0x80)
    b[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<H", b, 0x84, 0x014C)
    struct.pack_into("<H", b, 0x80 + 22, 0x2102)
    struct.pack_into("<H", b, 0x80 + 24, 0x10B)
    return bytes(b)


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def snapshot_tree(root):
    snap = {}
    for p in sorted(Path(root).rglob("*")):
        if p.is_file():
            snap[p.relative_to(root).as_posix()] = sha256_bytes(p.read_bytes())
    return snap


def test_static_rules():
    expected = bm.expected_package_paths()
    assert len(expected) == 28, f"expected 28 non-SHA256SUMS paths, got {len(expected)}"
    assert bm.EXPECTED_ENTRIES == 29
    for p in expected:
        bm.check_safe_relative_path(p)
        assert not p.startswith("Resources/"), f"package must not contain Resources/ paths: {p}"

    bad_paths = [
        "Resources/ClientDefinitions.ini",
        "Resources/GameOptions.ini",
        "Resources/SkirmishLobby.ini",
        "Resources/clientdx.exe",
        "Resources/Binaries/Windows/ClientCore.dll",
        "MentalOmegaClient.exe",
        "Syringe.exe",
        "gamemd.exe",
        "../escape.dll",
        "MO-Hextech/../../escape.dll",
        "/abs.dll",
        "C:/evil.dll",
        "Resources\\ClientDefinitions.ini",
    ]
    for p in bad_paths:
        try:
            bm.check_safe_relative_path(p)
        except ValueError:
            continue
        raise AssertionError(f"expected check_safe_relative_path to reject {p}")
    print("[PASS] static blacklist, path traversal guards and 28+1=29 entry count")


def test_make_release_script():
    raw = (ROOT / "tools/make_release.cmd").read_bytes()
    assert bm.is_crlf_ascii(raw), "make_release.cmd must be ASCII with CRLF"
    text = raw.decode("ascii")
    last_pos = -1
    for i in range(1, 10):
        token = f"[{i}/9]"
        assert text.count(token) == 1, f"{token} count mismatch in make_release.cmd"
        pos = text.index(token)
        assert pos > last_pos, f"{token} order wrong"
        last_pos = pos
    assert "python tools\\build_bridge.py || goto fail" in text
    assert "pause" in text
    assert "install_bundle" not in text and "D:\\soft" not in text, "make_release.cmd must never install into a game folder"
    print("[PASS] make_release.cmd has ordered [1/9]..[9/9], build_bridge step, pause, ASCII CRLF")


def prepare_isolated_package(base):
    release = base / "release"
    art = release / "artifacts" / "integrated"
    (art / "MOExperienceResources").mkdir(parents=True)
    (release / "logs").mkdir(parents=True)
    (release / "bridge").mkdir(parents=True)

    pe = fake_pe32()
    (art / "HEXCore.dll").write_bytes(pe)
    (art / "MOExperience.dll").write_bytes(pe)
    (art / "HEXCore.mix").write_bytes(b"FAKE_MIX_ARCHIVE")
    (art / "MOExperience.ini").write_bytes(b"[MOExperience]\r\n")
    (art / "MOExperienceResources" / "en-US.ini").write_bytes(b"[en-US]\r\n")
    (art / "MOExperienceResources" / "zh-CN.ini").write_bytes(b"[zh-CN]\r\n")
    for sound in bm.AUDIO_FILES:
        wav_dir = art / "MO-Hextech" / "Audio"
        wav_dir.mkdir(parents=True, exist_ok=True)
        (wav_dir / f"{sound}.wav").write_bytes(b"RIFFFAKEWAVE" + sound.encode("ascii"))

    # Copy real compiled bridge binaries from build/release/bridge (read-only source).
    real_bridge = ROOT / "build" / "release" / "bridge"
    for name in bm.BRIDGE_NAMES:
        src = real_bridge / name
        if not src.is_file():
            raise RuntimeError(f"Missing compiled bridge output {src}; run python tools/build_bridge.py first")
        shutil.copyfile(src, release / "bridge" / name)

    (release / "logs" / "moee-source.txt").write_bytes(b"test-moee-source\n")
    (release / "logs" / "moee-pe.txt").write_bytes(b"Export: MOEE_HexDisplayV1\n")

    # Point build_moee module globals at isolated temp release/ART.
    old_release, old_art = bm.RELEASE, bm.ART
    bm.RELEASE, bm.ART = release, art
    try:
        ini_hash = sha256_bytes((ROOT / "config" / "HEXCore.ini").read_bytes())
        bundle = bm.package()
        # Ensure launcher zip cached into temp release came from preset (not network download).
        assert (release / bm.LAUNCHER_ZIP).is_file(), "SyringeEx zip should be copied into temp RELEASE"
        bm.verify_release()
        assert (release / "SHA256SUMS.txt").is_file()
        manifest = (release / "manifest.txt").read_text(encoding="utf-8")
        assert "--- launcher bridge ---" in manifest
        assert "HEX.Bootstrap.x64.dll sha256=" in manifest
    finally:
        bm.RELEASE, bm.ART = old_release, old_art
    return release / bm.BUNDLE_NAME, ini_hash


def assert_valid_29_zip(bundle, ini_hash):
    with zipfile.ZipFile(bundle) as z:
        names = z.namelist()
        assert len(names) == bm.EXPECTED_ENTRIES == 29, f"zip entry count={len(names)}"
        assert len(set(names)) == 29
        assert "MO-Hextech/SHA256SUMS" in names
        assert "Resources/ClientDefinitions.ini" not in names
        assert not any(n.startswith("Resources/") for n in names), f"unexpected Resources/ entries: {names}"
        # Zero new DLLs in game root: original Syringe.exe FindDLLs("*.dll") must not auto-load Hextech.
        root_dlls = [n for n in names if "/" not in n and n.lower().endswith(".dll")]
        assert root_dlls == [], f"zip must not place any .dll in game root: {root_dlls}"
        assert "MO-Hextech/Runtime/HEXCore.dll" in names
        assert "MO-Hextech/Runtime/MOExperience.dll" in names
        for expected_name in bm.expected_package_paths():
            assert expected_name in names, f"missing {expected_name}"
    return ini_hash


def write_zip_from_dict(path, files):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for k, v in files.items():
            z.writestr(k, v)


def test_package_and_negative_checks(base):
    bundle, ini_hash = prepare_isolated_package(base)
    assert_valid_29_zip(bundle, ini_hash)
    ini_hash_ret = bm.verify_bundle(bundle, ini_hash)
    assert ini_hash_ret == ini_hash
    print("[PASS] isolated package() + verify_bundle() + verify_release() produced 29-entry zero-overwrite zip")

    with zipfile.ZipFile(bundle) as z:
        files = {n: z.read(n) for n in z.namelist()}

    # Negative 1: inject forbidden official file with valid SHA256SUMS -> rejected.
    bad1 = base / "bad_official.zip"
    f1 = dict(files)
    f1["Resources/ClientDefinitions.ini"] = b"[Settings]\r\n"
    payload1 = {k: v for k, v in f1.items() if k != "MO-Hextech/SHA256SUMS"}
    f1["MO-Hextech/SHA256SUMS"] = ("\n".join(f"{sha256_bytes(v)}  {k}" for k, v in payload1.items()) + "\n").encode()
    write_zip_from_dict(bad1, f1)
    try:
        bm.verify_bundle(bad1, ini_hash)
    except ValueError:
        pass
    else:
        raise AssertionError("verify_bundle accepted forbidden Resources/ClientDefinitions.ini")

    # Negative 2: tamper 0Harmony.dll and recompute SHA256SUMS -> Harmony hash check must reject.
    bad2 = base / "bad_harmony.zip"
    f2 = dict(files)
    hb = bytearray(f2["MO-Hextech/Bridge/0Harmony.dll"])
    hb[-1] ^= 0xFF
    f2["MO-Hextech/Bridge/0Harmony.dll"] = bytes(hb)
    payload2 = {k: v for k, v in f2.items() if k != "MO-Hextech/SHA256SUMS"}
    f2["MO-Hextech/SHA256SUMS"] = ("\n".join(f"{sha256_bytes(v)}  {k}" for k, v in payload2.items()) + "\n").encode()
    write_zip_from_dict(bad2, f2)
    try:
        bm.verify_bundle(bad2, ini_hash)
    except ValueError:
        pass
    else:
        raise AssertionError("verify_bundle accepted tampered 0Harmony.dll")

    # Negative 3: corrupted SHA256SUMS entry -> rejected.
    bad3 = base / "bad_sums.zip"
    f3 = dict(files)
    f3["MO-Hextech/SHA256SUMS"] = b"deadbeef  HEXCore.dll\n"
    write_zip_from_dict(bad3, f3)
    try:
        bm.verify_bundle(bad3, ini_hash)
    except ValueError:
        pass
    else:
        raise AssertionError("verify_bundle accepted corrupted SHA256SUMS")
    print("[PASS] negative zip tests rejected forbidden official file, tampered Harmony, bad SHA256SUMS")
    return bundle


def build_official_baseline(game_dir):
    game_dir.mkdir(parents=True, exist_ok=True)
    official = {
        "MentalOmegaClient.exe": b"OFFICIAL_MENTAL_OMEGA_CLIENT_STUB_BYTES",
        "Syringe.exe": b"OFFICIAL_SYRINGE_BYTES",
        "gamemd.exe": b"OFFICIAL_GAMEMD_BYTES",
        "qres.dat": b"OFFICIAL_QRES_BYTES",
        "Ares.dll": b"OFFICIAL_ARES_BYTES",
        "RA2MO.ini": b"[Options]\r\nOfficial=1\r\n",
        "Resources/ClientDefinitions.ini": (
            "[Settings]\r\nGameLauncherExecutableName=Syringe.exe\r\n"
            "ExtraCommandLineParams= -CD -SPEEDCONTROL -LOG -AFFINITY:255\r\n"
        ).encode(),
        "Resources/GameOptions.ini": b"[SkirmishLobby]\r\nCheckBoxes=chkShortGame\r\n",
        "Resources/SkirmishLobby.ini": b"[SkirmishLobby]\r\nSize=1200,710\r\n",
        "Resources/clientdx.exe": b"OFFICIAL_CLIENTDX_BYTES",
        "Resources/Binaries/Windows/ClientCore.dll": b"OFFICIAL_CLIENTCORE_BYTES",
        "INI/MentalOmegaMaps.ini": b"[Maps]\r\nOfficial=1\r\n",
    }
    for rel, data in official.items():
        p = game_dir / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    return snapshot_tree(game_dir)


def run_uninstall_cmd(game_dir):
    cmd_file = game_dir / "MO-Hextech-Uninstall.cmd"
    proc = subprocess.run(
        ["cmd.exe", "/d", "/c", str(cmd_file)],
        cwd=str(game_dir), capture_output=True, text=True, errors="replace",
        stdin=subprocess.DEVNULL, timeout=60,
    )
    return proc


def test_uninstall_round_trip(base, bundle):
    # Scenario A: clean extraction -> runtime logs appear -> run MO-Hextech-Uninstall.cmd -> exact baseline match.
    game_a = base / "sim_game_clean"
    baseline_a = build_official_baseline(game_a)
    with zipfile.ZipFile(bundle) as z:
        for n in z.namelist():
            bm.check_safe_relative_path(n)
        z.extractall(game_a)

    # Check extracting did not alter any baseline file and added exactly the 29 zip entries.
    after_extract = snapshot_tree(game_a)
    for rel, digest in baseline_a.items():
        assert after_extract.get(rel) == digest, f"extraction overwrote official file: {rel}"
    root_dlls_after = sorted(p.name for p in game_a.glob("*.dll"))
    assert root_dlls_after == ["Ares.dll"], f"after extract game root *.dll (Syringe FindDLLs scope) must still be only Ares.dll, got {root_dlls_after}"
    added = set(after_extract) - set(baseline_a)
    assert added == {n for n in bm.expected_package_paths() | {"MO-Hextech/SHA256SUMS"}}, f"unexpected added set: {added}"
    # Official stub double-click still possible: original MentalOmegaClient.exe and ClientDefinitions.ini intact.
    assert (game_a / "MentalOmegaClient.exe").read_bytes() == b"OFFICIAL_MENTAL_OMEGA_CLIENT_STUB_BYTES"

    # Simulate runtime logs written by bridge/bootstrap.
    (game_a / "MO-Hextech" / "Bridge" / "bridge.log").write_text("log line\n", encoding="utf-8")
    (game_a / "MO-Hextech" / "Bridge" / "bootstrap.log").write_text("boot log\n", encoding="utf-8")

    proc = run_uninstall_cmd(game_a)
    if proc.returncode != 0:
        raise AssertionError(f"uninstall failed rc={proc.returncode}\nstdout={proc.stdout}\nstderr={proc.stderr}")
    after_uninstall = snapshot_tree(game_a)
    assert after_uninstall == baseline_a, (
        "directory not restored to exact official baseline!\n"
        f"missing={sorted(set(baseline_a) - set(after_uninstall))}\n"
        f"extra={sorted(set(after_uninstall) - set(baseline_a))}"
    )
    assert not (game_a / "MO-Hextech").exists(), "empty MO-Hextech folder should be removed"
    assert not (game_a / "MOExperienceResources").exists(), "empty MOExperienceResources folder should be removed"
    print("[PASS] uninstall round-trip via MO-Hextech-Uninstall.cmd restored simulated official directory 100% byte-identically (including self-delete and runtime logs)")

    # Scenario B: user-owned extra files inside MO-Hextech are preserved; non-empty folders are never force-deleted.
    game_b = base / "sim_game_userfiles"
    baseline_b = build_official_baseline(game_b)
    with zipfile.ZipFile(bundle) as z:
        z.extractall(game_b)
    (game_b / "MO-Hextech" / "MyNotes.txt").write_text("player notes", encoding="utf-8")
    map_file = game_b / "MO-Hextech" / "CustomMapsBackup" / "my.map"
    map_file.parent.mkdir(parents=True, exist_ok=True)
    map_file.write_text("custom map", encoding="utf-8")
    (game_b / "MOExperienceResources" / "my-extra.ini").write_text("[x]", encoding="ascii")

    proc_b = run_uninstall_cmd(game_b)
    if proc_b.returncode != 0:
        raise AssertionError(f"uninstall (user files case) failed rc={proc_b.returncode}\n{proc_b.stdout}\n{proc_b.stderr}")
    after_b = snapshot_tree(game_b)
    expected_b = dict(baseline_b)
    expected_b["MO-Hextech/MyNotes.txt"] = sha256_bytes(b"player notes")
    expected_b["MO-Hextech/CustomMapsBackup/my.map"] = sha256_bytes(b"custom map")
    expected_b["MOExperienceResources/my-extra.ini"] = sha256_bytes(b"[x]")
    assert after_b == expected_b, f"user files or official files affected: diff={set(after_b.items()) ^ set(expected_b.items())}"
    print("[PASS] uninstall preserves user-owned non-package files and never force-deletes non-empty directories")


def main():
    test_static_rules()
    test_make_release_script()
    with tempfile.TemporaryDirectory(prefix="mo_hex_zero_") as tmp:
        base = Path(tmp)
        bundle = test_package_and_negative_checks(base)
        test_uninstall_round_trip(base, bundle)
    print("[ALL OK] zero-overwrite packaging and uninstall tests passed.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(1)
