#include "core/render_api.h"
#include <GLES2/gl2.h>
#include <math.h>

typedef struct {
    float x, y, z;
    float u, v;
    uint8_t r, g, b, a;
} RenderVert3D;

typedef struct {
    float horizon[3];
    float zenith[3];
    float fog[3];
    float sky_brightness;
    float sky_tint[3];
    float star_alpha;
} SkyColors;

/* Provided by renderer.c */
extern void renderer_draw_3d_tris(Renderer *r, const RenderVert3D *verts, int vert_count);

static void lerp3(float out[3], const float a[3], const float b[3], float t) {
    out[0] = cz_lerpf(a[0], b[0], t);
    out[1] = cz_lerpf(a[1], b[1], t);
    out[2] = cz_lerpf(a[2], b[2], t);
}

void sky_compute_colors(float tod, SkyColors *out) {
    /* tod: 0.0=dawn, 0.25=noon, 0.5=dusk, 0.75=midnight */
    static const float day_zenith[3]   = {0.22f, 0.50f, 0.92f};
    static const float day_horiz[3]    = {0.62f, 0.80f, 0.98f};
    static const float dawn_zenith[3]  = {0.32f, 0.34f, 0.62f};
    static const float dawn_horiz[3]   = {0.95f, 0.56f, 0.32f};
    static const float night_zenith[3] = {0.02f, 0.03f, 0.09f};
    static const float night_horiz[3]  = {0.05f, 0.07f, 0.16f};

    static const float tint_day[3]   = {1.00f, 1.00f, 1.00f};
    static const float tint_dawn[3]  = {1.00f, 0.82f, 0.68f};
    static const float tint_night[3] = {0.42f, 0.48f, 0.75f};

    /* Sun elevation: sin(tod * 2pi): 0 at dawn/dusk, +1 at noon, -1 at midnight */
    float sun_sin = sinf(tod * 2.0f * (float)M_PI);

    if (sun_sin >= 0.2f) {
        float t = cz_clampf((sun_sin - 0.2f) / 0.8f, 0.0f, 1.0f);
        lerp3(out->zenith, dawn_zenith, day_zenith, t);
        lerp3(out->horizon, dawn_horiz, day_horiz, t);
        lerp3(out->sky_tint, tint_dawn, tint_day, t);
        out->sky_brightness = cz_lerpf(0.68f, 1.00f, t);
        out->star_alpha = 0.0f;
    } else if (sun_sin >= -0.2f) {
        float t = (sun_sin + 0.2f) / 0.4f; /* 0 = night edge, 1 = day edge */
        lerp3(out->zenith, night_zenith, dawn_zenith, t);
        lerp3(out->horizon, night_horiz, dawn_horiz, t);
        lerp3(out->sky_tint, tint_night, tint_dawn, t);
        out->sky_brightness = cz_lerpf(0.18f, 0.68f, t);
        out->star_alpha = cz_clampf(1.0f - t * 1.4f, 0.0f, 1.0f);
    } else {
        float t = cz_clampf((-sun_sin - 0.2f) / 0.8f, 0.0f, 1.0f);
        lerp3(out->zenith, night_horiz, night_zenith, t * 0.3f);
        out->zenith[0] = night_zenith[0];
        out->zenith[1] = night_zenith[1];
        out->zenith[2] = night_zenith[2];
        out->horizon[0] = night_horiz[0];
        out->horizon[1] = night_horiz[1];
        out->horizon[2] = night_horiz[2];
        out->sky_tint[0] = tint_night[0];
        out->sky_tint[1] = tint_night[1];
        out->sky_tint[2] = tint_night[2];
        out->sky_brightness = 0.18f;
        out->star_alpha = 1.0f;
    }

    out->fog[0] = out->horizon[0];
    out->fog[1] = out->horizon[1];
    out->fog[2] = out->horizon[2];
}

static inline RenderVert3D mk_sky_v(float x, float y, float z,
                                    uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    /* UV (0.03125, 0.03125) samples solid white tile 0 */
    return (RenderVert3D){x, y, z, 0.03125f, 0.03125f, r, g, b, a};
}

static void push_tri(RenderVert3D *buf, int *cnt, int max_v,
                     RenderVert3D a, RenderVert3D b, RenderVert3D c) {
    if (*cnt + 3 > max_v) return;
    buf[(*cnt)++] = a;
    buf[(*cnt)++] = b;
    buf[(*cnt)++] = c;
}

