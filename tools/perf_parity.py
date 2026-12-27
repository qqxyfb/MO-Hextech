"""Compare offline HEX_GAP_DIAG traces against independent native frame polling."""
import json
import re
import statistics as st
import sys
from pathlib import Path

STAGES = 'toUI msg radar present displayTail preLogic logicPreSF hex starfall teams objects logicTail postLogic'.split()
COUNTS = 'entries mount select candidate fire'.split()


def read_trace(folder, *, internal_only=False):
    lines = (folder / 'HEXCore.log').read_text(errors='replace').splitlines()
    freq, = [int(m[1]) for line in lines if (m := re.search(r'PARITY1 freq=(\d+)', line))]
    times = None if internal_only else dict(json.loads((folder / 'frame_times.json').read_text()))
    stamps = [list(map(int, line.split()[1:])) for line in lines if line.startswith('HXSTAT ')]
    samples = [line.split()[1:] for line in lines if line.startswith('HXQ ')]
    if freq <= 0 or len(samples) != 240 or len(stamps) != 240:
        raise ValueError('Incomplete interval or invalid QPC frequency')
    variants = [list(map(int, line.split()[1:])) for line in lines if line.startswith('HXM ')]
    if variants and (len(variants) != 240 or any(v[0] != i+560 for i,v in enumerate(variants))):
        raise ValueError('Incomplete experiment')
    rows = []
    for f, (s, fields) in enumerate(zip(stamps, samples), 560):
        # The 55DBB9 render entry can be bypassed. Merge its two adjacent spans.
        points = s[3:4] + s[5:]
        if (s[:4] != [f, 0, 0, 0] or len(points) != 14 or points != sorted(points)
                or int(fields[0]) != f or len(fields) != 20):
            raise ValueError(f'Invalid hook sequence at {f}: {s}')
        spans = [tuple(map(int, field.split('/'))) for field in fields[6:]]
        spans[:2] = [((spans[0][0]+spans[1][0]), (spans[0][1]+spans[1][1]) % 2**64)]
        row = dict(zip(COUNTS, map(int, fields[1:6])))
        for name, (dt, cycles), a, b in zip(STAGES, spans, points, points[1:]):
            if dt != b-a or cycles >= 2**63:
                raise ValueError(f'Invalid delta at {f} {name}')
            row[name] = dt*1000/freq
            row[name+'_Mcycles'] = cycles/1e6
        if variants:
            _, row['eligible'], row['variant'] = variants[f-560]
        row['frame'] = f
        row['total'] = points[-1]*1000/freq
        if times is not None:
            row['external'] = (times[f+1]-times[f])/1e6
        row['afterMsg'] = row['total']-row['toUI']-row['msg']
        rows.append(row)
    return rows


def delta(values):
    return st.mean(values[1::2])-st.mean(values[::2])


def report(rows):
    col = lambda key: [row[key] for row in rows]
    total = col('total')
    result = {}
    for key in ['total','external','afterMsg',*STAGES,*COUNTS,'objects_Mcycles']:
        if key == 'external' and key not in rows[0]:
            continue
        v = col(key)
        result[key] = dict(mean=round(st.mean(v),3), odd_minus_even=round(delta(v),3),
                           corr_total=round(st.correlation(v,total),3) if min(v)!=max(v) and min(total)!=max(total) else None,
                           blocks=[round(delta(v[i:i+40]),2) for i in range(0,len(v),40)])
    return result


def compare(rows):
    # Each 8-frame block contains four baseline and four candidate intervals.
    result = {}
    for key in ('total','objects','objects_Mcycles','mount','candidate','fire','hex','toUI'):
        diffs = []
        for i in range(0,240,8):
            groups = [[r for r in rows[i:i+8] if r['variant']==b] for b in (0,1)]
            if any(len(g)!=4 or sum(r['frame']%2 for r in g)!=2 for g in groups):
                raise ValueError('Unbalanced variants')
            a,b = [st.mean(r[key] for r in g) for g in groups]
            diffs.append(b-a)
        result[key] = [round(x,3) for x in (st.mean(diffs), st.median(diffs), st.stdev(diffs)/len(diffs)**0.5)]
    return result


if __name__ == '__main__':
    for path in sys.argv[1:]:
        rows = read_trace(Path(path))
        print(path, 'poll MAE ms', round(st.mean(abs(r['external']-r['total']) for r in rows),3))
        print('stage mean odd-even r(total) 40-frame deltas')
        for k, v in report(rows).items():
            print(k,*v.values())
        if len({r.get('variant') for r in rows}) == 2:
            print('eligible', sum(r['eligible'] for r in rows), 'B-A mean, median, block SE', compare(rows))
