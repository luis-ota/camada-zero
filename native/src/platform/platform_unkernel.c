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
#ifdef CZ_INPUT_TEST
void test_input_fd(int fd) {
    g_ev_count = 1;
    g_ev_fds[0] = fd;
}
#endif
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

static void sync_keys(InputState *in);

void input_poll(InputState *in, bool *out_quit) {
    if (out_quit) *out_quit = false;

    memset(in->pressed, 0, sizeof(in->pressed));
    memset(in->released, 0, sizeof(in->released));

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
                sync_keys(in);
                if (ev.value == 1) {
                    char buf[48];
                    snprintf(buf, sizeof(buf), "KEY %u", (unsigned)ev.code);
                    log_ev_str(in, buf);
                }
            } else if (ev.type == EV_REL) {
                if (ev.code == REL_X) g_mouse_rx += (float)ev.value * 0.22f;
                else if (ev.code == REL_Y) g_mouse_ry += (float)ev.value * 0.22f;
                else if (ev.code == REL_WHEEL && ev.value) g_wheel_dir += (ev.value > 0 ? -1 : 1);
            } else if (ev.type == EV_ABS) {
                if (ev.code == ABS_X) {
                    if (g_abs_last_x >= 0) g_mouse_rx += (float)(ev.value - g_abs_last_x) * 0.04f;
                    g_abs_last_x = ev.value;
                } else if (ev.code == ABS_Y) {
                    if (g_abs_last_y >= 0) g_mouse_ry += (float)(ev.value - g_abs_last_y) * 0.04f;
                    g_abs_last_y = ev.value;
                }
            }
        }
    }

    sync_keys(in);
    if (g_wheel_dir) in->pressed[g_wheel_dir < 0 ? ACT_LEFT : ACT_RIGHT] = true;
    in->lx = (float)g_key_down[KEY_D] - g_key_down[KEY_A];
    in->ly = (float)g_key_down[KEY_S] - g_key_down[KEY_W];
    in->rx = cz_clampf(g_mouse_rx + g_key_down[KEY_L] - g_key_down[KEY_J], -8.f, 8.f);
    in->ry = cz_clampf(g_mouse_ry + g_key_down[KEY_K] - g_key_down[KEY_I], -8.f, 8.f);
}

/* Capture both edges even when a tap fits between two frames. */
static void sync_keys(InputState *in) {
    bool prev_down[ACT_COUNT];
    memcpy(prev_down, in->down, sizeof(prev_down));
    in->down[ACT_A]      = g_key_down[KEY_SPACE] || g_key_down[KEY_ENTER];
    in->down[ACT_B]      = g_key_down[KEY_LEFTSHIFT] || g_key_down[KEY_RIGHTSHIFT] || g_key_down[KEY_BACKSPACE];
    in->down[ACT_X]      = g_key_down[KEY_TAB];
    in->down[ACT_Y]      = g_key_down[KEY_Y];
    in->down[ACT_L1]     = g_key_down[KEY_C] || g_key_down[KEY_R] || g_key_down[KEY_V] || g_key_down[BTN_RIGHT];
    in->down[ACT_R1]     = g_key_down[KEY_X] || g_key_down[KEY_F] || g_key_down[BTN_LEFT];
    in->down[ACT_L2]     = g_key_down[KEY_LEFTCTRL] || g_key_down[KEY_RIGHTCTRL];
    in->down[ACT_R2]     = g_key_down[KEY_Z];
    in->down[ACT_UP]     = g_key_down[KEY_UP];
    in->down[ACT_DOWN]   = g_key_down[KEY_DOWN];
    in->down[ACT_LEFT]   = g_key_down[KEY_LEFT] || g_key_down[KEY_Q] || g_key_down[KEY_LEFTBRACE] || g_wheel_dir < 0;
    in->down[ACT_RIGHT]  = g_key_down[KEY_RIGHT] || g_key_down[KEY_E] || g_key_down[KEY_RIGHTBRACE] || g_wheel_dir > 0;
    in->down[ACT_SELECT] = g_key_down[KEY_F3];
    in->down[ACT_START]  = g_key_down[KEY_ESC];
    in->down[ACT_L3]     = g_key_down[KEY_F5];
    in->down[ACT_R3]     = g_key_down[KEY_F6];

    for (int i = 0; i < ACT_COUNT; i++) {
        in->pressed[i]  |= in->down[i] && !prev_down[i];
        in->released[i] |= !in->down[i] && prev_down[i];
    }

}