static void push_quad3d(RenderVert3D *buf, int *cnt, int max_v,
                        RenderVert3D a, RenderVert3D b, RenderVert3D c, RenderVert3D d) {
    push_tri(buf, cnt, max_v, a, b, c);
    push_tri(buf, cnt, max_v, a, c, d);
}

void sky_render(Renderer *r, const Camera *cam, const SkyColors *sc,
                float time_of_day, float total_time) {
    static RenderVert3D s_sky_buf[2048];
    int cnt = 0;
    const int max_v = 2048;

    float px = cam->x;
    float py = cam->y;
    float pz = cam->z;

    uint8_t hr = (uint8_t)(sc->horizon[0] * 255.0f);
    uint8_t hg = (uint8_t)(sc->horizon[1] * 255.0f);
    uint8_t hb = (uint8_t)(sc->horizon[2] * 255.0f);
    uint8_t zr = (uint8_t)(sc->zenith[0] * 255.0f);
    uint8_t zg = (uint8_t)(sc->zenith[1] * 255.0f);
    uint8_t zb = (uint8_t)(sc->zenith[2] * 255.0f);

    /* 1. Sky dome band (8-sided cylinder + zenith cap centered on camera) */
    const float dome_r = 90.0f;
    const float dome_h = 55.0f;
    const float dome_bot = -20.0f;
    for (int i = 0; i < 8; i++) {
        float a0 = (float)i * (float)M_PI * 0.25f;
        float a1 = (float)(i + 1) * (float)M_PI * 0.25f;
        float x0 = px + cosf(a0) * dome_r, z0 = pz + sinf(a0) * dome_r;
        float x1 = px + cosf(a1) * dome_r, z1 = pz + sinf(a1) * dome_r;

        RenderVert3D b0 = mk_sky_v(x0, py + dome_bot, z0, hr, hg, hb, 255);
        RenderVert3D b1 = mk_sky_v(x1, py + dome_bot, z1, hr, hg, hb, 255);
        RenderVert3D m0 = mk_sky_v(x0, py + 8.0f, z0, hr, hg, hb, 255);
        RenderVert3D m1 = mk_sky_v(x1, py + 8.0f, z1, hr, hg, hb, 255);
        RenderVert3D t0 = mk_sky_v(x0, py + dome_h, z0, zr, zg, zb, 255);
        RenderVert3D t1 = mk_sky_v(x1, py + dome_h, z1, zr, zg, zb, 255);
        RenderVert3D top = mk_sky_v(px, py + dome_h + 15.0f, pz, zr, zg, zb, 255);

        push_quad3d(s_sky_buf, &cnt, max_v, b0, b1, m1, m0);
        push_quad3d(s_sky_buf, &cnt, max_v, m0, m1, t1, t0);
        push_tri(s_sky_buf, &cnt, max_v, t0, t1, top);
    }

    /* 2. Twinkling stars at night */
    if (sc->star_alpha > 0.02f) {
        for (int i = 0; i < 64; i++) {
            uint32_t h1 = (uint32_t)i * 2654435761u + 17u;
            uint32_t h2 = h1 * 1597334677u + 31u;
            float theta = ((float)(h1 & 1023) / 1024.0f) * 2.0f * (float)M_PI;
            float phi = 0.15f + ((float)(h2 & 1023) / 1024.0f) * 1.25f;
            float sr = 76.0f;
            float sx = px + cosf(theta) * cosf(phi) * sr;
            float sy = py + sinf(phi) * sr;
            float sz = pz + sinf(theta) * cosf(phi) * sr;

            float twinkle = 0.65f + 0.35f * sinf(total_time * 3.0f + (float)i * 1.7f);
            uint8_t sa = (uint8_t)(sc->star_alpha * twinkle * 240.0f);
            float sz_s = 0.35f;
            RenderVert3D s0 = mk_sky_v(sx - sz_s, sy, sz - sz_s, 240, 244, 255, sa);
            RenderVert3D s1 = mk_sky_v(sx + sz_s, sy, sz - sz_s, 240, 244, 255, sa);
            RenderVert3D s2 = mk_sky_v(sx + sz_s, sy + sz_s, sz + sz_s, 240, 244, 255, sa);
            RenderVert3D s3 = mk_sky_v(sx - sz_s, sy + sz_s, sz + sz_s, 240, 244, 255, sa);
            push_quad3d(s_sky_buf, &cnt, max_v, s0, s1, s2, s3);
        }
    }

    /* 3. Sun & Moon orbiting in X-Y plane */
    float angle = time_of_day * 2.0f * (float)M_PI;
    float orbit_r = 72.0f;
    float sun_x = px + cosf(angle) * orbit_r;
    float sun_y = py + sinf(angle) * orbit_r;
    float sun_z = pz;
    float sz_sun = 5.5f;
    /* Sun billboard facing camera roughly along Z/orbit */
    RenderVert3D sn0 = mk_sky_v(sun_x, sun_y - sz_sun, sun_z - sz_sun, 255, 248, 175, 255);
    RenderVert3D sn1 = mk_sky_v(sun_x, sun_y - sz_sun, sun_z + sz_sun, 255, 248, 175, 255);
    RenderVert3D sn2 = mk_sky_v(sun_x, sun_y + sz_sun, sun_z + sz_sun, 255, 248, 175, 255);
    RenderVert3D sn3 = mk_sky_v(sun_x, sun_y + sz_sun, sun_z - sz_sun, 255, 248, 175, 255);
    push_quad3d(s_sky_buf, &cnt, max_v, sn0, sn1, sn2, sn3);
    push_quad3d(s_sky_buf, &cnt, max_v, sn0, sn3, sn2, sn1);

    float moon_x = px - cosf(angle) * orbit_r;
    float moon_y = py - sinf(angle) * orbit_r;
    float sz_moon = 4.2f;
    RenderVert3D mn0 = mk_sky_v(moon_x, moon_y - sz_moon, sun_z - sz_moon, 220, 228, 245, 255);
    RenderVert3D mn1 = mk_sky_v(moon_x, moon_y - sz_moon, sun_z + sz_moon, 220, 228, 245, 255);
    RenderVert3D mn2 = mk_sky_v(moon_x, moon_y + sz_moon, sun_z + sz_moon, 220, 228, 245, 255);
    RenderVert3D mn3 = mk_sky_v(moon_x, moon_y + sz_moon, sun_z - sz_moon, 220, 228, 245, 255);
    push_quad3d(s_sky_buf, &cnt, max_v, mn0, mn1, mn2, mn3);
    push_quad3d(s_sky_buf, &cnt, max_v, mn0, mn3, mn2, mn1);

    /* 4. Drifting blocky clouds at Y = 108 */
    float cloud_y = 108.0f;
    uint8_t cr = (uint8_t)cz_clampf(sc->sky_brightness * 248.0f, 55.0f, 250.0f);
    uint8_t cg = (uint8_t)cz_clampf(sc->sky_brightness * 250.0f, 60.0f, 252.0f);
    uint8_t cb = (uint8_t)cz_clampf(sc->sky_brightness * 255.0f, 75.0f, 255.0f);
    float drift = fmodf(total_time * 1.2f, 160.0f);

    for (int i = 0; i < 18; i++) {
        uint32_t h = (uint32_t)i * 747796405u + 2891336453u;
        float cx = px - 80.0f + fmodf((float)(h % 160) + drift, 160.0f);
        float cz = pz - 80.0f + (float)((h >> 8) % 160);
        float cw = 8.0f + (float)((h >> 16) % 10);
        float cd = 6.0f + (float)((h >> 20) % 8);
        RenderVert3D c0 = mk_sky_v(cx,      cloud_y, cz,      cr, cg, cb, 215);
        RenderVert3D c1 = mk_sky_v(cx + cw, cloud_y, cz,      cr, cg, cb, 215);
        RenderVert3D c2 = mk_sky_v(cx + cw, cloud_y, cz + cd, cr, cg, cb, 215);
        RenderVert3D c3 = mk_sky_v(cx,      cloud_y, cz + cd, cr, cg, cb, 215);
        push_quad3d(s_sky_buf, &cnt, max_v, c0, c1, c2, c3);
        push_quad3d(s_sky_buf, &cnt, max_v, c0, c3, c2, c1);
    }

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    renderer_draw_3d_tris(r, s_sky_buf, cnt);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}
