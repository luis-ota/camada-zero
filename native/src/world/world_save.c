#define _POSIX_C_SOURCE 200809L
#include "core/world_api.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define WORLD_MAGIC 0x44575A43u /* "CZWD" */
#define CHUNK_MAGIC 0x4B435A43u /* "CZCK" */
#define SAVE_VERSION 1u
#define SAVE_PATH_SIZE 512

/* Keep the v1 field order and native representations, including BlockEntity. */
#define WRITE_FIELD(f, field) (fwrite(&(field), sizeof(field), 1, (f)) == 1)
#define READ_FIELD(f, field) (fread(&(field), sizeof(field), 1, (f)) == 1)

typedef struct {
    char path[SAVE_PATH_SIZE];
    char temp[SAVE_PATH_SIZE + 8];
} PendingFile;

static bool chunk_path(const World *w, const Chunk *c, bool flat, char *path) {
    if (w->dimension != DIM_OVERWORLD) {
        int n = snprintf(path, SAVE_PATH_SIZE, "%s/chunks/seed_%08x/%s/c_%d_%d.dat",
                         w->save_dir, (unsigned)w->seed, w->dimension == DIM_NETHER ? "nether" : "end",
                         (int)c->cx, (int)c->cz);
        return n > 0 && n < SAVE_PATH_SIZE;
    }
    int n = flat
        ? snprintf(path, SAVE_PATH_SIZE, "%s/chunks/c_%d_%d.dat",
                   w->save_dir, (int)c->cx, (int)c->cz)
        : snprintf(path, SAVE_PATH_SIZE, "%s/chunks/seed_%08x/c_%d_%d.dat",
                   w->save_dir, (unsigned)w->seed, (int)c->cx, (int)c->cz);
    return n > 0 && n < SAVE_PATH_SIZE;
}

static bool meta_path(const char *dir, char *path) {
    if (!dir || !dir[0]) return false;
    int n = snprintf(path, SAVE_PATH_SIZE, "%s/world.dat", dir);
    return n > 0 && n < SAVE_PATH_SIZE;
}

static FILE *begin_write(PendingFile *file) {
    char *path = file->path;
    struct stat info;
    if (lstat(path, &info) == 0) {
        if (!S_ISREG(info.st_mode)) return NULL;
    } else if (errno != ENOENT) {
        return NULL;
    }
    /* The parent normally exists. Avoid walking the entire mount path on
       every eviction, especially on removable FAT filesystems. */
    snprintf(file->temp, sizeof(file->temp), "%s.XXXXXX", path);
    int fd = mkstemp(file->temp);
    if (fd < 0 && errno == ENOENT) {
        for (char *p = path + 1; *p; p++) {
            if (*p != '/') continue;
            *p = '\0';
            bool ok = mkdir(path, 0755) == 0 || errno == EEXIST;
            *p = '/';
            if (!ok) return NULL;
        }
        snprintf(file->temp, sizeof(file->temp), "%s.XXXXXX", path);
        fd = mkstemp(file->temp);
    }
    if (fd < 0) return NULL;
    FILE *f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(file->temp);
    }
    return f;
}

static bool finish_write(PendingFile *file, FILE *f, bool ok) {
    ok = ok && !ferror(f) && fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (fclose(f) != 0) ok = false;
    if (!ok) unlink(file->temp);
    return ok;
}

static bool publish(PendingFile *file) {
    if (rename(file->temp, file->path) == 0) return true;
    unlink(file->temp);
    return false;
}

/* V1 chunk files lack a seed. Pin the flat directory's original owner before
   world.dat can change, including on an eviction before the first full save.
   An orphan directory has no provable owner, so leave its files untouched. */
