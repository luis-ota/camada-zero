#include "core/ui_input_audio_api.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define AUDIO_SAMPLE_RATE 22050
#define MAX_SFX_VOICES    16
#define MAX_PIANO_VOICES  8
#define MAX_PAD_VOICES    3
#define SIN_LUT_SIZE      1024
#define SIN_LUT_MASK      (SIN_LUT_SIZE - 1)
#define REVERB_BUF_LEN    2048 /* 4 KB static int16_t ring buffer */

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
    /* Lightweight 4 KB circular-buffer echo/reverb */
    int16_t reverb_buf[REVERB_BUF_LEN];
    int reverb_pos;
    float reverb_lp;
} AmbientMusic;

static SDL_AudioDeviceID g_dev = 0;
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

/* ---------- Cozy C418-Inspired Ambient Soundtrack ---------- */

/* Warm nostalgic progression: Cmaj7 -> Am9 -> Fmaj7 -> G6 -> Em7 -> Am7 -> Dm9 -> G6 */
static const int g_chords[8][4] = {
    { 48, 55, 59, 64 }, /* Cmaj7 */
    { 45, 52, 59, 60 }, /* Am9   */
    { 41, 48, 52, 57 }, /* Fmaj7 */
    { 43, 50, 52, 59 }, /* G6    */
    { 40, 47, 50, 55 }, /* Em7   */
    { 45, 52, 55, 60 }, /* Am7   */
    { 50, 57, 60, 64 }, /* Dm9   */
    { 43, 50, 55, 59 }  /* G6    */
};

/* C major diatonic / pentatonic singing upper melody pool */
static const int g_melody_scale[10] = {
    60, 62, 64, 67, 69, 71, 72, 74, 76, 79
};

static void music_trigger_piano(int midi_note, float amp, float decay_sec) {
    int slot = -1;
    float quietest = 999.0f;
    for (int i = 0; i < MAX_PIANO_VOICES; i++) {
        if (!g_music.piano[i].active) {
            slot = i;
            break;
        }
        /* Reserve newly triggered notes while the rest of their chord starts. */
        if (g_music.piano[i].attack < 1.0f) continue;
        float cur = g_music.piano[i].env * g_music.piano[i].amp;
        if (cur < quietest) {
            quietest = cur;
            slot = i;
        }
    }
    if (slot < 0) return;

    PianoVoice *pv = &g_music.piano[slot];
    pv->active = true;
    /* Tiny human detune (±0.15%) for warm organic piano shimmer */
    float detune = 1.0f + rand_signed(&g_music.rng) * 0.0015f;
    pv->freq = midi_to_hz(midi_note) * detune;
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
    g_music.step_timer = 1.2f; /* Brief serene silence before first chord */
    g_music.phrase_rest = 0.0f;
    g_music.chord_idx = 0;
    g_music.beat_in_chord = 0;
    g_music.phrase_notes_left = 4;
    g_music.last_melody_idx = 4;

    /* Initialize warm low pad on Cmaj7 */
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
        /* Breathing space between musical phrases: fade pad softly */
        g_music.pad[0].target_env = 0.025f;
        g_music.pad[1].target_env = 0.020f;
        g_music.pad[2].target_env = 0.012f;
        g_music.step_timer = g_music.phrase_rest;
        g_music.phrase_rest = 0.0f;
        g_music.phrase_notes_left = 3 + (int)(xorshift32(&g_music.rng) % 4u);
        return;
    }

    if (g_music.beat_in_chord == 0) {
        /* Root + rolled felt-piano chord voice */
        music_trigger_piano(ch[0], 0.24f, 4.2f);
        music_trigger_piano(ch[1], 0.18f, 3.6f);
        if ((xorshift32(&g_music.rng) & 3u) != 0u) {
            music_trigger_piano(ch[2], 0.16f, 3.4f);
        }
        /* Glide ultra-warm pad smoothly to new chord */
        g_music.pad[0].target_freq = midi_to_hz(ch[0]);
        g_music.pad[1].target_freq = midi_to_hz(ch[1]);
        g_music.pad[2].target_freq = midi_to_hz(ch[3]);
        g_music.pad[0].target_env = 0.068f;
        g_music.pad[1].target_env = 0.048f;
        g_music.pad[2].target_env = 0.036f;
        g_music.step_timer = 0.85f + rand_unit(&g_music.rng) * 0.25f;
    } else if (g_music.beat_in_chord == 1) {
        /* Gentle upper chord color tone */
        music_trigger_piano(ch[3], 0.17f, 3.2f);
        g_music.step_timer = 0.90f + rand_unit(&g_music.rng) * 0.30f;
    } else {
        /* Sparse singing melody note with stepwise motion */
        if (g_music.phrase_notes_left > 0 && (xorshift32(&g_music.rng) % 10u) < 7u) {
            int delta = (int)(xorshift32(&g_music.rng) % 5u) - 2; /* -2..+2 scale steps */
            int idx = cz_clampi(g_music.last_melody_idx + delta, 0, 9);
            g_music.last_melody_idx = idx;
            float vel = 0.15f + rand_unit(&g_music.rng) * 0.08f;
            music_trigger_piano(g_melody_scale[idx], vel, 3.0f);
            g_music.phrase_notes_left--;
        }
        g_music.step_timer = 0.95f + rand_unit(&g_music.rng) * 0.35f;
    }

    g_music.beat_in_chord++;
    if (g_music.beat_in_chord >= 4) {
        g_music.beat_in_chord = 0;
        g_music.chord_idx = (g_music.chord_idx + 1) & 7;
        /* Natural serene pause every 4 chords */
        if (g_music.chord_idx == 0 || g_music.chord_idx == 4) {
            g_music.phrase_rest = 3.2f + rand_unit(&g_music.rng) * 2.4f;
        }
    }
}

