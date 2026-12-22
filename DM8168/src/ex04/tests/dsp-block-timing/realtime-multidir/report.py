"""Reproduce the archived batch using only Python 3.5+ standard library."""
from pathlib import Path
from statistics import mean, pstdev
import csv, json
R=Path(__file__).resolve().parent/'results'
B=1024*1e6/44100
codes=[32400,32490,32580,46845,54250]
order=codes+codes[2:]+codes[:2]+codes[4:]+codes[:4]
def read(name):
    with (R/name).open() as f: return list(csv.DictReader(f))
def save(name,rows):
    with (R/name).open('w',newline='') as f:
        w=csv.writer(f,lineterminator='\n')
        for row in rows: w.writerow(['%.6f'%x if isinstance(x,float) else x for x in row])
def check(test,label):
    if not test: raise ValueError(label)
def timing(x):
    n=len(x); m=mean(x); sd=pstdev(x)
    return [n,m/1000,min(x)/1000,sorted(x)[(95*n+99)//100-1]/1000,max(x)/1000,sd,100*sd/m,max(x)-min(x),100*m/B,(B-m)/1000,sum(t>B for t in x)]
timing_head='blocks mean_ms min_ms p95_ms max_ms sd_us cv_pct range_us budget_pct margin_ms late'.split()
counters='captured processed played dropped capture_xruns playback_xruns over_budget service_over_budget clipped_samples'.split()
def getdata():
    logs=[json.loads(s) for s in (R/'engine.jsonl').read_text().splitlines()]
    rows=read('runs.csv')
    check(len(rows)==len(logs)==15,'batch length')
    data=[]
    for i,(code,r,e) in enumerate(zip(order,rows,logs),1):
        log_tag='%02d-%d'%(i,code)
        tag='%02d-%de%03d'%(i,code//360-90,code%360)
        check(int(r['elevation'])==code//360-90 and int(r['azimuth'])==code%360,tag)
        check(r['run']==tag and e['run']==log_tag and e['mode']==10 and e['a']==code and e['ok'] and e['state']=='stopped',tag)
        rec=read('raw/'+tag+'.csv')
        x=[int(b['dsp_us']) for b in rec]
        check(len(x)==2584 and all(int(b['block'])==j and int(b['frames'])==1024 and 2<=t<=65534 and t%2==0 and abs(float(b['dsp_ms'])-t/1000)<1e-8 for j,(b,t) in enumerate(zip(rec,x),1)),tag)
        check(e['capture_frames']==e['playback_frames']==2584*1024 and all(e[c]==int(r[c])==(2584 if c in counters[:3] else 0) for c in counters),tag)
        stats=timing(x)
        check(all(abs(float(r[k])-val)<1e-8 for k,val in zip(['blocks','dsp_mean_ms','dsp_min_ms','dsp_p95_ms','dsp_max_ms','dsp_sd_us','dsp_late','arm_call_mean_ms'],stats[:6]+[stats[-1],e['process_total_us']/2584000])),tag)
        data.append((code,x,e))
    return data
def main():
    data=getdata()
    out=[['direction','elevation','azimuth','run_count']+timing_head+['arm_call_ms','arm_minus_dsp_ms','arm_call_max_ms','input_to_write_max_ms']+counters]
    for c in codes+[None]:
        g=[(x,e) for code,x,e in data if c is None or code==c]
        v=[a for x,e in g for a in x]
        arm=sum(e['process_total_us'] for x,e in g)/len(v)/1000
        label = 'el%d_az%03d' % (c//360-90,c%360) if c is not None else 'all'
        angles = [c//360-90,c%360] if c is not None else ['','']
        out.append([label]+angles+[len(g)]+timing(v)+[arm,arm-mean(v)/1000,max(e['process_max_us'] for x,e in g)/1000,max(e['input_to_write_max_us'] for x,e in g)/1000]+[sum(e[f] for x,e in g) for f in counters])
    # Reuse the three offline measurements archived in the parent test.
    base=[]
    for i in range(1,4):
        path=R.parent.parent/'results'/('run%d.csv'%i)
        if not path.is_file():
            raise SystemExit('Missing '+str(path)+'; place realtime-multidir under dsp-block-timing.')
        with path.open(encoding='utf-8-sig', newline='') as f:
            full=[r for r in csv.DictReader(f) if r['kind']=='full']
        check(len(full)==215 and all(int(r['frames'])==1024 for r in full),str(path))
        values=[int(r['dsp_us']) for r in full]
        check(all(2<=t<=65534 and t%2==0 for t in values),str(path))
        base.extend(values)
    save('performance_summary.csv',out)
    save('input_modes.csv',[['mode']+timing_head,['file_40e045']+timing(base),['live_40e045']+timing([a for c,x,e in data if c==46845 for a in x])])
    print('REPORT_OK 15 runs / 38760 blocks')
if __name__=='__main__': main()
