#define _POSIX_C_SOURCE 200809L
#include "core/world_api.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

extern bool world_save_chunk_disk(World *w, Chunk *c);

#define JOB_QUEUE_CAP 256

typedef struct {
    int32_t cx;
    int32_t cz;
} ChunkJob;

typedef struct {
    World pub; /* Must be first member */

    pthread_t worker;
    pthread_mutex_t mtx;
    pthread_cond_t cond;
    bool worker_started;
    bool quit;

    ChunkJob pending[JOB_QUEUE_CAP];
    int pend_head;
    int pend_tail;

    Chunk *done[JOB_QUEUE_CAP];
    int done_head;
    int done_tail;

    /* Track in-flight coordinates to avoid duplicate jobs */
    ChunkJob inflight[JOB_QUEUE_CAP];
    int inflight_count;
} WorldExt;

static inline int chunk_slot(int32_t cx, int32_t cz) {
    int sx = cz_mod_pos(cx, WORLD_CHUNK_GRID);
    int sz = cz_mod_pos(cz, WORLD_CHUNK_GRID);
    return sz * WORLD_CHUNK_GRID + sx;
}

static bool is_inflight_locked(const WorldExt *we, int32_t cx, int32_t cz) {
    for (int i = 0; i < we->inflight_count; i++) {
        if (we->inflight[i].cx == cx && we->inflight[i].cz == cz) return true;
    }
    return false;
}

static void remove_inflight_locked(WorldExt *we, int32_t cx, int32_t cz) {
    for (int i = 0; i < we->inflight_count; i++) {
        if (we->inflight[i].cx == cx && we->inflight[i].cz == cz) {
            we->inflight[i] = we->inflight[we->inflight_count - 1];
            we->inflight_count--;
            return;
        }
    }
}

static void *chunk_worker_main(void *arg) {
    WorldExt *we = (WorldExt *)arg;
    for (;;) {
        pthread_mutex_lock(&we->mtx);
        while (!we->quit && we->pend_head == we->pend_tail) {
            pthread_cond_wait(&we->cond, &we->mtx);
        }
        if (we->quit) {
            pthread_mutex_unlock(&we->mtx);
            break;
        }
        ChunkJob job = we->pending[we->pend_head];
        we->pend_head = (we->pend_head + 1) % JOB_QUEUE_CAP;
        pthread_mutex_unlock(&we->mtx);

        Chunk *c = (Chunk *)calloc(1, sizeof(Chunk));
        if (c) {
            c->cx = job.cx;
            c->cz = job.cz;
            /* Note: disk load is checked on main thread or here; only worldgen here */
            worldgen_generate_chunk(&we->pub, c);
            lighting_compute_chunk(&we->pub, c);
        }

        pthread_mutex_lock(&we->mtx);
        remove_inflight_locked(we, job.cx, job.cz);
        if (c) {
            int next_tail = (we->done_tail + 1) % JOB_QUEUE_CAP;
            if (next_tail != we->done_head) {
                we->done[we->done_tail] = c;
                we->done_tail = next_tail;
            } else {
                free(c);
            }
        }
        pthread_mutex_unlock(&we->mtx);
    }
    return NULL;
}

World *world_create(uint32_t seed, const char *save_dir) {
    blocks_init();
    WorldExt *we = (WorldExt *)calloc(1, sizeof(WorldExt));
    if (!we) return NULL;

    we->pub.seed = seed;
    we->pub.time_of_day = 0.25f; /* Noon */
    we->pub.load_radius = 4;
    if (save_dir && save_dir[0]) {
        snprintf(we->pub.save_dir, sizeof(we->pub.save_dir), "%s", save_dir);
    }

    pthread_mutex_init(&we->mtx, NULL);
    pthread_cond_init(&we->cond, NULL);
    if (pthread_create(&we->worker, NULL, chunk_worker_main, we) == 0) {
        we->worker_started = true;
    }

    return &we->pub;
}

