#include "sky.h"
#include <GLES2/gl2.h>
#include <math.h>

typedef struct {
    float x, y, z;
    float u, v;
    uint8_t r, g, b, a;
} RenderVert3D;

/* Provided by renderer.c */
extern void renderer_draw_3d_tris(Renderer *r, const RenderVert3D *verts, int vert_count);

static void lerp3(float out[3], const float a[3], const float b[3], float t) {
    out[0] = cz_lerpf(a[0], b[0], t);
    out[1] = cz_lerpf(a[1], b[1], t);
    out[2] = cz_lerpf(a[2], b[2], t);
}

void sky_compute_colors(Dimension dimension, float tod, SkyColors *out) {
    if (sky_dimension_colors(dimension, out)) return;
    *out = (SkyColors){.fog_start_ratio = 0.62f, .fog_end_ratio = 1.0f};
    /* tod: 0.0=dawn, 0.25=noon, 0.5=dusk, 0.75=midnight */
    static const float day_zenith[3]   = {0.18f, 0.46f, 0.92f};
    static const float day_horiz[3]    = {0.64f, 0.82f, 0.99f};
    static const float dawn_zenith[3]  = {0.30f, 0.26f, 0.54f};
    static const float dawn_horiz[3]   = {0.96f, 0.46f, 0.26f};
    static const float night_zenith[3] = {0.02f, 0.03f, 0.10f};
    static const float night_horiz[3]  = {0.06f, 0.08f, 0.18f};

    static const float tint_day[3]   = {1.00f, 1.00f, 1.00f};
    static const float tint_dawn[3]  = {1.00f, 0.78f, 0.62f};
    static const float tint_night[3] = {0.42f, 0.50f, 0.78f};

    float sun_sin = sinf(tod * 2.0f * (float)M_PI);

    if (sun_sin >= 0.22f) {
        float t = cz_clampf((sun_sin - 0.22f) / 0.78f, 0.0f, 1.0f);
        lerp3(out->zenith, dawn_zenith, day_zenith, t);
        lerp3(out->horizon, dawn_horiz, day_horiz, t);
        lerp3(out->sky_tint, tint_dawn, tint_day, t);
        out->sky_brightness = cz_lerpf(0.68f, 1.00f, t);
        out->star_alpha = 0.0f;
    } else if (sun_sin >= -0.22f) {
        float t = (sun_sin + 0.22f) / 0.44f;
        lerp3(out->zenith, night_zenith, dawn_zenith, t);
        lerp3(out->horizon, night_horiz, dawn_horiz, t);
        lerp3(out->sky_tint, tint_night, tint_dawn, t);
        out->sky_brightness = cz_lerpf(0.20f, 0.68f, t);
        out->star_alpha = cz_clampf(1.0f - t * 1.45f, 0.0f, 1.0f);
    } else {
        out->zenith[0] = night_zenith[0];
        out->zenith[1] = night_zenith[1];
        out->zenith[2] = night_zenith[2];
        out->horizon[0] = night_horiz[0];
        out->horizon[1] = night_horiz[1];
        out->horizon[2] = night_horiz[2];
        out->sky_tint[0] = tint_night[0];
        out->sky_tint[1] = tint_night[1];
        out->sky_tint[2] = tint_night[2];
        out->sky_brightness = 0.20f;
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

/* Emit an orbit-facing quad centered at (cx, cy, cz) tangent to the sky sphere */
static void push_celestial_quad(RenderVert3D *buf, int *cnt, int max_v,
                                float cx, float cy, float cz,
                                float tx, float ty, float tz,
                                float half_size,
                                uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    /* First tangent axis along orbit (tx,ty,tz), second axis along Z (0,0,1) */
    float ax = tx * half_size, ay = ty * half_size, az = tz * half_size;
    float bz = half_size;
    RenderVert3D v0 = mk_sky_v(cx - ax, cy - ay, cz - az - bz, r, g, b, a);
    RenderVert3D v1 = mk_sky_v(cx + ax, cy + ay, cz + az - bz, r, g, b, a);
    RenderVert3D v2 = mk_sky_v(cx + ax, cy + ay, cz + az + bz, r, g, b, a);
    RenderVert3D v3 = mk_sky_v(cx - ax, cy - ay, cz - az + bz, r, g, b, a);
    push_quad3d(buf, cnt, max_v, v0, v1, v2, v3);
}

/* Emit a thick 3D volumetric shaded cloud box */
static void push_cloud_box(RenderVert3D *buf, int *cnt, int max_v,
                           float x0, float y0, float z0,
                           float x1, float y1, float z1,
                           uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    static const int faces[6][4][3] = {
        {{0,1,0},{0,1,1},{1,1,1},{1,1,0}}, /* +Y top */
        {{0,0,0},{1,0,0},{1,0,1},{0,0,1}}, /* -Y bottom */
        {{1,0,1},{1,0,0},{1,1,0},{1,1,1}}, /* +X */
        {{0,0,0},{0,0,1},{0,1,1},{0,1,0}}, /* -X */
        {{0,0,1},{1,0,1},{1,1,1},{0,1,1}}, /* +Z */
        {{1,0,0},{0,0,0},{0,1,0},{1,1,0}}  /* -Z */
    };
    /* Subtle volumetric shading: sunlit bright top, warm sides, cool underside */
    static const float shade[6] = {1.00f, 0.72f, 0.84f, 0.84f, 0.90f, 0.90f};
    float xs[2] = {x0, x1}, ys[2] = {y0, y1}, zs[2] = {z0, z1};
    for (int f = 0; f < 6; f++) {
        uint8_t fr = (uint8_t)((float)r * shade[f]);
        uint8_t fg = (uint8_t)((float)g * shade[f]);
        uint8_t fb = (uint8_t)((float)b * shade[f]);
        RenderVert3D q[4];
        for (int i = 0; i < 4; i++) {
            q[i] = mk_sky_v(xs[faces[f][i][0]], ys[faces[f][i][1]], zs[faces[f][i][2]],
                            fr, fg, fb, a);
        }
        push_quad3d(buf, cnt, max_v, q[0], q[1], q[2], q[3]);
    }
}

void sky_render(Renderer *r, const Camera *cam, const SkyColors *sc,
                float time_of_day, float total_time) {
    static RenderVert3D s_sky_buf[4096];
    int cnt = 0;
    const int max_v = 4096;

    float px = cam->x;
    float py = cam->y;
    float pz = cam->z;

    float mid[3];
    lerp3(mid, sc->horizon, sc->zenith, 0.45f);

    uint8_t hr = (uint8_t)(sc->horizon[0] * 255.0f);
    uint8_t hg = (uint8_t)(sc->horizon[1] * 255.0f);
    uint8_t hb = (uint8_t)(sc->horizon[2] * 255.0f);
    uint8_t mr = (uint8_t)(mid[0] * 255.0f);
    uint8_t mg = (uint8_t)(mid[1] * 255.0f);
    uint8_t mb = (uint8_t)(mid[2] * 255.0f);
    uint8_t zr = (uint8_t)(sc->zenith[0] * 255.0f);
    uint8_t zg = (uint8_t)(sc->zenith[1] * 255.0f);
    uint8_t zb = (uint8_t)(sc->zenith[2] * 255.0f);

    /* 1. Multi-stop 12-sided sky dome */
    const int segs = 12;
    const float dome_r = 95.0f;
    for (int i = 0; i < segs; i++) {
        float a0 = (float)i * (2.0f * (float)M_PI / (float)segs);
        float a1 = (float)(i + 1) * (2.0f * (float)M_PI / (float)segs);
        float x0 = px + cosf(a0) * dome_r, z0 = pz + sinf(a0) * dome_r;
        float x1 = px + cosf(a1) * dome_r, z1 = pz + sinf(a1) * dome_r;

        RenderVert3D b0 = mk_sky_v(x0, py - 24.0f, z0, hr, hg, hb, 255);
        RenderVert3D b1 = mk_sky_v(x1, py - 24.0f, z1, hr, hg, hb, 255);
        RenderVert3D h0 = mk_sky_v(x0, py + 4.0f,  z0, hr, hg, hb, 255);
        RenderVert3D h1 = mk_sky_v(x1, py + 4.0f,  z1, hr, hg, hb, 255);
        RenderVert3D m0 = mk_sky_v(x0, py + 26.0f, z0, mr, mg, mb, 255);
        RenderVert3D m1 = mk_sky_v(x1, py + 26.0f, z1, mr, mg, mb, 255);
        RenderVert3D t0 = mk_sky_v(x0, py + 62.0f, z0, zr, zg, zb, 255);
        RenderVert3D t1 = mk_sky_v(x1, py + 62.0f, z1, zr, zg, zb, 255);
        RenderVert3D top = mk_sky_v(px, py + 78.0f, pz, zr, zg, zb, 255);

        if (sc->sunless) {
            b0.y = b1.y = py - 62.0f;
            b0.r = b1.r = zr;
            b0.g = b1.g = zg;
            b0.b = b1.b = zb;
            RenderVert3D bottom = mk_sky_v(px, py - 78.0f, pz, zr, zg, zb, 255);
            push_tri(s_sky_buf, &cnt, max_v, b1, b0, bottom);
        }
        push_quad3d(s_sky_buf, &cnt, max_v, b0, b1, h1, h0);
        push_quad3d(s_sky_buf, &cnt, max_v, h0, h1, m1, m0);
        push_quad3d(s_sky_buf, &cnt, max_v, m0, m1, t1, t0);
        push_tri(s_sky_buf, &cnt, max_v, t0, t1, top);
    }

    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (sc->sunless) {
        renderer_draw_3d_tris(r, s_sky_buf, cnt);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
        return;
    }

    /* 2. Twinkling night starfield */
    if (sc->star_alpha > 0.02f) {
        for (int i = 0; i < 84; i++) {
            uint32_t h1 = (uint32_t)i * 2654435761u + 17u;
            uint32_t h2 = h1 * 1597334677u + 31u;
            float theta = ((float)(h1 & 1023) / 1024.0f) * 2.0f * (float)M_PI;
            float phi = 0.14f + ((float)(h2 & 1023) / 1024.0f) * 1.28f;
            float sr = 78.0f;
            float sx = px + cosf(theta) * cosf(phi) * sr;
            float sy = py + sinf(phi) * sr;
            float sz = pz + sinf(theta) * cosf(phi) * sr;

            float twinkle = 0.60f + 0.40f * sinf(total_time * 3.2f + (float)i * 1.9f);
            uint8_t sa = (uint8_t)(sc->star_alpha * twinkle * 245.0f);
            uint8_t sr_c = (i % 5 == 0) ? 255 : 225;
            uint8_t sg_c = (i % 5 == 0) ? 236 : 238;
            uint8_t sb_c = 255;
            float sz_s = (i % 7 == 0) ? 0.48f : 0.30f;

            RenderVert3D s0 = mk_sky_v(sx - sz_s, sy,        sz - sz_s, sr_c, sg_c, sb_c, sa);
            RenderVert3D s1 = mk_sky_v(sx + sz_s, sy,        sz - sz_s, sr_c, sg_c, sb_c, sa);
            RenderVert3D s2 = mk_sky_v(sx + sz_s, sy + sz_s, sz + sz_s, sr_c, sg_c, sb_c, sa);
            RenderVert3D s3 = mk_sky_v(sx - sz_s, sy + sz_s, sz + sz_s, sr_c, sg_c, sb_c, sa);
            push_quad3d(s_sky_buf, &cnt, max_v, s0, s1, s2, s3);
        }
    }

    /* 3. Orbiting Sun with layered warm glow halo & Moon */
    float angle = time_of_day * 2.0f * (float)M_PI;
    float ca = cosf(angle), sa_ang = sinf(angle);
    float orbit_r = 74.0f;

    /* Tangent perpendicular to radial vector (ca, sa_ang, 0) is (-sa_ang, ca, 0) */
    float sun_x = px + ca * orbit_r;
    float sun_y = py + sa_ang * orbit_r;
    float sun_z = pz;
    bool sunset_hue = fabsf(sa_ang) < 0.35f;
    uint8_t halo_r = 255;
    uint8_t halo_g = sunset_hue ? 156 : 228;
    uint8_t halo_b = sunset_hue ? 72  : 142;

    push_celestial_quad(s_sky_buf, &cnt, max_v, sun_x, sun_y, sun_z, -sa_ang, ca, 0.0f,
                        13.0f, halo_r, halo_g, halo_b, 42);
    push_celestial_quad(s_sky_buf, &cnt, max_v, sun_x, sun_y, sun_z, -sa_ang, ca, 0.0f,
                        8.2f, halo_r, sunset_hue ? 196 : 242, sunset_hue ? 112 : 176, 95);
    push_celestial_quad(s_sky_buf, &cnt, max_v, sun_x, sun_y, sun_z, -sa_ang, ca, 0.0f,
                        4.8f, 255, 252, 212, 255);

    float moon_x = px - ca * orbit_r;
    float moon_y = py - sa_ang * orbit_r;
    push_celestial_quad(s_sky_buf, &cnt, max_v, moon_x, moon_y, sun_z, sa_ang, -ca, 0.0f,
                        8.5f, 168, 192, 242, 48);
    push_celestial_quad(s_sky_buf, &cnt, max_v, moon_x, moon_y, sun_z, sa_ang, -ca, 0.0f,
                        4.2f, 232, 238, 252, 255);

    renderer_draw_3d_tris(r, s_sky_buf, cnt);

    /* 4. Thick 3D volumetric blocky Minecraft clouds drifting overhead */
    cnt = 0;
    float cloud_y = 104.0f;
    float cloud_h = 3.2f;
    uint8_t cr = (uint8_t)cz_clampf(sc->sky_brightness * sc->sky_tint[0] * 252.0f, 52.0f, 254.0f);
    uint8_t cg = (uint8_t)cz_clampf(sc->sky_brightness * sc->sky_tint[1] * 252.0f, 58.0f, 254.0f);
    uint8_t cb = (uint8_t)cz_clampf(sc->sky_brightness * sc->sky_tint[2] * 255.0f, 76.0f, 255.0f);
    float drift = fmodf(total_time * 1.1f, 200.0f);

    /* Snap cloud grid relative to player so clouds continuously blanket the sky */
    float base_x = floorf(px / 200.0f) * 200.0f;
    float base_z = floorf(pz / 200.0f) * 200.0f;

    for (int i = 0; i < 24; i++) {
        uint32_t h = (uint32_t)i * 747796405u + 2891336453u;
        float rx = fmodf((float)(h % 200) + drift, 200.0f);
        float rz = (float)((h >> 8) % 200);
        float cx = base_x + rx;
        float cz = base_z + rz;
        if (cx - px > 100.0f) cx -= 200.0f;
        if (cx - px < -100.0f) cx += 200.0f;
        if (cz - pz > 100.0f) cz -= 200.0f;
        if (cz - pz < -100.0f) cz += 200.0f;

        float cw = 12.0f + (float)((h >> 16) % 14);
        float cd = 8.0f + (float)((h >> 20) % 10);
        /* Main cloud slab + overlapping secondary lobe for classic Minecraft cloud silhouette */
        push_cloud_box(s_sky_buf, &cnt, max_v,
                       cx, cloud_y, cz,
                       cx + cw, cloud_y + cloud_h, cz + cd,
                       cr, cg, cb, 232);
        if ((i & 1) == 0) {
            push_cloud_box(s_sky_buf, &cnt, max_v,
                           cx + cw * 0.25f, cloud_y, cz - cd * 0.45f,
                           cx + cw * 0.85f, cloud_y + cloud_h, cz + cd * 0.65f,
                           cr, cg, cb, 232);
        }
    }

    /* Render 3D clouds with depth testing so undersides & sides occlude cleanly, then clear depth for terrain */
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    renderer_draw_3d_tris(r, s_sky_buf, cnt);
    glClear(GL_DEPTH_BUFFER_BIT);
}
