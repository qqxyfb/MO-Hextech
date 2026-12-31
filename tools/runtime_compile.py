#!/usr/bin/env python3
"""Incremental C++ / Lua / resource build backend for tools/build_runtime.cmd.

Invoked by build_runtime.cmd from inside third_party/starfall with MSVC x86 already
initialized. Keeps .obj reuse safe by:
- full signature hash over compiler flags, toolchain identity, source lists and
  /sourceDependencies capability (any change -> full rebuild),
- per-TU header dependency lists from MSVC /sourceDependencies,
- (mtime_ns, size) metadata snapshots compared against every dependency (catches
  both newer edits and mtime-rewinding operations such as zip extraction),
- atomic invalidation of the state file before building and after any failure,
- compiling only dirty translation units and linking the exact expected object list.

Env inputs (provided by build_runtime.cmd):
  HEX_RT_ROOT, HEX_RT_VENDOR, HEX_RT_BIN, HEX_RT_LOGS, HEX_RT_MODE, HEX_RT_CLEAN,
  HEX_INC, HEX_RUNTIME_FLAGS, starfallModules, HEX_SRC.
Optional: HEX_BUILD_JOBS (default 4, max 16).
"""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

CACHE_SCHEMA = 2
CPP_LINK_FLAGS = ["/INCREMENTAL:NO", "/OPT:REF", "/OPT:NOICF"]
# Put heavy TUs first so worker slots overlap them with smaller modules.
HEAVY_FIRST = ("hexruntime.cpp", "starfall.cpp", "researchui.cpp")


def norm_key(path: str) -> str:
    """Canonical cache key for an existing or future file path on Windows."""
    return os.path.normcase(os.path.normpath(os.path.abspath(path)))


def stat_meta(path: str):
    try:
        st = os.stat(path)
    except OSError:
        return None
    return [st.st_mtime_ns, st.st_size]


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def tree_signature(root: Path, suffixes=None) -> list:
    """Deterministic [(relative_posix_path, sha256)] for files under root."""
    out = []
    if not root.exists():
        return out
    for p in sorted(root.rglob("*"), key=lambda x: x.as_posix().lower()):
        if not p.is_file():
            continue
        if suffixes is not None and p.suffix.lower() not in suffixes:
            continue
        out.append([p.relative_to(root).as_posix(), sha256_file(p)])
    return out


def atomic_write_json(path: Path, data: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, ensure_ascii=False, separators=(",", ":"))
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)


def invalidate_state(state_path: Path) -> None:
    try:
        atomic_write_json(state_path, {"schema": CACHE_SCHEMA, "signature": "__incomplete__"})
    except OSError:
        pass


def read_state(state_path: Path) -> dict:
    try:
        with open(state_path, "r", encoding="utf-8") as f:
            data = json.load(f)
        if isinstance(data, dict):
            return data
    except (OSError, ValueError):
        pass
    return {}


def select_dirty_sources(sources, obj_dir, deps_json_dir, cpp_deps, cpp_meta, current_meta=None):
    """Pure decision function (unit-testable).

    sources: list of (src_arg, src_abs, obj_name)
    cpp_deps: {norm_src_key: [norm_dep_key, ...]}
    cpp_meta: {norm_dep_key: [mtime_ns, size]}
    Returns list of (index, src_arg, obj_path, deps_json_path, reason, trigger_rel).
    """
    dirty = []
    for idx, (src_arg, src_abs, obj_name) in enumerate(sources):
        obj_path = os.path.join(obj_dir, obj_name)
        deps_json_path = os.path.join(deps_json_dir, os.path.splitext(obj_name)[0] + ".deps.json")
        reason = None
        trigger = src_arg
        if not os.path.isfile(obj_path):
            reason = "obj-missing"
        else:
            src_key = norm_key(src_abs)
            deps = cpp_deps.get(src_key)
            if not deps:
                reason = "no-dep-record"
            elif not os.path.isfile(deps_json_path):
                reason = "dep-json-missing"
            else:
                for dep in deps:
                    cur = current_meta.get(dep) if current_meta is not None else stat_meta(dep)
                    if cur is None:
                        reason = "dep-missing"
                        trigger = dep
                        break
                    if cpp_meta.get(dep) != cur:
                        reason = "dep-changed"
                        trigger = dep
                        break
        if reason is not None:
            dirty.append((idx, src_arg, obj_path, deps_json_path, reason, trigger))
    return dirty