static float music_next_sample(float dt) {
    g_music.step_timer -= dt;
    if (g_music.step_timer <= 0.0f) {
        music_step_sequencer();
    }

    float dry = 0.0f;

    /* Felt-piano / warm Rhodes voices */
    for (int i = 0; i < MAX_PIANO_VOICES; i++) {
        PianoVoice *pv = &g_music.piano[i];
        if (!pv->active) continue;

        /* Soft 14ms felt hammer attack */
        if (pv->attack < 1.0f) {
            pv->attack += dt * 72.0f;
            if (pv->attack > 1.0f) pv->attack = 1.0f;
            pv->env = pv->attack;
        } else {
            pv->env *= pv->decay_rate;
            if (pv->env < 0.0008f) {
                pv->active = false;
                continue;
            }
        }
        /* Higher harmonics mellow faster than fundamental */
        pv->bright *= 0.99975f;

        pv->phase += pv->freq * dt;
        if (pv->phase >= 1.0f) pv->phase -= 1.0f;

        float s1 = fast_sin(pv->phase);
        float s2 = fast_sin(pv->phase * 2.0f);
        float s3 = fast_sin(pv->phase * 3.0f);
        float tone = s1 + (0.20f * pv->bright) * s2 + (0.055f * pv->bright * pv->bright) * s3;
        dry += tone * pv->env * pv->amp;
    }

    /* Ultra-warm quiet ambient pad */
    for (int i = 0; i < MAX_PAD_VOICES; i++) {
        PadVoice *pd = &g_music.pad[i];
        pd->freq += (pd->target_freq - pd->freq) * 0.0004f;
        pd->env += (pd->target_env - pd->env) * 0.00025f;
        pd->phase += pd->freq * dt;
        if (pd->phase >= 1.0f) pd->phase -= 1.0f;
        float w = fast_sin(pd->phase) + 0.14f * fast_sin(pd->phase * 2.0f);
        dry += w * pd->env;
    }

    /* Lightweight 4 KB circular-buffer echo/reverb with warm low-pass damping */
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

/* ---------- Overhauled Tactile Procedural SFX ---------- */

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
    float t = v->elapsed;
    float u = t / v->duration;
    if (u >= 1.0f) return 0.0f;

    /* Smooth 2.5ms anti-click attack */
    float atk = (t < 0.0025f) ? (t / 0.0025f) : 1.0f;
    float env = (1.0f - u);
    float noise = rand_signed(&v->rng);
    float pm = v->pitch_mul;
    float sample = 0.0f;

    switch (v->sfx) {
        case SFX_STEP: {
            /* Soft muted earth/grass thud + brief filtered rustle */
            float freq = (98.0f - 44.0f * u) * pm;
            v->phase += freq * dt;
            float thud = fast_sin(v->phase) * expf(-u * 5.0f);
            v->lp1 += 0.22f * (noise - v->lp1);
            v->lp2 += 0.07f * (noise - v->lp2);
            float rustle = (v->lp1 - v->lp2) * fast_sin(u * 0.5f) * (1.0f - u);
            sample = (thud * 0.36f + rustle * 0.52f) * atk;
            break;
        }
        case SFX_BREAK: {
            /* Crisp layered crunch: dual band-pass grit bursts + resonant knock */
            float freq = (175.0f - 85.0f * u) * pm;
            v->phase += freq * dt;
            float knock = fast_sin(v->phase) * expf(-u * 6.5f);
            float burst = (u < 0.45f) ? (1.0f - u / 0.45f) : (0.75f * (1.0f - (u - 0.45f) / 0.55f));
            v->lp1 += 0.45f * (noise - v->lp1);
            v->lp2 += 0.14f * (noise - v->lp2);
            float crunch = (v->lp1 - v->lp2) * burst;
            sample = (knock * 0.48f + crunch * 0.85f) * atk;
            break;
        }
        case SFX_PLACE: {
            /* Warm solid wooden/stone pop-thump with clean transient */
            float freq = (245.0f - 120.0f * u) * pm;
            v->phase += freq * dt;
            v->phase2 += (520.0f * pm) * dt;
            float body = fast_sin(v->phase) * expf(-u * 5.2f);
            float pop = fast_sin(v->phase2) * expf(-u * 14.0f);
            v->lp1 += 0.30f * (noise - v->lp1);
            sample = (body * 0.62f + pop * 0.24f + v->lp1 * 0.22f * expf(-u * 9.0f)) * atk;
            break;
        }
        case SFX_HURT: {
            /* Punchy low-mid impact + crisp snap */
            float freq = (195.0f - 125.0f * u) * pm;
            v->phase += freq * dt;
            float impact = fast_sin(v->phase) * expf(-u * 3.8f);
            v->lp1 += 0.50f * (noise - v->lp1);
            float snap = v->lp1 * expf(-u * 10.0f);
            sample = (impact * 0.72f + snap * 0.55f) * atk;
            break;
        }
        case SFX_EAT: {
            /* 3 rhythmic crisp filtered crunches */
            int bite = (int)(u * 3.0f);
            float bu = fmodf(u * 3.0f, 1.0f);
            float benv = (bu < 0.65f) ? expf(-bu * 5.0f) : 0.0f;
            float a_hi = 0.42f + 0.08f * (float)bite;
            v->lp1 += a_hi * (noise - v->lp1);
            v->lp2 += 0.12f * (noise - v->lp2);
            sample = (v->lp1 - v->lp2) * benv * 0.85f * atk;
            break;
        }
        case SFX_BOW: {
            /* Taut plucked string twang + brief airy arrow whoosh */
            float freq = (270.0f - 90.0f * u) * pm;
            v->phase += freq * dt;
            float str = fast_sin(v->phase) + 0.32f * fast_sin(v->phase * 2.0f) + 0.12f * fast_sin(v->phase * 3.0f);
            float str_env = expf(-u * 5.5f);
            v->lp1 += 0.48f * (noise - v->lp1);
            v->lp2 += 0.20f * (noise - v->lp2);
            float whoosh = (v->lp1 - v->lp2) * expf(-u * 4.0f) * (u < 0.5f ? (u * 2.0f) : 1.0f);
            sample = (str * str_env * 0.52f + whoosh * 0.45f) * atk;
            break;
        }
        case SFX_EXPLODE: {
            /* Deep sub-bass drop (72 Hz -> 22 Hz) + layered rumbling low-pass noise tail */
            float sub_f = (72.0f - 50.0f * u) * pm;
            v->phase += sub_f * dt;
            float sub = fast_sin(v->phase) * expf(-u * 3.2f);
            v->lp1 += (0.18f - 0.12f * u) * (noise - v->lp1);
            v->lp2 += 0.06f * (noise - v->lp2);
            float crack = noise * expf(-u * 22.0f);
            sample = (sub * 0.85f + v->lp1 * 1.10f * powf(env, 1.3f) + v->lp2 * 0.90f * env + crack * 0.45f) * atk;
            break;
        }
        case SFX_CREEPER_HISS: {
            /* Rising band-pass sizzle fuse */
            float hi_a = 0.55f + 0.32f * u;
            float lo_a = 0.22f + 0.15f * u;
            v->lp1 += hi_a * (noise - v->lp1);
            v->lp2 += lo_a * (noise - v->lp2);
            float bp = v->lp1 - v->lp2;
            float rise = (0.28f + 0.72f * u) * (u > 0.92f ? ((1.0f - u) / 0.08f) : 1.0f);
            sample = bp * rise * 1.05f * atk;
            break;
        }
        case SFX_PICKUP: {
            /* Bright warm bubbly pop (C6 -> G6) */
            float freq = ((u < 0.42f) ? 1046.5f : 1568.0f) * pm;
            v->phase += freq * dt;
            float pop = fast_sin(v->phase) + 0.18f * fast_sin(v->phase * 2.0f);
            sample = pop * expf(-u * 4.5f) * 0.38f * atk;
            break;
        }
        case SFX_UI_MOVE: {
            /* Subtle soft wooden click (never harsh) */
            float freq = (620.0f - 220.0f * u) * pm;
            v->phase += freq * dt;
            sample = fast_sin(v->phase) * expf(-u * 7.5f) * 0.24f * atk;
            break;
        }
        case SFX_UI_CONFIRM: {
            /* Warm crystalline two-note marimba chime (G5 -> C6) */
            float freq = ((u < 0.42f) ? 783.99f : 1046.50f) * pm;
            v->phase += freq * dt;
            float tone = fast_sin(v->phase) + 0.20f * fast_sin(v->phase * 2.0f);
            sample = tone * expf(-u * 4.2f) * 0.36f * atk;
            break;
        }
        case SFX_LEVEL_UP: {
            /* Warm crystalline 4-note bell/marimba arpeggio (C5 -> E5 -> G5 -> C6) */
            static const float notes[4] = { 523.25f, 659.25f, 783.99f, 1046.50f };
            int idx = (int)(u * 4.0f);
            if (idx > 3) idx = 3;
            float nu = fmodf(u * 4.0f, 1.0f);
            float nenv = expf(-nu * 2.8f) * (1.0f - 0.35f * u);
            v->phase += notes[idx] * dt;
            float bell = fast_sin(v->phase) + 0.25f * fast_sin(v->phase * 2.0f) + 0.08f * fast_sin(v->phase * 3.0f);
            sample = bell * nenv * 0.46f * atk;
            break;
        }
        case SFX_SPLASH: {
            /* Bubbling band-pass water sweep + rising bubble plink */
            float sweep = 0.22f + 0.32f * (1.0f - u);
            v->lp1 += sweep * (noise - v->lp1);
            v->lp2 += 0.08f * (noise - v->lp2);
            float water = (v->lp1 - v->lp2) * expf(-u * 2.6f);
            float bfreq = (320.0f + 460.0f * fmodf(u * 3.0f, 1.0f)) * pm;
            v->phase += bfreq * dt;
            float bub = fast_sin(v->phase) * expf(-fmodf(u * 3.0f, 1.0f) * 6.0f) * (1.0f - u);
            sample = (water * 0.85f + bub * 0.24f) * atk;
            break;
        }
        default:
            break;
    }

    float release = cz_clampf((v->duration - t) * 400.0f, 0.0f, 1.0f);
    return sample * v->volume * release;
}

