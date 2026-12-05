#!/bin/sh
# Manually install launchers that use the verified system ALSA defaults.
set -eu
PATCH_DIR=$(CDPATH= cd "$(dirname "$0")" && pwd -P)
TARGET=${1:-/home/root/ex04_syslink_dsp/release}
TARGET=$(CDPATH= cd "$TARGET" && pwd -P)
case "$TARGET" in
    /home/root/ex04_syslink_dsp/release|/home/user/ti-ezsdk_dm816x-evm_5_05_01_04/filesystem/ezsdk-dm816x-evm-rootfs/home/root/ex04_syslink_dsp/release) ;;
    *) echo "Unexpected release path: $TARGET" >&2; exit 1 ;;
esac
cd "$PATCH_DIR"
sh ./checksums.sh check
cd "$TARGET"
[ ! -e .rpe-run.lock ] || { echo 'Stop the audio task first' >&2; exit 1; }
if [ "$TARGET" = /home/root/ex04_syslink_dsp/release ]; then
    case "$(ps)" in
        *ex04_frontend_a*|*ex04_ipc_peer*|*app_host*) echo 'Quit the GUI and audio processes first' >&2; exit 1 ;;
    esac
    for status in /proc/asound/card*/pcm*/sub*/status; do
        [ -r "$status" ] || continue
        [ "$(cat "$status")" = closed ] || { echo "Audio device active: $status" >&2; exit 1; }
    done
fi
sh ./checksums.sh check
for file in audio-input-p2.sh run-rpe.sh run-qt4.sh run-qt5.sh P2_INPUT_INFO.txt SHA256SUMS MD5SUMS; do
    [ ! -L "$file" ] || { echo "Refusing symlink: $file" >&2; exit 1; }
done
for file in run-rpe.sh run-qt4.sh run-qt5.sh; do
    [ -f "$file" ] || { echo "Missing launcher: $file" >&2; exit 1; }
done
# Quit the GUI before installation, including when updating its NFS rootfs.
mkdir -p logs
LOG=$(mktemp -d "$TARGET/logs/p2-install.XXXXXX")
cp SHA256SUMS "$LOG/before-SHA256SUMS"
cp MD5SUMS "$LOG/before-MD5SUMS"
BEFORE=$(sh ./checksums.sh files app_host_rpe dm81xx_c6xdsp_release.xe674 source-manifest.json)
printf '%s\n' "$BEFORE" > "$LOG/backend-HASHES"
# Keep the original compiled ARM/DSP source manifest. This is a script overlay.
for file in audio-input-p2.sh run-rpe.sh run-qt4.sh run-qt5.sh P2_INPUT_INFO.txt; do
    cp "$PATCH_DIR/$file" "$file"
done
chmod 755 audio-input-p2.sh run-rpe.sh run-qt4.sh run-qt5.sh
for algorithm in SHA256SUMS MD5SUMS; do
    {
        while read -r digest file; do
            case "$file" in
                audio-input-p2.sh|run-rpe.sh|run-qt4.sh|run-qt5.sh|P2_INPUT_INFO.txt) continue ;;
            esac
            printf '%s  %s\n' "$digest" "$file"
        done < "$LOG/before-$algorithm"
        while read -r digest file; do
            case "$file" in
                audio-input-p2.sh|run-rpe.sh|run-qt4.sh|run-qt5.sh|P2_INPUT_INFO.txt)
                    printf '%s  %s\n' "$digest" "$file" ;;
            esac
        done < "$PATCH_DIR/$algorithm"
    } > "$LOG/$algorithm"
    cp "$LOG/$algorithm" "$algorithm"
done
sh ./checksums.sh check > "$LOG/release-check.log" 2>&1
AFTER=$(sh ./checksums.sh files app_host_rpe dm81xx_c6xdsp_release.xe674 source-manifest.json)
[ "$BEFORE" = "$AFTER" ] || { echo 'Backend changed during installation' >&2; exit 1; }
echo "P2_INPUT_INSTALL_OK=$TARGET"
echo "LOG_DIR=$LOG"