def priority_key(item):
    idx, src_arg = item[0], item[1]
    base = os.path.basename(src_arg).lower()
    rank = HEAVY_FIRST.index(base) if base in HEAVY_FIRST else len(HEAVY_FIRST)
    return (rank, idx)


def read_deps_json(deps_json_path: Path, fallback_src_abs: str):
    """Parse MSVC /sourceDependencies output into (dep_keys_sorted, src_key)."""
    with open(deps_json_path, "r", encoding="utf-8-sig") as f:
        payload = json.load(f)
    data = payload.get("Data")
    if isinstance(data, list) and data:
        entry = data[0]
    elif isinstance(data, dict):
        entry = data
    else:
        raise ValueError(f"unexpected sourceDependencies format: {deps_json_path}")
    src_path = entry.get("Source") or fallback_src_abs
    keys = {norm_key(p) for p in ([src_path] + list(entry.get("Includes") or []))}
    return sorted(keys), norm_key(src_path)


def collect_current_meta(cpp_deps, extra_deps=()):
    keys = set(extra_deps)
    for deps in cpp_deps.values():
        keys.update(deps)
    return {k: stat_meta(k) for k in keys}


def run_logged(cmd, cwd, log_path: Path, mode="wb"):
    with open(log_path, mode) as log:
        proc = subprocess.run(cmd, cwd=str(cwd), stdout=log, stderr=subprocess.STDOUT)
    return proc.returncode


def log_tail(log_path: Path, lines=30) -> str:
    try:
        text = log_path.read_text(encoding="utf-8", errors="replace").splitlines()
        return "\n".join(text[-lines:])
    except OSError as exc:
        return f"(unable to read {log_path}: {exc})"


