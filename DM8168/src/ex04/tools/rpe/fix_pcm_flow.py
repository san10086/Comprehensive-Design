#!/usr/bin/env python3
"""Install the checksum-verified PCM flow repair in both existing source copies."""
from datetime import datetime
import base64
import zlib
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

MARKER='EX04_PCM_FLOW_V1'
PAYLOAD = {
  "engineIo.c": {
    "before_sha256": "586660007150bc27a89395f0e66bde22f1bc0a4ca3258725a5810db2c84785e8",
    "after_sha256": "8cdad63fefda8f57d7cabd893450008fad8c96fbdce7ed4ec2a9d6990d105d42",
    "zlib_base64": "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"
  },
  "PROTOCOL.md": {
    "before_sha256": "3e017f3e9ebc67f06382e387e5b248bc19bc2611572367751f2bc232920623eb",
    "after_sha256": "08ee1cb9dc6189cdb6548283f389b1035cea468d72f6f71e9279cd5ce38e737d",
    "zlib_base64": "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"
  }
}

def fix_file(name,text):
    item=PAYLOAD[name]
    digest=hashlib.sha256(text.encode()).hexdigest()
    # Current v5 documentation already includes the PCM repair. Preserve this
    # reviewed revision instead of replacing it with the historical payload.
    if name=='PROTOCOL.md' and digest=='0b897950519d1aed90c4ddaa7aae62233bded4ca8d723802e015eb3d81119f35':
        return text
    if digest==item['after_sha256']: return text
    if digest!=item['before_sha256']:
        raise ValueError('unrecognized '+name+' hash; sources unchanged')
    data=zlib.decompress(base64.b64decode(item['zlib_base64']))
    if hashlib.sha256(data).hexdigest()!=item['after_sha256']:
        raise ValueError('patch payload checksum mismatch; sources unchanged')
    return data.decode()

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
            a,b=fix_file('engineIo.c',a),fix_file('engineIo.c',b)
            if 'EX04_CLOCK_INCLUDE_FIRST_V1' not in a:
                raise ValueError('clock repair missing; sources unchanged')
        if name=='engineCli.c' and 'EX04_C99_STDIO_V1' not in a:
            raise ValueError('stdio repair missing; sources unchanged')
        if a!=b: raise ValueError('project/SDK source mismatch: '+name)
        plans.extend([(local,a.encode()),(built,b.encode())])
    docplans=[(path,fix_file('PROTOCOL.md',path.read_text()).encode()) for path in docs]
    if docplans[0][1]!=docplans[1][1]: raise ValueError('project/SDK protocol mismatch')
    logparent=project/'logs';logparent.mkdir(exist_ok=True)
    logdir=Path(tempfile.mkdtemp(prefix='pcm-flow-'+datetime.now().strftime('%Y%m%d-%H%M%S')+'-',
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
    record['engine_pcm_flow_fix']=MARKER
    record['pcm_flow_patch_sha256']=hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    record.setdefault('sdk_fixups_sha256',{})['ex04/host/engine/engineIo.c']=digest
    record['sha256']['host/engine/PROTOCOL.md']=hashlib.sha256(docplans[0][1]).hexdigest()
    plans.extend(docplans)
    for path,data in plans:
        if path.read_bytes()!=data: path.write_bytes(data)
    manifest.write_bytes((json.dumps(record,indent=2)+'\n').encode())
    hashes=''.join(hashlib.sha256(path.read_bytes()).hexdigest()+'  '+str(path.relative_to(project))+'\n'
                   for path in [*[p for p,_ in plans],manifest])
    (logdir/'PATCHED_SHA256SUMS').write_bytes(hashes.encode())
    print('PCM_FLOW_PATCH_OK='+str(logdir))
    print('ENGINE_IO_SHA256='+digest)
    print('All 18 real ARM syntax checks passed; full SDK build and board retest are still required.')

if __name__=='__main__':
    try: main()
    except (OSError,ValueError) as error: raise SystemExit(str(error))
