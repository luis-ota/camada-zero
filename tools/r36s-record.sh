#!/usr/bin/env bash
# Record a 640x480 MP4 video from the R36S DRM framebuffer over SSH and encode locally with ffmpeg.
# Usage: ./tools/r36s-record.sh <output.mp4> [duration_sec=5] [fps=10]
set -euo pipefail

OUT="${1:-/tmp/r36s-record.mp4}"
DUR="${2:-5}"
FPS="${3:-10}"
HOST="${R36S_HOST:-r36s}"

# Stream raw BGRA 640x480 frames from R36S DRM active CRTC framebuffer to local ffmpeg.
ssh -o BatchMode=yes "$HOST" "sudo /usr/bin/python3 -u - $DUR $FPS" <<'PYEOF' \
| ffmpeg -y -loglevel error -f rawvideo -pix_fmt bgra -s 640x480 -r "$FPS" -i - \
    -c:v libx264 -preset fast -crf 20 -pix_fmt yuv420p "$OUT"
import ctypes, fcntl, mmap, os, sys, time

dur = float(sys.argv[1])
fps = float(sys.argv[2])
period = 1.0 / fps

def IOC(d, t, nr, sz):
    return (d << 30) | (sz << 16) | (t << 8) | nr

ch = ord('d')
GETRES  = IOC(3, ch, 0xA0, 64)
GETCRTC = IOC(3, ch, 0xA1, 100)
GETFB   = IOC(3, ch, 0xAD, 28)
MAPDUMB = IOC(3, ch, 0xB3, 16)

class Res(ctypes.Structure):
    _fields_ = [("fb_id_ptr", ctypes.c_uint64), ("crtc_id_ptr", ctypes.c_uint64),
                ("conn_id_ptr", ctypes.c_uint64), ("enc_id_ptr", ctypes.c_uint64),
                ("count_fbs", ctypes.c_uint32), ("count_crtcs", ctypes.c_uint32),
                ("count_conn", ctypes.c_uint32), ("count_enc", ctypes.c_uint32),
                ("min_w", ctypes.c_uint32), ("max_w", ctypes.c_uint32),
                ("min_h", ctypes.c_uint32), ("max_h", ctypes.c_uint32)]

class ModeInfo(ctypes.Structure):
    _fields_ = [("clock", ctypes.c_uint32), ("hdisplay", ctypes.c_uint16),
                ("hsync_start", ctypes.c_uint16), ("hsync_end", ctypes.c_uint16),
                ("htotal", ctypes.c_uint16), ("vdisplay", ctypes.c_uint16),
                ("vsync_start", ctypes.c_uint16), ("vsync_end", ctypes.c_uint16),
                ("vtotal", ctypes.c_uint16), ("vrefresh", ctypes.c_uint16),
                ("flags", ctypes.c_uint32), ("type", ctypes.c_uint32),
                ("name", ctypes.c_char * 32)]

class Crtc(ctypes.Structure):
    _fields_ = [("set_conn_ptr", ctypes.c_uint64), ("count_conn", ctypes.c_uint32),
                ("crtc_id", ctypes.c_uint32), ("fb_id", ctypes.c_uint32),
                ("x", ctypes.c_uint32), ("y", ctypes.c_uint32),
                ("gamma_size", ctypes.c_uint32), ("mode_valid", ctypes.c_uint32),
                ("mode", ModeInfo)]

class FbCmd(ctypes.Structure):
    _fields_ = [("fb_id", ctypes.c_uint32), ("width", ctypes.c_uint32),
                ("height", ctypes.c_uint32), ("pitch", ctypes.c_uint32),
                ("bpp", ctypes.c_uint32), ("depth", ctypes.c_uint32),
                ("handle", ctypes.c_uint32)]

class MapDumb(ctypes.Structure):
    _fields_ = [("handle", ctypes.c_uint32), ("pad", ctypes.c_uint32),
                ("offset", ctypes.c_uint64)]

fd = os.open("/dev/dri/card0", os.O_RDWR)
res = Res()
fcntl.ioctl(fd, GETRES, res)
crtcs = (ctypes.c_uint32 * max(res.count_crtcs, 1))()
fbs = (ctypes.c_uint32 * max(res.count_fbs, 1))()
conns = (ctypes.c_uint32 * max(res.count_conn, 1))()
encs = (ctypes.c_uint32 * max(res.count_enc, 1))()
res.crtc_id_ptr = ctypes.cast(crtcs, ctypes.c_void_p).value
res.fb_id_ptr = ctypes.cast(fbs, ctypes.c_void_p).value
res.conn_id_ptr = ctypes.cast(conns, ctypes.c_void_p).value
res.enc_id_ptr = ctypes.cast(encs, ctypes.c_void_p).value
fcntl.ioctl(fd, GETRES, res)

active_crtc = 0
for cid in crtcs:
    if not cid: continue
    c = Crtc(); c.crtc_id = cid
    try:
        fcntl.ioctl(fd, GETCRTC, c)
    except OSError:
        continue
    if c.fb_id:
        active_crtc = cid
        break

if not active_crtc:
    sys.exit("No active DRM CRTC found")

cache = {}
out = sys.stdout.buffer
t_start = time.monotonic()
t_end = t_start + dur
frame_idx = 0

while True:
    now = time.monotonic()
    if now >= t_end:
        break
    c = Crtc(); c.crtc_id = active_crtc
    fcntl.ioctl(fd, GETCRTC, c)
    fb_id = c.fb_id
    if fb_id not in cache:
        fb = FbCmd(); fb.fb_id = fb_id
        fcntl.ioctl(fd, GETFB, fb)
        m = MapDumb(); m.handle = fb.handle
        fcntl.ioctl(fd, MAPDUMB, m)
        sz = fb.pitch * fb.height
        cache[fb_id] = mmap.mmap(fd, sz, mmap.MAP_SHARED, mmap.PROT_READ, offset=m.offset)
    out.write(cache[fb_id][:])
    out.flush()
    frame_idx += 1
    next_t = t_start + frame_idx * period
    sleep_s = next_t - time.monotonic()
    if sleep_s > 0:
        time.sleep(sleep_s)

for buf in cache.values():
    buf.close()
os.close(fd)
PYEOF

echo "Saved video: $OUT ($(du -h "$OUT" | cut -f1))"
