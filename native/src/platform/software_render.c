#include "core/render_api.h"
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

struct Renderer {
    uint8_t atlas_rgba[ATLAS_W * ATLAS_H * 4];
    int render_distance;
    bool ao_enabled;
    float res_scale;
    RenderStats stats;

    uint32_t color3d[SW_W * SW_H];
    float zbuf[SW_W * SW_H];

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
    uint32_t r = (sr * a + dr * inv) >> 8;
    uint32_t g = (sg * a + dg * inv) >> 8;
    uint32_t b = (sb * a + db * inv) >> 8;
    return pack_xrgb((uint8_t)r, (uint8_t)g, (uint8_t)b);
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

void renderer_destroy(Renderer *r) {
    free(r);
}

void renderer_set_render_distance(Renderer *r, int radius_chunks) {
    if (r) r->render_distance = cz_clampi(radius_chunks, 2, 3);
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

static void compute_sky_colors(float tod, int *zen_r, int *zen_g, int *zen_b,
                               int *hor_r, int *hor_g, int *hor_b,
                               float *sun_bright) {
    float angle = tod * 2.0f * (float)M_PI;
    float sun_h = sinf(angle);
    float day = cz_clampf((sun_h + 0.2f) / 0.5f, 0.0f, 1.0f);
    float dusk = cz_clampf(1.0f - fabsf(sun_h) * 4.0f, 0.0f, 1.0f);

    *sun_bright = 0.20f + 0.80f * day;

    *zen_r = cz_clampi((int)(cz_lerpf(12.0f, 75.0f, day) + dusk * 45.0f), 0, 255);
    *zen_g = cz_clampi((int)(cz_lerpf(16.0f, 145.0f, day) + dusk * 20.0f), 0, 255);
    *zen_b = cz_clampi((int)(cz_lerpf(38.0f, 235.0f, day) - dusk * 20.0f), 0, 255);

    *hor_r = cz_clampi((int)(cz_lerpf(18.0f, 155.0f, day) + dusk * 85.0f), 0, 255);
    *hor_g = cz_clampi((int)(cz_lerpf(22.0f, 200.0f, day) + dusk * 35.0f), 0, 255);
    *hor_b = cz_clampi((int)(cz_lerpf(48.0f, 245.0f, day) - dusk * 40.0f), 0, 255);
}

void renderer_begin_frame(Renderer *r, GameState *gs) {
    if (!r) return;
    memset(&r->stats, 0, sizeof(r->stats));

    /* Keep chunk streaming lightweight on unkernel Wasm CPU */
    if (gs && gs->settings.render_distance > 2) {
        gs->settings.render_distance = 2;
    }

    if (gs && gs->world && gs->ui.screen != SCREEN_TITLE && gs->ui.screen != SCREEN_NEW_WORLD) {
        return;
    }

    uint32_t *fb = unkernel_fb_backbuffer();
    uint32_t c = pack_xrgb(18, 24, 38);
    for (int i = 0; i < CZ_SCREEN_W * CZ_SCREEN_H; i++) fb[i] = c;
}

static inline void draw_filled_quad(uint32_t *fb, int x0, int y0, int w, int h, uint32_t col) {
    int x1 = x0 + w;
    int y1 = y0 + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > CZ_SCREEN_W) x1 = CZ_SCREEN_W;
    if (y1 > CZ_SCREEN_H) y1 = CZ_SCREEN_H;
    for (int y = y0; y < y1; y++) {
        uint32_t *row = &fb[y * CZ_SCREEN_W];
        for (int x = x0; x < x1; x++) row[x] = col;
    }
}

/* Shaded first-person forearm/hand + held block or tool in bottom-right of 640x480 */
static void draw_first_person_hand(Renderer *r, const GameState *gs) {
    const Player *p = &gs->player;
    uint32_t *fb = unkernel_fb_backbuffer();

    float speed = sqrtf(p->vx * p->vx + p->vz * p->vz);
    float bob_amp = p->on_ground ? cz_clampf(speed * 0.15f, 0.0f, 1.0f) : 0.0f;
    float bob_x = cosf(gs->total_time * 7.0f) * 7.0f * bob_amp;
    float bob_y = fabsf(sinf(gs->total_time * 7.0f)) * 9.0f * bob_amp;

    float swing = 0.0f;
    if (p->swing_timer > 0.0f) {
        swing = sinf(p->swing_timer * (float)M_PI);
    }

    int base_x = 486 + (int)bob_x - (int)(swing * 44.0f);
    int base_y = 350 + (int)bob_y + (int)(swing * 26.0f);

    /* Forearm (tilted 3D voxel block with top/front/side shading + teal cuff) */
    uint32_t skin_top   = pack_xrgb(228, 182, 144);
    uint32_t skin_front = pack_xrgb(206, 158, 120);
    uint32_t skin_side  = pack_xrgb(176, 128, 94);
    uint32_t sleeve_top = pack_xrgb(46, 158, 174);
    uint32_t sleeve_sd  = pack_xrgb(32, 118, 134);

    for (int row = 0; row < 140; row++) {
        int y = base_y + row;
        if (y < 0 || y >= CZ_SCREEN_H) continue;
        int slant = (row * 44) / 140;
        int x_start = base_x + slant;
        bool is_sleeve = (row > 82);
        uint32_t c_side = is_sleeve ? sleeve_sd : skin_side;
        uint32_t c_main = is_sleeve ? sleeve_top : skin_front;
        uint32_t c_top  = is_sleeve ? sleeve_top : skin_top;

        uint32_t *dst = &fb[y * CZ_SCREEN_W];
        int w_side = 16;
        int w_main = 54;
        for (int dx = 0; dx < w_side; dx++) {
            int x = x_start + dx;
            if (x >= 0 && x < CZ_SCREEN_W) dst[x] = c_side;
        }
        for (int dx = w_side; dx < w_side + w_main; dx++) {
            int x = x_start + dx;
            if (x >= 0 && x < CZ_SCREEN_W) dst[x] = (row < 12) ? c_top : c_main;
        }
    }

    ItemStack held = p->inv.slots[p->inv.selected_hotbar];
    if (held.id == ITEM_NONE || held.count == 0) return;

    const ItemDef *idef = item_get_def(held.id);
    if (!idef) return;

    int hx = base_x - 24;
    int hy = base_y - 46;

    if (idef->places_block != BLOCK_AIR) {
        const BlockDef *bdef = block_get_def(idef->places_block);
        int sz = 48;
        int tx_top = (bdef->tile_top & 15) * 16;
        int ty_top = (bdef->tile_top >> 4) * 16;
        int tx_side = (bdef->tile_side & 15) * 16;
        int ty_side = (bdef->tile_side >> 4) * 16;

        for (int py = 0; py < sz / 2; py++) {
            int y = hy + py;
            if (y < 0 || y >= CZ_SCREEN_H) continue;
            int half = (py < sz / 4) ? (py * 2 + 1) : ((sz / 2 - py) * 2);
            int cx = hx + sz / 2;
            uint32_t *dst = &fb[y * CZ_SCREEN_W];
            for (int dx = -half; dx <= half; dx++) {
                int x = cx + dx;
                if (x < 0 || x >= CZ_SCREEN_W) continue;
                int u = cz_clampi(((dx + sz / 2) * 16) / sz, 0, 15);
                int v = cz_clampi((py * 32) / sz, 0, 15);
                int idx = ((ty_top + v) * ATLAS_W + (tx_top + u)) * 4;
                if (r->atlas_rgba[idx + 3] > 32) {
                    dst[x] = pack_xrgb(r->atlas_rgba[idx], r->atlas_rgba[idx + 1], r->atlas_rgba[idx + 2]);
                }
            }
        }
        for (int py = 0; py < sz; py++) {
            int v = (py * 16) / sz;
            for (int px = 0; px < sz / 2; px++) {
                int u = (px * 32) / sz;
                int idx = ((ty_side + v) * ATLAS_W + (tx_side + u)) * 4;
                if (r->atlas_rgba[idx + 3] <= 32) continue;

                int lx = hx + px;
                int ly = hy + sz / 4 + py + (px / 2);
                if (lx >= 0 && lx < CZ_SCREEN_W && ly >= 0 && ly < CZ_SCREEN_H) {
                    fb[ly * CZ_SCREEN_W + lx] = pack_xrgb(
                        (uint8_t)((r->atlas_rgba[idx] * 210) >> 8),
                        (uint8_t)((r->atlas_rgba[idx + 1] * 210) >> 8),
                        (uint8_t)((r->atlas_rgba[idx + 2] * 210) >> 8));
                }
                int rx = hx + sz / 2 + px;
                int ry = hy + sz / 2 + py - (px / 2);
                if (rx >= 0 && rx < CZ_SCREEN_W && ry >= 0 && ry < CZ_SCREEN_H) {
                    fb[ry * CZ_SCREEN_W + rx] = pack_xrgb(
                        (uint8_t)((r->atlas_rgba[idx] * 174) >> 8),
                        (uint8_t)((r->atlas_rgba[idx + 1] * 174) >> 8),
                        (uint8_t)((r->atlas_rgba[idx + 2] * 174) >> 8));
                }
            }
        }
    } else {
        /* Compact, sleek 3D extruded pixel-art tool/item gripped in hand */
        int scale = 3;
        int tx = (idef->icon_tile & 15) * 16;
        int ty = (idef->icon_tile >> 4) * 16;
        int ox = base_x - 16;
        int oy = base_y - 36;
        for (int py = 0; py < 16; py++) {
            for (int px = 0; px < 16; px++) {
                int idx = ((ty + py) * ATLAS_W + (tx + px)) * 4;
                if (r->atlas_rgba[idx + 3] < 64) continue;
                uint8_t cr = r->atlas_rgba[idx + 0];
                uint8_t cg = r->atlas_rgba[idx + 1];
                uint8_t cb = r->atlas_rgba[idx + 2];
                draw_filled_quad(fb, ox + px * scale + 2, oy + py * scale + 2, scale, scale,
                                 pack_xrgb((uint8_t)(cr >> 1), (uint8_t)(cg >> 1), (uint8_t)(cb >> 1)));
                draw_filled_quad(fb, ox + px * scale, oy + py * scale, scale, scale,
                                 pack_xrgb(cr, cg, cb));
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
    compute_sky_colors(w->time_of_day, &zr, &zg, &zb, &hr, &hg, &hb, &sun_bright);

    float cy = cosf(p->yaw), sy = sinf(p->yaw);
    float cp = cosf(p->pitch), sp = sinf(p->pitch);

    Vec3 fwd   = {  sy * cp, sp, -cy * cp };
    Vec3 right = {  cy,      0.0f,  sy    };
    Vec3 up    = {
        right.y * fwd.z - right.z * fwd.y,
        right.z * fwd.x - right.x * fwd.z,
        right.x * fwd.y - right.y * fwd.x
    };

    Vec3 eye = { p->x, p->y + p->eye_height, p->z };
    float fov_deg = p->sprinting ? 78.0f : 70.0f;
    float tan_half = tanf((fov_deg * 0.5f) * ((float)M_PI / 180.0f));
    float aspect = (float)SW_W / (float)SW_H;

    r->cam_pos = eye;
    r->cam_fwd = fwd;
    r->cam_right = right;
    r->cam_up = up;
    r->tan_half_fov = tan_half;
    r->aspect = aspect;

    /* 24-block horizon with smooth fog (fast in Wasm, matches render_distance=2) */
    const float max_dist = 24.0f;
    const float fog_start = 14.0f;
    const float inv_fog_span = 256.0f / (max_dist - fog_start);

    const float inv_rw = 2.0f / (float)SW_W;
    const float inv_rh = 2.0f / (float)SW_H;
    const float sx_scale = aspect * tan_half;
    const int sun_b_fp = (int)(sun_bright * 256.0f);

    const int32_t eye_bx = cz_floori(eye.x);
    const int32_t eye_by = cz_floori(eye.y);
    const int32_t eye_bz = cz_floori(eye.z);

    int32_t start_cx = eye_bx >> 4;
    int32_t start_cz = eye_bz >> 4;
    Chunk *start_chunk = world_get_chunk(w, start_cx, start_cz);

    for (int py = 0; py < SW_H; py++) {
        float ndc_y = 1.0f - ((float)py + 0.5f) * inv_rh;
        int sky_fp = cz_clampi((int)((ndc_y * 0.5f + 0.5f) * 256.0f), 0, 256);
        int bg_r = hr + (((zr - hr) * sky_fp) >> 8);
        int bg_g = hg + (((zg - hg) * sky_fp) >> 8);
        int bg_b = hb + (((zb - hb) * sky_fp) >> 8);

        float up_y_x = up.x * (ndc_y * tan_half);
        float up_y_y = up.y * (ndc_y * tan_half);
        float up_y_z = up.z * (ndc_y * tan_half);

        uint32_t *row_col = &r->color3d[py * SW_W];
        float *row_z = &r->zbuf[py * SW_W];

        for (int px = 0; px < SW_W; px++) {
            float ndc_x = ((float)px + 0.5f) * inv_rw - 1.0f;
            float rx_s = ndc_x * sx_scale;

            float vx = fwd.x + right.x * rx_s + up_y_x;
            float vy = fwd.y + right.y * rx_s + up_y_y;
            float vz = fwd.z + right.z * rx_s + up_y_z;
            float inv_len = 1.0f / sqrtf(vx * vx + vy * vy + vz * vz);
            float dx = vx * inv_len;
            float dy = vy * inv_len;
            float dz = vz * inv_len;

            /* Fast sky early-out if ray points above world ceiling */
            if (eye_by >= CHUNK_H && dy >= 0.0f) {
                row_col[px] = pack_xrgb((uint8_t)bg_r, (uint8_t)bg_g, (uint8_t)bg_b);
                row_z[px] = max_dist;
                continue;
            }

            int32_t bx = eye_bx;
            int32_t by = eye_by;
            int32_t bz = eye_bz;

            int step_x = (dx >= 0.0f) ? 1 : -1;
            int step_y = (dy >= 0.0f) ? 1 : -1;
            int step_z = (dz >= 0.0f) ? 1 : -1;

            float t_delta_x = (fabsf(dx) > 1e-6f) ? fabsf(1.0f / dx) : 1e30f;
            float t_delta_y = (fabsf(dy) > 1e-6f) ? fabsf(1.0f / dy) : 1e30f;
            float t_delta_z = (fabsf(dz) > 1e-6f) ? fabsf(1.0f / dz) : 1e30f;

            float t_max_x = ((dx >= 0.0f) ? ((float)(bx + 1) - eye.x) : (eye.x - (float)bx)) * t_delta_x;
            float t_max_y = ((dy >= 0.0f) ? ((float)(by + 1) - eye.y) : (eye.y - (float)by)) * t_delta_y;
            float t_max_z = ((dz >= 0.0f) ? ((float)(bz + 1) - eye.z) : (eye.z - (float)bz)) * t_delta_z;

            int32_t cache_cx = start_cx;
            int32_t cache_cz = start_cz;
            Chunk *cache_c = start_chunk;

            float t = 0.0f;
            int hit_axis = 0;
            int nx = 0, ny = 0, nz = 0;
            BlockId hit_blk = BLOCK_AIR;
            int hit_tu = 0, hit_tv = 0;
            int hit_cr = 0, hit_cg = 0, hit_cb = 0;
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

                int32_t cx = bx >> 4;
                int32_t cz = bz >> 4;
                if (cx != cache_cx || cz != cache_cz) {
                    cache_cx = cx;
                    cache_cz = cz;
                    cache_c = world_get_chunk(w, cx, cz);
                }

                if (!cache_c || !cache_c->generated) continue;
                if (by > cache_c->max_y) {
                    if (dy > 0.25f && by > cache_c->max_y + 12) break;
                    continue;
                }

                BlockId blk = (BlockId)cache_c->blocks[(by << 8) | ((bz & 15) << 4) | (bx & 15)];
                if (blk == BLOCK_AIR) continue;
                if (blk == BLOCK_WATER) {
                    in_water_hit = true;
                    continue;
                }

                float u_f, v_f;
                if (hit_axis == 0) {
                    u_f = (eye.z + dz * t) - (float)bz;
                    v_f = 1.0f - ((eye.y + dy * t) - (float)by);
                } else if (hit_axis == 1) {
                    u_f = (eye.x + dx * t) - (float)bx;
                    v_f = (eye.z + dz * t) - (float)bz;
                } else {
                    u_f = (eye.x + dx * t) - (float)bx;
                    v_f = 1.0f - ((eye.y + dy * t) - (float)by);
                }

                int tu = cz_clampi((int)(u_f * 16.0f), 0, 15);
                int tv = cz_clampi((int)(v_f * 16.0f), 0, 15);

                const BlockDef *def = block_get_def(blk);
                uint8_t tile = def->tile_side;
                if (ny > 0) tile = def->tile_top;
                else if (ny < 0) tile = def->tile_bottom;

                int aidx = ((((tile >> 4) * 16) + tv) * ATLAS_W + (((tile & 15) * 16) + tu)) * 4;
                /* Alpha cutout test: transparent pixels (flowers, tall grass, leaves, glass, torches)
                 * let the DDA ray pass straight through so there are ZERO black cutout boxes! */
                if (def->transparent && r->atlas_rgba[aidx + 3] < 128) {
                    continue;
                }

                hit_blk = blk;
                hit_tu = tu;
                hit_tv = tv;
                hit_cr = r->atlas_rgba[aidx + 0];
                hit_cg = r->atlas_rgba[aidx + 1];
                hit_cb = r->atlas_rgba[aidx + 2];
                break;
            }

            if (hit_blk == BLOCK_AIR) {
                int fr = bg_r, fg = bg_g, fb_c = bg_b;
                if (in_water_hit) {
                    fr = (fr + 24) >> 1;
                    fg = (fg + 78) >> 1;
                    fb_c = (fb_c + 165) >> 1;
                }
                if (p->head_underwater) {
                    fr = (fr + 16) >> 1;
                    fg = (fg + 56) >> 1;
                    fb_c = (fb_c + 138) >> 1;
                }
                row_col[px] = pack_xrgb((uint8_t)fr, (uint8_t)fg, (uint8_t)fb_c);
                row_z[px] = max_dist;
                continue;
            }

            int face_fp = 205;
            if (ny > 0) face_fp = 256;
            else if (ny < 0) face_fp = 140;
            else if (nx != 0) face_fp = 184;

            int32_t lx_w = bx + nx, ly_w = by + ny, lz_w = bz + nz;
            uint8_t packed_l = 0xF0;
            if (ly_w >= 0 && ly_w < CHUNK_H) {
                int32_t lcx = lx_w >> 4, lcz = lz_w >> 4;
                if (lcx == cache_cx && lcz == cache_cz && cache_c) {
                    packed_l = cache_c->light[(ly_w << 8) | ((lz_w & 15) << 4) | (lx_w & 15)];
                } else {
                    packed_l = world_get_light(w, lx_w, ly_w, lz_w);
                }
            }
            int sky_l = ((packed_l >> 4) * 17 * sun_b_fp) >> 8;
            int blk_l = (packed_l & 0x0F) * 17;
            int l_fp = (sky_l > blk_l) ? sky_l : blk_l;
            l_fp = 44 + ((l_fp * 212) >> 8);
            int shade_fp = (l_fp * face_fp) >> 8;

            int cr = (hit_cr * shade_fp) >> 8;
            int cg = (hit_cg * shade_fp) >> 8;
            int cb = (hit_cb * shade_fp) >> 8;

            if (p->target.hit && bx == p->target.bx && by == p->target.by && bz == p->target.bz) {
                if (hit_tu == 0 || hit_tu == 15 || hit_tv == 0 || hit_tv == 15) {
                    cr >>= 2;
                    cg >>= 2;
                    cb >>= 2;
                }
            }

            if (in_water_hit) {
                cr = (cr + 24) >> 1;
                cg = (cg + 78) >> 1;
                cb = (cb + 165) >> 1;
            }

            if (t > fog_start) {
                int fog_fp = cz_clampi((int)((t - fog_start) * inv_fog_span), 0, 256);
                cr += ((hr - cr) * fog_fp) >> 8;
                cg += ((hg - cg) * fog_fp) >> 8;
                cb += ((hb - cb) * fog_fp) >> 8;
            }

            if (p->head_underwater) {
                cr = (cr + 16) >> 1;
                cg = (cg + 56) >> 1;
                cb = (cb + 138) >> 1;
            }

            row_col[px] = pack_xrgb((uint8_t)cr, (uint8_t)cg, (uint8_t)cb);
            row_z[px] = t;
            r->stats.triangles_drawn += 2;
        }
    }

    entity_render_all(r, gs, sun_bright);

    /* Fast division-free 5x5 upscale from 128x96 -> 640x480 backbuffer */
    uint32_t *fb = unkernel_fb_backbuffer();
    for (int sy = 0; sy < SW_H; sy++) {
        const uint32_t *src = &r->color3d[sy * SW_W];
        uint32_t *row0 = &fb[(sy * SW_SCALE) * CZ_SCREEN_W];
        for (int sx = 0; sx < SW_W; sx++) {
            uint32_t c = src[sx];
            int dx = sx * SW_SCALE;
            row0[dx + 0] = c;
            row0[dx + 1] = c;
            row0[dx + 2] = c;
            row0[dx + 3] = c;
            row0[dx + 4] = c;
        }
        memcpy(&fb[(sy * SW_SCALE + 1) * CZ_SCREEN_W], row0, CZ_SCREEN_W * sizeof(uint32_t));
        memcpy(&fb[(sy * SW_SCALE + 2) * CZ_SCREEN_W], row0, CZ_SCREEN_W * sizeof(uint32_t));
        memcpy(&fb[(sy * SW_SCALE + 3) * CZ_SCREEN_W], row0, CZ_SCREEN_W * sizeof(uint32_t));
        memcpy(&fb[(sy * SW_SCALE + 4) * CZ_SCREEN_W], row0, CZ_SCREEN_W * sizeof(uint32_t));
    }

    if (gs->ui.screen == SCREEN_PLAYING) {
        draw_first_person_hand(r, gs);
    }
}

void renderer_end_frame(Renderer *r) {
    (void)r;
}

typedef struct {
    float x, y, z;
    float u, v;
    uint8_t r, g, b, a;
} RenderVert3D;

void renderer_draw_3d_tris(Renderer *r, const RenderVert3D *verts, int vert_count) {
    if (!r || !verts || vert_count < 3) return;
    for (int i = 0; i + 2 < vert_count; i += 3) {
        Vec3 c = {
            (verts[i].x + verts[i + 1].x + verts[i + 2].x) * (1.0f / 3.0f),
            (verts[i].y + verts[i + 1].y + verts[i + 2].y) * (1.0f / 3.0f),
            (verts[i].z + verts[i + 1].z + verts[i + 2].z) * (1.0f / 3.0f)
        };
        Vec3 rel = vec3_sub(c, r->cam_pos);
        float z = vec3_dot(rel, r->cam_fwd);
        if (z <= 0.15f || z >= 24.0f) continue;

        float sx = vec3_dot(rel, r->cam_right) / (z * r->aspect * r->tan_half_fov);
        float sy = vec3_dot(rel, r->cam_up) / (z * r->tan_half_fov);
        int px = (int)((sx * 0.5f + 0.5f) * (float)SW_W);
        int py = (int)((0.5f - sy * 0.5f) * (float)SW_H);

        int rad = cz_clampi((int)(3.5f / z), 1, 5);
        uint32_t col = pack_xrgb(verts[i].r, verts[i].g, verts[i].b);
        for (int dy = -rad; dy <= rad; dy++) {
            int yy = py + dy;
            if (yy < 0 || yy >= SW_H) continue;
            for (int dx = -rad; dx <= rad; dx++) {
                int xx = px + dx;
                if (xx < 0 || xx >= SW_W) continue;
                int idx = yy * SW_W + xx;
                if (z < r->zbuf[idx]) {
                    r->zbuf[idx] = z;
                    r->color3d[idx] = col;
                }
            }
        }
    }
}

/* =========================================================================
 * 2D UI & HUD Rendering (native 640x480)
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

    if (ca == 255) {
        uint32_t col = pack_xrgb(cr, cg, cb);
        for (int py = y0; py < y1; py++) {
            uint32_t *row = &fb[py * CZ_SCREEN_W];
            for (int px = x0; px < x1; px++) row[px] = col;
        }
        return;
    }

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
    float inv_w = 16.0f / w;
    float inv_h = 16.0f / h;

    for (int py = y0; py < y1; py++) {
        int v = cz_clampi((int)(((float)py - y) * inv_h), 0, 15);
        uint32_t *row = &fb[py * CZ_SCREEN_W];
        for (int px = x0; px < x1; px++) {
            int u = cz_clampi((int)(((float)px - x) * inv_w), 0, 15);
            int idx = ((ty + v) * ATLAS_W + (tx + u)) * 4;
            uint8_t sr = (uint8_t)((r->atlas_rgba[idx + 0] * tint_r) >> 8);
            uint8_t sg = (uint8_t)((r->atlas_rgba[idx + 1] * tint_g) >> 8);
            uint8_t sb = (uint8_t)((r->atlas_rgba[idx + 2] * tint_b) >> 8);
            uint8_t sa = (uint8_t)((r->atlas_rgba[idx + 3] * tint_a) >> 8);
            row[px] = blend_pixel(row[px], sr, sg, sb, sa);
        }
    }
}

void renderer_end_2d(Renderer *r) {
    (void)r;
}
