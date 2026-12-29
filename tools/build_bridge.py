"""Build the branded GUI, zero-overwrite launcher bridge, x64 native CLR bootstrap and x64 helper.

Outputs default to build/release/bridge (used by tools/make_release.cmd). Supports
--out / --cache overrides for isolated tests without touching build/release.
"""
import argparse
import contextlib
import hashlib
import http.client
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request
import zipfile

for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(errors="replace")

ROOT = Path(__file__).resolve().parents[1]

HARMONY_VERSION = "2.3.3"
HARMONY_NUPKG_NAME = f"lib.harmony.{HARMONY_VERSION}.nupkg"
HARMONY_NUPKG_URL = f"https://api.nuget.org/v3-flatcontainer/lib.harmony/{HARMONY_VERSION}/{HARMONY_NUPKG_NAME}"
HARMONY_NUPKG_SHA256 = "87b63ddb92f04fcb89c30b7ebae473c948dd65e80569eb94aef08b163bc3bf63"
HARMONY_DLL_ENTRY = "lib/net48/0Harmony.dll"
HARMONY_DLL_SHA256 = "498ede1d20a87afaa6c7b1ed5b3beb505b01dc418b952c1be5c322204404b033"

PLAY_EXE = "MO-Hextech-Play.exe"
BRIDGE_OUTPUT_FILES = (
    "HEX.SkirmishBridge.dll",
    "0Harmony.dll",
    "LICENSE-Harmony.txt",
    "HEX.Bootstrap.x64.dll",
    "HEX.LauncherInjector.exe",
)


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha256_file(path):
    return sha256_bytes(Path(path).read_bytes())


def _harmony_openers():
    # Default urlopen honors the Windows registry proxy (urllib.request.getproxies),
    # which can truncate large package bodies. Try a direct connection first, then
    # fall back to the system-proxy opener; every attempt is pinned by SHA-256.
    return [
        ("direct", urllib.request.build_opener(urllib.request.ProxyHandler({}))),
        ("system-proxy", urllib.request.build_opener()),
    ]


def _download_harmony(nupkg, attempts=6):
    openers = _harmony_openers()
    tmp = nupkg.with_name(nupkg.name + ".part")
    errors = []
    for i in range(attempts):
        label, opener = openers[i % len(openers)]
        if tmp.exists():
            tmp.unlink()
        try:
            print(f"[bridge] downloading {HARMONY_NUPKG_URL} (attempt {i + 1}/{attempts}, {label})")
            total = 0
            with opener.open(HARMONY_NUPKG_URL, timeout=120) as resp:
                cl = resp.headers.get("Content-Length") if hasattr(resp, "headers") else None
                with tmp.open("wb") as out:
                    while True:
                        chunk = resp.read(65536)
                        if not chunk:
                            break
                        out.write(chunk)
                        total += len(chunk)
            if cl and cl.isdigit() and total != int(cl):
                raise http.client.IncompleteRead(b"", int(cl) - total)
            digest = sha256_file(tmp)
            if digest != HARMONY_NUPKG_SHA256:
                raise ValueError(f"SHA-256 mismatch: got {digest}")
            tmp.replace(nupkg)
            return
        except (http.client.HTTPException, OSError, ValueError) as exc:
            errors.append(f"{label} attempt {i + 1}: {type(exc).__name__} {exc}")
            print(f"[bridge] download attempt {i + 1} failed: {type(exc).__name__}: {exc}")
            if tmp.exists():
                tmp.unlink()
            if i + 1 < attempts:
                time.sleep(min(2.0, 0.5 * (i + 1)))
    raise RuntimeError("Harmony package download failed after retries:\n" + "\n".join(errors))


def ensure_harmony(cache_dir, work_dir):
    """Return (harmony_dll_path, license_bytes) with SHA-256 verification and build/cache persistence."""
    cache_dir = Path(cache_dir)
    cache_dir.mkdir(parents=True, exist_ok=True)
    nupkg = cache_dir / HARMONY_NUPKG_NAME
    if nupkg.exists() and sha256_file(nupkg) != HARMONY_NUPKG_SHA256:
        print(f"[bridge] removing corrupt cached Harmony package: {nupkg}")
        nupkg.unlink()
    if not nupkg.exists():
        _download_harmony(nupkg)
    with zipfile.ZipFile(nupkg) as z:
        dll_bytes = z.read(HARMONY_DLL_ENTRY)
        license_bytes = z.read("LICENSE")
    if sha256_bytes(dll_bytes) != HARMONY_DLL_SHA256:
        raise ValueError("Extracted 0Harmony.dll SHA-256 mismatch")
    out_harmony = Path(work_dir) / "0Harmony.dll"
    out_harmony.write_bytes(dll_bytes)
    return out_harmony, license_bytes


