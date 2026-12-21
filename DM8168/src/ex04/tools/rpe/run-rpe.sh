#!/bin/sh
# Run from the staged release directory. No legacy slaveloader is used.
set -u
APP=${EX04_APP:-./app_host_rpe}
IMAGE=${EX04_DSP_IMAGE:-./dm81xx_c6xdsp_release.xe674}
LOADER=${EX04_FIRMWARE_LOADER:-firmware_loader}
export EX04_HRIR_ROOT=${EX04_HRIR_ROOT:-./hrir}
[ "$#" -gt 0 ] || set -- --help
case "$1" in
    directions|hrir-sets|--help|-h) exec "$APP" "$@" ;;
    file|smoke|record|engine) ;;
    *) echo 'RPE runner supports engine, file, smoke, record, directions, hrir-sets only' >&2; exit 2 ;;
esac
for arg in "$@"; do
    [ "$arg" != --check ] || exec "$APP" "$@"
done
if [ "$1" = engine ]; then
    "$APP" "$@" --check || exit $?
else
    "$APP" --check "$@" || exit $?
fi
if [ "$1" = record ]; then
    [ ! -e ./.rpe-run.lock ] || { echo 'RPE runner already active' >&2; exit 1; }
    exec "$APP" "$@"
fi
[ -r "$IMAGE" ] || { echo "Missing DSP image: $IMAGE" >&2; exit 1; }
# Prevent competing invocations of this runner in the same release directory.
LOCK=./.rpe-run.lock
mkdir "$LOCK" 2>/dev/null || { echo "RPE runner already active: $LOCK" >&2; exit 1; }
loaded=0
app_pid=
cleanup() {
    result=$?
    stop_failed=0
    trap - EXIT INT TERM
    if [ "$loaded" = 1 ]; then
        "$LOADER" 0 "$IMAGE" stop || {
            echo 'DSP stop failed; inspect firmware state before next run' >&2
            stop_failed=1
            [ "$result" != 0 ] || result=1
        }
    fi
    if [ "$stop_failed" = 0 ]; then
        rmdir "$LOCK"
    else
        echo "Retained $LOCK; confirm DSP is stopped before manually removing this empty lock directory" >&2
    fi
    exit "$result"
}
stop_app() {
    code=$1
    if [ -n "$app_pid" ]; then
        kill -INT "$app_pid" 2>/dev/null || :
        wait "$app_pid" || :
    fi
    exit "$code"
}
trap cleanup EXIT
trap 'stop_app 130' INT
trap 'stop_app 143' TERM
"$LOADER" 0 "$IMAGE" start || exit $?
loaded=1
"$APP" DSP "$@" &
app_pid=$!
wait "$app_pid"
result=$?
app_pid=
exit "$result"
