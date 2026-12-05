#!/usr/bin/env python3
"""Repair the existing EX04 source and isolated SDK after ARM clock compile failure.

No SSH, upload, original SDK changes, or system-header changes. Both candidate
sources must pass the real ARM syntax check before either source is written.
"""
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from datetime import datetime

MARKER = 'EX04_CLOCK_INCLUDE_FIRST_V1'
PREFIX = ('#define _POSIX_C_SOURCE 200809L\n'
          '/* EX04_CLOCK_INCLUDE_FIRST_V1: load complete clock definitions before legacy\n'
          ' * ALSA/stat headers can request only struct timespec from the SDK time headers. */\n'
          '#include <time.h>\n')

def fix_source(text):
    if text.startswith(PREFIX):
        return text
    first = '#define _POSIX_C_SOURCE 200809L\n'
    include = '#include <time.h>\n'
    if not text.startswith(first) or text.count(include) != 1 or MARKER in text:
        raise ValueError('unrecognized engineIo.c; nothing changed')
    return PREFIX + text[len(first):].replace(include, '')

def main():
    project = Path('/home/user/ex04')
    sdk = project / 'build/rpe_1_00_00_12'
    if project.resolve() != project or sdk.resolve() != sdk:
        raise ValueError('refusing unexpected resolved project/SDK path')
    sources = [project/'host/engine/engineIo.c', sdk/'ex04/host/engine/engineIo.c']
    manifest = sdk/'ex04-source-manifest.json'
    for path in [*sources, manifest]:
        if not path.is_file() or path.resolve() != path:
            raise ValueError('missing or redirected patch target: ' + str(path))
    compiler = Path('/home/user/arm-2014.05/bin/arm-none-linux-gnueabi-gcc')
    sysroot = Path('/home/user/ti-ezsdk_dm816x-evm_5_05_01_04/linux-devkit/arm-none-linux-gnueabi')
    kernel = sysroot/'usr/src/linux-2.6.37-psp04.04.00.01-headers/include'
    for path in [compiler, kernel/'asm/sigcontext.h', sysroot/'usr/include/time.h',
                 sysroot/'usr/include/alsa/asoundlib.h']:
        if not path.is_file():
            raise ValueError('missing real compiler/header: ' + str(path))
    record = json.loads(manifest.read_text())
    if not isinstance(record.get('sha256'), dict):
        raise ValueError('unrecognized build source manifest')
    logparent = project/'logs'
    logparent.mkdir(exist_ok=True)
    logdir = Path(tempfile.mkdtemp(prefix='clock-fix-'+datetime.now().strftime('%Y%m%d-%H%M%S')+'-',
                                   dir=str(logparent)))
    context = []
    for name in ['time.h','bits/time.h','sys/stat.h','alsa/asoundlib.h','alsa/global.h','features.h']:
        path = sysroot/'usr/include'/name
        if path.is_file():
            matches = [str(i)+': '+line for i,line in enumerate(path.read_text(errors='replace').splitlines(),1)
                       if any(s in line for s in ['CLOCK_', '_TIME_H', '__need_timespec',
                           '__USE_POSIX199309', '_POSIX_C_SOURCE', 'time.h'])]
            context.append(str(path)+'\n'+'\n'.join(matches[:100]))
    (logdir/'sdk-header-context.log').write_text('\n\n'.join(context)+'\n')
    candidates = []
    journal = []
    for index,path in enumerate(sources):
        original = path.read_text()
        candidate = fix_source(original)
        probe = logdir/('engineIo-candidate-'+str(index)+'.c')
        probe.write_bytes(candidate.encode())
        flags = [str(compiler), '--sysroot='+str(sysroot), '-std=c99', '-Wall', '-Wextra',
                 '-Werror=implicit-function-declaration', '-I'+str(kernel), '-I'+str(path.parent),
                 '-fsyntax-only', '-H']
        before = subprocess.run([*flags,str(path)],capture_output=True,text=True)
        after = subprocess.run([*flags,str(probe)],capture_output=True,text=True)
        (logdir/('before-'+str(index)+'.log')).write_text(before.stdout+before.stderr)
        (logdir/('after-'+str(index)+'.log')).write_text(after.stdout+after.stderr)
        journal.append({'source':str(path),'before_exit':before.returncode,
                        'after_exit':after.returncode,'probe_argv':[*flags,str(probe)]})
        (logdir/'probes.json').write_text(json.dumps(journal,indent=2)+'\n')
        if after.returncode:
            print(after.stdout+after.stderr)
            raise ValueError('real ARM candidate compilation failed; sources unchanged; logs: '+str(logdir))
        candidates.append((path,candidate.encode()))
    if candidates[0][1] != candidates[1][1]:
        raise ValueError('project and SDK engineIo.c differ beyond this fix; sources unchanged; logs: '+str(logdir))
    if candidates[0][1] != candidates[1][1]:
        raise ValueError('project and SDK engineIo.c differ beyond this fix; sources unchanged; logs: '+str(logdir))
    digest = hashlib.sha256(candidates[1][1]).hexdigest()
    record['sha256']['host/engine/engineIo.c'] = digest
    record['clock_include_fix'] = MARKER
    record['clock_include_patch_sha256'] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    record.setdefault('sdk_fixups_sha256', {})['ex04/host/engine/engineIo.c'] = digest
    # Preflight above is complete; preserve all other source/SDK manifest entries.
    for path,data in candidates:
        if path.read_bytes() != data:
            path.write_bytes(data)
    manifest.write_bytes((json.dumps(record,indent=2)+'\n').encode())
    hashes = ''.join(hashlib.sha256(path.read_bytes()).hexdigest()+'  '+str(path.relative_to(project))+'\n'
                     for path in [*sources,manifest])
    (logdir/'PATCHED_SHA256SUMS').write_bytes(hashes.encode())
    print('CLOCK_INCLUDE_PATCH_OK='+str(logdir))
    print('ENGINE_IO_SHA256='+digest)
    print('Real ARM syntax checks passed; full EZSDK build is still required.')

if __name__=='__main__':
    try:
        main()
    except (OSError,ValueError) as error:
        raise SystemExit(str(error))
