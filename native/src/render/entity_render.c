#include "core/render_api.h"
#include "core/game.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float x, y, z;
    float u, v;
    uint8_t r, g, b, a;
} RenderVert3D;

extern void renderer_draw_3d_tris(Renderer *r, const RenderVert3D *verts, int vert_count);

static float rand_range(float lo, float hi) {
    return lo + ((float)(rand() % 1000) / 1000.0f) * (hi - lo);
}

void particles_init(Particle *pool) {
    if (pool) memset(pool, 0, sizeof(Particle) * MAX_PARTICLES);
}

static void spawn_one_particle(Particle *pool, float x, float y, float z,
                               float vx, float vy, float vz,
                               float life, float size,
                               uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (!pool) return;
    int slot = -1;
    float min_life = 9999.0f;
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (!pool[i].active) {
            slot = i;
            break;
        }
        if (pool[i].life < min_life) {
            min_life = pool[i].life;
            slot = i;
        }
    }
    if (slot < 0) return;
    Particle *p = &pool[slot];
    p->x = x; p->y = y; p->z = z;
    p->vx = vx; p->vy = vy; p->vz = vz;
    p->life = life;
    p->max_life = life;
    p->size = size;
    p->r = r; p->g = g; p->b = b; p->a = a;
    p->active = true;
}

void particles_spawn_block_break(Particle *pool, float x, float y, float z, BlockId id, int count) {
    uint8_t r = 140, g = 140, b = 140;
    switch (id) {
        case BLOCK_GRASS: case BLOCK_OAK_LEAVES: case BLOCK_TALL_GRASS:
            r = 86; g = 158; b = 56; break;
        case BLOCK_DIRT: case BLOCK_FARMLAND:
            r = 134; g = 96; b = 67; break;
        case BLOCK_SAND: case BLOCK_SANDSTONE:
            r = 220; g = 204; b = 148; break;
        case BLOCK_OAK_LOG: case BLOCK_OAK_PLANKS:
            r = 156; g = 116; b = 68; break;
        case BLOCK_WATER:
            r = 56; g = 128; b = 224; break;
        case BLOCK_LAVA:
            r = 245; g = 120; b = 24; break;
        case BLOCK_DIAMOND_ORE: case BLOCK_DIAMOND_BLOCK:
            r = 78; g = 232; b = 222; break;
        case BLOCK_GOLD_ORE: case BLOCK_GOLD_BLOCK:
            r = 248; g = 210; b = 52; break;
        case BLOCK_TNT:
            r = 198; g = 46; b = 40; break;
        default: break;
    }
    for (int i = 0; i < count; i++) {
        spawn_one_particle(pool,
                           x + rand_range(0.15f, 0.85f),
                           y + rand_range(0.15f, 0.85f),
                           z + rand_range(0.15f, 0.85f),
                           rand_range(-2.2f, 2.2f),
                           rand_range(1.2f, 3.8f),
                           rand_range(-2.2f, 2.2f),
                           rand_range(0.35f, 0.70f),
                           rand_range(0.06f, 0.11f),
                           r, g, b, 255);
    }
}

void particles_spawn_burst(Particle *pool, float x, float y, float z,
                           uint8_t r, uint8_t g, uint8_t b, int count) {
    for (int i = 0; i < count; i++) {
        spawn_one_particle(pool,
                           x + rand_range(-0.25f, 0.25f),
                           y + rand_range(-0.25f, 0.25f),
                           z + rand_range(-0.25f, 0.25f),
                           rand_range(-3.0f, 3.0f),
                           rand_range(1.0f, 4.5f),
                           rand_range(-3.0f, 3.0f),
                           rand_range(0.30f, 0.65f),
                           rand_range(0.06f, 0.12f),
                           r, g, b, 255);
    }
}

void particles_update(Particle *pool, float dt) {
    if (!pool) return;
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &pool[i];
        if (!p->active) continue;
        p->life -= dt;
        if (p->life <= 0.0f) {
            p->active = false;
            continue;
        }
        p->vy -= 14.0f * dt;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->z += p->vz * dt;
    }
}

#define MAX_ENT_VERTS 8192
static RenderVert3D s_ent_buf[MAX_ENT_VERTS];
static int s_ent_cnt = 0;

