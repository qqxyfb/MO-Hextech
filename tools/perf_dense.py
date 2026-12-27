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


def build_large_bench(high=False, sustained=False):
    if high and sustained:
        raise ValueError('Select one population scenario')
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
    # The high population variant changes only the size of the second wave.
    lines += wave(520, 1.20 if sustained else (0.90 if high else 0.55))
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
    env_hex = m.get('env_hex', {})
    high = env_hex.get('HEX_DENSE_HIGH') == '1'
    sustained = env_hex.get('HEX_DENSE_HIGH') == '2'
    expected = 1137
    if high or sustained:
        script,_ = build_large_bench(high,sustained)
        expected = sum(int(l.split()[4]) for l in script.splitlines() if l.startswith("spawn "))
    result['scenario'] = 'sustained' if sustained else ('high' if high else 'standard')
    result['expected_spawn'] = expected
    fast_blit_on = env_hex.get('HEX_FAST_BLIT') == '1'
    vxl_runs_on = env_hex.get('HEX_VXL_RUNS') == '1'
    result['fast_blit_on'] = fast_blit_on
    result['vxl_runs_on'] = vxl_runs_on
    result['voxel_verified'] = (m['summary'].get('voxel_pass', False) and not m['summary'].get('voxel_fail', False)) if vxl_runs_on else None
    result['fastblit_init_lines'] = m['summary'].get('fastblit_init', [])
    result['voxel_fail'] = m['summary'].get('voxel_fail', False)
    selftest_ok = m['summary']['selftest_pass'] if fast_blit_on else not m['summary']['selftest_fail']
    if (high or sustained) and not env_hex.get('HEX_COMBAT_TRACE'):
        raise ValueError('Missing population trace')
    if result.get('deck') != {'count': 30, 'hash': '120275ee'}:
        raise ValueError('Unexpected deck')
    if (not result['complete'] or not selftest_ok
            or sum(result['spawn'].values()) != expected or marks.get('end', (0,))[0] != 990
            or 'CRASH:' in logs['MOExperience'] or 'Exception handler fired' in logs['debug']
            or 'C0000005' in logs['syringe'] or ' FAIL' in hx or m['summary'].get('voxel_fail', False)):
        raise ValueError(f'Incomplete or invalid {expected}-unit run')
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
        result[phase + '_windows'] = stats['windows']
        result[phase + '_below11_windows'] = sum(
            r['f']*1000 < 11*r['ms'] for r in rows[lo:hi] if r.get('ms') and r.get('f'))
        result[phase + '_p95_window_median_ms'] = stats['p95_med_ms']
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
        alive = [int(s[1]) for s in states(folder)[560:800]]
        result['alive_at_560'] = alive[0]
        result['dense_alive_min'] = min(alive)
        result['dense_alive_max'] = max(alive)
        result['dense_frames_ge1137'] = sum(n>=1137 for n in alive)
    if (high or sustained) and 'dense_alive_min' not in result:
        raise ValueError('Missing population records')
    return result


