#include "core/render_api.h"
#include "render/sky.h"
#include "core/game.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern uint32_t *unkernel_fb_backbuffer(void);
extern void entity_render_all(Renderer *r, const GameState *gs, float sky_brightness);

/* 128x96 = exact 5x5 upscale to 640x480 (12,288 rays/frame, zero divisions) */
#define SW_W 128
#define SW_H 96
#define SW_SCALE 5
#define FP_ONE 65536

struct Renderer {
    uint8_t atlas_rgba[ATLAS_W * ATLAS_H * 4];
    int render_distance;
    bool ao_enabled;
    float res_scale;
    RenderStats stats;
    uint32_t color3d[SW_W * SW_H];
    float zbuf[SW_W * SW_H];
    Vec3 cam_pos, cam_fwd, cam_right, cam_up;
    float tan_half_fov, aspect;
};

static inline uint32_t pack_xrgb(uint8_t r, uint8_t g, uint8_t b) {
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static inline uint32_t blend_pixel(uint32_t dst, uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa) {
    if (sa == 0) return dst;
    if (sa == 255) return pack_xrgb(sr, sg, sb);
    uint32_t inv = 255u - sa;
    return pack_xrgb(
        (uint8_t)((sr * sa + ((dst >> 16) & 0xFFu) * inv) >> 8),
        (uint8_t)((sg * sa + ((dst >> 8) & 0xFFu) * inv) >> 8),
        (uint8_t)((sb * sa + (dst & 0xFFu) * inv) >> 8));
}

Renderer *renderer_create(void) {
    Renderer *r = (Renderer *)calloc(1, sizeof(Renderer));
    if (!r) return NULL;
    atlas_generate_rgba(r->atlas_rgba);
    r->render_distance = 2;
    r->ao_enabled = true;
    r->res_scale = 1.0f;
    return r;
}

void renderer_destroy(Renderer *r) { free(r); }
void renderer_set_render_distance(Renderer *r, int rad) { if (r) r->render_distance = cz_clampi(rad, 2, 3); }
void renderer_set_ao(Renderer *r, bool en) { if (r) r->ao_enabled = en; }
void renderer_set_resolution_scale(Renderer *r, float s) { if (r) r->res_scale = cz_clampf(s, 0.5f, 1.0f); }
void renderer_free_chunk_data(Renderer *r, Chunk *c) { (void)r; if (c) c->render_data = NULL; }
RenderStats renderer_get_stats(const Renderer *r) { RenderStats e = {0}; return r ? r->stats : e; }
uint32_t renderer_get_atlas_tex(const Renderer *r) { (void)r; return 0; }

static void compute_sky_colors(float tod, int *zr, int *zg, int *zb,
                               int *hr, int *hg, int *hb, float *sun_bright) {
    float sun_h = sinf(tod * 2.0f * (float)M_PI);
    float day = cz_clampf((sun_h + 0.2f) / 0.5f, 0.0f, 1.0f);
    float dusk = cz_clampf(1.0f - fabsf(sun_h) * 4.0f, 0.0f, 1.0f);
    *sun_bright = 0.20f + 0.80f * day;
    *zr = cz_clampi((int)(cz_lerpf(12.0f, 75.0f, day) + dusk * 45.0f), 0, 255);
    *zg = cz_clampi((int)(cz_lerpf(16.0f, 145.0f, day) + dusk * 20.0f), 0, 255);
    *zb = cz_clampi((int)(cz_lerpf(38.0f, 235.0f, day) - dusk * 20.0f), 0, 255);
    *hr = cz_clampi((int)(cz_lerpf(18.0f, 155.0f, day) + dusk * 85.0f), 0, 255);
    *hg = cz_clampi((int)(cz_lerpf(22.0f, 200.0f, day) + dusk * 35.0f), 0, 255);
    *hb = cz_clampi((int)(cz_lerpf(48.0f, 245.0f, day) - dusk * 40.0f), 0, 255);
}

void renderer_begin_frame(Renderer *r, GameState *gs) {
    if (!r) return;
    memset(&r->stats, 0, sizeof(r->stats));
    if (gs && gs->settings.render_distance > 2) gs->settings.render_distance = 2;
    if (gs && gs->world && gs->ui.screen != SCREEN_TITLE && gs->ui.screen != SCREEN_NEW_WORLD) return;
    uint32_t *fb = unkernel_fb_backbuffer();
    uint32_t c = pack_xrgb(18, 24, 38);
    for (int i = 0; i < CZ_SCREEN_W * CZ_SCREEN_H; i++) fb[i] = c;
}

static inline void draw_quad(uint32_t *fb, int x0, int y0, int w, int h, uint32_t col) {
    int x1 = cz_clampi(x0 + w, 0, CZ_SCREEN_W), y1 = cz_clampi(y0 + h, 0, CZ_SCREEN_H);
    x0 = cz_clampi(x0, 0, CZ_SCREEN_W);
    y0 = cz_clampi(y0, 0, CZ_SCREEN_H);
    for (int y = y0; y < y1; y++) {
        uint32_t *row = &fb[y * CZ_SCREEN_W];
        for (int x = x0; x < x1; x++) row[x] = col;
    }
}

static void draw_first_person_hand(Renderer *r, const GameState *gs) {
    const Player *p = &gs->player;
    uint32_t *fb = unkernel_fb_backbuffer();
    float spd = sqrtf(p->vx * p->vx + p->vz * p->vz);
    float bob_amp = p->on_ground ? cz_clampf(spd * 0.15f, 0.0f, 1.0f) : 0.0f;
    float swing = (p->swing_timer > 0.0f) ? sinf(p->swing_timer * (float)M_PI) : 0.0f;

    int bx = 486 + (int)(cosf(gs->total_time * 7.0f) * 7.0f * bob_amp) - (int)(swing * 44.0f);
    int by = 350 + (int)(fabsf(sinf(gs->total_time * 7.0f)) * 9.0f * bob_amp) + (int)(swing * 26.0f);

    uint32_t skin_top = pack_xrgb(228, 182, 144), skin_f = pack_xrgb(206, 158, 120), skin_s = pack_xrgb(176, 128, 94);
    uint32_t slv_t = pack_xrgb(46, 158, 174), slv_s = pack_xrgb(32, 118, 134);

    for (int row = 0; row < 140; row++) {
        int y = by + row;
        if (y < 0 || y >= CZ_SCREEN_H) continue;
        int xs = bx + (row * 44) / 140;
        bool slv = (row > 82);
        uint32_t *dst = &fb[y * CZ_SCREEN_W];
        for (int dx = 0; dx < 70; dx++) {
            int x = xs + dx;
            if ((unsigned)x < CZ_SCREEN_W) {
                dst[x] = (dx < 16) ? (slv ? slv_s : skin_s) : ((row < 12) ? (slv ? slv_t : skin_top) : (slv ? slv_t : skin_f));
            }
        }
    }

    ItemStack held = p->inv.slots[p->inv.selected_hotbar];
    if (held.id == ITEM_NONE || held.count == 0) return;
    const ItemDef *idef = item_get_def(held.id);
    if (!idef) return;

    if (idef->places_block != BLOCK_AIR) {
        const BlockDef *bdef = block_get_def(idef->places_block);
        int hx = bx - 24, hy = by - 46, sz = 48;
        int txt = (bdef->tile_top & 15) * 16, tyt = (bdef->tile_top >> 4) * 16;
        int txs = (bdef->tile_side & 15) * 16, tys = (bdef->tile_side >> 4) * 16;
        for (int py = 0; py < sz / 2; py++) {
            int y = hy + py;
            if ((unsigned)y >= CZ_SCREEN_H) continue;
            int half = (py < sz / 4) ? (py * 2 + 1) : ((sz / 2 - py) * 2);
            for (int dx = -half; dx <= half; dx++) {
                int x = hx + sz / 2 + dx;
                if ((unsigned)x >= CZ_SCREEN_W) continue;
                int idx = ((tyt + cz_clampi((py * 32) / sz, 0, 15)) * ATLAS_W + txt + cz_clampi(((dx + sz / 2) * 16) / sz, 0, 15)) * 4;
                if (r->atlas_rgba[idx + 3] > 32) fb[y * CZ_SCREEN_W + x] = pack_xrgb(r->atlas_rgba[idx], r->atlas_rgba[idx + 1], r->atlas_rgba[idx + 2]);
            }
        }
        for (int py = 0; py < sz; py++) {
            int v = (py * 16) / sz;
            for (int px = 0; px < sz / 2; px++) {
                int idx = ((tys + v) * ATLAS_W + txs + (px * 32) / sz) * 4;
                if (r->atlas_rgba[idx + 3] <= 32) continue;
                int lx = hx + px, ly = hy + sz / 4 + py + (px / 2);
                if ((unsigned)lx < CZ_SCREEN_W && (unsigned)ly < CZ_SCREEN_H) {
                    fb[ly * CZ_SCREEN_W + lx] = pack_xrgb((r->atlas_rgba[idx] * 210) >> 8, (r->atlas_rgba[idx + 1] * 210) >> 8, (r->atlas_rgba[idx + 2] * 210) >> 8);
                }
                int rx = hx + sz / 2 + px, ry = hy + sz / 2 + py - (px / 2);
                if ((unsigned)rx < CZ_SCREEN_W && (unsigned)ry < CZ_SCREEN_H) {
                    fb[ry * CZ_SCREEN_W + rx] = pack_xrgb((r->atlas_rgba[idx] * 174) >> 8, (r->atlas_rgba[idx + 1] * 174) >> 8, (r->atlas_rgba[idx + 2] * 174) >> 8);
                }
            }
        }
    } else {
        int tx = (idef->icon_tile & 15) * 16, ty = (idef->icon_tile >> 4) * 16;
        int ox = bx - 16, oy = by - 36;
        for (int py = 0; py < 16; py++) {
            for (int px = 0; px < 16; px++) {
                int idx = ((ty + py) * ATLAS_W + (tx + px)) * 4;
                if (r->atlas_rgba[idx + 3] < 64) continue;
                uint8_t cr = r->atlas_rgba[idx], cg = r->atlas_rgba[idx + 1], cb = r->atlas_rgba[idx + 2];
                draw_quad(fb, ox + px * 3 + 2, oy + py * 3 + 2, 3, 3, pack_xrgb(cr >> 1, cg >> 1, cb >> 1));
                draw_quad(fb, ox + px * 3, oy + py * 3, 3, 3, pack_xrgb(cr, cg, cb));
            }
        }
    }
}

void renderer_render_world(Renderer *r, GameState *gs) {
    if (!r || !gs || !gs->world) return;
    World *w = gs->world;
    Player *p = &gs->player;

    int zr, zg, zb, hr, hg, hb;
    float sun_bright;
    SkyColors sky = {.fog_start_ratio = 14.0f / 24.0f, .fog_end_ratio = 1.0f};
    if (sky_dimension_colors(w->dimension, &sky)) {
        zr = (int)(sky.zenith[0] * 255.0f);
        zg = (int)(sky.zenith[1] * 255.0f);
        zb = (int)(sky.zenith[2] * 255.0f);
        hr = (int)(sky.horizon[0] * 255.0f);
        hg = (int)(sky.horizon[1] * 255.0f);
        hb = (int)(sky.horizon[2] * 255.0f);
        sun_bright = sky.sky_brightness;
    } else {
        compute_sky_colors(w->time_of_day, &zr, &zg, &zb, &hr, &hg, &hb, &sun_bright);
    }

    float cy = cosf(p->yaw), sy = sinf(p->yaw);
    float cp = cosf(p->pitch), sp = sinf(p->pitch);
    Vec3 fwd = { sy * cp, sp, -cy * cp };
    Vec3 right = { cy, 0.0f, sy };
    Vec3 up = { right.y * fwd.z - right.z * fwd.y, right.z * fwd.x - right.x * fwd.z, right.x * fwd.y - right.y * fwd.x };
    Vec3 eye = { p->x, p->y + p->eye_height, p->z };

    float tan_half = tanf(((p->sprinting ? 78.0f : 70.0f) * 0.5f) * ((float)M_PI / 180.0f));
    float aspect = (float)SW_W / (float)SW_H;
    r->cam_pos = eye; r->cam_fwd = fwd; r->cam_right = right; r->cam_up = up;
    r->tan_half_fov = tan_half; r->aspect = aspect;

    /* Precompute per-column and per-row ray offset tables */
    Vec3 col_off[SW_W], row_off[SW_H];
    for (int px = 0; px < SW_W; px++) {
        float s = (((float)px + 0.5f) * (2.0f / SW_W) - 1.0f) * aspect * tan_half;
        col_off[px] = (Vec3){ right.x * s, right.y * s, right.z * s };
    }
    for (int py = 0; py < SW_H; py++) {
        float s = (1.0f - ((float)py + 0.5f) * (2.0f / SW_H)) * tan_half;
        row_off[py] = (Vec3){ up.x * s, up.y * s, up.z * s };
    }

    const float max_dist = 24.0f * sky.fog_end_ratio;
    const int32_t max_dist_fp = (int32_t)(max_dist * FP_ONE);
    const int32_t fog_start_fp = (int32_t)(24.0f * sky.fog_start_ratio * FP_ONE);
    const int fog_step = (max_dist_fp - fog_start_fp) >> 8;
    const int sun_b_fp = (int)(sun_bright * 256.0f);
    const int ambient = (int)(sky.ambient * 255.0f);
    const int tint_r = (int)(sky.sky_tint[0] * 256.0f);
    const int tint_g = (int)(sky.sky_tint[1] * 256.0f);
    const int tint_b = (int)(sky.sky_tint[2] * 256.0f);

    const int32_t eye_bx = cz_floori(eye.x), eye_by = cz_floori(eye.y), eye_bz = cz_floori(eye.z);
    const int32_t eye_x_fp = (int32_t)(eye.x * FP_ONE);
    const int32_t eye_y_fp = (int32_t)(eye.y * FP_ONE);
    const int32_t eye_z_fp = (int32_t)(eye.z * FP_ONE);
    const float fx_lo = eye.x - (float)eye_bx, fx_hi = (float)(eye_bx + 1) - eye.x;
    const float fy_lo = eye.y - (float)eye_by, fy_hi = (float)(eye_by + 1) - eye.y;
    const float fz_lo = eye.z - (float)eye_bz, fz_hi = (float)(eye_bz + 1) - eye.z;

    const int32_t start_cx = eye_bx >> 4, start_cz = eye_bz >> 4;
    const int start_lx = eye_bx & 15, start_lz = eye_bz & 15;
    Chunk *start_chunk = world_get_chunk(w, start_cx, start_cz);

    for (int py = 0; py < SW_H; py++) {
        int sky_fp = cz_clampi((int)((1.0f - ((float)py + 0.5f) / SW_H) * 256.0f), 0, 256);
        if (sky.sunless) {
            /* Anchor the glow to the world horizon, including below floating terrain. */
            sky_fp = cz_clampi((int)(fabsf(fwd.y + row_off[py].y) * 392.0f), 0, 256);
        }
        int bg_r = hr + (((zr - hr) * sky_fp) >> 8);
        int bg_g = hg + (((zg - hg) * sky_fp) >> 8);
        int bg_b = hb + (((zb - hb) * sky_fp) >> 8);
        Vec3 base_v = { fwd.x + row_off[py].x, fwd.y + row_off[py].y, fwd.z + row_off[py].z };

        uint32_t *row_col = &r->color3d[py * SW_W];
        float *row_z = &r->zbuf[py * SW_W];

        for (int px = 0; px < SW_W; px++) {
            float vx = base_v.x + col_off[px].x;
            float vy = base_v.y + col_off[px].y;
            float vz = base_v.z + col_off[px].z;
            float inv_len = 1.0f / sqrtf(vx * vx + vy * vy + vz * vz);
            float dx = vx * inv_len, dy = vy * inv_len, dz = vz * inv_len;

            if (eye_by >= CHUNK_H && dy >= 0.0f) {
                row_col[px] = pack_xrgb((uint8_t)bg_r, (uint8_t)bg_g, (uint8_t)bg_b);
                row_z[px] = max_dist;
                continue;
            }

            /* Q16.16 fixed-point DDA setup */
            int step_x = (dx >= 0.0f) ? 1 : -1;
            int step_y = (dy >= 0.0f) ? 1 : -1;
            int step_z = (dz >= 0.0f) ? 1 : -1;

            float fdx = (fabsf(dx) > 1e-5f) ? fabsf(1.0f / dx) : 256.0f;
            float fdy = (fabsf(dy) > 1e-5f) ? fabsf(1.0f / dy) : 256.0f;
            float fdz = (fabsf(dz) > 1e-5f) ? fabsf(1.0f / dz) : 256.0f;
            if (fdx > 256.0f) fdx = 256.0f;
            if (fdy > 256.0f) fdy = 256.0f;
            if (fdz > 256.0f) fdz = 256.0f;

            int32_t td_x = (int32_t)(fdx * FP_ONE);
            int32_t td_y = (int32_t)(fdy * FP_ONE);
            int32_t td_z = (int32_t)(fdz * FP_ONE);
            int32_t tm_x = (int32_t)(((dx >= 0.0f) ? fx_hi : fx_lo) * fdx * FP_ONE);
            int32_t tm_y = (int32_t)(((dy >= 0.0f) ? fy_hi : fy_lo) * fdy * FP_ONE);
            int32_t tm_z = (int32_t)(((dz >= 0.0f) ? fz_hi : fz_lo) * fdz * FP_ONE);
            int32_t dx_fp = (int32_t)(dx * FP_ONE), dy_fp = (int32_t)(dy * FP_ONE), dz_fp = (int32_t)(dz * FP_ONE);

            int32_t by = eye_by, cx = start_cx, cz = start_cz;
            int lx = start_lx, lz = start_lz;
            Chunk *c = start_chunk;
            const uint8_t *blocks = (c && c->generated) ? c->blocks : NULL;
            int c_max_y = c ? c->max_y : 0;

            int32_t t_fp = 0;
            int hit_axis = 0, nx = 0, ny = 0, nz = 0;
            BlockId hit_blk = BLOCK_AIR;
            int hit_tu = 0, hit_tv = 0, hit_cr = 0, hit_cg = 0, hit_cb = 0;
            bool in_water = false;

            /* The eye can be inside a door voxel without touching its panel. */
            bool check_eye = blocks && (unsigned)by < CHUNK_H &&
                             blocks[chunk_idx(lx, by, lz)] == BLOCK_DOOR;
            while (t_fp < max_dist_fp) {
                if (check_eye) {
                    check_eye = false;
                } else if (tm_x < tm_y) {
                    if (tm_x < tm_z) {
                        t_fp = tm_x; tm_x += td_x; lx += step_x; hit_axis = 0; nx = -step_x; ny = 0; nz = 0;
                        if ((unsigned)lx >= 16u) {
                            cx += (lx >> 4); lx &= 15;
                            c = world_get_chunk(w, cx, cz);
                            blocks = (c && c->generated) ? c->blocks : NULL;
                            c_max_y = c ? c->max_y : 0;
                        }
                    } else {
                        t_fp = tm_z; tm_z += td_z; lz += step_z; hit_axis = 2; nx = 0; ny = 0; nz = -step_z;
                        if ((unsigned)lz >= 16u) {
                            cz += (lz >> 4); lz &= 15;
                            c = world_get_chunk(w, cx, cz);
                            blocks = (c && c->generated) ? c->blocks : NULL;
                            c_max_y = c ? c->max_y : 0;
                        }
                    }
                } else {
                    if (tm_y < tm_z) {
                        t_fp = tm_y; tm_y += td_y; by += step_y; hit_axis = 1; nx = 0; ny = -step_y; nz = 0;
                    } else {
                        t_fp = tm_z; tm_z += td_z; lz += step_z; hit_axis = 2; nx = 0; ny = 0; nz = -step_z;
                        if ((unsigned)lz >= 16u) {
                            cz += (lz >> 4); lz &= 15;
                            c = world_get_chunk(w, cx, cz);
                            blocks = (c && c->generated) ? c->blocks : NULL;
                            c_max_y = c ? c->max_y : 0;
                        }
                    }
                }

                if (by < 0) break;
                if (by >= CHUNK_H) { if (dy_fp >= 0) break; continue; }
                if (!blocks || by > c_max_y) {
                    if (dy_fp > 16384 && by > c_max_y + 12) break;
                    continue;
                }

                BlockId blk = (BlockId)blocks[(by << 8) | (lz << 4) | lx];
                if (blk == BLOCK_AIR) continue;
                if (blk == BLOCK_WATER) { in_water = true; continue; }

                uint8_t door_meta = 0;
                if (blk == BLOCK_DOOR) {
                    door_meta = c->meta[chunk_idx(lx, by, lz)];
                    AABB panel = door_box(cx * CHUNK_W + lx, by, cz * CHUNK_D + lz, door_meta);
                    float distance;
                    int axis = -1;
                    if (!ray_aabb_intersect(eye, (Vec3){dx, dy, dz}, panel, max_dist, &distance, &axis) ||
                        axis < 0) continue;
                    t_fp = (int32_t)(distance * FP_ONE);
                    hit_axis = axis;
                    nx = axis == 0 ? -step_x : 0;
                    ny = axis == 1 ? -step_y : 0;
                    nz = axis == 2 ? -step_z : 0;
                }

                int32_t t_q12 = t_fp >> 4;
                int32_t hx = eye_x_fp + (int32_t)(((int64_t)dx_fp * t_q12) >> 12);
                int32_t hy = eye_y_fp + (int32_t)(((int64_t)dy_fp * t_q12) >> 12);
                int32_t hz = eye_z_fp + (int32_t)(((int64_t)dz_fp * t_q12) >> 12);

                int tu, tv;
                if (hit_axis == 0) { tu = (hz >> 12) & 15; tv = 15 - ((hy >> 12) & 15); }
                else if (hit_axis == 1) { tu = (hx >> 12) & 15; tv = (hz >> 12) & 15; }
                else { tu = (hx >> 12) & 15; tv = 15 - ((hy >> 12) & 15); }

                const BlockDef *def = block_get_def(blk);
                uint8_t tile = (ny > 0) ? def->tile_top : ((ny < 0) ? def->tile_bottom : def->tile_side);
                if (blk == BLOCK_DOOR) {
                    const int16_t *b = door_bounds(door_meta);
                    bool along_z = b[3] - b[1] == 16;
                    tile = 22;
                    if (hit_axis == (along_z ? 0 : 2)) {
                        tile = (door_meta & 8) ? 75 : 74;
                        if ((b[0] == 0 && b[1] == 0) != ((door_meta & 4) != 0)) tu = 15 - tu;
                    }
                }
                int aidx = ((((tile >> 4) * 16) + tv) * ATLAS_W + (((tile & 15) * 16) + tu)) * 4;
                if (def->transparent && r->atlas_rgba[aidx + 3] < 128) continue;

                hit_blk = blk; hit_tu = tu; hit_tv = tv;
                hit_cr = r->atlas_rgba[aidx]; hit_cg = r->atlas_rgba[aidx + 1]; hit_cb = r->atlas_rgba[aidx + 2];
                break;
            }

            if (hit_blk == BLOCK_AIR) {
                int fr = bg_r, fg = bg_g, fb_c = bg_b;
                if (in_water) { fr = (fr + 24) >> 1; fg = (fg + 78) >> 1; fb_c = (fb_c + 165) >> 1; }
                if (p->head_underwater) { fr = (fr + 16) >> 1; fg = (fg + 56) >> 1; fb_c = (fb_c + 138) >> 1; }
                row_col[px] = pack_xrgb((uint8_t)fr, (uint8_t)fg, (uint8_t)fb_c);
                row_z[px] = max_dist;
                continue;
            }

            int face_fp = (ny > 0) ? 256 : ((ny < 0) ? 140 : ((nx != 0) ? 184 : 205));
            int32_t bx_w = cx * CHUNK_W + lx, bz_w = cz * CHUNK_D + lz;
            int lnx = lx + nx, lny = by + ny, lnz = lz + nz;
            uint8_t packed_l = 0xF0;
            if ((unsigned)lny < CHUNK_H) {
                if ((unsigned)lnx < 16u && (unsigned)lnz < 16u && c) packed_l = c->light[(lny << 8) | (lnz << 4) | lnx];
                else packed_l = world_get_light(w, bx_w + nx, lny, bz_w + nz);
            }
            int sky_l = ((packed_l >> 4) * 17 * sun_b_fp) >> 8;
            if (sky_l < ambient) sky_l = ambient;
            int blk_l = (packed_l & 0x0F) * 17;
            int l_fp = 44 + ((((sky_l > blk_l) ? sky_l : blk_l) * 212) >> 8);
            int shade_fp = (l_fp * face_fp) >> 8;

            int cr = (hit_cr * shade_fp) >> 8;
            int cg = (hit_cg * shade_fp) >> 8;
            int cb = (hit_cb * shade_fp) >> 8;
            if (sky.sunless && sky_l > blk_l) {
                cr = (cr * tint_r) >> 8;
                cg = (cg * tint_g) >> 8;
                cb = (cb * tint_b) >> 8;
            }

            if (p->target.hit && bx_w == p->target.bx && by == p->target.by && bz_w == p->target.bz) {
                if (hit_tu == 0 || hit_tu == 15 || hit_tv == 0 || hit_tv == 15) { cr >>= 2; cg >>= 2; cb >>= 2; }
            }
            if (in_water) { cr = (cr + 24) >> 1; cg = (cg + 78) >> 1; cb = (cb + 165) >> 1; }
            if (t_fp > fog_start_fp) {
                int fog_fp = cz_clampi((t_fp - fog_start_fp) / fog_step, 0, 256);
                cr += ((hr - cr) * fog_fp) >> 8;
                cg += ((hg - cg) * fog_fp) >> 8;
                cb += ((hb - cb) * fog_fp) >> 8;
            }
            if (p->head_underwater) { cr = (cr + 16) >> 1; cg = (cg + 56) >> 1; cb = (cb + 138) >> 1; }

            row_col[px] = pack_xrgb((uint8_t)cr, (uint8_t)cg, (uint8_t)cb);
            row_z[px] = (float)t_fp * (1.0f / FP_ONE);
            r->stats.triangles_drawn += 2;
        }
    }

    entity_render_all(r, gs, sun_bright);

    uint32_t *fb = unkernel_fb_backbuffer();
    for (int sy = 0; sy < SW_H; sy++) {
        const uint32_t *src = &r->color3d[sy * SW_W];
        uint32_t *row0 = &fb[(sy * SW_SCALE) * CZ_SCREEN_W];
        for (int sx = 0; sx < SW_W; sx++) {
            uint32_t c = src[sx];
            int dx = sx * SW_SCALE;
            row0[dx] = c; row0[dx + 1] = c; row0[dx + 2] = c; row0[dx + 3] = c; row0[dx + 4] = c;
        }
        memcpy(&fb[(sy * SW_SCALE + 1) * CZ_SCREEN_W], row0, CZ_SCREEN_W * sizeof(uint32_t));
        memcpy(&fb[(sy * SW_SCALE + 2) * CZ_SCREEN_W], row0, CZ_SCREEN_W * sizeof(uint32_t));
        memcpy(&fb[(sy * SW_SCALE + 3) * CZ_SCREEN_W], row0, CZ_SCREEN_W * sizeof(uint32_t));
        memcpy(&fb[(sy * SW_SCALE + 4) * CZ_SCREEN_W], row0, CZ_SCREEN_W * sizeof(uint32_t));
    }

    if (gs->ui.screen == SCREEN_PLAYING) draw_first_person_hand(r, gs);
}

void renderer_end_frame(Renderer *r) { (void)r; }

typedef struct { float x, y, z, u, v; uint8_t r, g, b, a; } RenderVert3D;

static inline bool project_vert(const Renderer *r, Vec3 p, float *ox, float *oy, float *oz) {
    Vec3 rel = vec3_sub(p, r->cam_pos);
    float z = vec3_dot(rel, r->cam_fwd);
    if (z <= 0.15f || z >= 24.0f) return false;
    float inv_z = 1.0f / z;
    float sx = vec3_dot(rel, r->cam_right) * inv_z / (r->aspect * r->tan_half_fov);
    float sy = vec3_dot(rel, r->cam_up) * inv_z / r->tan_half_fov;
    *ox = (sx * 0.5f + 0.5f) * (float)SW_W;
    *oy = (0.5f - sy * 0.5f) * (float)SW_H;
    *oz = z;
    return true;
}

void renderer_draw_3d_tris(Renderer *r, const RenderVert3D *verts, int vert_count) {
    if (!r || !verts || vert_count < 3) return;
    for (int i = 0; i + 2 < vert_count; i += 3) {
        float x0, y0, z0, x1, y1, z1, x2, y2, z2;
        if (!project_vert(r, (Vec3){verts[i].x, verts[i].y, verts[i].z}, &x0, &y0, &z0) ||
            !project_vert(r, (Vec3){verts[i+1].x, verts[i+1].y, verts[i+1].z}, &x1, &y1, &z1) ||
            !project_vert(r, (Vec3){verts[i+2].x, verts[i+2].y, verts[i+2].z}, &x2, &y2, &z2)) {
            continue;
        }

        float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
        if (fabsf(area) < 0.01f) continue;

        int min_x = cz_clampi((int)floorf(fminf(x0, fminf(x1, x2))), 0, SW_W - 1);
        int max_x = cz_clampi((int)ceilf(fmaxf(x0, fmaxf(x1, x2))), 0, SW_W - 1);
        int min_y = cz_clampi((int)floorf(fminf(y0, fminf(y1, y2))), 0, SW_H - 1);
        int max_y = cz_clampi((int)ceilf(fmaxf(y0, fmaxf(y1, y2))), 0, SW_H - 1);

        float inv_area = 1.0f / area;
        uint32_t col = pack_xrgb(verts[i].r, verts[i].g, verts[i].b);

        for (int py = min_y; py <= max_y; py++) {
            float cy = (float)py + 0.5f;
            for (int px = min_x; px <= max_x; px++) {
                float cx = (float)px + 0.5f;
                float w0 = ((x1 - cx) * (y2 - cy) - (y1 - cy) * (x2 - cx)) * inv_area;
                float w1 = ((x2 - cx) * (y0 - cy) - (y2 - cy) * (x0 - cx)) * inv_area;
                float w2 = 1.0f - w0 - w1;
                if (w0 < -0.001f || w1 < -0.001f || w2 < -0.001f) continue;

                float z = w0 * z0 + w1 * z1 + w2 * z2;
                int idx = py * SW_W + px;
                if (z < r->zbuf[idx]) {
                    r->zbuf[idx] = z;
                    r->color3d[idx] = col;
                }
            }
        }
    }
}

void renderer_begin_2d(Renderer *r) { (void)r; }
void renderer_end_2d(Renderer *r) { (void)r; }

void renderer_draw_rect(Renderer *r, float x, float y, float w, float h,
                        uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
    (void)r;
    if (ca == 0) return;
    int x0 = cz_clampi((int)x, 0, CZ_SCREEN_W), y0 = cz_clampi((int)y, 0, CZ_SCREEN_H);
    int x1 = cz_clampi((int)(x + w), 0, CZ_SCREEN_W), y1 = cz_clampi((int)(y + h), 0, CZ_SCREEN_H);
    uint32_t *fb = unkernel_fb_backbuffer();
    if (ca == 255) { draw_quad(fb, x0, y0, x1 - x0, y1 - y0, pack_xrgb(cr, cg, cb)); return; }
    for (int py = y0; py < y1; py++) {
        uint32_t *row = &fb[py * CZ_SCREEN_W];
        for (int px = x0; px < x1; px++) row[px] = blend_pixel(row[px], cr, cg, cb, ca);
    }
}

void renderer_draw_atlas_tile(Renderer *r, float x, float y, float w, float h,
                              uint8_t tile, uint8_t tr, uint8_t tg, uint8_t tb, uint8_t ta) {
    if (!r || ta == 0 || w <= 0.0f || h <= 0.0f) return;
    int x0 = cz_clampi((int)x, 0, CZ_SCREEN_W), y0 = cz_clampi((int)y, 0, CZ_SCREEN_H);
    int x1 = cz_clampi((int)(x + w), 0, CZ_SCREEN_W), y1 = cz_clampi((int)(y + h), 0, CZ_SCREEN_H);
    int tx = (tile & 15) * ATLAS_TILE_PX, ty = (tile >> 4) * ATLAS_TILE_PX;
    uint32_t *fb = unkernel_fb_backbuffer();
    float inv_w = 16.0f / w, inv_h = 16.0f / h;
    for (int py = y0; py < y1; py++) {
        int v = cz_clampi((int)(((float)py - y) * inv_h), 0, 15);
        uint32_t *row = &fb[py * CZ_SCREEN_W];
        for (int px = x0; px < x1; px++) {
            int u = cz_clampi((int)(((float)px - x) * inv_w), 0, 15);
            int idx = ((ty + v) * ATLAS_W + (tx + u)) * 4;
            row[px] = blend_pixel(row[px],
                (uint8_t)((r->atlas_rgba[idx] * tr) >> 8),
                (uint8_t)((r->atlas_rgba[idx + 1] * tg) >> 8),
                (uint8_t)((r->atlas_rgba[idx + 2] * tb) >> 8),
                (uint8_t)((r->atlas_rgba[idx + 3] * ta) >> 8));
        }
    }
}