static bool flat_chunk_owner(const World *w, bool writing, bool *flat) {
    PendingFile marker;
    snprintf(marker.path, sizeof(marker.path), "%s/chunks/owner.dat", w->save_dir);
    uint32_t magic = CHUNK_MAGIC;
    uint64_t owner = UINT64_MAX;
    FILE *f = fopen(marker.path, "rb");
    if (f) {
        bool ok = READ_FIELD(f, magic) && magic == CHUNK_MAGIC && READ_FIELD(f, owner) &&
                  (owner <= UINT32_MAX || owner == UINT64_MAX) && fgetc(f) == EOF && !ferror(f);
        if (fclose(f) != 0 || !ok) return false;
    } else {
        if (errno != ENOENT) return false;
        char path[SAVE_PATH_SIZE];
        struct stat info;
        if (!meta_path(w->save_dir, path)) return false;
        if (stat(path, &info) == 0) {
            uint32_t seed;
            if (!world_load_meta(w->save_dir, &seed, NULL, NULL, NULL, 0)) return false;
            owner = seed;
        } else {
            if (errno != ENOENT) return false;
            snprintf(path, sizeof(path), "%s/chunks", w->save_dir);
            if (stat(path, &info) != 0) {
                if (errno != ENOENT) return false;
                owner = w->seed;
            }
        }
        if (writing) {
            f = begin_write(&marker);
            if (!f) return false;
            bool ok = WRITE_FIELD(f, magic) && WRITE_FIELD(f, owner);
            if (!finish_write(&marker, f, ok) || !publish(&marker)) return false;
        }
    }
    *flat = owner == w->seed;
    return true;
}

static bool write_layer(FILE *f, const uint8_t *src, uint8_t *buf) {
    uint32_t size = 0;
    for (size_t i = 0; i < CHUNK_VOLUME;) {
        uint8_t val = src[i++];
        unsigned run = 1;
        while (run < 255 && i < CHUNK_VOLUME && src[i] == val) {
            run++;
            i++;
        }
        buf[size++] = (uint8_t)run;
        buf[size++] = val;
    }
    return WRITE_FIELD(f, size) && fwrite(buf, 1, size, f) == size;
}

static bool read_layer(FILE *f, uint8_t *dst, unsigned value_limit) {
    uint32_t size;
    if (!READ_FIELD(f, size) || size > CHUNK_VOLUME * 2 || size % 2) return false;
    size_t used = 0;
    for (uint32_t i = 0; i < size; i += 2) {
        int run = fgetc(f);
        int val = fgetc(f);
        if (run <= 0 || (size_t)run > CHUNK_VOLUME - used || (unsigned)val >= value_limit)
            return false;
        memset(dst + used, val, (size_t)run);
        used += (size_t)run;
    }
    return used == CHUNK_VOLUME;
}

static bool belongs_to(const BlockEntity *be, const Chunk *c) {
    return be->active && cz_div_floor(be->x, CHUNK_W) == c->cx &&
           cz_div_floor(be->z, CHUNK_D) == c->cz;
}

/* Generated loot is deterministic. Keep the initial or last persisted
   contents to detect direct inventory edits without rewriting every village. */
void world_snapshot_entities(World *w, const Chunk *c) {
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        const BlockEntity *be = &w->block_entities[i];
        if (belongs_to(be, c)) w->clean_entities[i] = *be;
        else if (belongs_to(&w->clean_entities[i], c)) w->clean_entities[i].active = false;
    }
}

bool world_chunk_needs_save(const World *w, const Chunk *c) {
    if (!w || !c) return false;
    if (c->modified) return true;
    /* Inventory and furnace changes can bypass world_set_block. */
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        const BlockEntity *be = &w->block_entities[i], *clean = &w->clean_entities[i];
        if ((belongs_to(be, c) || belongs_to(clean, c)) && memcmp(be, clean, sizeof(*be))) return true;
    }
    return false;
}

static bool valid_item(ItemId id) {
    return (unsigned)id < BLOCK_COUNT || (id >= ITEM_STICK && id < ITEM_COUNT);
}

static bool valid_entity(const BlockEntity *be, const Chunk *c) {
    /* Never evaluate a possibly invalid _Bool representation from disk. */
    const bool active = true;
    if (memcmp(&be->active, &active, sizeof(active)) != 0 ||
        !belongs_to(be, c) || be->y < 0 || be->y >= CHUNK_H) return false;
    if (be->type == BE_FURNACE)
        return valid_item(be->data.furnace.input.id) && valid_item(be->data.furnace.fuel.id) &&
               valid_item(be->data.furnace.output.id);
    if (be->type != BE_CHEST) return false;
    for (int i = 0; i < CHEST_SLOTS; i++)
        if (!valid_item(be->data.chest.slots[i].id)) return false;
    return true;
}