static void audio_callback(void *userdata, Uint8 *stream, int len) {
    (void)userdata;
    if (g_master_vol <= 0.0f) {
        memset(stream, 0, (size_t)len);
        return;
    }
    int16_t *out = (int16_t *)stream;
    int samples = len / (int)sizeof(int16_t);
    const float dt = 1.0f / (float)AUDIO_SAMPLE_RATE;

    for (int i = 0; i < samples; i++) {
        float sfx_mix = 0.0f;
        for (int v = 0; v < MAX_SFX_VOICES; v++) {
            if (!g_voices[v].active) continue;
            sfx_mix += synth_sfx_voice(&g_voices[v], dt);
            g_voices[v].elapsed += dt;
            if (g_voices[v].elapsed >= g_voices[v].duration) {
                g_voices[v].active = false;
            }
        }

        float music_mix = music_next_sample(dt);
        float mix = (sfx_mix + music_mix) * g_master_vol;

        /* Gentle DC blocker */
        float dc_out = mix - g_dc_prev_in + 0.995f * g_dc_prev_out;
        g_dc_prev_in = mix;
        g_dc_prev_out = dc_out;

        /* Warm analog-style soft clipper (never clips or crackles) */
        float clipped = soft_clip(dc_out);
        out[i] = (int16_t)(clipped * 30000.0f);
    }
}

