#!/bin/sh
# Run in the release folder after copying locally generated fixtures to fixtures/.
# This generates evidence for numerical comparison later on the development PC.
set -eu
FIXTURES=${1:-./fixtures}
RESULTS=${2:-./board-results}
[ ! -e "$RESULTS" ] || { echo "Choose a fresh results directory: $RESULTS" >&2; exit 1; }
mkdir -p "$RESULTS"
uname -a > "$RESULTS/environment.txt"
cat /proc/cmdline >> "$RESULTS/environment.txt"
date -u >> "$RESULTS/environment.txt"
sh ./checksums.sh check > "$RESULTS/release-check.log" 2>&1
cp SHA256SUMS "$RESULTS/release-SHA256SUMS"
cp MD5SUMS "$RESULTS/release-MD5SUMS"
./run-rpe.sh directions > "$RESULTS/directions.log" 2>&1
render() {
    name=$1; input=$2; shift 2
    ./run-rpe.sh file --input "$FIXTURES/$input" --output "$RESULTS/$name.wav" "$@" > "$RESULTS/$name.log" 2>&1
}
render single-a input.wav --algo spatial --elevation 0 --azimuth 0
render single-b input.wav --algo spatial --elevation 0 --azimuth 90
render dual dual-input.wav --algo dual --a-elevation 0 --a-azimuth 270 --b-elevation 0 --b-azimuth 90
render generic input.wav --algo spatial --elevation -40 --azimuth 45
render generic-dual dual-input.wav --algo dual --a-elevation -40 --a-azimuth 45 --b-elevation 90 --b-azimuth 0
sh ./checksums.sh files "$RESULTS/"*.wav > "$RESULTS/output-HASHES" 2> "$RESULTS/output-hash-tool.log"
echo 'Rendering finished; copy fixtures and results back for verify_offline.py compare.'
echo 'Numerical comparison and listening are still required for acceptance A.'