static void flush_ent_buf(Renderer *r) {
    if (s_ent_cnt > 0) {
        renderer_draw_3d_tris(r, s_ent_buf, s_ent_cnt);
        s_ent_cnt = 0;
    }
}

static inline void tile_uv_bounds(uint8_t tile, float *u0, float *v0, float *u1, float *v1) {
    float tx = (float)(tile % ATLAS_COLS) * (1.0f / (float)ATLAS_COLS);
    float ty = (float)(tile / ATLAS_COLS) * (1.0f / (float)ATLAS_ROWS);
    float s = 1.0f / (float)ATLAS_COLS;
    *u0 = tx; *v0 = ty;
    *u1 = tx + s; *v1 = ty + s;
}

/* Push a local-space box transformed by origin + yaw + limb X-rotation */
static void push_voxel_box(Renderer *r,
                           float ox, float oy, float oz, float yaw_rad,
                           float px, float py, float pz,
                           float pitch_rad,
                           float bx0, float by0, float bz0,
                           float bx1, float by1, float bz1,
                           uint8_t tile, uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
    if (s_ent_cnt + 36 > MAX_ENT_VERTS) flush_ent_buf(r);

    float cy = cosf(yaw_rad), sy = sinf(yaw_rad);
    float cp = cosf(pitch_rad), sp = sinf(pitch_rad);

    float u0, v0, u1, v1;
    if (tile == 0) {
        u0 = u1 = v0 = v1 = 0.03125f;
    } else {
        tile_uv_bounds(tile, &u0, &v0, &u1, &v1);
    }

    float xs[2] = {bx0, bx1};
    float ys[2] = {by0, by1};
    float zs[2] = {bz0, bz1};

    static const int faces[6][4][3] = {
        {{0,1,0},{0,1,1},{1,1,1},{1,1,0}}, /* +Y */
        {{0,0,0},{1,0,0},{1,0,1},{0,0,1}}, /* -Y */
        {{1,0,1},{1,0,0},{1,1,0},{1,1,1}}, /* +X */
        {{0,0,0},{0,0,1},{0,1,1},{0,1,0}}, /* -X */
        {{0,0,1},{1,0,1},{1,1,1},{0,1,1}}, /* +Z */
        {{1,0,0},{0,0,0},{0,1,0},{1,1,0}}  /* -Z */
    };
    static const float shade[6] = {1.0f, 0.60f, 0.78f, 0.78f, 0.88f, 0.88f};

    for (int f = 0; f < 6; f++) {
        uint8_t fr = (uint8_t)((float)cr * shade[f]);
        uint8_t fg = (uint8_t)((float)cg * shade[f]);
        uint8_t fb = (uint8_t)((float)cb * shade[f]);
        RenderVert3D q[4];
        for (int i = 0; i < 4; i++) {
            float lx = xs[faces[f][i][0]];
            float ly = ys[faces[f][i][1]];
            float lz = zs[faces[f][i][2]];

            /* Rotate around local X (limb swing) */
            float rx = lx;
            float ry = ly * cp - lz * sp;
            float rz = ly * sp + lz * cp;

            /* Translate to entity pivot and rotate around entity Y (yaw) */
            float ex = px + rx;
            float ey = py + ry;
            float ez = pz + rz;

            float wx = ox + ex * cy + ez * sy;
            float wy = oy + ey;
            float wz = oz - ex * sy + ez * cy;

            float u = (i == 0 || i == 3) ? u0 : u1;
            float v = (i >= 2) ? v0 : v1;
            q[i] = (RenderVert3D){wx, wy, wz, u, v, fr, fg, fb, ca};
        }
        s_ent_buf[s_ent_cnt++] = q[0];
        s_ent_buf[s_ent_cnt++] = q[1];
        s_ent_buf[s_ent_cnt++] = q[2];
        s_ent_buf[s_ent_cnt++] = q[0];
        s_ent_buf[s_ent_cnt++] = q[2];
        s_ent_buf[s_ent_cnt++] = q[3];
    }
}

