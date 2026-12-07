#include "core/world_api.h"
#include <string.h>

#define LIGHT_Q_CAP 4096

static const int32_t DIRS[6][3] = {
    { 1,  0,  0}, {-1,  0,  0},
    { 0,  1,  0}, { 0, -1,  0},
    { 0,  0,  1}, { 0,  0, -1}
};

void lighting_compute_chunk(World *w, Chunk *c) {
    (void)w;
    if (!c) return;

    uint16_t blk_q[LIGHT_Q_CAP];
    int blk_head = 0, blk_tail = 0;

    uint16_t sky_q[LIGHT_Q_CAP];
    int sky_head = 0, sky_tail = 0;

    /* 1. Top-down sky light & collect emissive blocks */
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            uint8_t sky = 15;
            for (int y = CHUNK_H - 1; y >= 0; y--) {
                int idx = chunk_idx(x, y, z);
                const BlockDef *def = block_get_def((BlockId)c->blocks[idx]);
                uint8_t op = def->light_opacity;
                if (op >= 15) {
                    sky = 0;
                } else if (op > 0) {
                    sky = (sky > op) ? (uint8_t)(sky - op) : 0;
                }
                uint8_t emit = def->light_emit;
                c->light[idx] = light_pack(sky, emit);

                if (emit > 1 && blk_tail < LIGHT_Q_CAP) {
                    blk_q[blk_tail++] = (uint16_t)idx;
                }
                if (sky > 1 && y < CHUNK_H - 1 && sky_tail < LIGHT_Q_CAP) {
                    /* Seed sky propagation from sunlit air cells */
                    if (def->light_opacity < 15) {
                        sky_q[sky_tail++] = (uint16_t)idx;
                    }
                }
            }
        }
    }

    /* 2. Propagate sky light horizontally/downward into overhangs & caves */
    while (sky_head < sky_tail) {
        uint16_t cur = sky_q[sky_head++];
        int x = cur & 15;
        int z = (cur >> 4) & 15;
        int y = (cur >> 8) & 127;
        uint8_t cur_sky = light_get_sky(c->light[cur]);
        if (cur_sky <= 1) continue;

        for (int d = 0; d < 6; d++) {
            int nx = x + DIRS[d][0];
            int ny = y + DIRS[d][1];
            int nz = z + DIRS[d][2];
            if ((uint32_t)nx >= CHUNK_W || (uint32_t)ny >= CHUNK_H || (uint32_t)nz >= CHUNK_D) continue;

            int nidx = chunk_idx(nx, ny, nz);
            uint8_t op = block_get_def((BlockId)c->blocks[nidx])->light_opacity;
            if (op >= 15) continue;

            uint8_t atten = (op > 0) ? op : 1;
            uint8_t new_sky = (cur_sky > atten) ? (uint8_t)(cur_sky - atten) : 0;
            uint8_t old_sky = light_get_sky(c->light[nidx]);
            if (new_sky > old_sky) {
                uint8_t blk = light_get_block(c->light[nidx]);
                c->light[nidx] = light_pack(new_sky, blk);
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
            int nx = x + DIRS[d][0];
            int ny = y + DIRS[d][1];
            int nz = z + DIRS[d][2];
            if ((uint32_t)nx >= CHUNK_W || (uint32_t)ny >= CHUNK_H || (uint32_t)nz >= CHUNK_D) continue;

            int nidx = chunk_idx(nx, ny, nz);
            uint8_t op = block_get_def((BlockId)c->blocks[nidx])->light_opacity;
            if (op >= 15) continue;

            uint8_t atten = (op > 0) ? op : 1;
            uint8_t new_blk = (cur_blk > atten) ? (uint8_t)(cur_blk - atten) : 0;
            uint8_t old_blk = light_get_block(c->light[nidx]);
            if (new_blk > old_blk) {
                uint8_t sky = light_get_sky(c->light[nidx]);
                c->light[nidx] = light_pack(sky, new_blk);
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
    int32_t cx = cz_div_floor(x, CHUNK_W);
    int32_t cz = cz_div_floor(z, CHUNK_D);
    Chunk *c = world_get_chunk(w, cx, cz);
    if (!c) return 0;
    int lx = cz_mod_pos(x, CHUNK_W);
    int lz = cz_mod_pos(z, CHUNK_D);
    int idx = chunk_idx(lx, y, lz);
    if (out_c) *out_c = c;
    if (out_idx) *out_idx = idx;
    return c->light[idx];
}

static void mark_light_dirty(Chunk *c, int y) {
    int s = y / SECTION_H;
    if (s >= 0 && s < CHUNK_SECTIONS) {
        c->section_dirty[s] = 1;
    }
}

void lighting_update_at(World *w, int32_t x, int32_t y, int32_t z) {
    if (!w || y < 0 || y >= CHUNK_H) return;

    int32_t cx = cz_div_floor(x, CHUNK_W);
    int32_t cz = cz_div_floor(z, CHUNK_D);
    Chunk *col_c = world_get_chunk(w, cx, cz);
    if (!col_c) return;

    int lx = cz_mod_pos(x, CHUNK_W);
    int lz = cz_mod_pos(z, CHUNK_D);

    LightNode sky_rem[512], sky_add[1024];
    int s_rem_n = 0, s_add_n = 0;

    LightNode blk_rem[512], blk_add[1024];
    int b_rem_n = 0, b_add_n = 0;

    /* 1. Recompute column sky light */
    uint8_t sky = 15;
    for (int cy = CHUNK_H - 1; cy >= 0; cy--) {
        int idx = chunk_idx(lx, cy, lz);
        const BlockDef *def = block_get_def((BlockId)col_c->blocks[idx]);
        uint8_t op = def->light_opacity;
        if (op >= 15) sky = 0;
        else if (op > 0) sky = (sky > op) ? (uint8_t)(sky - op) : 0;

        uint8_t old_packed = col_c->light[idx];
        uint8_t old_sky = light_get_sky(old_packed);
        uint8_t old_blk = light_get_block(old_packed);

        if (sky < old_sky && s_rem_n < 512) {
            sky_rem[s_rem_n++] = (LightNode){x, cy, z, old_sky};
            col_c->light[idx] = light_pack(sky, old_blk);
            mark_light_dirty(col_c, cy);
        } else if (sky > old_sky && s_add_n < 1024) {
            col_c->light[idx] = light_pack(sky, old_blk);
            sky_add[s_add_n++] = (LightNode){x, cy, z, sky};
            mark_light_dirty(col_c, cy);
        }
    }

    /* 2. Check block light at (x, y, z) */
    {
        int idx = chunk_idx(lx, y, lz);
        const BlockDef *def = block_get_def((BlockId)col_c->blocks[idx]);
        uint8_t emit = def->light_emit;
        uint8_t old_packed = col_c->light[idx];
        uint8_t cur_sky = light_get_sky(old_packed);
        uint8_t old_blk = light_get_block(old_packed);

        if (emit > old_blk) {
            col_c->light[idx] = light_pack(cur_sky, emit);
            if (b_add_n < 1024) blk_add[b_add_n++] = (LightNode){x, y, z, emit};
            mark_light_dirty(col_c, y);
        } else if (old_blk > emit) {
            if (b_rem_n < 512) blk_rem[b_rem_n++] = (LightNode){x, y, z, old_blk};
            col_c->light[idx] = light_pack(cur_sky, emit);
            if (emit > 0 && b_add_n < 1024) blk_add[b_add_n++] = (LightNode){x, y, z, emit};
            mark_light_dirty(col_c, y);
        }

        /* Also pull light from neighbors if block became transparent */
        if (def->light_opacity < 15) {
            for (int d = 0; d < 6; d++) {
                Chunk *nc = NULL;
                int nidx = 0;
                uint8_t np = get_light_cell(w, x + DIRS[d][0], y + DIRS[d][1], z + DIRS[d][2], &nc, &nidx);
                if (!nc) continue;
                if (light_get_sky(np) > 1 && s_add_n < 1024) {
                    sky_add[s_add_n++] = (LightNode){x + DIRS[d][0], y + DIRS[d][1], z + DIRS[d][2], light_get_sky(np)};
                }
                if (light_get_block(np) > 1 && b_add_n < 1024) {
                    blk_add[b_add_n++] = (LightNode){x + DIRS[d][0], y + DIRS[d][1], z + DIRS[d][2], light_get_block(np)};
                }
            }
        }
    }

    /* 3. Sky light removal BFS */
    for (int i = 0; i < s_rem_n; i++) {
        LightNode n = sky_rem[i];
        for (int d = 0; d < 6; d++) {
            int32_t nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            Chunk *nc = NULL;
            int nidx = 0;
            uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
            if (!nc) continue;
            uint8_t nsky = light_get_sky(np);
            if (nsky != 0 && nsky < n.val) {
                nc->light[nidx] = light_pack(0, light_get_block(np));
                mark_light_dirty(nc, ny);
                if (s_rem_n < 512) sky_rem[s_rem_n++] = (LightNode){nx, ny, nz, nsky};
            } else if (nsky >= n.val && s_add_n < 1024) {
                sky_add[s_add_n++] = (LightNode){nx, ny, nz, nsky};
            }
        }
    }

    /* 4. Sky light propagation BFS */
    for (int i = 0; i < s_add_n; i++) {
        LightNode n = sky_add[i];
        if (n.val <= 1) continue;
        for (int d = 0; d < 6; d++) {
            int32_t nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            Chunk *nc = NULL;
            int nidx = 0;
            uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
            if (!nc) continue;
            uint8_t op = block_get_def((BlockId)nc->blocks[nidx])->light_opacity;
            if (op >= 15) continue;
            uint8_t atten = (op > 0) ? op : 1;
            uint8_t new_sky = (n.val > atten) ? (uint8_t)(n.val - atten) : 0;
            if (new_sky > light_get_sky(np)) {
                nc->light[nidx] = light_pack(new_sky, light_get_block(np));
                mark_light_dirty(nc, ny);
                if (new_sky > 1 && s_add_n < 1024) {
                    sky_add[s_add_n++] = (LightNode){nx, ny, nz, new_sky};
                }
            }
        }
    }

    /* 5. Block light removal BFS */
    for (int i = 0; i < b_rem_n; i++) {
        LightNode n = blk_rem[i];
        for (int d = 0; d < 6; d++) {
            int32_t nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            Chunk *nc = NULL;
            int nidx = 0;
            uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
            if (!nc) continue;
            uint8_t nblk = light_get_block(np);
            if (nblk != 0 && nblk < n.val) {
                nc->light[nidx] = light_pack(light_get_sky(np), 0);
                mark_light_dirty(nc, ny);
                if (b_rem_n < 512) blk_rem[b_rem_n++] = (LightNode){nx, ny, nz, nblk};
            } else if (nblk >= n.val && b_add_n < 1024) {
                blk_add[b_add_n++] = (LightNode){nx, ny, nz, nblk};
            }
        }
    }

    /* 6. Block light propagation BFS */
    for (int i = 0; i < b_add_n; i++) {
        LightNode n = blk_add[i];
        if (n.val <= 1) continue;
        for (int d = 0; d < 6; d++) {
            int32_t nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            Chunk *nc = NULL;
            int nidx = 0;
            uint8_t np = get_light_cell(w, nx, ny, nz, &nc, &nidx);
            if (!nc) continue;
            uint8_t op = block_get_def((BlockId)nc->blocks[nidx])->light_opacity;
            if (op >= 15) continue;
            uint8_t atten = (op > 0) ? op : 1;
            uint8_t new_blk = (n.val > atten) ? (uint8_t)(n.val - atten) : 0;
            if (new_blk > light_get_block(np)) {
                nc->light[nidx] = light_pack(light_get_sky(np), new_blk);
                mark_light_dirty(nc, ny);
                if (new_blk > 1 && b_add_n < 1024) {
                    blk_add[b_add_n++] = (LightNode){nx, ny, nz, new_blk};
                }
            }
        }
    }
}
