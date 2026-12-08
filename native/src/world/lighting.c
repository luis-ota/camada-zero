#include "core/world_api.h"
#include <string.h>

#define LIGHT_Q_CAP 4096

static const int32_t DIRS[6][3] = {
    { 1,  0,  0}, {-1,  0,  0},
    { 0,  1,  0}, { 0, -1,  0},
    { 0,  0,  1}, { 0,  0, -1}
};

static uint8_t g_op_lut[256];
static uint8_t g_emit_lut[256];
static bool g_lut_ready = false;

static void ensure_light_lut(void) {
    if (g_lut_ready) return;
    blocks_init();
    for (int i = 0; i < BLOCK_COUNT; i++) {
        const BlockDef *d = block_get_def((BlockId)i);
        g_op_lut[i] = d->light_opacity;
        g_emit_lut[i] = d->light_emit;
    }
    for (int i = BLOCK_COUNT; i < 256; i++) {
        g_op_lut[i] = 0;
        g_emit_lut[i] = 0;
    }
    g_lut_ready = true;
}

void lighting_compute_chunk(World *w, Chunk *c) {
    (void)w;
    if (!c) return;
    ensure_light_lut();

    uint16_t blk_q[LIGHT_Q_CAP];
    int blk_head = 0, blk_tail = 0;

    uint16_t sky_q[LIGHT_Q_CAP];
    int sky_head = 0, sky_tail = 0;

    int top_y = (int)c->max_y;
    if (top_y >= CHUNK_H) top_y = CHUNK_H - 1;

    /* Fast memset for all air above max_y (sky=15, blk=0 -> 0xF0) */
    if (top_y + 1 < CHUNK_H) {
        memset(&c->light[(top_y + 1) << 8], 0xF0, (size_t)(CHUNK_H - 1 - top_y) << 8);
    }

    uint8_t sun_floor[CHUNK_W][CHUNK_D];

    /* 1. Top-down sky light scan from max_y down to 0 */
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            uint8_t sky = 15;
            uint8_t floor_y = 0;
            for (int y = top_y; y >= 0; y--) {
                int idx = chunk_idx(x, y, z);
                uint8_t blk_id = c->blocks[idx];
                uint8_t op = g_op_lut[blk_id];
                if (op >= 15) {
                    if (sky == 15) floor_y = (uint8_t)(y + 1);
                    sky = 0;
                } else if (op > 0) {
                    if (sky == 15) floor_y = (uint8_t)(y + 1);
                    sky = (sky > op) ? (uint8_t)(sky - op) : 0;
                }
                uint8_t emit = g_emit_lut[blk_id];
                c->light[idx] = light_pack(sky, emit);

                if (emit > 1 && blk_tail < LIGHT_Q_CAP) {
                    blk_q[blk_tail++] = (uint16_t)idx;
                }
            }
            sun_floor[x][z] = floor_y;
        }
    }

    /* Seed sky BFS only where a sunlit column borders a taller/darker column */
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int f = sun_floor[x][z];
            int max_nf = f;
            if (x > 0          && sun_floor[x - 1][z] > max_nf) max_nf = sun_floor[x - 1][z];
            if (x < CHUNK_W - 1 && sun_floor[x + 1][z] > max_nf) max_nf = sun_floor[x + 1][z];
            if (z > 0          && sun_floor[x][z - 1] > max_nf) max_nf = sun_floor[x][z - 1];
            if (z < CHUNK_D - 1 && sun_floor[x][z + 1] > max_nf) max_nf = sun_floor[x][z + 1];
            if (max_nf > top_y + 1) max_nf = top_y + 1;
            for (int y = f; y < max_nf && sky_tail < LIGHT_Q_CAP; y++) {
                sky_q[sky_tail++] = (uint16_t)chunk_idx(x, y, z);
            }
        }
    }

    /* 2. Propagate sky light into overhangs & caves */
    while (sky_head < sky_tail) {
        uint16_t cur = sky_q[sky_head++];
        int x = cur & 15;
        int z = (cur >> 4) & 15;
        int y = (cur >> 8) & 127;
        uint8_t cur_sky = light_get_sky(c->light[cur]);
        if (cur_sky <= 1) continue;

        for (int d = 0; d < 6; d++) {
            int nx = x + DIRS[d][0], ny = y + DIRS[d][1], nz = z + DIRS[d][2];
            if ((uint32_t)nx >= CHUNK_W || (uint32_t)ny >= CHUNK_H || (uint32_t)nz >= CHUNK_D) continue;

            int nidx = chunk_idx(nx, ny, nz);
            uint8_t op = g_op_lut[c->blocks[nidx]];
            if (op >= 15) continue;

            uint8_t atten = (op > 0) ? op : 1;
            uint8_t new_sky = (cur_sky > atten) ? (uint8_t)(cur_sky - atten) : 0;
            uint8_t old_sky = light_get_sky(c->light[nidx]);
            if (new_sky > old_sky) {
                c->light[nidx] = light_pack(new_sky, light_get_block(c->light[nidx]));
                if (new_sky > 1 && sky_tail < LIGHT_Q_CAP) {
                    sky_q[sky_tail++] = (uint16_t)nidx;
                }
            }
        }
    }

    /* 3. Propagate block light (torches, lava, glowstone) */
    while (blk_head < blk_tail) {
        uint16_t cur = blk_q[blk_head++];
        int x = cur & 15;
        int z = (cur >> 4) & 15;
        int y = (cur >> 8) & 127;
        uint8_t cur_blk = light_get_block(c->light[cur]);
        if (cur_blk <= 1) continue;

        for (int d = 0; d < 6; d++) {
            int nx = x + DIRS[d][0], ny = y + DIRS[d][1], nz = z + DIRS[d][2];
            if ((uint32_t)nx >= CHUNK_W || (uint32_t)ny >= CHUNK_H || (uint32_t)nz >= CHUNK_D) continue;

            int nidx = chunk_idx(nx, ny, nz);
            uint8_t op = g_op_lut[c->blocks[nidx]];
            if (op >= 15) continue;

            uint8_t atten = (op > 0) ? op : 1;
            uint8_t new_blk = (cur_blk > atten) ? (uint8_t)(cur_blk - atten) : 0;
            uint8_t old_blk = light_get_block(c->light[nidx]);
            if (new_blk > old_blk) {
                c->light[nidx] = light_pack(light_get_sky(c->light[nidx]), new_blk);
                if (new_blk > 1 && blk_tail < LIGHT_Q_CAP) {
                    blk_q[blk_tail++] = (uint16_t)nidx;
                }
            }
        }
    }

    c->light_dirty = false;
}

