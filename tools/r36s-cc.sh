#!/usr/bin/env bash
# Cross-compile C/C++ for R36S (RK3326 aarch64, Cortex-A35, Ubuntu 19.10 / glibc 2.30).
set -euo pipefail

TOOLS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SYSROOT="$TOOLS_DIR/r36s-sysroot"

ZIG_BIN="${ZIG_BIN:-python-zig}"
if ! command -v "$ZIG_BIN" >/dev/null 2>&1; then
  ZIG_BIN="uvx --from ziglang python-zig"
fi

exec $ZIG_BIN cc \
  -target aarch64-linux-gnu.2.30 \
  -mcpu=cortex_a35 \
  -isystem "$SYSROOT/include" \
  -isystem "$SYSROOT/include/SDL2" \
  -L"$SYSROOT/lib" \
  -Wl,--allow-shlib-undefined \
  "$@"
