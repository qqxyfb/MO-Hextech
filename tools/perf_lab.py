#!/usr/bin/env python3
"""Isolated performance lab for MO-Hextech.

!!! IMPORTANT DISCIPLINE / 测试纪律 !!!
仅在用户明确要求、且用户知情的前台实机采样时使用本脚本启动游戏。
禁止在后台自动启动实机压测，禁止在用户未确认时反复占用机器跑游戏。
(ONLY run live game sampling when the user explicitly asks for foreground runs.
NEVER auto-launch background live-game benchmarks.)

Creates and maintains a disposable copy of the game on the same volume using hard
links only for immutable root .mix archives (never written by the game) and real
copies for every executable, DLL, config and script. Never touches official files
in the game directory and refuses to run while any game/client process is running.

Used for local A/B sampling only; not part of the release package.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import sys
import time
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_GAME = Path(r"F:\program Flie\Mental Omega")
DEFAULT_LAB = Path(r"F:\hx-perflab")
DEFAULT_RUNS = ROOT / "work" / "perf-runs"

FIELDS_RE = re.compile(r"\b(\w+)=(\d+)")
STAGES = ("mapPass", "aftermap", "mapUI", "msg", "frameGap", "dCLD", "renderin", "prep")

DEFAULT_SPAWN_INI = r"""[Settings]
Name=perf_lab
Scenario=spawnmap.ini
UIGameMode=挑战-终结
UIMapName=挑战 10：M.A.D. 狂乱
PlayerCount=1
Side=11
IsSpectator=False
Color=2
CustomLoadScreen=Resources/l600s112.pcx
AIPlayers=4
Seed=386989446
HexExtraTimeCards=9
HexBuyRounds=1
HexRerollCount=10
HexTestMode=1
ShortGame=True
NoGarrisons=False
MCVRedeploy=True
BuildOffAlly=True
Crates=False
NavalCombat=True
AlliesAllowed=False
StolenTech=True
MentalAI=False
LimitedMCV=False
ImmuneDerricks=True
FreeRadar=False
NoSpawnPreviews=True
ConYardStart=False
NerfEights=False
UnitCount=0
GameSpeed=1
Credits=50000
TechLevel=10
FogOfWar=No
MultiEngineer=Yes

[HouseHandicaps]
Multi3=0
Multi4=0
Multi5=0
Multi2=0

[HouseCountries]
Multi3=9
Multi4=9
Multi5=9
Multi2=7

[HouseColors]
Multi3=0
Multi4=0
Multi5=0
Multi2=1

[SpawnLocations]
Multi3=2
Multi4=3
Multi5=4
Multi1=1

[Multi3_Alliances]
HouseAllyOne=3
HouseAllyTwo=4

[Multi4_Alliances]
HouseAllyOne=2
HouseAllyTwo=4

[Multi5_Alliances]
HouseAllyOne=2
HouseAllyTwo=3

[Multi1_Alliances]
HouseAllyOne=1

