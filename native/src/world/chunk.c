#define _POSIX_C_SOURCE 200809L
#include "core/world_api.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* Headless targets link the world without a renderer. */
extern void mesher_free_chunk_data(Chunk *c) __attribute__((weak));
extern void lighting_sync_edges(World *w, Chunk *c, bool removing);
extern void fluids_resume_chunk(World *w, Chunk *c, bool restored);

typedef struct {
    int32_t cx;
    int32_t cz;
    unsigned epoch;
} ChunkJob;

typedef struct Writeback {
    World snapshot;
    Chunk chunk;
    pthread_t thread;
    bool saved;
    atomic_bool done;
} Writeback;

typedef struct {
    World pub; /* Must be first member */

    pthread_t worker;
    pthread_mutex_t mtx;
    pthread_cond_t cond;
    bool worker_started;
    bool quit;

    ChunkJob pending[WORLD_MAX_CHUNKS];
    int pend_head;
    int pend_tail;

    Chunk *done[WORLD_MAX_CHUNKS];
    int done_head;
    int done_tail;

    unsigned epoch;
    bool retry;
    int retry_delay;
    bool streaming;
    unsigned flush_delay;
    /* Spill only during large cascades, never grow the hot ring. */
    uint8_t *deferred[WORLD_MAX_CHUNKS];
    int deferred_count;
    int deferred_slot;
} WorldExt;

static inline int chunk_slot(int32_t cx, int32_t cz) {
    int sx = cz_mod_pos(cx, WORLD_CHUNK_GRID);
    int sz = cz_mod_pos(cz, WORLD_CHUNK_GRID);
    return sz * WORLD_CHUNK_GRID + sx;
}