/* =========================================================================
 * ALSA Raw PCM Audio (/dev/snd/pcmC0D0p) — Synced with ui_io/audio.c
 * ========================================================================= */

#define AUDIO_SAMPLE_RATE 22050
#define SND_PERIOD 512
#define SND_PERIODS 4
#define MAX_SFX_VOICES    16
#define MAX_PIANO_VOICES  8
#define MAX_PAD_VOICES    3
#define SIN_LUT_SIZE      1024
#define SIN_LUT_MASK      (SIN_LUT_SIZE - 1)
#define REVERB_BUF_LEN    2048

typedef struct {
    bool active;
    SfxId sfx;
    float elapsed;
    float duration;
    float volume;
    float pitch_mul;
    float phase;
    float phase2;
    float lp1;
    float lp2;
    uint32_t rng;
} SfxVoice;

typedef struct {
    bool active;
    float freq;
    float phase;
    float amp;
    float env;
    float attack;
    float decay_rate;
    float bright;
} PianoVoice;

typedef struct {
    float freq;
    float target_freq;
    float phase;
    float env;
    float target_env;
} PadVoice;

typedef struct {
    PianoVoice piano[MAX_PIANO_VOICES];
    PadVoice pad[MAX_PAD_VOICES];
    float step_timer;
    float phrase_rest;
    int chord_idx;
    int beat_in_chord;
    int phrase_notes_left;
    int last_melody_idx;
    uint32_t rng;
    int16_t reverb_buf[REVERB_BUF_LEN];
    int reverb_pos;
    float reverb_lp;
} AmbientMusic;

static int g_snd_fd = -1;
static uint32_t g_snd_buffer = SND_PERIOD * SND_PERIODS;
static SfxVoice g_voices[MAX_SFX_VOICES];
static AmbientMusic g_music;
static float g_sin_lut[SIN_LUT_SIZE];
static float g_master_vol = 0.8f;
static float g_dc_prev_in = 0.0f;
static float g_dc_prev_out = 0.0f;
static uint32_t g_trigger_rng = 0xA341316Cu;

static inline uint32_t xorshift32(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x ? x : 0x6D2B79F5u;
    return *s;
}

static inline float rand_signed(uint32_t *s) {
    return ((float)(xorshift32(s) & 0xFFFFu) / 32767.5f) - 1.0f;
}

static inline float rand_unit(uint32_t *s) {
    return (float)(xorshift32(s) & 0xFFFFu) / 65535.0f;
}

static inline float fast_sin(float phase_turns) {
    float p = phase_turns - floorf(phase_turns);
    float idx_f = p * (float)SIN_LUT_SIZE;
    int idx = (int)idx_f;
    float frac = idx_f - (float)idx;
    float a = g_sin_lut[idx & SIN_LUT_MASK];
    float b = g_sin_lut[(idx + 1) & SIN_LUT_MASK];
    return a + (b - a) * frac;
}

static inline float soft_clip(float x) {
    float y = x * 1.15f;
    return y / (1.0f + fabsf(y));
}

static float midi_to_hz(int midi) {
    return 440.0f * powf(2.0f, ((float)midi - 69.0f) / 12.0f);
}

static const int g_chords[8][4] = {
    { 48, 55, 59, 64 }, { 45, 52, 59, 60 }, { 41, 48, 52, 57 }, { 43, 50, 52, 59 },
    { 40, 47, 50, 55 }, { 45, 52, 55, 60 }, { 50, 57, 60, 64 }, { 43, 50, 55, 59 }
};

static const int g_melody_scale[10] = { 60, 62, 64, 67, 69, 71, 72, 74, 76, 79 };

static void music_trigger_piano(int midi_note, float amp, float decay_sec) {
    int slot = -1;
    float quietest = 999.0f;
    for (int i = 0; i < MAX_PIANO_VOICES; i++) {
        if (!g_music.piano[i].active) { slot = i; break; }
        float cur = g_music.piano[i].env * g_music.piano[i].amp;
        if (cur < quietest) { quietest = cur; slot = i; }
    }
    if (slot < 0) return;

    PianoVoice *pv = &g_music.piano[slot];
    pv->active = true;
    pv->freq = midi_to_hz(midi_note) * (1.0f + rand_signed(&g_music.rng) * 0.0015f);
    pv->phase = 0.0f;
    pv->amp = amp;
    pv->env = 0.0f;
    pv->attack = 0.0f;
    pv->decay_rate = expf(-1.0f / (decay_sec * (float)AUDIO_SAMPLE_RATE));
    pv->bright = 1.0f;
}