static bool valid_biomes(const uint8_t *biomes) {
    for (int i = 0; i < CHUNK_W * CHUNK_D; i++)
        if (biomes[i] >= BIOME_COUNT) return false;
    return true;
}

static bool same_position(const BlockEntity *a, const BlockEntity *b) {
    return a->x == b->x && a->y == b->y && a->z == b->z;
}

static bool stage_chunk(const World *w, const Chunk *c, bool flat, PendingFile *file) {
    if (!c->generated || !chunk_path(w, c, flat, file->path) || !valid_biomes(c->biomes)) return false;
    for (int i = 0; i < CHUNK_VOLUME; i++)
        if (c->blocks[i] >= BLOCK_COUNT) return false;

    const BlockEntity *entities[MAX_BLOCK_ENTITIES];
    uint16_t count = 0;
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        const BlockEntity *be = &w->block_entities[i];
        if (!belongs_to(be, c)) continue;
        if (!valid_entity(be, c)) return false;
        for (uint16_t j = 0; j < count; j++)
            if (same_position(entities[j], be)) return false;
        entities[count++] = be;
    }

    FILE *f = begin_write(file);
    if (!f) return false;
    uint8_t *buf = malloc(CHUNK_VOLUME * 2);
    uint32_t magic = CHUNK_MAGIC, version = SAVE_VERSION;
    bool ok = buf && WRITE_FIELD(f, magic) && WRITE_FIELD(f, version) &&
              WRITE_FIELD(f, c->cx) && WRITE_FIELD(f, c->cz) &&
              WRITE_FIELD(f, c->max_y) && WRITE_FIELD(f, c->biomes) &&
              write_layer(f, c->blocks, buf) && write_layer(f, c->meta, buf) &&
              WRITE_FIELD(f, count);
    free(buf);
    for (uint16_t i = 0; ok && i < count; i++)
        ok = WRITE_FIELD(f, *entities[i]);
    return finish_write(file, f, ok);
}

bool world_save_chunk_disk(World *w, Chunk *c) {
    if (w) world_finish_writeback(w);
    PendingFile file;
    bool flat;
    if (!w || !c || !w->save_dir[0] || !flat_chunk_owner(w, true, &flat) ||
        !stage_chunk(w, c, flat, &file) || !publish(&file))
        return false;
    c->modified = false;
    world_snapshot_entities(w, c);
    return true;
}

static bool read_entities(FILE *f, const Chunk *c, BlockEntity *entities) {
    uint16_t count;
    if (!READ_FIELD(f, count) || count > MAX_BLOCK_ENTITIES) return false;
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++)
        if (belongs_to(&entities[i], c)) entities[i].active = false;

    for (uint16_t i = 0; i < count; i++) {
        BlockEntity be;
        if (!READ_FIELD(f, be) || !valid_entity(&be, c)) return false;
        BlockEntity *slot = NULL;
        for (int j = 0; j < MAX_BLOCK_ENTITIES; j++) {
            BlockEntity *other = &entities[j];
            if (!other->active) {
                if (!slot) slot = other;
            } else if (same_position(other, &be)) {
                return false;
            }
        }
        if (!slot) return false;
        *slot = be;
    }
    return true;
}

static bool repair_doors(Chunk *c) {
    bool changed = false;
    for (int i = 0; i < CHUNK_VOLUME - CHUNK_W * CHUNK_D; i++) {
        int above = i + CHUNK_W * CHUNK_D;
        if (c->blocks[i] != BLOCK_DOOR || (c->meta[i] & 8) || c->blocks[above] != BLOCK_AIR)
            continue;

        /* Legacy cottages face west in a Z wall or north in an X wall.
           The watchtower has a south entrance in a cobblestone wall. */
        int x = i % CHUNK_W, z = (i / CHUNK_W) % CHUNK_D;
        uint8_t left = x > 0 ? c->blocks[i - 1] : BLOCK_AIR;
        uint8_t right = x + 1 < CHUNK_W ? c->blocks[i + 1] : BLOCK_AIR;
        uint8_t front = z > 0 ? c->blocks[i - CHUNK_W] : BLOCK_AIR;
        uint8_t back = z + 1 < CHUNK_D ? c->blocks[i + CHUNK_W] : BLOCK_AIR;
        int x_wall = (left != BLOCK_AIR) + (right != BLOCK_AIR);
        int z_wall = (front != BLOCK_AIR) + (back != BLOCK_AIR);
        uint8_t facing = c->meta[i] & 3;
        if (!facing && z_wall > x_wall) facing = 3;
        else if (!facing && x_wall > z_wall &&
                 (left == BLOCK_COBBLESTONE || right == BLOCK_COBBLESTONE)) facing = 2;
        c->meta[i] = (uint8_t)((c->meta[i] & 4) | facing);
        c->blocks[above] = BLOCK_DOOR;
        c->meta[above] = (uint8_t)(c->meta[i] | 8);
        changed = true;
    }
    return changed;
}

