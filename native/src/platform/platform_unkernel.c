#define _POSIX_C_SOURCE 200809L
#include "core/platform_api.h"
#include "core/ui_input_audio_api.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <math.h>
#include <sound/asound.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

/* =========================================================================
 * Framebuffer (/dev/fb0)
 * ========================================================================= */

static int g_fb_fd = -1;
static uint8_t *g_fb_map = NULL;
static size_t g_fb_map_size = 0;
static struct fb_var_screeninfo g_fb_var;
static struct fb_fix_screeninfo g_fb_fix;
static uint32_t g_backbuf[CZ_SCREEN_W * CZ_SCREEN_H];

static struct termios g_tty_orig;
static bool g_tty_saved = false;

uint32_t *unkernel_fb_backbuffer(void) {
    return g_backbuf;
}

static void audio_pump(void);

bool platform_init(const char *title, int width, int height) {
    (void)title;
    (void)width;
    (void)height;

    memset(g_backbuf, 0, sizeof(g_backbuf));

    /* Put tty in non-canonical no-echo mode so console stays clean */
    if (isatty(STDIN_FILENO)) {
        if (tcgetattr(STDIN_FILENO, &g_tty_orig) == 0) {
            struct termios raw = g_tty_orig;
            raw.c_lflag &= (tcflag_t)~(ICANON | ECHO);
            raw.c_cc[VMIN] = 0;
            raw.c_cc[VTIME] = 0;
            if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) {
                g_tty_saved = true;
            }
        }
    }

    g_fb_fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (g_fb_fd < 0) {
        fprintf(stderr, "[Camada Zero] /dev/fb0 unavailable (%s), running headless\n", strerror(errno));
        return true;
    }

    if (ioctl(g_fb_fd, FBIOGET_VSCREENINFO, &g_fb_var) < 0 ||
        ioctl(g_fb_fd, FBIOGET_FSCREENINFO, &g_fb_fix) < 0) {
        fprintf(stderr, "[Camada Zero] FBIOGET_* failed (%s)\n", strerror(errno));
        close(g_fb_fd);
        g_fb_fd = -1;
        return true;
    }

    g_fb_map_size = g_fb_fix.smem_len;
    g_fb_map = (uint8_t *)mmap(NULL, g_fb_map_size, PROT_READ | PROT_WRITE, MAP_SHARED, g_fb_fd, 0);
    if (g_fb_map == MAP_FAILED) {
        fprintf(stderr, "[Camada Zero] fb0 mmap failed (%s)\n", strerror(errno));
        g_fb_map = NULL;
        close(g_fb_fd);
        g_fb_fd = -1;
        return true;
    }

    fprintf(stderr, "[Camada Zero] unkernel fb0: %ux%u %ubpp (stride %u)\n",
            g_fb_var.xres, g_fb_var.yres, g_fb_var.bits_per_pixel, g_fb_fix.line_length);
    return true;
}

void platform_shutdown(void) {
    if (g_fb_map && g_fb_map != MAP_FAILED) {
        memset(g_fb_map, 0, g_fb_map_size);
        munmap(g_fb_map, g_fb_map_size);
        g_fb_map = NULL;
    }
    if (g_fb_fd >= 0) {
        close(g_fb_fd);
        g_fb_fd = -1;
    }
    if (g_tty_saved) {
        tcsetattr(STDIN_FILENO, TCSANOW, &g_tty_orig);
        g_tty_saved = false;
    }
}

void platform_swap_buffers(void) {
    audio_pump();

    if (!g_fb_map) return;

    uint32_t fb_w = g_fb_var.xres;
    uint32_t fb_h = g_fb_var.yres;
    uint32_t stride = g_fb_fix.line_length;
    uint32_t bpp = g_fb_var.bits_per_pixel;

    if (bpp != 32) return;

    bool fast_xrgb = (fb_w == CZ_SCREEN_W && fb_h == CZ_SCREEN_H &&
                      g_fb_var.red.offset == 16 && g_fb_var.green.offset == 8 && g_fb_var.blue.offset == 0);

    if (fast_xrgb && stride == CZ_SCREEN_W * 4) {
        memcpy(g_fb_map, g_backbuf, sizeof(g_backbuf));
        return;
    }

    uint32_t r_off = g_fb_var.red.offset;
    uint32_t g_off = g_fb_var.green.offset;
    uint32_t b_off = g_fb_var.blue.offset;
    uint32_t a_off = g_fb_var.transp.length ? g_fb_var.transp.offset : 24;

    for (uint32_t y = 0; y < fb_h; y++) {
        uint32_t sy = (y * CZ_SCREEN_H) / fb_h;
        const uint32_t *src = &g_backbuf[sy * CZ_SCREEN_W];
        uint32_t *dst = (uint32_t *)(g_fb_map + y * stride);
        if (fast_xrgb) {
            memcpy(dst, src, CZ_SCREEN_W * 4);
        } else {
            for (uint32_t x = 0; x < fb_w; x++) {
                uint32_t sx = (x * CZ_SCREEN_W) / fb_w;
                uint32_t c = src[sx];
                uint32_t r = (c >> 16) & 0xFF;
                uint32_t g = (c >> 8) & 0xFF;
                uint32_t b = c & 0xFF;
                dst[x] = (0xFFu << a_off) | (r << r_off) | (g << g_off) | (b << b_off);
            }
        }
    }
}

