#!/bin/sh
# Compatible with the target shell: probe tools by running a harmless hash.
set -eu
MODE=${1:-check}
[ "$#" -eq 0 ] || shift
if sha256sum /dev/null >/dev/null 2>&1; then
    TOOL=sha256sum; MANIFEST=SHA256SUMS
elif busybox sha256sum /dev/null >/dev/null 2>&1; then
    TOOL=busybox-sha256sum; MANIFEST=SHA256SUMS
elif md5sum /dev/null >/dev/null 2>&1; then
    TOOL=md5sum; MANIFEST=MD5SUMS
elif busybox md5sum /dev/null >/dev/null 2>&1; then
    TOOL=busybox-md5sum; MANIFEST=MD5SUMS
else
    echo 'No working SHA256 or MD5 tool; verification stopped.' >&2
    exit 1
fi
hash_run() {
    case "$TOOL" in
        sha256sum) sha256sum "$@" ;;
        busybox-sha256sum) busybox sha256sum "$@" ;;
        md5sum) md5sum "$@" ;;
        busybox-md5sum) busybox md5sum "$@" ;;
    esac
}
echo "HASH_TOOL=$TOOL" >&2
case "$MODE" in
    check) hash_run -c "$MANIFEST" ;;
    files) hash_run "$@" ;;
    *) echo 'Usage: sh checksums.sh [check | files FILE ...]' >&2; exit 2 ;;
esac
