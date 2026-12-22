"""Recompute timing statistics from the archived board CSVs. Python >=3.5."""
import csv
from pathlib import Path
from statistics import mean, pstdev

ROOT = Path(__file__).resolve().parent / 'results'
ORDER = 'fir1 fft1 fft2 fir2 fir3 fft3'.split()
BUDGET = 1024 * 1000000 / 44100

def read(tag):
    with (ROOT / 'raw' / (tag + '.csv')).open() as f:
        rows=list(csv.DictReader(f))
    expected=[('full',1024)]*215+[('partial',340),('tail',511)]
    if len(rows)!=len(expected):
        raise ValueError(tag+' invalid length')
    values=[]
    for i,(r,(kind,n)) in enumerate(zip(rows,expected),1):
        t=int(r['dsp_us'])
        if not (int(r['block'])==i and r['kind']==kind and int(r['frames'])==n
                and 2<=t<=65534 and t%2==0 and abs(float(r['dsp_ms'])-t/1000)<1e-7
                and abs(float(r['budget_ms'])-n*1000/44100)<0.000001
                and int(r['over_budget'])==int(t*44100>n*1000000)):
            raise ValueError('%s invalid record %d'%(tag,i))
        if kind=='full':
            values.append(t)
    return values

def summarize(tag,x):
    n=len(x)
    avg=mean(x)
    sd=pstdev(x)
    return [tag,n,'%.6f'%(avg/1000),'%.3f'%(min(x)/1000),
            '%.3f'%(sorted(x)[(95*n+99)//100-1]/1000),'%.3f'%(max(x)/1000),
            sum(t>BUDGET for t in x),max(x)-min(x),'%.6f'%sd,
            '%.6f'%(100*sd/avg),'%.6f'%(100*avg/BUDGET),'%.6f'%((BUDGET-avg)/1000)]

def main():
    with (ROOT/'board_results.csv').open() as f:
        archived={r['run']:r for r in csv.DictReader(f)}
    fields='run full mean_ms min_ms p95_ms max_ms over_budget range_us population_sd_us cv_percent budget_used_percent margin_ms archived_peak_lsb'.split()
    data={tag:read(tag) for tag in ORDER}
    rows=[]
    for tag in ORDER+['fir_all','fft_all']:
        tags=[t for t in ORDER if t.startswith(tag[:3])] if tag.endswith('_all') else [tag]
        row=summarize(tag,[u for t in tags for u in data[t]])
        for field,v in zip(fields[:7],row):
            if str(v)!=archived[tag][field]:
                raise ValueError(tag+' differs from board summary: '+field)
        row.append(max(int(archived[t]['peak_lsb']) for t in tags))
        rows.append(row)
        print(tag,'SD_us='+row[8],'CV_pct='+row[9])
    with (ROOT/'performance_summary.csv').open('w',newline='') as f:
        w=csv.writer(f,lineterminator='\n')
        w.writerow(fields)
        w.writerows(rows)
    print('TIMING_STATS_OK')

if __name__=='__main__':
    main()
