#!/bin/bash
# Isolated numerical check. Optional argument: absolute path to a board batch.
set -eu
cd "$(dirname "$0")"
root=$(cd ../.. && pwd)
w=$(mktemp -d)
trap 'rm -rf "$w"' EXIT
cp -R "$root/dsp" "$root/host" "$root/shared" pc compare.py "$w/"
cp src/fft_ola.* "$w/dsp/"
cp src/RpeSpatial.* src/sphdec1_copy.c ../dsp-block-timing/src/block_time.h "$w/dsp/rpe/"
cp src/rpeDsp.c "$w/host/rpe/"
ln -s "$root/assets" "$w/assets"
cp ../dsp-matlab-validation/input.wav "$w/"
cp ../dsp-matlab-validation/output.wav "$w/reference.wav"
dest=$PWD
cd "$w"
if [ "$#" -eq 1 ]; then
    case "$1" in /*) ;; *) echo "Expected absolute batch path"; exit 1;; esac
    "${PYTHON:-python3}" compare.py "$1"
    cp ./*-comparison.csv "$dest/"
    echo "Saved comparison CSV in $dest"
    exit 0
fi
mkdir pc-results
gcc -O2 -std=c99 -DEX04_EXTERNAL_HRIR -fPIC -shared -o pc-results/test.so pc/adapter.c dsp/rpe/RpeSpatial.c dsp/dsp_spatial.c dsp/dsp_room.c dsp/dsp_motion.c dsp/fft_ola.c host/rpe/hrirLoader.c host/audio/audioWav.c -lm
"${PYTHON:-python3}" pc/test.py
