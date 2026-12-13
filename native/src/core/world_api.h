#ifndef CZ_CORE_WORLD_API_H
#define CZ_CORE_WORLD_API_H

#include "types.h"
#include "blocks.h"

typedef enum {
    BIOME_PLAINS = 0,
    BIOME_FOREST,
    BIOME_DESERT,
    BIOME_TAIGA,
    BIOME_MOUNTAINS,
    BIOME_SWAMP,
    BIOME_OCEAN,
    BIOME_COUNT
} BiomeId;

typedef enum {
    BE_NONE = 0,
    BE_CHEST,
    BE_FURNACE
} BlockEntityType;

#define CHEST_SLOTS 27

typedef struct {
    BlockEntityType type;
    int32_t x, y, z;
    bool active;
    union {
        struct {
            ItemStack slots[CHEST_SLOTS];
        } chest;
        struct {
            ItemStack input;
            ItemStack fuel;
            ItemStack output;
            uint16_t burn_ticks;
            uint16_t burn_max;
            uint16_t cook_ticks;
            uint16_t cook_max;
        } furnace;
    } data;
} BlockEntity;

typedef struct {
    int32_t cx, cz;
    bool loaded;
    bool generated;
    bool light_dirty;
    bool modified;            /* Needs saving */
    uint8_t section_dirty[CHUNK_SECTIONS];
    uint8_t section_empty[CHUNK_SECTIONS];
    uint8_t max_y;            /* Highest non-air block Y */

    /* Indexed as (y * CHUNK_D * CHUNK_W) + (z * CHUNK_W) + x */
    uint8_t blocks[CHUNK_VOLUME];
    uint8_t meta[CHUNK_VOLUME];
    uint8_t light[CHUNK_VOLUME]; /* High 4 bits: sky light (0..15), Low 4 bits: block light (0..15) */
    uint8_t biomes[CHUNK_W * CHUNK_D];

    /* Opaque pointer to renderer-owned GPU meshes (RenderChunkData*) */
    void *render_data;
} Chunk;

typedef struct World World;
typedef enum { DIM_OVERWORLD, DIM_NETHER, DIM_END, DIM_COUNT } Dimension;

typedef struct {
    double (*now)(void);
    double read, write, wait, light, mesh, generate, release, background;
    double fluids, relight;
    unsigned writes, gravity, liquids;
} StreamProfile;

static inline double profile_time(const StreamProfile *p) {
    return p->now ? p->now() : 0;
}

#define PROFILE_STAGE(p, field, action) do { \
    double stage_start = profile_time(p); \
    action; \
    (p)->field += profile_time(p) - stage_start; \
} while (0)

struct World {
    Dimension dimension;
    StreamProfile profile;
    uint32_t seed;
    char save_dir[256];
    float time_of_day;        /* 0.0 .. 1.0 (0.0=dawn, 0.25=noon, 0.5=dusk, 0.75=midnight) */
    uint32_t day_count;
    uint64_t tick_count;

    int32_t center_cx;
    int32_t center_cz;
    int32_t load_radius;
    uint32_t chunks_installed;
    struct Writeback *writeback;

    Chunk *chunks[WORLD_MAX_CHUNKS];
    BlockEntity block_entities[MAX_BLOCK_ENTITIES];
    BlockEntity clean_entities[MAX_BLOCK_ENTITIES];

    /* Pending fluid / gravity update ring buffer */
    IVec3 fluid_queue[2048];
    int fluid_head;
    int fluid_tail;
};

static inline int chunk_idx(int x, int y, int z) {
    return (y << 8) | (z << 4) | x;
}

static inline uint8_t light_get_sky(uint8_t packed) { return (packed >> 4) & 0x0F; }
static inline uint8_t light_get_block(uint8_t packed) { return packed & 0x0F; }
static inline uint8_t light_pack(uint8_t sky, uint8_t blk) { return (uint8_t)(((sky & 0x0F) << 4) | (blk & 0x0F)); }

/* World lifecycle & chunk access (world/chunk.c) */
World *world_create(uint32_t seed, const char *save_dir);
void world_destroy(World *w);
void world_update_streaming(World *w, float player_x, float player_z, int render_radius);

Chunk *world_get_chunk(World *w, int32_t cx, int32_t cz);
const Chunk *world_get_chunk_const(const World *w, int32_t cx, int32_t cz);
BlockId world_get_block(const World *w, int32_t x, int32_t y, int32_t z);
uint8_t world_get_meta(const World *w, int32_t x, int32_t y, int32_t z);
uint8_t world_get_light(const World *w, int32_t x, int32_t y, int32_t z);
BiomeId world_get_biome(const World *w, int32_t x, int32_t z);
const char *biome_get_name(BiomeId id);
int32_t world_get_surface_y(const World *w, int32_t x, int32_t z);

void world_set_block(World *w, int32_t x, int32_t y, int32_t z, BlockId id, uint8_t meta);
void world_set_meta(World *w, int32_t x, int32_t y, int32_t z, uint8_t meta);

/* Block entities (world/chunk.c) */
BlockEntity *world_get_block_entity(World *w, int32_t x, int32_t y, int32_t z);
BlockEntity *world_create_block_entity(World *w, BlockEntityType type, int32_t x, int32_t y, int32_t z);
void world_remove_block_entity(World *w, int32_t x, int32_t y, int32_t z);

/* Terrain generation (world/worldgen.c) */
void worldgen_generate_chunk(World *w, Chunk *c);
BiomeId worldgen_sample_biome(uint32_t seed, int32_t x, int32_t z);
void worldgen_find_spawn(World *w, float *out_x, float *out_y, float *out_z);

/* Lighting (world/lighting.c) */
void lighting_compute_chunk(World *w, Chunk *c);
void lighting_update_at(World *w, int32_t x, int32_t y, int32_t z);

/* Fluids & gravity (world/fluids.c) */
void fluids_schedule_around(World *w, int32_t x, int32_t y, int32_t z);
void fluids_tick(World *w);

/* Save / load (world/world_save.c) */
typedef enum {
    WORLD_CHUNK_MISSING,
    WORLD_CHUNK_LOADED,
    WORLD_CHUNK_ERROR
} WorldChunkLoadResult;

bool world_chunk_needs_save(const World *w, const Chunk *c);
bool world_save_chunk_disk(World *w, Chunk *c);
bool world_save_all(World *w, const void *player_state, size_t player_state_size);
/* Player data is opaque. Supply the exact saved size or NULL and zero to skip it. */
bool world_load_meta_with_ticks(const char *save_dir, uint32_t *out_seed, float *out_time,
                                uint32_t *out_day, uint64_t *out_ticks,
                                void *out_player_state, size_t player_state_size);
bool world_load_meta(const char *save_dir, uint32_t *out_seed, float *out_time, uint32_t *out_day,
                     void *out_player_state, size_t player_state_size);
/* Only WORLD_CHUNK_MISSING permits procedural generation. */
WorldChunkLoadResult world_try_load_chunk_disk(World *w, Chunk *c);
/* Valid for one streaming pass after all outgoing chunks have been saved. */
bool world_resolve_chunk_layout(const World *w, bool *flat);
void world_snapshot_entities(World *w, const Chunk *c);
void world_finish_writeback(World *w);
WorldChunkLoadResult world_read_chunk_layout(World *w, Chunk *c, bool flat);
bool world_load_chunk_disk(World *w, Chunk *c);
bool world_has_save(const char *save_dir);

#endif /* CZ_CORE_WORLD_API_H */