bool world_resolve_chunk_layout(const World *w, bool *flat) {
    return w && w->save_dir[0] && flat && flat_chunk_owner(w, false, flat);
}

WorldChunkLoadResult world_try_load_chunk_disk(World *w, Chunk *c) {
    if (w) world_finish_writeback(w);
    bool flat;
    if (!world_resolve_chunk_layout(w, &flat)) return WORLD_CHUNK_ERROR;
    return world_read_chunk_layout(w, c, flat);
}

WorldChunkLoadResult world_read_chunk_layout(World *w, Chunk *c, bool flat) {
    char path[SAVE_PATH_SIZE];
    if (!w || !c || !w->save_dir[0] ||
        !chunk_path(w, c, flat, path)) return WORLD_CHUNK_ERROR;
    FILE *f = fopen(path, "rb");
    if (!f) return errno == ENOENT ? WORLD_CHUNK_MISSING : WORLD_CHUNK_ERROR;

    uint32_t magic, version;
    int32_t cx, cz;
    uint8_t stored_height, biomes[CHUNK_W * CHUNK_D];
    uint8_t *layers = malloc(CHUNK_VOLUME * 2);
    BlockEntity *entities = malloc(sizeof(w->block_entities));
    if (entities) memcpy(entities, w->block_entities, sizeof(w->block_entities));
    bool ok = layers && entities &&
              READ_FIELD(f, magic) && magic == CHUNK_MAGIC &&
              READ_FIELD(f, version) && version == SAVE_VERSION &&
              READ_FIELD(f, cx) && cx == c->cx && READ_FIELD(f, cz) && cz == c->cz &&
              READ_FIELD(f, stored_height) && READ_FIELD(f, biomes) && valid_biomes(biomes) &&
              read_layer(f, layers, BLOCK_COUNT) && read_layer(f, layers + CHUNK_VOLUME, 256) &&
              read_entities(f, c, entities) && fgetc(f) == EOF && !ferror(f);
    if (fclose(f) != 0) ok = false;
    if (ok) {
        memcpy(w->block_entities, entities, sizeof(w->block_entities));
        memcpy(c->biomes, biomes, sizeof(biomes));
        memcpy(c->blocks, layers, CHUNK_VOLUME);
        memcpy(c->meta, layers + CHUNK_VOLUME, CHUNK_VOLUME);
    }
    free(entities);
    free(layers);
    if (!ok) return WORLD_CHUNK_ERROR;

    c->modified = repair_doors(c);
    /* The v1 height cache can be stale after removing the top block. */
    c->max_y = 0;
    memset(c->section_empty, 1, sizeof(c->section_empty));
    for (int i = 0; i < CHUNK_VOLUME; i++) {
        if (c->blocks[i] == BLOCK_AIR) continue;
        int y = i / (CHUNK_W * CHUNK_D);
        c->max_y = (uint8_t)y;
        c->section_empty[y / SECTION_H] = 0;
    }
    for (int s = 0; s < CHUNK_SECTIONS; s++)
        c->section_dirty[s] = !c->section_empty[s] || c->render_data != NULL;
    c->generated = true;
    c->light_dirty = true;
    return WORLD_CHUNK_LOADED;
}

bool world_load_chunk_disk(World *w, Chunk *c) {
    return world_try_load_chunk_disk(w, c) == WORLD_CHUNK_LOADED;
}

static bool valid_time(float time) {
    /* Check IEEE-754 bits first: handheld builds enable -ffast-math. */
    uint32_t bits;
    memcpy(&bits, &time, sizeof(bits));
    return (bits & 0x7f800000u) != 0x7f800000u && time >= 0.0f && time <= 1.0f;
}

