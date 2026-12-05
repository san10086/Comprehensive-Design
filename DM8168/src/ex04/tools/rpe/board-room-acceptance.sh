#!/bin/sh
# Run manually in the fixed release directory. Never reuse a result directory.
set -eu
FIXTURES=${1:-./room-fixtures}
RESULTS=${2:-./room-results}
[ ! -e "$RESULTS" ] || { echo "Choose a fresh results directory: $RESULTS" >&2; exit 1; }
mkdir -p "$RESULTS"
uname -a > "$RESULTS/environment.txt"
sh ./checksums.sh check > "$RESULTS/release-check.log" 2>&1
cp SHA256SUMS "$RESULTS/release-SHA256SUMS"
cp MD5SUMS "$RESULTS/release-MD5SUMS"
single() {
    name=$1; preset=$2; distance=$3
    ./run-rpe.sh file --input "$FIXTURES/numeric.wav" --output "$RESULTS/$name.wav" \
        --algo room --elevation 0 --azimuth 0 --room "$preset" --distance "$distance" \
        > "$RESULTS/$name.log" 2>&1
}
dual() {
    name=$1; preset=$2; a=$3; b=$4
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
# Long clips for the three listening comparisons; no per-file normalization.
for preset in dry small hall; do
    for distance in 1.0 4.0 8.0; do
        name="listen-$preset-$distance"
        ./run-rpe.sh file --input "$FIXTURES/listen-single.wav" --output "$RESULTS/$name.wav" \
            --algo room --elevation 0 --azimuth 0 --room "$preset" --distance "$distance" \
            > "$RESULTS/$name.log" 2>&1
    done
done
for pair in near-far far-near; do
    if [ "$pair" = near-far ]; then a=1.0; b=8.0; else a=8.0; b=1.0; fi
    ./run-rpe.sh file --input "$FIXTURES/listen-dual.wav" --output "$RESULTS/listen-$pair.wav" \
        --algo room-dual --a-elevation 0 --a-azimuth 270 --b-elevation 0 --b-azimuth 90 \
        --room hall --a-distance "$a" --b-distance "$b" > "$RESULTS/listen-$pair.log" 2>&1
done
sh ./checksums.sh files "$RESULTS/"*.wav > "$RESULTS/output-HASHES" 2> "$RESULTS/output-hash-tool.log"
echo 'Copy results back for room_acceptance.py compare. Numerical, realtime and listening acceptance remain separate.'