static void render_mob(Renderer *r, const Mob *m, float sky_bright) {
    float lum = (m->hostile || m->hurt_timer > 0.0f) ? cz_clampf(sky_bright + 0.35f, 0.45f, 1.0f)
                                                    : cz_clampf(sky_bright, 0.35f, 1.0f);
    bool hurt = (m->hurt_timer > 0.0f);
    float swing = sinf(m->anim_phase) * 0.65f;
    float yaw = -m->yaw;

    uint8_t r_mod = (uint8_t)(255.0f * lum);
    uint8_t g_mod = hurt ? (uint8_t)(70.0f * lum) : (uint8_t)(255.0f * lum);
    uint8_t b_mod = hurt ? (uint8_t)(70.0f * lum) : (uint8_t)(255.0f * lum);
    uint8_t cr = 255, cg = 255, cb = 255;

    switch (m->type) {
        case MOB_PIG: {
            cr = (uint8_t)(244 * r_mod / 255); cg = (uint8_t)(164 * g_mod / 255); cb = (uint8_t)(168 * b_mod / 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.55f, 0, 0, -0.28f, -0.20f, -0.40f, 0.28f, 0.22f, 0.40f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.68f, 0.48f, 0, -0.20f, -0.18f, -0.18f, 0.20f, 0.18f, 0.18f, 0, cr, cg, cb, 255);
            /* Snout + dark eyes */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.63f, 0.68f, 0, -0.11f, -0.07f, -0.04f, 0.11f, 0.06f, 0.04f, 0, (uint8_t)(232 * r_mod / 255), (uint8_t)(132 * g_mod / 255), (uint8_t)(142 * b_mod / 255), 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.13f, 0.72f, 0.66f, 0, -0.04f, -0.03f, -0.01f, 0.04f, 0.03f, 0.02f, 0, 28, 24, 24, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.13f, 0.72f, 0.66f, 0, -0.04f, -0.03f, -0.01f, 0.04f, 0.03f, 0.02f, 0, 28, 24, 24, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.18f, 0.36f,  0.26f,  swing, -0.09f, -0.36f, -0.09f, 0.09f, 0, 0.09f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.18f, 0.36f,  0.26f, -swing, -0.09f, -0.36f, -0.09f, 0.09f, 0, 0.09f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.18f, 0.36f, -0.26f, -swing, -0.09f, -0.36f, -0.09f, 0.09f, 0, 0.09f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.18f, 0.36f, -0.26f,  swing, -0.09f, -0.36f, -0.09f, 0.09f, 0, 0.09f, 0, cr, cg, cb, 255);
            break;
        }
        case MOB_COW: {
            cr = (uint8_t)(104 * r_mod / 255); cg = (uint8_t)(72 * g_mod / 255); cb = (uint8_t)(52 * b_mod / 255);
            uint8_t wr = (uint8_t)(228 * r_mod / 255), wg = (uint8_t)(224 * g_mod / 255), wb = (uint8_t)(218 * b_mod / 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.85f, 0, 0, -0.34f, -0.28f, -0.52f, 0.34f, 0.28f, 0.52f, 0, cr, cg, cb, 255);
            /* White cow spot + horns + muzzle + eyes */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.90f, -0.10f, 0, -0.35f, -0.14f, -0.22f, 0.35f, 0.24f, 0.14f, 0, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.00f, 0.60f, 0, -0.22f, -0.20f, -0.18f, 0.22f, 0.20f, 0.18f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.22f, 1.18f, 0.58f, 0, -0.05f, -0.04f, -0.04f, 0.05f, 0.12f, 0.04f, 0, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.22f, 1.18f, 0.58f, 0, -0.05f, -0.04f, -0.04f, 0.05f, 0.12f, 0.04f, 0, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.13f, 1.05f, 0.78f, 0, -0.04f, -0.03f, -0.01f, 0.04f, 0.03f, 0.02f, 0, 24, 20, 20, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.13f, 1.05f, 0.78f, 0, -0.04f, -0.03f, -0.01f, 0.04f, 0.03f, 0.02f, 0, 24, 20, 20, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.22f, 0.58f,  0.38f,  swing, -0.10f, -0.58f, -0.10f, 0.10f, 0, 0.10f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.22f, 0.58f,  0.38f, -swing, -0.10f, -0.58f, -0.10f, 0.10f, 0, 0.10f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.22f, 0.58f, -0.38f, -swing, -0.10f, -0.58f, -0.10f, 0.10f, 0, 0.10f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.22f, 0.58f, -0.38f,  swing, -0.10f, -0.58f, -0.10f, 0.10f, 0, 0.10f, 0, cr, cg, cb, 255);
            break;
        }
        case MOB_SHEEP: {
            cr = (uint8_t)(242 * r_mod / 255); cg = (uint8_t)(240 * g_mod / 255); cb = (uint8_t)(236 * b_mod / 255);
            uint8_t fr = (uint8_t)(208 * r_mod / 255), fg = (uint8_t)(176 * g_mod / 255), fb = (uint8_t)(154 * b_mod / 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.72f, 0, 0, -0.32f, -0.24f, -0.44f, 0.32f, 0.24f, 0.44f, 64, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.85f, 0.50f, 0, -0.18f, -0.16f, -0.18f, 0.18f, 0.16f, 0.18f, 0, fr, fg, fb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.10f, 0.88f, 0.68f, 0, -0.03f, -0.03f, -0.01f, 0.03f, 0.03f, 0.02f, 0, 26, 24, 24, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.10f, 0.88f, 0.68f, 0, -0.03f, -0.03f, -0.01f, 0.03f, 0.03f, 0.02f, 0, 26, 24, 24, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.20f, 0.48f,  0.30f,  swing, -0.09f, -0.48f, -0.09f, 0.09f, 0, 0.09f, 0, fr, fg, fb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.20f, 0.48f,  0.30f, -swing, -0.09f, -0.48f, -0.09f, 0.09f, 0, 0.09f, 0, fr, fg, fb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.20f, 0.48f, -0.30f, -swing, -0.09f, -0.48f, -0.09f, 0.09f, 0, 0.09f, 0, fr, fg, fb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.20f, 0.48f, -0.30f,  swing, -0.09f, -0.48f, -0.09f, 0.09f, 0, 0.09f, 0, fr, fg, fb, 255);
            break;
        }
        case MOB_CHICKEN: {
            cr = (uint8_t)(248 * r_mod / 255); cg = (uint8_t)(248 * g_mod / 255); cb = (uint8_t)(245 * b_mod / 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.40f, 0, 0, -0.18f, -0.14f, -0.22f, 0.18f, 0.14f, 0.22f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.58f, 0.20f, 0, -0.11f, -0.12f, -0.10f, 0.11f, 0.12f, 0.10f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.56f, 0.33f, 0, -0.08f, -0.04f, -0.05f, 0.08f, 0.04f, 0.05f, 0, 238, 172, 42, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.49f, 0.31f, 0, -0.04f, -0.05f, -0.03f, 0.04f, 0.02f, 0.03f, 0, 212, 34, 34, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.07f, 0.62f, 0.30f, 0, -0.02f, -0.02f, -0.01f, 0.02f, 0.02f, 0.02f, 0, 20, 20, 20, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.07f, 0.62f, 0.30f, 0, -0.02f, -0.02f, -0.01f, 0.02f, 0.02f, 0.02f, 0, 20, 20, 20, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.09f, 0.26f, 0,  swing, -0.03f, -0.26f, -0.03f, 0.03f, 0, 0.03f, 0, 238, 172, 42, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.09f, 0.26f, 0, -swing, -0.03f, -0.26f, -0.03f, 0.03f, 0, 0.03f, 0, 238, 172, 42, 255);
            break;
        }
        case MOB_ZOMBIE: {
            uint8_t hr = (uint8_t)(82 * r_mod / 255), hg = (uint8_t)(138 * g_mod / 255), hb = (uint8_t)(76 * b_mod / 255);
            uint8_t sr = (uint8_t)(48 * r_mod / 255), sg = (uint8_t)(142 * g_mod / 255), sb = (uint8_t)(152 * b_mod / 255);
            uint8_t pr = (uint8_t)(52 * r_mod / 255), pg = (uint8_t)(64 * g_mod / 255), pb = (uint8_t)(138 * b_mod / 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.56f, 0, 0, -0.24f, -0.24f, -0.24f, 0.24f, 0.24f, 0.24f, 0, hr, hg, hb, 255);
            /* Zombie dark hollow eyes */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.10f, 1.58f, 0.24f, 0, -0.05f, -0.03f, -0.01f, 0.05f, 0.03f, 0.02f, 0, 22, 28, 22, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.10f, 1.58f, 0.24f, 0, -0.05f, -0.03f, -0.01f, 0.05f, 0.03f, 0.02f, 0, 22, 28, 22, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.96f, 0, 0, -0.24f, -0.36f, -0.13f, 0.24f, 0.36f, 0.13f, 0, sr, sg, sb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.35f, 1.24f, 0, -1.35f, -0.11f, -0.34f, -0.11f, 0.11f, 0, 0.11f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.35f, 1.24f, 0, -1.35f, -0.11f, -0.34f, -0.11f, 0.11f, 0, 0.11f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.12f, 0.60f, 0,  swing, -0.11f, -0.60f, -0.11f, 0.11f, 0, 0.11f, 0, pr, pg, pb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.12f, 0.60f, 0, -swing, -0.11f, -0.60f, -0.11f, 0.11f, 0, 0.11f, 0, pr, pg, pb, 255);
            break;
        }
        case MOB_SKELETON: {
            cr = (uint8_t)(222 * r_mod / 255); cg = (uint8_t)(220 * g_mod / 255); cb = (uint8_t)(212 * b_mod / 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.56f, 0, 0, -0.22f, -0.22f, -0.22f, 0.22f, 0.22f, 0.22f, 0, cr, cg, cb, 255);
            /* Skull eye sockets + mouth */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.09f, 1.58f, 0.22f, 0, -0.04f, -0.04f, -0.01f, 0.04f, 0.04f, 0.02f, 0, 26, 26, 30, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.09f, 1.58f, 0.22f, 0, -0.04f, -0.04f, -0.01f, 0.04f, 0.04f, 0.02f, 0, 26, 26, 30, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.00f, 1.44f, 0.22f, 0, -0.10f, -0.03f, -0.01f, 0.10f, 0.03f, 0.02f, 0, 42, 42, 46, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.96f, 0, 0, -0.20f, -0.36f, -0.10f, 0.20f, 0.36f, 0.10f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.28f, 1.24f, 0, -1.20f, -0.06f, -0.34f, -0.06f, 0.06f, 0, 0.06f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.28f, 1.24f, 0, -1.20f, -0.06f, -0.34f, -0.06f, 0.06f, 0, 0.06f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.11f, 0.60f, 0,  swing, -0.06f, -0.60f, -0.06f, 0.06f, 0, 0.06f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.11f, 0.60f, 0, -swing, -0.06f, -0.60f, -0.06f, 0.06f, 0, 0.06f, 0, cr, cg, cb, 255);
            break;
        }
        case MOB_CREEPER: {
            bool flash = (m->fuse_timer > 0.0f) && (((int)(m->fuse_timer * 10.0f)) % 2 == 0);
            float swell = 1.0f + m->fuse_timer * 0.22f;
            cr = flash ? 255 : (uint8_t)(62 * r_mod / 255);
            cg = flash ? 255 : (uint8_t)(174 * g_mod / 255);
            cb = flash ? 255 : (uint8_t)(66 * b_mod / 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.42f * swell, 0, 0, -0.23f * swell, -0.23f * swell, -0.23f * swell, 0.23f * swell, 0.23f * swell, 0.23f * swell, 0, cr, cg, cb, 255);
            /* Iconic Creeper dark face (2 eyes + frown mouth) */
            if (!flash) {
                float fz = 0.23f * swell;
                push_voxel_box(r, m->x, m->y, m->z, yaw, -0.10f * swell, 1.48f * swell, fz, 0, -0.05f, -0.05f, -0.01f, 0.05f, 0.05f, 0.02f, 0, 16, 22, 16, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.10f * swell, 1.48f * swell, fz, 0, -0.05f, -0.05f, -0.01f, 0.05f, 0.05f, 0.02f, 0, 16, 22, 16, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.00f,         1.35f * swell, fz, 0, -0.07f, -0.06f, -0.01f, 0.07f, 0.06f, 0.02f, 0, 16, 22, 16, 255);
            }
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.80f * swell, 0, 0, -0.22f * swell, -0.38f * swell, -0.14f * swell, 0.22f * swell, 0.38f * swell, 0.14f * swell, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.14f, 0.42f,  0.16f,  swing, -0.10f, -0.42f, -0.10f, 0.10f, 0, 0.10f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.14f, 0.42f,  0.16f, -swing, -0.10f, -0.42f, -0.10f, 0.10f, 0, 0.10f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.14f, 0.42f, -0.16f, -swing, -0.10f, -0.42f, -0.10f, 0.10f, 0, 0.10f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.14f, 0.42f, -0.16f,  swing, -0.10f, -0.42f, -0.10f, 0.10f, 0, 0.10f, 0, cr, cg, cb, 255);
            break;
        }
        case MOB_SPIDER: {
            cr = (uint8_t)(48 * r_mod / 255); cg = (uint8_t)(42 * g_mod / 255); cb = (uint8_t)(46 * b_mod / 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.42f, -0.15f, 0, -0.28f, -0.18f, -0.34f, 0.28f, 0.18f, 0.34f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.42f,  0.34f, 0, -0.22f, -0.16f, -0.18f, 0.22f, 0.16f, 0.18f, 0, cr, cg, cb, 255);
            /* Glowing red spider eyes */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.10f, 0.46f, 0.52f, 0, -0.04f, -0.03f, -0.01f, 0.04f, 0.03f, 0.02f, 0, 248, 32, 32, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.10f, 0.46f, 0.52f, 0, -0.04f, -0.03f, -0.01f, 0.04f, 0.03f, 0.02f, 0, 248, 32, 32, 255);
            for (int l = 0; l < 4; l++) {
                float lz = -0.22f + (float)l * 0.16f;
                float ls = (l % 2 == 0) ? swing : -swing;
                push_voxel_box(r, m->x, m->y, m->z, yaw, -0.48f, 0.28f, lz,  ls, -0.24f, -0.28f, -0.05f, 0.24f, 0.05f, 0.05f, 0, cr, cg, cb, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.48f, 0.28f, lz, -ls, -0.24f, -0.28f, -0.05f, 0.24f, 0.05f, 0.05f, 0, cr, cg, cb, 255);
            }
            break;
        }
        default: break;
    }
}

