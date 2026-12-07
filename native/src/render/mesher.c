#include "core/render_api.h"
#include <GLES2/gl2.h>
#include <stdlib.h>
#include <string.h>

/* Hard uint16_t index bound: 16383 quads * 4 = 65532 verts <= 65535 */
#define MAX_QUADS_PER_PASS 16383
#define MAX_VERTS_PER_PASS (MAX_QUADS_PER_PASS * 4)

typedef struct {
    GLuint opaque_vbo;
    GLuint trans_vbo;
    uint16_t opaque_quads;
    uint16_t trans_quads;
    bool built;
} SectionMesh;

typedef struct {
    SectionMesh sections[CHUNK_SECTIONS];
} RenderChunkData;

static ChunkVertex s_opaque_verts[MAX_VERTS_PER_PASS];
static ChunkVertex s_trans_verts[MAX_VERTS_PER_PASS];
static GLuint s_quad_ibo = 0;

void mesher_init(void) {
    if (s_quad_ibo != 0) return;
    uint16_t *indices = (uint16_t *)malloc(MAX_QUADS_PER_PASS * 6 * sizeof(uint16_t));
    if (!indices) return;
    for (int i = 0; i < MAX_QUADS_PER_PASS; i++) {
        uint16_t base = (uint16_t)(i * 4);
        indices[i * 6 + 0] = (uint16_t)(base + 0);
        indices[i * 6 + 1] = (uint16_t)(base + 1);
        indices[i * 6 + 2] = (uint16_t)(base + 2);
        indices[i * 6 + 3] = (uint16_t)(base + 0);
        indices[i * 6 + 4] = (uint16_t)(base + 2);
        indices[i * 6 + 5] = (uint16_t)(base + 3);
    }
    glGenBuffers(1, &s_quad_ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_quad_ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, MAX_QUADS_PER_PASS * 6 * (GLsizeiptr)sizeof(uint16_t),
                 indices, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    free(indices);
}

void mesher_shutdown(void) {
    if (s_quad_ibo != 0) {
        glDeleteBuffers(1, &s_quad_ibo);
        s_quad_ibo = 0;
    }
}

GLuint mesher_get_quad_ibo(void) {
    return s_quad_ibo;
}

void mesher_free_chunk_data(Chunk *c) {
    if (!c || !c->render_data) return;
    RenderChunkData *rcd = (RenderChunkData *)c->render_data;
    for (int s = 0; s < CHUNK_SECTIONS; s++) {
        if (rcd->sections[s].opaque_vbo) glDeleteBuffers(1, &rcd->sections[s].opaque_vbo);
        if (rcd->sections[s].trans_vbo) glDeleteBuffers(1, &rcd->sections[s].trans_vbo);
    }
    free(rcd);
    c->render_data = NULL;
}

typedef struct {
    const Chunk *grid[3][3];
    bool opaque_lut[BLOCK_COUNT];
} MeshNeighborhood;

static void init_neighborhood(MeshNeighborhood *nb, const World *w, const Chunk *c) {
    for (int dx = -1; dx <= 1; dx++) {
        for (int dz = -1; dz <= 1; dz++) {
            if (dx == 0 && dz == 0) {
                nb->grid[1][1] = c;
            } else {
                const Chunk *nc = world_get_chunk((World *)w, c->cx + dx, c->cz + dz);
                nb->grid[dx + 1][dz + 1] = (nc && nc->loaded && nc->generated) ? nc : NULL;
            }
        }
    }
    for (int i = 0; i < BLOCK_COUNT; i++) {
        nb->opaque_lut[i] = block_is_opaque((BlockId)i);
    }
}

static inline BlockId sample_block_fast(const MeshNeighborhood *nb, int lx, int wy, int lz) {
    if (wy < 0 || wy >= CHUNK_H) return BLOCK_AIR;
    int gx = 1, gz = 1;
    if (lx < 0) { gx = 0; lx += 16; } else if (lx >= 16) { gx = 2; lx -= 16; }
    if (lz < 0) { gz = 0; lz += 16; } else if (lz >= 16) { gz = 2; lz -= 16; }
    const Chunk *tc = nb->grid[gx][gz];
    return tc ? (BlockId)tc->blocks[chunk_idx(lx, wy, lz)] : BLOCK_AIR;
}

static inline uint8_t sample_light_fast(const MeshNeighborhood *nb, int lx, int wy, int lz) {
    if (wy < 0) return light_pack(0, 0);
    if (wy >= CHUNK_H) return light_pack(15, 0);
    int gx = 1, gz = 1;
    if (lx < 0) { gx = 0; lx += 16; } else if (lx >= 16) { gx = 2; lx -= 16; }
    if (lz < 0) { gz = 0; lz += 16; } else if (lz >= 16) { gz = 2; lz -= 16; }
    const Chunk *tc = nb->grid[gx][gz];
    return tc ? tc->light[chunk_idx(lx, wy, lz)] : light_pack(15, 0);
}

static inline int is_occluding_ao(const MeshNeighborhood *nb, int lx, int wy, int lz) {
    BlockId id = sample_block_fast(nb, lx, wy, lz);
    return nb->opaque_lut[(id < BLOCK_COUNT) ? id : 0] ? 1 : 0;
}

static void get_biome_tint(BiomeId b, BlockId id, uint8_t *r, uint8_t *g, uint8_t *bl) {
    if (id != BLOCK_GRASS && id != BLOCK_TALL_GRASS &&
        id != BLOCK_OAK_LEAVES && id != BLOCK_BIRCH_LEAVES && id != BLOCK_SPRUCE_LEAVES) {
        *r = 255; *g = 255; *bl = 255;
        return;
    }
    switch (b) {
        case BIOME_DESERT:    *r = 255; *g = 235; *bl = 185; break;
        case BIOME_TAIGA:     *r = 200; *g = 225; *bl = 205; break;
        case BIOME_SWAMP:     *r = 180; *g = 198; *bl = 160; break;
        case BIOME_MOUNTAINS: *r = 215; *g = 238; *bl = 210; break;
        default:              *r = 255; *g = 255; *bl = 255; break;
    }
}

static uint8_t get_face_tile(const BlockDef *def, BlockId id, int face, uint8_t meta) {
    if (face == 0) return def->tile_top;
    if (face == 1) return def->tile_bottom;
    if (def->tile_front != 0 && def->tile_front != def->tile_side) {
        int front_face = (meta == 1) ? 5 : (meta == 2) ? 3 : (meta == 3) ? 2 : 4;
        if (face == front_face) return def->tile_front;
    }
    if (id == BLOCK_GRASS && face >= 2) return def->tile_side;
    return def->tile_side;
}

static void push_quad(ChunkVertex *buf, int *vert_count, int max_verts,
                      const ChunkVertex v[4], bool flip_diag) {
    if (*vert_count + 4 > max_verts) return;
    int idx = *vert_count;
    if (!flip_diag) {
        buf[idx + 0] = v[0]; buf[idx + 1] = v[1];
        buf[idx + 2] = v[2]; buf[idx + 3] = v[3];
    } else {
        buf[idx + 0] = v[1]; buf[idx + 1] = v[2];
        buf[idx + 2] = v[3]; buf[idx + 3] = v[0];
    }
    *vert_count += 4;
}

/* 0:+Y, 1:-Y, 2:+X, 3:-X, 4:+Z, 5:-Z */
static const int16_t s_face_pos[6][4][3] = {
    {{0,16,0}, {0,16,16}, {16,16,16}, {16,16,0}},
    {{0, 0,0}, {16, 0,0}, {16, 0,16}, {0, 0,16}},
    {{16,0,16},{16,0,0},  {16,16,0},  {16,16,16}},
    {{0, 0,0}, {0, 0,16}, {0, 16,16}, {0, 16,0}},
    {{0, 0,16},{16,0,16}, {16,16,16}, {0, 16,16}},
    {{16,0,0}, {0, 0,0},  {0, 16,0},  {16,16,0}}
};

static const uint8_t s_face_uv[6][4][2] = {
    {{0,0},  {0,16}, {16,16}, {16,0}},
    {{0,0},  {16,0}, {16,16}, {0,16}},
    {{0,16}, {16,16},{16,0},  {0,0}},
    {{0,16}, {16,16},{16,0},  {0,0}},
    {{0,16}, {16,16},{16,0},  {0,0}},
    {{0,16}, {16,16},{16,0},  {0,0}}
};

static const int8_t s_face_norm[6][3] = {
    {0, 1, 0}, {0, -1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}
};

static const float s_face_dir_shade[6] = {
    1.00f, 0.55f, 0.74f, 0.74f, 0.86f, 0.86f
};

static const float s_ao_curve[4] = {0.48f, 0.66f, 0.83f, 1.00f};

static const int8_t s_ao_uv[6][4][2][3] = {
    {{{-1,0,0},{0,0,-1}}, {{-1,0,0},{0,0,1}}, {{1,0,0},{0,0,1}}, {{1,0,0},{0,0,-1}}},
    {{{-1,0,0},{0,0,-1}}, {{1,0,0},{0,0,-1}}, {{1,0,0},{0,0,1}}, {{-1,0,0},{0,0,1}}},
    {{{0,-1,0},{0,0,1}},  {{0,-1,0},{0,0,-1}},{{0,1,0},{0,0,-1}},{{0,1,0},{0,0,1}}},
    {{{0,-1,0},{0,0,-1}}, {{0,-1,0},{0,0,1}}, {{0,1,0},{0,0,1}}, {{0,1,0},{0,0,-1}}},
    {{{-1,0,0},{0,-1,0}}, {{1,0,0},{0,-1,0}}, {{1,0,0},{0,1,0}}, {{-1,0,0},{0,1,0}}},
    {{{1,0,0},{0,-1,0}},  {{-1,0,0},{0,-1,0}},{{-1,0,0},{0,1,0}},{{1,0,0},{0,1,0}}}
};

static void emit_box(ChunkVertex *buf, int *vert_count, int max_verts,
                     int lx, int ly, int lz,
                     int16_t min_x, int16_t min_y, int16_t min_z,
                     int16_t max_x, int16_t max_y, int16_t max_z,
                     uint8_t tile_top, uint8_t tile_side, uint8_t tile_bot,
                     uint8_t sky, uint8_t blk,
                     uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    int16_t bx = (int16_t)(lx * 16), by = (int16_t)(ly * 16), bz = (int16_t)(lz * 16);
    int16_t xs[2] = {(int16_t)(bx + min_x), (int16_t)(bx + max_x)};
    int16_t ys[2] = {(int16_t)(by + min_y), (int16_t)(by + max_y)};
    int16_t zs[2] = {(int16_t)(bz + min_z), (int16_t)(bz + max_z)};
    uint8_t v_top = (uint8_t)(16 - max_y);
    uint8_t v_bot = (uint8_t)(16 - min_y);

    for (int f = 0; f < 6; f++) {
        uint8_t tile = (f == 0) ? tile_top : (f == 1) ? tile_bot : tile_side;
        uint8_t shade = (uint8_t)(s_face_dir_shade[f] * 255.0f);
        ChunkVertex q[4];
        for (int i = 0; i < 4; i++) {
            q[i].x = xs[s_face_pos[f][i][0] > 0 ? 1 : 0];
            q[i].y = ys[s_face_pos[f][i][1] > 0 ? 1 : 0];
            q[i].z = zs[s_face_pos[f][i][2] > 0 ? 1 : 0];
            q[i].u = s_face_uv[f][i][0];
            q[i].v = (f >= 2) ? (s_face_uv[f][i][1] == 0 ? v_top : v_bot) : s_face_uv[f][i][1];
            q[i].tile = tile;
            q[i].sky_light = sky; q[i].block_light = blk; q[i].shade = shade;
            q[i].r = r; q[i].g = g; q[i].b = b; q[i].a = a;
        }
        push_quad(buf, vert_count, max_verts, q, false);
    }
}

static void emit_torch(ChunkVertex *opq_buf, int *opq_cnt,
                       ChunkVertex *trn_buf, int *trn_cnt,
                       int max_verts, int lx, int ly, int lz, uint8_t tile) {
    int16_t bx = (int16_t)(lx * 16), by = (int16_t)(ly * 16), bz = (int16_t)(lz * 16);
    int16_t xs[2] = {(int16_t)(bx + 7), (int16_t)(bx + 9)};
    int16_t ys[2] = {(int16_t)(by + 0), (int16_t)(by + 11)};
    int16_t zs[2] = {(int16_t)(bz + 7), (int16_t)(bz + 9)};
    for (int f = 0; f < 6; f++) {
        uint8_t shade = (f == 0) ? 255 : (uint8_t)(s_face_dir_shade[f] * 255.0f);
        ChunkVertex q[4];
        for (int i = 0; i < 4; i++) {
            q[i].x = xs[s_face_pos[f][i][0] > 0 ? 1 : 0];
            q[i].y = ys[s_face_pos[f][i][1] > 0 ? 1 : 0];
            q[i].z = zs[s_face_pos[f][i][2] > 0 ? 1 : 0];
            q[i].u = (s_face_uv[f][i][0] == 0) ? 7 : 9;
            if (f == 0)      q[i].v = (s_face_uv[f][i][1] == 0) ? 4 : 6;
            else if (f == 1) q[i].v = (s_face_uv[f][i][1] == 0) ? 14 : 16;
            else             q[i].v = (s_face_uv[f][i][1] == 0) ? 4 : 16;
            q[i].tile = tile;
            q[i].sky_light = 15; q[i].block_light = 15; q[i].shade = shade;
            q[i].r = 255; q[i].g = 255; q[i].b = 255; q[i].a = 255;
        }
        push_quad(opq_buf, opq_cnt, max_verts, q, false);
    }

    int16_t hxs[2] = {(int16_t)(bx + 6), (int16_t)(bx + 10)};
    int16_t hys[2] = {(int16_t)(by + 9), (int16_t)(by + 13)};
    int16_t hzs[2] = {(int16_t)(bz + 6), (int16_t)(bz + 10)};
    for (int f = 0; f < 6; f++) {
        ChunkVertex q[4];
        for (int i = 0; i < 4; i++) {
            q[i].x = hxs[s_face_pos[f][i][0] > 0 ? 1 : 0];
            q[i].y = hys[s_face_pos[f][i][1] > 0 ? 1 : 0];
            q[i].z = hzs[s_face_pos[f][i][2] > 0 ? 1 : 0];
            q[i].u = 8; q[i].v = 8; q[i].tile = 0;
            q[i].sky_light = 15; q[i].block_light = 15; q[i].shade = 255;
            q[i].r = 255; q[i].g = 196; q[i].b = 64; q[i].a = 115;
        }
        push_quad(trn_buf, trn_cnt, max_verts, q, false);
    }
}

static void emit_cross(ChunkVertex *buf, int *vert_count, int max_verts,
                       int lx, int ly, int lz, uint8_t tile,
                       uint8_t sky, uint8_t blk, uint8_t r, uint8_t g, uint8_t b) {
    int16_t bx = (int16_t)(lx * 16), by = (int16_t)(ly * 16), bz = (int16_t)(lz * 16);
    static const int16_t diag[4][4][3] = {
        {{2,0,2},   {14,0,14}, {14,16,14}, {2,16,2}},
        {{14,0,14}, {2,0,2},   {2,16,2},   {14,16,14}},
        {{2,0,14},  {14,0,2},  {14,16,2},  {2,16,14}},
        {{14,0,2},  {2,0,14},  {2,16,14},  {14,16,2}}
    };
    for (int d = 0; d < 4; d++) {
        ChunkVertex q[4];
        for (int i = 0; i < 4; i++) {
            q[i].x = (int16_t)(bx + diag[d][i][0]);
            q[i].y = (int16_t)(by + diag[d][i][1]);
            q[i].z = (int16_t)(bz + diag[d][i][2]);
            q[i].u = s_face_uv[4][i][0]; q[i].v = s_face_uv[4][i][1];
            q[i].tile = tile; q[i].sky_light = sky; q[i].block_light = blk;
            q[i].shade = 230; q[i].r = r; q[i].g = g; q[i].b = b; q[i].a = 255;
        }
        push_quad(buf, vert_count, max_verts, q, false);
    }
}

/* 2D Greedy Meshing cell for uniform-AO opaque cube faces */
typedef struct {
    bool valid;
    uint8_t tile;
    uint8_t sky;
    uint8_t blk;
    uint8_t shade;
    uint8_t r, g, b;
} GreedyCell;

static GreedyCell s_greedy_grid[16][16];

static inline bool greedy_eq(const GreedyCell *a, const GreedyCell *b) {
    return a->valid && b->valid &&
           a->tile == b->tile && a->sky == b->sky && b->blk == a->blk &&
           a->shade == b->shade && a->r == b->r && a->g == b->g && a->b == b->b;
}

static void emit_greedy_quad(int face, int d, int u0, int v0, int w, int h,
                             const GreedyCell *cell, int *opq_verts) {
    int16_t p00 = (int16_t)(u0 * 16), p01 = (int16_t)((u0 + w) * 16);
    int16_t q00 = (int16_t)(v0 * 16), q01 = (int16_t)((v0 + h) * 16);
    int16_t d0 = (int16_t)(d * 16), d1 = (int16_t)((d + 1) * 16);
    uint8_t uw = (uint8_t)(w * 16), vh = (uint8_t)(h * 16);

    ChunkVertex q[4];
    for (int i = 0; i < 4; i++) {
        q[i].tile = cell->tile;
        q[i].sky_light = cell->sky;
        q[i].block_light = cell->blk;
        q[i].shade = cell->shade;
        q[i].r = cell->r; q[i].g = cell->g; q[i].b = cell->b; q[i].a = 255;
    }

    switch (face) {
        case 0: /* +Y: u=x, v=z, d=y */
            q[0].x=p00; q[0].y=d1; q[0].z=q00; q[0].u=0;  q[0].v=0;
            q[1].x=p00; q[1].y=d1; q[1].z=q01; q[1].u=0;  q[1].v=vh;
            q[2].x=p01; q[2].y=d1; q[2].z=q01; q[2].u=uw; q[2].v=vh;
            q[3].x=p01; q[3].y=d1; q[3].z=q00; q[3].u=uw; q[3].v=0;
            break;
        case 1: /* -Y: u=x, v=z, d=y */
            q[0].x=p00; q[0].y=d0; q[0].z=q00; q[0].u=0;  q[0].v=0;
            q[1].x=p01; q[1].y=d0; q[1].z=q00; q[1].u=uw; q[1].v=0;
            q[2].x=p01; q[2].y=d0; q[2].z=q01; q[2].u=uw; q[2].v=vh;
            q[3].x=p00; q[3].y=d0; q[3].z=q01; q[3].u=0;  q[3].v=vh;
            break;
        case 2: /* +X: u=z, v=y, d=x */
            q[0].x=d1; q[0].y=q00; q[0].z=p01; q[0].u=0;  q[0].v=vh;
            q[1].x=d1; q[1].y=q00; q[1].z=p00; q[1].u=uw; q[1].v=vh;
            q[2].x=d1; q[2].y=q01; q[2].z=p00; q[2].u=uw; q[2].v=0;
            q[3].x=d1; q[3].y=q01; q[3].z=p01; q[3].u=0;  q[3].v=0;
            break;
        case 3: /* -X: u=z, v=y, d=x */
            q[0].x=d0; q[0].y=q00; q[0].z=p00; q[0].u=0;  q[0].v=vh;
            q[1].x=d0; q[1].y=q00; q[1].z=p01; q[1].u=uw; q[1].v=vh;
            q[2].x=d0; q[2].y=q01; q[2].z=p01; q[2].u=uw; q[2].v=0;
            q[3].x=d0; q[3].y=q01; q[3].z=p00; q[3].u=0;  q[3].v=0;
            break;
        case 4: /* +Z: u=x, v=y, d=z */
            q[0].x=p00; q[0].y=q00; q[0].z=d1; q[0].u=0;  q[0].v=vh;
            q[1].x=p01; q[1].y=q00; q[1].z=d1; q[1].u=uw; q[1].v=vh;
            q[2].x=p01; q[2].y=q01; q[2].z=d1; q[2].u=uw; q[2].v=0;
            q[3].x=p00; q[3].y=q01; q[3].z=d1; q[3].u=0;  q[3].v=0;
            break;
        default: /* 5: -Z: u=x, v=y, d=z */
            q[0].x=p01; q[0].y=q00; q[0].z=d0; q[0].u=0;  q[0].v=vh;
            q[1].x=p00; q[1].y=q00; q[1].z=d0; q[1].u=uw; q[1].v=vh;
            q[2].x=p00; q[2].y=q01; q[2].z=d0; q[2].u=uw; q[2].v=0;
            q[3].x=p01; q[3].y=q01; q[3].z=d0; q[3].u=0;  q[3].v=0;
            break;
    }
    push_quad(s_opaque_verts, opq_verts, MAX_VERTS_PER_PASS, q, false);
}

void mesher_build_section(const World *w, Chunk *c, int sec_y, bool ao_enabled) {
    if (!c || sec_y < 0 || sec_y >= CHUNK_SECTIONS) return;
    if (!c->render_data) {
        c->render_data = calloc(1, sizeof(RenderChunkData));
        if (!c->render_data) return;
    }
    RenderChunkData *rcd = (RenderChunkData *)c->render_data;
    SectionMesh *sm = &rcd->sections[sec_y];

    int opq_verts = 0;
    int trn_verts = 0;
    int y_base = sec_y * SECTION_H;

    /* Fast empty-section check: skip 4096-block loop if all air */
    const uint8_t *sec_ptr = &c->blocks[chunk_idx(0, y_base, 0)];
    bool all_air = true;
    for (int i = 0; i < 4096; i++) {
        if (sec_ptr[i] != BLOCK_AIR) { all_air = false; break; }
    }
    if (all_air) {
        if (sm->opaque_vbo) { glDeleteBuffers(1, &sm->opaque_vbo); sm->opaque_vbo = 0; }
        if (sm->trans_vbo)  { glDeleteBuffers(1, &sm->trans_vbo);  sm->trans_vbo = 0; }
        sm->opaque_quads = 0;
        sm->trans_quads = 0;
        c->section_empty[sec_y] = 1;
        sm->built = true;
        c->section_dirty[sec_y] = 0;
        return;
    }

    MeshNeighborhood nb_cache;
    init_neighborhood(&nb_cache, w, c);

    /* Pass 1: Special shapes & translucent/fluid cubes */
    for (int ly = 0; ly < SECTION_H; ly++) {
        int wy = y_base + ly;
        for (int lz = 0; lz < CHUNK_D; lz++) {
            for (int lx = 0; lx < CHUNK_W; lx++) {
                BlockId id = (BlockId)c->blocks[chunk_idx(lx, wy, lz)];
                if (id == BLOCK_AIR) continue;

                const BlockDef *def = block_get_def(id);
                if (def->shape == RENDER_SHAPE_CUBE && !def->transparent && !def->fluid) {
                    continue; /* Handled by Pass 2 Greedy Mesher */
                }

                uint8_t meta = c->meta[chunk_idx(lx, wy, lz)];
                BiomeId biome = (BiomeId)c->biomes[(lz << 4) | lx];
                uint8_t tr, tg, tb;
                get_biome_tint(biome, id, &tr, &tg, &tb);

                uint8_t packed_self = c->light[chunk_idx(lx, wy, lz)];
                uint8_t self_sky = light_get_sky(packed_self);
                uint8_t self_blk = light_get_block(packed_self);

                if (def->shape == RENDER_SHAPE_CROSS) {
                    emit_cross(s_trans_verts, &trn_verts, MAX_VERTS_PER_PASS,
                               lx, ly, lz, def->tile_side, self_sky, self_blk, tr, tg, tb);
                } else if (def->shape == RENDER_SHAPE_TORCH) {
                    emit_torch(s_opaque_verts, &opq_verts, s_trans_verts, &trn_verts,
                               MAX_VERTS_PER_PASS, lx, ly, lz, def->tile_side);
                } else if (def->shape == RENDER_SHAPE_SLAB || def->shape == RENDER_SHAPE_BED) {
                    emit_box(s_opaque_verts, &opq_verts, MAX_VERTS_PER_PASS,
                             lx, ly, lz, 0, 0, 0, 16, 8, 16,
                             def->tile_top, def->tile_side, def->tile_bottom,
                             self_sky, self_blk, tr, tg, tb, 255);
                } else if (def->shape == RENDER_SHAPE_SNOW_LAYER) {
                    emit_box(s_opaque_verts, &opq_verts, MAX_VERTS_PER_PASS,
                             lx, ly, lz, 0, 0, 0, 16, 2, 16,
                             def->tile_top, def->tile_side, def->tile_bottom,
                             self_sky, self_blk, 255, 255, 255, 255);
                } else if (def->shape == RENDER_SHAPE_CACTUS) {
                    emit_box(s_opaque_verts, &opq_verts, MAX_VERTS_PER_PASS,
                             lx, ly, lz, 1, 0, 1, 15, 16, 15,
                             def->tile_top, def->tile_side, def->tile_bottom,
                             self_sky, self_blk, 255, 255, 255, 255);
                } else if (def->shape == RENDER_SHAPE_LADDER) {
                    emit_box(s_trans_verts, &trn_verts, MAX_VERTS_PER_PASS,
                             lx, ly, lz, 0, 0, 14, 16, 16, 16,
                             def->tile_side, def->tile_side, def->tile_side,
                             self_sky, self_blk, 255, 255, 255, 255);
                } else if (def->shape == RENDER_SHAPE_DOOR) {
                    emit_box(s_trans_verts, &trn_verts, MAX_VERTS_PER_PASS,
                             lx, ly, lz, 0, 0, 0, 16, 16, 3,
                             def->tile_side, def->tile_side, def->tile_side,
                             self_sky, self_blk, 255, 255, 255, 255);
                } else {
                    /* Transparent/fluid cube (water, glass, leaves, ice) */
                    uint8_t alpha = (id == BLOCK_WATER) ? 185 : (id == BLOCK_ICE) ? 195 : 255;
                    int16_t top_y = 16;
                    if (def->fluid) {
                        BlockId above = sample_block_fast(&nb_cache, lx, wy + 1, lz);
                        if (above != id) top_y = 14;
                    }
                    for (int f = 0; f < 6; f++) {
                        int nx = lx + s_face_norm[f][0];
                        int ny = wy + s_face_norm[f][1];
                        int nz = lz + s_face_norm[f][2];
                        BlockId nb = sample_block_fast(&nb_cache, nx, ny, nz);
                        bool nb_opaque = nb_cache.opaque_lut[(nb < BLOCK_COUNT) ? nb : 0];
                        if (nb_opaque) continue;
                        if ((def->fluid || id == BLOCK_GLASS || id == BLOCK_ICE) && nb == id) continue;

                        uint8_t nl = sample_light_fast(&nb_cache, nx, ny, nz);
                        uint8_t n_sky = light_get_sky(nl);
                        uint8_t n_blk = light_get_block(nl);
                        if (def->light_emit > n_blk) n_blk = def->light_emit;

                        uint8_t tile = get_face_tile(def, id, f, meta);
                        uint8_t shade = (uint8_t)(s_face_dir_shade[f] * 255.0f);
                        ChunkVertex q[4];
                        for (int i = 0; i < 4; i++) {
                            q[i].x = (int16_t)(lx * 16 + s_face_pos[f][i][0]);
                            q[i].y = (int16_t)(ly * 16 + (s_face_pos[f][i][1] > 0 ? top_y : 0));
                            q[i].z = (int16_t)(lz * 16 + s_face_pos[f][i][2]);
                            q[i].u = s_face_uv[f][i][0]; q[i].v = s_face_uv[f][i][1];
                            q[i].tile = tile; q[i].sky_light = n_sky; q[i].block_light = n_blk;
                            q[i].shade = shade; q[i].r = tr; q[i].g = tg; q[i].b = tb; q[i].a = alpha;
                        }
                        push_quad(s_trans_verts, &trn_verts, MAX_VERTS_PER_PASS, q, false);
                    }
                }
            }
        }
    }

    /* Pass 2: 2D Greedy Meshing for all opaque CUBE faces */
    for (int f = 0; f < 6; f++) {
        for (int d = 0; d < 16; d++) {
            memset(s_greedy_grid, 0, sizeof(s_greedy_grid));
            for (int v = 0; v < 16; v++) {
                for (int u = 0; u < 16; u++) {
                    int lx = (f <= 1 || f >= 4) ? u : d;
                    int ly = (f <= 1) ? d : v;
                    int lz = (f <= 1) ? v : (f <= 3) ? u : d;
                    int wy = y_base + ly;

                    BlockId id = (BlockId)c->blocks[chunk_idx(lx, wy, lz)];
                    if (id == BLOCK_AIR) continue;
                    const BlockDef *def = block_get_def(id);
                    if (def->shape != RENDER_SHAPE_CUBE || def->transparent || def->fluid) continue;

                    int nx = lx + s_face_norm[f][0];
                    int ny = wy + s_face_norm[f][1];
                    int nz = lz + s_face_norm[f][2];
                    BlockId nb = sample_block_fast(&nb_cache, nx, ny, nz);
                    if (nb_cache.opaque_lut[(nb < BLOCK_COUNT) ? nb : 0]) continue;

                    uint8_t meta = c->meta[chunk_idx(lx, wy, lz)];
                    BiomeId biome = (BiomeId)c->biomes[(lz << 4) | lx];
                    uint8_t tr, tg, tb;
                    get_biome_tint(biome, id, &tr, &tg, &tb);

                    uint8_t nl = sample_light_fast(&nb_cache, nx, ny, nz);
                    uint8_t n_sky = light_get_sky(nl);
                    uint8_t n_blk = light_get_block(nl);
                    if (def->light_emit > n_blk) n_blk = def->light_emit;
                    uint8_t tile = get_face_tile(def, id, f, meta);

                    int ao[4] = {3, 3, 3, 3};
                    if (ao_enabled) {
                        for (int i = 0; i < 4; i++) {
                            int ux = s_ao_uv[f][i][0][0], uy = s_ao_uv[f][i][0][1], uz = s_ao_uv[f][i][0][2];
                            int vx2 = s_ao_uv[f][i][1][0], vy2 = s_ao_uv[f][i][1][1], vz2 = s_ao_uv[f][i][1][2];
                            int s1 = is_occluding_ao(&nb_cache, nx + ux, ny + uy, nz + uz);
                            int s2 = is_occluding_ao(&nb_cache, nx + vx2, ny + vy2, nz + vz2);
                            int cr = (s1 && s2) ? 1 : is_occluding_ao(&nb_cache, nx + ux + vx2, ny + uy + vy2, nz + uz + vz2);
                            ao[i] = (s1 && s2) ? 0 : (3 - (s1 + s2 + cr));
                        }
                    }

                    if (ao[0] == ao[1] && ao[1] == ao[2] && ao[2] == ao[3]) {
                        s_greedy_grid[v][u] = (GreedyCell){
                            true, tile, n_sky, n_blk,
                            (uint8_t)(s_face_dir_shade[f] * s_ao_curve[ao[0]] * 255.0f),
                            tr, tg, tb
                        };
                    } else {
                        /* Non-uniform AO: emit crisp 1x1 quad with diagonal flip */
                        ChunkVertex q[4];
                        for (int i = 0; i < 4; i++) {
                            q[i].x = (int16_t)(lx * 16 + s_face_pos[f][i][0]);
                            q[i].y = (int16_t)(ly * 16 + s_face_pos[f][i][1]);
                            q[i].z = (int16_t)(lz * 16 + s_face_pos[f][i][2]);
                            q[i].u = s_face_uv[f][i][0]; q[i].v = s_face_uv[f][i][1];
                            q[i].tile = tile; q[i].sky_light = n_sky; q[i].block_light = n_blk;
                            q[i].shade = (uint8_t)(s_face_dir_shade[f] * s_ao_curve[ao[i]] * 255.0f);
                            q[i].r = tr; q[i].g = tg; q[i].b = tb; q[i].a = 255;
                        }
                        push_quad(s_opaque_verts, &opq_verts, MAX_VERTS_PER_PASS,
                                  q, (ao[0] + ao[2]) < (ao[1] + ao[3]));
                    }
                }
            }

            /* Merge uniform-AO cells in 2D (capped at 15x15 so uint8_t UV <= 240) */
            for (int v = 0; v < 16; v++) {
                for (int u = 0; u < 16; u++) {
                    if (!s_greedy_grid[v][u].valid) continue;
                    GreedyCell key = s_greedy_grid[v][u];
                    int w_run = 1;
                    while (u + w_run < 16 && w_run < 15 && greedy_eq(&key, &s_greedy_grid[v][u + w_run])) {
                        w_run++;
                    }
                    int h_run = 1;
                    while (v + h_run < 16 && h_run < 15) {
                        bool row_ok = true;
                        for (int k = 0; k < w_run; k++) {
                            if (!greedy_eq(&key, &s_greedy_grid[v + h_run][u + k])) {
                                row_ok = false;
                                break;
                            }
                        }
                        if (!row_ok) break;
                        h_run++;
                    }
                    for (int dy = 0; dy < h_run; dy++) {
                        for (int dx = 0; dx < w_run; dx++) {
                            s_greedy_grid[v + dy][u + dx].valid = false;
                        }
                    }
                    emit_greedy_quad(f, d, u, v, w_run, h_run, &key, &opq_verts);
                }
            }
        }
    }

    /* Enforce hard uint16_t IBO vertex bound */
    if (opq_verts > MAX_VERTS_PER_PASS) opq_verts = MAX_VERTS_PER_PASS;
    if (trn_verts > MAX_VERTS_PER_PASS) trn_verts = MAX_VERTS_PER_PASS;

    sm->opaque_quads = (uint16_t)(opq_verts / 4);
    sm->trans_quads = (uint16_t)(trn_verts / 4);
    c->section_empty[sec_y] = (opq_verts == 0 && trn_verts == 0) ? 1 : 0;

    if (opq_verts > 0) {
        if (!sm->opaque_vbo) glGenBuffers(1, &sm->opaque_vbo);
        glBindBuffer(GL_ARRAY_BUFFER, sm->opaque_vbo);
        glBufferData(GL_ARRAY_BUFFER, opq_verts * (GLsizeiptr)sizeof(ChunkVertex),
                     s_opaque_verts, GL_STATIC_DRAW);
    } else if (sm->opaque_vbo) {
        glDeleteBuffers(1, &sm->opaque_vbo);
        sm->opaque_vbo = 0;
    }

    if (trn_verts > 0) {
        if (!sm->trans_vbo) glGenBuffers(1, &sm->trans_vbo);
        glBindBuffer(GL_ARRAY_BUFFER, sm->trans_vbo);
        glBufferData(GL_ARRAY_BUFFER, trn_verts * (GLsizeiptr)sizeof(ChunkVertex),
                     s_trans_verts, GL_STATIC_DRAW);
    } else if (sm->trans_vbo) {
        glDeleteBuffers(1, &sm->trans_vbo);
        sm->trans_vbo = 0;
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    sm->built = true;
    c->section_dirty[sec_y] = 0;
}
