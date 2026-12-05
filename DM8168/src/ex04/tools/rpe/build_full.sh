#!/bin/bash
# Run manually in the VM, after extracting and checking this source package.
set -eu
cd /home/user/ex04
test "$(pwd -P)" = /home/user/ex04
sha256sum -c SOURCE_SHA256SUMS > /tmp/ex04-full-source-check.log
EX04_QMAKE=/home/qt_arm/qt5.9.7_install/bin/qmake
test -x "$EX04_QMAKE"
test "$("$EX04_QMAKE" -query QT_VERSION)" = 5.9.7
test -x /home/user/arm-2014.05/bin/arm-none-linux-gnueabi-g++
export PATH="/home/user/arm-2014.05/bin:$PATH"
export QMAKESPEC=linux-TIarmv7-g++
EX04_QT_BUILD=/home/user/ex04/frontend_arm/build-full-qt597-arm
EX04_QT_CORE=/home/user/ex04/frontend_arm/build-full-qt597-core
EX04_FULL_RELEASE_DIR=${EX04_FULL_RELEASE_DIR:-build/release-full-motion-3d-20261204-v1}
test ! -e "$EX04_QT_BUILD"
test ! -e "$EX04_QT_CORE"
mkdir -p logs
EX04_LOG=$(mktemp /home/user/ex04/logs/full-build.XXXXXX.log)
echo "BUILD_LOG=$EX04_LOG"
if (
    set -eu
    python3 tools/rpe/build_q15.py || exit $?
    BUILD_TARGET=arm BUILD_DIR="$EX04_QT_BUILD" sh frontend_arm/build.sh "$EX04_QMAKE" || exit $?
    mkdir "$EX04_QT_CORE" || exit $?
    (
        cd "$EX04_QT_CORE" || exit $?
        "$EX04_QMAKE" /home/user/ex04/frontend_arm/tests/engine-client.pro || exit $?
        make -j"${JOBS:-2}" || exit $?
    ) || exit $?
    python3 tools/rpe/stage_full.py \
        --backend build/rpe-release-q15-v1 \
        --qt-build "$EX04_QT_BUILD" \
        --qt-test "$EX04_QT_CORE/test_engine_client" \
        --output "$EX04_FULL_RELEASE_DIR"
) > "$EX04_LOG" 2>&1; then
    tail -n 15 "$EX04_LOG"
    echo FULL_BUILD_OK
else
    EX04_RC=$?
    tail -n 100 "$EX04_LOG"
    echo "FULL_BUILD_FAILED rc=$EX04_RC LOG=$EX04_LOG"
    exit "$EX04_RC"
fi