void entity_render_all(Renderer *r, const GameState *gs, float sky_brightness) {
    if (!gs) return;
    s_ent_cnt = 0;

    /* 1. Mobs */
    for (int i = 0; i < MAX_MOBS; i++) {
        if (gs->mobs[i].active) {
            render_mob(r, &gs->mobs[i], sky_brightness);
        }
    }

    /* 2. Dropped Items (bobbing rotating mini-cubes) */
    uint8_t ilum = (uint8_t)(cz_clampf(sky_brightness, 0.35f, 1.0f) * 255.0f);
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        const DroppedItem *d = &gs->dropped_items[i];
        if (!d->active) continue;
        float bob = sinf(gs->total_time * 3.5f + (float)i) * 0.07f;
        float rot = gs->total_time * 1.8f + (float)i;
        const ItemDef *idef = item_get_def(d->stack.id);
        uint8_t tile = idef->icon_tile;
        if (tile == 0 && idef->places_block != BLOCK_AIR) {
            tile = block_get_def(idef->places_block)->tile_side;
        }
        push_voxel_box(r, d->x, d->y + 0.16f + bob, d->z, rot,
                       0, 0, 0, 0,
                       -0.13f, -0.13f, -0.13f, 0.13f, 0.13f, 0.13f,
                       tile, ilum, ilum, ilum, 255);
    }

    /* 3. Projectiles (Arrows) */
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        const Projectile *p = &gs->projectiles[i];
        if (!p->active) continue;
        float yaw = atan2f(p->vx, p->vz);
        push_voxel_box(r, p->x, p->y, p->z, yaw,
                       0, 0, 0, 0,
                       -0.03f, -0.03f, -0.28f, 0.03f, 0.03f, 0.28f,
                       0, 146, 108, 62, 255);
    }

    /* 4. Primed TNT */
    for (int i = 0; i < MAX_TNT_PRIMED; i++) {
        const PrimedTNT *t = &gs->primed_tnt[i];
        if (!t->active) continue;
        bool flash = (((int)(t->fuse * 8.0f)) % 2) == 0;
        push_voxel_box(r, t->x, t->y + 0.5f, t->z, 0,
                       0, 0, 0, 0,
                       -0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f,
                       flash ? 0 : 57, 255, flash ? 255 : 220, flash ? 255 : 220, 255);
    }

    /* 5. Particles */
    for (int i = 0; i < MAX_PARTICLES; i++) {
        const Particle *p = &gs->particles[i];
        if (!p->active) continue;
        float s = p->size;
        push_voxel_box(r, p->x, p->y, p->z, 0,
                       0, 0, 0, 0,
                       -s, -s, -s, s, s, s,
                       0, p->r, p->g, p->b, p->a);
    }

    flush_ent_buf(r);
}
