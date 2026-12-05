#!/bin/sh
set -eu
APP_DIR=$(CDPATH= cd "$(dirname "$0")" && pwd)
cd "$APP_DIR"
EX04_QT_DIR=${EX04_QT_DIR:-/home/qt_arm/qt5.9.7_install}
EX04_FONT_DIR=${EX04_FONT_DIR:-/home/root/ex04-fonts}
if [ ! -r "$EX04_FONT_DIR/wqy-microhei.ttc" ] || [ ! -r "$EX04_FONT_DIR/fonts.conf" ]; then
    echo "Missing Chinese font or fonts.conf in $EX04_FONT_DIR" >&2
    exit 1
fi
mkdir -p /tmp/ex04-fontconfig-cache
export LD_LIBRARY_PATH="$EX04_QT_DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$EX04_QT_DIR/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH="$EX04_QT_DIR/plugins/platforms"
export QT_QPA_FONTDIR="$EX04_FONT_DIR"
export FONTCONFIG_FILE="$EX04_FONT_DIR/fonts.conf"
exec ./ex04_frontend_arm -platform "${QT_QPA_PLATFORM:-linuxfb}" "$@"