void world_defer_fluid(World *w, int32_t x, int y, int32_t z) {
    WorldExt *we = (WorldExt *)w;
    int slot = chunk_slot(cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
    if (!we->deferred[slot]) {
        we->deferred[slot] = calloc(CHUNK_VOLUME / 8, 1);
        if (!we->deferred[slot]) return;
        we->deferred_count++;
    }
    int i = chunk_idx(cz_mod_pos(x, CHUNK_W), y, cz_mod_pos(z, CHUNK_D));
    we->deferred[slot][i >> 3] |= (uint8_t)(1u << (i & 7));
}

void world_refill_fluids(World *w) {
    WorldExt *we = (WorldExt *)w;
    int budget = 64;
    while (we->deferred_count && budget > 0) {
        int slot = we->deferred_slot;
        we->deferred_slot = (slot + 1) % WORLD_MAX_CHUNKS;
        uint8_t *bits = we->deferred[slot];
        if (!bits) continue;
        Chunk *c = w->chunks[slot];
        for (int b = 0; b < CHUNK_VOLUME / 8; b++) {
            if (!bits[b]) continue;
            for (int k = 0; k < 8; k++) {
                if (!(bits[b] & (1u << k))) continue;
                int next = (w->fluid_tail + 1) & 2047;
                if (next == w->fluid_head || budget == 0) return;
                int i = b * 8 + k;
                bits[b] &= (uint8_t)~(1u << k);
                w->fluid_queue[w->fluid_tail] = (IVec3){
                    c->cx * CHUNK_W + (i & 15), i >> 8, c->cz * CHUNK_D + ((i >> 4) & 15)};
                w->fluid_tail = next;
                budget--;
            }
        }
        free(bits);
        we->deferred[slot] = NULL;
        we->deferred_count--;
    }
}

static void release_chunk(Chunk *c) {
    if (c && c->render_data && mesher_free_chunk_data) mesher_free_chunk_data(c);
    free(c);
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
        ChunkJob job = we->pending[we->pend_head++];
        pthread_mutex_unlock(&we->mtx);

        Chunk *c = (Chunk *)calloc(1, sizeof(Chunk));
        if (c) {
            c->cx = job.cx;
            c->cz = job.cz;
            worldgen_generate_chunk(&we->pub, c);
            lighting_compute_chunk(&we->pub, c);
        }

        pthread_mutex_lock(&we->mtx);
        if (job.epoch != we->epoch) free(c);
        else if (c) we->done[we->done_tail++] = c;
        else we->retry = true;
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

    if (pthread_mutex_init(&we->mtx, NULL) != 0) {
        free(we);
        return NULL;
    }
    if (pthread_cond_init(&we->cond, NULL) != 0) {
        pthread_mutex_destroy(&we->mtx);
        free(we);
        return NULL;
    }
    if (pthread_create(&we->worker, NULL, chunk_worker_main, we) == 0) {
        we->worker_started = true;
    }

    return &we->pub;
}

/* A single immutable copy keeps SD card sync off the rendering thread.
   Join before another disk pass can read or replace the same file. */
static void *write_chunk_copy(void *arg) {
    Writeback *job = arg;
    PROFILE_STAGE(&job->snapshot.profile, background,
                  job->saved = world_save_chunk_disk(&job->snapshot, &job->chunk));
    atomic_store(&job->done, true);
    return NULL;
}

void world_finish_writeback(World *w) {
    Writeback *job = w->writeback;
    if (!job) return;
    PROFILE_STAGE(&w->profile, wait, pthread_join(job->thread, NULL));
    w->profile.background += job->snapshot.profile.background;
    Chunk *c = world_get_chunk(w, job->chunk.cx, job->chunk.cz);
    if (c && job->saved && !memcmp(c->blocks, job->chunk.blocks, sizeof(c->blocks)) &&
        !memcmp(c->meta, job->chunk.meta, sizeof(c->meta)) &&
        !memcmp(c->biomes, job->chunk.biomes, sizeof(c->biomes))) c->modified = false;
    free(job);
    w->writeback = NULL;
}

void world_destroy(World *w) {
    if (!w) return;
    world_finish_writeback(w);
    WorldExt *we = (WorldExt *)w;

    if (we->worker_started) {
        pthread_mutex_lock(&we->mtx);
        we->quit = true;
        pthread_cond_broadcast(&we->cond);
        pthread_mutex_unlock(&we->mtx);
        pthread_join(we->worker, NULL);
    }

    while (we->done_head != we->done_tail) {
        free(we->done[we->done_head++]);
    }

    for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
        free(we->deferred[i]);
        release_chunk(w->chunks[i]);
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

static bool belongs_to(const BlockEntity *be, const Chunk *c) {
    return be->active && cz_div_floor(be->x, CHUNK_W) == c->cx &&
           cz_div_floor(be->z, CHUNK_D) == c->cz;
}

static void preflush_chunk(World *w, bool edge_only) {
    if (!w->save_dir[0]) return;
    Chunk *candidate = NULL;
    int farthest = 0;
    for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
        Chunk *c = w->chunks[i];
        if (!c || !c->modified) continue;
        int dx = abs(c->cx - w->center_cx), dz = abs(c->cz - w->center_cz);
        if (edge_only && dx < w->load_radius && dz < w->load_radius) continue;
        int distance = dx > dz ? dx : dz;
        if (distance <= farthest) continue;
        /* Live containers stay on the normal synchronous save path. */
        bool occupied = false;
        for (int j = 0; j < MAX_BLOCK_ENTITIES; j++) {
            if (belongs_to(&w->block_entities[j], c)) { occupied = true; break; }
        }
        if (occupied) continue;
        candidate = c;
        farthest = distance;
    }
    if (!candidate) return;
    Writeback *job = calloc(1, sizeof(*job));
    if (!job) return;
    atomic_init(&job->done, false);
    job->snapshot.seed = w->seed;
    job->snapshot.dimension = w->dimension;
    job->snapshot.profile.now = w->profile.now;
    memcpy(job->snapshot.save_dir, w->save_dir, sizeof(w->save_dir));
    job->chunk = *candidate;
    job->chunk.render_data = NULL;
    if (pthread_create(&job->thread, NULL, write_chunk_copy, job) == 0)
        w->writeback = job;
    else free(job);
}

static bool evict_chunk(World *w, int slot) {
    Chunk *c = w->chunks[slot];
    if (w->save_dir[0] && world_chunk_needs_save(w, c)) {
        bool saved;
        w->profile.writes++;
        PROFILE_STAGE(&w->profile, write, saved = world_save_chunk_disk(w, c));
        if (!saved) return false;
    }
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        if (belongs_to(&w->block_entities[i], c)) w->block_entities[i].active = false;
    }
    w->chunks[slot] = NULL;
    WorldExt *we = (WorldExt *)w;
    if (we->deferred[slot]) {
        free(we->deferred[slot]);
        we->deferred[slot] = NULL;
        we->deferred_count--;
    }
    return true;
}

