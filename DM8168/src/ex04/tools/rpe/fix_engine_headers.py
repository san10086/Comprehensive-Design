#!/usr/bin/env python3
"""Preflight all three engine files in SDK-default/GNU90/GNU99 modes, then patch.

Run manually on the existing project. No SSH, upload, SDK-header changes or
disabled diagnostics. The previous time.h ordering repair is retained.
"""
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from datetime import datetime

MARKER = 'EX04_C99_STDIO_V1'
PREFIX = ('/* EX04_C99_STDIO_V1: request snprintf with the vendor\'s GNU90 build rules. */\n'
          '#ifndef _ISOC99_SOURCE\n#define _ISOC99_SOURCE 1\n#endif\n')

def fix_cli(text):
    if text.startswith(PREFIX+'#define _POSIX_C_SOURCE 200809L\n'):
        return text
    if not text.startswith('#define _POSIX_C_SOURCE 200809L\n') or MARKER in text:
        raise ValueError('unrecognized engineCli.c; nothing changed')
    if text.count('#include <stdio.h>') != 1:
        raise ValueError('missing/duplicate real stdio include; nothing changed')
    return PREFIX+text

def main():
    project = Path('/home/user/ex04')
    sdk = project/'build/rpe_1_00_00_12'
    if project.resolve()!=project or sdk.resolve()!=sdk:
        raise ValueError('refusing unexpected resolved project/SDK path')
    manifest = sdk/'ex04-source-manifest.json'
    pairs = [(name, project/'host/engine'/name, sdk/'ex04/host/engine'/name)
             for name in ['audioEngine.c','engineIo.c','engineCli.c']]
    for path in [manifest,*[p for _,a,b in pairs for p in [a,b]]]:
        if not path.is_file() or path.resolve()!=path:
            raise ValueError('missing or redirected target: '+str(path))
    record = json.loads(manifest.read_text())
    if not isinstance(record.get('sha256'),dict):
        raise ValueError('unrecognized SDK source manifest')
    compiler = Path('/home/user/arm-2014.05/bin/arm-none-linux-gnueabi-gcc')
    sysroot = Path('/home/user/ti-ezsdk_dm816x-evm_5_05_01_04/linux-devkit/arm-none-linux-gnueabi')
    kernel = sysroot/'usr/src/linux-2.6.37-psp04.04.00.01-headers/include'
    for path in [compiler,kernel/'asm/sigcontext.h',sysroot/'usr/include/stdio.h',
                 sysroot/'usr/include/alsa/asoundlib.h']:
        if not path.is_file():
            raise ValueError('missing compiler/header: '+str(path))
    plans = []
    for name,local,built in pairs:
        a,b = local.read_text(),built.read_text()
        if name=='engineCli.c': a,b = fix_cli(a),fix_cli(b)
        if a!=b:
            raise ValueError('project/SDK source mismatch beyond stdio repair: '+name)
        plans.extend([(name,local,a.encode()),(name,built,b.encode())])
    logparent = project/'logs'
    logparent.mkdir(exist_ok=True)
    logdir = Path(tempfile.mkdtemp(prefix='engine-headers-'+datetime.now().strftime('%Y%m%d-%H%M%S')+'-',
                                   dir=str(logparent)))
    context = []
    for name in ['features.h','stdio.h','sys/cdefs.h','bits/time.h']:
        path=sysroot/'usr/include'/name
        if path.is_file():
            lines=path.read_text(errors='replace').splitlines()
            matches=set()
            for i,line in enumerate(lines):
                if any(word in line for word in ['_ISOC99_SOURCE','__USE_ISOC99','__STDC_VERSION__',
                                                '_POSIX_C_SOURCE','snprintf','CLOCK_MONOTONIC']):
                    matches.update(range(max(0,i-2),min(len(lines),i+4)))
            context.append(str(path)+'\n'+'\n'.join(str(i+1)+': '+lines[i] for i in sorted(matches)))
    (logdir/'sdk-header-context.log').write_text('\n\n'.join(context)+'\n')
    base=[str(compiler),'--sysroot='+str(sysroot),'-Wall','-Wextra',
          '-Werror=implicit-function-declaration','-I'+str(kernel)]
    # Record actual default compiler/libc features before and after the request.
    for label,prefix in [('before',''),('after',PREFIX)]:
        result=subprocess.run([*base,'-dM','-E','-x','c','-'],
            input=prefix+'#define _POSIX_C_SOURCE 200809L\n#include <stdio.h>\n',
            capture_output=True,text=True)
        (logdir/('features-'+label+'.log')).write_text(result.stdout+result.stderr)
        if result.returncode:
            raise ValueError('real ARM feature probe failed; sources unchanged; logs: '+str(logdir))
    journal=[]
    # The original default-mode compile is evidence only; all candidate modes
    # below must pass before any source or SDK manifest is modified.
    for index,(name,path,data) in enumerate(plans):
        candidate=logdir/(str(index)+'-'+name)
        candidate.write_bytes(data)
        flags=[*base,'-I'+str(path.parent),'-fsyntax-only']
        if name=='engineCli.c':
            before=subprocess.run([*flags,'-H',str(path)],capture_output=True,text=True)
            (logdir/('before-'+str(index)+'.log')).write_text(before.stdout+before.stderr)
        for mode,standard in [('sdk-default',[]),('gnu90',['-std=gnu90']),('gnu99',['-std=gnu99'])]:
            argv=[*flags,*standard,str(candidate)]
            result=subprocess.run(argv,capture_output=True,text=True)
            (logdir/(str(index)+'-'+mode+'.log')).write_text(result.stdout+result.stderr)
            journal.append({'source':str(path),'mode':mode,'argv':argv,'exit':result.returncode})
            (logdir/'probes.json').write_text(json.dumps(journal,indent=2)+'\n')
            if result.returncode:
                print(result.stdout+result.stderr)
                raise ValueError('real ARM engine preflight failed; sources unchanged; logs: '+str(logdir))
    for name,local,built in pairs:
        data=next(data for n,p,data in plans if p==built)
        record['sha256']['host/engine/'+name]=hashlib.sha256(data).hexdigest()
    record['engine_stdio_fix']=MARKER
    record['engine_headers_patch_sha256']=hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    fixed=next(data for n,p,data in plans if n=='engineCli.c')
    record.setdefault('sdk_fixups_sha256',{})['ex04/host/engine/engineCli.c']=hashlib.sha256(fixed).hexdigest()
    for _,path,data in plans:
        if path.read_bytes()!=data: path.write_bytes(data)
    manifest.write_bytes((json.dumps(record,indent=2)+'\n').encode())
    hashes=''.join(hashlib.sha256(path.read_bytes()).hexdigest()+'  '+str(path.relative_to(project))+'\n'
                   for path in [*[p for _,p,_ in plans],manifest])
    (logdir/'PATCHED_SHA256SUMS').write_bytes(hashes.encode())
    print('ENGINE_HEADERS_PATCH_OK='+str(logdir))
    print('ENGINE_CLI_SHA256='+hashlib.sha256(fixed).hexdigest())
    print('All 18 real ARM syntax checks passed; full SDK link remains to be checked.')

if __name__=='__main__':
    try:
        main()
    except (OSError,ValueError) as error:
        raise SystemExit(str(error))