typedef struct {
    int32_t x, y, z;
    uint8_t val;
} LightNode;

static uint8_t get_light_cell(World *w, int32_t x, int32_t y, int32_t z, Chunk **out_c, int *out_idx) {
    if (y < 0 || y >= CHUNK_H) return 0;
    Chunk *c = world_get_chunk(w, cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
    if (!c) return 0;
    int idx = chunk_idx(cz_mod_pos(x, CHUNK_W), y, cz_mod_pos(z, CHUNK_D));
    if (out_c) *out_c = c;
    if (out_idx) *out_idx = idx;
    return c->light[idx];
}

#define UPD_Q_CAP 8192

static inline void mark_light_dirty(World *w, Chunk *c, int32_t wx, int32_t wy, int32_t wz) {
    int s = wy >> 4;
    if ((uint32_t)s >= CHUNK_SECTIONS) return;
    c->section_dirty[s] = 1;

    int ly = wy & 15;
    if (ly == 0 && s > 0) c->section_dirty[s - 1] = 1;
    if (ly == 15 && s + 1 < CHUNK_SECTIONS) c->section_dirty[s + 1] = 1;

    int lx = cz_mod_pos(wx, CHUNK_W);
    int lz = cz_mod_pos(wz, CHUNK_D);
    if (lx == 0)  { Chunk *nc = world_get_chunk(w, c->cx - 1, c->cz); if (nc) nc->section_dirty[s] = 1; }
    if (lx == 15) { Chunk *nc = world_get_chunk(w, c->cx + 1, c->cz); if (nc) nc->section_dirty[s] = 1; }
    if (lz == 0)  { Chunk *nc = world_get_chunk(w, c->cx, c->cz - 1); if (nc) nc->section_dirty[s] = 1; }
    if (lz == 15) { Chunk *nc = world_get_chunk(w, c->cx, c->cz + 1); if (nc) nc->section_dirty[s] = 1; }
}

void lighting_update_at(World *w, int32_t x, int32_t y, int32_t z) {
    if (!w || y < 0 || y >= CHUNK_H) return;
    ensure_light_lut();

    Chunk *col_c = world_get_chunk(w, cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
    if (!col_c) return;

    int lx = cz_mod_pos(x, CHUNK_W), lz = cz_mod_pos(z, CHUNK_D);

    /* Static queues keep stack tiny on musl/unkernel; lighting_update_at runs on main thread only */
    static LightNode sky_rem[UPD_Q_CAP], sky_add[UPD_Q_CAP], blk_rem[UPD_Q_CAP], blk_add[UPD_Q_CAP];
    int s_rem_n = 0, s_add_n = 0, b_rem_n = 0, b_add_n = 0;

    /* 1. Recompute column sky light */
    uint8_t sky = 15;
    for (int cy = CHUNK_H - 1; cy >= 0; cy--) {
        int idx = chunk_idx(lx, cy, lz);
        uint8_t op = g_op_lut[col_c->blocks[idx]];
        if (op >= 15) sky = 0;
        else if (op > 0) sky = (sky > op) ? (uint8_t)(sky - op) : 0;

        uint8_t old_packed = col_c->light[idx];
        uint8_t old_sky = light_get_sky(old_packed);
        uint8_t old_blk = light_get_block(old_packed);

        if (sky < old_sky && s_rem_n < UPD_Q_CAP) {
            sky_rem[s_rem_n++] = (LightNode){x, cy, z, old_sky};
            col_c->light[idx] = light_pack(sky, old_blk);
            mark_light_dirty(w, col_c, x, cy, z);
        } else if (sky > old_sky && s_add_n < UPD_Q_CAP) {
            col_c->light[idx] = light_pack(sky, old_blk);
            sky_add[s_add_n++] = (LightNode){x, cy, z, sky};
            mark_light_dirty(w, col_c, x, cy, z);
        }
    }

    /* 2. Sky light removal BFS (cross-chunk) */
    for (int i = 0; i < s_rem_n; i++) {
        LightNode n = sky_rem[i];
        for (int d = 0; d < 6; d++) {
            int32_t nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            Chunk *nc = NULL; int nidx = 0;
            uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
            if (!nc) continue;
            uint8_t nsky = light_get_sky(np);
            if (nsky != 0 && nsky < n.val) {
                nc->light[nidx] = light_pack(0, light_get_block(np));
                mark_light_dirty(w, nc, nx, ny, nz);
                if (s_rem_n < UPD_Q_CAP) sky_rem[s_rem_n++] = (LightNode){nx, ny, nz, nsky};
            } else if (nsky >= n.val && s_add_n < UPD_Q_CAP) {
                sky_add[s_add_n++] = (LightNode){nx, ny, nz, nsky};
            }
        }
    }

    /* Seed sky propagation from neighbors if cell is now transparent */
    uint8_t center_blk_id = col_c->blocks[chunk_idx(lx, y, lz)];
    if (g_op_lut[center_blk_id] < 15) {
        for (int d = 0; d < 6; d++) {
            int32_t nx = x + DIRS[d][0], ny = y + DIRS[d][1], nz = z + DIRS[d][2];
            Chunk *nc = NULL; int nidx = 0;
            uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
            if (nc && light_get_sky(np) > 1 && s_add_n < UPD_Q_CAP) {
                sky_add[s_add_n++] = (LightNode){nx, ny, nz, light_get_sky(np)};
            }
        }
    }

    /* 3. Sky light propagation BFS */
    for (int i = 0; i < s_add_n; i++) {
        LightNode n = sky_add[i];
        if (n.val <= 1) continue;
        for (int d = 0; d < 6; d++) {
            int32_t nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            Chunk *nc = NULL; int nidx = 0;
            uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
            if (!nc) continue;
            uint8_t op = g_op_lut[nc->blocks[nidx]];
            if (op >= 15) continue;
            uint8_t atten = (op > 0) ? op : 1;
            uint8_t new_sky = (n.val > atten) ? (uint8_t)(n.val - atten) : 0;
            if (new_sky > light_get_sky(np)) {
                nc->light[nidx] = light_pack(new_sky, light_get_block(np));
                mark_light_dirty(w, nc, nx, ny, nz);
                if (new_sky > 1 && s_add_n < UPD_Q_CAP) sky_add[s_add_n++] = (LightNode){nx, ny, nz, new_sky};
            }
        }
    }

    /* 4. Block light removal & re-propagation (two-phase cross-chunk BFS) */
    {
        int idx = chunk_idx(lx, y, lz);
        uint8_t new_emit = g_emit_lut[center_blk_id];
        uint8_t old_packed = col_c->light[idx];
        uint8_t cur_sky = light_get_sky(old_packed);
        uint8_t old_blk = light_get_block(old_packed);

        if (new_emit < old_blk) {
            /* Light decreased (e.g. torch broken or opaque block placed): clear and run removal BFS FIRST */
            if (b_rem_n < UPD_Q_CAP) blk_rem[b_rem_n++] = (LightNode){x, y, z, old_blk};
            col_c->light[idx] = light_pack(cur_sky, 0);
            mark_light_dirty(w, col_c, x, y, z);
        } else if (new_emit > old_blk) {
            col_c->light[idx] = light_pack(cur_sky, new_emit);
            if (b_add_n < UPD_Q_CAP) blk_add[b_add_n++] = (LightNode){x, y, z, new_emit};
            mark_light_dirty(w, col_c, x, y, z);
        }

        /* Phase A: Full cross-chunk block-light removal BFS */
        for (int i = 0; i < b_rem_n; i++) {
            LightNode n = blk_rem[i];
            for (int d = 0; d < 6; d++) {
                int32_t nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
                Chunk *nc = NULL; int nidx = 0;
                uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
                if (!nc) continue;
                uint8_t nblk = light_get_block(np);
                if (nblk != 0 && nblk < n.val) {
                    nc->light[nidx] = light_pack(light_get_sky(np), 0);
                    mark_light_dirty(w, nc, nx, ny, nz);
                    if (b_rem_n < UPD_Q_CAP) blk_rem[b_rem_n++] = (LightNode){nx, ny, nz, nblk};
                } else if (nblk >= n.val && b_add_n < UPD_Q_CAP) {
                    blk_add[b_add_n++] = (LightNode){nx, ny, nz, nblk};
                }
            }
        }

        /* Re-seed center if it emits light after removal, or from surviving neighbor light */
        if (new_emit > 0 && new_emit < old_blk) {
            col_c->light[idx] = light_pack(light_get_sky(col_c->light[idx]), new_emit);
            if (b_add_n < UPD_Q_CAP) blk_add[b_add_n++] = (LightNode){x, y, z, new_emit};
        }
        if (g_op_lut[center_blk_id] < 15) {
            for (int d = 0; d < 6; d++) {
                int32_t nx = x + DIRS[d][0], ny = y + DIRS[d][1], nz = z + DIRS[d][2];
                Chunk *nc = NULL; int nidx = 0;
                uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
                if (nc && light_get_block(np) > 1 && b_add_n < UPD_Q_CAP) {
                    blk_add[b_add_n++] = (LightNode){nx, ny, nz, light_get_block(np)};
                }
            }
        }

        /* Phase B: Full 6-way block-light propagation BFS */
        for (int i = 0; i < b_add_n; i++) {
            LightNode n = blk_add[i];
            if (n.val <= 1) continue;
            for (int d = 0; d < 6; d++) {
                int32_t nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
                Chunk *nc = NULL; int nidx = 0;
                uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
                if (!nc) continue;
                uint8_t op = g_op_lut[nc->blocks[nidx]];
                if (op >= 15) continue;
                uint8_t atten = (op > 0) ? op : 1;
                uint8_t new_blk = (n.val > atten) ? (uint8_t)(n.val - atten) : 0;
                if (new_blk > light_get_block(np)) {
                    nc->light[nidx] = light_pack(light_get_sky(np), new_blk);
                    mark_light_dirty(w, nc, nx, ny, nz);
                    if (new_blk > 1 && b_add_n < UPD_Q_CAP) blk_add[b_add_n++] = (LightNode){nx, ny, nz, new_blk};
                }
            }
        }
    }
}
