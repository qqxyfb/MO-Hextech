"""Analyze a saved 1137-unit match or explicitly start one foreground run."""
import argparse
import json
import re
from pathlib import Path

import perf_lab as pl
import perf_scenarios as ps

CRYO_AND_TRIGGER = list(ps.CRYO_AND_TRIGGER_CARDS)
LOCAL_CARDS = CRYO_AND_TRIGGER + ps.extra_data_cards(22)
ENEMY_CARDS = CRYO_AND_TRIGGER[:4]


def build_large_bench():
    lines = [
        "# Large-scale sustained battle, fixed camera, deterministic frame script",
        "camera 5 177 170",
        f"grant 20 local {','.join(LOCAL_CARDS)}",
        f"grant 24 enemy {','.join(ENEMY_CARDS)}",
    ]
    friendly = [
        ("AHVYBOT", 90, 171, 174),
        ("KTNK", 55, 173, 175),
        ("HOWI", 40, 169, 176),
        ("BLZZ", 55, 172, 170),
        ("CONF", 55, 175, 173),
        ("GGI", 95, 170, 171),
    ]
    enemy = [
        ("MTNK", 105, 188, 166),
        ("HTNK", 40, 190, 168),
        ("DEVO", 40, 188, 162),
        ("GGI", 85, 186, 164),
        ("ROBO", 30, 192, 164),
    ]

    def wave(frame, scale):
        out = []
        for model, base, cx, cy in friendly:
            n = max(8, int(round(base * scale)))
            out.append(f"spawn {frame} local {model} {n} Hunt 45 {cx} {cy} 1")
        for model, base, cx, cy in enemy:
            n = max(8, int(round(base * scale)))
            out.append(f"spawn {frame + 2} enemy {model} {n} Hunt 45 {cx} {cy} 1")
        for model, base, cx, cy in (("BEAG", 24, 173, 167),):
            out.append(f"spawn {frame + 4} local {model} {max(6, int(round(base * scale)))} Hunt 40 {cx} {cy} 1")
        for model, base, cx, cy in (("VENTREX", 20, 188, 160),):
            out.append(f"spawn {frame + 5} enemy {model} {max(6, int(round(base * scale)))} Hunt 40 {cx} {cy} 1")
        return out

    lines += wave(30, 1.0)      # 734 units
    lines += wave(520, 0.55)    # 403 reinforcements
    lines += [
        "order 430 Hunt",
        "order 800 Hunt",
        "mark 180 battle_start",
        "mark 560 dense_start",
        "mark 800 dense_end",
        "mark 960 battle_end",
        "mark 990 end",
    ]
    return "\n".join(lines) + "\n", "# large battle\n"


def states(folder):
    hx = (folder / 'HEXCore.log').read_text(encoding='utf-8', errors='replace')
    records = re.findall(r'BENCH state (\d+) (\d+) (\d+)', hx)
    if [int(row[0]) for row in records] != list(range(991)):
        raise ValueError('Expected one state per frame from 0 to 990')
    return records


def analyze(folder):
    m = json.loads((folder / 'manifest.json').read_text(encoding='utf-8'))
    logs = {key: (folder / (key + '.log')).read_text(encoding='utf-8', errors='replace')
            for key in ('HEXCore', 'MOExperience', 'debug', 'syringe')}
    hx = logs['HEXCore']
    windows = {}
    rows = pl.parse_perf_rows(logs['MOExperience'])
    marks = {}
    for line in hx.splitlines():
        if 'BENCH mark ' in line:
            d = pl.parse_kv_line(line)
            windows[d['tag']] = int(d['windows'])
            marks[d['tag']] = (int(d['frame']), int(d['tick']))
    result = ps.brief(m)
    if result.get('deck') != {'count': 30, 'hash': '120275ee'}:
        raise ValueError('Unexpected deck')
    if (not result['complete'] or not m['summary']['selftest_pass']
            or sum(result['spawn'].values()) != 1137 or marks.get('end', (0,))[0] != 990
            or 'CRASH:' in logs['MOExperience'] or 'Exception handler fired' in logs['debug']
            or 'C0000005' in logs['syringe'] or ' FAIL' in hx):
        raise ValueError('Incomplete or invalid 1137-unit run')
    for phase, first, last in [('battle',180,960), ('dense',560,800)]:
        a, start = marks[phase + '_start']
        b, end = marks[phase + '_end']
        elapsed = (end-start) % (1 << 64)
        if (a,b) != (first,last) or not elapsed:
            raise ValueError('Invalid phase markers')
        # Discard the first partial second. Only include finished windows.
        lo, hi = windows[phase + '_start'] + 1, windows[phase + '_end']
        if not 0 <= lo < hi <= len(rows):
            raise ValueError('Incomplete MOEE windows')
        stats = pl.metrics(rows[lo:hi])
        result[phase + '_fps'] = stats['fps']
        result[phase + '_gt100_pct'] = round(100 * stats['gt100'] / stats['frames'], 2)
        result[phase + '_min_window_fps'] = min(pl.metrics([r])['fps'] for r in rows[lo:hi])
        result[phase + '_tps'] = round(1000*(b-a)/elapsed, 3)
    result['mount_verified'] = 'CombatDamage elite=0 PASS' in hx
    result['init_seeds'] = re.findall(r'Seed is ([0-9a-fA-F]+)', logs['debug'])
    mode = re.search(r'BENCH combatReference=([01])', hx)
    if mode:
        result['reference'] = mode[1] == '1'
        experiment = re.search(r'experimentalThreat=([01])', hx)
        result['experimental_threat'] = experiment[1] == '1' if experiment else None
        result['selection_verified'] = 'ThreatSelect PASS' in hx
        result['ordinary_verified'] = 'OrdinaryMount select=0 elite=0 slot=0 PASS' in hx
        result['alive_at_560'] = int(states(folder)[560][1])
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('name')
    parser.add_argument('--run', action='store_true', help='Start one isolated foreground match')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--experimental-threat', action='store_true', help='Test candidate shortcuts offline')
    mode.add_argument('--reference', action='store_true', help='Use original combat paths in a test build')
    parser.add_argument('--compare', help='Compare spawned unit states with a saved reference run')
    args = parser.parse_args()
    folder = pl.DEFAULT_RUNS / args.name
    if args.run:
        if folder.exists() or pl.running_procs():
            parser.error('Use a new run name with no active game')
        bench, commands = build_large_bench()
        pl.run_bench(name=args.name, core_dir=ps.ROOT/'work/builds/gpucheck',
                     moee_dll=ps.ROOT/'build/release/artifacts/integrated/MOExperience.dll',
                     bench_text=bench, testcmds_text=commands, short_game=False, fast_blit=True,
                     timeout_s=235, stop_tags=('end',), extra_seconds_after_tags=1.5,
                     extra_env={'HEX_VXL_RUNS':'1', 'HEX_COMBAT_TRACE':'1',
                                'HEX_COMBAT_REF':str(int(args.reference)),
                                'HEX_THREAT_TEST':str(int(args.experimental_threat))})
    result = analyze(folder)
    if args.run and (result.get('reference') != args.reference or
                     result.get('experimental_threat') != args.experimental_threat):
        raise ValueError('Run did not confirm the requested combat mode')
    if args.compare:
        ref = pl.DEFAULT_RUNS / args.compare
        analyze(ref)
        expected, actual = states(ref), states(folder)
        for a, b in zip(expected, actual):
            if a != b:
                raise ValueError(f'First state mismatch at frame {a[0]}: {a} vs {b}')
        result['matched_frames'] = len(actual)
    print(json.dumps(result, indent=2))