def main() -> int:
    t_start = time.perf_counter()
    root = Path(os.environ["HEX_RT_ROOT"]).resolve()
    vendor = Path(os.environ["HEX_RT_VENDOR"]).resolve()
    bin_arg = os.environ["HEX_RT_BIN"]
    bin_dir = Path(bin_arg).resolve()  # cwd is VENDOR (set by build_runtime.cmd)
    logs = Path(os.environ["HEX_RT_LOGS"]).resolve()
    mode = os.environ.get("HEX_RT_MODE", "integrated")
    clean_req = os.environ.get("HEX_RT_CLEAN", "0") == "1"
    logs.mkdir(parents=True, exist_ok=True)

    cl_exe = shutil.which("cl.exe", path=os.environ.get("PATH"))
    link_exe = shutil.which("link.exe", path=os.environ.get("PATH"))
    if not cl_exe or not link_exe:
        print("[runtime-build] cl.exe or link.exe not found in PATH", file=sys.stderr)
        return 1

    obj_dir = bin_dir / "obj"
    deps_json_dir = obj_dir / "deps"
    lua_out = obj_dir / "lua"
    obj_dir.mkdir(parents=True, exist_ok=True)
    deps_json_dir.mkdir(parents=True, exist_ok=True)

    state_path = bin_dir / "hex_inc_state.json"
    state = {} if clean_req else read_state(state_path)

    # 1. Lua (content-addressed: independent of C++ flags)
    lua_sig_payload = {
        "schema": CACHE_SCHEMA,
        "files": tree_signature(vendor / "references" / "lua", {".c", ".h"}),
        "flags": "/nologo /c /TP /EHsc /O2 /MT /MP /utf-8 /D_CRT_SECURE_NO_WARNINGS",
        "cl": [cl_exe, stat_meta(cl_exe)],
    }
    lua_sig = sha256_bytes(json.dumps(lua_sig_payload, sort_keys=True).encode("utf-8"))
    lua_lib = lua_out / "lua.lib"
    # Preserve historical log filenames (always integrated-*.log, matching original script).
    lua_log = logs / "integrated-lua.log"
    res_log = logs / "integrated-resources.log"
    cl_log = logs / "integrated-cl.log"

    # Require lua.lib and exact expected lua .obj set (no missing or orphan .obj).
    expected_lua_stems = {p.stem.lower() for p in (vendor / "references" / "lua").glob("*.c")}
    existing_lua_objs = {p.stem.lower() for p in lua_out.glob("*.obj")} if lua_out.exists() else set()
    lua_valid = lua_lib.is_file() and lua_out.is_dir() and expected_lua_stems == existing_lua_objs
    lua_rebuilt = False
    if state.get("lua_sig") == lua_sig and lua_valid:
        lua_log.write_text("[skip] lua.lib and Lua objects are up to date.\n", encoding="utf-8")
        print("[lua] skip: lua.lib up to date", flush=True)
    else:
        print("[lua] building Lua static library...", flush=True)
        lua_out.mkdir(parents=True, exist_ok=True)
        for p in list(lua_out.glob("*.obj")) + list(lua_out.glob("*.lib")):
            try:
                p.unlink()
            except OSError:
                pass
        t0 = time.perf_counter()
        lib_exe = shutil.which("lib.exe", path=os.environ.get("PATH"))
        lua_sources = sorted(p.name for p in (vendor / "references" / "lua").glob("*.c"))
        rc_cl = run_logged(
            [cl_exe, "/nologo", "/c", "/TP", "/EHsc", "/O2", "/MT", "/MP", "/utf-8",
             "/D_CRT_SECURE_NO_WARNINGS", "/Fo" + str(lua_out) + "\\"] +
            [r"references\lua\\" + name for name in lua_sources],
            vendor, lua_log, "wb")
        rc_lib = 1
        if rc_cl == 0 and lib_exe:
            lua_objs = [str(lua_out / (Path(name).stem + ".obj")) for name in lua_sources]
            rc_lib = run_logged([lib_exe, "/nologo", "/out:" + str(lua_lib)] + lua_objs,
                                vendor, lua_log, "ab")
        if rc_cl != 0 or rc_lib != 0 or not lua_lib.is_file():
            invalidate_state(state_path)
            print(f"[lua] FAILED (cl={rc_cl}, lib={rc_lib}):\n{log_tail(lua_log)}", file=sys.stderr)
            return (rc_cl or rc_lib) or 1
        lua_rebuilt = True
        print(f"[lua] built in {time.perf_counter() - t0:.2f}s", flush=True)

    # 2. Resources (content-addressed research.res + HEXCore.mix)
    res_sig_payload = {
        "schema": CACHE_SCHEMA,
        "assets": tree_signature(vendor / "assets" / "research"),
        "pack_cpp_sha256": sha256_file(vendor / "tools" / "pack-resources.cpp"),
        "script_sha256": sha256_file(vendor / "tools" / "build-resources.cmd"),
        "rc": shutil.which("rc.exe", path=os.environ.get("PATH")),
    }
    res_sig = sha256_bytes(json.dumps(res_sig_payload, sort_keys=True).encode("utf-8"))
    research_res = obj_dir / "research.res"
    mix_bin = bin_dir / "HEXCore.mix"
    pack_exe = obj_dir / "pack-resources.exe"
    res_valid = research_res.is_file() and mix_bin.is_file() and pack_exe.is_file()
    res_rebuilt = False
    if state.get("res_sig") == res_sig and res_valid:
        res_log.write_text("[skip] HEXCore.mix and research.res are up to date.\n", encoding="utf-8")
        print("[res] skip: HEXCore.mix and research.res up to date", flush=True)
    else:
        print("[res] packing resources...", flush=True)
        t0 = time.perf_counter()
        rc_exe = shutil.which("rc.exe", path=os.environ.get("PATH"))
        pack_obj = obj_dir / "pack-resources.obj"
        mix_tmp = Path(str(mix_bin) + ".tmp")
        rc_rc = run_logged([rc_exe, "/nologo", "/fo", str(research_res), r"assets\research\ui.rc"],
                           vendor, res_log, "wb") if rc_exe else 1
        rc_pack = 1
        if rc_rc == 0:
            rc_pack = run_logged(
                [cl_exe, "/nologo", "/std:c++20", "/EHsc", "/MT", "/utf-8",
                 "/Fo" + str(pack_obj), "/Fe" + str(pack_exe), r"tools\pack-resources.cpp"],
                vendor, res_log, "ab")
        if rc_rc == 0 and rc_pack == 0:
            if mix_tmp.exists():
                mix_tmp.unlink()
            pr = subprocess.run([str(pack_exe), str(mix_tmp)], cwd=str(vendor),
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            with open(res_log, "ab") as log:
                log.write(b"\n--- pack-resources run ---\n")
                log.write(pr.stdout or b"")
            if pr.returncode == 0 and mix_tmp.is_file():
                os.replace(mix_tmp, mix_bin)
            else:
                rc_pack = pr.returncode or 1
        if rc_rc != 0 or rc_pack != 0 or not research_res.is_file() or not mix_bin.is_file():
            invalidate_state(state_path)
            print(f"[res] FAILED (rc={rc_rc}, pack={rc_pack}):\n{log_tail(res_log)}", file=sys.stderr)
            return (rc_rc or rc_pack) or 1
        res_rebuilt = True
        print(f"[res] packed in {time.perf_counter() - t0:.2f}s", flush=True)

    # 3. C++ sources and flags
    hex_inc = os.environ.get("HEX_INC", "/Isrc /I. /I..\\..\\src").split()
    hex_extra = os.environ.get("HEX_RUNTIME_FLAGS", "").split()
    cpp_flags = [
        "/nologo", "/std:c++20", "/EHsc", "/O2", "/MT", "/LD", "/utf-8",
        "/DSYR_VER=2", "/DNOMINMAX", "/D_CRT_SECURE_NO_WARNINGS",
        r"/Ireferences\Phobos\YRpp",
    ] + hex_inc + hex_extra

    star_mods = os.environ.get("starfallModules", "").split()
    src_args = [r"src\Starfall.cpp", r"src\ResearchUI.cpp"] + star_mods + os.environ["HEX_SRC"].split()
    sources = []
    seen_obj_names = set()
    for src_arg in src_args:
        src_abs = os.path.normpath(os.path.join(str(vendor), src_arg))
        obj_name = os.path.splitext(os.path.basename(src_arg))[0] + ".obj"
        if obj_name.lower() in seen_obj_names:
            print(f"[cpp] duplicate object name {obj_name}; cannot map safely", file=sys.stderr)
            return 2
        seen_obj_names.add(obj_name.lower())
        sources.append((src_arg, src_abs, obj_name))
    expected_objs = [os.path.join(str(obj_dir), s[2]) for s in sources]

    # Remove orphan .obj left over from removed sources (never linked, keeps dir tidy).
    expected_lower = {s[2].lower() for s in sources}
    for p in obj_dir.glob("*.obj"):
        if p.name.lower() not in expected_lower:
            try:
                p.unlink()
            except OSError:
                pass

    sig_payload = {
        "schema": CACHE_SCHEMA,
        "mode": mode,
        "cl": [cl_exe, stat_meta(cl_exe)],
        "include_env": os.environ.get("INCLUDE", ""),
        "flags": cpp_flags,
        "src_args": src_args,
        "module_cmd_sha256": sha256_file(vendor / "tools" / "module-sources.cmd"),
        "core_sources_sha256": sha256_file(root / "tools" / "core-sources.txt"),
    }
    signature = sha256_bytes(json.dumps(sig_payload, sort_keys=True).encode("utf-8"))

    sig_changed = state.get("signature") != signature
    if is_full := (clean_req or sig_changed):
        why = "clean requested" if clean_req else ("no valid cache / compile flags or source list changed" if sig_changed else "full")
        dirty_all = [(i, s[0], os.path.join(str(obj_dir), s[2]),
                      str(deps_json_dir / (os.path.splitext(s[2])[0] + ".deps.json")),
                      "full-rebuild", why) for i, s in enumerate(sources)]
        dirty = dirty_all
        print(f"[cpp] full rebuild ({why})", flush=True)
    else:
        cpp_deps = state.get("cpp_deps") or {}
        cpp_meta = state.get("cpp_meta") or {}
        active_keys = {norm_key(s[1]) for s in sources}
        cpp_deps = {k: v for k, v in cpp_deps.items() if k in active_keys}
        cur_meta = collect_current_meta(cpp_deps, [s[1] for s in sources])
        # Map relative path -> human-readable relative path for reason reporting
        dirty_raw = select_dirty_sources(sources, str(obj_dir), str(deps_json_dir), cpp_deps, cpp_meta, cur_meta)
        dirty = []
        for item in dirty_raw:
            idx, src_arg, obj_path, deps_json_path, reason, trigger = item
            trig_disp = trigger
            try:
                if os.path.isabs(trigger):
                    rel = os.path.relpath(trigger, str(root))
                    if not rel.startswith(".."):
                        trig_disp = rel
            except ValueError:
                pass
            dirty.append((idx, src_arg, obj_path, deps_json_path, reason, trig_disp))

    total_tus = len(sources)
    print(f"[cpp] {total_tus} TUs total: {len(dirty)} to compile, {total_tus - len(dirty)} unchanged (skip)", flush=True)
    if dirty and not is_full:
        for item in dirty[:25]:
            print(f"  - {os.path.basename(item[1])}: {item[4]} ({item[5]})", flush=True)
        if len(dirty) > 25:
            print(f"  ... and {len(dirty) - 25} more", flush=True)

    old_cpp_deps = dict(state.get("cpp_deps") or {})
    dirty_reasons = {item[0]: (item[4], item[5]) for item in dirty}

    if dirty:
        # Invalidate on-disk state BEFORE compiling: crash/failure leaves marker so next run is full.
        invalidate_state(state_path)

        # Snapshot deps before compiling to detect files edited mid-build.
        pre_meta = collect_current_meta(old_cpp_deps, [s[1] for s in sources])

        jobs = int(os.environ.get("HEX_BUILD_JOBS", "4") or "4")
        jobs = max(1, min(jobs, 16, (os.cpu_count() or 4)))

        ordered_dirty = sorted(dirty, key=priority_key)
        results = {}  # idx -> (rc, wall, output, obj_path, deps_json_path)
        t0 = time.perf_counter()

        def compile_one(item):
            idx, src_arg, obj_path, deps_json_path = item[0], item[1], item[2], item[3]
            # Ensure no leftover stale obj masks a failed compile.
            try:
                if os.path.exists(obj_path):
                    os.remove(obj_path)
            except OSError:
                pass
            ts = time.perf_counter()
            cmd = [cl_exe] + cpp_flags + ["/c", "/sourceDependencies", deps_json_path, "/Fo" + obj_path, src_arg]
            p = subprocess.run(cmd, cwd=str(vendor), capture_output=True, text=True, errors="replace")
            return idx, p.returncode, time.perf_counter() - ts, (p.stdout or "") + (p.stderr or ""), obj_path, deps_json_path

        print(f"[cpp] compiling {len(ordered_dirty)} files (parallel jobs={jobs})...", flush=True)
        with ThreadPoolExecutor(max_workers=jobs) as pool:
            futures = {pool.submit(compile_one, item): item for item in ordered_dirty}
            done = 0
            for fut in as_completed(futures):
                res = fut.result()
                idx, rc, wall, out, obj_path, deps_json_path = res
                results[idx] = (rc, wall, out, obj_path, deps_json_path)
                done += 1
                name = os.path.basename(sources[idx][0])
                print(f"  [{done}/{len(ordered_dirty)}] {name} ({wall:.1f}s) {'OK' if rc == 0 else 'FAILED rc=' + str(rc)}", flush=True)

        # Write combined cl log in deterministic source order (matches historical log path).
        failed = []
        with open(cl_log, "w", encoding="utf-8", newline="") as log:
            log.write(f"Incremental runtime C++ build (jobs={jobs}, compiled {len(dirty)}/{total_tus}, "
                      f"skipped {total_tus - len(dirty)})\n")
            for idx in sorted(results.keys()):
                rc, wall, out, obj_path, _ = results[idx]
                log.write(f"\n--- [{idx + 1}/{total_tus}] {sources[idx][0]} ({wall:.2f}s, rc={rc}) ---\n")
                log.write(out)
                log.write("\n")
                if rc != 0 or not os.path.isfile(obj_path):
                    failed.append((idx, sources[idx][0], rc, out))

        if failed:
            for idx, sarg, rc, out in failed:
                print(f"[cpp] FAILED {sarg} (rc={rc}):\n{out[-3000:]}", file=sys.stderr)
            invalidate_state(state_path)
            print("[cpp] build aborted; incremental state invalidated (next run will full rebuild)", file=sys.stderr)
            return failed[0][2] or 1

        # Update deps/meta only for successfully compiled TUs, dropping any whose deps changed mid-compile.
        new_cpp_deps = dict(old_cpp_deps)
        # Post-stat all dependencies to compare with pre_meta for mid-build edits
        for item in dirty:
            idx, src_arg, obj_path, deps_json_path = item[:4]
            src_abs = sources[idx][1]
            try:
                deps_keys, src_key = read_deps_json(Path(deps_json_path), src_abs)
            except (OSError, ValueError) as exc:
                print(f"[cpp] cannot read dependency JSON for {src_arg}: {exc}; will recompile next run", file=sys.stderr)
                new_cpp_deps.pop(norm_key(src_abs), None)
                continue
            new_cpp_deps[src_key] = deps_keys
            new_cpp_deps[norm_key(src_abs)] = deps_keys

        post_meta = collect_current_meta(new_cpp_deps)
        # For deps whose metadata changed between pre-compile and post-compile, omit them
        # from final_meta: cpp_meta.get(dep) becomes None != current [mtime,size], so every
        # TU using that dep is guaranteed dirty on the next run (self-healing).
        final_meta = {}
        for k, v in post_meta.items():
            if v is None:
                continue
            if k in pre_meta and pre_meta[k] != v:
                continue
            final_meta[k] = v
        # Only retain TU entries whose deps all have recorded metadata (and include src itself).
        new_cpp_deps = {
            k: v for k, v in new_cpp_deps.items()
            if all(d in final_meta for d in v)
        }
    else:
        new_cpp_deps = dict(state.get("cpp_deps") or {})
        final_meta = dict(state.get("cpp_meta") or {})

    # 4. Link (only when needed)
    dll_path = bin_dir / "HEXCore.dll"
    lib_path = obj_dir / "HEXCore.lib"
    need_link = (
        is_full or bool(dirty) or lua_rebuilt or res_rebuilt or not dll_path.is_file()
        or any(not os.path.isfile(o) for o in expected_objs)
    )
    if not need_link:
        dll_mtime = os.stat(dll_path).st_mtime_ns
        for extra in expected_objs + [str(lua_lib), str(research_res)]:
            if os.stat(extra).st_mtime_ns > dll_mtime:
                need_link = True
                break

    if need_link:
        t_link = time.perf_counter()
        link_cmd = [link_exe, "/nologo", "/DLL", "/OUT:" + str(dll_path), "/IMPLIB:" + str(lib_path)] + \
                   CPP_LINK_FLAGS + expected_objs + [str(lua_lib), str(research_res)]
        with open(cl_log, "a", encoding="utf-8", newline="") as log:
            log.write("\n--- link.exe /DLL ---\n")
            proc = subprocess.run(link_cmd, cwd=str(vendor), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  text=True, errors="replace")
            log.write(proc.stdout or "")
        if proc.returncode != 0 or not dll_path.is_file():
            print(f"[link] FAILED (rc={proc.returncode}):\n{(proc.stdout or '')[-3000:]}", file=sys.stderr)
            invalidate_state(state_path)
            return proc.returncode or 1
        print(f"[link] HEXCore.dll linked in {time.perf_counter() - t_link:.2f}s", flush=True)
    else:
        print("[link] skip: HEXCore.dll is up to date", flush=True)

    # Keep mixed paths normalized for Lua/.obj checks (lua lib/res timestamps just touched above).
    final_state = {
        "schema": CACHE_SCHEMA,
        "signature": signature,
        "lua_sig": lua_sig,
        "res_sig": res_sig,
        "cpp_deps": new_cpp_deps,
        "cpp_meta": final_meta,
    }
    atomic_write_json(state_path, final_state)
    print(f"[cpp] incremental build finished in {time.perf_counter() - t_start:.2f}s (compiled {len(dirty)}/{total_tus})", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
