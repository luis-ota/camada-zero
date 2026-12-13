#!/usr/bin/env bash
# Run a game with one Mali driver, without touching the OS library links.
set -eu
bin=$1
shift
dir=/usr/local/lib/aarch64-linux-gnu
driver=$dir/libmali-bifrost-g31-rxp0-gbm.so
legacy=libmali-bifrost-g31-rxp0-wayland-gbm.so

# Use the built-in codec directly when idle, keeping ALSA's format conversion.
# Respect explicit device choices and leave an occupied output to the mixer.
pcm=/proc/asound/card0/pcm0p/sub0/hw_params
if [[ -z ${AUDIODEV:-} && -r $pcm && $(<"$pcm") == closed ]] &&
   grep -q '^ 0 .*rk817' /proc/asound/cards; then
    export AUDIODEV=plughw:0,0
fi

# Some ArkOS SDL builds request the Wayland library by its full filename,
# even when GLES and EGL already point at the newer GBM driver.
if [[ ${CZ_SYSTEM_MALI:-0} == 1 || ! -r $driver || ! -e /usr/lib/aarch64-linux-gnu/$legacy ||
      ! $dir/libGLESv2.so -ef $driver || ! $dir/libEGL.so.1 -ef $driver ||
      ! $dir/libgbm.so.1 -ef $driver ]]; then
    exec "$bin" "$@"
fi

private=$(mktemp -d /tmp/cz-gbm.XXXXXXXX) || exec "$bin" "$@"
cleanup() {
    rm -f -- "$private/$legacy"
    rmdir -- "$private"
}
trap cleanup EXIT
if ln -s "$driver" "$private/$legacy"; then
    LD_LIBRARY_PATH="$private:$dir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$bin" "$@"
else
    "$bin" "$@"
fi
