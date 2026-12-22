"""Analyze one original pilot log or a new board batch using Python 3.5+."""
import csv,json,sys,re
from pathlib import Path
from statistics import mean,pstdev
p=Path(sys.argv[1]).resolve()
codes=[32400,32490,32580,46845,54250]
if p.is_dir():
    full=p.name.startswith('rt-full-')
    expected=(codes+codes[2:]+codes[:2]+codes[4:]+codes[:4]) if full else [46845]
    paths=[p/('%02d-%d.log'%(i,a)) for i,a in enumerate(expected,1)]
    n=2584 if full else 431
else:
    expected=[46845]; paths=[p]; n=None
out=Path.cwd()/(p.name+'-analysis')
out.mkdir(exist_ok=True)
fields='run elevation azimuth blocks audio_s elapsed_s init_end_us first_block_us dsp_mean_ms dsp_min_ms dsp_p95_ms dsp_max_ms dsp_sd_us dsp_late arm_call_mean_ms captured processed played dropped capture_xruns playback_xruns over_budget service_over_budget clipped_samples'.split()
rows=[]
def check(ok,msg):
    if not ok: raise SystemExit('CHECK FAILED '+str(path)+' '+msg)
for i,(path,a) in enumerate(zip(paths,expected),1):
    # The board logs retain numeric direction codes. CSVs use HRIR angles.
    tag='%02d-%de%03d'%(i,a//360-90,a%360)
    t=path.read_text(errors='replace')
    events=re.findall(r'^ENGINE_FINAL (.*)$',t,re.M)
    check(len(events)==1,'final')
    r=json.loads(events[0])
    check(r['ok'] and r['state']=='stopped' and r['mode']==(10 if n else 6),'state')
    check(re.search(r'^RPE configured: version=5 mode=%d A=%d .*pairs=1 .*tail=511'%(r['mode'],a),t,re.M),'direction')
    samples=re.findall(r'^DSP_TIME,(\d+),(\d+)$',t,re.M)
    v=[int(y) for x,y in samples if x=='1024']
    k=len(v)
    check(k and k==len(samples)==r['processed'] and all(2<=u<=65534 and u%2==0 for u in v),'timing')
    check(k==r['captured']==r['played'] and k*1024==r['capture_frames']==r['playback_frames'],'counts')
    check(not n or k==n,'duration')
    def stamp(key):
        m=re.search('^RT_'+key+'=(\\d+)',t,re.M)
        return int(m.group(1)) if m else ''
    init,first=stamp('INIT_END_US'),stamp('FIRST_BLOCK_US')
    check(not n or (init!='' and first!='' and init<=first),'startup')
    late=sum(u*44100>1024000000 for u in v)
    row=[tag,a//360-90,a%360,k,k*1024/44100,r['elapsed_us']/1e6,init,first,mean(v)/1000,min(v)/1000,sorted(v)[(95*k+99)//100-1]/1000,max(v)/1000,pstdev(v),late,r['process_total_us']/k/1000]+[r[f] for f in fields[15:]]
    rows.append(row)
    print('%s full=%d audio=%.4fs DSP mean=%.6fms P95=%.3fms max=%.3fms late=%d'%(tag,k,row[4],row[8],row[10],row[11],late))
    with (out/(tag+'.csv')).open('w',newline='') as f:
        w=csv.writer(f); w.writerow(['block','frames','dsp_us','dsp_ms'])
        for i,u in enumerate(v,1): w.writerow([i,1024,u,u/1000])
with (out/'summary.csv').open('w',newline='') as f:
    w=csv.writer(f); w.writerow(fields); w.writerows(rows)
print(out)
print('REVIEW_COUNTERS' if any(row[13] or any(row[18:]) for row in rows) else 'TIMING_OK')
