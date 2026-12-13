#ifndef CZ_RENDER_SKY_H
#define CZ_RENDER_SKY_H

#include "core/render_api.h"

typedef struct {
    float horizon[3], zenith[3], fog[3];
    float sky_brightness, sky_tint[3], star_alpha;
    float ambient;
    float fog_start_ratio, fog_end_ratio;
    bool sunless;
} SkyColors;

/* The software target does not link the GLES sky module. */
static inline bool sky_dimension_colors(Dimension dimension, SkyColors *out) {
    if (dimension == DIM_NETHER) {
        /* Furnace glow under a smoked burgundy vault. */
        *out = (SkyColors){
            .horizon = {0.62f, 0.18f, 0.075f}, .zenith = {0.105f, 0.018f, 0.055f},
            .sky_brightness = 0.78f, .sky_tint = {1.0f, 0.74f, 0.57f},
            .ambient = 0.48f, .fog_start_ratio = 0.16f, .fog_end_ratio = 0.75f,
            .sunless = true
        };
    } else if (dimension == DIM_END) {
        /* A thin lilac horizon between two ink-dark voids. */
        *out = (SkyColors){
            .horizon = {0.245f, 0.135f, 0.375f}, .zenith = {0.018f, 0.012f, 0.058f},
            .sky_brightness = 0.86f, .sky_tint = {0.86f, 0.81f, 1.0f},
            .ambient = 0.32f, .fog_start_ratio = 0.72f, .fog_end_ratio = 1.0f,
            .sunless = true
        };
    } else {
        return false;
    }
    for (int i = 0; i < 3; i++) out->fog[i] = out->horizon[i];
    return true;
}

void sky_compute_colors(Dimension dimension, float tod, SkyColors *out);
void sky_render(Renderer *r, const Camera *cam, const SkyColors *sc,
                float time_of_day, float total_time);

#endif
