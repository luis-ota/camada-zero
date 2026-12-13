#include "core/world_api.h"

#define FLUID_Q_MASK 2047
#define FLUID_MAX_PER_TICK 64

extern void world_defer_fluid(World *w, int32_t x, int y, int32_t z);
extern void world_refill_fluids(World *w);

static const int dirs[6][3] = {
    {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, 1, 0}, {0, -1, 0}
};

static bool liquid(BlockId id) {
    return id == BLOCK_WATER || id == BLOCK_LAVA;
}

static void queue_push(World *w, int32_t x, int32_t y, int32_t z) {
    if (y < 0 || y >= CHUNK_H) return;
    BlockId id = world_get_block(w, x, y, z);
    if (!liquid(id) && id != BLOCK_SAND && id != BLOCK_GRAVEL) return;
    /* Neighbor edits typically schedule the same handful of cells together. */
    int cursor = w->fluid_tail;
    for (int n = 0; n < 32 && cursor != w->fluid_head; n++) {
        cursor = (cursor - 1) & FLUID_Q_MASK;
        IVec3 p = w->fluid_queue[cursor];
        if (p.x == x && p.y == y && p.z == z) return;
    }
    int next_tail = (w->fluid_tail + 1) & FLUID_Q_MASK;
    if (next_tail == w->fluid_head) {
        world_defer_fluid(w, x, y, z);
        return;
    }
    w->fluid_queue[w->fluid_tail] = (IVec3){x, y, z};
    w->fluid_tail = next_tail;
}

void fluids_schedule_around(World *w, int32_t x, int32_t y, int32_t z) {
    if (!w) return;
    queue_push(w, x, y, z);
    for (int d = 0; d < 6; d++)
        queue_push(w, x + dirs[d][0], y + dirs[d][1], z + dirs[d][2]);
}

static bool is_fluid_replaceable(BlockId id) {
    return id == BLOCK_AIR || id == BLOCK_TALL_GRASS ||
           id == BLOCK_SNOW_LAYER || id == BLOCK_FLOWER_RED ||
           id == BLOCK_FLOWER_YELLOW;
}

/* The save stores levels, not transient queue positions. Resume moving cells
   and wake both faces when a previously missing chunk becomes available. */
void fluids_resume_chunk(World *w, Chunk *c, bool restored) {
    int wx = c->cx * CHUNK_W, wz = c->cz * CHUNK_D;
    if (restored) {
        for (int i = 0; i < (c->max_y + 1) * 256; i++) {
            BlockId id = (BlockId)c->blocks[i];
            if (!liquid(id) && id != BLOCK_SAND && id != BLOCK_GRAVEL) continue;
            BlockId below = i < 256 ? BLOCK_BEDROCK : (BlockId)c->blocks[i - 256];
            bool wake = is_fluid_replaceable(below);
            if (liquid(id)) {
                wake |= c->meta[i] != 0 || (liquid(below) && below != id);
                for (int d = 0; !wake && d < 4; d++) {
                    int x = (i & 15) + dirs[d][0], z = ((i >> 4) & 15) + dirs[d][2];
                    if ((unsigned)x >= CHUNK_W || (unsigned)z >= CHUNK_D) continue;
                    BlockId other = (BlockId)c->blocks[chunk_idx(x, i >> 8, z)];
                    wake = is_fluid_replaceable(other) || (liquid(other) && other != id);
                }
            } else wake |= liquid(below);
            if (wake) queue_push(w, wx + (i & 15), i >> 8, wz + ((i >> 4) & 15));
        }
    }
    for (int d = 0; d < 4; d++) {
        int dx = dirs[d][0], dz = dirs[d][2];
        Chunk *n = world_get_chunk(w, c->cx + dx, c->cz + dz);
        if (!n) continue;
        int top = c->max_y > n->max_y ? c->max_y : n->max_y;
        for (int y = 0; y <= top; y++) {
            for (int k = 0; k < 16; k++) {
                int x = dx ? (dx > 0 ? 15 : 0) : k;
                int z = dz ? (dz > 0 ? 15 : 0) : k;
                int i = chunk_idx(x, y, z), j = chunk_idx(x - dx * 15, y, z - dz * 15);
                BlockId a = (BlockId)c->blocks[i], b = (BlockId)n->blocks[j];
                if (liquid(a) && (is_fluid_replaceable(b) || (liquid(b) && (b != a || n->meta[j]))))
                    queue_push(w, wx + x, y, wz + z);
                if (liquid(b) && (is_fluid_replaceable(a) || (liquid(a) && (a != b || c->meta[i]))))
                    queue_push(w, wx + x + dx, y, wz + z + dz);
            }
        }
    }
}

