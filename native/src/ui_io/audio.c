#include "core/ui_input_audio_api.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define AUDIO_SAMPLE_RATE 22050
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

static SDL_AudioDeviceID g_dev = 0;
static Voice g_voices[MAX_VOICES];
static float g_master_vol = 0.8f;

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
    float t = v->elapsed;
    float u = t / v->duration;
    if (u >= 1.0f) return 0.0f;

    float env = 1.0f - u;
    float noise = fast_randf(&v->rng);
    float sample = 0.0f;

    switch (v->sfx) {
        case SFX_BREAK: {
            float freq = 140.0f - 80.0f * u;
            v->phase += freq * dt;
            float thud = sinf(v->phase * 2.0f * (float)M_PI);
            v->lp_state = v->lp_state * 0.65f + noise * 0.35f;
            sample = (v->lp_state * 0.75f + thud * 0.35f) * (env * env);
            break;
        }
        case SFX_PLACE: {
            float freq = 190.0f - 90.0f * u;
            v->phase += freq * dt;
            float thud = sinf(v->phase * 2.0f * (float)M_PI);
            v->lp_state = v->lp_state * 0.7f + noise * 0.3f;
            sample = (thud * 0.6f + v->lp_state * 0.3f) * (env * env);
            break;
        }
        case SFX_STEP: {
            v->lp_state = v->lp_state * 0.75f + noise * 0.25f;
            float step_env = sinf(u * (float)M_PI);
            sample = v->lp_state * step_env * 0.45f;
            break;
        }
        case SFX_HURT: {
            float freq = 220.0f * (1.0f - 0.55f * u);
            v->phase += freq * dt;
            float osc = sinf(v->phase * 2.0f * (float)M_PI);
            sample = (osc * 0.65f + noise * 0.25f) * env;
            break;
        }
        case SFX_EAT: {
            /* 3 short crunch bursts */
            float burst = fmodf(u * 3.0f, 1.0f);
            float benv = (burst < 0.6f) ? (1.0f - burst / 0.6f) : 0.0f;
            v->lp_state = v->lp_state * 0.5f + noise * 0.5f;
            sample = v->lp_state * benv * 0.7f;
            break;
        }
        case SFX_BOW: {
            float freq = 320.0f - 140.0f * u;
            v->phase += freq * dt;
            float twang = sinf(v->phase * 2.0f * (float)M_PI) + 0.3f * sinf(v->phase * 4.0f * (float)M_PI);
            sample = (twang * 0.55f + noise * 0.15f * (1.0f - u)) * (env * env);
            break;
        }
        case SFX_EXPLODE: {
            float freq = 75.0f * (1.0f - 0.6f * u);
            v->phase += freq * dt;
            v->lp_state = v->lp_state * 0.88f + noise * 0.12f;
            float boom = sinf(v->phase * 2.0f * (float)M_PI);
            sample = (v->lp_state * 1.4f + boom * 0.6f) * powf(env, 1.4f);
            break;
        }
        case SFX_CREEPER_HISS: {
            float hp = noise - v->lp_state;
            v->lp_state = v->lp_state * 0.6f + noise * 0.4f;
            float rise = 0.25f + 0.75f * u;
            sample = hp * rise * (1.0f - u * 0.2f) * 0.7f;
            break;
        }
        case SFX_PICKUP: {
            float freq = (u < 0.5f) ? 660.0f : 990.0f;
            v->phase += freq * dt;
            sample = sinf(v->phase * 2.0f * (float)M_PI) * env * 0.45f;
            break;
        }
        case SFX_UI_MOVE: {
            v->phase += 520.0f * dt;
            sample = sinf(v->phase * 2.0f * (float)M_PI) * env * 0.3f;
            break;
        }
        case SFX_UI_CONFIRM: {
            float freq = (u < 0.45f) ? 523.25f : 783.99f;
            v->phase += freq * dt;
            sample = sinf(v->phase * 2.0f * (float)M_PI) * env * 0.4f;
            break;
        }
        case SFX_LEVEL_UP: {
            static const float notes[4] = { 523.25f, 659.25f, 783.99f, 1046.50f };
            int idx = (int)(u * 4.0f);
            if (idx > 3) idx = 3;
            v->phase += notes[idx] * dt;
            sample = (sinf(v->phase * 2.0f * (float)M_PI) * 0.7f +
                      sinf(v->phase * 4.0f * (float)M_PI) * 0.2f) * env * 0.55f;
            break;
        }
        case SFX_SPLASH: {
            v->lp_state = v->lp_state * 0.72f + noise * 0.28f;
            float mod = 0.6f + 0.4f * sinf(u * 28.0f);
            sample = v->lp_state * mod * env * 0.8f;
            break;
        }
        default:
            break;
    }

    return sample * v->volume;
}

static void audio_callback(void *userdata, Uint8 *stream, int len) {
    (void)userdata;
    int16_t *out = (int16_t *)stream;
    int samples = len / (int)sizeof(int16_t);
    const float dt = 1.0f / (float)AUDIO_SAMPLE_RATE;

    for (int i = 0; i < samples; i++) {
        float mix = 0.0f;
        for (int v = 0; v < MAX_VOICES; v++) {
            if (!g_voices[v].active) continue;
            mix += synth_voice(&g_voices[v], dt);
            g_voices[v].elapsed += dt;
            if (g_voices[v].elapsed >= g_voices[v].duration) {
                g_voices[v].active = false;
            }
        }
        mix *= g_master_vol;
        if (mix > 1.0f) mix = 1.0f;
        if (mix < -1.0f) mix = -1.0f;
        out[i] = (int16_t)(mix * 28000.0f);
    }
}

void audio_init(void) {
    memset(g_voices, 0, sizeof(g_voices));
    if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            return;
        }
    }

    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = AUDIO_SAMPLE_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = audio_callback;

    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (g_dev != 0) {
        SDL_PauseAudioDevice(g_dev, 0);
    }
}

void audio_shutdown(void) {
    if (g_dev != 0) {
        SDL_CloseAudioDevice(g_dev);
        g_dev = 0;
    }
}

void audio_set_master_volume(float vol) {
    g_master_vol = cz_clampf(vol, 0.0f, 1.0f);
}

void audio_play(SfxId sfx, float volume) {
    if (g_dev == 0 || sfx < 0 || sfx >= SFX_COUNT || g_master_vol <= 0.001f) return;

    SDL_LockAudioDevice(g_dev);
    int slot = -1;
    float oldest = -1.0f;
    for (int i = 0; i < MAX_VOICES; i++) {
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
        Voice *v = &g_voices[slot];
        memset(v, 0, sizeof(*v));
        v->active = true;
        v->sfx = sfx;
        v->elapsed = 0.0f;
        v->duration = sfx_duration(sfx);
        v->volume = cz_clampf(volume, 0.0f, 1.0f);
        v->rng = 0x12345678u ^ (uint32_t)(sfx * 7919 + slot * 104729);
    }
    SDL_UnlockAudioDevice(g_dev);
}
