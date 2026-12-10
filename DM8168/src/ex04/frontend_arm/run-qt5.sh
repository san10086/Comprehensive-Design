#!/bin/sh
set -eu
usage() {
    echo "Usage: $0 [--display hdmi|vnc] [application arguments]"
    echo 'Default: HDMI (linuxfb), or QT_QPA_PLATFORM when set.'
    echo 'VNC: 1120x724, port 5900. Put --display before application arguments.'
}
EX04_PLATFORM=${QT_QPA_PLATFORM:-linuxfb}
case "${1:-}" in
    --display)
        if [ "$#" -lt 2 ]; then
            usage >&2
            exit 2
        fi
        case "$2" in
            hdmi) EX04_PLATFORM=linuxfb ;;
            vnc) EX04_PLATFORM='vnc:size=1120x724:port=5900' ;;
            *) echo "Invalid display: $2" >&2; usage >&2; exit 2 ;;
        esac
        shift 2
        ;;
    --help|-h) usage; exit 0 ;;
esac
APP_DIR=$(CDPATH= cd "$(dirname "$0")" && pwd)
cd "$APP_DIR"
EX04_QT_DIR=${EX04_QT_DIR:-/home/qt_arm/qt5.9.7_install}
EX04_FONT_DIR=${EX04_FONT_DIR:-/home/root/ex04-fonts}
case "$EX04_PLATFORM" in
    vnc|vnc:*)
        if [ ! -r "$EX04_QT_DIR/plugins/platforms/libqvnc.so" ]; then
            echo "Missing VNC plugin: $EX04_QT_DIR/plugins/platforms/libqvnc.so" >&2
            exit 1
        fi
        EX04_VNC_PORT=5900
        case "$EX04_PLATFORM" in
            *:port=*) EX04_VNC_PORT=${EX04_PLATFORM#*:port=}; EX04_VNC_PORT=${EX04_VNC_PORT%%:*} ;;
        esac
        if ! EX04_LISTENERS=$(netstat -lnt); then
            echo 'Cannot inspect VNC port with netstat -lnt' >&2
            exit 1
        fi
        if printf '%s\n' "$EX04_LISTENERS" | grep -q ":$EX04_VNC_PORT[[:space:]]"; then
            echo "ERROR: PORT_BUSY=$EX04_VNC_PORT" >&2
            exit 1
        fi
        ;;
esac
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
export QT_QPA_PLATFORM="$EX04_PLATFORM"
exec ./ex04_frontend_arm -platform "$EX04_PLATFORM" "$@"