void world_destroy(World *w) {
    if (!w) return;
    WorldExt *we = (WorldExt *)w;

    if (we->worker_started) {
        pthread_mutex_lock(&we->mtx);
        we->quit = true;
        pthread_cond_broadcast(&we->cond);
        pthread_mutex_unlock(&we->mtx);
        pthread_join(we->worker, NULL);
    }

    while (we->done_head != we->done_tail) {
        free(we->done[we->done_head]);
        we->done_head = (we->done_head + 1) % JOB_QUEUE_CAP;
    }

    for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
        free(w->chunks[i]);
        w->chunks[i] = NULL;
    }

    pthread_cond_destroy(&we->cond);
    pthread_mutex_destroy(&we->mtx);
    free(we);
}

static void mark_neighbors_dirty(World *w, int32_t cx, int32_t cz) {
    static const int32_t off[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int i = 0; i < 4; i++) {
        Chunk *nc = world_get_chunk(w, cx + off[i][0], cz + off[i][1]);
        if (nc) {
            for (int s = 0; s < CHUNK_SECTIONS; s++) {
                if (!nc->section_empty[s]) nc->section_dirty[s] = 1;
            }
        }
    }
}

static void populate_structure_chests(World *w, const Chunk *c) {
    if (!memchr(c->blocks, BLOCK_CHEST, CHUNK_VOLUME)) return;
    int top = (int)c->max_y;
    if (top >= CHUNK_H) top = CHUNK_H - 1;
    for (int y = 0; y <= top; y++) {
        for (int z = 0; z < CHUNK_D; z++) {
            for (int x = 0; x < CHUNK_W; x++) {
                if (c->blocks[chunk_idx(x, y, z)] != BLOCK_CHEST) continue;
                int32_t wx = c->cx * CHUNK_W + x;
                int32_t wz = c->cz * CHUNK_D + z;
                if (world_get_block_entity(w, wx, y, wz)) continue;
                BlockEntity *be = world_create_block_entity(w, BE_CHEST, wx, y, wz);
                if (!be) return;

                uint32_t h = w->seed ^ ((uint32_t)wx * 374761393u) ^ ((uint32_t)y * 668265263u) ^ ((uint32_t)wz * 2147483647u);
                h = (h ^ (h >> 13)) * 1274126177u;

                static const struct { ItemId id; uint8_t min_c; uint8_t max_c; } loot_pool[] = {
                    {ITEM_IRON_INGOT, 2, 6},
                    {ITEM_COAL, 3, 9},
                    {ITEM_BREAD, 2, 5},
                    {ITEM_APPLE, 2, 4},
                    {(ItemId)BLOCK_TORCH, 4, 12},
                    {ITEM_GOLD_INGOT, 1, 4},
                    {ITEM_ARROW, 4, 10},
                    {ITEM_DIAMOND, 1, 2},
                    {ITEM_IRON_PICKAXE, 1, 1},
                    {ITEM_STONE_SWORD, 1, 1},
                    {ITEM_IRON_SWORD, 1, 1},
                    {(ItemId)BLOCK_OAK_LOG, 4, 8}
                };
                int n_items = 4 + (int)(h % 3u);
                for (int k = 0; k < n_items && k < CHEST_SLOTS; k++) {
                    h = (h ^ (h >> 15)) * 2246822519u;
                    int idx = (int)(h % (sizeof(loot_pool) / sizeof(loot_pool[0])));
                    ItemId item = loot_pool[idx].id;
                    uint8_t lo = loot_pool[idx].min_c;
                    uint8_t hi = loot_pool[idx].max_c;
                    uint8_t cnt = (lo == hi) ? lo : (uint8_t)(lo + ((h >> 8) % (uint32_t)(hi - lo + 1)));
                    int slot = (int)((h >> 16) % CHEST_SLOTS);
                    if (be->data.chest.slots[slot].id == ITEM_NONE) {
                        be->data.chest.slots[slot].id = item;
                        be->data.chest.slots[slot].count = cnt;
                        be->data.chest.slots[slot].durability = item_get_def(item)->max_durability;
                    }
                }
            }
        }
    }
}