static void process_cell(World *w, int32_t x, int32_t y, int32_t z) {
    if (y < 0 || y >= CHUNK_H) return;
    BlockId id = world_get_block(w, x, y, z);
    if (id == BLOCK_AIR) return;

    /* 1. Gravity blocks (Sand, Gravel) */
    if (block_get_def(id)->gravity) {
        if (y > 0) {
            BlockId below = world_get_block(w, x, y - 1, z);
            if (is_fluid_replaceable(below) || block_is_fluid(below)) {
                w->profile.gravity++;
                uint8_t meta = world_get_meta(w, x, y, z);
                /* Keep the column sealed during the move. Removing the old
                   block first floods the entire cavity with transient sky. */
                world_set_block(w, x, y - 1, z, id, meta);
                world_set_block(w, x, y, z, BLOCK_AIR, 0);
            }
        }
        return;
    }

    /* 2. Fluids (Water, Lava) */
    if (id != BLOCK_WATER && id != BLOCK_LAVA) return;
    w->profile.liquids++;

    uint8_t meta = world_get_meta(w, x, y, z);
    int max_dist = (id == BLOCK_WATER) ? 7 : 3;

    /* Lava + Water interaction */
    int supply = max_dist + 1;
    bool missing = false;
    for (int i = 0; i < 6; i++) {
        int32_t nx = x + dirs[i][0], ny = y + dirs[i][1], nz = z + dirs[i][2];
        BlockId nb = world_get_block(w, nx, ny, nz);
        if (meta && i < 4 && nb == BLOCK_AIR && !world_get_chunk(w, cz_div_floor(nx, CHUNK_W), cz_div_floor(nz, CHUNK_D)))
            missing = true;
        if (meta && nb == id && i < 5) {
            int level = i == 4 ? 1 : world_get_meta(w, nx, ny, nz) + 1;
            if (level < supply) supply = level;
        }
        if (id == BLOCK_LAVA && nb == BLOCK_WATER) {
            world_set_block(w, x, y, z, (meta == 0) ? BLOCK_OBSIDIAN : BLOCK_COBBLESTONE, 0);
            return;
        }
        if (id == BLOCK_WATER && nb == BLOCK_LAVA) {
            uint8_t lmeta = world_get_meta(w, nx, ny, nz);
            world_set_block(w, nx, ny, nz, (lmeta == 0) ? BLOCK_OBSIDIAN : BLOCK_COBBLESTONE, 0);
        }
    }

    /* Non-source flows drain when their feeder disappears. Never infer a
       missing upstream source from an unloaded neighbor. */
    if (meta && supply != meta && (!missing || supply < meta)) {
        if (supply > max_dist) {
            world_set_block(w, x, y, z, BLOCK_AIR, 0);
            return;
        }
        bool receding = supply > meta;
        meta = (uint8_t)supply;
        world_set_meta(w, x, y, z, meta);
        fluids_schedule_around(w, x, y, z);
        if (receding) return;
    }

    /* Flow downward */
    if (y > 0) {
        BlockId below = world_get_block(w, x, y - 1, z);
        if (is_fluid_replaceable(below)) {
            world_set_block(w, x, y - 1, z, id, 1);
            if (meta != 0) return;
        } else if (below == id) {
            if (meta != 0) return;
        }
    }

    /* Flow horizontally */
    if (meta < (uint8_t)max_dist) {
        uint8_t next_meta = (uint8_t)(meta + 1);
        for (int i = 0; i < 4; i++) {
            int32_t nx = x + dirs[i][0];
            int32_t nz = z + dirs[i][2];
            BlockId nb = world_get_block(w, nx, y, nz);
            if (is_fluid_replaceable(nb)) {
                world_set_block(w, nx, y, nz, id, next_meta);
            } else if (nb == id && world_get_meta(w, nx, y, nz) > next_meta) {
                world_set_meta(w, nx, y, nz, next_meta);
                fluids_schedule_around(w, nx, y, nz);
            }
        }
    }
}