static void install_chunk(World *w, Chunk *c, bool restored) {
    w->chunks_installed++;
    c->loaded = true;
    w->chunks[chunk_slot(c->cx, c->cz)] = c;
    if (!restored) populate_structure_chests(w, c);
    world_snapshot_entities(w, c);
    PROFILE_STAGE(&w->profile, light, lighting_sync_edges(w, c, false));
    fluids_resume_chunk(w, c, restored);
    mark_neighbors_dirty(w, c->cx, c->cz);
}

void world_update_streaming(World *w, float player_x, float player_z, int render_radius) {
    if (!w) return;
    WorldExt *we = (WorldExt *)w;

    int r = cz_clampi(render_radius, 1, MAX_RENDER_RADIUS);
    int32_t pcx = cz_div_floor(cz_floori(player_x), CHUNK_W);
    int32_t pcz = cz_div_floor(cz_floori(player_z), CHUNK_D);

    bool changed = !we->streaming || w->center_cx != pcx || w->center_cz != pcz || w->load_radius != r;
    Chunk *ready[WORLD_MAX_CHUNKS];
    int count = 0;
    pthread_mutex_lock(&we->mtx);
    if (we->retry && --we->retry_delay <= 0) changed = true;
    while (we->done_head < we->done_tail && (changed || count < 2)) {
        ready[count++] = we->done[we->done_head++];
    }
    if (changed) {
        /* One batch per window, one job per slot. Reject late completions after a teleport. */
        we->epoch++;
        we->pend_head = we->pend_tail = we->done_head = we->done_tail = 0;
        we->retry = false;
    }
    pthread_mutex_unlock(&we->mtx);

    w->center_cx = pcx;
    w->center_cz = pcz;
    w->load_radius = r;
    we->streaming = true;
    bool retry = false;
    if (changed) {
        world_finish_writeback(w);
        Chunk *removed[WORLD_MAX_CHUNKS];
        int removed_count = 0;
        for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
            Chunk *c = w->chunks[i];
            if (c && (abs(c->cx - pcx) > r || abs(c->cz - pcz) > r)) {
                if (evict_chunk(w, i)) removed[removed_count++] = c;
                else retry = true;
            }
        }
        /* Detach the entire outgoing strip before propagating light. Adjacent
           evictions should never relight or invalidate one another. */
        for (int i = 0; i < removed_count; i++) {
            Chunk *c = removed[i];
            PROFILE_STAGE(&w->profile, light, lighting_sync_edges(w, c, true));
            mark_neighbors_dirty(w, c->cx, c->cz);
            PROFILE_STAGE(&w->profile, release, release_chunk(c));
        }
    }
    for (int i = 0; i < count; i++) {
        Chunk *c = ready[i];
        if (abs(c->cx - pcx) <= r && abs(c->cz - pcz) <= r && !w->chunks[chunk_slot(c->cx, c->cz)])
            install_chunk(w, c, false);
        else free(c);
    }
    if (!changed) {
        /* Drain additional dirty edge chunks between crossings, one at a
           time. Never wait for a running SD write on a stationary frame. */
        if (w->save_dir[0] && we->flush_delay < 16 && ++we->flush_delay == 16) {
            we->flush_delay = 0;
            if (w->writeback && !atomic_load(&w->writeback->done)) return;
            bool failed = w->writeback && !w->writeback->saved;
            world_finish_writeback(w);
            if (!failed) preflush_chunk(w, true);
            else we->flush_delay = 16;
        }
        return;
    }

    /* Publish only after the main thread has finished probing saves (which own entities). */
    int jobs = 0;
    Chunk *scratch = NULL;
    bool flat = false;
    bool readable;
    PROFILE_STAGE(&w->profile, read, readable = !w->save_dir[0] || world_resolve_chunk_layout(w, &flat));
    if (!readable) retry = true;
    for (int ring = 0; readable && ring <= r; ring++) {
        for (int dz = -ring; dz <= ring; dz++) {
            for (int dx = -ring; dx <= ring; dx++) {
                if (abs(dx) != ring && abs(dz) != ring) continue;
                int32_t cx = pcx + dx, cz = pcz + dz;
                if (w->chunks[chunk_slot(cx, cz)]) continue;
                bool immediate = ring <= 1 || !we->worker_started;
                if (immediate || w->save_dir[0]) {
                    if (!scratch) scratch = calloc(1, sizeof(*scratch));
                    if (!scratch) { retry = true; continue; }
                    scratch->cx = cx;
                    scratch->cz = cz;
                    WorldChunkLoadResult result = WORLD_CHUNK_MISSING;
                    if (w->save_dir[0])
                        PROFILE_STAGE(&w->profile, read, result = world_read_chunk_layout(w, scratch, flat));
                    if (result == WORLD_CHUNK_ERROR) {
                        free(scratch);
                        scratch = NULL;
                        retry = true;
                        continue;
                    }
                    bool restored = result == WORLD_CHUNK_LOADED;
                    if (restored || immediate) {
                        if (!restored) PROFILE_STAGE(&w->profile, generate, worldgen_generate_chunk(w, scratch));
                        PROFILE_STAGE(&w->profile, light, lighting_compute_chunk(w, scratch));
                        install_chunk(w, scratch, restored);
                        scratch = NULL;
                        continue;
                    }
                }
                we->pending[jobs++] = (ChunkJob){cx, cz, we->epoch};
            }
        }
    }
    free(scratch);
    pthread_mutex_lock(&we->mtx);
    we->retry = retry;
    we->retry_delay = 60;
    we->pend_tail = jobs;
    if (jobs) pthread_cond_signal(&we->cond);
    pthread_mutex_unlock(&we->mtx);
    we->flush_delay = retry ? 16 : 0;
    if (!retry) preflush_chunk(w, false);
}

