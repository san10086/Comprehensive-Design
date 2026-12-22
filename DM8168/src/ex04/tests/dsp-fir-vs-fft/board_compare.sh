#!/bin/sh
# Run on DM8168 only. A new RPE process and clean filter state for every run.
set -eu
cd "$(dirname "$0")"
export LC_ALL=C
unset EX04_APP EX04_DSP_IMAGE EX04_HRIR_ROOT
export EX04_FIRMWARE_LOADER=/usr/bin/firmware_loader
test -x "$EX04_FIRMWARE_LOADER" || { echo "Missing firmware_loader"; exit 1; }
d="ab-$(date +%Y%m%d-%H%M%S)-$$"
mkdir "$d"
echo "Results: $PWD/$d"
uname -a > "$d/environment.txt"
sh checksums.sh check > "$d/check.log" 2>&1 || { tail "$d/check.log"; exit 1; }
sh checksums.sh files input.wav app_host_rpe dm81xx_c6xdsp_release.xe674 hrir/elev40/L40e045a.wav hrir/elev40/R40e045a.wav > "$d/files.txt"
for tag in fir1 fft1 fft2 fir2 fir3 fft3; do
    case "$tag" in
        fir*) mode=6; kernel=Q15_FIR; set -- --algo spatial40 ;;
        fft*) mode=10; kernel=FFT_OLA; set -- --algo spatial --elevation 40 --azimuth 45 ;;
    esac
    p="$d/$tag"
    mkdir "$p"
    echo "$tag"; echo "$tag" >> "$d/order.txt"
    echo "sh run-rpe.sh file --input input.wav --output $p/output.wav $*" > "$p/command.txt"
    if ! sh run-rpe.sh file --input input.wav --output "$p/output.wav" "$@" > "$p/run.log" 2>&1; then
        tail -40 "$p/run.log"; exit 1
    fi
    grep "RPE configured: version=5 mode=$mode A=46845 .*pairs=1 .*tail=511" "$p/run.log" >/dev/null || { echo "Unexpected mode/direction: $p"; exit 1; }
    awk -v kernel="$kernel" -v csv="$p/blocks.csv" -f timing.awk "$p/run.log" > "$p/summary.txt" || { cat "$p/summary.txt"; exit 1; }
    cat "$p/summary.txt"
done
echo "CAPTURE_OK $PWD/$d"
