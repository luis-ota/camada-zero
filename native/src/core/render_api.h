#ifndef CZ_CORE_RENDER_API_H
#define CZ_CORE_RENDER_API_H

#include "types.h"
#include "blocks.h"
#include "world_api.h"

/* Compact 16-byte aligned vertex for Mali-G31 GLES2 */
typedef struct {
    int16_t x, y, z;          /* Fixed-point 1/16th block in section local space (0..256) */
    uint8_t u, v;             /* Local UV (0..16) */
    uint8_t tile;             /* Atlas tile index (0..255) */
    uint8_t sky_light;        /* 0..15 */
    uint8_t block_light;      /* 0..15 */
    uint8_t shade;            /* AO + directional face shade (0..255) */
    uint8_t r, g, b, a;       /* Tint color (biome grass/leaves tint, white=255) */
} ChunkVertex;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float life, max_life;
    float size;
    uint8_t r, g, b, a;
    bool active;
} Particle;

typedef struct {
    float x, y, z;
    float yaw, pitch;
    float fov_deg;
    Mat4 view;
    Mat4 proj;
    Mat4 vp;
    float frustum[6][4];
} Camera;

typedef struct {
    int sections_drawn;
    int triangles_drawn;
    int draw_calls;
    int chunks_meshed_this_frame;
} RenderStats;

typedef struct Renderer Renderer;

/* Forward declarations to avoid circular includes */
struct GameState;

/* Renderer lifecycle & frame pass (render/renderer.c) */
Renderer *renderer_create(void);
void renderer_destroy(Renderer *r);
void renderer_set_render_distance(Renderer *r, int radius_chunks);
void renderer_set_ao(Renderer *r, bool enabled);
void renderer_set_resolution_scale(Renderer *r, float scale);

void renderer_begin_frame(Renderer *r, struct GameState *gs);
void renderer_render_world(Renderer *r, struct GameState *gs);
void renderer_end_frame(Renderer *r);

void renderer_free_chunk_data(Renderer *r, Chunk *c);
RenderStats renderer_get_stats(const Renderer *r);
uint32_t renderer_get_atlas_tex(const Renderer *r);

/* Procedural 16x16 texture atlas (render/atlas.c) */
#define ATLAS_COLS 16
#define ATLAS_ROWS 16
#define ATLAS_TILE_PX 16
#define ATLAS_W (ATLAS_COLS * ATLAS_TILE_PX)
#define ATLAS_H (ATLAS_ROWS * ATLAS_TILE_PX)
void atlas_generate_rgba(uint8_t *out_rgba); /* Size: ATLAS_W * ATLAS_H * 4 */

/* Particles (render/entity_render.c) */
void particles_init(Particle *pool);
void particles_spawn_block_break(Particle *pool, float x, float y, float z, BlockId id, int count);
void particles_spawn_burst(Particle *pool, float x, float y, float z, uint8_t r, uint8_t g, uint8_t b, int count);
void particles_update(Particle *pool, float dt);

/* 2D helper draw calls used by UI (render/renderer.c) */
void renderer_begin_2d(Renderer *r);
void renderer_draw_rect(Renderer *r, float x, float y, float w, float h, uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca);
void renderer_draw_atlas_tile(Renderer *r, float x, float y, float w, float h, uint8_t tile, uint8_t tint_r, uint8_t tint_g, uint8_t tint_b, uint8_t tint_a);
void renderer_end_2d(Renderer *r);

#endif /* CZ_CORE_RENDER_API_H */
