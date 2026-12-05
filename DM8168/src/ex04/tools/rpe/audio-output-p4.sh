#!/bin/sh
# Manual P4 correction only. Never called by launchers; never stores boot state.
set -eu
case "${1:-}" in apply|restore) ;; *) echo "Usage: $0 apply|restore evidence-directory" >&2; exit 2 ;; esac
[ "$#" = 2 ] || { echo 'An evidence directory name is required' >&2; exit 2; }
case "$2" in ''|.|..|*[!a-zA-Z0-9_-]*) echo 'Use a simple new evidence directory name' >&2; exit 2 ;; esac
[ "$(pwd -P)" = /home/root/ex04_syslink_dsp/release ] || {
    echo 'Run from /home/root/ex04_syslink_dsp/release on the board' >&2; exit 1;
}
[ ! -e .rpe-run.lock ] || { echo 'Stop the engine first' >&2; exit 1; }
for status in /proc/asound/card*/pcm*/sub*/status; do
    [ -r "$status" ] || continue
    [ "$(cat "$status")" = closed ] || { echo "Stop audio first: $status" >&2; exit 1; }
done
ex04_evidence="$PWD/$2"
ex04_before="$ex04_evidence/before.state"
if [ "$1" = restore ]; then
    [ -f "$ex04_before" ] || { echo "Missing $ex04_before" >&2; exit 1; }
    /usr/sbin/alsactl -f "$ex04_before" restore
    echo P4_RUNTIME_RESTORED
    exit 0
fi
mkdir "$ex04_evidence"
/usr/sbin/alsactl -f "$ex04_before" store
ex04_rollback=1
trap 'ex04_rc=$?; if [ "$ex04_rollback" = 1 ]; then /usr/sbin/alsactl -f "$ex04_before" restore || { echo "ROLLBACK_FAILED: restore before.state manually" >&2; exit 1; }; fi; exit "$ex04_rc"' 0
trap 'exit 130' 2
trap 'exit 143' 15
if [ -f /etc/asound.state ]; then
    cp -p /etc/asound.state "$ex04_evidence/boot-before.state"
fi
amixer contents > "$ex04_evidence/mixer-before.log"
amixer cset name='Left HP Mixer DACL1 Switch' off
amixer cset name='Right HP Mixer DACR1 Switch' off
# The unused cross paths were 118. Use the independently tested value 71 first.
amixer cset name='Left HP Mixer DACR1 Playback Volume' 71
amixer cset name='Right HP Mixer DACL1 Playback Volume' 71
amixer cset name='Left HP Mixer DACR1 Switch' on
amixer cset name='Right HP Mixer DACL1 Switch' on
/usr/sbin/alsactl -f "$ex04_evidence/after.state" store
amixer contents > "$ex04_evidence/mixer-after.log"
ex04_rollback=0
echo "P4_APPLIED_NOT_PERSISTED=$ex04_evidence"
