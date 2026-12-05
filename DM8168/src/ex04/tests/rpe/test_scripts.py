#!/usr/bin/env python3
"""Check isolated SDK transformation, packaging guards and shell lifecycle."""
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
ROOT=Path(__file__).resolve().parents[2]
BUILD=Path(os.environ.get('EX04_TEST_BUILD',str(ROOT/'tests/rpe/build')))
spec=importlib.util.spec_from_file_location('prepare',ROOT/'tools/rpe/prepare_sdk.py')
prepare=importlib.util.module_from_spec(spec);spec.loader.exec_module(prepare)
ARM_RULES = ('CC = $(CODEGEN_PATH_A8)/bin/arm-none-linux-gnueabi-gcc\n'
             'INCLUDES += -I$(CODEGEN_PATH_A8)/arm-none-linux-gnueabi/libc/usr/include\n'
             'LNKFLAGS_INTERNAL_COMMON = -lpthread -lrt -L$(CODEGEN_PATH_A8)/arm-none-linux-gnueabi/lib\n')
DISCOVERY_FRAGMENT = '''        if (MessageQ_open (rootServerMqName, &rootServerMsgqId)
                                               != MessageQ_S_SUCCESS) {
            /* If RPE server is not running for this processor, skip */
            continue;
        }
            strcpy (cfg->name, desc->name);
'''
class ScriptTest(unittest.TestCase):
    def test_q15_release_gate_rejects_fft_stale_source_and_comment_only_opcodes(self):
        import hashlib
        spec=importlib.util.spec_from_file_location('stage',ROOT/'tools/rpe/stage_release.py')
        stage=importlib.util.module_from_spec(spec);spec.loader.exec_module(stage)
        manifest={'spatial_kernel':'EX04_Q15_FIR_C674X_V1', 'sha256':{
            'dsp/dsp_spatial.c':hashlib.sha256((ROOT/'dsp/dsp_spatial.c').read_bytes()).hexdigest()}}
        symbols='dsp_spatial_process_inplace dsp_spatial_process_dual_directions_inplace'
        assembly=self.dir/'dsp_spatial.se674'
        assembly.write_text('dsp_spatial_process_inplace:\n || MPY2.M1 A8,A6,A5:A4\n')
        stage.validate_fir(symbols,manifest,assembly)
        with self.assertRaises(ValueError): stage.validate_fir(symbols+' kSpatialFftTwiddle',manifest,assembly)
        with self.assertRaises(ValueError): stage.validate_fir(symbols,{},assembly)
        with self.assertRaises(ValueError): stage.validate_fir(symbols,manifest,None)
        assembly.write_text('dsp_spatial_process_inplace:\n ; MPY2.M1 A8,A6,A5:A4\n')
        with self.assertRaises(ValueError): stage.validate_fir(symbols,manifest,assembly)
        manifest['sha256']['dsp/dsp_spatial.c']='stale'
        with self.assertRaises(ValueError): stage.validate_fir(symbols,manifest,assembly)

    def test_pcm_patch_payload_checksums_and_repeatability(self):
        spec=importlib.util.spec_from_file_location('pcmfix',ROOT/'tools/rpe/fix_pcm_flow.py')
        pcmfix=importlib.util.module_from_spec(spec);spec.loader.exec_module(pcmfix)
        for name in ['engineIo.c','PROTOCOL.md']:
            current=(ROOT/'host/engine'/name).read_text()
            self.assertEqual(pcmfix.fix_file(name,current),current)
            with self.assertRaises(ValueError): pcmfix.fix_file(name,'unexpected local edit')
    def test_room_release_gate(self):
        import hashlib
        spec=importlib.util.spec_from_file_location('stage_room',ROOT/'tools/rpe/stage_release.py')
        stage=importlib.util.module_from_spec(spec); spec.loader.exec_module(stage)
        manifest={'room_protocol':5,'motion_renderer':'EX04_MOTION_3D_FIXED_V1',
                  'sha256':{name:hashlib.sha256((ROOT/name).read_bytes()).hexdigest()
                  for name in ['dsp/dsp_room.c','dsp/dsp_room.h','shared/RpeSpatialProtocol.h',
                               'dsp/dsp_motion.c','dsp/dsp_motion.h','shared/MotionConfig.h','dsp/rpe/RpeSpatial.c']}}
        symbols=('dsp_room_process dsp_room_configure dsp_spatial_process_float '
                 'dsp_motion_generate dsp_spatial_process_motion_float rpe_spatial_motion_bank')
        stage.validate_room(symbols,manifest)
        with self.assertRaises(ValueError): stage.validate_room('dsp_room_process',manifest)
        manifest['room_protocol']=1
        with self.assertRaises(ValueError): stage.validate_room(symbols,manifest)
        manifest['room_protocol']=5; manifest['sha256']['dsp/dsp_room.c']='stale'
        with self.assertRaises(ValueError): stage.validate_room(symbols,manifest)
    def test_capture_release_gate(self):
        import hashlib
        spec=importlib.util.spec_from_file_location('stage_capture',ROOT/'tools/rpe/stage_release.py')
        stage=importlib.util.module_from_spec(spec); spec.loader.exec_module(stage)
        manifest={'capture_mapping':'EX04_CAPTURE_MAP_V1','sha256':{
            n:hashlib.sha256((ROOT/n).read_bytes()).hexdigest() for n in
            ['host/backend/captureMap.h','host/app/main.c','host/engine/audioEngine.c']}}
        app=self.dir/'arm'; app.write_bytes(b'ELF-test EX04_CAPTURE_SWAP')
        stage.validate_capture(manifest,app)
        with self.assertRaises(ValueError): stage.validate_capture({},app)
        app.write_bytes(b'old ARM binary')
        with self.assertRaises(ValueError): stage.validate_capture(manifest,app)
        app.write_bytes(b'EX04_CAPTURE_SWAP')
        manifest['sha256']['host/backend/captureMap.h']='stale'
        with self.assertRaises(ValueError): stage.validate_capture(manifest,app)
    def setUp(self):
        BUILD.mkdir(parents=True,exist_ok=True)
        self.temp=tempfile.TemporaryDirectory(dir=BUILD,prefix='scripts-')
        self.dir=Path(self.temp.name)
    def tearDown(self): self.temp.cleanup()
    def test_sdk_copy_preserves_source_and_library_continuations(self):
        sdk=self.dir/'sdk';bios=self.dir/'bios';output=self.dir/'prepared'
        files={'include/ti/rpe.h':'/* fake SDK header */',
               'makerules/common.mk':'# fake', 'makerules/rules_a8.mk':ARM_RULES,
               'src/rpecore/rpe_client.c':DISCOVERY_FRAGMENT,
               'examples/common/sysinit_hlos.c':'/* fake */',
               'examples/common/system_init.h':'/* fake */',
               'tests/copycodec/makefile':'SRCS_c6xdsp = sphdec1_copy.c\nCFLAGS_LOCAL_COMMON =\nINCDIR =\n',
               'tests/testcases/test1/makefile':
               'MODULE_NAME = test1_rpe\nAPP_NAME = test1\n'
               'SRCDIR = ../../../examples/common\nINCDIR = .\nSRCS_a8host = test1.c sysinit_hlos.c\n'
               'EXTLIBS_a8host = first.a \\\n    second.a \\\n    third.a\n# Include common make files\ninclude common.mk\n'}
        for name,text in files.items():
            p=sdk/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(text)
        p=bios/'packages/ti/sysbios/hal/Cache.h';p.parent.mkdir(parents=True);p.write_text('/* fake */')
        prepare.prepare(sdk,output,bios)
        for name,text in files.items(): self.assertEqual((sdk/name).read_text(),text)
        text=(output/'tests/testcases/test1/makefile').read_text()
        self.assertIn('main.c rpeDsp.c hrirLoader.c',text)
        self.assertIn('second.a \\\n    third.a',text)
        self.assertIn('-DEX04_USE_RPE',text)
        self.assertNotIn('MODULE_NAME =',text)
        self.assertIn('$(ROOTDIR)/src/include',text)
        self.assertFalse((output/'ex04/dsp/dsp_spatial_coefficients.inc').exists())
        self.assertFalse((output/'ex04/dsp/dsp_spatial_fft_twiddles.inc').exists())
        codec_make=(output/'tests/copycodec/makefile').read_text()
        self.assertIn('dsp_room.c',codec_make)
        self.assertIn('--opt_level=3 --opt_for_speed=5 -mv6740 --abi=eabi --keep_asm',codec_make)
        self.assertEqual(json.loads((output/'ex04-source-manifest.json').read_text())['spatial_kernel'],
                         'EX04_Q15_FIR_C674X_V1')
        self.assertTrue((output/'ex04-source-manifest.json').exists())
        self.assertEqual(json.loads((output/'ex04-source-manifest.json').read_text())['rpe_discovery_wait'],
                         'EX04_RPE_DISCOVERY_WAIT_V1')
        self.assertEqual(json.loads((output/'ex04-source-manifest.json').read_text())['engine_alsa_buffer_fix'],
                         'EX04_ALSA_BUFFER_16K_V1')
        self.assertEqual(json.loads((output/'ex04-source-manifest.json').read_text())['engine_pcm_flow_fix'],
                         'EX04_PCM_FLOW_V1')
        rules=(output/'makerules/rules_a8.mk').read_text()
        self.assertIn('--sysroot="$(EX04_ARM_SYSROOT)"',rules)
        self.assertNotIn('/libc/usr/include',rules)
        self.assertIn('INCLUDES += -I$(EX04_ARM_KERNEL_INCLUDE)',rules)
        self.assertIn('EX04_RPE_DISCOVERY_WAIT_V1',(output/'src/rpecore/rpe_client.c').read_text())
        with self.assertRaises(ValueError): prepare.prepare(sdk,output,bios)
        with self.assertRaises(ValueError): prepare.prepare(sdk,sdk/'child',bios)
    def test_dsp_discovery_wait_is_bounded_and_skips_other_processors(self):
        patched=prepare.patch_client_discovery(DISCOVERY_FRAGMENT)
        self.assertEqual(prepare.patch_client_discovery(patched),patched)
        with self.assertRaises(ValueError): prepare.patch_client_discovery('unknown SDK implementation')
        source=self.dir/'discovery.c'
        source.write_text(r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define MessageQ_S_SUCCESS 0
static unsigned opens[4], sleeps, late, never, dspId;
static uint16_t MultiProc_getId(const char *name) { assert(!strcmp(name,"DSP")); return (uint16_t)dspId; }
static int usleep(unsigned delay) { assert(delay==100000); ++sleeps; return 0; }
static int MessageQ_open(const char *name, unsigned *id) {
    unsigned processor;
    assert(sscanf(name,"queue%u",&processor)==1);
    ++opens[processor]; *id=processor;
    return processor==dspId && !never && opens[dspId]>late ? 0 : -1;
}
static void scenario(unsigned delay, unsigned absent, unsigned processorId) {
    uint16_t serverProcId, selfProcId=3;
    unsigned rootServerMsgqId=0, found=0, cfgIdx=0, configCount=1;
    char rootServerMqName[32];
    struct Config { char name[32]; } config, description={"SPHDEC1_COPY_TI"};
    memset(opens,0,sizeof(opens)); sleeps=0; late=delay; never=absent; dspId=processorId;
    for (serverProcId=0; serverProcId<4; ++serverProcId) {
        if (serverProcId==selfProcId) continue;
        struct Config *cfg=&config, *desc=&description;
        snprintf(rootServerMqName,sizeof(rootServerMqName),"queue%u",serverProcId);
''' + patched + r'''
        assert(!strcmp(cfg->name,"SPHDEC1_COPY_TI")); ++found;
    }
    for (unsigned i=0; i<3; ++i) if (i!=dspId) assert(opens[i]==1);
    assert(opens[3]==0);
    if (absent) { assert(opens[dspId]==100 && sleeps==99 && found==0); }
    else { assert(opens[dspId]==delay+1 && sleeps==delay && found==1); }
}
int main(void) { scenario(0,0,0); scenario(2,0,0); scenario(0,1,0); scenario(1,0,2);
    scenario(0,1,2); puts("DISCOVERY_WAIT_PASS"); return 0; }
''')
        binary=self.dir/('discovery.exe' if os.name=='nt' else 'discovery')
        subprocess.run([os.environ.get('CC','gcc'),'-std=c99','-O2','-Wall','-Wextra','-Werror',
                        str(source),'-o',str(binary)],check=True)
        self.assertIn(b'EX04_RPE_DISCOVERY_WAIT_V1',binary.read_bytes())
        result=subprocess.run([str(binary)],capture_output=True,text=True,timeout=5)
        self.assertEqual(result.returncode,0,result.stdout+result.stderr)
        self.assertIn('DISCOVERY_WAIT_PASS',result.stdout)
    def test_host_module_switches_to_executable_rule(self):
        make=os.environ.get('MAKE') or shutil.which('make') or shutil.which('mingw32-make')
        if not make: self.skipTest('GNU Make unavailable')
        original=('MODULE_NAME = test1_rpe\nAPP_NAME = test1\n'
                  'ifdef MODULE_NAME\nall:\n\t@echo ARCHIVE=$(MODULE_NAME)\n'
                  'else\nall:\n\t@echo LINK=$(APP_NAME)_a8host_release.xv5T\nendif\n')
        rules=self.dir/'host.mk'
        for text,expected in [(original,'ARCHIVE=test1_rpe'),
                              (prepare.host_executable(original),'LINK=test1_a8host_release.xv5T')]:
            rules.write_text(text)
            result=subprocess.run([make,'-f',str(rules),'all'],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertIn(expected,result.stdout)
        fixed=prepare.host_executable(original)
        self.assertEqual(prepare.host_executable(fixed),fixed)
    def test_arm_compile_executable_and_shared_link_use_target_sysroot(self):
        make=os.environ.get('MAKE') or shutil.which('make') or shutil.which('mingw32-make')
        if not make: self.skipTest('GNU Make unavailable')
        patched=prepare.patch_arm_rules(ARM_RULES)
        self.assertEqual(prepare.patch_arm_rules(patched),patched)
        # Previously uploaded SDK copies contain only the first sysroot patch.
        old_patch=patched.split('\n# EX04: use the EZSDK exported ARM kernel headers.')[0]
        self.assertEqual(prepare.patch_arm_rules(old_patch),patched)
        with self.assertRaises(ValueError): prepare.patch_arm_rules('CC = gcc\n')
        rules=self.dir/'rules.mk'
        rules.write_text(patched+
            'check:\n\t$(CC) $(INCLUDES) -c input.c -o input.o\n'
            '\t$(CC) input.o $(LNKFLAGS_INTERNAL_COMMON) -o app\n'
            '\t$(CC) -shared -o librpe.so input.o\n')
        result=subprocess.run([make,'-n','-f',str(rules),'check',
            'CODEGEN_PATH_A8=/arm-2014.05',
            'lindevkit_PATH='+self.dir.as_posix()+'/target/usr'],
            capture_output=True,text=True)
        self.assertEqual(result.returncode,0,result.stdout+result.stderr)
        commands=result.stdout.splitlines()
        self.assertEqual(len(commands),3,result.stdout)
        self.assertIn('-I'+self.dir.as_posix()+'/target/usr/src/'
                      'linux-2.6.37-psp04.04.00.01-headers/include',
                      commands[0].replace('\\','/'))
        for command in commands:
            self.assertIn('--sysroot="'+self.dir.as_posix()+'/target"',command.replace('\\','/'))
            self.assertNotIn('/libc/usr/include',command)
            self.assertNotIn('-L/arm-2014.05',command)
        print('ARM sysroot PASS: compile with EZSDK kernel headers, both links, and upgrade of existing copies.')
    def test_stage_rejects_mock_executables(self):
        bad=self.dir/'mock.exe';bad.write_bytes(b'MZ'+bytes(100))
        manifest=self.dir/'manifest.json';manifest.write_text('{}')
        dspmap=self.dir/'dsp.map';dspmap.write_text('rpe_spatial_process rpe_spatial_configure SPHDEC1COPY_TI_ISPHDEC1COPY')
        p=subprocess.run([sys.executable,str(ROOT/'tools/rpe/stage_release.py'),
            '--app',str(bad),'--firmware',str(bad),'--manifest',str(manifest),'--dsp-map',str(dspmap),
            '--output',str(self.dir/'release')],capture_output=True,text=True)
        self.assertNotEqual(p.returncode,0);self.assertFalse((self.dir/'release').exists())
        self.assertIn('ELF32',p.stderr)
    def test_stage_install_manifests_and_preserve_gui(self):
        import hashlib
        sdk_manifest=self.dir/'source.json';sdk_manifest.write_text(json.dumps({
            'spatial_kernel':'EX04_Q15_FIR_C674X_V1',
            'room_protocol':5, 'motion_renderer':'EX04_MOTION_3D_FIXED_V1',
            'capture_mapping':'EX04_CAPTURE_MAP_V1',
            'sha256':{name:hashlib.sha256((ROOT/name).read_bytes()).hexdigest() for name in
                ['dsp/dsp_spatial.c','dsp/dsp_room.c','dsp/dsp_room.h','shared/RpeSpatialProtocol.h',
                 'dsp/dsp_motion.c','dsp/dsp_motion.h','shared/MotionConfig.h','dsp/rpe/RpeSpatial.c',
                 'host/backend/captureMap.h','host/app/main.c','host/engine/audioEngine.c']}}))
        dspmap=self.dir/'dsp.map';dspmap.write_text('rpe_spatial_process rpe_spatial_configure SPHDEC1COPY_TI_ISPHDEC1COPY '
            'dsp_spatial_process_inplace dsp_spatial_process_dual_directions_inplace '
            'dsp_room_process dsp_room_configure dsp_spatial_process_float '
            'dsp_motion_generate dsp_spatial_process_motion_float rpe_spatial_motion_bank')
        assembly=self.dir/'dsp_spatial.se674'
        assembly.write_text('dsp_spatial_process_inplace:\n    MPY2.M1 A8,A6,A5:A4\n')
        binaries=[]
        for name,machine in [('arm',40),('dsp',140)]:
            data=bytearray(64);data[:6]=b'\x7fELF\x01\x01';data[18:20]=machine.to_bytes(2,'little')
            if machine==40: data.extend(b'EX04_CAPTURE_SWAP')
            path=self.dir/name;path.write_bytes(data);binaries.append(path)
        release=self.dir/'release'
        subprocess.run([sys.executable,str(ROOT/'tools/rpe/stage_release.py'),
            '--app',str(binaries[0]),'--firmware',str(binaries[1]),'--dsp-map',str(dspmap),
            '--manifest',str(sdk_manifest),'--fir-assembly',str(assembly),'--output',str(release)],check=True)
        for algorithm,manifest in [('sha256','SHA256SUMS'),('md5','MD5SUMS')]:
            raw=(release/manifest).read_bytes();self.assertNotIn(b'\r',raw)
            for line in raw.decode().splitlines():
                digest,name=line.split('  ',1)
                self.assertEqual(digest,hashlib.new(algorithm,(release/name).read_bytes()).hexdigest())
        self.assertTrue((release/'checksums.sh').exists())
        spec=importlib.util.spec_from_file_location('installer',ROOT/'tools/rpe/install_release.py')
        installer=importlib.util.module_from_spec(spec);spec.loader.exec_module(installer)
        target=self.dir/'installed';target.mkdir();(target/'existing-gui').write_text('keep')
        installer.install(release,target)
        self.assertEqual((target/'existing-gui').read_text(),'keep')
        self.assertTrue((target/'app_host_rpe').exists())
        (release/'app_host_rpe').write_bytes(b'corrupt')
        with self.assertRaises(ValueError): installer.install(release,target)
        self.assertEqual((target/'app_host_rpe').read_bytes(),binaries[0].read_bytes())
    def test_checksums_md5_fallback(self):
        bash=os.environ.get('BASH') or shutil.which('bash')
        if not bash: self.skipTest('bash unavailable')
        script=r"""
set -eu
cd "$1"
mkdir tools
cat > tools/sha256sum <<'TOOL'
#!/bin/sh
exit 127
TOOL
cp tools/sha256sum tools/busybox
cat > tools/md5sum <<'TOOL'
#!/bin/sh
[ "$1" != /dev/null ] || exit 0
[ "$1" = -c ] && [ "$2" = MD5SUMS ]
TOOL
chmod +x tools/*
: > MD5SUMS
PATH="$PWD/tools" /bin/sh "$2" check
"""
        subprocess.run([bash,'-c',script,'checksum-test',self.dir.as_posix(),
                        (ROOT/'tools/rpe/checksums.sh').as_posix()],check=True,timeout=10)
    def test_shell_runner_lifecycle(self):
        bash=os.environ.get('BASH') or shutil.which('bash')
        if not bash: self.skipTest('bash unavailable')
        runner=(ROOT/'tools/rpe/run-rpe.sh').as_posix()
        script=r'''
set -eu
cd "$1"
cp "$2" runner.sh
cat > app.sh <<'APP'
#!/bin/sh
echo "app $*" >> actions
case " $* " in *" --check "*) exit "${PREFLIGHT_STATUS:-0}";; esac
exit "${APP_STATUS:-0}"
APP
cat > loader.sh <<'LOADER'
#!/bin/sh
echo "loader $*" >> actions
[ "$3" != start ] || exit "${LOAD_STATUS:-0}"
[ "$3" != stop ] || exit "${STOP_STATUS:-0}"
LOADER
chmod +x app.sh loader.sh
: > image
export EX04_APP=./app.sh EX04_FIRMWARE_LOADER=./loader.sh EX04_DSP_IMAGE=./image
sh runner.sh file --input in.wav --output out.wav
[ "$(grep -c 'loader 0 ./image start' actions)" = 1 ]
[ "$(grep -c 'loader 0 ./image stop' actions)" = 1 ]
[ ! -d .rpe-run.lock ]
: > actions
APP_STATUS=7 sh runner.sh file in.wav out.wav && exit 99 || code=$?
[ "$code" = 7 ]
grep 'loader 0 ./image stop' actions
[ ! -d .rpe-run.lock ]
: > actions
LOAD_STATUS=8 sh runner.sh file in.wav out.wav && exit 99 || code=$?
[ "$code" = 8 ]
! grep 'loader 0 ./image stop' actions
[ ! -d .rpe-run.lock ]
: > actions
PREFLIGHT_STATUS=9 sh runner.sh file bad.wav && exit 99 || code=$?
[ "$code" = 9 ]
! grep loader actions
STOP_STATUS=10 sh runner.sh file in.wav out.wav && exit 99 || code=$?
[ "$code" = 1 ]
[ -d .rpe-run.lock ]
rmdir .rpe-run.lock
: > actions
APP_STATUS=124 sh runner.sh engine --seconds 1 && exit 99 || code=$?
[ "$code" = 124 ]
grep 'loader 0 ./image stop' actions
[ ! -d .rpe-run.lock ]
'''
        subprocess.run([bash,'-c',script,'runner-test',self.dir.as_posix(),runner],check=True,timeout=20)
if __name__=='__main__': unittest.main(verbosity=2)