double platform_time_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

void platform_sleep_ms(uint32_t ms) {
    if (ms == 0) return;
    struct timespec req;
    req.tv_sec = (time_t)(ms / 1000u);
    req.tv_nsec = (long)((ms % 1000u) * 1000000L);
    while (nanosleep(&req, &req) == -1 && errno == EINTR) {}
}

/* =========================================================================
 * Evdev Input (/dev/input/event*)
 * ========================================================================= */

#define MAX_EVDEV_FDS 8

static int g_ev_fds[MAX_EVDEV_FDS];
static int g_ev_count = 0;
static bool g_key_down[KEY_MAX];
static float g_mouse_rx = 0.0f;
static float g_mouse_ry = 0.0f;
static int g_abs_last_x = -1;
static int g_abs_last_y = -1;
static int g_wheel_dir = 0;

static void log_ev_str(InputState *in, const char *msg) {
    if (!in) return;
    if (in->last_event_count < 8) {
        snprintf(in->last_events[in->last_event_count++], 48, "%s", msg);
    } else {
        for (int i = 0; i < 7; i++) {
            memcpy(in->last_events[i], in->last_events[i + 1], 48);
        }
        snprintf(in->last_events[7], 48, "%s", msg);
    }
}

void input_init(InputState *in) {
    memset(in, 0, sizeof(*in));
    memset(g_key_down, 0, sizeof(g_key_down));
    g_ev_count = 0;
    g_mouse_rx = 0.0f;
    g_mouse_ry = 0.0f;
    g_abs_last_x = -1;
    g_abs_last_y = -1;
    g_wheel_dir = 0;

    for (int i = 0; i < MAX_EVDEV_FDS; i++) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            g_ev_fds[g_ev_count++] = fd;
        }
    }

    snprintf(in->controller_name, sizeof(in->controller_name), "unkernel evdev (%d dev)", g_ev_count);
    snprintf(in->controller_guid, sizeof(in->controller_guid), "evdev-keyboard-mouse");
    in->using_gamepad = false;
}

void input_shutdown(void) {
    for (int i = 0; i < g_ev_count; i++) {
        if (g_ev_fds[i] >= 0) close(g_ev_fds[i]);
    }
    g_ev_count = 0;
}

