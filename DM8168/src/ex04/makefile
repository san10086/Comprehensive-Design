#
# Top-level build for the mature ARM/DSP project layout.
#

EXBASE = .
include $(EXBASE)/products.mak

.DEFAULT_GOAL := all

.PHONY: all clean install help hrir hrir-check

PYTHON ?= python3
HRIR_SOURCE ?= assets/hrir/mit_kemar

hrir:
	$(PYTHON) tools/generate_hrir.py --source "$(HRIR_SOURCE)"

hrir-check:
	$(PYTHON) tools/generate_hrir.py --source "$(HRIR_SOURCE)" --check

all:
	@$(ECHO) "#"
	@$(ECHO) "# Making $@ ..."
	$(MAKE) -C host all
	$(MAKE) -C dsp all

help:
	@$(ECHO) "make                  # build host and dsp executables"
	@$(ECHO) "make clean            # clean generated files"
	@$(ECHO) "make install          # stage install folder"

ifeq (install,$(MAKECMDGOALS))
ifeq (,$(EXEC_DIR))
EXEC_DIR=$(CURDIR)/install
endif
override EXEC_DIR:=$(EXEC_DIR)/ex04_syslink_dsp
endif

BACKEND ?= syslink
RPE_RELEASE_DIR ?= $(CURDIR)/build/rpe-release

SLAVELOADER_DIR=$(SYSLINK_INSTALL_DIR)/packages/ti/syslink/bin
SLAVELOADER_DEBUG:=$(SLAVELOADER_DIR)/TI816X/samples/slaveloader_debug
SLAVELOADER_RELEASE:=$(SLAVELOADER_DIR)/TI816X/samples/slaveloader_release

ifeq ($(BACKEND),rpe)
install:
	$(PYTHON) tools/rpe/install_release.py --source "$(RPE_RELEASE_DIR)" --destination "$(EXEC_DIR)/release"
else
install:
	@$(ECHO) "#"
	@$(ECHO) "# Making $@ ..."
	@$(MKDIR) $(EXEC_DIR)/debug
	$(INSTALL) run.sh $(EXEC_DIR)/debug
	$(INSTALL) tools/rpe/audio-input-p2.sh $(EXEC_DIR)/debug
	$(CP) $(SLAVELOADER_DEBUG) $(EXEC_DIR)/debug/slaveloader
	@$(MKDIR) $(EXEC_DIR)/release
	$(INSTALL) run.sh $(EXEC_DIR)/release
	$(INSTALL) tools/rpe/audio-input-p2.sh $(EXEC_DIR)/release
	$(CP) $(SLAVELOADER_RELEASE) $(EXEC_DIR)/release/slaveloader
	$(MAKE) -C host EXEC_DIR=$(EXEC_DIR) install
	$(MAKE) -C dsp EXEC_DIR=$(EXEC_DIR) install
endif

clean::
	$(RMDIR) install
	$(MAKE) -C host clean
	$(MAKE) -C dsp clean

ifneq (,$(wildcard $(XDC_INSTALL_DIR)/bin/echo.exe))
    CP      = $(XDC_INSTALL_DIR)/bin/cp
    ECHO    = $(XDC_INSTALL_DIR)/bin/echo
    INSTALL = $(XDC_INSTALL_DIR)/bin/cp
    MKDIR   = $(XDC_INSTALL_DIR)/bin/mkdir -p
    RMDIR   = $(XDC_INSTALL_DIR)/bin/rm -rf
else
    CP      = cp
    ECHO    = echo
    INSTALL = install
    MKDIR   = mkdir -p
    RMDIR   = rm -rf
endif

# Final-demo RPE path; legacy `all`/run.sh remain the SysLink comparison build.
RPE_WORK ?= $(CURDIR)/build/rpe_1_00_00_12
RPE_MAKE_ARGS ?=
RPE_ARM_TOOLCHAIN ?= $(patsubst %/bin/arm-none-linux-gnueabi-,%,$(CGT_ARM_PREFIX))
RPE_PLATFORM ?= ti816x-evm
RPE_SHELL ?= /bin/bash
RPE_EZSDK_ARGS = RPE_INSTALL_DIR="$(abspath $(RPE_WORK))" \
    CSTOOL_DIR="$(RPE_ARM_TOOLCHAIN)" CODESOURCERY_PATH="$(RPE_ARM_TOOLCHAIN)" \
    RPE_PLATFORM="$(RPE_PLATFORM)" PROFILE_a8host=release PROFILE_c6xdsp=release \
    SHELL="$(RPE_SHELL)"
.PHONY: rpe-prepare rpe rpe-products rpe-test
rpe-prepare:
	$(PYTHON) tools/rpe/prepare_sdk.py --sdk "$(RPE_INSTALL_DIR)" --bios "$(BIOS_INSTALL_DIR)" --output "$(RPE_WORK)"

# EZSDK Rules.make supplies the full component paths through RPE_BUILD_VARS.
rpe-products:
	$(MAKE) -C "$(EZSDK_ROOT)" $(RPE_EZSDK_ARGS) $(RPE_MAKE_ARGS) rpe_show-products

rpe:
	$(MAKE) -C "$(EZSDK_ROOT)" $(RPE_EZSDK_ARGS) -B $(RPE_MAKE_ARGS) rpe

rpe-test:
	$(PYTHON) tests/rpe/test_motion3d.py
	$(PYTHON) tests/rpe/test_motion.py
	$(PYTHON) tests/rpe/test_rpe.py
	$(PYTHON) tests/rpe/test_room.py
	$(PYTHON) tests/rpe/test_engine.py
	$(PYTHON) tests/rpe/test_engine_posix.py
	$(PYTHON) tests/rpe/test_scripts.py
	$(PYTHON) tests/rpe/test_make_entry.py
