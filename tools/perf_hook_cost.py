"""Read isolated HEX_HOOK_COST or HEX_MOUNT_AUDIT output. No game launch."""
import json
import re
import statistics as st
import sys
from pathlib import Path

from perf_parity import read_trace, compare


def records(lines, tag, width):
    rows = [list(map(int, line.split()[1:])) for line in lines if line.startswith(tag + ' ')]
    if rows and (len(rows) != 240 or any(len(r) != width or r[0] != i+560 or min(r)<0
                                         for i, r in enumerate(rows))):
        raise ValueError('Incomplete or malformed '+tag)
    return rows


def summarize(folder):
    rows = read_trace(folder, internal_only=True)
    lines = (folder/'HEXCore.log').read_text(errors='replace').splitlines()
    freq, = [int(m[1]) for line in lines if (m := re.search(r'PARITY1 freq=(\d+)', line))]
    audit = records(lines, 'HXA', 5)
    costs = records(lines, 'HXC', 18)
    if bool(audit) == bool(costs):
        raise ValueError('Expected one audit or cost trace')
    result = {}
    if audit:
        if any(a[1]>r['mount'] or a[2]>r['select'] or r['variant'] for a,r in zip(audit,rows)):
            raise ValueError('Audit count exceeds calls or variant was enabled')
        checked = [sum(values) for values in list(zip(*audit))[1:]]
        if any(checked[2:]) or not all(checked[:2]):
            raise ValueError(f'Conflicts or missing audit coverage: {checked}')
        return dict(mount_checked=checked[0], air_checked=checked[1], conflicts=sum(checked[2:]))
    if any(c[1]>r['mount'] or c[2]>r['mount'] for c,r in zip(costs,rows)):
        raise ValueError('Invalid mount counters')
    sources = {}
    for line in lines:
        if line.startswith('HXS 1 '):
            _,_,addr,n = line.split()
            sources[addr] = int(n)
    if sum(sources.values()) + sum(int(line.split()[3]) for line in lines if line.startswith('HXS 0 ')) != sum(c[3]+c[15] for c in costs):
        raise ValueError('Missing mount caller samples')
    if not sum(r['mount'] for r in rows):
        raise ValueError('No mount calls')
    result['loop_sources'] = dict(sorted(sources.items(),key=lambda v:-v[1]))
    result['eligible_frames'] = sum(r['eligible'] for r in rows)
    result['loop_mount_pct'] = round(100*sum(c[1] for c in costs)/sum(r['mount'] for r in rows),3)
    result['starfall_override_checks'] = sum(c[2] for c in costs)
    if len({r['variant'] for r in rows})==2:
        result['B_minus_A'] = compare(rows)
    for variant in (0,1):
        pairs = [(r,c) for r,c in zip(rows,costs) if r['variant']==variant]
        if not pairs:
            continue
        group = result['B' if variant else 'A'] = {}
        group['frame_ms'] = round(st.mean(r['total'] for r,c in pairs),3)
        for i,key in enumerate(('mount','select','candidate','fire','mount_prefix')):
            j = 3+3*i
            count,blank,body = (sum(c[k] for r,c in pairs) for k in range(j,j+3))
            calls = st.mean(r['mount' if i==4 else key] for r,c in pairs)
            if not count:
                continue
            # Prefix and full callback use disjoint samples. Do not sum them.
            ns = (body-blank)*1e9/(freq*count)
            group[key] = dict(calls_per_frame=round(calls), samples=count,
                              net_ns=round(ns,2), estimated_ms_per_frame=round(ns*calls/1e6,3))
    return result


if __name__ == '__main__':
    for name in sys.argv[1:]:
        print(json.dumps(summarize(Path(name)), indent=2))