static void music_init(void) {
    memset(&g_music, 0, sizeof(g_music));
    g_music.rng = 0x418C027Eu;
    g_music.step_timer = 1.2f;
    g_music.phrase_notes_left = 4;
    g_music.last_melody_idx = 4;
    g_music.pad[0].freq = g_music.pad[0].target_freq = midi_to_hz(48);
    g_music.pad[1].freq = g_music.pad[1].target_freq = midi_to_hz(55);
    g_music.pad[2].freq = g_music.pad[2].target_freq = midi_to_hz(64);
    g_music.pad[0].target_env = 0.07f;
    g_music.pad[1].target_env = 0.05f;
    g_music.pad[2].target_env = 0.04f;
}

static void music_step_sequencer(void) {
    const int *ch = g_chords[g_music.chord_idx];
    if (g_music.phrase_rest > 0.0f) {
        g_music.pad[0].target_env = 0.025f;
        g_music.pad[1].target_env = 0.020f;
        g_music.pad[2].target_env = 0.012f;
        g_music.step_timer = g_music.phrase_rest;
        g_music.phrase_rest = 0.0f;
        g_music.phrase_notes_left = 3 + (int)(xorshift32(&g_music.rng) % 4u);
        return;
    }

    if (g_music.beat_in_chord == 0) {
        music_trigger_piano(ch[0], 0.24f, 4.2f);
        music_trigger_piano(ch[1], 0.18f, 3.6f);
        if ((xorshift32(&g_music.rng) & 3u) != 0u) music_trigger_piano(ch[2], 0.16f, 3.4f);
        g_music.pad[0].target_freq = midi_to_hz(ch[0]);
        g_music.pad[1].target_freq = midi_to_hz(ch[1]);
        g_music.pad[2].target_freq = midi_to_hz(ch[3]);
        g_music.pad[0].target_env = 0.068f;
        g_music.pad[1].target_env = 0.048f;
        g_music.pad[2].target_env = 0.036f;
        g_music.step_timer = 0.85f + rand_unit(&g_music.rng) * 0.25f;
    } else if (g_music.beat_in_chord == 1) {
        music_trigger_piano(ch[3], 0.17f, 3.2f);
        g_music.step_timer = 0.90f + rand_unit(&g_music.rng) * 0.30f;
    } else {
        if (g_music.phrase_notes_left > 0 && (xorshift32(&g_music.rng) % 10u) < 7u) {
            int delta = (int)(xorshift32(&g_music.rng) % 5u) - 2;
            int idx = cz_clampi(g_music.last_melody_idx + delta, 0, 9);
            g_music.last_melody_idx = idx;
            music_trigger_piano(g_melody_scale[idx], 0.15f + rand_unit(&g_music.rng) * 0.08f, 3.0f);
            g_music.phrase_notes_left--;
        }
        g_music.step_timer = 0.95f + rand_unit(&g_music.rng) * 0.35f;
    }

    g_music.beat_in_chord++;
    if (g_music.beat_in_chord >= 4) {
        g_music.beat_in_chord = 0;
        g_music.chord_idx = (g_music.chord_idx + 1) & 7;
        if (g_music.chord_idx == 0 || g_music.chord_idx == 4) {
            g_music.phrase_rest = 3.2f + rand_unit(&g_music.rng) * 2.4f;
        }
    }
}