RENDER_CONFIGS = {
    'A': (False, '0'),  # FastBlit off, VoxelRuns off
    'B': (True, '0'),   # FastBlit only (VoxelRuns requires FastBlit)
    'C': (True, '1'),   # FastBlit + VoxelRuns
}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('name')
    parser.add_argument('--run', action='store_true', help='Start one isolated foreground match')
    parser.add_argument('--render-config', choices=sorted(RENDER_CONFIGS), default='C',
                        help='A: both render opts off; B: FastBlit only; C: both on (default C preserves legacy)')
    parser.add_argument('--core-dir', default=str(ps.ROOT / 'work/builds/gpucheck'),
                        help='Directory with HEXCore.dll/.mix/.ini for --run')
    parser.add_argument('--combat-ref', choices=['0', '1'], default='1',
                        help='1 = original combat (combat shortcuts off, P0 default); 0 = candidate combat shortcuts')
    parser.add_argument('--no-combat-trace', action='store_true',
                        help='Leave HEX_COMBAT_TRACE unset so per-frame state hashing is not built')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--experimental-threat', action='store_true', help='Test candidate threat shortcut in a test build')
    mode.add_argument('--reference', action='store_true', help='Alias for --combat-ref 1')
    parser.add_argument('--no-hex-perf', action='store_true',
                        help='Disable runtime HEX_PERF counters for a light baseline or candidate')
    parser.add_argument('--mount-ab', type=int, choices=(0, 1, 2),
                        help='Enable isolated diagnostic tracing, 0 observes and 1/2 reverse the split')
    parser.add_argument('--voxel-ab', type=int, choices=(0,1,2),
                        help='Stage diagnostics with original rows (0) or opposite split orders (1,2)')
    population = parser.add_mutually_exclusive_group()
    population.add_argument('--sustained', action='store_true', help='Larger fixed second wave for sustained load')
    population.add_argument('--high', action='store_true', help='Increase second wave, record survival separately')
    parser.add_argument('--compare', help='Compare spawned unit states with a saved reference run')
    args = parser.parse_args()
    folder = pl.DEFAULT_RUNS / args.name
    if args.run:
        if args.experimental_threat or args.combat_ref != '1':
            parser.error('Combat shortcuts were removed. Use the original combat path.')
        if folder.exists() or pl.running_procs():
            parser.error('Use a new run name with no active game')
        if (args.high or args.sustained) and args.no_combat_trace:
            parser.error('The high variant requires the population trace')
        if args.voxel_ab is not None and (args.mount_ab is not None or args.render_config!='C'):
            parser.error('Use --voxel-ab alone with render configuration C')
        bench, commands = build_large_bench(args.high,args.sustained)
        fb, vr = RENDER_CONFIGS[args.render_config]
        combat_ref = '1' if (args.reference or args.combat_ref == '1') else '0'
        extra_env = {'HEX_VXL_RUNS': vr, 'HEX_GPU_BLIT': '0',
                     'HEX_COMBAT_REF': combat_ref,
                     'HEX_THREAT_TEST': '1' if args.experimental_threat else '0'}
        if args.mount_ab is not None:
            extra_env.update(HEX_GAP_PROBE='1', HEX_MOUNT_AB=str(args.mount_ab))
        if args.high or args.sustained:
            extra_env['HEX_DENSE_HIGH']='2' if args.sustained else '1'
        if args.voxel_ab is not None:
            extra_env.update(HEX_GAP_PROBE='1', HEX_VOX_AB=str(args.voxel_ab))
        if not args.no_combat_trace:
            extra_env['HEX_COMBAT_TRACE'] = '1'
        pl.run_bench(name=args.name, core_dir=args.core_dir,
                     moee_dll=ps.ROOT/'build/release/artifacts/integrated/MOExperience.dll',
                     bench_text=bench, testcmds_text=commands, short_game=False, fast_blit=fb,
                     timeout_s=235, stop_tags=('end',), extra_seconds_after_tags=1.5,
                     hex_perf=not args.no_hex_perf and args.mount_ab is None and args.voxel_ab is None,
                     extra_env=extra_env)
    result = analyze(folder)
    if args.mount_ab is not None:
        from perf_hook_cost import summarize
        from perf_parity import read_trace
        rows = read_trace(folder, internal_only=True)
        for i, row in enumerate(rows):
            expected = args.mount_ab != 0 and (((i+2)%8 < 4) == (args.mount_ab == 1))
            if row.get('variant') != expected:
                raise ValueError('Unexpected mount experiment order')
        if any(line.startswith('HXL ') for line in
                                 (folder/'HEXCore.log').read_text(errors='replace').splitlines()):
            from perf_parity import compare
            from perf_stage_cost import summarize as stage_summary
            result['stages']=stage_summary(folder,expected_order=0)
            if args.mount_ab:
                result['mount_comparison']=compare(rows)
        else:
            result['hook_report'] = summarize(folder)
    if args.voxel_ab is not None:
        from perf_stage_cost import summarize
        result['stages']=summarize(folder,expected_order=args.voxel_ab)
    expected_ref = args.reference or args.combat_ref == '1'
    if args.run and result.get('reference') is not None and result.get('reference') != expected_ref:
        raise ValueError('Run did not confirm the requested combat mode')
    if args.run and result.get('experimental_threat') is not None and result.get('experimental_threat') != bool(args.experimental_threat):
        raise ValueError('Run did not confirm the requested threat mode')
    if args.compare:
        ref = pl.DEFAULT_RUNS / args.compare
        if analyze(ref)['scenario'] != result['scenario']:
            raise ValueError('Different population scenarios')
        expected, actual = states(ref), states(folder)
        for a, b in zip(expected, actual):
            if a != b:
                raise ValueError(f'First state mismatch at frame {a[0]}: {a} vs {b}')
        result['matched_frames'] = len(actual)
    print(json.dumps(result, indent=2))
