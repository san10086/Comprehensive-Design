#!/usr/bin/env python3
"""Analyze one DM8168 batch on Ubuntu. No external packages required."""
import array, csv, hashlib, re, sys, wave
from pathlib import Path
base=Path(__file__).resolve().parent
root=Path('/home/user/ti-ezsdk_dm816x-evm_5_05_01_04/filesystem/ezsdk-dm816x-evm-rootfs/home/root/dsp-fir-vs-fft')
def check(ok,msg):
    if not ok: raise SystemExit('INVALID: '+str(msg))
def readwav(path):
    with wave.open(str(path),'rb') as w:
        check((w.getnchannels(),w.getsampwidth(),w.getframerate(),w.getnframes())==(2,2,44100,221011),path)
        a=array.array('h'); a.frombytes(w.readframes(221011))
        if sys.byteorder!='little': a.byteswap()
        check(len(a)==442022,path)
        return a
def stats(v):
    n=len(v); p=sorted(v)[(95*n+99)//100-1]
    return [n, sum(v)/1000.0/n,min(v)/1000.,p/1000.,max(v)/1000.,sum(t*44100>1024000000 for t in v)]
def main(d):
    order='fir1 fft1 fft2 fir2 fir3 fft3'.split()
    check((d/'order.txt').read_text().split()==order,'run order')
    hashes=(d/'files.txt').read_text()
    for name in ['input.wav','hrir/elev40/L40e045a.wav','hrir/elev40/R40e045a.wav']:
        raw=(base/('assets/hrir/mit_kemar/'+name[5:] if name.startswith('hrir/') else name)).read_bytes()
        check(any(h(raw).hexdigest()+'  '+name in hashes for h in [hashlib.md5,hashlib.sha256]),name)
    ref=readwav(base/'reference.wav')
    rows=[]; times={'fir':[],'fft':[]}; ok=True
    for tag in order:
        p=d/tag; kind=tag[:3]; mode=6 if kind=='fir' else 10
        log=(p/'run.log').read_text(errors='replace')
        check(re.search('RPE configured: version=5 mode=%d A=46845 .*pairs=1 .*tail=511'%mode,log),tag)
        with (p/'blocks.csv').open() as stream:
            pairs=[(int(x['frames']),int(x['dsp_us'])) for x in csv.DictReader(stream)]
        check([f for f,t in pairs]==[1024]*215+[340,511] and all(0<t<=65534 and not t%2 for f,t in pairs),tag)
        check(pairs==[(int(f),int(t)) for f,t in re.findall(r'^DSP_TIME,(\d+),(\d+)$',log,re.M)],tag+' log mismatch')
        v=[t for f,t in pairs[:215]]; times[kind].extend(v)
        pcm=readwav(p/'output.wav')
        diff=[abs(x-y) for x,y in zip(pcm,ref)]
        limit=0 if kind=='fir' else 1
        ok=ok and max(diff)<=limit
        rows.append([tag]+stats(v)+[max(diff),max(diff[-1022:]),sum(diff)/len(diff),sum(x>1 for x in diff)])
    for k in ['fir','fft']: rows.append([k+'_all']+stats(times[k])+['']*4)
    dst=base/(d.name+'-comparison.csv')
    with dst.open('w',newline='') as f:
        writer=csv.writer(f)
        writer.writerow('run,full,mean_ms,min_ms,p95_ms,max_ms,over_budget,peak_lsb,tail_peak_lsb,mae_lsb,over_1_lsb'.split(','))
        for r in rows:
            writer.writerow(r)
            print('%s n=%d mean=%.6f min=%.3f P95=%.3f max=%.3f ms late=%d'%tuple(r[:7]),'peak_LSB='+str(r[7]) if r[7]!='' else '')
    print(dst)
    check(ok,'PCM mismatch: FIR must match archived output, FFT tolerance 1 LSB. Inspect comparison.csv.')
    ratio=sum(times['fir'])/float(sum(times['fft']))
    print('FIR_mean / FFT_mean = %.4f ; FFT time reduction = %.2f%%'%(ratio,100*(1-1/ratio)))
    print('NUMERIC_OK')
if __name__=='__main__':
    if len(sys.argv)==2: folder=Path(sys.argv[1])
    else:
        batches=sorted(root.glob('ab-*'),key=lambda p:p.stat().st_mtime)
        check(batches,'no board results; pass path to ab-*')
        folder=batches[-1]
    print('Batch:',folder)
    main(folder)
