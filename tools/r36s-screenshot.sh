#!/usr/bin/env bash
# Capture a single 640x480 PNG screenshot from the R36S DRM framebuffer.
# Usage: ./tools/r36s-screenshot.sh <output.png>
set -euo pipefail

OUT="${1:-/tmp/r36s-shot.png}"
HOST="${R36S_HOST:-r36s}"
TMP_RAW="$(mktemp /tmp/r36s-shot.XXXXXX.raw)"
trap 'rm -f "$TMP_RAW"' EXIT

ssh -o BatchMode=yes "$HOST" "sudo drmcap /tmp/shot.raw" >/dev/null
scp -q -o BatchMode=yes "$HOST:/tmp/shot.raw" "$TMP_RAW"
ffmpeg -y -loglevel error -f rawvideo -pix_fmt bgra -s 640x480 -i "$TMP_RAW" -frames:v 1 -update 1 "$OUT"
echo "Saved screenshot: $OUT"