static void install_chunk(World *w, Chunk *c) {
    int slot = chunk_slot(c->cx, c->cz);
    Chunk *old = w->chunks[slot];
    if (old && old != c) {
        if (old->loaded && old->modified && w->save_dir[0]) {
            world_save_chunk_disk(w, old);
        }
        free(old);
    }
    c->loaded = true;
    w->chunks[slot] = c;
    populate_structure_chests(w, c);
    mark_neighbors_dirty(w, c->cx, c->cz);
}

void world_update_streaming(World *w, float player_x, float player_z, int render_radius) {
    if (!w) return;
    WorldExt *we = (WorldExt *)w;

    int r = cz_clampi(render_radius, 1, MAX_RENDER_RADIUS);
    int32_t pcx = cz_div_floor(cz_floori(player_x), CHUNK_W);
    int32_t pcz = cz_div_floor(cz_floori(player_z), CHUNK_D);

    w->center_cx = pcx;
    w->center_cz = pcz;
    w->load_radius = r;

    /* 1. Drain completed chunks from background worker */
    for (;;) {
        pthread_mutex_lock(&we->mtx);
        if (we->done_head == we->done_tail) {
            pthread_mutex_unlock(&we->mtx);
            break;
        }
        Chunk *c = we->done[we->done_head];
        we->done_head = (we->done_head + 1) % JOB_QUEUE_CAP;
        pthread_mutex_unlock(&we->mtx);

        if (!c) continue;
        if (abs(c->cx - pcx) <= r && abs(c->cz - pcz) <= r) {
            install_chunk(w, c);
        } else {
            free(c);
        }
    }

    /* 2. Check missing chunks in active window */
    bool first_load = (w->tick_count == 0);
    for (int32_t dz = -r; dz <= r; dz++) {
        for (int32_t dx = -r; dx <= r; dx++) {
            int32_t cx = pcx + dx;
            int32_t cz = pcz + dz;
            int slot = chunk_slot(cx, cz);
            Chunk *cur = w->chunks[slot];
            if (cur && cur->loaded && cur->cx == cx && cur->cz == cz) {
                continue;
            }

            /* Try loading from disk synchronously if a save exists */
            if (w->save_dir[0]) {
                Chunk *disk_c = (Chunk *)calloc(1, sizeof(Chunk));
                if (disk_c) {
                    disk_c->cx = cx;
                    disk_c->cz = cz;
                    if (world_load_chunk_disk(w, disk_c)) {
                        lighting_compute_chunk(w, disk_c);
                        install_chunk(w, disk_c);
                        continue;
                    }
                    free(disk_c);
                }
            }

            /* Generate immediate 3x3 around player synchronously on first frame */
            if ((first_load && abs(dx) <= 1 && abs(dz) <= 1) || !we->worker_started) {
                Chunk *sync_c = (Chunk *)calloc(1, sizeof(Chunk));
                if (sync_c) {
                    sync_c->cx = cx;
                    sync_c->cz = cz;
                    worldgen_generate_chunk(w, sync_c);
                    lighting_compute_chunk(w, sync_c);
                    install_chunk(w, sync_c);
                }
                continue;
            }

            /* Queue to background worker thread */
            pthread_mutex_lock(&we->mtx);
            if (!is_inflight_locked(we, cx, cz) && we->inflight_count < JOB_QUEUE_CAP) {
                int next_tail = (we->pend_tail + 1) % JOB_QUEUE_CAP;
                if (next_tail != we->pend_head) {
                    we->pending[we->pend_tail] = (ChunkJob){cx, cz};
                    we->pend_tail = next_tail;
                    we->inflight[we->inflight_count++] = (ChunkJob){cx, cz};
                    pthread_cond_signal(&we->cond);
                }
            }
            pthread_mutex_unlock(&we->mtx);
        }
    }
}

Chunk *world_get_chunk(World *w, int32_t cx, int32_t cz) {
    if (!w) return NULL;
    Chunk *c = w->chunks[chunk_slot(cx, cz)];
    if (c && c->loaded && c->cx == cx && c->cz == cz) return c;
    return NULL;
}