static float music_next_sample(float dt) {
    g_music.step_timer -= dt;
    if (g_music.step_timer <= 0.0f) music_step_sequencer();

    float dry = 0.0f;
    for (int i = 0; i < MAX_PIANO_VOICES; i++) {
        PianoVoice *pv = &g_music.piano[i];
        if (!pv->active) continue;
        if (pv->attack < 1.0f) {
            pv->attack += dt * 72.0f;
            if (pv->attack > 1.0f) pv->attack = 1.0f;
            pv->env = pv->attack;
        } else {
            pv->env *= pv->decay_rate;
            if (pv->env < 0.0008f) { pv->active = false; continue; }
        }
        pv->bright *= 0.99975f;
        pv->phase += pv->freq * dt;
        if (pv->phase >= 1.0f) pv->phase -= 1.0f;
        float s1 = fast_sin(pv->phase);
        float s2 = fast_sin(pv->phase * 2.0f);
        float s3 = fast_sin(pv->phase * 3.0f);
        dry += (s1 + (0.20f * pv->bright) * s2 + (0.055f * pv->bright * pv->bright) * s3) * pv->env * pv->amp;
    }

    for (int i = 0; i < MAX_PAD_VOICES; i++) {
        PadVoice *pd = &g_music.pad[i];
        pd->freq += (pd->target_freq - pd->freq) * 0.0004f;
        pd->env += (pd->target_env - pd->env) * 0.00025f;
        pd->phase += pd->freq * dt;
        if (pd->phase >= 1.0f) pd->phase -= 1.0f;
        dry += (fast_sin(pd->phase) + 0.14f * fast_sin(pd->phase * 2.0f)) * pd->env;
    }

    int pos = g_music.reverb_pos;
    int t1 = (pos - 997) & (REVERB_BUF_LEN - 1);
    int t2 = (pos - 1789) & (REVERB_BUF_LEN - 1);
    float echo = ((float)g_music.reverb_buf[t1] * 0.62f + (float)g_music.reverb_buf[t2] * 0.38f) / 32767.0f;
    g_music.reverb_lp += 0.28f * (echo - g_music.reverb_lp);
    float fb = cz_clampf(dry + g_music.reverb_lp * 0.44f, -1.0f, 1.0f);
    g_music.reverb_buf[pos] = (int16_t)(fb * 32767.0f);
    g_music.reverb_pos = (pos + 1) & (REVERB_BUF_LEN - 1);

    return (dry * 0.72f + g_music.reverb_lp * 0.48f) * 0.22f;
}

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
        iv->min = val; iv->max = val; iv->openmin = 0; iv->openmax = 0; iv->integer = 1; iv->empty = 0;
    }
}

