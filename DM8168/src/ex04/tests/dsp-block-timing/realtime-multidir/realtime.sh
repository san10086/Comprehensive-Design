#!/bin/sh
set -eu
cd "$(dirname "$0")"
export LC_ALL=C EX04_FIRMWARE_LOADER=/usr/bin/firmware_loader
unset EX04_APP EX04_DSP_IMAGE EX04_HRIR_ROOT
case "${1:-pilot}" in
 pilot) seconds=10; codes=46845 ;;
 full) seconds=60; codes="32400 32490 32580 46845 54250 32580 46845 54250 32400 32490 54250 32400 32490 32580 46845" ;;
 *) echo 'Use sh realtime.sh pilot or sh realtime.sh full'; exit 2;;
esac
expected=$(( (seconds*44100+1023)/1024 ))
d="rt-${1:-pilot}-$(date +%Y%m%d-%H%M%S)-$$"
mkdir "$d"
echo "Results: $PWD/$d"
sh checksums.sh check > "$d/check.log" 2>&1 || { tail "$d/check.log"; exit 1; }
i=0
for a in $codes; do
 i=$((i+1))
 tag=$(printf '%02d-%s' "$i" "$a")
 echo "$tag direction=$a seconds=$seconds expected=$expected"
 log="$d/$tag.log"
 tmp="/tmp/rt-$$-$tag.log"
 # Delay NFS writes until capture has stopped.
 rc=0
 sh run-rpe.sh engine --seconds "$seconds" --mode 10 --a "$a" --socket "/tmp/rt-$$.sock" > "$tmp" 2>&1 || rc=$?
 cp "$tmp" "$log" && rm -f "$tmp" || exit 1
 if [ "$rc" != 0 ]; then tail -50 "$log"; exit "$rc"; fi
 grep "^RPE configured: version=5 mode=10 A=$a .*pairs=1 .*tail=511" "$log" || exit 1
 grep '^RT_' "$log"
 grep '^ENGINE_FINAL ' "$log"
 awk -F, -v n="$expected" '/^DSP_TIME,/{if ($2!=1024 || $3!~/^[0-9]+$/ || $3<2 || $3%2) bad=1; k++;sum+=$3;if($3>m)m=$3}
 END{if(k)printf "blocks=%d mean_ms=%.6f max_ms=%.3f\n",k,sum/k/1000,m/1000; if(k!=n || bad)exit 1}' "$log" || { echo "CHECK_FAILED $log"; exit 1; }
 for f in captured processed played; do grep -q "\"$f\":$expected," "$log" || exit 1; done
 for f in dropped capture_xruns playback_xruns; do grep -q "\"$f\":0," "$log" || { echo "CHECK_FAILED $f"; exit 1; }; done
done
echo "CAPTURE_OK $PWD/$d"
