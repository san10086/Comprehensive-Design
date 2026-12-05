#!/bin/bash
# Run manually from the uploaded /tmp delivery. Do not upload from this script.
set -eu
PATCH_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
PATCH_SCRIPT="$PATCH_DIR/ex04-rpe-clock-20261201.py"
[ -f "$PATCH_SCRIPT" ] || PATCH_SCRIPT="$PATCH_DIR/fix_clock_include.py"
python3 "$PATCH_SCRIPT"
cd /home/user/ex04
BUILD_LOG="logs/clock-rebuild-$(date +%Y%m%d-%H%M%S)-$$.log"
if make rpe RPE_ARM_TOOLCHAIN=/home/user/arm-2014.05 > "$BUILD_LOG" 2>&1; then
    printf 'CLOCK_REBUILD_OK=%s\n' "$BUILD_LOG"
    echo 'Continue with task-two manual section 4 (stage and fixed-path rootfs install).'
else
    result=$?
    tail -n 100 "$BUILD_LOG"
    printf 'CLOCK_REBUILD_FAILED=%s\n' "$BUILD_LOG" >&2
    exit "$result"
fi