Chunk *world_get_chunk(World *w, int32_t cx, int32_t cz) {
    if (!w) return NULL;
    Chunk *c = w->chunks[chunk_slot(cx, cz)];
    if (c && c->loaded && c->cx == cx && c->cz == cz) return c;
    return NULL;
}

const Chunk *world_get_chunk_const(const World *w, int32_t cx, int32_t cz) {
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
    for (int y = c->max_y; y >= 0; y--) {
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

    if ((unsigned)id >= BLOCK_COUNT) return;
    BlockId old = (BlockId)c->blocks[idx];
    if (old == id && c->meta[idx] == meta) return;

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
        if (y == c->max_y) {
            while (c->max_y > 0) {
                int i = 0;
                const uint8_t *row = &c->blocks[c->max_y << 8];
                while (i < 256 && row[i] == BLOCK_AIR) i++;
                if (i < 256) break;
                c->max_y--;
            }
        }
    }

    mark_section_dirty_and_neighbors(w, c, cx, cz, lx, y, lz);
    const BlockDef *before = block_get_def(old), *after = block_get_def(id);
    if (before->light_opacity != after->light_opacity || before->light_emit != after->light_emit)
        PROFILE_STAGE(&w->profile, relight, lighting_update_at(w, x, y, z));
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
        if (existing->type == type) return existing;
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
        Chunk *c = world_get_chunk(w, cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
        if (c) c->modified = true;
        be->active = false;
        be->type = BE_NONE;
    }
}
