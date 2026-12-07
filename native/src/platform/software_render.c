#include "core/render_api.h"
#include "core/game.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern uint32_t *unkernel_fb_backbuffer(void);

#define SW_MAX_W 320
#define SW_MAX_H 240

struct Renderer {
    uint8_t atlas_rgba[ATLAS_W * ATLAS_H * 4];
    int render_distance;
    bool ao_enabled;
    float res_scale;
    RenderStats stats;

    int rw, rh;
    uint32_t color3d[SW_MAX_W * SW_MAX_H];
    float zbuf[SW_MAX_W * SW_MAX_H];

    Vec3 cam_pos;
    Vec3 cam_fwd;
    Vec3 cam_right;
    Vec3 cam_up;
    float tan_half_fov;
    float aspect;
};

static inline uint32_t pack_xrgb(uint8_t r, uint8_t g, uint8_t b) {
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static inline uint32_t blend_pixel(uint32_t dst, uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa) {
    if (sa == 0) return dst;
    if (sa == 255) return pack_xrgb(sr, sg, sb);
    uint32_t dr = (dst >> 16) & 0xFFu;
    uint32_t dg = (dst >> 8) & 0xFFu;
    uint32_t db = dst & 0xFFu;
    uint32_t a = sa;
    uint32_t inv = 255u - a;
    uint32_t r = (sr * a + dr * inv) / 255u;
    uint32_t g = (sg * a + dg * inv) / 255u;
    uint32_t b = (sb * a + db * inv) / 255u;
    return pack_xrgb((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

Renderer *renderer_create(void) {
    Renderer *r = (Renderer *)calloc(1, sizeof(Renderer));
    if (!r) return NULL;
    atlas_generate_rgba(r->atlas_rgba);
    r->render_distance = 3;
    r->ao_enabled = true;
    r->res_scale = 0.75f;
    r->rw = 240;
    r->rh = 180;
    return r;
}

void renderer_destroy(Renderer *r) {
    free(r);
}

void renderer_set_render_distance(Renderer *r, int radius_chunks) {
    if (r) r->render_distance = cz_clampi(radius_chunks, 2, 6);
}

void renderer_set_ao(Renderer *r, bool enabled) {
    if (r) r->ao_enabled = enabled;
}

void renderer_set_resolution_scale(Renderer *r, float scale) {
    if (r) r->res_scale = cz_clampf(scale, 0.5f, 1.0f);
}

void renderer_free_chunk_data(Renderer *r, Chunk *c) {
    (void)r;
    if (c) c->render_data = NULL;
}

RenderStats renderer_get_stats(const Renderer *r) {
    if (!r) {
        RenderStats empty = {0};
        return empty;
    }
    return r->stats;
}

uint32_t renderer_get_atlas_tex(const Renderer *r) {
    (void)r;
    return 0;
}

static void compute_sky_colors(float tod, float *zen_r, float *zen_g, float *zen_b,
                               float *hor_r, float *hor_g, float *hor_b,
                               float *sun_bright) {
    /* tod: 0.0=dawn, 0.25=noon, 0.5=dusk, 0.75=midnight */
    float angle = tod * 2.0f * (float)M_PI;
    float sun_h = sinf(angle); /* +1 noon, -1 midnight */
    float day = cz_clampf((sun_h + 0.2f) / 0.5f, 0.0f, 1.0f);
    float dusk = cz_clampf(1.0f - fabsf(sun_h) * 4.0f, 0.0f, 1.0f);

    *sun_bright = 0.18f + 0.82f * day;

    *zen_r = cz_lerpf(12.0f, 75.0f, day) + dusk * 45.0f;
    *zen_g = cz_lerpf(16.0f, 145.0f, day) + dusk * 20.0f;
    *zen_b = cz_lerpf(38.0f, 235.0f, day) - dusk * 20.0f;

    *hor_r = cz_lerpf(18.0f, 155.0f, day) + dusk * 85.0f;
    *hor_g = cz_lerpf(22.0f, 200.0f, day) + dusk * 35.0f;
    *hor_b = cz_lerpf(48.0f, 245.0f, day) - dusk * 40.0f;

    *zen_r = cz_clampf(*zen_r, 0.0f, 255.0f);
    *zen_g = cz_clampf(*zen_g, 0.0f, 255.0f);
    *zen_b = cz_clampf(*zen_b, 0.0f, 255.0f);
    *hor_r = cz_clampf(*hor_r, 0.0f, 255.0f);
    *hor_g = cz_clampf(*hor_g, 0.0f, 255.0f);
    *hor_b = cz_clampf(*hor_b, 0.0f, 255.0f);
}

void renderer_begin_frame(Renderer *r, GameState *gs) {
    if (!r) return;
    memset(&r->stats, 0, sizeof(r->stats));

    if (r->res_scale <= 0.55f) {
        r->rw = 160;
        r->rh = 120;
    } else if (r->res_scale <= 0.80f) {
        r->rw = 240;
        r->rh = 180;
    } else {
        r->rw = 320;
        r->rh = 240;
    }

    uint32_t *fb = unkernel_fb_backbuffer();
    if (gs && gs->world) {
        float zr, zg, zb, hr, hg, hb, sb;
        compute_sky_colors(gs->world->time_of_day, &zr, &zg, &zb, &hr, &hg, &hb, &sb);
        uint32_t c = pack_xrgb((uint8_t)hr, (uint8_t)hg, (uint8_t)hb);
        for (int i = 0; i < CZ_SCREEN_W * CZ_SCREEN_H; i++) fb[i] = c;
    } else {
        uint32_t c = pack_xrgb(18, 24, 38);
        for (int i = 0; i < CZ_SCREEN_W * CZ_SCREEN_H; i++) fb[i] = c;
    }
}

static inline BlockId fast_get_block(World *w, int32_t x, int32_t y, int32_t z,
                                     Chunk **cache_c, int32_t *cache_cx, int32_t *cache_cz) {
    if (y < 0 || y >= CHUNK_H) return BLOCK_AIR;
    int32_t cx = cz_div_floor(x, CHUNK_W);
    int32_t cz = cz_div_floor(z, CHUNK_D);
    if (!*cache_c || cx != *cache_cx || cz != *cache_cz) {
        *cache_cx = cx;
        *cache_cz = cz;
        *cache_c = world_get_chunk(w, cx, cz);
    }
    Chunk *c = *cache_c;
    if (!c || !c->generated) return BLOCK_AIR;
    int lx = x - cx * CHUNK_W;
    int lz = z - cz * CHUNK_D;
    return (BlockId)c->blocks[chunk_idx(lx, y, lz)];
}

static inline uint8_t fast_get_light(Chunk *c, int32_t cx, int32_t cz, int32_t x, int32_t y, int32_t z, World *w) {
    if (y < 0) return 0;
    if (y >= CHUNK_H) return 0xF0;
    int32_t ncx = cz_div_floor(x, CHUNK_W);
    int32_t ncz = cz_div_floor(z, CHUNK_D);
    if (ncx != cx || ncz != cz || !c) {
        return world_get_light(w, x, y, z);
    }
    int lx = x - cx * CHUNK_W;
    int lz = z - cz * CHUNK_D;
    return c->light[chunk_idx(lx, y, lz)];
}

static void sample_atlas(const uint8_t *atlas, uint8_t tile, float u, float v,
                         uint8_t *out_r, uint8_t *out_g, uint8_t *out_b, uint8_t *out_a) {
    int tx = (tile & 15) * ATLAS_TILE_PX;
    int ty = (tile >> 4) * ATLAS_TILE_PX;
    int px = cz_clampi((int)(u * 16.0f), 0, 15);
    int py = cz_clampi((int)(v * 16.0f), 0, 15);
    int idx = ((ty + py) * ATLAS_W + (tx + px)) * 4;
    *out_r = atlas[idx + 0];
    *out_g = atlas[idx + 1];
    *out_b = atlas[idx + 2];
    *out_a = atlas[idx + 3];
}

void renderer_render_world(Renderer *r, GameState *gs) {
    if (!r || !gs || !gs->world) return;

    World *w = gs->world;
    Player *p = &gs->player;

    float zr, zg, zb, hr, hg, hb, sun_bright;
    compute_sky_colors(w->time_of_day, &zr, &zg, &zb, &hr, &hg, &hb, &sun_bright);

    float cy = cosf(p->yaw), sy = sinf(p->yaw);
    float cp = cosf(p->pitch), sp = sinf(p->pitch);

    Vec3 fwd = { -sy * cp, sp, -cy * cp };
    Vec3 right = { cy, 0.0f, -sy };
    Vec3 up = {
        right.y * fwd.z - right.z * fwd.y,
        right.z * fwd.x - right.x * fwd.z,
        right.x * fwd.y - right.y * fwd.x
    };

    Vec3 eye = { p->x, p->y + p->eye_height, p->z };
    float fov_deg = p->sprinting ? 78.0f : 70.0f;
    float tan_half = tanf((fov_deg * 0.5f) * ((float)M_PI / 180.0f));
    float aspect = (float)r->rw / (float)r->rh;

    r->cam_pos = eye;
    r->cam_fwd = fwd;
    r->cam_right = right;
    r->cam_up = up;
    r->tan_half_fov = tan_half;
    r->aspect = aspect;

    float max_dist = (float)(r->render_distance * 16);
    if (max_dist > 48.0f) max_dist = 48.0f;

    const int rw = r->rw;
    const int rh = r->rh;
    const float inv_rw = 2.0f / (float)rw;
    const float inv_rh = 2.0f / (float)rh;

    for (int py = 0; py < rh; py++) {
        float ndc_y = 1.0f - ((float)py + 0.5f) * inv_rh;
        float sky_t = cz_clampf(ndc_y * 0.5f + 0.5f, 0.0f, 1.0f);
        float bg_r = cz_lerpf(hr, zr, sky_t);
        float bg_g = cz_lerpf(hg, zg, sky_t);
        float bg_b = cz_lerpf(hb, zb, sky_t);

        for (int px = 0; px < rw; px++) {
            float ndc_x = ((float)px + 0.5f) * inv_rw - 1.0f;

            float vx = fwd.x + right.x * (ndc_x * aspect * tan_half) + up.x * (ndc_y * tan_half);
            float vy = fwd.y + right.y * (ndc_x * aspect * tan_half) + up.y * (ndc_y * tan_half);
            float vz = fwd.z + right.z * (ndc_x * aspect * tan_half) + up.z * (ndc_y * tan_half);
            float inv_len = 1.0f / sqrtf(vx * vx + vy * vy + vz * vz);
            float dx = vx * inv_len;
            float dy = vy * inv_len;
            float dz = vz * inv_len;

            int32_t bx = cz_floori(eye.x);
            int32_t by = cz_floori(eye.y);
            int32_t bz = cz_floori(eye.z);

            int step_x = (dx >= 0.0f) ? 1 : -1;
            int step_y = (dy >= 0.0f) ? 1 : -1;
            int step_z = (dz >= 0.0f) ? 1 : -1;

            float t_delta_x = (fabsf(dx) > 1e-6f) ? fabsf(1.0f / dx) : 1e30f;
            float t_delta_y = (fabsf(dy) > 1e-6f) ? fabsf(1.0f / dy) : 1e30f;
            float t_delta_z = (fabsf(dz) > 1e-6f) ? fabsf(1.0f / dz) : 1e30f;

            float t_max_x = ((dx >= 0.0f) ? ((float)(bx + 1) - eye.x) : (eye.x - (float)bx)) * t_delta_x;
            float t_max_y = ((dy >= 0.0f) ? ((float)(by + 1) - eye.y) : (eye.y - (float)by)) * t_delta_y;
            float t_max_z = ((dz >= 0.0f) ? ((float)(bz + 1) - eye.z) : (eye.z - (float)bz)) * t_delta_z;

            Chunk *cache_c = NULL;
            int32_t cache_cx = 0x7FFFFFFF, cache_cz = 0x7FFFFFFF;

            float t = 0.0f;
            int hit_axis = 0; /* 0=x, 1=y, 2=z */
            int nx = 0, ny = 0, nz = 0;
            BlockId hit_blk = BLOCK_AIR;
            bool in_water_hit = false;

            while (t < max_dist) {
                if (t_max_x < t_max_y) {
                    if (t_max_x < t_max_z) {
                        t = t_max_x;
                        t_max_x += t_delta_x;
                        bx += step_x;
                        hit_axis = 0;
                        nx = -step_x; ny = 0; nz = 0;
                    } else {
                        t = t_max_z;
                        t_max_z += t_delta_z;
                        bz += step_z;
                        hit_axis = 2;
                        nx = 0; ny = 0; nz = -step_z;
                    }
                } else {
                    if (t_max_y < t_max_z) {
                        t = t_max_y;
                        t_max_y += t_delta_y;
                        by += step_y;
                        hit_axis = 1;
                        nx = 0; ny = -step_y; nz = 0;
                    } else {
                        t = t_max_z;
                        t_max_z += t_delta_z;
                        bz += step_z;
                        hit_axis = 2;
                        nx = 0; ny = 0; nz = -step_z;
                    }
                }

                if (by < 0) break;
                if (by >= CHUNK_H) {
                    if (dy >= 0.0f) break;
                    continue;
                }

                BlockId blk = fast_get_block(w, bx, by, bz, &cache_c, &cache_cx, &cache_cz);
                if (blk == BLOCK_AIR) continue;
                if (blk == BLOCK_WATER) {
                    in_water_hit = true;
                    continue;
                }
                hit_blk = blk;
                break;
            }

            int idx = py * rw + px;
            if (hit_blk == BLOCK_AIR) {
                float fr = bg_r, fg = bg_g, fb_c = bg_b;
                if (in_water_hit) {
                    fr = fr * 0.45f + 24.0f * 0.55f;
                    fg = fg * 0.45f + 78.0f * 0.55f;
                    fb_c = fb_c * 0.45f + 165.0f * 0.55f;
                }
                if (p->head_underwater) {
                    fr = fr * 0.5f + 16.0f * 0.5f;
                    fg = fg * 0.5f + 56.0f * 0.5f;
                    fb_c = fb_c * 0.5f + 138.0f * 0.5f;
                }
                r->color3d[idx] = pack_xrgb((uint8_t)fr, (uint8_t)fg, (uint8_t)fb_c);
                r->zbuf[idx] = max_dist;
                continue;
            }

            float hx = eye.x + dx * t;
            float hy = eye.y + dy * t;
            float hz = eye.z + dz * t;

            float u = 0.0f, v = 0.0f;
            if (hit_axis == 0) {
                u = hz - (float)bz;
                v = 1.0f - (hy - (float)by);
            } else if (hit_axis == 1) {
                u = hx - (float)bx;
                v = hz - (float)bz;
            } else {
                u = hx - (float)bx;
                v = 1.0f - (hy - (float)by);
            }
            u = cz_clampf(u, 0.0f, 0.999f);
            v = cz_clampf(v, 0.0f, 0.999f);

            const BlockDef *def = block_get_def(hit_blk);
            uint8_t tile = def->tile_side;
            if (ny > 0) tile = def->tile_top;
            else if (ny < 0) tile = def->tile_bottom;

            uint8_t tr, tg, tb, ta;
            sample_atlas(r->atlas_rgba, tile, u, v, &tr, &tg, &tb, &ta);

            float face_shade = 0.78f;
            if (ny > 0) face_shade = 1.0f;
            else if (ny < 0) face_shade = 0.55f;
            else if (nx != 0) face_shade = 0.72f;

            uint8_t packed_l = fast_get_light(cache_c, cache_cx, cache_cz, bx + nx, by + ny, bz + nz, w);
            float sky_l = (float)light_get_sky(packed_l) / 15.0f;
            float blk_l = (float)light_get_block(packed_l) / 15.0f;
            float light = fmaxf(sky_l * sun_bright, blk_l);
            light = cz_clampf(0.14f + 0.86f * light, 0.14f, 1.0f) * face_shade;

            float cr = (float)tr * light;
            float cg = (float)tg * light;
            float cb = (float)tb * light;

            /* Block selection outline */
            if (p->target.hit && bx == p->target.bx && by == p->target.by && bz == p->target.bz) {
                if (u < 0.05f || u > 0.95f || v < 0.05f || v > 0.95f) {
                    cr *= 0.25f;
                    cg *= 0.25f;
                    cb *= 0.25f;
                }
            }

            if (in_water_hit) {
                cr = cr * 0.55f + 24.0f * 0.45f;
                cg = cg * 0.55f + 78.0f * 0.45f;
                cb = cb * 0.55f + 165.0f * 0.45f;
            }

            float fog = cz_clampf((t - max_dist * 0.6f) / (max_dist * 0.4f), 0.0f, 1.0f);
            cr = cz_lerpf(cr, hr, fog);
            cg = cz_lerpf(cg, hg, fog);
            cb = cz_lerpf(cb, hb, fog);

            if (p->head_underwater) {
                cr = cr * 0.55f + 16.0f * 0.45f;
                cg = cg * 0.55f + 56.0f * 0.45f;
                cb = cb * 0.55f + 138.0f * 0.45f;
            }

            r->color3d[idx] = pack_xrgb((uint8_t)cz_clampf(cr, 0.0f, 255.0f),
                                        (uint8_t)cz_clampf(cg, 0.0f, 255.0f),
                                        (uint8_t)cz_clampf(cb, 0.0f, 255.0f));
            r->zbuf[idx] = t;
            r->stats.triangles_drawn += 2;
        }
    }

    /* Project active mobs, dropped items, and particles into z-buffered color3d */
    extern void entity_render_all(Renderer *r, GameState *gs);
    entity_render_all(r, gs);

    /* Upscale color3d (rw x rh) to 640x480 backbuffer */
    uint32_t *fb = unkernel_fb_backbuffer();
    for (int y = 0; y < CZ_SCREEN_H; y++) {
        int sy = (y * rh) / CZ_SCREEN_H;
        const uint32_t *src = &r->color3d[sy * rw];
        uint32_t *dst = &fb[y * CZ_SCREEN_W];
        for (int x = 0; x < CZ_SCREEN_W; x++) {
            dst[x] = src[(x * rw) / CZ_SCREEN_W];
        }
    }
}

void renderer_end_frame(Renderer *r) {
    (void)r;
}

/* Called by entity_render.c */
typedef struct {
    float x, y, z;
    float u, v;
    uint8_t r, g, b, a;
} RenderVert3D;

void renderer_draw_3d_tris(Renderer *r, const RenderVert3D *verts, int vert_count) {
    if (!r || !verts || vert_count < 3) return;
    /* Lightweight centroid projection for mobs/items/particles in software mode */
    for (int i = 0; i + 2 < vert_count; i += 3) {
        Vec3 c = {
            (verts[i].x + verts[i + 1].x + verts[i + 2].x) / 3.0f,
            (verts[i].y + verts[i + 1].y + verts[i + 2].y) / 3.0f,
            (verts[i].z + verts[i + 1].z + verts[i + 2].z) / 3.0f
        };
        Vec3 rel = vec3_sub(c, r->cam_pos);
        float z = vec3_dot(rel, r->cam_fwd);
        if (z <= 0.15f || z >= 48.0f) continue;

        float sx = vec3_dot(rel, r->cam_right) / (z * r->aspect * r->tan_half_fov);
        float sy = vec3_dot(rel, r->cam_up) / (z * r->tan_half_fov);
        int px = (int)((sx * 0.5f + 0.5f) * (float)r->rw);
        int py = (int)((0.5f - sy * 0.5f) * (float)r->rh);

        int rad = cz_clampi((int)(6.0f / z), 1, 8);
        uint32_t col = pack_xrgb(verts[i].r, verts[i].g, verts[i].b);
        for (int dy = -rad; dy <= rad; dy++) {
            int yy = py + dy;
            if (yy < 0 || yy >= r->rh) continue;
            for (int dx = -rad; dx <= rad; dx++) {
                int xx = px + dx;
                if (xx < 0 || xx >= r->rw) continue;
                int idx = yy * r->rw + xx;
                if (z < r->zbuf[idx]) {
                    r->zbuf[idx] = z;
                    r->color3d[idx] = col;
                }
            }
        }
    }
}

/* =========================================================================
 * 2D UI & HUD Rendering
 * ========================================================================= */

void renderer_begin_2d(Renderer *r) {
    (void)r;
}

void renderer_draw_rect(Renderer *r, float x, float y, float w, float h,
                        uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
    (void)r;
    if (ca == 0) return;
    int x0 = cz_clampi((int)x, 0, CZ_SCREEN_W);
    int y0 = cz_clampi((int)y, 0, CZ_SCREEN_H);
    int x1 = cz_clampi((int)(x + w), 0, CZ_SCREEN_W);
    int y1 = cz_clampi((int)(y + h), 0, CZ_SCREEN_H);
    uint32_t *fb = unkernel_fb_backbuffer();

    for (int py = y0; py < y1; py++) {
        uint32_t *row = &fb[py * CZ_SCREEN_W];
        for (int px = x0; px < x1; px++) {
            row[px] = blend_pixel(row[px], cr, cg, cb, ca);
        }
    }
}

void renderer_draw_atlas_tile(Renderer *r, float x, float y, float w, float h,
                              uint8_t tile, uint8_t tint_r, uint8_t tint_g,
                              uint8_t tint_b, uint8_t tint_a) {
    if (!r || tint_a == 0 || w <= 0.0f || h <= 0.0f) return;
    int x0 = cz_clampi((int)x, 0, CZ_SCREEN_W);
    int y0 = cz_clampi((int)y, 0, CZ_SCREEN_H);
    int x1 = cz_clampi((int)(x + w), 0, CZ_SCREEN_W);
    int y1 = cz_clampi((int)(y + h), 0, CZ_SCREEN_H);

    int tx = (tile & 15) * ATLAS_TILE_PX;
    int ty = (tile >> 4) * ATLAS_TILE_PX;
    uint32_t *fb = unkernel_fb_backbuffer();

    for (int py = y0; py < y1; py++) {
        int v = (int)(((float)(py - y) / h) * 16.0f);
        v = cz_clampi(v, 0, 15);
        uint32_t *row = &fb[py * CZ_SCREEN_W];
        for (int px = x0; px < x1; px++) {
            int u = (int)(((float)(px - x) / w) * 16.0f);
            u = cz_clampi(u, 0, 15);
            int idx = ((ty + v) * ATLAS_W + (tx + u)) * 4;
            uint8_t sr = (uint8_t)((r->atlas_rgba[idx + 0] * tint_r) / 255);
            uint8_t sg = (uint8_t)((r->atlas_rgba[idx + 1] * tint_g) / 255);
            uint8_t sb = (uint8_t)((r->atlas_rgba[idx + 2] * tint_b) / 255);
            uint8_t sa = (uint8_t)((r->atlas_rgba[idx + 3] * tint_a) / 255);
            row[px] = blend_pixel(row[px], sr, sg, sb, sa);
        }
    }
}

void renderer_end_2d(Renderer *r) {
    (void)r;
}