void audio_init(void) {
    memset(g_voices, 0, sizeof(g_voices));
    g_dc_prev_in = 0.0f;
    g_dc_prev_out = 0.0f;
    for (int i = 0; i < SIN_LUT_SIZE; i++) {
        g_sin_lut[i] = sinf((float)i * (2.0f * (float)M_PI / (float)SIN_LUT_SIZE));
    }
    music_init();

    int fd = open("/dev/snd/pcmC0D0p", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { g_snd_fd = -1; return; }

    int pver = SNDRV_PCM_VERSION;
    ioctl(fd, SNDRV_PCM_IOCTL_USER_PVERSION, &pver);

    struct snd_pcm_hw_params hw;
    memset(&hw, 0, sizeof(hw));
    for (int i = 0; i <= SNDRV_PCM_HW_PARAM_LAST_MASK - SNDRV_PCM_HW_PARAM_FIRST_MASK; i++)
        memset(hw.masks[i].bits, 0xff, sizeof(hw.masks[i].bits));
    for (int i = 0; i <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; i++) {
        hw.intervals[i].min = 0; hw.intervals[i].max = ~0u;
    }
    hw.rmask = ~0u;

    hw_set(&hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_RATE, AUDIO_SAMPLE_RATE);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, SND_PERIOD);
    hw_set(&hw, SNDRV_PCM_HW_PARAM_PERIODS, SND_PERIODS);

    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) { close(fd); return; }
    g_snd_buffer = hw_iv(&hw, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->min;

    struct snd_pcm_sw_params sw;
    memset(&sw, 0, sizeof(sw));
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
    sw.period_step = 1;
    sw.avail_min = SND_PERIOD;
    sw.start_threshold = SND_PERIOD;
    sw.stop_threshold = g_snd_buffer;
    sw.boundary = g_snd_buffer;
    if (ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw) < 0 || ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
        close(fd); return;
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

void audio_set_master_volume(float vol) { g_master_vol = cz_clampf(vol, 0.0f, 1.0f); }

static float sfx_duration(SfxId sfx) {
    switch (sfx) {
        case SFX_BREAK:        return 0.19f;
        case SFX_PLACE:        return 0.11f;
        case SFX_STEP:         return 0.09f;
        case SFX_HURT:         return 0.22f;
        case SFX_EAT:          return 0.34f;
        case SFX_BOW:          return 0.28f;
        case SFX_EXPLODE:      return 0.95f;
        case SFX_CREEPER_HISS: return 1.00f;
        case SFX_PICKUP:       return 0.18f;
        case SFX_UI_MOVE:      return 0.032f;
        case SFX_UI_CONFIRM:   return 0.18f;
        case SFX_LEVEL_UP:     return 0.58f;
        case SFX_SPLASH:       return 0.38f;
        default:               return 0.10f;
    }
}

static float synth_sfx_voice(SfxVoice *v, float dt) {
    float t = v->elapsed, u = t / v->duration;
    if (u >= 1.0f) return 0.0f;
    float atk = (t < 0.0025f) ? (t / 0.0025f) : 1.0f;
    float env = 1.0f - u, noise = rand_signed(&v->rng), pm = v->pitch_mul, sample = 0.0f;

    switch (v->sfx) {
        case SFX_STEP: {
            v->phase += (98.0f - 44.0f * u) * pm * dt;
            float thud = fast_sin(v->phase) * expf(-u * 5.0f);
            v->lp1 += 0.22f * (noise - v->lp1); v->lp2 += 0.07f * (noise - v->lp2);
            sample = (thud * 0.36f + (v->lp1 - v->lp2) * fast_sin(u * 0.5f) * env * 0.52f) * atk;
            break;
        }
        case SFX_BREAK: {
            v->phase += (175.0f - 85.0f * u) * pm * dt;
            float knock = fast_sin(v->phase) * expf(-u * 6.5f);
            float burst = (u < 0.45f) ? (1.0f - u / 0.45f) : (0.75f * (1.0f - (u - 0.45f) / 0.55f));
            v->lp1 += 0.45f * (noise - v->lp1); v->lp2 += 0.14f * (noise - v->lp2);
            sample = (knock * 0.48f + (v->lp1 - v->lp2) * burst * 0.85f) * atk;
            break;
        }
        case SFX_PLACE: {
            v->phase += (245.0f - 120.0f * u) * pm * dt; v->phase2 += (520.0f * pm) * dt;
            v->lp1 += 0.30f * (noise - v->lp1);
            sample = (fast_sin(v->phase) * expf(-u * 5.2f) * 0.62f + fast_sin(v->phase2) * expf(-u * 14.0f) * 0.24f + v->lp1 * 0.22f * expf(-u * 9.0f)) * atk;
            break;
        }
        case SFX_HURT: {
            v->phase += (195.0f - 125.0f * u) * pm * dt;
            v->lp1 += 0.50f * (noise - v->lp1);
            sample = (fast_sin(v->phase) * expf(-u * 3.8f) * 0.72f + v->lp1 * expf(-u * 10.0f) * 0.55f) * atk;
            break;
        }
        case SFX_EAT: {
            int bite = (int)(u * 3.0f);
            float bu = fmodf(u * 3.0f, 1.0f);
            float benv = (bu < 0.65f) ? expf(-bu * 5.0f) : 0.0f;
            v->lp1 += (0.42f + 0.08f * (float)bite) * (noise - v->lp1); v->lp2 += 0.12f * (noise - v->lp2);
            sample = (v->lp1 - v->lp2) * benv * 0.85f * atk;
            break;
        }
        case SFX_BOW: {
            v->phase += (270.0f - 90.0f * u) * pm * dt;
            float str = fast_sin(v->phase) + 0.32f * fast_sin(v->phase * 2.0f) + 0.12f * fast_sin(v->phase * 3.0f);
            v->lp1 += 0.48f * (noise - v->lp1); v->lp2 += 0.20f * (noise - v->lp2);
            float whoosh = (v->lp1 - v->lp2) * expf(-u * 4.0f) * (u < 0.5f ? (u * 2.0f) : 1.0f);
            sample = (str * expf(-u * 5.5f) * 0.52f + whoosh * 0.45f) * atk;
            break;
        }
        case SFX_EXPLODE: {
            v->phase += (72.0f - 50.0f * u) * pm * dt;
            v->lp1 += (0.18f - 0.12f * u) * (noise - v->lp1); v->lp2 += 0.06f * (noise - v->lp2);
            sample = (fast_sin(v->phase) * expf(-u * 3.2f) * 0.85f + v->lp1 * 1.10f * powf(env, 1.3f) + v->lp2 * 0.90f * env + noise * expf(-u * 22.0f) * 0.45f) * atk;
            break;
        }
        case SFX_CREEPER_HISS: {
            v->lp1 += (0.55f + 0.32f * u) * (noise - v->lp1); v->lp2 += (0.22f + 0.15f * u) * (noise - v->lp2);
            float rise = (0.28f + 0.72f * u) * (u > 0.92f ? ((1.0f - u) / 0.08f) : 1.0f);
            sample = (v->lp1 - v->lp2) * rise * 1.05f * atk;
            break;
        }
        case SFX_PICKUP: {
            v->phase += ((u < 0.42f) ? 1046.5f : 1568.0f) * pm * dt;
            sample = (fast_sin(v->phase) + 0.18f * fast_sin(v->phase * 2.0f)) * expf(-u * 4.5f) * 0.38f * atk;
            break;
        }
        case SFX_UI_MOVE: {
            v->phase += (620.0f - 220.0f * u) * pm * dt;
            sample = fast_sin(v->phase) * expf(-u * 7.5f) * 0.24f * atk;
            break;
        }
        case SFX_UI_CONFIRM: {
            v->phase += ((u < 0.42f) ? 783.99f : 1046.50f) * pm * dt;
            sample = (fast_sin(v->phase) + 0.20f * fast_sin(v->phase * 2.0f)) * expf(-u * 4.2f) * 0.36f * atk;
            break;
        }
        case SFX_LEVEL_UP: {
            static const float notes[4] = { 523.25f, 659.25f, 783.99f, 1046.50f };
            int idx = (int)(u * 4.0f); if (idx > 3) idx = 3;
            float nu = fmodf(u * 4.0f, 1.0f);
            v->phase += notes[idx] * dt;
            float bell = fast_sin(v->phase) + 0.25f * fast_sin(v->phase * 2.0f) + 0.08f * fast_sin(v->phase * 3.0f);
            sample = bell * expf(-nu * 2.8f) * (1.0f - 0.35f * u) * 0.46f * atk;
            break;
        }
        case SFX_SPLASH: {
            v->lp1 += (0.22f + 0.32f * env) * (noise - v->lp1); v->lp2 += 0.08f * (noise - v->lp2);
            float water = (v->lp1 - v->lp2) * expf(-u * 2.6f);
            v->phase += (320.0f + 460.0f * fmodf(u * 3.0f, 1.0f)) * pm * dt;
            float bub = fast_sin(v->phase) * expf(-fmodf(u * 3.0f, 1.0f) * 6.0f) * env;
            sample = (water * 0.85f + bub * 0.24f) * atk;
            break;
        }
        default: break;
    }
    return sample * v->volume;
}

void audio_play(SfxId sfx, float volume) {
    if (g_snd_fd < 0 || sfx < 0 || sfx >= SFX_COUNT || g_master_vol <= 0.001f) return;
    int slot = -1;
    float oldest = -1.0f;
    for (int i = 0; i < MAX_SFX_VOICES; i++) {
        if (!g_voices[i].active) { slot = i; break; }
        if (g_voices[i].elapsed > oldest) { oldest = g_voices[i].elapsed; slot = i; }
    }
    if (slot >= 0) {
        SfxVoice *v = &g_voices[slot];
        memset(v, 0, sizeof(*v));
        v->active = true;
        v->sfx = sfx;
        v->duration = sfx_duration(sfx);
        v->volume = cz_clampf(volume, 0.0f, 1.0f);
        v->rng = xorshift32(&g_trigger_rng) ^ ((uint32_t)sfx * 7919u + (uint32_t)slot * 104729u);
        v->pitch_mul = (sfx == SFX_LEVEL_UP || sfx == SFX_UI_CONFIRM) ? 1.0f : (0.94f + 0.12f * rand_unit(&g_trigger_rng));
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

    enum { PUMP_FRAMES = 384 };
    int16_t pcm[PUMP_FRAMES * 2];
    const float dt = 1.0f / (float)AUDIO_SAMPLE_RATE;

    for (int i = 0; i < PUMP_FRAMES; i++) {
        float sfx_mix = 0.0f;
        for (int v = 0; v < MAX_SFX_VOICES; v++) {
            if (!g_voices[v].active) continue;
            sfx_mix += synth_sfx_voice(&g_voices[v], dt);
            g_voices[v].elapsed += dt;
            if (g_voices[v].elapsed >= g_voices[v].duration) g_voices[v].active = false;
        }
        float mix = (sfx_mix + music_next_sample(dt)) * g_master_vol;
        float dc_out = mix - g_dc_prev_in + 0.995f * g_dc_prev_out;
        g_dc_prev_in = mix;
        g_dc_prev_out = dc_out;
        int16_t s = (int16_t)(soft_clip(dc_out) * 30000.0f);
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