def find_csharp_compiler():
    """Prefer VS Roslyn compiler (modern syntax tolerant); fall back to framework compiler (C#5 subset OK)."""
    candidates = []
    vs_root = os.environ.get("HEX_VS_ROOT")
    roots = []
    if vs_root:
        roots.append(Path(vs_root))
    pf = Path(os.environ.get("ProgramFiles", r"C:\Program Files"))
    for vs_dir in (pf / "Microsoft Visual Studio", Path(r"C:\Program Files (x86)\Microsoft Visual Studio")):
        if vs_dir.is_dir():
            roots.extend(vs_dir.glob("20*/*"))
    for r in roots:
        roslyn = r / "MSBuild" / "Current" / "Bin" / "Roslyn"
        candidates.extend(sorted(roslyn.glob("csc.exe")))
    for c in candidates:
        if c.is_file():
            return str(c)
    fw = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "Microsoft.NET" / "Framework64" / "v4.0.30319" / "csc.exe"
    if fw.is_file():
        return str(fw)
    raise FileNotFoundError("No C# compiler found (neither Roslyn nor Framework csc)")


def find_msvc_x64_direct():
    """Return (cl_exe_path, env_dict) for x64 native target from PortableBuildTools or env INCLUDE/LIB."""
    vs_roots = []
    env_root = os.environ.get("HEX_VS_ROOT")
    if env_root:
        vs_roots.append(Path(env_root))
    pf = Path(os.environ.get("ProgramFiles", r"C:\Program Files"))
    pf86 = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"))
    for base in (pf86 / "Microsoft Visual Studio", pf / "Microsoft Visual Studio"):
        if base.is_dir():
            vs_roots.extend(sorted(base.glob("20*/*"), reverse=True))

    sdk_candidates = [pf86 / "Windows Kits" / "10", pf / "Windows Kits" / "10"]
    if os.environ.get("WindowsSdkDir"):
        sdk_candidates.insert(0, Path(os.environ["WindowsSdkDir"]))

    for root in vs_roots:
        vc_tools = root / "VC" / "Tools" / "MSVC"
        if not vc_tools.is_dir():
            continue
        sdk_root = None
        sdk_vers = []
        for candidate in [root / "Windows Kits" / "10", *sdk_candidates]:
            if not (candidate / "Include").is_dir() or not (candidate / "Lib").is_dir():
                continue
            sdk_vers = sorted([p for p in (candidate / "Include").iterdir()
                               if p.is_dir() and (candidate / "Lib" / p.name / "um" / "x64" / "kernel32.lib").is_file()],
                              key=lambda p: p.name, reverse=True)
            if sdk_vers:
                sdk_root = candidate
                break
        if sdk_root is None:
            continue
        sdk_ver = sdk_vers[0].name
        for ver_dir in sorted([p for p in vc_tools.iterdir() if p.is_dir()], reverse=True):
            cl_exe = ver_dir / "bin" / "Hostx64" / "x64" / "cl.exe"
            link_exe = ver_dir / "bin" / "Hostx64" / "x64" / "link.exe"
            msvc_lib = ver_dir / "lib" / "x64"
            if not (cl_exe.is_file() and link_exe.is_file() and msvc_lib.is_dir()):
                continue
            inc_dirs = [
                str(ver_dir / "include"),
                str(sdk_root / "Include" / sdk_ver / "ucrt"),
                str(sdk_root / "Include" / sdk_ver / "um"),
                str(sdk_root / "Include" / sdk_ver / "shared"),
            ]
            lib_dirs = [
                str(msvc_lib),
                str(sdk_root / "Lib" / sdk_ver / "ucrt" / "x64"),
                str(sdk_root / "Lib" / sdk_ver / "um" / "x64"),
            ]
            bin_dir = str(ver_dir / "bin" / "Hostx64" / "x64")
            env = dict(os.environ)
            env["INCLUDE"] = ";".join(inc_dirs)
            env["LIB"] = ";".join(lib_dirs)
            env["PATH"] = bin_dir + os.pathsep + str(sdk_root / "bin" / sdk_ver / "x64") + os.pathsep + env.get("PATH", "")
            env["VSCMD_ARG_TGT_ARCH"] = "x64"
            env["VSCMD_ARG_HOST_ARCH"] = "x64"
            return str(cl_exe), env
    return None


