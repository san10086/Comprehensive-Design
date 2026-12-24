#!/bin/sh
set -eu
cd "$(dirname "$0")"
base=$PWD
export LC_ALL=C EX04_FIRMWARE_LOADER=/usr/bin/firmware_loader
unset EX04_APP EX04_DSP_IMAGE EX04_HRIR_ROOT EX04_TRACE_DIR
cd "${RELEASE:-/home/root/dsp-realtime-multidir-timing}"
d="$base/room-$(date +%Y%m%d-%H%M%S)-$$"
mkdir "$d"
echo "Results: $d"
uname -a > "$d/environment.txt"
sh checksums.sh check > "$d/check.log" 2>&1 || { tail "$d/check.log"; exit 1; }
cp SHA256SUMS "$d/"
 FIXTURES="$base/fixtures"
 RESULTS="$d"
single() {
    name=$1; preset=$2; distance=$3
    echo "Running $name"
    ./run-rpe.sh file --input "$FIXTURES/numeric.wav" --output "$RESULTS/$name.wav" \
        --algo room --elevation 0 --azimuth 0 --room "$preset" --distance "$distance" \
        > "$RESULTS/$name.log" 2>&1
}
dual() {
    name=$1; preset=$2; a=$3; b=$4
    echo "Running $name"
    ./run-rpe.sh file --input "$FIXTURES/numeric.wav" --output "$RESULTS/$name.wav" \
        --algo room-dual --a-elevation 0 --a-azimuth 270 --b-elevation 0 --b-azimuth 90 \
        --room "$preset" --a-distance "$a" --b-distance "$b" > "$RESULTS/$name.log" 2>&1
}
single dry-near dry 1.0
single small-near small 1.0
single small-mid small 4.0
single small-far small 8.0
single hall-near hall 1.0
dual dual-small small 1.0 8.0
dual dual-hall hall 1.0 8.0
dual dual-swapped hall 8.0 1.0
 echo "ROOM_CAPTURE_OK 8 WAVs; compare on Ubuntu"
sync
