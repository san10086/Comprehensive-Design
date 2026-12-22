"""Package one successful batch for MATLAB Online. Python 3.5+."""
import io, json, sys, wave, zipfile
from pathlib import Path

def require(ok, msg):
    if not ok:
        raise ValueError(str(msg))

def pack(batch):
    codes = [32400,32490,32580,46845,54250]
    if batch.name.startswith('validation-pilot-'):
        codes = [46845]
    else:
        require(batch.name.startswith('validation-full-'), 'Expected a validation batch')
    files = {}
    for code in codes:
        e, a = code//360-90, code%360
        tag = 'el%d_az%03d' % (e,a)
        d = batch/str(code)
        log = (d/'run.log').read_text(errors='replace').splitlines()
        finals = [json.loads(x.split(' ',1)[1]) for x in log if x.startswith('ENGINE_FINAL ')]
        require(len(finals)==1 and 'TRACE_OK frames=441344' in log, tag)
        r = finals[0]
        require(r['ok'] and r['state']=='stopped' and r['a']==code and r['mode']==10,tag)
        require(any(x.startswith('RPE configured: version=5 mode=10 A=%d '%code) and 'pairs=1 ' in x and 'tail=511' in x for x in log),tag)
        for k in ('captured','processed','played'):
            require(r[k]==431,(tag,k))
        for k in ('capture_frames','playback_frames'):
            require(r[k]==441344,(tag,k))
        for k in ('dropped','history_resets','capture_xruns','playback_xruns','configure_calls'):
            require(r[k]==0,(tag,k))
        for name in ('input','output'):
            pcm = (d/(name+'.pcm')).read_bytes()
            require(len(pcm)==441344*4 and pcm.strip(b'\0'), (tag,name,'size or silence'))
            buf = io.BytesIO()
            with wave.open(buf,'wb') as f:
                f.setparams((2,2,44100,0,'NONE','not compressed'))
                f.writeframes(pcm)
            files[tag+'_'+name+'.wav'] = buf.getvalue()
        for ear in 'LR':
            name = '%s%de%03da.wav'%(ear,e,a)
            files[name] = (batch.parent/'hrir'/('elev%d'%e)/name).read_bytes()
        print(tag,'441344 frames')
    files['verify_live.m'] = Path(__file__).with_name('verify_live.m').read_bytes()
    files['directions.txt'] = ('\n'.join(map(str,codes))+'\n').encode()
    dest = batch.name+'-matlab.zip'
    with zipfile.ZipFile(dest,'x',zipfile.ZIP_DEFLATED) as z:
        for k in sorted(files):
            z.writestr(k,files[k])
    print('EXPORT_OK', dest)

if __name__=='__main__':
    if len(sys.argv)!=2:
        sys.exit('Usage: python3 export.py /path/to/validation-full-batch')
    pack(Path(sys.argv[1]).resolve())
