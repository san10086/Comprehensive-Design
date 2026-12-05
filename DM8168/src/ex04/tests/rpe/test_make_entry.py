#!/usr/bin/env python3
"""Verify project RPE delegation through an EZSDK-style Rules.make fixture.

The fixture follows the user's real makefile excerpts; it does not cross-build.
"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
ROOT=Path(__file__).resolve().parents[2]
class MakeEntryTest(unittest.TestCase):
    def test_ezsdk_supplies_paths_platform_toolchain_and_release(self):
        make=os.environ.get('MAKE') or shutil.which('make') or shutil.which('mingw32-make')
        if not make: self.skipTest('GNU Make unavailable')
        bash=os.environ.get('BASH') or shutil.which('bash')
        if not bash: self.skipTest('Bash unavailable')
        base=ROOT/'tests/rpe/build';base.mkdir(parents=True,exist_ok=True)
        with tempfile.TemporaryDirectory(dir=base,prefix='make-entry-') as temporary:
            directory=Path(temporary)
            project=directory/'project';project.mkdir()
            ezsdk=directory/'ezsdk';ezsdk.mkdir()
            sdk=project/'build/rpe_1_00_00_12';sdk.mkdir(parents=True)
            (sdk/'src').mkdir();(sdk/'tests/test1').mkdir(parents=True)
            toolchain=directory/'arm-2014.05';toolchain.mkdir()
            (project/'products.mak').write_text('EZSDK_ROOT = '+ezsdk.as_posix()+'\nCGT_ARM_PREFIX = '+toolchain.as_posix()+'/bin/arm-none-linux-gnueabi-\n')
            (project/'makefile').write_text((ROOT/'makefile').read_text(encoding='utf-8'))
            (ezsdk/'Rules.make').write_text(
                'RPE_INSTALL_DIR = unused-original-sdk\n'
                'CSTOOL_DIR = missing-legacy-compiler\n'
                'RPE_PLATFORM = ti816x-evm\n'
                'RPE_BUILD_VARS = ROOTDIR=$(RPE_INSTALL_DIR) INTERNAL_SW_ROOT=$(RPE_INSTALL_DIR)/src '
                'bios_PATH=$(CURDIR)/component-sources/bios ipc_PATH=$(CURDIR)/component-sources/ipc '
                'CODEGEN_PATH_A8=$(CSTOOL_DIR) PLATFORM=$(RPE_PLATFORM)\n')
            (ezsdk/'Makefile').write_text(
                'include Rules.make\n'
                'rpe:\n\t$(MAKE) --no-print-directory -C "$(RPE_INSTALL_DIR)" $(RPE_BUILD_VARS) all\n'
                'rpe_show-products:\n\t$(MAKE) --no-print-directory -C "$(RPE_INSTALL_DIR)" $(RPE_BUILD_VARS) .show-products\n')
            (sdk/'src/component.mk').write_text('RPE_COMPONENT_FOUND = yes\n')
            (sdk/'makefile').write_text(
                'ROOTDIR ?= $(PWD)\nPLATFORM ?= ti814x-evm\nCODEGEN_PATH_A8 ?= CODESOURCERY_PATH_UNDEFINED_\n'
                'include $(ROOTDIR)/src/component.mk\n'
                'all:\n\t$(MAKE) --no-print-directory -C tests/test1 show\n'
                '.show-products:\n\t@echo BIOS=$(bios_PATH) IPC=$(ipc_PATH)\n')
            (sdk/'tests/test1/makefile').write_text(
                'ROOTDIR = ../..\ninclude $(ROOTDIR)/src/component.mk\n'
                'show:\n\t@echo ROOT=$(ROOTDIR) COMPONENT=$(RPE_COMPONENT_FOUND) '
                'PLATFORM=$(PLATFORM) ARM=$(CODEGEN_PATH_A8) '
                'CODESOURCERY=$(CODESOURCERY_PATH) '
                'A8_PROFILE=$(PROFILE_a8host) DSP_PROFILE=$(PROFILE_c6xdsp) BUILD_SHELL=$(SHELL)\n'
                '\t@echo -e "printf \'CONFIGURO_SCRIPT_OK\\n\'" > generated.sh\n'
                '\t@$(SHELL) generated.sh\n')
            env=dict(os.environ,PWD=project.as_posix())
            def run(target):
                return subprocess.run([make,target,'RPE_WORK='+sdk.as_posix(),
                    'RPE_SHELL='+Path(bash).as_posix()],cwd=project,env=env,capture_output=True,text=True)
            products=run('rpe-products')
            self.assertEqual(products.returncode,0,products.stdout+products.stderr)
            self.assertIn('BIOS='+ezsdk.as_posix()+'/component-sources/bios',products.stdout.replace('\\','/'))
            result=run('rpe')
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            output=result.stdout.replace('\\','/')
            for expected in ['ROOT='+sdk.as_posix()+' COMPONENT=yes',
                             'PLATFORM=ti816x-evm','ARM='+toolchain.as_posix(),
                             'CODESOURCERY='+toolchain.as_posix(),
                             'A8_PROFILE=release DSP_PROFILE=release',
                             'BUILD_SHELL='+Path(bash).as_posix(), 'CONFIGURO_SCRIPT_OK']:
                self.assertIn(expected,output)
            self.assertFalse((sdk/'tests/test1/generated.sh').read_text().startswith('-e'))
            self.assertFalse((directory/'unused-original-sdk').exists())
            print('EZSDK delegation PASS: component paths, ARM compiler, TI816x, release profiles, recursive Bash and generated script execution.')
if __name__=='__main__': unittest.main(verbosity=2)
