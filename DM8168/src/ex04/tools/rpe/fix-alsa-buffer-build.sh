#!/bin/bash
set -eu
PATCH_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
PATCH_SCRIPT="$PATCH_DIR/ex04-rpe-alsa-buffer-20261201.py"
[ -f "$PATCH_SCRIPT" ] || PATCH_SCRIPT="$PATCH_DIR/fix_alsa_buffer.py"
python3 "$PATCH_SCRIPT"
cd /home/user/ex04
BUILD_LOG="logs/alsa-buffer-rebuild-$(date +%Y%m%d-%H%M%S)-$$.log"
if make rpe RPE_ARM_TOOLCHAIN=/home/user/arm-2014.05 > "$BUILD_LOG" 2>&1; then
    printf 'ALSA_BUFFER_REBUILD_OK=%s\n' "$BUILD_LOG"
    echo 'Restage and install using task-two manual section 4; transfer and verify the new runtime before board retest.'
else
    result=$?
    tail -n 100 "$BUILD_LOG"
    printf 'ALSA_BUFFER_REBUILD_FAILED=%s\n' "$BUILD_LOG" >&2
    exit "$result"
fi