bool world_save_all(World *w, const void *player_state, size_t player_state_size) {
    if (w) world_finish_writeback(w);
    PendingFile meta;
    if (!w || !meta_path(w->save_dir, meta.path) || !valid_time(w->time_of_day) ||
        player_state_size > UINT32_MAX || (player_state_size && !player_state)) return false;
    FILE *f = begin_write(&meta);
    if (!f) return false;
    uint32_t magic = WORLD_MAGIC, version = SAVE_VERSION, size = (uint32_t)player_state_size;
    bool ok = WRITE_FIELD(f, magic) && WRITE_FIELD(f, version) && WRITE_FIELD(f, w->seed) &&
              WRITE_FIELD(f, w->time_of_day) && WRITE_FIELD(f, w->day_count) &&
              WRITE_FIELD(f, w->tick_count) && WRITE_FIELD(f, size) &&
              (!size || fwrite(player_state, 1, size, f) == size);
    if (!finish_write(&meta, f, ok)) return false;

    /* Stage everything before replacing any file. Each rename is atomic;
       v1 has no multi-file transaction. Publish world.dat last. */
    PendingFile *files = calloc(WORLD_MAX_CHUNKS, sizeof(*files));
    Chunk *pending[WORLD_MAX_CHUNKS];
    int count = 0;
    bool flat;
    ok = files && flat_chunk_owner(w, true, &flat);
    for (int i = 0; ok && i < WORLD_MAX_CHUNKS; i++) {
        Chunk *c = w->chunks[i];
        if (!c || !c->loaded || !world_chunk_needs_save(w, c)) continue;
        ok = stage_chunk(w, c, flat, &files[count]);
        if (ok) pending[count++] = c;
    }
    for (int i = 0; i < count; i++) {
        if (ok) ok = publish(&files[i]);
        else unlink(files[i].temp);
    }
    free(files);
    if (!ok) {
        unlink(meta.temp);
        return false;
    }
    if (!publish(&meta)) return false;
    for (int i = 0; i < count; i++) {
        pending[i]->modified = false;
        world_snapshot_entities(w, pending[i]);
    }
    return true;
}

bool world_load_meta_with_ticks(const char *save_dir, uint32_t *out_seed, float *out_time,
                                uint32_t *out_day, uint64_t *out_ticks,
                                void *out_player_state, size_t player_state_size) {
    char path[SAVE_PATH_SIZE];
    if (!meta_path(save_dir, path) || (!out_player_state && player_state_size)) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint32_t magic, version, seed, day, size;
    float time;
    uint64_t ticks;
    struct stat info;
    bool ok = READ_FIELD(f, magic) && magic == WORLD_MAGIC &&
              READ_FIELD(f, version) && version == SAVE_VERSION &&
              READ_FIELD(f, seed) && READ_FIELD(f, time) && valid_time(time) &&
              READ_FIELD(f, day) && READ_FIELD(f, ticks) && READ_FIELD(f, size) &&
              (!out_player_state || size == player_state_size) &&
              fstat(fileno(f), &info) == 0 && S_ISREG(info.st_mode) &&
              info.st_size == (int64_t)size + (int64_t)(5 * sizeof(uint32_t) + sizeof(time) + sizeof(ticks));
    void *player = NULL;
    if (ok && out_player_state && size) {
        player = malloc(size);
        ok = player && fread(player, 1, size, f) == size;
    }
    if (fclose(f) != 0) ok = false;
    if (ok) {
        if (player) memcpy(out_player_state, player, size);
        if (out_seed) *out_seed = seed;
        if (out_time) *out_time = time;
        if (out_day) *out_day = day;
        if (out_ticks) *out_ticks = ticks;
    }
    free(player);
    return ok;
}

bool world_load_meta(const char *save_dir, uint32_t *out_seed, float *out_time, uint32_t *out_day,
                     void *out_player_state, size_t player_state_size) {
    return world_load_meta_with_ticks(save_dir, out_seed, out_time, out_day, NULL,
                                      out_player_state, player_state_size);
}

bool world_has_save(const char *save_dir) {
    return world_load_meta(save_dir, NULL, NULL, NULL, NULL, 0);
}
