#include "core/world_api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>

#define WORLD_MAGIC 0x44575A43u /* "CZWD" */
#define CHUNK_MAGIC 0x4B435A43u /* "CZCK" */
#define SAVE_VERSION 1u

static void ensure_dir(const char *path) {
    if (!path || !path[0]) return;
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t len = strlen(tmp);
    if (len == 0) return;
    if (tmp[len - 1] == '/') tmp[len - 1] = '\0';

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

static void chunk_path(const char *save_dir, int32_t cx, int32_t cz, char *out, size_t cap) {
    snprintf(out, cap, "%s/chunks/c_%d_%d.dat", save_dir, (int)cx, (int)cz);
}

static size_t rle_encode(const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_cap) {
    size_t si = 0, di = 0;
    while (si < src_len) {
        uint8_t val = src[si];
        size_t run = 1;
        while (si + run < src_len && run < 255 && src[si + run] == val) {
            run++;
        }
        if (di + 2 > dst_cap) return 0;
        dst[di++] = (uint8_t)run;
        dst[di++] = val;
        si += run;
    }
    return di;
}

static bool rle_decode(const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_len) {
    size_t si = 0, di = 0;
    while (si + 1 < src_len && di < dst_len) {
        uint8_t run = src[si++];
        uint8_t val = src[si++];
        if (run == 0 || di + run > dst_len) return false;
        memset(dst + di, val, run);
        di += run;
    }
    return di == dst_len;
}

bool world_save_chunk_disk(World *w, Chunk *c) {
    if (!w || !c || !w->save_dir[0] || !c->generated) return false;

    char cdir[512];
    snprintf(cdir, sizeof(cdir), "%s/chunks", w->save_dir);
    ensure_dir(cdir);

    char path[512];
    chunk_path(w->save_dir, c->cx, c->cz, path, sizeof(path));

    FILE *f = fopen(path, "wb");
    if (!f) return false;

    uint8_t *rle_buf = (uint8_t *)malloc(CHUNK_VOLUME * 2);
    if (!rle_buf) {
        fclose(f);
        return false;
    }

    uint32_t magic = CHUNK_MAGIC;
    uint32_t ver = SAVE_VERSION;
    fwrite(&magic, sizeof(magic), 1, f);
    fwrite(&ver, sizeof(ver), 1, f);
    fwrite(&c->cx, sizeof(c->cx), 1, f);
    fwrite(&c->cz, sizeof(c->cz), 1, f);
    fwrite(&c->max_y, sizeof(c->max_y), 1, f);
    fwrite(c->biomes, 1, sizeof(c->biomes), f);

    uint32_t blk_sz = (uint32_t)rle_encode(c->blocks, CHUNK_VOLUME, rle_buf, CHUNK_VOLUME * 2);
    fwrite(&blk_sz, sizeof(blk_sz), 1, f);
    if (blk_sz > 0) fwrite(rle_buf, 1, blk_sz, f);

    uint32_t meta_sz = (uint32_t)rle_encode(c->meta, CHUNK_VOLUME, rle_buf, CHUNK_VOLUME * 2);
    fwrite(&meta_sz, sizeof(meta_sz), 1, f);
    if (meta_sz > 0) fwrite(rle_buf, 1, meta_sz, f);

    /* Save block entities belonging to this chunk */
    uint16_t be_count = 0;
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        const BlockEntity *be = &w->block_entities[i];
        if (!be->active) continue;
        if (cz_div_floor(be->x, CHUNK_W) == c->cx && cz_div_floor(be->z, CHUNK_D) == c->cz) {
            be_count++;
        }
    }
    fwrite(&be_count, sizeof(be_count), 1, f);
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        const BlockEntity *be = &w->block_entities[i];
        if (!be->active) continue;
        if (cz_div_floor(be->x, CHUNK_W) == c->cx && cz_div_floor(be->z, CHUNK_D) == c->cz) {
            fwrite(be, sizeof(BlockEntity), 1, f);
        }
    }

    free(rle_buf);
    fclose(f);
    c->modified = false;
    return true;
}