void input_poll(InputState *in, bool *out_quit) {
    if (out_quit) *out_quit = false;

    bool prev_down[ACT_COUNT];
    memcpy(prev_down, in->down, sizeof(prev_down));

    g_mouse_rx = 0.0f;
    g_mouse_ry = 0.0f;
    g_wheel_dir = 0;

    /* Drain stdin so tty buffer never fills */
    if (g_tty_saved) {
        char drain[64];
        while (read(STDIN_FILENO, drain, sizeof(drain)) > 0) {}
    }

    for (int i = 0; i < g_ev_count; i++) {
        struct input_event ev;
        while (read(g_ev_fds[i], &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
            if (ev.type == EV_KEY && ev.code < KEY_MAX) {
                g_key_down[ev.code] = (ev.value != 0);
                if (ev.value == 1) {
                    char buf[48];
                    snprintf(buf, sizeof(buf), "KEY %u", (unsigned)ev.code);
                    log_ev_str(in, buf);
                }
            } else if (ev.type == EV_REL) {
                if (ev.code == REL_X) g_mouse_rx += (float)ev.value * 0.12f;
                else if (ev.code == REL_Y) g_mouse_ry += (float)ev.value * 0.12f;
                else if (ev.code == REL_WHEEL) g_wheel_dir += (ev.value > 0 ? -1 : 1);
            } else if (ev.type == EV_ABS) {
                if (ev.code == ABS_X) {
                    if (g_abs_last_x >= 0) g_mouse_rx += (float)(ev.value - g_abs_last_x) * 0.02f;
                    g_abs_last_x = ev.value;
                } else if (ev.code == ABS_Y) {
                    if (g_abs_last_y >= 0) g_mouse_ry += (float)(ev.value - g_abs_last_y) * 0.02f;
                    g_abs_last_y = ev.value;
                }
            }
        }
    }

    in->down[ACT_A]      = g_key_down[KEY_SPACE] || g_key_down[KEY_ENTER];
    in->down[ACT_B]      = g_key_down[KEY_LEFTSHIFT] || g_key_down[KEY_RIGHTSHIFT] || g_key_down[KEY_BACKSPACE];
    in->down[ACT_X]      = g_key_down[KEY_Q] || (g_wheel_dir < 0);
    in->down[ACT_Y]      = g_key_down[KEY_E] || (g_wheel_dir > 0);
    in->down[ACT_L1]     = g_key_down[KEY_C] || g_key_down[KEY_R] || g_key_down[BTN_RIGHT];
    in->down[ACT_R1]     = g_key_down[KEY_X] || g_key_down[KEY_F] || g_key_down[BTN_LEFT];
    in->down[ACT_L2]     = g_key_down[KEY_LEFTCTRL] || g_key_down[KEY_RIGHTCTRL];
    in->down[ACT_R2]     = g_key_down[KEY_V];
    in->down[ACT_UP]     = g_key_down[KEY_UP];
    in->down[ACT_DOWN]   = g_key_down[KEY_DOWN];
    in->down[ACT_LEFT]   = g_key_down[KEY_LEFT];
    in->down[ACT_RIGHT]  = g_key_down[KEY_RIGHT];
    in->down[ACT_SELECT] = g_key_down[KEY_TAB];
    in->down[ACT_START]  = g_key_down[KEY_ESC];
    in->down[ACT_L3]     = g_key_down[KEY_H];
    in->down[ACT_R3]     = false;

    for (int i = 0; i < ACT_COUNT; i++) {
        in->pressed[i]  = in->down[i] && !prev_down[i];
        in->released[i] = !in->down[i] && prev_down[i];
    }

    float lx = 0.0f, ly = 0.0f;
    if (g_key_down[KEY_A]) lx -= 1.0f;
    if (g_key_down[KEY_D]) lx += 1.0f;
    if (g_key_down[KEY_W]) ly -= 1.0f;
    if (g_key_down[KEY_S]) ly += 1.0f;

    float rx = g_mouse_rx, ry = g_mouse_ry;
    if (g_key_down[KEY_J]) rx -= 1.0f;
    if (g_key_down[KEY_L]) rx += 1.0f;
    if (g_key_down[KEY_I]) ry -= 1.0f;
    if (g_key_down[KEY_K]) ry += 1.0f;

    in->lx = cz_clampf(lx, -1.0f, 1.0f);
    in->ly = cz_clampf(ly, -1.0f, 1.0f);
    in->rx = cz_clampf(rx, -4.0f, 4.0f);
    in->ry = cz_clampf(ry, -4.0f, 4.0f);
}

/* =========================================================================
 * ALSA Raw PCM Audio (/dev/snd/pcmC0D0p)
 * ========================================================================= */

#define AUDIO_SAMPLE_RATE 22050
#define SND_PERIOD 512
#define SND_PERIODS 4
#define MAX_VOICES 16

typedef struct {
    bool active;
    SfxId sfx;
    float elapsed;
    float duration;
    float volume;
    float phase;
    float phase2;
    float lp_state;
    uint32_t rng;
} Voice;

static int g_snd_fd = -1;
static uint32_t g_snd_buffer = SND_PERIOD * SND_PERIODS;
static Voice g_voices[MAX_VOICES];
static float g_master_vol = 0.8f;

static struct snd_mask *hw_mask(struct snd_pcm_hw_params *p, int var) {
    return &p->masks[var - SNDRV_PCM_HW_PARAM_FIRST_MASK];
}

static struct snd_interval *hw_iv(struct snd_pcm_hw_params *p, int var) {
    return &p->intervals[var - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
}

static void hw_set(struct snd_pcm_hw_params *p, int var, unsigned int val) {
    if (var <= SNDRV_PCM_HW_PARAM_LAST_MASK) {
        struct snd_mask *m = hw_mask(p, var);
        memset(m, 0, sizeof(*m));
        m->bits[val / 32] = 1u << (val % 32);
    } else {
        struct snd_interval *iv = hw_iv(p, var);
        iv->min = val;
        iv->max = val;
        iv->openmin = 0;
        iv->openmax = 0;
        iv->integer = 1;
        iv->empty = 0;
    }
}

void audio_init(void) {
    memset(g_voices, 0, sizeof(g_voices));
    int fd = open("/dev/snd/pcmC0D0p", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        g_snd_fd = -1;
        return;
    }

    int pver = SNDRV_PCM_VERSION;
    ioctl(fd, SNDRV_PCM_IOCTL_USER_PVERSION, &pver);

    struct snd_pcm_hw_params hw;
    memset(&hw, 0, sizeof(hw));
    for (int i = 0; i <= SNDRV_PCM_HW_PARAM_LAST_MASK - SNDRV_PCM_HW_PARAM_FIRST_MASK; i++) {
        memset(hw.masks[i].bits, 0xff, sizeof(hw.masks[i].bits));
    }
    for (int i = 0; i <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; i++) {
        hw.intervals[i].min = 0;
        hw.intervals[i].max = ~0u;
    }
    hw.rmask = ~0u;

    hw_set(&hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_RATE, AUDIO_SAMPLE_RATE);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, SND_PERIOD);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_PERIODS, SND_PERIODS);

    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) {
        close(fd);
        return;
    }
    g_snd_buffer = hw_iv(&hw, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->min;

    struct snd_pcm_sw_params sw;
    memset(&sw, 0, sizeof(sw));
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
    sw.period_step = 1;
    sw.avail_min = SND_PERIOD;
    sw.start_threshold = SND_PERIOD;
    sw.stop_threshold = g_snd_buffer;
    sw.silence_size = 0;
    sw.boundary = g_snd_buffer;
    if (ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw) < 0 ||
        ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
        close(fd);
        return;
    }

    g_snd_fd = fd;
}

