#!/bin/sh
set -eu
cd "$(dirname "$0")"
export LC_ALL=C EX04_FIRMWARE_LOADER=/usr/bin/firmware_loader
unset EX04_APP EX04_DSP_IMAGE EX04_HRIR_ROOT
case "${1:-pilot}" in
 pilot) codes=46845 ;;
 full) codes="32400 32490 32580 46845 54250" ;;
 *) echo 'Use sh realtime.sh pilot or sh realtime.sh full'; exit 2;;
esac
d="validation-${1:-pilot}-$(date +%Y%m%d-%H%M%S)-$$"
mkdir "$d"
echo "Results: $PWD/$d"
sh checksums.sh check > "$d/check.log" 2>&1 || { tail "$d/check.log"; exit 1; }
for a in $codes; do
 echo "Recording $a"
 mkdir "$d/$a"
 export EX04_TRACE_DIR="$PWD/$d/$a"
 tmp="/tmp/validate-$$-$a.log"
 log="$d/$a/run.log"
 rc=0
 sh run-rpe.sh engine --seconds 10 --mode 10 --a "$a" --socket "/tmp/validate-$$.sock" > "$tmp" 2>&1 || rc=$?
 cp "$tmp" "$log" && rm -f "$tmp" || exit 1
 if [ "$rc" != 0 ]; then tail -35 "$log"; exit "$rc"; fi
 grep "^RPE configured: version=5 mode=10 A=$a .*pairs=1 .*tail=511" "$log"
 grep '^TRACE_OK frames=441344' "$log"
 grep '^ENGINE_FINAL ' "$log" | grep '"ok":true' > "$d/$a/final.jsonline"
 for f in captured processed played; do
   grep -q "\"$f\":431," "$d/$a/final.jsonline" || { echo "CHECK_FAILED $f"; exit 1; }
 done
 for f in dropped capture_xruns playback_xruns history_resets configure_calls; do
   grep -q "\"$f\":0," "$d/$a/final.jsonline" || { echo "CHECK_FAILED $f"; exit 1; }
 done
done
echo "CAPTURE_OK $PWD/$d"
