#!/usr/bin/env python3
"""Deterministic stress scenarios and A/B runner built on tools/perf_lab.py.

All stress/spawn/camera commands run inside HEXCore only when compiled with
HEX_TEST_INPUT and executed inside an isolated (.hex-isolated), non-network match.
Official builds contain none of these hooks.
"""
import argparse
import json
from pathlib import Path
import re

import perf_lab as pl

ROOT = Path(__file__).resolve().parents[1]

CRYO_AND_TRIGGER_CARDS = [
    "HX_PA_CRYO_01", "HX_PA_CRYO_10", "HX_PA_CRYO_20", "HX_PA_CRYO_12",
    "HX_PA_ART_10", "HX_PA_ART_20", "HX_PA_ART_11", "HX_PA_ROB_21",
]


def extra_data_cards(limit=18):
    """Pick deterministic numeric stat cards from config/HEXCore.ini for heavier Stats pass."""
    text = (ROOT / "config" / "HEXCore.ini").read_text(encoding="utf-8")
    picks = []
    for sec in re.split(r"\r?\n\[", text):
        header = sec.splitlines()[0].strip().rstrip("]")
        if not header.startswith("HX_"):
            continue
        m = re.search(r"(?m)^Effect\s*=\s*([^\r\n]+)", sec)
        if not m or m.group(1).strip() != "Data":
            continue
        if any(k in sec for k in ("FirepowerBP=", "HealthBP=", "SpeedBP=", "PriceBP=", "BuildTimeBP=")):
            if header not in picks and header not in CRYO_AND_TRIGGER_CARDS:
                picks.append(header)
        if len(picks) >= limit:
            break
    return picks


def scenario_render_conf(n):
    lines = [
        "# Pure VXL render load, fixed facing, camera near-away-back",
        "camera 5 177 170",
        f"spawn 40 local CONF {n} Guard 70 177 170 0",
        f"mark 120 near_start",
        "mark 840 near_end",
        "camera 840 137 130",
        "mark 960 away_start",
        "mark 1560 away_end",
        "camera 1560 177 170",
        "mark 1680 back_start",
        "mark 2280 end",
    ]
    # Reorder mark 120 near_start before spawn lines at frame 40: sort handled by driver anyway.
    return "\n".join(lines) + "\n", "# no cards\n", {}


def scenario_mixed_cards(scale=1.0):
    def cnt(base):
        return max(8, int(round(base * scale)))
    cards = CRYO_AND_TRIGGER_CARDS + extra_data_cards(22)
    card_csv = ",".join(cards)
    lines = [
        "# Mixed card-triggering units + combat + auras + cryo fields + status fields",
        f"grant 20 local {card_csv}",
        f"grant 24 enemy {','.join(CRYO_AND_TRIGGER_CARDS[:4])}",
    ]
    friendly = [
        ("AHVYBOT", 90, 168, 174),
        ("KTNK", 60, 172, 176),
        ("HOWI", 40, 165, 178),
        ("BLZZ", 60, 170, 168),
        ("CONF", 60, 176, 178),
        ("GGI", 100, 166, 171),
    ]
    enemy = [
        ("MTNK", 110, 190, 162),
        ("HTNK", 40, 194, 166),
        ("DEVO", 40, 192, 158),
        ("GGI", 90, 188, 166),
        ("ROBO", 30, 196, 160),
    ]
    # Spawn waves across the whole run so combat attrition keeps battlefield density.
    wave_frames = [50, 420, 900, 1380, 1800]
    for wi, wf in enumerate(wave_frames):
        for model, base, cx, cy in friendly:
            lines.append(f"spawn {wf} local {model} {cnt(base)} Hunt 45 {cx} {cy} 1")
        for model, base, cx, cy in enemy:
            lines.append(f"spawn {wf + 2} enemy {model} {cnt(base)} Hunt 45 {cx} {cy} 1")
    # Also air cryo sources (BEAG/VENTREX are aircraft) small batches to avoid crowd overflow.
    for wf in (60, 950):
        lines.append(f"spawn {wf} local BEAG {cnt(24)} Hunt 40 175 166 1")
        lines.append(f"spawn {wf + 4} enemy VENTREX {cnt(20)} Hunt 40 186 160 1")
    lines += [
        "mark 240 c1_start",
        "mark 840 c1_end",
        "camera 840 137 130",
        "mark 960 c2_start",
        "mark 1560 c2_end",
        "camera 1560 177 170",
        "mark 1680 c3_start",
        "mark 2280 end",
    ]
    return "\n".join(lines) + "\n", "# fixed cards granted via bench grant\n", {}


