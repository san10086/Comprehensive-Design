#!/bin/sh
set -eu
cd "$(dirname "$0")"
base=$PWD
export LC_ALL=C EX04_FIRMWARE_LOADER=/usr/bin/firmware_loader
unset EX04_APP EX04_DSP_IMAGE EX04_HRIR_ROOT EX04_TRACE_DIR
seconds=600
cd "${RELEASE:-/home/root/dsp-realtime-multidir-timing}"
d="$base/full-$(date +%Y%m%d-%H%M%S)-$$"
mkdir "$d"
echo "Results: $d"
uname -a > "$d/environment.txt"
sh checksums.sh check > "$d/check.log" 2>&1 || { tail "$d/check.log"; exit 1; }
cp SHA256SUMS "$d/"
 sock="/tmp/ch4-$$.sock"
 tmp="/tmp/ch4-$$"
 mkdir "$tmp"
 echo "mode=6 40e045 seconds=$seconds 44100 Hz / 1024 frames"
 : > "$tmp/status.jsonl"
 (
  i=0
  while [ "$i" -lt 23 ]; do
   sleep 25
   [ -S "$sock" ] || exit 0
   ./app_host_rpe engine-ctl "$sock" status >> "$tmp/status.jsonl" 2>> "$tmp/status.err" || echo "status query failed"
   i=$((i+1))
   echo "Status query $i"
  done
 ) &
 watch=$!
 rc=0
 sh run-rpe.sh engine --seconds "$seconds" --mode 6 --socket "$sock" > "$tmp/engine.log" 2>&1 || rc=$?
 kill "$watch" 2>/dev/null || :
 wait "$watch" 2>/dev/null || :
 cp "$tmp"/* "$d/"
 rm -f "$tmp/engine.log" "$tmp/status.jsonl" "$tmp/status.err"
 rmdir "$tmp"
 if [ "$rc" != 0 ]; then tail -40 "$d/engine.log"; exit "$rc"; fi
 grep '^RPE configured:' "$d/engine.log"
 grep '^ENGINE_FINAL ' "$d/engine.log"
 echo "DSP timing records: $(grep -c '^DSP_TIME,' "$d/engine.log")"
 echo "ENGINE_CAPTURE_OK; analyze on Ubuntu"
sync