static const Chunk *world_get_chunk_const(const World *w, int32_t cx, int32_t cz) {
    if (!w) return NULL;
    const Chunk *c = w->chunks[chunk_slot(cx, cz)];
    if (c && c->loaded && c->cx == cx && c->cz == cz) return c;
    return NULL;
}

BlockId world_get_block(const World *w, int32_t x, int32_t y, int32_t z) {
    if (!w || y < 0 || y >= CHUNK_H) return BLOCK_AIR;
    const Chunk *c = world_get_chunk_const(w, cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
    if (!c) return BLOCK_AIR;
    return (BlockId)c->blocks[chunk_idx(cz_mod_pos(x, CHUNK_W), y, cz_mod_pos(z, CHUNK_D))];
}

uint8_t world_get_meta(const World *w, int32_t x, int32_t y, int32_t z) {
    if (!w || y < 0 || y >= CHUNK_H) return 0;
    const Chunk *c = world_get_chunk_const(w, cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
    if (!c) return 0;
    return c->meta[chunk_idx(cz_mod_pos(x, CHUNK_W), y, cz_mod_pos(z, CHUNK_D))];
}

uint8_t world_get_light(const World *w, int32_t x, int32_t y, int32_t z) {
    if (!w || y < 0) return 0;
    if (y >= CHUNK_H) return 0xF0;
    const Chunk *c = world_get_chunk_const(w, cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
    if (!c) return 0xF0;
    return c->light[chunk_idx(cz_mod_pos(x, CHUNK_W), y, cz_mod_pos(z, CHUNK_D))];
}

BiomeId world_get_biome(const World *w, int32_t x, int32_t z) {
    if (!w) return BIOME_PLAINS;
    const Chunk *c = world_get_chunk_const(w, cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
    if (!c) return worldgen_sample_biome(w->seed, x, z);
    int lx = cz_mod_pos(x, CHUNK_W);
    int lz = cz_mod_pos(z, CHUNK_D);
    uint8_t b = c->biomes[lz * CHUNK_W + lx];
    return (b < BIOME_COUNT) ? (BiomeId)b : BIOME_PLAINS;
}

const char *biome_get_name(BiomeId id) {
    switch (id) {
        case BIOME_PLAINS:    return "Plains";
        case BIOME_FOREST:    return "Forest";
        case BIOME_DESERT:    return "Desert";
        case BIOME_TAIGA:     return "Taiga";
        case BIOME_MOUNTAINS: return "Mountains";
        case BIOME_SWAMP:     return "Swamp";
        case BIOME_OCEAN:     return "Ocean";
        default:              return "Unknown";
    }
}

int32_t world_get_surface_y(const World *w, int32_t x, int32_t z) {
    if (!w) return SEA_LEVEL;
    const Chunk *c = world_get_chunk_const(w, cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
    if (!c) return SEA_LEVEL;
    int lx = cz_mod_pos(x, CHUNK_W);
    int lz = cz_mod_pos(z, CHUNK_D);
    for (int y = CHUNK_H - 1; y >= 0; y--) {
        BlockId id = (BlockId)c->blocks[chunk_idx(lx, y, lz)];
        if (id != BLOCK_AIR && !block_is_fluid(id)) {
            return y;
        }
    }
    return 0;
}

static void mark_section_dirty_and_neighbors(World *w, Chunk *c, int32_t cx, int32_t cz, int lx, int ly, int lz) {
    int sec = ly / SECTION_H;
    c->section_dirty[sec] = 1;

    int local_y = ly % SECTION_H;
    if (local_y == 0 && sec > 0) c->section_dirty[sec - 1] = 1;
    if (local_y == SECTION_H - 1 && sec + 1 < CHUNK_SECTIONS) c->section_dirty[sec + 1] = 1;

    if (lx == 0) {
        Chunk *nc = world_get_chunk(w, cx - 1, cz);
        if (nc) nc->section_dirty[sec] = 1;
    } else if (lx == CHUNK_W - 1) {
        Chunk *nc = world_get_chunk(w, cx + 1, cz);
        if (nc) nc->section_dirty[sec] = 1;
    }
    if (lz == 0) {
        Chunk *nc = world_get_chunk(w, cx, cz - 1);
        if (nc) nc->section_dirty[sec] = 1;
    } else if (lz == CHUNK_D - 1) {
        Chunk *nc = world_get_chunk(w, cx, cz + 1);
        if (nc) nc->section_dirty[sec] = 1;
    }
}

void world_set_block(World *w, int32_t x, int32_t y, int32_t z, BlockId id, uint8_t meta) {
    if (!w || y < 0 || y >= CHUNK_H) return;
    int32_t cx = cz_div_floor(x, CHUNK_W);
    int32_t cz = cz_div_floor(z, CHUNK_D);
    Chunk *c = world_get_chunk(w, cx, cz);
    if (!c) return;

    int lx = cz_mod_pos(x, CHUNK_W);
    int lz = cz_mod_pos(z, CHUNK_D);
    int idx = chunk_idx(lx, y, lz);

    if (c->blocks[idx] == (uint8_t)id && c->meta[idx] == meta) return;

    c->blocks[idx] = (uint8_t)id;
    c->meta[idx] = meta;
    c->modified = true;

    int sec = y / SECTION_H;
    if (id != BLOCK_AIR) {
        c->section_empty[sec] = 0;
        if ((uint8_t)y > c->max_y) c->max_y = (uint8_t)y;
    } else {
        bool empty = true;
        int y0 = sec * SECTION_H;
        for (int sy = y0; sy < y0 + SECTION_H; sy++) {
            const uint8_t *row = &c->blocks[sy << 8];
            for (int i = 0; i < 256; i++) {
                if (row[i] != BLOCK_AIR) {
                    empty = false;
                    break;
                }
            }
            if (!empty) break;
        }
        c->section_empty[sec] = empty ? 1 : 0;
    }

    mark_section_dirty_and_neighbors(w, c, cx, cz, lx, y, lz);
    lighting_update_at(w, x, y, z);
    fluids_schedule_around(w, x, y, z);
}

void world_set_meta(World *w, int32_t x, int32_t y, int32_t z, uint8_t meta) {
    if (!w || y < 0 || y >= CHUNK_H) return;
    int32_t cx = cz_div_floor(x, CHUNK_W);
    int32_t cz = cz_div_floor(z, CHUNK_D);
    Chunk *c = world_get_chunk(w, cx, cz);
    if (!c) return;

    int lx = cz_mod_pos(x, CHUNK_W);
    int lz = cz_mod_pos(z, CHUNK_D);
    int idx = chunk_idx(lx, y, lz);
    if (c->meta[idx] == meta) return;

    c->meta[idx] = meta;
    c->modified = true;
    mark_section_dirty_and_neighbors(w, c, cx, cz, lx, y, lz);
}

BlockEntity *world_get_block_entity(World *w, int32_t x, int32_t y, int32_t z) {
    if (!w) return NULL;
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        BlockEntity *be = &w->block_entities[i];
        if (be->active && be->x == x && be->y == y && be->z == z) {
            return be;
        }
    }
    return NULL;
}

BlockEntity *world_create_block_entity(World *w, BlockEntityType type, int32_t x, int32_t y, int32_t z) {
    if (!w || type == BE_NONE) return NULL;
    BlockEntity *existing = world_get_block_entity(w, x, y, z);
    if (existing) {
        memset(existing, 0, sizeof(*existing));
        existing->type = type;
        existing->x = x;
        existing->y = y;
        existing->z = z;
        existing->active = true;
        return existing;
    }
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        BlockEntity *be = &w->block_entities[i];
        if (!be->active) {
            memset(be, 0, sizeof(*be));
            be->type = type;
            be->x = x;
            be->y = y;
            be->z = z;
            be->active = true;
            return be;
        }
    }
    return NULL;
}

void world_remove_block_entity(World *w, int32_t x, int32_t y, int32_t z) {
    BlockEntity *be = world_get_block_entity(w, x, y, z);
    if (be) {
        be->active = false;
        be->type = BE_NONE;
    }
}