def scenario_conf_short():
    bench, commands, env = scenario_render_conf(500)
    lines = bench.split("mark 120", 1)[0]
    return lines + "mark 150 near_start\nmark 510 near_end\nmark 515 end\n", commands, env


def scenario_mixed_short():
    """One mixed wave, bounded before the second wave and late match exits."""
    bench, commands, env = scenario_mixed_cards(0.5)
    lines = ["camera 5 177 170"]
    lines.extend(line for line in bench.splitlines()
                 if line.startswith(("grant ", "spawn ")) and int(line.split()[1]) < 400)
    lines += ["mark 170 near_start", "mark 360 near_end", "mark 375 end"]
    return "\n".join(lines) + "\n", commands, env


SCENARIOS = {
    "mixed-short": scenario_mixed_short,
    "conf-short": scenario_conf_short,
    "conf500": lambda: scenario_render_conf(500),
    "conf1200": lambda: scenario_render_conf(1200),
    "mixed500": lambda: scenario_mixed_cards(0.5),
    "mixed1000": lambda: scenario_mixed_cards(1.0),
}


def run_case(name, scenario, core_dir, moee_dll, runs=1, probe=True, fast_blit=False,
             game_speed=1, extra_env=None, hex_log=False, perf_mode=1, timeout_s=150, tags=None):
    bench, testcmds, base_env = SCENARIOS[scenario]() if isinstance(scenario, str) else scenario
    results = []
    for i in range(runs):
        rname = f"{name}-{scenario if isinstance(scenario, str) else 'custom'}-{i + 1}"
        env = dict(base_env or {})
        if extra_env:
            env.update(extra_env)
        m = pl.run_bench(
            name=rname,
            core_dir=core_dir,
            moee_dll=moee_dll,
            bench_text=bench,
            testcmds_text=testcmds,
            perf_mode=perf_mode,
            probe=probe,
            fast_blit=fast_blit,
            game_speed=game_speed,
            timeout_s=timeout_s,
            stop_tags=tags or ("end",),
            extra_seconds_after_tags=2.0,
            hex_log=hex_log,
            extra_env=env,
        )
        results.append(m)
    return results


def gpu_transfers(checks):
    """Compare application payloads to the old fixed-size layout for identical rows."""
    if not checks or any("readBytes" not in row for row in checks):
        return None
    n = len(checks)
    pixels = sum(int(r["pixels"]) for r in checks)
    before = n * (262144 + 512 * 16 + 512 * 256 * 4) + pixels * 8
    encoded = sum(int(r["bytes"]) for r in checks)
    copied = sum(int(r["readBytes"]) for r in checks)
    return {"pixels": pixels, "input_bytes": encoded, "read_bytes": copied,
            "table_bytes": sum(int(r["tableBytes"]) for r in checks),
            "previous_bytes": before,
            "payload_saved_pct": round(100 * (1 - (encoded + copied) / before), 2)}


