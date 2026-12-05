#!/usr/bin/env python3
"""Repair the validated DM8168 16K ALSA negotiation in both existing source copies."""
from datetime import datetime
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

MARKER='EX04_ALSA_BUFFER_16K_V1'
OLD='''    if(rate!=44100 || period!=1024 || buffer<2048 || buffer>8192) {
        fprintf(stderr,"ENGINE_FORMAT_REJECT rate=%u period=%lu buffer=%lu\\n",
            rate,(unsigned long)period,(unsigned long)buffer);
        snd_pcm_hw_params_free(hw); return -1;
    }
'''
NEW='''    /* EX04_ALSA_BUFFER_16K_V1: default PCM negotiates 16384 on this DM8168. */
    if(rate!=44100 || period!=1024 || buffer<2048 || buffer>16384) {
        fprintf(stderr,"ENGINE_FORMAT_REJECT device=%s stream=%s rate=%u period=%lu buffer=%lu allowed_buffer=2048..16384\\n",
            device,stream==SND_PCM_STREAM_CAPTURE?"capture":"playback",
            rate,(unsigned long)period,(unsigned long)buffer);
        snd_pcm_hw_params_free(hw); errno=EINVAL; return -1;
    }
'''
PROTOCOL_OLD='允许 2048..8192 帧并打印实际值；无法满足就失败，不静默改变采样率。\n'
PROTOCOL_NEW=('继续请求 4096 帧，允许协商至 2048..16384 帧并打印实际值；无法满足就失败，不静默改变采样率。\n'
              'DM8168 的 default PCM 实测返回 16384。此值是声卡缓冲容量，四槽应用队列不变；\n'
              '16384/44100 约为 371.5 ms 的容量，不代表实测端到端延迟。实时性仍需板端单独测量。\n')

def fix_source(text):
    if text.count(NEW)==1 and OLD not in text:
        return text
    if text.count(OLD)!=1 or MARKER in text:
        raise ValueError('unrecognized engineIo.c; sources unchanged')
    return text.replace(OLD,NEW)

def fix_protocol(text):
    if text.count(PROTOCOL_NEW)==1 and PROTOCOL_OLD not in text: return text
    if text.count(PROTOCOL_OLD)!=1: raise ValueError('unrecognized protocol; sources unchanged')
    return text.replace(PROTOCOL_OLD,PROTOCOL_NEW)

def main():
    project=Path('/home/user/ex04')
    sdk=project/'build/rpe_1_00_00_12'
    if project.resolve()!=project or sdk.resolve()!=sdk:
        raise ValueError('refusing unexpected resolved project/SDK path')
    manifest=sdk/'ex04-source-manifest.json'
    pairs=[(name,project/'host/engine'/name,sdk/'ex04/host/engine'/name)
           for name in ['audioEngine.c','engineIo.c','engineCli.c']]
    docs=[project/'host/engine/PROTOCOL.md',sdk/'ex04/host/engine/PROTOCOL.md']
    for path in [manifest,*docs,*[p for _,a,b in pairs for p in [a,b]]]:
        if not path.is_file() or path.resolve()!=path:
            raise ValueError('missing or redirected target: '+str(path))
    record=json.loads(manifest.read_text())
    if not isinstance(record.get('sha256'),dict):
        raise ValueError('unrecognized SDK source manifest')
    compiler=Path('/home/user/arm-2014.05/bin/arm-none-linux-gnueabi-gcc')
    sysroot=Path('/home/user/ti-ezsdk_dm816x-evm_5_05_01_04/linux-devkit/arm-none-linux-gnueabi')
    kernel=sysroot/'usr/src/linux-2.6.37-psp04.04.00.01-headers/include'
    for path in [compiler,kernel/'asm/sigcontext.h',sysroot/'usr/include/alsa/asoundlib.h']:
        if not path.is_file(): raise ValueError('missing compiler/header: '+str(path))
    plans=[]
    for name,local,built in pairs:
        a,b=local.read_text(),built.read_text()
        if name=='engineIo.c':
            a,b=fix_source(a),fix_source(b)
            if 'EX04_CLOCK_INCLUDE_FIRST_V1' not in a:
                raise ValueError('clock repair missing; sources unchanged')
        if name=='engineCli.c' and 'EX04_C99_STDIO_V1' not in a:
            raise ValueError('stdio repair missing; sources unchanged')
        if a!=b: raise ValueError('project/SDK source mismatch: '+name)
        plans.extend([(local,a.encode()),(built,b.encode())])
    docplans=[(path,fix_protocol(path.read_text()).encode()) for path in docs]
    if docplans[0][1]!=docplans[1][1]: raise ValueError('project/SDK protocol mismatch')
    logparent=project/'logs';logparent.mkdir(exist_ok=True)
    logdir=Path(tempfile.mkdtemp(prefix='alsa-buffer-'+datetime.now().strftime('%Y%m%d-%H%M%S')+'-',
                                 dir=str(logparent)))
    journal=[]
    base=[str(compiler),'--sysroot='+str(sysroot),'-Wall','-Wextra',
          '-Werror=implicit-function-declaration','-I'+str(kernel),'-fsyntax-only']
    for index,(path,data) in enumerate(plans):
        candidate=logdir/(str(index)+'-'+path.name);candidate.write_bytes(data)
        for label,flags in [('sdk-default',[]),('gnu90',['-std=gnu90']),('gnu99',['-std=gnu99'])]:
            argv=[*base,'-I'+str(path.parent),*flags,str(candidate)]
            result=subprocess.run(argv,capture_output=True,text=True)
            (logdir/(str(index)+'-'+label+'.log')).write_text(result.stdout+result.stderr)
            journal.append({'source':str(path),'mode':label,'argv':argv,'exit':result.returncode})
            (logdir/'probes.json').write_text(json.dumps(journal,indent=2)+'\n')
            if result.returncode:
                print(result.stdout+result.stderr)
                raise ValueError('real ARM syntax check failed; sources unchanged; logs: '+str(logdir))
    fixed=next(data for path,data in plans if path==sdk/'ex04/host/engine/engineIo.c')
    digest=hashlib.sha256(fixed).hexdigest()
    for name,_,built in pairs:
        data=next(data for path,data in plans if path==built)
        record['sha256']['host/engine/'+name]=hashlib.sha256(data).hexdigest()
    record['engine_alsa_buffer_fix']=MARKER
    record['alsa_buffer_patch_sha256']=hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    record.setdefault('sdk_fixups_sha256',{})['ex04/host/engine/engineIo.c']=digest
    record['sha256']['host/engine/PROTOCOL.md']=hashlib.sha256(docplans[0][1]).hexdigest()
    plans.extend(docplans)
    for path,data in plans:
        if path.read_bytes()!=data: path.write_bytes(data)
    manifest.write_bytes((json.dumps(record,indent=2)+'\n').encode())
    hashes=''.join(hashlib.sha256(path.read_bytes()).hexdigest()+'  '+str(path.relative_to(project))+'\n'
                   for path in [*[p for p,_ in plans],manifest])
    (logdir/'PATCHED_SHA256SUMS').write_bytes(hashes.encode())
    print('ALSA_BUFFER_PATCH_OK='+str(logdir))
    print('ENGINE_IO_SHA256='+digest)
    print('All 18 real ARM syntax checks passed; full SDK build and board retest are still required.')

if __name__=='__main__':
    try: main()
    except (OSError,ValueError) as error: raise SystemExit(str(error))