void audio_init(void) {
    if (g_dev) return;
    memset(g_voices, 0, sizeof(g_voices));
    g_dc_prev_in = 0.0f;
    g_dc_prev_out = 0.0f;

    for (int i = 0; i < SIN_LUT_SIZE; i++) {
        g_sin_lut[i] = sinf((float)i * (2.0f * (float)M_PI / (float)SIN_LUT_SIZE));
    }
    music_init();

    if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            fprintf(stderr, "Audio unavailable: %s\n", SDL_GetError());
            return;
        }
    }

    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = AUDIO_SAMPLE_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
#ifdef CZ_PLATFORM_R36S
    /* Give ALSA extra headroom while the world is streaming. */
    want.samples = 1024;
#else
    want.samples = 512;
#endif
    want.callback = audio_callback;

    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (g_dev != 0) {
        SDL_PauseAudioDevice(g_dev, 0);
    } else {
        fprintf(stderr, "Audio device unavailable: %s\n", SDL_GetError());
    }
}

void audio_shutdown(void) {
    if (g_dev != 0) {
        SDL_CloseAudioDevice(g_dev);
        g_dev = 0;
    }
}

void audio_set_master_volume(float vol) {
    if (g_dev) SDL_LockAudioDevice(g_dev);
    g_master_vol = cz_clampf(vol, 0.0f, 1.0f);
    if (g_master_vol <= 0.001f) {
        g_master_vol = 0.0f;
        memset(g_voices, 0, sizeof(g_voices));
        g_dc_prev_in = g_dc_prev_out = 0.0f;
    }
    if (g_dev) SDL_UnlockAudioDevice(g_dev);
}