def find_mingw64_gpp():
    """Locate a 64-bit MinGW-w64 g++ (x86_64 target) for zero-redistributable x64 DLL builds."""
    candidates = []
    for env_key in ("HEX_MINGW64", "MINGW64"):
        v = os.environ.get(env_key)
        if v:
            p = Path(v)
            candidates.extend([p, p / "bin"] if p.is_dir() else [])
    home_tools = Path.home() / ".h3caiwork" / "binaries"
    candidates.extend([home_tools / "w64devkit" / "w64devkit" / "bin", home_tools / "w64devkit" / "bin"])
    which_gpp = shutil.which("x86_64-w64-mingw32-g++")
    if which_gpp:
        candidates.append(Path(which_gpp).parent)

    for d in candidates:
        for name in ("x86_64-w64-mingw32-g++.exe", "g++.exe"):
            gpp = Path(d) / name
            if not gpp.is_file():
                continue
            check = subprocess.run([str(gpp), "-dumpmachine"], capture_output=True, text=True, stdin=subprocess.DEVNULL)
            if check.stdout.strip() == "x86_64-w64-mingw32":
                return str(gpp)
    return None


def find_vc_x64_env_script(work_dir):
    """Create a temporary .cmd that prepares an x64 MSVC environment and echoes READY."""
    vs_root_env = os.environ.get("HEX_VS_ROOT")
    candidates = []
    if vs_root_env:
        candidates.append(Path(vs_root_env))
    pf86 = os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")
    loc = Path(pf86) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if loc.is_file():
        out = subprocess.run([str(loc), "-latest", "-products", "*",
                              "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                              "-property", "installationPath"],
                             capture_output=True, text=True, stdin=subprocess.DEVNULL)
        for line in out.stdout.splitlines():
            if line.strip():
                candidates.insert(0, Path(line.strip()))

    for root in candidates:
        # PortableBuildTools layout (devcmd.bat + local Windows Kits with x64 tools/libs).
        devcmd = root / "devcmd.bat"
        if devcmd.is_file():
            script = work_dir / "msvc64_env.cmd"
            script.write_text(
                "@echo off\r\n"
                f'call "{devcmd}" >nul\r\n'
                'if not exist "%VCToolsInstallDir%\\bin\\Hostx64\\x64\\cl.exe" exit /b 1\r\n'
                'set "VSCMD_ARG_TGT_ARCH=x64"\r\n'
                'set "LIB=%VCToolsInstallDir%\\lib\\x64;%WindowsSDKDir%\\Lib\\%WindowsSDKVersion%\\ucrt\\x64;%WindowsSDKDir%\\Lib\\%WindowsSDKVersion%\\um\\x64"\r\n'
                'set "PATH=%VCToolsInstallDir%\\bin\\Hostx64\\x64;%WindowsSDKDir%\\bin\\%WindowsSDKVersion%\\x64;%PATH%"\r\n'
                "cl /nologo /help >nul 2>&1\r\n"
                "if errorlevel 1 exit /b 1\r\n"
                "exit /b 0\r\n",
                encoding="ascii",
            )
            check = subprocess.run(["cmd.exe", "/d", "/c", str(script)],
                                   capture_output=True, text=True, stdin=subprocess.DEVNULL)
            if check.returncode == 0:
                return script
        # Standard Visual Studio vcvars64.bat (must be non-empty).
        vc64 = root / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
        if vc64.is_file() and vc64.stat().st_size > 0:
            script = work_dir / "msvc64_env.cmd"
            script.write_text(
                "@echo off\r\n"
                f'call "{vc64}" >nul\r\n'
                "exit /b 0\r\n",
                encoding="ascii",
            )
            check = subprocess.run(["cmd.exe", "/d", "/c", str(script)],
                                   capture_output=True, text=True, stdin=subprocess.DEVNULL)
            if check.returncode == 0:
                return script
    raise FileNotFoundError("No x64 MSVC environment found (need PortableBuildTools x64 tools or VS vcvars64.bat)")


def run_cmd_script(env_script, command_line, log_lines):
    wrapper = env_script.parent / ("run_" + str(abs(hash(command_line))) + ".cmd")
    wrapper.write_text(
        "@echo off\r\n"
        f'call "{env_script}" >nul\r\n'
        "if errorlevel 1 exit /b 90\r\n"
        f"{command_line}\r\n",
        encoding="ascii",
    )
    proc = subprocess.run(["cmd.exe", "/d", "/c", str(wrapper)],
                          capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
    log_lines.append(f"$ {command_line}\n{proc.stdout}\n{proc.stderr}\n")
    if proc.returncode != 0:
        raise RuntimeError(f"Build command failed (exit {proc.returncode}):\n{proc.stdout}\n{proc.stderr}")


def pe_info(path):
    """Return (machine, has_clr, is_dll) from a PE file."""
    data = Path(path).read_bytes()
    if data[:2] != b"MZ":
        raise ValueError(f"Not MZ PE: {path}")
    off = struct.unpack_from("<I", data, 0x3C)[0]
    if data[off:off + 4] != b"PE\0\0":
        raise ValueError(f"Bad PE signature: {path}")
    machine = struct.unpack_from("<H", data, off + 4)[0]
    characteristics = struct.unpack_from("<H", data, off + 22)[0]
    opt = off + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    dir_base = opt + (112 if magic == 0x20B else 96)
    com_rva = struct.unpack_from("<I", data, dir_base + 14 * 8)[0]
    is_dll = bool(characteristics & 0x2000)
    return machine, com_rva != 0, is_dll


@contextlib.contextmanager
def ascii_staging_dir():
    """Yield an ASCII-only temporary directory (MinGW and ASCII .cmd wrappers cannot open U+200C paths)."""
    candidates = [None, Path(r"C:\ProgramData"), Path(os.environ.get("SystemRoot", r"C:\Windows")) / "Temp"]
    for base in candidates:
        try:
            with tempfile.TemporaryDirectory(prefix="hex_boot_", dir=str(base) if base else None) as d:
                if str(Path(d)).isascii():
                    yield Path(d)
                    return
        except PermissionError:
            continue
    raise RuntimeError("No writable ASCII temporary directory available for bootstrap compilation")


def build_bootstrap(stage, log_lines):
    """Compile bootstrap.cpp inside an ASCII staging dir; try MinGW then MSVC and copy nothing on failure."""
    stage = Path(stage)
    boot_src = stage / "bootstrap.cpp"
    shutil.copyfile(ROOT / "src" / "launcher_bootstrap" / "bootstrap.cpp", boot_src)
    boot_out = stage / "HEX.Bootstrap.x64.dll"
    boot_obj = stage / "bootstrap.obj"
    failures = []

    def clean_native_outputs():
        for f in (boot_out, boot_obj):
            if f.exists():
                f.unlink()

    gpp = find_mingw64_gpp()
    if gpp is not None:
        args = [gpp, "-std=c++17", "-O2", "-fno-builtin", "-fno-devirtualize", "-fno-devirtualize-speculatively",
                "-shared", "-static", "-static-libgcc", "-static-libstdc++",
                "-Wl,--strip-all", "-o", str(boot_out), str(boot_src), "-lkernel32"]
        log_lines.append(f"x64_mingw_gpp={gpp}\n")
        proc = subprocess.run(args, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
        log_lines.append(f"$ {' '.join(args)}\n{proc.stdout}\n{proc.stderr}\n")
        if proc.returncode == 0 and boot_out.is_file():
            return boot_out
        failures.append(f"MinGW g++ exit={proc.returncode}:\n{proc.stdout}\n{proc.stderr}")
        print("[bridge] MinGW bootstrap compile failed; trying MSVC x64 fallback")

    cl_args = ["/nologo", "/std:c++17", "/EHsc", "/O2", "/GS-", "/Oi-", "/LD", str(boot_src),
               f"/Fo{boot_obj}", f"/Fe{boot_out}", "/link", "/INCREMENTAL:NO",
               "/NODEFAULTLIB", "/ENTRY:DllMain", "kernel32.lib"]
    clean_native_outputs()
    direct = find_msvc_x64_direct()
    if direct is not None:
        cl_exe, msvc_env = direct
        proc = subprocess.run([cl_exe, *cl_args], capture_output=True, text=True, errors="replace",
                              env=msvc_env, stdin=subprocess.DEVNULL, cwd=str(stage))
        log_lines.append(f"$ {cl_exe} {' '.join(cl_args)}\n{proc.stdout}\n{proc.stderr}\n")
        if proc.returncode == 0 and boot_out.is_file():
            return boot_out
        failures.append(f"MSVC cl exit={proc.returncode}:\n{proc.stdout}\n{proc.stderr}")
    else:
        try:
            env_script = find_vc_x64_env_script(stage)
            cmd = "cl " + " ".join(f'"{a}"' if " " in a else a for a in cl_args)
            run_cmd_script(env_script, cmd, log_lines)
            if boot_out.is_file():
                return boot_out
            failures.append("MSVC env-script compile reported success but produced no DLL")
        except Exception as exc:
            failures.append(f"MSVC env-script failed: {exc}")

    raise RuntimeError("x64 bootstrap compile failed with both MinGW and MSVC:\n" + "\n\n".join(failures))


def launcher_metadata(target, version, include_paths=True):
    import re
    import build_moee as bundle
    number = r'(?:0|[1-9][0-9]{0,7})'
    if version != 'dev' and not re.fullmatch(fr'v{number}\.{number}\.{number}(?:-beta\.{number})?', version):
        raise ValueError('Expected vX.Y.Z or vX.Y.Z-beta.N in VERSION')
    attribute = f'[assembly:System.Reflection.AssemblyInformationalVersion("{version}")]\n'
    if not include_paths:
        target.write_text(attribute, encoding='ascii')
        return
    paths = sorted(bundle.expected_package_paths() | {'MO-Hextech/SHA256SUMS'})
    assert len(paths) == bundle.EXPECTED_ENTRIES
    for path in paths:
        bundle.check_safe_relative_path(path)
    target.write_text(attribute +
                      'internal static class Package { internal static readonly string[] Paths = {\n'
                      + ''.join(f'"{p}",\n' for p in paths) + '}; }', encoding='ascii')


def build(out_dir=None, cache_dir=None, no_test_mode=False, release=False):
    out = Path(out_dir) if out_dir else ROOT / "build" / "release" / "bridge"
    out.mkdir(parents=True, exist_ok=True)
    cache = Path(cache_dir) if cache_dir else ROOT / "build" / "cache"
    log_dir = out.parent / "logs" if out.parent.name == "release" else out / "logs"
    log_dir.mkdir(parents=True, exist_ok=True)
    log_lines = []

    harmony_dll, license_bytes = ensure_harmony(cache, out)
    csc = find_csharp_compiler()
    log_lines.append(f"csharp_compiler={csc}\n")
    fw_dir = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "Microsoft.NET" / "Framework64" / "v4.0.30319"
    refs = [
        f"/reference:{harmony_dll}",
        f"/reference:{fw_dir / 'System.dll'}",
        f"/reference:{fw_dir / 'System.Core.dll'}",
    ]

    bridge_src = ROOT / "src" / "launcher_bridge" / "HexBridge.cs"
    status_src = bridge_src.with_name("BridgeStatus.cs")
    bridge_out = out / "HEX.SkirmishBridge.dll"
    defines = [d if d.startswith("/define:") else "/define:" + d
               for d in os.environ.get("HEX_BRIDGE_DEFINES", "").split()]
    if no_test_mode and "/define:HEX_NO_TEST_MODE" not in defines:
        defines.append("/define:HEX_NO_TEST_MODE")
    print("[bridge] test mode control:", "off" if "/define:HEX_NO_TEST_MODE" in defines else "on")
    args = [csc, "/nologo", "/target:library", "/platform:anycpu", "/optimize+", *refs,
            *defines, f"/out:{bridge_out}", str(bridge_src), str(status_src)]
    version = (ROOT / 'VERSION').read_text().strip() if release else 'dev'
    with tempfile.TemporaryDirectory() as td:
        metadata = Path(td) / 'Version.cs'
        launcher_metadata(metadata, version, include_paths=False)
        run_csc_args([*args, '/codepage:65001', str(metadata)], log_lines)

    injector_src = ROOT / "src" / "launcher_injector" / "Program.cs"
    injector_out = out / "HEX.LauncherInjector.exe"
    args = [csc, "/nologo", "/target:exe", "/platform:x64", "/optimize+",
            f"/out:{injector_out}", str(injector_src), str(status_src)]
    run_csc_args(args, log_lines)

    app = ROOT / "src/launcher_app"
    icon = ROOT / "assets/brand/clienticon.ico"
    play = out / PLAY_EXE
    with tempfile.TemporaryDirectory() as td:
        metadata = Path(td) / 'Package.cs'
        launcher_metadata(metadata, version)
        run_csc_args([csc, '/nologo', '/target:winexe', '/platform:x64', '/optimize+', '/langversion:5',
                      '/codepage:65001', '/reference:System.Windows.Forms.dll', '/reference:System.Drawing.dll',
                      '/reference:System.IO.Compression.dll', '/reference:System.Runtime.Serialization.dll',
                      f'/win32icon:{icon}', f'/out:{play}', str(metadata), *map(str, sorted(app.glob('*.cs')))], log_lines)
    if pe_info(play) != (0x8664, True, False):
        raise ValueError("Expected a managed x64 launcher")

    boot_out = out / "HEX.Bootstrap.x64.dll"
    with ascii_staging_dir() as stage:
        build_bootstrap(stage, log_lines)
        shutil.copyfile(stage / "HEX.Bootstrap.x64.dll", boot_out)

    # Clean intermediate files so output folder holds only the bridge files and root GUI launcher.
    for tmp_name in ("bootstrap.obj", "msvc64_env.cmd"):
        f = out / tmp_name
        if f.exists():
            f.unlink()
    for f in out.glob("run_*.cmd"):
        f.unlink()

    (out / "LICENSE-Harmony.txt").write_bytes(license_bytes)

    # Verify output PE targets.
    m, clr, dll = pe_info(bridge_out)
    if not (m == 0x014C and clr and dll):
        raise ValueError("HEX.SkirmishBridge.dll must be AnyCPU .NET DLL")
    m, clr, dll = pe_info(boot_out)
    if not (m == 0x8664 and not clr and dll):
        raise ValueError("HEX.Bootstrap.x64.dll must be native x64 DLL")
    m, clr, dll = pe_info(injector_out)
    if not (m == 0x8664 and clr and not dll):
        raise ValueError("HEX.LauncherInjector.exe must be x64 .NET executable")

    for name in (*BRIDGE_OUTPUT_FILES, PLAY_EXE):
        f = out / name
        if not f.is_file() or f.stat().st_size == 0:
            raise FileNotFoundError(f"Missing bridge output: {f}")
        print(f"[ok] {name} bytes={f.stat().st_size} sha256={sha256_file(f)}")

    (log_dir / "bridge-build.log").write_text("\n".join(log_lines), encoding="utf-8")
    print(f"[ok] bridge outputs written to {out}")
    return out


def run_csc_args(args, log_lines):
    """Run C# compiler directly with a native argument list (subprocess handles quoting)."""
    proc = subprocess.run(args, capture_output=True, text=True, errors="replace", stdin=subprocess.DEVNULL)
    log_lines.append(f"$ {' '.join(args)}\n{proc.stdout}\n{proc.stderr}\n")
    if proc.returncode != 0:
        raise RuntimeError(f"C# compile failed (exit {proc.returncode}):\n{proc.stdout}\n{proc.stderr}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Build MO-Hextech zero-overwrite launcher bridge")
    parser.add_argument("--out", default=None, help="Output directory (default: build/release/bridge)")
    parser.add_argument("--cache", default=None, help="Dependency cache directory (default: build/cache)")
    parser.add_argument("--no-test-mode", action="store_true", help="Build without the test checkbox")
    parser.add_argument('--release', action='store_true', help='Embed VERSION and enable GitHub update checks')
    args = parser.parse_args()
    try:
        build(args.out, args.cache, args.no_test_mode, args.release)
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(1)