def brief(m):
    s = m["summary"]
    out = {"name": m["name"], "stop": m["stop_reason"], "wall_s": m["wall_seconds"],
           "disabled": len(s["disabled"]), "selftest_pass": s["selftest_pass"],
           "selftest_fail": s["selftest_fail"], "spawn": s["spawn_totals"], "phases": {}}
    out["complete"] = bool(m.get("stopped_by_tag") and not s["disabled"] and not s["selftest_fail"])
    flags = m.get("env_hex", {})
    if flags.get("HEX_FAST_BLIT") == "1" and not s["selftest_pass"]:
        out["complete"] = False
    if flags.get("HEX_VXL_RUNS") == "1":
        out["voxel_verified"] = s.get("voxel_pass", False) and not s.get("voxel_fail", False)
        out["complete"] &= out["voxel_verified"]
    if flags.get("HEX_GPU_BLIT") == "1":
        samples = s.get("gpu_writes", [])
        last = samples[-1] if samples else {}
        out["gpu_write"] = last
        out["gpu_write_errors"] = s.get("gpu_write_errors", [])
        out["complete"] &= not out["gpu_write_errors"] and int(last.get("hits", 0)) > 0
        if flags.get("HEX_GPU_BLIT_VERIFY") == "1":
            out["diagnostic"] = True
            out["complete"] &= last.get("hits") == last.get("verified")
            return out
    if flags.get("HEX_GPU_CAPTURE") == "1":
        out["diagnostic"] = True
        out["complete"] &= bool(m.get("gpu_rows_sha256") and s.get("live_verify_pass") and s["selftest_pass"])
        if flags.get("HEX_GPU_CHECK") == "1":
            checks = s.get("gpu_checks", [])
            out["gpu_checks"] = checks
            out["gpu_errors"] = s.get("gpu_errors", [])
            out["complete"] &= (not out["gpu_errors"] and
                                [c.get("batch") for c in checks] == ["1", "2", "3", "4"] and
                                all(c.get("hr") == "0" and c.get("changed", "").isdigit() and
                                    c.get("pixels", "").isdigit() and
                                    0 < int(c["changed"]) <= int(c["pixels"]) <= 512 * 256 for c in checks))
            if out["complete"]:
                out["transfers"] = gpu_transfers(checks)
        if s.get("decks"):
            out["deck"] = s["decks"][-1]["count"]
        return out
    if not out["complete"]:
        return out
    for k, v in s["phases"].items():
        if v is None:
            continue
        row = {kk: v.get(kk) for kk in ("windows", "fps", "mapPass_ms", "aftermap_ms", "frameGap_ms",
                                        "gt50", "gt50_per_min", "slow50_pct", "p99_med_ms", "max_ms")}
        if v.get("hex_avg_ms"):
            row["hex6_ms"] = v["hex_avg_ms"].get("sum_ms")
        out["phases"][k] = row
    if s.get("decks"):
        last = s["decks"][-1]
        out["deck"] = {"count": last["count"], "hash": last["hash"]}
    return out


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--scenario", default="conf500", choices=list(SCENARIOS))
    ap.add_argument("--name", default="run")
    ap.add_argument("--core-dir")
    ap.add_argument("--moee", default=str(ROOT / "build" / "release" / "artifacts" / "integrated" / "MOExperience.dll"))
    ap.add_argument("--runs", type=int, default=1)
    ap.add_argument("--probe", action="store_true")
    ap.add_argument("--fast-blits", action="store_true")
    ap.add_argument("--capture-rows", action="store_true",
                    help="Foreground diagnostic only, enables fast blit and native verification")
    ap.add_argument("--gpu-check", action="store_true",
                    help="Single foreground hardware check, requires HEX_GPU_DIAGNOSTIC build")
    ap.add_argument("--voxel-runs", action="store_true", help="verify cached indexed and shadow VXL writes")
    ap.add_argument("--gpu-blit", action="store_true", help="opt-in GPU cached slot 36 writes")
    ap.add_argument("--gpu-blit-verify", action="store_true", help="compare each cached write to native")
    ap.add_argument("--game-speed", type=int, default=1)
    args = ap.parse_args()
    if args.gpu_check:
        args.capture_rows = True
    if args.gpu_blit_verify:
        args.gpu_blit = True
    if args.gpu_blit and (args.capture_rows or args.runs != 1):
        ap.error("GPU blit requires one foreground run without capture")
    if not args.core_dir:
        args.core_dir = str(ROOT / "work" / "builds" / "gpucheck")
    if args.capture_rows and args.runs != 1:
        ap.error("capture requires one foreground run")
    flags = {"HEX_GPU_CAPTURE": "1", "HEX_FAST_BLIT_VERIFY": "1",
             "HEX_PERF_SELFTEST": "1"} if args.capture_rows else {}
    if args.gpu_check:
        flags["HEX_GPU_CHECK"] = "1"
    if args.voxel_runs:
        flags["HEX_VXL_RUNS"] = "1"
        args.fast_blits = True
    if args.gpu_blit:
        flags.update(HEX_GPU_BLIT="1", HEX_GPU_BLIT_VERIFY=str(int(args.gpu_blit_verify)))
        args.fast_blits = True
    res = run_case(args.name, args.scenario, args.core_dir, args.moee, runs=args.runs,
                   probe=args.probe, fast_blit=args.fast_blits or args.capture_rows,
                   extra_env=flags, game_speed=args.game_speed)
    reports = [brief(m) for m in res]
    print(json.dumps(reports, ensure_ascii=False, indent=2))
    if not all(r["complete"] for r in reports):
        raise SystemExit(1)