void audio_shutdown(void) {
    if (g_snd_fd >= 0) {
        ioctl(g_snd_fd, SNDRV_PCM_IOCTL_DROP);
        close(g_snd_fd);
        g_snd_fd = -1;
    }
}

void audio_set_master_volume(float vol) {
    g_master_vol = cz_clampf(vol, 0.0f, 1.0f);
}

static float fast_randf(uint32_t *state) {
    *state = (*state * 1664525u + 1013904223u);
    return ((float)((*state >> 8) & 0xFFFF) / 32767.5f) - 1.0f;
}

static float sfx_duration(SfxId sfx) {
    switch (sfx) {
        case SFX_BREAK:        return 0.16f;
        case SFX_PLACE:        return 0.10f;
        case SFX_STEP:         return 0.08f;
        case SFX_HURT:         return 0.22f;
        case SFX_EAT:          return 0.28f;
        case SFX_BOW:          return 0.24f;
        case SFX_EXPLODE:      return 0.75f;
        case SFX_CREEPER_HISS: return 0.90f;
        case SFX_PICKUP:       return 0.14f;
        case SFX_UI_MOVE:      return 0.04f;
        case SFX_UI_CONFIRM:   return 0.14f;
        case SFX_LEVEL_UP:     return 0.45f;
        case SFX_SPLASH:       return 0.35f;
        default:               return 0.10f;
    }
}