static inline uint32_t fast_rand(uint32_t *rng) {
    *rng ^= *rng << 13;
    *rng ^= *rng >> 17;
    *rng ^= *rng << 5;
    return *rng;
}

static void random_block_ticks(World *w) {
    uint32_t rng = (w->seed ^ ((uint32_t)w->tick_count * 0x9e3779b9u)) | 1u;
    for (int i = 0; i < 8; i++) {
        int slot = (int)(fast_rand(&rng) % WORLD_MAX_CHUNKS);
        Chunk *c = w->chunks[slot];
        if (!c || !c->loaded || !c->generated) continue;

        int lx = (int)(fast_rand(&rng) & 15u);
        int lz = (int)(fast_rand(&rng) & 15u);
        int max_y = (c->max_y > 4) ? (int)c->max_y : 64;
        int ly = 1 + (int)(fast_rand(&rng) % (uint32_t)max_y);
        if (ly >= CHUNK_H - 1) continue;

        int32_t wx = c->cx * CHUNK_W + lx;
        int32_t wz = c->cz * CHUNK_D + lz;
        BlockId id = (BlockId)c->blocks[chunk_idx(lx, ly, lz)];

        if (id == BLOCK_GRASS) {
            BlockId above = (BlockId)c->blocks[chunk_idx(lx, ly + 1, lz)];
            if (block_is_opaque(above)) {
                world_set_block(w, wx, ly, wz, BLOCK_DIRT, 0);
            } else {
                int dx = (int)(fast_rand(&rng) % 3u) - 1;
                int dy = (int)(fast_rand(&rng) % 3u) - 1;
                int dz = (int)(fast_rand(&rng) % 3u) - 1;
                if (world_get_block(w, wx + dx, ly + dy, wz + dz) == BLOCK_DIRT &&
                    !block_is_opaque(world_get_block(w, wx + dx, ly + dy + 1, wz + dz))) {
                    world_set_block(w, wx + dx, ly + dy, wz + dz, BLOCK_GRASS, 0);
                }
            }
        } else if (id == BLOCK_WHEAT) {
            uint8_t stage = c->meta[chunk_idx(lx, ly, lz)];
            if (stage < 7) {
                world_set_meta(w, wx, ly, wz, (uint8_t)(stage + 1));
            }
        }
    }
}

void fluids_tick(World *w) {
    if (!w) return;

    /* Run fluid/gravity updates every 4 ticks (~5 Hz) for authentic water speed & low CPU */
    if ((w->tick_count & 3u) == 0) {
        int stop = w->fluid_tail;
        for (int n = 0; w->fluid_head != stop && n < FLUID_MAX_PER_TICK; n++) {
            IVec3 pos = w->fluid_queue[w->fluid_head];
            w->fluid_head = (w->fluid_head + 1) & FLUID_Q_MASK;
            process_cell(w, pos.x, pos.y, pos.z);
        }
        world_refill_fluids(w);
    }

    random_block_ticks(w);
}