void audio_play(SfxId sfx, float volume) {
    if (g_dev == 0 || sfx < 0 || sfx >= SFX_COUNT || g_master_vol <= 0.001f) return;

    SDL_LockAudioDevice(g_dev);
    int slot = -1;
    float oldest = -1.0f;
    for (int i = 0; i < MAX_SFX_VOICES; i++) {
        if (!g_voices[i].active) {
            slot = i;
            break;
        }
        if (g_voices[i].elapsed > oldest) {
            oldest = g_voices[i].elapsed;
            slot = i;
        }
    }
    if (slot >= 0) {
        SfxVoice *v = &g_voices[slot];
        memset(v, 0, sizeof(*v));
        v->active = true;
        v->sfx = sfx;
        v->elapsed = 0.0f;
        v->duration = sfx_duration(sfx);
        v->volume = cz_clampf(volume, 0.0f, 1.0f);
        v->rng = xorshift32(&g_trigger_rng) ^ ((uint32_t)sfx * 7919u + (uint32_t)slot * 104729u);
        /* Subtle ±6% per-trigger pitch variation for organic feel (keep level-up pure) */
        if (sfx == SFX_LEVEL_UP || sfx == SFX_UI_CONFIRM) {
            v->pitch_mul = 1.0f;
        } else {
            v->pitch_mul = 0.94f + 0.12f * rand_unit(&g_trigger_rng);
        }
    }
    SDL_UnlockAudioDevice(g_dev);
}
