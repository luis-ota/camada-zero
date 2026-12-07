#include "core/world_api.h"

#define FLUID_Q_MASK 2047
#define FLUID_MAX_PER_TICK 64

static void queue_push(World *w, int32_t x, int32_t y, int32_t z) {
    if (y < 0 || y >= CHUNK_H) return;
    int next_tail = (w->fluid_tail + 1) & FLUID_Q_MASK;
    if (next_tail == w->fluid_head) return; /* Queue full */
    w->fluid_queue[w->fluid_tail] = (IVec3){x, y, z};
    w->fluid_tail = next_tail;
}

void fluids_schedule_around(World *w, int32_t x, int32_t y, int32_t z) {
    if (!w) return;
    queue_push(w, x, y, z);
    queue_push(w, x + 1, y, z);
    queue_push(w, x - 1, y, z);
    queue_push(w, x, y + 1, z);
    queue_push(w, x, y - 1, z);
    queue_push(w, x, y, z + 1);
    queue_push(w, x, y, z - 1);
}

static bool is_fluid_replaceable(BlockId id) {
    return id == BLOCK_AIR || id == BLOCK_TALL_GRASS ||
           id == BLOCK_SNOW_LAYER || id == BLOCK_FLOWER_RED ||
           id == BLOCK_FLOWER_YELLOW;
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
                world_set_block(w, x, y, z, BLOCK_AIR, 0);
                world_set_block(w, x, y - 1, z, id, 0);
                queue_push(w, x, y - 1, z);
                queue_push(w, x, y + 1, z);
            }
        }
        return;
    }

    /* 2. Fluids (Water, Lava) */
    if (id != BLOCK_WATER && id != BLOCK_LAVA) return;

    uint8_t meta = world_get_meta(w, x, y, z);
    int max_dist = (id == BLOCK_WATER) ? 7 : 3;

    /* Lava + Water interaction */
    static const int32_t nb6[6][3] = {
        {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
    };
    for (int i = 0; i < 6; i++) {
        int32_t nx = x + nb6[i][0], ny = y + nb6[i][1], nz = z + nb6[i][2];
        BlockId nb = world_get_block(w, nx, ny, nz);
        if (id == BLOCK_LAVA && nb == BLOCK_WATER) {
            world_set_block(w, x, y, z, (meta == 0) ? BLOCK_OBSIDIAN : BLOCK_COBBLESTONE, 0);
            return;
        }
        if (id == BLOCK_WATER && nb == BLOCK_LAVA) {
            uint8_t lmeta = world_get_meta(w, nx, ny, nz);
            world_set_block(w, nx, ny, nz, (lmeta == 0) ? BLOCK_OBSIDIAN : BLOCK_COBBLESTONE, 0);
        }
    }

    /* Flow downward */
    if (y > 0) {
        BlockId below = world_get_block(w, x, y - 1, z);
        if (is_fluid_replaceable(below)) {
            world_set_block(w, x, y - 1, z, id, 1);
            queue_push(w, x, y - 1, z);
            if (meta != 0) return;
        } else if (below == id) {
            if (meta != 0) return;
        }
    }

    /* Flow horizontally */
    if (meta < (uint8_t)max_dist) {
        static const int32_t nb4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        uint8_t next_meta = (uint8_t)(meta + 1);
        for (int i = 0; i < 4; i++) {
            int32_t nx = x + nb4[i][0];
            int32_t nz = z + nb4[i][1];
            BlockId nb = world_get_block(w, nx, y, nz);
            if (is_fluid_replaceable(nb)) {
                world_set_block(w, nx, y, nz, id, next_meta);
                queue_push(w, nx, y, nz);
            } else if (nb == id && world_get_meta(w, nx, y, nz) > next_meta) {
                world_set_meta(w, nx, y, nz, next_meta);
                queue_push(w, nx, y, nz);
            }
        }
    }
}

static uint32_t g_rng = 0x12345678u;
static inline uint32_t fast_rand(void) {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

static void random_block_ticks(World *w) {
    for (int i = 0; i < 8; i++) {
        int slot = (int)(fast_rand() % WORLD_MAX_CHUNKS);
        Chunk *c = w->chunks[slot];
        if (!c || !c->loaded || !c->generated) continue;

        int lx = (int)(fast_rand() & 15u);
        int lz = (int)(fast_rand() & 15u);
        int max_y = (c->max_y > 4) ? (int)c->max_y : 64;
        int ly = 1 + (int)(fast_rand() % (uint32_t)max_y);
        if (ly >= CHUNK_H - 1) continue;

        int32_t wx = c->cx * CHUNK_W + lx;
        int32_t wz = c->cz * CHUNK_D + lz;
        BlockId id = (BlockId)c->blocks[chunk_idx(lx, ly, lz)];

        if (id == BLOCK_GRASS) {
            BlockId above = (BlockId)c->blocks[chunk_idx(lx, ly + 1, lz)];
            if (block_is_opaque(above)) {
                world_set_block(w, wx, ly, wz, BLOCK_DIRT, 0);
            } else {
                int dx = (int)(fast_rand() % 3u) - 1;
                int dy = (int)(fast_rand() % 3u) - 1;
                int dz = (int)(fast_rand() % 3u) - 1;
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
        int processed = 0;
        while (w->fluid_head != w->fluid_tail && processed < FLUID_MAX_PER_TICK) {
            IVec3 pos = w->fluid_queue[w->fluid_head];
            w->fluid_head = (w->fluid_head + 1) & FLUID_Q_MASK;
            process_cell(w, pos.x, pos.y, pos.z);
            processed++;
        }
    }

    random_block_ticks(w);
}
