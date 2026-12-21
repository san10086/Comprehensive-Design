#!/usr/bin/env python3
"""Prepare an isolated copy of TI RPE 1.00.00.12 with the EX04 codec/app.

The original SDK is read-only. Build commands remain the vendor's commands.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil

ROOT = Path(__file__).resolve().parents[2]

def write(path, text):
    with path.open('w', encoding='utf-8', newline='\n') as stream:
        stream.write(text)

def replace_assignment(text, name, value):
    # Match logical make lines, including continuation lines.
    lines = text.splitlines(True)
    out, found, i = [], False, 0
    while i < len(lines):
        line = lines[i]
        if re.match(r'^' + re.escape(name) + r'\s*=', line):
            if found:
                raise ValueError('duplicate make variable: ' + name)
            found = True
            while line.rstrip().endswith('\\'):
                i += 1
                line = lines[i]
            out.append(name + ' = ' + value + '\n')
        else:
            out.append(line)
        i += 1
    if not found:
        raise ValueError('missing make variable: ' + name)
    return ''.join(out)

def patch_arm_rules(text):
    # The newer compiler's libc must not override the EZSDK target libc.
    compiler = '$(CODEGEN_PATH_A8)/bin/arm-none-linux-gnueabi-gcc'
    marker = '# EX04: use one target sysroot for ARM compilation and linking.'
    if marker not in text:
        include = 'INCLUDES += -I$(CODEGEN_PATH_A8)/arm-none-linux-gnueabi/libc/usr/include'
        if text.count(include) != 1:
            raise ValueError('unrecognized SDK ARM libc include rule')
        text = replace_assignment(text, 'CC',
                                  compiler + ' --sysroot="$(EX04_ARM_SYSROOT)"')
        text = text.replace(include, '# Target libc headers are selected by --sysroot.')
        text = replace_assignment(text, 'LNKFLAGS_INTERNAL_COMMON', '-lpthread -lrt')
        text = marker + '\nEX04_ARM_SYSROOT ?= $(abspath $(lindevkit_PATH)/..)\n' + text
    # EZSDK installs exported ARM kernel headers separately from libc headers.
    # This also upgrades copies that already received the first sysroot patch.
    kernel_marker = '# EX04: use the EZSDK exported ARM kernel headers.'
    if kernel_marker not in text:
        text += ('\n' + kernel_marker + '\n'
                 'EX04_ARM_KERNEL_INCLUDE ?= $(EX04_ARM_SYSROOT)/usr/src/'
                 'linux-2.6.37-psp04.04.00.01-headers/include\n'
                 'INCLUDES += -I$(EX04_ARM_KERNEL_INCLUDE)\n')
    return text

def host_executable(text):
    # Some SDK copies mark test1 as a module, which suppresses the app link.
    return re.sub(r'^MODULE_NAME[ \t]*=[^\n]*(?:\n|$)',
                  '# EX04: build test1 as an executable.\n', text, flags=re.M)

def patch_client_discovery(text):
    """Wait for the DSP root queue before caching the initial config table."""
    marker = '/* EX04_RPE_DISCOVERY_WAIT_V1 */'
    old = '''        if (MessageQ_open (rootServerMqName, &rootServerMsgqId)
                                               != MessageQ_S_SUCCESS) {
            /* If RPE server is not running for this processor, skip */
            continue;
        }'''
    new = '''        /* EX04_RPE_DISCOVERY_WAIT_V1 */
        {
            uint32_t openAttempt;
            int32_t openStatus;
            uint16_t dspProcId = MultiProc_getId ("DSP");
            for (openAttempt = 0; openAttempt < 100; ++openAttempt) {
                openStatus = MessageQ_open (rootServerMqName, &rootServerMsgqId);
                if (openStatus == MessageQ_S_SUCCESS || serverProcId != dspProcId)
                    break;
                if (openAttempt + 1 < 100) usleep (100000);
            }
            fprintf (stderr, "RPE discovery EX04_RPE_DISCOVERY_WAIT_V1: self=%u processor=%u DSP=%u queue=%s rc=%d attempts=%u\\n",
                     (unsigned)selfProcId, (unsigned)serverProcId, (unsigned)dspProcId,
                     rootServerMqName, (int)openStatus,
                     (unsigned)(openAttempt < 100 ? openAttempt + 1 : 100));
            if (openStatus != MessageQ_S_SUCCESS) continue;
        }'''
    copy = '            strcpy (cfg->name, desc->name);'
    report = '''
            fprintf (stderr, "RPE discovery: processor=%u component=%s config=%u/%u\\n",
                     (unsigned)serverProcId, cfg->name,
                     (unsigned)(cfgIdx + 1), (unsigned)configCount);'''
    if marker in text:
        if text.count(new) != 1 or text.count(copy + report) != 1:
            raise ValueError('incomplete SDK RPE discovery patch')
        return text
    if text.count(old) != 1 or text.count(copy) != 1:
        raise ValueError('unrecognized SDK RPE discovery implementation')
    return text.replace(old, new).replace(copy, copy + report)

def prepare(sdk, output, bios):
    sdk, output = sdk.resolve(), output.resolve()
    required = ['include/ti/rpe.h', 'makerules/common.mk', 'makerules/rules_a8.mk',
                'src/rpecore/rpe_client.c',
                'examples/common/sysinit_hlos.c', 'examples/common/system_init.h',
                'tests/copycodec/makefile', 'tests/testcases/test1/makefile']
    for name in required:
        if not (sdk / name).is_file():
            raise ValueError('not a complete RPE SDK: ' + str(sdk / name))
    if output == sdk or sdk in output.parents or output in sdk.parents:
        raise ValueError('output must be separate from the original SDK')
    if output.exists():
        raise ValueError('output already exists; choose a new directory: ' + str(output))
    if any(c.isspace() for c in str(output)):
        raise ValueError('TI makerules require an output path without spaces')
    candidates = [bios] if bios else sorted(sdk.parent.glob('bios_*'))
    bios = next((p.resolve() for p in candidates if p and
                 (p / 'packages/ti/sysbios/hal/Cache.h').is_file()), None)
    if bios is None:
        raise ValueError('SYS/BIOS not found; pass --bios /path/to/bios_6_xx')
    shutil.copytree(sdk, output, symlinks=False,
                    ignore=shutil.ignore_patterns('obj', '.git'))
    rules = output / 'makerules/rules_a8.mk'
    write(rules, patch_arm_rules(rules.read_text(encoding='utf-8')))
    client = output / 'src/rpecore/rpe_client.c'
    write(client, patch_client_discovery(client.read_text(encoding='utf-8')))
    for module in ['host', 'dsp', 'shared']:
        shutil.copytree(ROOT / module, output / 'ex04' / module,
                        ignore=shutil.ignore_patterns('bin', 'configuro', '*.dep',
                                                     'dsp_spatial_coefficients.inc'))
    codec = output / 'tests/copycodec'
    for name, target in [('sphdec1_copy.c', 'rpe/sphdec1_copy.c'),
                         ('RpeSpatial.c', 'rpe/RpeSpatial.c'),
                         ('dsp_spatial.c', 'dsp_spatial.c'), ('dsp_room.c', 'dsp_room.c'),
                         ('dsp_motion.c', 'dsp_motion.c')]:
        write(codec / name, '#include "../../ex04/dsp/' + target + '"\n')
    makefile = codec / 'makefile'
    text = makefile.read_text(encoding='utf-8')
    text = replace_assignment(text, 'SRCS_c6xdsp',
                              'sphdec1_copy.c RpeSpatial.c dsp_spatial.c dsp_room.c dsp_motion.c')
    text = replace_assignment(text, 'CFLAGS_LOCAL_COMMON', '-DEX04_EXTERNAL_HRIR')
    # Apply the board-tested optimization level only to the spatial codec.
    # Keep generated assembly from the actual release object for inspection.
    text += '\nCFLAGS_LOCAL_c6xdsp += --opt_level=3 --opt_for_speed=5 -mv6740 --abi=eabi --keep_asm --src_interlist\n'
    text = replace_assignment(text, 'INCDIR', str(bios / 'packages'))
    write(makefile, text)
    makefile = output / 'tests/testcases/test1/makefile'
    text = host_executable(makefile.read_text(encoding='utf-8'))
    directories = '../../../examples/common ' + ' '.join(
        '../../../ex04/host/' + p for p in ['app', 'rpe', 'audio', 'engine'])
    text = replace_assignment(text, 'SRCDIR', directories)
    text = replace_assignment(text, 'INCDIR', '. $(ROOTDIR)/src/include ' + directories)
    text = replace_assignment(text, 'SRCS_a8host',
        'main.c rpeDsp.c hrirLoader.c hrirCatalog.c audioConfig.c audioCapture.c '
        'audioPlayback.c audioWav.c audioEngine.c engineIo.c engineCli.c sysinit_hlos.c')
    # Preserve the SDK's library paths and append the audio/thread dependencies.
    marker = '# Include common make files'
    if marker not in text:
        raise ValueError('unrecognized SDK test1 makefile')
    text = text.replace(marker,
        'CFLAGS_LOCAL_COMMON += -DEX04_USE_RPE -DEX04_ENGINE -DEX04_ENGINE_CLI -DPLATFORM_DM8168 -pthread '
        '-Werror=implicit-function-declaration\n'
        'EXTLIBS_a8host += -lpthread -lrt -lm\n\n' + marker)
    write(makefile, text)
    hashes = {str(p.relative_to(ROOT)).replace('\\', '/'): hashlib.sha256(p.read_bytes()).hexdigest()
              for base in ['host', 'dsp', 'shared', 'tools/rpe']
              for p in (ROOT / base).rglob('*') if p.is_file() and
              'bin' not in p.parts and 'configuro' not in p.parts and
              p.suffix in ['.c', '.h', '.inc', '.py', '.sh'] and
              p.name != 'dsp_spatial_coefficients.inc'}
    write(output / 'ex04-source-manifest.json', json.dumps(
        {'sdk': str(sdk), 'bios': str(bios), 'sha256': hashes,
         'spatial_kernel': 'EX04_Q15_FIR_C674X_V1',
         'room_protocol': 5, 'room_state_budget_bytes': 131072,
         'motion_renderer': 'EX04_MOTION_3D_FIXED_V1', 'motion_state_budget_bytes': 393216,
         'rpe_discovery_wait': 'EX04_RPE_DISCOVERY_WAIT_V1',
         'clock_include_fix': 'EX04_CLOCK_INCLUDE_FIRST_V1',
         'engine_stdio_fix': 'EX04_C99_STDIO_V1',
         'engine_alsa_buffer_fix': 'EX04_ALSA_BUFFER_16K_V1',
         'engine_pcm_flow_fix': 'EX04_PCM_FLOW_V1',
         'capture_mapping': 'EX04_CAPTURE_MAP_V1',
         'sdk_fixups_sha256': {'src/rpecore/rpe_client.c':
             hashlib.sha256(client.read_bytes()).hexdigest()}}, indent=2) + '\n')
    print('Prepared isolated SDK:', output)
    print('Next: make -C', output, '(use the same platform/config options as your working SDK)')
    print('Always rebuild rpetests and DSP server; do not reuse the supplied COPY firmware.')

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--bios', type=Path)
    args = parser.parse_args()
    try:
        prepare(args.sdk, args.output, args.bios)
    except (OSError, ValueError) as error:
        parser.exit(1, str(error) + '\n')
if __name__ == '__main__':
    main()