bool world_load_chunk_disk(World *w, Chunk *c) {
    if (!w || !c || !w->save_dir[0]) return false;

    char path[512];
    chunk_path(w->save_dir, c->cx, c->cz, path, sizeof(path));

    FILE *f = fopen(path, "rb");
    if (!f) return false;

    uint32_t magic = 0, ver = 0;
    int32_t cx = 0, cz = 0;
    if (fread(&magic, sizeof(magic), 1, f) != 1 || magic != CHUNK_MAGIC ||
        fread(&ver, sizeof(ver), 1, f) != 1 || ver != SAVE_VERSION ||
        fread(&cx, sizeof(cx), 1, f) != 1 ||
        fread(&cz, sizeof(cz), 1, f) != 1 ||
        fread(&c->max_y, sizeof(c->max_y), 1, f) != 1 ||
        fread(c->biomes, 1, sizeof(c->biomes), f) != sizeof(c->biomes)) {
        fclose(f);
        return false;
    }

    uint32_t blk_sz = 0;
    if (fread(&blk_sz, sizeof(blk_sz), 1, f) != 1 || blk_sz == 0 || blk_sz > CHUNK_VOLUME * 2) {
        fclose(f);
        return false;
    }
    uint8_t *rle_buf = (uint8_t *)malloc(CHUNK_VOLUME * 2);
    if (!rle_buf) {
        fclose(f);
        return false;
    }

    bool ok = false;
    if (fread(rle_buf, 1, blk_sz, f) == blk_sz && rle_decode(rle_buf, blk_sz, c->blocks, CHUNK_VOLUME)) {
        uint32_t meta_sz = 0;
        if (fread(&meta_sz, sizeof(meta_sz), 1, f) == 1 && meta_sz > 0 && meta_sz <= CHUNK_VOLUME * 2) {
            if (fread(rle_buf, 1, meta_sz, f) == meta_sz && rle_decode(rle_buf, meta_sz, c->meta, CHUNK_VOLUME)) {
                ok = true;
            }
        }
    }
    free(rle_buf);

    if (!ok) {
        fclose(f);
        return false;
    }

    uint16_t be_count = 0;
    if (fread(&be_count, sizeof(be_count), 1, f) == 1) {
        for (uint16_t i = 0; i < be_count; i++) {
            BlockEntity be;
            if (fread(&be, sizeof(BlockEntity), 1, f) != 1) break;
            if (be.active) {
                BlockEntity *slot = world_get_block_entity(w, be.x, be.y, be.z);
                if (!slot) slot = world_create_block_entity(w, be.type, be.x, be.y, be.z);
                if (slot) *slot = be;
            }
        }
    }

    fclose(f);

    /* Recompute section empty/dirty flags */
    for (int s = 0; s < CHUNK_SECTIONS; s++) {
        bool empty = true;
        int y0 = s * SECTION_H;
        for (int y = y0; y < y0 + SECTION_H; y++) {
            const uint8_t *row = &c->blocks[y << 8];
            for (int i = 0; i < 256; i++) {
                if (row[i] != BLOCK_AIR) {
                    empty = false;
                    break;
                }
            }
            if (!empty) break;
        }
        c->section_empty[s] = empty ? 1 : 0;
        c->section_dirty[s] = empty ? 0 : 1;
    }

    c->generated = true;
    c->light_dirty = true;
    c->modified = false;
    return true;
}

bool world_has_save(const char *save_dir) {
    if (!save_dir || !save_dir[0]) return false;
    char path[512];
    snprintf(path, sizeof(path), "%s/world.dat", save_dir);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint32_t magic = 0;
    bool ok = (fread(&magic, sizeof(magic), 1, f) == 1 && magic == WORLD_MAGIC);
    fclose(f);
    return ok;
}

bool world_save_all(World *w, const void *player_state, size_t player_state_size) {
    if (!w || !w->save_dir[0]) return false;
    ensure_dir(w->save_dir);

    char path[512];
    snprintf(path, sizeof(path), "%s/world.dat", w->save_dir);
    FILE *f = fopen(path, "wb");
    if (!f) return false;

    uint32_t magic = WORLD_MAGIC;
    uint32_t ver = SAVE_VERSION;
    uint32_t ps_size = (uint32_t)player_state_size;

    fwrite(&magic, sizeof(magic), 1, f);
    fwrite(&ver, sizeof(ver), 1, f);
    fwrite(&w->seed, sizeof(w->seed), 1, f);
    fwrite(&w->time_of_day, sizeof(w->time_of_day), 1, f);
    fwrite(&w->day_count, sizeof(w->day_count), 1, f);
    fwrite(&w->tick_count, sizeof(w->tick_count), 1, f);
    fwrite(&ps_size, sizeof(ps_size), 1, f);
    if (ps_size > 0 && player_state) {
        fwrite(player_state, 1, ps_size, f);
    }
    fclose(f);

    for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
        Chunk *c = w->chunks[i];
        if (c && c->loaded && c->generated && c->modified) {
            world_save_chunk_disk(w, c);
        }
    }
    return true;
}

bool world_load_meta(const char *save_dir, uint32_t *out_seed, float *out_time, uint32_t *out_day,
                     void *out_player_state, size_t player_state_size) {
    if (!save_dir || !save_dir[0]) return false;
    char path[512];
    snprintf(path, sizeof(path), "%s/world.dat", save_dir);
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    uint32_t magic = 0, ver = 0, seed = 0, day = 0, ps_size = 0;
    float time_of_day = 0.25f;
    uint64_t tick_count = 0;

    if (fread(&magic, sizeof(magic), 1, f) != 1 || magic != WORLD_MAGIC ||
        fread(&ver, sizeof(ver), 1, f) != 1 || ver != SAVE_VERSION ||
        fread(&seed, sizeof(seed), 1, f) != 1 ||
        fread(&time_of_day, sizeof(time_of_day), 1, f) != 1 ||
        fread(&day, sizeof(day), 1, f) != 1 ||
        fread(&tick_count, sizeof(tick_count), 1, f) != 1 ||
        fread(&ps_size, sizeof(ps_size), 1, f) != 1) {
        fclose(f);
        return false;
    }

    if (out_seed) *out_seed = seed;
    if (out_time) *out_time = time_of_day;
    if (out_day) *out_day = day;

    if (ps_size > 0 && out_player_state && player_state_size > 0) {
        size_t to_read = ps_size < player_state_size ? ps_size : player_state_size;
        if (fread(out_player_state, 1, to_read, f) != to_read) {
            fclose(f);
            return false;
        }
    }

    fclose(f);
    return true;
}