[Multi2_Alliances]
HouseAllyOne=0
"""


def sha256_file(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def running_procs():
    r = subprocess.run(
        ["powershell", "-NoProfile", "-Command",
         "Get-Process gamemd,SyringeEx,Syringe,MentalOmegaClient,clientdx,clientogl,clientxna -ErrorAction SilentlyContinue | "
         "Select-Object -ExpandProperty Name; exit 0"],
        capture_output=True, text=True, errors="replace")
    return [l.strip() for l in r.stdout.splitlines() if l.strip()]


def set_ini_key(data, section, key, value):
    """Set key=value under [section] preserving all unrelated bytes via latin-1."""
    text = data.decode("latin-1") if isinstance(data, bytes) else data
    lines = text.splitlines(True)
    sec_re = re.compile(r"^\s*\[" + re.escape(section) + r"\]\s*(?:\r?\n)?$", re.I)
    key_re = re.compile(r"^\s*" + re.escape(key) + r"\s*=", re.I)
    in_sec = False
    found_sec = False
    replaced = False
    out = []
    for line in lines:
        if sec_re.match(line):
            if in_sec and not replaced:
                out.append(f"{key}={value}\r\n")
                replaced = True
            in_sec = True
            found_sec = True
            out.append(line)
            continue
        if in_sec and re.match(r"^\s*\[", line):
            if not replaced:
                out.append(f"{key}={value}\r\n")
                replaced = True
            in_sec = False
        if in_sec and key_re.match(line):
            if not replaced:
                ending = "\r\n" if line.endswith("\r\n") else "\n"
                out.append(f"{key}={value}{ending}")
                replaced = True
            continue
        out.append(line)
    if in_sec and not replaced:
        out.append(f"{key}={value}\r\n")
        replaced = True
    if not found_sec:
        if out and not out[-1].endswith("\n"):
            out[-1] += "\r\n"
        out.append(f"\r\n[{section}]\r\n{key}={value}\r\n")
    result = "".join(out)
    return result.encode("latin-1")


def ensure_lab(game, lab):
    game = Path(game).resolve()
    lab = Path(lab).resolve()
    assert lab != game and game not in lab.parents and lab not in game.parents, "Lab must be separate from game dir"
    marker = lab / ".hex-isolated"
    if marker.is_file():
        return lab
    lab.mkdir(parents=True, exist_ok=True)
    for f in game.glob("*.mix"):
        dst = lab / f.name
        if dst.exists():
            continue
        if f.name.lower() == "hexcore.mix":
            continue  # redeployed per run
        try:
            os.link(f, dst)
        except OSError:
            shutil.copy2(f, dst)
    for f in game.glob("*.dll"):
        if f.name.lower() in ("hexcore.dll", "moexperience.dll"):
            continue
        shutil.copy2(f, lab / f.name)
    for name in ("gamemd.exe", "SyringeEx.exe", "qres.dat", "version",
                 "ddraw.ini", "RA2MO.ini", "evamo.ini", "KeyboardMD.ini", "AutoLoad.ini", "spawnmap.ini"):
        src = game / name
        if src.is_file():
            shutil.copy2(src, lab / name)
    for pat in ("*.csf",):
        for f in game.glob(pat):
            shutil.copy2(f, lab / f.name)
    for sub in ("INI", "Resources", "MOExperienceResources"):
        src = game / sub
        if src.is_dir():
            shutil.copytree(src, lab / sub, dirs_exist_ok=True)
    audio_src = game / "MO-Hextech" / "Audio"
    if audio_src.is_dir():
        shutil.copytree(audio_src, lab / "MO-Hextech" / "Audio", dirs_exist_ok=True)
    for d in ("debug", "Saved Games", "Screenshots"):
        (lab / d).mkdir(parents=True, exist_ok=True)
    (lab / "spawn.ini").write_bytes(DEFAULT_SPAWN_INI.encode("utf-8"))
    (lab / "MOExperience.ini").write_bytes((ROOT / "third_party" / "moee" / "dist" / "MOExperience.ini").read_bytes())
    marker.write_bytes(b"isolated perf lab\n")
    return lab


def deploy_artifact(src, dst):
    # Older labs hardlinked HEXCore.mix to the live game. Never truncate it.
    with tempfile.NamedTemporaryFile(dir=dst.parent, delete=False) as tmp:
        path = Path(tmp.name)
    try:
        shutil.copyfile(src, path)
        if sha256_file(path) != sha256_file(src):
            raise IOError(f"Artifact verification failed: {src}")
        os.replace(path, dst)
    finally:
        path.unlink(missing_ok=True)


def clean_lab_logs(lab):
    for rel in ("HEXCore.log", "MOExperience.log", "syringe.log", "debug/debug.log",
                "HEXCore.testcmds", "HEXCore.bench", "HEXCore-HX3.facts"):
        p = lab / rel
        if p.exists():
            p.unlink()
    for p in lab.glob("HEXCore-HX3-*.facts"):
        p.unlink()


def parse_perf_rows(text):
    rows = []
    for line in text.splitlines():
        if not line.startswith("perf: ms="):
            continue
        row = {}
        for k, v in FIELDS_RE.findall(line):
            row.setdefault(k, int(v))
        rows.append(row)
    return rows


def metrics(rows):
    rows = [r for r in rows if r.get("ms") and r.get("f")]
    if not rows:
        return None
    frames = sum(r["f"] for r in rows)
    ms = sum(r["ms"] for r in rows)
    slow50 = sum(r.get("gt50ms", 0) for r in rows)
    res = {
        "windows": len(rows),
        "frames": frames,
        "elapsed_s": round(ms / 1000.0, 3),
        "fps": round(frames * 1000.0 / ms, 3) if ms else 0,
        "gt33": sum(r.get("gt33ms", 0) for r in rows),
        "gt50": slow50,
        "gt100": sum(r.get("gt100ms", 0) for r in rows),
        "gt250": sum(r.get("gt250ms", 0) for r in rows),
        "gt50_per_min": round(slow50 * 60000.0 / ms, 2) if ms else 0,
        "slow50_pct": round(100.0 * slow50 / frames, 3) if frames else 0,
        "p50_med_ms": round(statistics.median(r.get("p50us", 0) for r in rows) / 1000.0, 3),
        "p95_med_ms": round(statistics.median(r.get("p95us", 0) for r in rows) / 1000.0, 3),
        "p99_med_ms": round(statistics.median(r.get("p99us", 0) for r in rows) / 1000.0, 3),
        "max_ms": round(max(r.get("maxus", 0) for r in rows) / 1000.0, 2),
    }
    for st in STAGES:
        if all(st in r for r in rows) and frames:
            res[st + "_ms"] = round(sum(r[st] * r["f"] for r in rows) / frames / 1000.0, 3)
    return res


def parse_kv_line(line):
    out = {}
    for token in line.split():
        if "=" in token:
            k, v = token.split("=", 1)
            out[k] = v
    return out


def summarize_logs(out_dir, skip=2):
    out_dir = Path(out_dir)
    moe_text = (out_dir / "MOExperience.log").read_text(encoding="utf-8", errors="replace") \
        if (out_dir / "MOExperience.log").exists() else ""
    hex_text = (out_dir / "HEXCore.log").read_text(encoding="utf-8", errors="replace") \
        if (out_dir / "HEXCore.log").exists() else ""
    moe_lines = [l for l in moe_text.splitlines() if l.startswith("perf: ms=")]
    rows = parse_perf_rows("\n".join(moe_lines))

    marks = []
    perf_end_lines = []
    rprobe_lines = []
    bench_lines = []
    disabled = []
    deck_lines = []
    for l in hex_text.splitlines():
        if "BENCH mark " in l:
            d = parse_kv_line(l[l.index("BENCH mark "):])
            marks.append({"frame": int(d.get("frame", 0)), "windows": int(d.get("windows", 0)), "tag": d.get("tag", "")})
        elif "BENCH deck " in l:
            d = parse_kv_line(l[l.index("BENCH deck "):])
            deck_lines.append(d)
        elif l.startswith("HEXCore: PERF "):
            d = parse_kv_line(l)
            perf_end_lines.append(d)
        elif " RPROBE " in l or l.startswith("RPROBE "):
            s = l[l.index("RPROBE "):]
            rprobe_lines.append(parse_kv_line(s))
        elif "BENCH " in l:
            bench_lines.append(l)
        elif "match disabled" in l:
            disabled.append(l.strip())

    summary = {
        "overall_after_skip": metrics(rows[skip:]),
        "phases": {},
        "hex_perf_last": None,
        "rprobe": None,
        "marks": marks,
        "disabled": disabled,
        "selftest_pass": ("fastblit-selftest PASS" in hex_text
                          or "FastBlit init self=PASS" in hex_text),
        "selftest_fail": ("fastblit-selftest FAIL" in hex_text
                          or "FastBlit init self=FAIL" in hex_text
                          or "FastBlit live-verify FAIL" in hex_text),
        "voxel_pass": all("VoxelRuns " + kind + " PASS rows=100000" in hex_text
                          for kind in ("indexed", "shadow")),
        "voxel_fail": any("VoxelRuns " in l and "FAIL" in l for l in hex_text.splitlines()),
        "fastblit_init": [l.strip() for l in hex_text.splitlines() if "FastBlit" in l][:10],
        "live_verify_pass": "FastBlit live-verify PASS rows=100000" in hex_text,
        "gpu_checks": [parse_kv_line(l) for l in hex_text.splitlines() if "GPU check PASS " in l],
        "gpu_writes": [parse_kv_line(l) for l in hex_text.splitlines() if "GpuBlit sample " in l],
        "gpu_write_errors": [l.strip() for l in hex_text.splitlines()
                             if "GpuBlit " in l and ("failed" in l or "mismatch" in l)],
        "gpu_errors": [l.strip() for l in hex_text.splitlines()
                       if "GPU check " in l and ("FAIL" in l or "cancelled" in l)],
        "decks": [],
    }
    if perf_end_lines:
        tail_perf = perf_end_lines[-min(len(perf_end_lines), 15):]
        keys = ("sample", "track", "extra", "advance", "stats", "tail")
        avg = {}
        # PERF line format: avgUs sample=.. track=.. (avgUs itself has no '=')
        # parse_kv_line gives keys 'avgUs' (empty value before space? 'avgUs' has no '='), 'sample', etc.
        vals_by_k = {}
        for k in keys:
            vals_by_k[k] = [int(d[k]) for d in tail_perf if k in d and str(d[k]).lstrip("-").isdigit()]
        for k in keys:
            if vals_by_k[k]:
                avg[k] = round(sum(vals_by_k[k]) / len(vals_by_k[k]) / 1000.0, 4)
        avg["sum_ms"] = round(sum(avg.values()), 4)
        summary["hex_perf_last"] = avg

    # Phase summaries between consecutive marks by exact MOEE window indices
    marks_sorted = sorted(marks, key=lambda m: m["windows"])
    if len(marks_sorted) >= 2:
        for i in range(len(marks_sorted) - 1):
            a, b = marks_sorted[i], marks_sorted[i + 1]
            seg = rows[a["windows"]:b["windows"]]
            pm = metrics(seg)
            if pm:
                # HEX PERF lines within frame range
                pl = [d for d in perf_end_lines
                      if a["frame"] <= int(d.get("end", -1)) <= b["frame"]]
                if pl:
                    avg = {}
                    for k in ("sample", "track", "extra", "advance", "stats", "tail"):
                        vv = [int(d[k]) for d in pl if k in d]
                        if vv:
                            avg[k] = round(sum(vv) / len(vv) / 1000.0, 4)
                    avg["sum_ms"] = round(sum(avg.values()), 4)
                    pm["hex_avg_ms"] = avg
                # RPROBE lines within frame range (if RPROBE carries frame field)
                rl = [d for d in rprobe_lines
                      if "frame" in d and a["frame"] <= int(d["frame"]) <= b["frame"]]
                if rl:
                    pm["rprobe"] = aggregate_rprobe(rl)
            summary["phases"][f"{a['tag']}->{b['tag']}"] = pm
    summary["rprobe_all"] = aggregate_rprobe(rprobe_lines) if rprobe_lines else None
    seen_deck = set()
    for d in deck_lines:
        key = (d.get("count"), d.get("hash"))
        if key not in seen_deck and int(d.get("frame", 0)) > 0:
            seen_deck.add(key)
            summary["decks"].append({"frame": int(d.get("frame", 0)), "count": int(d.get("count", 0)),
                                     "hash": d.get("hash"), "ids": d.get("ids", "")})
    summary["spawn_totals"] = {}
    for l in bench_lines:
        if "BENCH spawn " in l:
            d = parse_kv_line(l[l.index("BENCH spawn "):])
            model = d.get("model", "?")
            summary["spawn_totals"][model] = summary["spawn_totals"].get(model, 0) + int(d.get("added", 0))
    return summary


def aggregate_rprobe(lines):
    num_keys = ("ms", "wallUs", "vxlN", "vxlUs", "objN", "objUs", "objVN", "objVUs",
                "objSN", "objSUs", "objON", "objOUs", "blitN", "blitUs", "shadN", "shadUs", "shpN", "shpUs",
                "presentN", "presentUs", "uiDrawUs", "hitN", "hitUs", "projectN", "projectUs", "copyN", "copyUs")
    sums = {k: 0 for k in num_keys}
    n = 0
    unb = 0
    for d in lines:
        if not all(k in d and d[k].isdigit() for k in ("wallUs", "vxlUs")):
            continue
        n += 1
        unb += int(d.get("unb", 0) or 0)
        for k in num_keys:
            if k in d and d[k].isdigit():
                sums[k] += int(d[k])
    if not n or not sums["wallUs"]:
        return None
    out = {"windows": n, "unbalanced": unb}
    for label, us_key, n_key in (("vxl", "vxlUs", "vxlN"), ("obj", "objUs", "objN"),
                                 ("objV", "objVUs", "objVN"), ("objS", "objSUs", "objSN"),
                                 ("objO", "objOUs", "objON"), ("blit", "blitUs", "blitN"),
                                 ("shad", "shadUs", "shadN"), ("shp", "shpUs", "shpN")):
        out[label + "_share_wall_pct"] = round(100.0 * sums[us_key] / sums["wallUs"], 2)
        out[label + "_us_per_call"] = round(sums[us_key] / sums[n_key], 2) if sums[n_key] else 0
        out[label + "_ms_per_s"] = round(sums[us_key] / (sums["wallUs"] / 1e6) / 1000.0, 2)
    for key in ("hit", "project", "copy"):
        if any(key + "N" in d for d in lines):
            out[key + "_calls"] = sums[key + "N"]
            out[key + "_ms_per_s"] = round(1000 * sums[key + "Us"] / sums["wallUs"], 2)
    out["blit_us_per_s"] = round(sums["blitUs"] / (sums["wallUs"] / 1e6) / 1000.0, 1)
    out["present_share_wall_pct"] = round(100.0 * sums.get("presentUs", 0) / sums["wallUs"], 2)
    out["uiDraw_share_wall_pct"] = round(100.0 * sums.get("uiDrawUs", 0) / sums["wallUs"], 2)
    out["uiDraw_ms_per_s"] = round(sums.get("uiDrawUs", 0) / (sums["wallUs"] / 1e6) / 1000.0, 2)
    out["present_us_per_call"] = round(sums["presentUs"] / sums["presentN"], 2) if sums.get("presentN") else 0
    seg_sums = [0] * 6
    for d in lines:
        sv = d.get("segUs", "")
        parts = sv.split(",")
        if len(parts) == 6 and all(p.isdigit() for p in parts):
            for i in range(6):
                seg_sums[i] += int(parts[i])
    if sum(seg_sums) > 0 and sums["vxlUs"]:
        out["seg_per_vxl_us"] = [round(s / sums["vxlN"], 2) if sums["vxlN"] else 0 for s in seg_sums]
        out["seg_share_of_vxl_pct"] = [round(100.0 * s / sums["vxlUs"], 2) for s in seg_sums]
    return out


def run_bench(name, core_dir, moee_dll, bench_text="", testcmds_text="",
              perf_mode=1, probe=False, fast_blit=False, game_speed=1, seed=386989446,
              timeout_s=120, stop_tags=(), extra_seconds_after_tags=4,
              hex_perf=True, hex_log=False, extra_env=None, cloud_mode=None,
              game=DEFAULT_GAME, lab=DEFAULT_LAB, runs_dir=DEFAULT_RUNS,
              fail_on_disable=True, stop_on_text="", short_game=True):
    lab = Path(lab).resolve()
    game = Path(game).resolve()
    core_dir = Path(core_dir).resolve()
    moee_dll = Path(moee_dll).resolve()
    procs = running_procs()
    if procs:
        raise RuntimeError(f"Game processes already running: {procs}; refusing to run concurrently")

    ensure_lab(game, lab)
    assert (lab / ".hex-isolated").is_file()
    assert not (lab.stat().st_mode & 0o170000 == 0o120000), "Lab must not be a symlink"

    # Deploy fresh non-hardlinked binaries/configs
    for src, dst_name in ((core_dir / "HEXCore.dll", "HEXCore.syx"),
                          (core_dir / "HEXCore.mix", "HEXCore.mix"),
                          (core_dir / "HEXCore.ini", "HEXCore.ini"),
                          (moee_dll, "MOExperience.syx")):
        assert src.is_file(), f"Missing artifact {src}"
        deploy_artifact(src, lab / dst_name)

    moee_res_src = core_dir / "MOExperienceResources"
    if moee_res_src.is_dir():
        shutil.copytree(moee_res_src, lab / "MOExperienceResources", dirs_exist_ok=True)
    art_res = ROOT / "build" / "release" / "artifacts" / "integrated" / "MOExperienceResources"
    if art_res.is_dir():
        shutil.copytree(art_res, lab / "MOExperienceResources", dirs_exist_ok=True)

    clean_lab_logs(lab)

    # Always start from clean template so prior runs never mutate spawn.ini settings
    settings = DEFAULT_SPAWN_INI
    if not short_game:
        settings = settings.replace("ShortGame=True", "ShortGame=False")
    spawn_ini = settings.encode("utf-8")
    spawn_ini = set_ini_key(spawn_ini, "Settings", "Seed", str(seed))
    spawn_ini = set_ini_key(spawn_ini, "Settings", "GameSpeed", str(game_speed))
    (lab / "spawn.ini").write_bytes(spawn_ini)

    ra2 = (game / "RA2MO.ini").read_bytes()
    ra2 = set_ini_key(ra2, "Options", "GameSpeed", str(game_speed))
    (lab / "RA2MO.ini").write_bytes(ra2)

    moe_ini = (ROOT / "third_party" / "moee" / "dist" / "MOExperience.ini").read_bytes()
    moe_ini = set_ini_key(moe_ini, "Log", "Perf", str(perf_mode))
    moe_ini = set_ini_key(moe_ini, "Log", "MaxKB", "100000")
    if cloud_mode is not None:
        moe_ini = set_ini_key(moe_ini, "Environment", "CloudMode", str(cloud_mode))
    (lab / "MOExperience.ini").write_bytes(moe_ini)
    shutil.copyfile(game / "ddraw.ini", lab / "ddraw.ini")

    if testcmds_text:
        (lab / "HEXCore.testcmds").write_text(testcmds_text, encoding="ascii")
    if bench_text:
        (lab / "HEXCore.bench").write_text(bench_text, encoding="ascii")

    runs_dir = Path(runs_dir)
    out_dir = runs_dir / name
    if out_dir.exists():
        archive = runs_dir / "_archive" / f"{name}-{time.strftime('%Y%m%d-%H%M%S')}"
        archive.parent.mkdir(parents=True, exist_ok=True)
        shutil.move(str(out_dir), str(archive))
    out_dir.mkdir(parents=True, exist_ok=True)

    env = os.environ.copy()
    for k in list(env):
        if k.startswith("HEX_") or k.startswith("HX_"):
            env.pop(k)
    env.update({
        "HEX_PERF": "1" if hex_perf else "0",
        "HEX_LOG": "1" if hex_log else "0",
        "HEX_TRACE": "0",
        "HEX_RECORD": "0",
        "HEX_BENCH": "1" if bench_text else "0",
        "HEX_RENDER_PROBE": "1" if probe else "0",
        "HEX_FAST_BLIT": "1" if fast_blit else "0",
    })
    if extra_env:
        env.update({k: str(v) for k, v in extra_env.items()})

    args = [str(lab / "SyringeEx.exe"), "gamemd.exe", "-SPAWN",
            "-i=Ares.dll", "-i=cncnet5.dll", "-i=cncnet5mo.dll",
            "-i=MOExperience.syx", "-i=HEXCore.syx",
            "--args=-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:255", "--nodetach"]
    manifest = {
        "name": name,
        "args": args,
        "cwd": str(lab),
        "env_hex": {k: v for k, v in env.items() if k.startswith("HEX_")},
        "game_speed": game_speed,
        "seed": seed,
        "perf_mode": perf_mode,
        "cloud_mode": cloud_mode,
        "hashes": {
            "HEXCore.syx": sha256_file(lab / "HEXCore.syx"),
            "MOExperience.syx": sha256_file(lab / "MOExperience.syx"),
            "HEXCore.mix": sha256_file(lab / "HEXCore.mix"),
            "HEXCore.ini": sha256_file(lab / "HEXCore.ini"),
            "MOExperience.ini": sha256_file(lab / "MOExperience.ini"),
        },
        "core_dir": str(core_dir),
        "moee_dll": str(moee_dll),
    }

    capture = env.get("HEX_GPU_CAPTURE") == "1"
    trace = lab / "HEXCore.gpurows"
    if capture and trace.exists():
        raise FileExistsError(f"Archive previous capture first: {trace}")
    p = subprocess.Popen(args, cwd=str(lab), env=env)
    t0 = time.monotonic()
    early_exit = False
    timed_out = False
    stopped_by_tag = False
    stop_reason = ""
    tags_done_at = None
    try:
        while True:
            time.sleep(0.5)
            elapsed = time.monotonic() - t0
            hex_log_path = lab / "HEXCore.log"
            moe_log_path = lab / "MOExperience.log"
            hex_txt = hex_log_path.read_text(encoding="utf-8", errors="replace") if hex_log_path.exists() else ""
            if stop_on_text and stop_on_text in hex_txt:
                stop_reason = "stop-text-found"
                break
            if fail_on_disable and "match disabled reason=" in hex_txt:
                stop_reason = "match-disabled"
                break
            if elapsed > 12 and p.poll() is not None and not game_running_in(lab):
                early_exit = True
                stop_reason = f"process-exited-rc={p.returncode}"
                break
            if stop_tags and all((f"tag={t} " in hex_txt or f"tag={t}\n" in hex_txt) for t in stop_tags):
                if tags_done_at is None:
                    tags_done_at = time.monotonic()
                elif time.monotonic() - tags_done_at >= extra_seconds_after_tags:
                    stopped_by_tag = True
                    stop_reason = "all-tags-reached"
                    break
            if elapsed >= timeout_s:
                timed_out = True
                stop_reason = "timeout"
                break
    finally:
        kill_lab_game(lab)
        try:
            p.wait(timeout=8)
        except subprocess.TimeoutExpired:
            try:
                p.kill()
            except Exception:
                pass
        time.sleep(0.5)
        for rel, dst_name in (("HEXCore.log", "HEXCore.log"),
                              ("MOExperience.log", "MOExperience.log"),
                              ("syringe.log", "syringe.log"),
                              (r"debug\debug.log", "debug.log")):
            src = lab / rel
            if src.exists():
                shutil.copy2(src, out_dir / dst_name)

    if capture and trace.is_file():
        archived = out_dir / trace.name
        shutil.copyfile(trace, archived)
        if sha256_file(trace) == sha256_file(archived):
            manifest["gpu_rows_sha256"] = sha256_file(archived)
            trace.unlink()
    manifest.update({
        "wall_seconds": round(time.monotonic() - t0, 2),
        "early_exit": early_exit,
        "timed_out": timed_out,
        "stopped_by_tag": stopped_by_tag,
        "stop_reason": stop_reason,
    })
    summary = summarize_logs(out_dir)
    manifest["summary"] = summary
    (out_dir / "manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2), encoding="utf-8")
    return manifest


def game_running_in(lab):
    out = subprocess.run(
        ["powershell", "-NoProfile", "-Command",
         f"Get-Process gamemd -ErrorAction SilentlyContinue | Where-Object {{ $_.Path -eq '{str(lab / 'gamemd.exe')}' }} | Measure-Object | Select-Object -ExpandProperty Count; exit 0"],
        capture_output=True, text=True, errors="replace").stdout
    try:
        return int(out.strip() or "0") > 0
    except ValueError:
        return False


def kill_lab_game(lab):
    gamemd = str(Path(lab) / "gamemd.exe").replace("'", "''")
    subprocess.run(
        ["powershell", "-NoProfile", "-Command",
         f"Get-Process gamemd,SyringeEx -ErrorAction SilentlyContinue | Where-Object {{ $_.Path -eq '{gamemd}' -or ($_.Name -eq 'SyringeEx' -and $_.Path -eq '{str(Path(lab) / 'SyringeEx.exe').replace(chr(39), chr(39)*2)}') }} | Stop-Process -Force"],
        capture_output=True)
