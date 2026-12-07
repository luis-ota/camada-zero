#!/usr/bin/env bash
# Deploy and run a native aarch64 binary on R36S cleanly (stopping EmulationStation and restoring it on exit).
# Usage: ./tools/r36s-run.sh <local_binary> [remote_path=/tmp/cz-bin] [-- binary_args...]
set -euo pipefail

if [ $# -lt 1 ]; then
  echo "Usage: $0 <local_binary> [remote_path] [-- args...]" >&2
  exit 1
fi

LOCAL_BIN="$1"; shift
REMOTE_BIN="/tmp/$(basename "$LOCAL_BIN")"
if [ $# -gt 0 ] && [ "$1" != "--" ]; then
  REMOTE_BIN="$1"; shift
fi
if [ $# -gt 0 ] && [ "$1" = "--" ]; then
  shift
fi

HOST="${R36S_HOST:-r36s}"
ARGS="$*"

scp -q -o BatchMode=yes "$LOCAL_BIN" "$HOST:$REMOTE_BIN"
ssh -o BatchMode=yes "$HOST" bash -s -- "$REMOTE_BIN" "$ARGS" <<'EOF'
set -euo pipefail
BIN="$1"
ARGS="${2:-}"
chmod +x "$BIN"

sudo touch /tmp/r36s-console.lock
cleanup() {
  sudo rm -f /tmp/r36s-console.lock
  sudo systemctl start emulationstation || true
}
trap cleanup EXIT

sudo systemctl stop emulationstation
sleep 1.5
sudo mkdir -p /run/user/1002 && sudo chown ark:ark /run/user/1002 && sudo chmod 700 /run/user/1002
sudo chmod 666 /dev/tty0 /dev/tty1 /dev/input/event1 2>/dev/null || true

set +e
XDG_RUNTIME_DIR=/run/user/1002 SDL_AUDIODRIVER=alsa \
  "$BIN" $ARGS
RC=$?
set -e
exit $RC
EOF
