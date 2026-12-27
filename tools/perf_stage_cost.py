"""Offline stage report. Requires HEX_GAP_DIAG and HEX_STAGE_COST."""
import json
import re
import statistics as st
import sys
from pathlib import Path

from perf_parity import read_trace


def compare_spans(rows):
    if len(rows)!=240:
        raise ValueError('Need all 240 frames')
    diffs = {k:[] for k in ('pass1','pass2','toUI','objects','total')}
    means = {k:[] for k in diffs}
    for i in range(0,len(rows),8):
        a,b = [[r for r in rows[i:i+8] if r['trial']==j] for j in (0,1)]
        if any(len(g)!=4 or sum(r['frame']%2 for r in g)!=2 for g in (a,b)):
            raise ValueError('Unbalanced span trial')
        for key in diffs:
            x,y = (st.mean(r[key] for r in g) for g in (a,b))
            diffs[key].append(y-x)
            means[key].append(x)
    return {k:dict(original=round(st.mean(means[k]),4),candidate=round(st.mean(means[k])+st.mean(v),4),
                   delta=round(st.mean(v),4),block_se=round(st.stdev(v)/len(v)**.5,4)) for k,v in diffs.items()}


def summarize(folder, expected_order=None):
    rows = read_trace(folder, internal_only=True)
    lines = (folder/'HEXCore.log').read_text(errors='replace').splitlines()
    freq, = [int(m[1]) for line in lines if (m := re.search(r'PARITY1 freq=(\d+)', line))]
    records = [list(map(int,line.split()[1:])) for line in lines if line.startswith('HXD ')]
    if len(records) != len(rows):
        raise ValueError('Missing stage trace')
    layers = [list(map(int,line.split()[1:])) for line in lines if line.startswith('HXL ')]
    if layers and (len(layers)!=len(rows) or
                   any(len(a)!=10 or a[0]!=r['frame'] or a[1] not in (0,1) for a,r in zip(layers,rows))):
        raise ValueError('Bad layer trace')
    if expected_order is not None:
        if not layers or any(a[1]!=int(bool(expected_order) and (((i+2)%8<4)==(expected_order==1)))
                             for i,a in enumerate(layers)):
            raise ValueError('Unexpected or missing span order')
    valid = []
    for rec,row in zip(records,rows):
        if len(rec)!=96 or rec[0]!=row['frame']:
            raise ValueError('Invalid stage record')
        p = rec[6:12]
        if rec[1] or any(a>=b for a,b in zip(p[::2],p[1::2])) or min(p)<0 or sorted(p)!=p or p[-1]*1000/freq > row['toUI']+0.001:
            continue
        for i in range(3):
            row[f'pass{i}'] = (p[2*i+1]-p[2*i])*1000/freq
        row['between1and2'] = (p[4]-p[3])*1000/freq
        row['before0'] = p[0]*1000/freq
        row['after2'] = row['toUI']-p[5]*1000/freq
        if layers:
            a=layers[rec[0]-560]
            row['trial']=a[1]
            row['range_ms']=a[2]*1000/freq
            row['nested_mounts']=a[3]
            stamps = [0,*a[4:],p[-1]-p[-2]]
            if stamps == sorted(stamps):
                row['layers']=[(b-a)*1000/freq for a,b in zip(stamps,stamps[1:])]
        valid.append((rec,row))
    result = dict(valid=len(valid), excluded=len(rows)-len(valid))
    if expected_order is not None and len(valid)!=len(rows):
        raise ValueError('Incomplete map pass coverage')
    if not valid:
        return result
    for label,group in [('mean',valid),('slowest10pct',sorted(valid,key=lambda x:-x[1]['total'])[:max(1,len(valid)//10)])]:
        result[label] = {k:round(st.mean(r[k] for _,r in group),3) for k in
                         ('total','toUI','before0','pass0','pass1','between1and2','pass2','after2','objects')}
    result['range_per_frame'] = {name:round(st.mean(rec[i] for rec,_ in valid),2)
                                 for i,name in enumerate(('adjust','getter','check','needs_mods'),2)}
    if layers:
        complete = [r for _,r in valid if 'layers' in r]
        result['layer_frames']=len(complete)
        if complete:
            result['pass2_segments_ms']=[round(st.mean(s),4) for s in zip(*(r['layers'] for r in complete))]
        result['range_ms']=round(st.mean(r['range_ms'] for _,r in valid),4)
        result['nested_mounts']=round(st.mean(r['nested_mounts'] for _,r in valid),2)
        if len(valid)==240 and any(r['trial'] for _,r in valid):
            result['span_trial']=compare_spans(rows)
    result['rows_per_frame'] = {}
    for i in range(12):
        start = 12+7*i
        values = [sum(rec[j] for rec,_ in valid) for j in range(start,start+7)]
        if not values[0]:
            continue
        key = ('pass0','pass1','pass2','outside')[i//3]+'_'+('fast','indexed','shadow')[i%3]
        keys = ('calls','accepted','short','pixels','transparent_start','clipped','depth_fallback')
        result['rows_per_frame'][key] = {k:round(x/len(valid),1) for k,x in zip(keys,values)}
    return result


if __name__ == '__main__':
    for name in sys.argv[1:]:
        print(json.dumps(summarize(Path(name)),indent=2))
