#!/usr/bin/env python3
"""Build the main-project Q15 FIR in a fresh isolated EZSDK/RPE copy."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from prepare_sdk import ROOT, prepare


def run(command, logs, label):
    fd, name = tempfile.mkstemp(prefix=label+'-', suffix='.log', dir=str(logs))
    with os.fdopen(fd, 'w') as stream:
        stream.write(' '.join(map(str, command))+'\n'); stream.flush()
        result = subprocess.call(list(map(str, command)), stdout=stream, stderr=subprocess.STDOUT)
    print('BUILD_LOG='+name, flush=True)
    if result:
        print('\n'.join(Path(name).read_text(errors='replace').splitlines()[-100:]), file=sys.stderr)
        raise ValueError('command failed; inspect '+name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ezsdk', type=Path, default=Path('/home/user/ti-ezsdk_dm816x-evm_5_05_01_04'))
    parser.add_argument('--arm', type=Path, default=Path('/home/user/arm-2014.05'))
    parser.add_argument('--work', type=Path, default=ROOT/'build/rpe-q15-c674x-v1')
    parser.add_argument('--output', type=Path, default=ROOT/'build/rpe-release-q15-v1')
    args = parser.parse_args()
    ez, arm, work, output = [p.resolve() for p in [args.ezsdk, args.arm, args.work, args.output]]
    if work.exists() or output.exists():
        raise ValueError('use fresh --work and --output paths; existing evidence is preserved')
    cgt = ez/'dsp-devkit/cgt6x_7_3_1'
    bios = ez/'component-sources/bios_6_33_05_46'
    for path in [ez/'Makefile', ez/'Rules.make', cgt/'bin/cl6x',
                 arm/'bin/arm-none-linux-gnueabi-gcc',
                 ez/'linux-devkit/arm-none-linux-gnueabi/usr/src/linux-2.6.37-psp04.04.00.01-headers/include/linux/types.h']:
        if not path.is_file(): raise ValueError('required build input missing: '+str(path))
    logs = ROOT/'logs'; logs.mkdir(exist_ok=True)
    prepare(ez/'component-sources/rpe_1_00_00_12', work, bios)
    probe = work/'ex04-native-probe'; probe.mkdir()
    run([cgt/'bin/cl6x', '-mv6740', '--abi=eabi', '-O3', '--opt_for_speed=5',
         '--include_path='+str(cgt/'include'), '-DEX04_EXTERNAL_HRIR',
         '--keep_asm', '--asm_directory='+str(probe), '--compile_only',
         '--output_file='+str(probe/'dsp_spatial.oe674'), ROOT/'dsp/dsp_spatial.c'], logs, 'q15-native-probe')
    if not (probe/'dsp_spatial.oe674').is_file(): raise ValueError('native probe produced no object')
    # Verified EZSDK entry: retain the complete vendor component configuration,
    # with explicit ARM/DSP toolchains, platform, release profiles and Bash.
    command = ['make', '-C', str(ez), 'RPE_INSTALL_DIR='+str(work),
               'CSTOOL_DIR='+str(arm), 'CODESOURCERY_PATH='+str(arm),
               'CODEGEN_PATH_A8='+str(arm), 'CODEGEN_PATH_DSPELF='+str(cgt),
               'RPE_PLATFORM=ti816x-evm', 'PROFILE_a8host=release',
               'PROFILE_c6xdsp=release', 'SHELL=/bin/bash']
    run(command+['rpe_show-products'], logs, 'q15-products')
    run(command+['-B', 'rpe'], logs, 'q15-build')
    app = work/'lib/test1/bin/ti816x-evm/test1_a8host_release.xv5T'
    firmware = work/'lib/dm81xx/bin/ti816x-evm/dm81xx_c6xdsp_release.xe674'
    maps = list(firmware.parent.rglob('dm81xx_c6xdsp_release*.map'))
    if len(maps) != 1: raise ValueError('expected exactly one release DSP map')
    directory = work/'lib/obj/c674/release'
    assembly = next((p for p in [directory/'dsp_spatial.se674', directory/'dsp_spatial.asm'] if p.is_file()), None)
    if assembly is None: raise ValueError('actual release DSP object assembly is missing')
    if not (directory/'dsp_spatial.oe674').is_file(): raise ValueError('actual release DSP object is missing')
    run([sys.executable, ROOT/'tools/rpe/stage_release.py', '--app', app,
         '--firmware', firmware, '--dsp-map', maps[0],
         '--manifest', work/'ex04-source-manifest.json', '--fir-assembly', assembly,
         '--fixtures', '--output', output], logs, 'q15-stage')
    print('Q15_BUILD_AND_STAGE_OK='+str(output))
    print('Rootfs installation and board acceptance are separate steps.')


if __name__ == '__main__':
    try: main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error))
