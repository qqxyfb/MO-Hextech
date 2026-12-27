"""Offline 1137-unit budgets. Read existing logs only, never deploy or run a game."""
import argparse
import json
import statistics as stats
from pathlib import Path

from perf_parity import read_trace

TARGET = 11
# Fractional reductions of two disjoint intervals. Not predicted performance.
SCENARIOS = ((0, 0), (.25, 0), (.15, .10), (.20, .20), (.25, .30))


def budget(rows, ui_cut=0, object_cut=0):
    if len(rows) < TARGET or any(b['frame'] != a['frame']+1 for a, b in zip(rows, rows[1:])):
        raise ValueError('Need consecutive frame intervals')
    if not (0 <= ui_cut <= 1 and 0 <= object_cut <= 1):
        raise ValueError('Invalid reduction')
    times = []
    for r in rows:
        if min(r['toUI'], r['objects']) < 0 or r['total'] <= 0 or r['toUI']+r['objects'] > r['total']+1e-6:
            raise ValueError('Invalid interval or overlapping stages')
        times.append(r['total']-ui_cut*r['toUI']-object_cut*r['objects'])
    spans = [sum(times[i:i+TARGET]) for i in range(len(times)-TARGET+1)]
    start = spans.index(max(spans))
    return dict(toUI_cut=ui_cut, objects_cut=object_cut, mean_ms=round(stats.mean(times),3),
                spans=len(spans), over_1s=sum(t>1000+1e-6 for t in spans),
                worst_start=rows[start]['frame'], worst_ms=round(spans[start],3),
                worst_excess_ms_per_frame=round(max(0,max(spans)-1000)/TARGET,3))


def trace_summary(rows):
    tail = sorted(rows, key=lambda r:r['total'], reverse=True)[:max(1,len(rows)//10)]
    def avg(sample,key):
        return stats.mean(r[key] for r in sample)
    stages = ('total','toUI','objects','present','hex','mount','candidate','fire','entries')
    cases = [budget(rows,*cuts) for cuts in SCENARIOS]
    i = cases[0]['worst_start'] - rows[0]['frame']
    worst = rows[i:i+TARGET]
    return dict(mean={k:round(avg(rows,k),3) for k in stages},
                slowest_decile_minus_mean={k:round(avg(tail,k)-avg(rows,k),3) for k in stages},
                worst_span_mean={k:round(avg(worst,k),3) for k in stages}, scenarios=cases)


def analyze(folder):
    # Use the existing validity checks for the deck, spawn count, logs and frame markers.
    import perf_dense as dense
    run = dense.analyze(folder)
    log = (folder/'HEXCore.log').read_text(encoding='utf-8',errors='replace')
    marks = [dense.pl.parse_kv_line(l) for l in log.splitlines() if 'BENCH mark ' in l]
    first, = [int(m['windows'])+1 for m in marks if m['tag']=='dense_start']
    end, = [int(m['windows']) for m in marks if m['tag']=='dense_end']
    windows = dense.pl.parse_perf_rows((folder/'MOExperience.log').read_text(errors='replace'))[first:end]
    if not windows or not all(w.get('f',0)>0 and w.get('ms',0)>0 for w in windows):
        raise ValueError('Invalid MOEE windows')
    frames = sum(w['f'] for w in windows)
    slow = max(windows, key=lambda w:w['ms']/w['f'])
    result = dict(run=folder.name, scenario=run["scenario"], logical_fps=run['dense_tps'], complete_windows=len(windows),
                  below_11=run['dense_below11_windows'], frames_in_windows=frames)
    for k in ('mapPass','frameGap','aftermap','msg','mapUI'):
        if all(k in w for w in windows):
            result[k+'_ms'] = round(sum(w[k]*w['f'] for w in windows)/frames/1000,3)
            result[k+'_slowest_window_ms'] = slow[k]/1000
    if 'PARITY1 freq=' in log:
        result['internal'] = trace_summary(read_trace(folder,internal_only=True))
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('runs', type=Path, nargs='+')
    print(json.dumps([analyze(d) for d in parser.parse_args().runs], indent=2))