static float synth_voice(Voice *v, float dt) {
    float u = v->elapsed / v->duration;
    if (u >= 1.0f) return 0.0f;

    float env = 1.0f - u;
    float noise = fast_randf(&v->rng);
    float sample = 0.0f;

    switch (v->sfx) {
        case SFX_BREAK:
        case SFX_PLACE: {
            float freq = (v->sfx == SFX_BREAK ? 140.0f : 190.0f) - 85.0f * u;
            v->phase += freq * dt;
            float thud = sinf(v->phase * 2.0f * (float)M_PI);
            v->lp_state = v->lp_state * 0.68f + noise * 0.32f;
            sample = (v->lp_state * 0.55f + thud * 0.45f) * (env * env);
            break;
        }
        case SFX_STEP: {
            v->lp_state = v->lp_state * 0.75f + noise * 0.25f;
            sample = v->lp_state * sinf(u * (float)M_PI) * 0.45f;
            break;
        }
        case SFX_HURT: {
            float freq = 220.0f * (1.0f - 0.55f * u);
            v->phase += freq * dt;
            sample = (sinf(v->phase * 2.0f * (float)M_PI) * 0.65f + noise * 0.25f) * env;
            break;
        }
        case SFX_EAT: {
            float burst = fmodf(u * 3.0f, 1.0f);
            float benv = (burst < 0.6f) ? (1.0f - burst / 0.6f) : 0.0f;
            v->lp_state = v->lp_state * 0.5f + noise * 0.5f;
            sample = v->lp_state * benv * 0.7f;
            break;
        }
        case SFX_BOW: {
            float freq = 320.0f - 140.0f * u;
            v->phase += freq * dt;
            sample = sinf(v->phase * 2.0f * (float)M_PI) * 0.55f * (env * env);
            break;
        }
        case SFX_EXPLODE: {
            float freq = 75.0f * (1.0f - 0.6f * u);
            v->phase += freq * dt;
            v->lp_state = v->lp_state * 0.88f + noise * 0.12f;
            sample = (v->lp_state * 1.4f + sinf(v->phase * 2.0f * (float)M_PI) * 0.6f) * powf(env, 1.4f);
            break;
        }
        case SFX_CREEPER_HISS: {
            float hp = noise - v->lp_state;
            v->lp_state = v->lp_state * 0.6f + noise * 0.4f;
            sample = hp * (0.25f + 0.75f * u) * 0.7f;
            break;
        }
        case SFX_PICKUP:
        case SFX_UI_CONFIRM: {
            float freq = (u < 0.5f) ? 660.0f : 990.0f;
            v->phase += freq * dt;
            sample = sinf(v->phase * 2.0f * (float)M_PI) * 0.35f * env;
            break;
        }
        case SFX_UI_MOVE: {
            v->phase += 520.0f * dt;
            sample = sinf(v->phase * 2.0f * (float)M_PI) * 0.25f * env;
            break;
        }
        case SFX_LEVEL_UP: {
            float freq = 523.25f + 261.6f * floorf(u * 4.0f) * 0.25f;
            v->phase += freq * dt;
            sample = sinf(v->phase * 2.0f * (float)M_PI) * 0.4f * env;
            break;
        }
        case SFX_SPLASH: {
            v->lp_state = v->lp_state * 0.72f + noise * 0.28f;
            sample = v->lp_state * env * 0.6f;
            break;
        }
        default:
            break;
    }

    v->elapsed += dt;
    return sample * v->volume;
}

void audio_play(SfxId sfx, float volume) {
    if (g_snd_fd < 0 || sfx >= SFX_COUNT) return;
    for (int i = 0; i < MAX_VOICES; i++) {
        if (!g_voices[i].active) {
            Voice *v = &g_voices[i];
            memset(v, 0, sizeof(*v));
            v->active = true;
            v->sfx = sfx;
            v->elapsed = 0.0f;
            v->duration = sfx_duration(sfx);
            v->volume = cz_clampf(volume, 0.0f, 1.5f);
            v->rng = 0x12345678u + (uint32_t)(i * 7919u + (uint32_t)sfx * 104729u);
            return;
        }
    }
}

static void audio_pump(void) {
    if (g_snd_fd < 0) return;

    struct snd_pcm_status st;
    memset(&st, 0, sizeof(st));
    if (ioctl(g_snd_fd, SNDRV_PCM_IOCTL_STATUS, &st) < 0) return;
    if (st.state == SNDRV_PCM_STATE_XRUN || st.state == SNDRV_PCM_STATE_SETUP) {
        if (ioctl(g_snd_fd, SNDRV_PCM_IOCTL_PREPARE) < 0) return;
    }

    /* Mix ~1 frame (384 stereo frames at 22050 Hz / ~60 Hz) */
    enum { PUMP_FRAMES = 384 };
    int16_t pcm[PUMP_FRAMES * 2];
    const float dt = 1.0f / (float)AUDIO_SAMPLE_RATE;

    for (int i = 0; i < PUMP_FRAMES; i++) {
        float mix = 0.0f;
        for (int v = 0; v < MAX_VOICES; v++) {
            if (!g_voices[v].active) continue;
            mix += synth_voice(&g_voices[v], dt);
            if (g_voices[v].elapsed >= g_voices[v].duration) {
                g_voices[v].active = false;
            }
        }
        mix = cz_clampf(mix * g_master_vol, -1.0f, 1.0f);
        int16_t s = (int16_t)(mix * 32767.0f);
        pcm[i * 2] = s;
        pcm[i * 2 + 1] = s;
    }

    struct snd_xferi xfer;
    memset(&xfer, 0, sizeof(xfer));
    xfer.buf = pcm;
    xfer.frames = PUMP_FRAMES;
    if (ioctl(g_snd_fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &xfer) < 0 && errno == EPIPE) {
        ioctl(g_snd_fd, SNDRV_PCM_IOCTL_PREPARE);
    }
}
