#!/usr/bin/env bash
# Copy the runtime libs and gamefiles to a jailbroken PS5 and launch reVC.elf.
# Needs ftpsrv (port 2121) and elfldr (port 9021) running on the console.
#   ./scripts/ps5/deploy.sh <ps5-ip> [libs|gamefiles|run|all|log]   (default: run)
#   log: download revc.log (and revc.log.old) from the console into ./ps5-logs/
set -euo pipefail
cd "$(dirname "$0")/../.."
HOST="${1:?usage: deploy.sh <ps5-ip> [libs|gamefiles|run|all|log]}"
WHAT="${2:-run}"
PS5_PAYLOAD_SDK="${PS5_PAYLOAD_SDK:-$HOME/ps5-payload-sdk}"
LIBDIR="$PS5_PAYLOAD_SDK/target/user/homebrew/lib"
DATA_DIR="${REVC_PS5_DATA_DIR:-/data/reVC}"
FTP="ftp://$HOST:2121"

libs() {
    # OpenGL on PS5 = Mesa zink over RADV; these are loaded from /user/homebrew/lib.
    for f in libGL.so.1 libEGL.so.1 libGLESv2.so.2 libgallium-26.2.0.so libvulkan.so.1; do
        echo "upload $f"
        curl -sS --ftp-create-dirs -T "$LIBDIR/$f" "$FTP/user/homebrew/lib/$f"
    done
}
gamefiles() {
    # reVC's extra/updated files (not the original game data, which you copy yourself).
    (cd gamefiles && find . -type f | while read -r f; do
        echo "upload ${f#./}"
        curl -sS --ftp-create-dirs -T "$f" "$FTP$DATA_DIR/${f#./}"
    done)
}
run() {
    "$PS5_PAYLOAD_SDK/bin/prospero-deploy" -h "$HOST" -p 9021 build-ps5/src/reVC.elf
}
log() {
    mkdir -p ps5-logs
    for f in revc.log revc.log.old; do
        curl -sS -o "ps5-logs/$f" "$FTP$DATA_DIR/$f" && echo "saved ps5-logs/$f" || true
    done
}
case "$WHAT" in
    libs) libs ;; gamefiles) gamefiles ;; run) run ;; log) log ;;
    all) libs; gamefiles; run ;;
    *) echo "unknown step $WHAT" >&2; exit 1 ;;
esac
