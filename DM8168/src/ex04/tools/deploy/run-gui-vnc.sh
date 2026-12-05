#!/bin/sh
set -eu

APPDIR=/home/root/ex04_syslink_dsp/release
cd "$APPDIR" || exit 1
# Compatibility entry; keep display selection and checks in the main launcher.
exec ./run-qt5.sh --display vnc "$@"
