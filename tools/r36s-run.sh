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
TOOLS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
printf -v REMOTE_ARGS ' %q' "$REMOTE_BIN" "$@"

scp -q -o BatchMode=yes "$LOCAL_BIN" "$HOST:$REMOTE_BIN"
{
cat <<'EOF'
set -euo pipefail
BIN="$1"
chmod +x "$BIN"

WRAPPER=$(mktemp /tmp/cz-launch.XXXXXXXX)
cleanup() {
  rm -f -- "$WRAPPER"
  sudo rm -f /tmp/r36s-console.lock
  sudo systemctl start emulationstation || true
}
trap cleanup EXIT
sudo touch /tmp/r36s-console.lock
# An already running ArkOS slideshow only exits when it sees the menu
# again. Let it release the display and music before starting the game.
if pgrep -x image-viewer >/dev/null; then
  sudo systemctl start emulationstation
  for i in {1..30}; do
    ps -C image-viewer -o stat= | grep -q '^[^Z]' || break
    sleep 0.1
  done
fi
sudo systemctl stop emulationstation
for i in {1..30}; do
  pcm=/proc/asound/card0/pcm0p/sub0/hw_params
  [[ ! -r $pcm || $(<"$pcm") == closed ]] && break
  sleep 0.1
done
cat >"$WRAPPER" <<'GBM_SCRIPT'
EOF
cat "$TOOLS_DIR/r36s-gbm.sh"
cat <<'EOF'
GBM_SCRIPT
XDG_RUNTIME_DIR="/run/user/$(id -u)" SDL_AUDIODRIVER=alsa bash "$WRAPPER" "$@"
EOF
} | ssh -o BatchMode=yes "$HOST" "bash -s --$REMOTE_ARGS"
