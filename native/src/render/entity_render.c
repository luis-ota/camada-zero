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

static inline uint8_t mod_c(int base, uint8_t mod) {
    int v = (base * (int)mod) / 255;
    return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

/* Center and half-extents in the creature's local frame. */
static void shard_box(Renderer *r, const Mob *m, float yaw, float x, float y, float z,
                      float w, float h, float d, uint32_t rgb) {
    push_voxel_box(r, m->x, m->y, m->z, yaw, x, y, z, 0,
                   -w, -h, -d, w, h, d, 0, rgb >> 16, (rgb >> 8) & 255, rgb & 255, 255);
}

static void render_orrery(Renderer *r, const Mob *m) {
    bool pulse = m->ai_state == MOB_AI_PULSE;
    bool volley = m->ai_state == MOB_AI_VOLLEY;
    bool fractured = m->health <= m->max_health * 0.5f;
    uint32_t light = pulse ? 0xff9235 : volley ? 0xfff9bb : fractured ? 0xff58ad : 0x63fff1;
    uint32_t shell = m->hurt_timer > 0.25f ? 0xfa5361 : 0x533a86;
    float spin = m->anim_phase;
    float y = 1.5f + 0.1f * sinf(spin);
    float gap = m->ai_state == MOB_AI_RECOVER ? 0.96f : 0.73f;
    /* A spinning star held between two halves of a broken planet. */
    shard_box(r, m, spin, 0, y, 0, .48f, .48f, .48f, light);
    shard_box(r, m, -spin, 0, y, 0, .72f, .12f, .12f, 0xfffbe1);
    shard_box(r, m, -spin, 0, y, 0, .12f, .12f, .72f, 0xfffbe1);
    for (int s = -1; s <= 1; s += 2) {
        shard_box(r, m, spin * .4f, 0, y + s * gap, 0, .77f, .19f, .77f, shell);
        shard_box(r, m, spin * .4f, 0, y + s * (gap + .27f), 0, .44f, .1f, .44f, 0xb48bee);
        shard_box(r, m, spin, 0, y + s * (gap + .49f), 0, .18f, .16f, .18f, light);
    }
    /* One lit satellite per remaining eighth of health. */
    for (int i = 0; i < 8; ++i) {
        float angle = i * (float)M_PI / 4;
        float lift = y + .65f * sinf(angle + spin);
        float radius = pulse ? 1.7f : 1.25f;
        shard_box(r, m, angle - spin * .6f, 0, lift, radius, .16f, .35f, .15f, shell);
        if (m->health * 8 > i * m->max_health)
            shard_box(r, m, angle - spin * .6f, 0, lift, radius, .19f, .12f, .18f, light);
    }
    if (pulse) {
        for (int i = 0; i < 20; ++i)
            shard_box(r, m, i * (float)M_PI / 10, 0, .08f, ORRERY_PULSE_RADIUS,
                      .53f, .07f, .09f, light);
    } else if (volley) {
        int wings = fractured ? 2 : 1;
        for (int i = -wings; i <= wings; ++i)
            shard_box(r, m, -m->target_yaw + i * .18f, 0, y, 1.85f, .09f, .09f, .38f, light);
    }
}

static void render_mob(Renderer *r, const Mob *m, float sky_bright) {
    float lum = (m->hostile || m->hurt_timer > 0.0f) ? cz_clampf(sky_bright + 0.35f, 0.45f, 1.0f)
                                                    : cz_clampf(sky_bright, 0.35f, 1.0f);
    bool hurt = (m->hurt_timer > 0.0f);
    float swing = sinf(m->anim_phase) * 0.65f;
    float yaw = -m->yaw;

    uint8_t rm = (uint8_t)(255.0f * lum);
    uint8_t gm = hurt ? (uint8_t)(70.0f * lum) : (uint8_t)(255.0f * lum);
    uint8_t bm = hurt ? (uint8_t)(70.0f * lum) : (uint8_t)(255.0f * lum);

    switch (m->type) {
        case MOB_SHARD_ORRERY:
            render_orrery(r, m);
            break;
        case MOB_SLAGBACK: {
            uint32_t plate = hurt ? 0xf84c35 : 0x51333d;
            shard_box(r, m, yaw, 0, .47f, 0, .38f, .22f, .44f, 0xff7624);
            for (int i = -1; i <= 1; ++i) {
                shard_box(r, m, yaw, 0, .68f, i * .3f, .43f, .16f, .13f, plate);
                shard_box(r, m, yaw, 0, .89f, i * .3f, .1f, .08f, .09f, 0xffb538);
            }
            for (int s = -1; s <= 1; s += 2) {
                shard_box(r, m, yaw, s * .32f, .45f, .51f, .085f, .19f, .13f, 0xffe5aa);
                for (int j = -1; j <= 1; j += 2)
                    shard_box(r, m, yaw, s * .3f, .2f, j * .29f + swing * s * j * .14f,
                              .12f, .2f, .12f, plate);
            }
            shard_box(r, m, yaw, 0, .56f, .46f, .19f, .045f, .04f, 0xffef72);
            break;
        }
        case MOB_CINDER_POD: {
            bool open = m->ai_state == MOB_AI_VOLLEY;
            uint32_t husk = hurt ? 0xff6144 : 0x96334c;
            shard_box(r, m, yaw, 0, .17f, 0, .31f, .17f, .31f, 0x472a43);
            shard_box(r, m, yaw, 0, .61f, 0, .14f, .35f, .14f, husk);
            shard_box(r, m, yaw, 0, 1.19f, 0, .25f, .32f, .25f, open ? 0xfff59e : 0xff8125);
            for (int i = 0; i < 4; ++i) {
                float a = yaw + (i + .5f) * (float)M_PI * .5f;
                shard_box(r, m, a, 0, 1.15f, open ? .44f : .29f, .18f, .41f, .09f, husk);
                shard_box(r, m, a, 0, 1.6f, open ? .44f : .29f, .1f, .07f, .08f, 0xffbd53);
            }
            break;
        }
        case MOB_PIG: {
            uint8_t pr = mod_c(244, rm), pg = mod_c(164, gm), pb = mod_c(170, bm);
            uint8_t dr = mod_c(216, rm), dg = mod_c(126, gm), db = mod_c(136, bm);
            uint8_t hr = mod_c(176, rm), hg = mod_c(104, gm), hb = mod_c(112, bm);
            /* Body + curly tail */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.56f, 0, 0, -0.28f, -0.20f, -0.40f, 0.28f, 0.22f, 0.40f, 0, pr, pg, pb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.62f, -0.43f, 0, -0.05f, -0.05f, -0.04f, 0.05f, 0.06f, 0.04f, 0, dr, dg, db, 255);
            /* Head + floppy ears + protruding snout with dark nostrils + white/black eyes */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.69f, 0.48f, 0, -0.20f, -0.18f, -0.18f, 0.20f, 0.18f, 0.18f, 0, pr, pg, pb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.22f, 0.78f, 0.46f, 0, -0.04f, -0.08f, -0.05f, 0.03f, 0.05f, 0.05f, 0, dr, dg, db, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.22f, 0.78f, 0.46f, 0, -0.03f, -0.08f, -0.05f, 0.04f, 0.05f, 0.05f, 0, dr, dg, db, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.63f, 0.69f, 0, -0.11f, -0.07f, -0.04f, 0.11f, 0.06f, 0.04f, 0, dr, dg, db, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.05f, 0.63f, 0.73f, 0, -0.025f, -0.025f, -0.01f, 0.025f, 0.025f, 0.015f, 0, 96, 48, 56, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.05f, 0.63f, 0.73f, 0, -0.025f, -0.025f, -0.01f, 0.025f, 0.025f, 0.015f, 0, 96, 48, 56, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.11f, 0.73f, 0.66f, 0, -0.05f, -0.03f, -0.01f, 0.05f, 0.03f, 0.015f, 0, 245, 245, 248, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.11f, 0.73f, 0.66f, 0, -0.05f, -0.03f, -0.01f, 0.05f, 0.03f, 0.015f, 0, 245, 245, 248, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.14f, 0.73f, 0.67f, 0, -0.025f, -0.025f, -0.01f, 0.025f, 0.025f, 0.015f, 0, 24, 20, 22, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.14f, 0.73f, 0.67f, 0, -0.025f, -0.025f, -0.01f, 0.025f, 0.025f, 0.015f, 0, 24, 20, 22, 255);
            /* 4 legs + hooves */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.18f, 0.36f,  0.26f,  swing, -0.09f, -0.30f, -0.09f, 0.09f, 0, 0.09f, 0, pr, pg, pb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.18f, 0.36f,  0.26f, -swing, -0.09f, -0.30f, -0.09f, 0.09f, 0, 0.09f, 0, pr, pg, pb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.18f, 0.36f, -0.26f, -swing, -0.09f, -0.30f, -0.09f, 0.09f, 0, 0.09f, 0, pr, pg, pb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.18f, 0.36f, -0.26f,  swing, -0.09f, -0.30f, -0.09f, 0.09f, 0, 0.09f, 0, pr, pg, pb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.18f, 0.36f,  0.26f,  swing, -0.09f, -0.36f, -0.09f, 0.09f, -0.30f, 0.09f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.18f, 0.36f,  0.26f, -swing, -0.09f, -0.36f, -0.09f, 0.09f, -0.30f, 0.09f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.18f, 0.36f, -0.26f, -swing, -0.09f, -0.36f, -0.09f, 0.09f, -0.30f, 0.09f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.18f, 0.36f, -0.26f,  swing, -0.09f, -0.36f, -0.09f, 0.09f, -0.30f, 0.09f, 0, hr, hg, hb, 255);
            break;
        }
        case MOB_COW: {
            uint8_t br = mod_c(96, rm),  bg = mod_c(66, gm),  bb = mod_c(46, bm);
            uint8_t wr = mod_c(230, rm), wg = mod_c(226, gm), wb = mod_c(216, bm);
            uint8_t mr = mod_c(126, rm), mg = mod_c(114, gm), mb = mod_c(106, bm);
            uint8_t hr = mod_c(54, rm),  hg = mod_c(44, gm),  hb = mod_c(38, bm);
            /* Body + 3 distinct white/cream mottled patches + tail */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.85f, 0, 0, -0.34f, -0.28f, -0.52f, 0.34f, 0.28f, 0.52f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0.04f, 0.94f, -0.14f, 0, -0.35f, -0.12f, -0.20f, 0.35f, 0.20f, 0.14f, 0, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.14f, 0.78f, 0.26f, 0, -0.21f, -0.14f, -0.14f, 0.14f, 0.14f, 0.16f, 0, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.88f, -0.55f, 0.25f, -0.04f, -0.28f, -0.04f, 0.04f, 0.02f, 0.04f, 0, hr, hg, hb, 255);
            /* Head + curved ivory horns + ears + grey-brown snout + eyes */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.00f, 0.60f, 0, -0.22f, -0.20f, -0.18f, 0.22f, 0.20f, 0.18f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.91f, 0.79f, 0, -0.16f, -0.09f, -0.04f, 0.16f, 0.07f, 0.04f, 0, mr, mg, mb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.23f, 1.18f, 0.57f, 0, -0.04f, -0.02f, -0.04f, 0.04f, 0.14f, 0.04f, 0, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.23f, 1.18f, 0.57f, 0, -0.04f, -0.02f, -0.04f, 0.04f, 0.14f, 0.04f, 0, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.25f, 1.08f, 0.56f, 0, -0.05f, -0.05f, -0.04f, 0.04f, 0.04f, 0.04f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.25f, 1.08f, 0.56f, 0, -0.04f, -0.05f, -0.04f, 0.05f, 0.04f, 0.04f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.13f, 1.05f, 0.78f, 0, -0.045f, -0.03f, -0.01f, 0.045f, 0.03f, 0.015f, 0, 240, 240, 244, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.13f, 1.05f, 0.78f, 0, -0.045f, -0.03f, -0.01f, 0.045f, 0.03f, 0.015f, 0, 240, 240, 244, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.14f, 1.05f, 0.79f, 0, -0.025f, -0.025f, -0.01f, 0.025f, 0.025f, 0.015f, 0, 22, 18, 18, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.14f, 1.05f, 0.79f, 0, -0.025f, -0.025f, -0.01f, 0.025f, 0.025f, 0.015f, 0, 22, 18, 18, 255);
            /* 4 legs + dark hooves */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.22f, 0.58f,  0.38f,  swing, -0.10f, -0.48f, -0.10f, 0.10f, 0, 0.10f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.22f, 0.58f,  0.38f, -swing, -0.10f, -0.48f, -0.10f, 0.10f, 0, 0.10f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.22f, 0.58f, -0.38f, -swing, -0.10f, -0.48f, -0.10f, 0.10f, 0, 0.10f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.22f, 0.58f, -0.38f,  swing, -0.10f, -0.48f, -0.10f, 0.10f, 0, 0.10f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.22f, 0.58f,  0.38f,  swing, -0.10f, -0.58f, -0.10f, 0.10f, -0.48f, 0.10f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.22f, 0.58f,  0.38f, -swing, -0.10f, -0.58f, -0.10f, 0.10f, -0.48f, 0.10f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.22f, 0.58f, -0.38f, -swing, -0.10f, -0.58f, -0.10f, 0.10f, -0.48f, 0.10f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.22f, 0.58f, -0.38f,  swing, -0.10f, -0.58f, -0.10f, 0.10f, -0.48f, 0.10f, 0, hr, hg, hb, 255);
            break;
        }
        case MOB_SHEEP: {
            uint8_t wr = mod_c(242, rm), wg = mod_c(238, gm), wb = mod_c(232, bm);
            uint8_t fr = mod_c(212, rm), fg = mod_c(178, gm), fb = mod_c(154, bm);
            uint8_t hr = mod_c(72, rm),  hg = mod_c(62, gm),  hb = mod_c(58, bm);
            /* Fluffy layered cream-white wool coat + wool head crown */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.74f, 0, 0, -0.36f, -0.26f, -0.48f, 0.36f, 0.27f, 0.48f, 64, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.90f, 0.47f, 0, -0.20f, -0.14f, -0.15f, 0.20f, 0.16f, 0.10f, 64, wr, wg, wb, 255);
            /* Narrower tan face + ears + pink nose + eyes */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.85f, 0.56f, 0, -0.15f, -0.14f, -0.15f, 0.15f, 0.14f, 0.15f, 0, fr, fg, fb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.78f, 0.71f, 0, -0.07f, -0.04f, -0.01f, 0.07f, 0.03f, 0.02f, 0, mod_c(228, rm), mod_c(154, gm), mod_c(156, bm), 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.09f, 0.88f, 0.71f, 0, -0.035f, -0.025f, -0.01f, 0.035f, 0.025f, 0.015f, 0, 24, 22, 24, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.09f, 0.88f, 0.71f, 0, -0.035f, -0.025f, -0.01f, 0.035f, 0.025f, 0.015f, 0, 24, 22, 24, 255);
            /* Wool upper cuffs + tan legs + dark hooves */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.20f, 0.48f,  0.30f,  swing, -0.10f, -0.18f, -0.10f, 0.10f, 0, 0.10f, 64, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.20f, 0.48f,  0.30f, -swing, -0.10f, -0.18f, -0.10f, 0.10f, 0, 0.10f, 64, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.20f, 0.48f, -0.30f, -swing, -0.10f, -0.18f, -0.10f, 0.10f, 0, 0.10f, 64, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.20f, 0.48f, -0.30f,  swing, -0.10f, -0.18f, -0.10f, 0.10f, 0, 0.10f, 64, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.20f, 0.48f,  0.30f,  swing, -0.075f, -0.40f, -0.075f, 0.075f, -0.18f, 0.075f, 0, fr, fg, fb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.20f, 0.48f,  0.30f, -swing, -0.075f, -0.40f, -0.075f, 0.075f, -0.18f, 0.075f, 0, fr, fg, fb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.20f, 0.48f, -0.30f, -swing, -0.075f, -0.40f, -0.075f, 0.075f, -0.18f, 0.075f, 0, fr, fg, fb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.20f, 0.48f, -0.30f,  swing, -0.075f, -0.40f, -0.075f, 0.075f, -0.18f, 0.075f, 0, fr, fg, fb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.20f, 0.48f,  0.30f,  swing, -0.075f, -0.48f, -0.075f, 0.075f, -0.40f, 0.075f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.20f, 0.48f,  0.30f, -swing, -0.075f, -0.48f, -0.075f, 0.075f, -0.40f, 0.075f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.20f, 0.48f, -0.30f, -swing, -0.075f, -0.48f, -0.075f, 0.075f, -0.40f, 0.075f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.20f, 0.48f, -0.30f,  swing, -0.075f, -0.48f, -0.075f, 0.075f, -0.40f, 0.075f, 0, hr, hg, hb, 255);
            break;
        }
        case MOB_CHICKEN: {
            uint8_t wr = mod_c(248, rm), wg = mod_c(248, gm), wb = mod_c(244, bm);
            uint8_t sr = mod_c(222, rm), sg = mod_c(222, gm), sb = mod_c(216, bm);
            uint8_t or_c = mod_c(242, rm), og = mod_c(172, gm), ob = mod_c(38, bm);
            uint8_t rr = mod_c(214, rm), rg = mod_c(34, gm),  rb = mod_c(34, bm);
            /* Body + folded side wings + tail feathers */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.40f, 0, 0, -0.18f, -0.14f, -0.22f, 0.18f, 0.14f, 0.22f, 0, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.20f, 0.41f, -0.02f, 0, -0.03f, -0.10f, -0.16f, 0.03f, 0.09f, 0.14f, 0, sr, sg, sb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.20f, 0.41f, -0.02f, 0, -0.03f, -0.10f, -0.16f, 0.03f, 0.09f, 0.14f, 0, sr, sg, sb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.46f, -0.25f, 0, -0.08f, -0.05f, -0.05f, 0.08f, 0.08f, 0.04f, 0, sr, sg, sb, 255);
            /* Head + red comb on top + orange beak + red wattle + black eyes */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.59f, 0.20f, 0, -0.11f, -0.13f, -0.10f, 0.11f, 0.13f, 0.10f, 0, wr, wg, wb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.74f, 0.21f, 0, -0.025f, -0.02f, -0.06f, 0.025f, 0.05f, 0.06f, 0, rr, rg, rb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.56f, 0.34f, 0, -0.07f, -0.035f, -0.05f, 0.07f, 0.035f, 0.05f, 0, or_c, og, ob, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.49f, 0.32f, 0, -0.035f, -0.05f, -0.03f, 0.035f, 0.02f, 0.03f, 0, rr, rg, rb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.07f, 0.63f, 0.30f, 0, -0.02f, -0.02f, -0.01f, 0.02f, 0.02f, 0.02f, 0, 18, 18, 20, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.07f, 0.63f, 0.30f, 0, -0.02f, -0.02f, -0.01f, 0.02f, 0.02f, 0.02f, 0, 18, 18, 20, 255);
            /* Thin orange legs + flat webbed feet */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.08f, 0.26f, 0,  swing, -0.025f, -0.26f, -0.025f, 0.025f, 0, 0.025f, 0, or_c, og, ob, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.08f, 0.26f, 0, -swing, -0.025f, -0.26f, -0.025f, 0.025f, 0, 0.025f, 0, or_c, og, ob, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.08f, 0.26f, 0,  swing, -0.055f, -0.26f, -0.03f, 0.055f, -0.23f, 0.08f, 0, or_c, og, ob, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.08f, 0.26f, 0, -swing, -0.055f, -0.26f, -0.03f, 0.055f, -0.23f, 0.08f, 0, or_c, og, ob, 255);
            break;
        }
        case MOB_ZOMBIE: {
            uint8_t hr = mod_c(78, rm), hg = mod_c(134, gm), hb = mod_c(68, bm);
            uint8_t dr = mod_c(50, rm), dg = mod_c(88, gm),  db = mod_c(44, bm);
            uint8_t sr = mod_c(44, rm), sg = mod_c(138, gm), sb = mod_c(148, bm);
            uint8_t tr = mod_c(28, rm), tg = mod_c(92, gm),  tb = mod_c(102, bm);
            uint8_t pr = mod_c(54, rm), pg = mod_c(62, gm),  pb = mod_c(134, bm);
            /* Head + dark green hair/brow + recessed dark eyes */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.56f, 0, 0, -0.23f, -0.23f, -0.23f, 0.23f, 0.23f, 0.23f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.74f, -0.02f, 0, -0.24f, -0.05f, -0.24f, 0.24f, 0.07f, 0.24f, 0, dr, dg, db, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.10f, 1.58f, 0.23f, 0, -0.05f, -0.03f, -0.01f, 0.05f, 0.03f, 0.02f, 0, 18, 22, 18, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.10f, 1.58f, 0.23f, 0, -0.05f, -0.03f, -0.01f, 0.05f, 0.03f, 0.02f, 0, 18, 22, 18, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.00f, 1.46f, 0.23f, 0, -0.07f, -0.025f, -0.01f, 0.07f, 0.025f, 0.02f, 0, dr, dg, db, 255);
            /* Teal shirt torso + tattered dark patches */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.96f, 0, 0, -0.24f, -0.36f, -0.13f, 0.24f, 0.36f, 0.13f, 0, sr, sg, sb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.09f, 0.84f, 0.135f, 0, -0.10f, -0.09f, -0.01f, 0.10f, 0.09f, 0.015f, 0, tr, tg, tb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.11f, 1.06f, 0.135f, 0, -0.08f, -0.07f, -0.01f, 0.08f, 0.07f, 0.015f, 0, tr, tg, tb, 255);
            /* Outstretched green arms with teal sleeves */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.34f, 1.24f, 0, -1.40f, -0.11f, -0.18f, -0.11f, 0.11f, 0.02f, 0.11f, 0, sr, sg, sb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.34f, 1.24f, 0, -1.40f, -0.11f, -0.18f, -0.11f, 0.11f, 0.02f, 0.11f, 0, sr, sg, sb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.34f, 1.24f, 0, -1.40f, -0.10f, -0.48f, -0.10f, 0.10f, -0.18f, 0.10f, 0, hr, hg, hb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.34f, 1.24f, 0, -1.40f, -0.10f, -0.48f, -0.10f, 0.10f, -0.18f, 0.10f, 0, hr, hg, hb, 255);
            /* Indigo trousers + dark boots */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.12f, 0.60f, 0,  swing, -0.11f, -0.48f, -0.11f, 0.11f, 0, 0.11f, 0, pr, pg, pb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.12f, 0.60f, 0, -swing, -0.11f, -0.48f, -0.11f, 0.11f, 0, 0.11f, 0, pr, pg, pb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.12f, 0.60f, 0,  swing, -0.11f, -0.60f, -0.11f, 0.11f, -0.48f, 0.11f, 0, 42, 42, 48, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.12f, 0.60f, 0, -swing, -0.11f, -0.60f, -0.11f, 0.11f, -0.48f, 0.11f, 0, 42, 42, 48, 255);
            break;
        }
        case MOB_SKELETON: {
            uint8_t br = mod_c(226, rm), bg = mod_c(224, gm), bb = mod_c(214, bm);
            uint8_t sr = mod_c(184, rm), sg = mod_c(182, gm), sb = mod_c(174, bm);
            /* Ivory skull with recessed eye sockets, nose cavity & jaw/teeth */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.56f, 0, 0, -0.22f, -0.22f, -0.22f, 0.22f, 0.22f, 0.22f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.09f, 1.59f, 0.22f, 0, -0.05f, -0.045f, -0.01f, 0.05f, 0.045f, 0.02f, 0, 20, 20, 24, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.09f, 1.59f, 0.22f, 0, -0.05f, -0.045f, -0.01f, 0.05f, 0.045f, 0.02f, 0, 20, 20, 24, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.00f, 1.51f, 0.22f, 0, -0.03f, -0.03f, -0.01f, 0.03f, 0.03f, 0.02f, 0, 32, 32, 36, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.00f, 1.43f, 0.22f, 0, -0.12f, -0.03f, -0.01f, 0.12f, 0.03f, 0.02f, 0, 26, 26, 30, 255);
            /* TRUE HOLLOW 3D SKELETAL TORSO (real see-through gaps!) */
            /* Central spine column + collarbone + pelvis */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.00f, -0.04f, 0, -0.045f, -0.34f, -0.04f, 0.045f, 0.34f, 0.04f, 0, sr, sg, sb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.31f,  0.00f, 0, -0.22f,  -0.03f, -0.04f, 0.22f,  0.03f, 0.04f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.65f,  0.00f, 0, -0.17f,  -0.045f,-0.06f, 0.17f,  0.045f,0.06f, 0, sr, sg, sb, 255);
            /* 4 distinct spaced horizontal rib hoops wrapping around open air! */
            for (int rib = 0; rib < 4; rib++) {
                float ry = 1.20f - (float)rib * 0.115f;
                /* Front rib bar (split slightly at sternum) + left/right side ribs back to spine */
                push_voxel_box(r, m->x, m->y, m->z, yaw, 0, ry, 0.09f, 0, -0.18f, -0.024f, -0.024f, 0.18f, 0.024f, 0.024f, 0, br, bg, bb, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw, -0.17f, ry, 0.02f, 0, -0.024f, -0.024f, -0.07f, 0.024f, 0.024f, 0.07f, 0, sr, sg, sb, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.17f, ry, 0.02f, 0, -0.024f, -0.024f, -0.07f, 0.024f, 0.024f, 0.07f, 0, sr, sg, sb, 255);
            }
            /* Thin 2px-wide bone arms + bone legs */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.26f, 1.28f, 0, -1.35f, -0.042f, -0.44f, -0.042f, 0.042f, 0, 0.042f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.26f, 1.28f, 0, -1.35f, -0.042f, -0.44f, -0.042f, 0.042f, 0, 0.042f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.11f, 0.61f, 0,  swing, -0.045f, -0.61f, -0.045f, 0.045f, 0, 0.045f, 0, br, bg, bb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.11f, 0.61f, 0, -swing, -0.045f, -0.61f, -0.045f, 0.045f, 0, 0.045f, 0, br, bg, bb, 255);
            /* 3D Curved Wooden Bow + taut string in right hand */
            {
                uint8_t wr = mod_c(148, rm), wg = mod_c(96, gm), wb = mod_c(44, bm);
                push_voxel_box(r, m->x, m->y, m->z, yaw, 0.26f, 1.20f, 0.44f, 0, -0.025f, -0.12f, -0.025f, 0.025f, 0.12f, 0.025f, 0, wr, wg, wb, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw, 0.26f, 1.38f, 0.39f, -0.45f, -0.022f, -0.10f, -0.022f, 0.022f, 0.10f, 0.022f, 0, wr, wg, wb, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw, 0.26f, 1.02f, 0.39f,  0.45f, -0.022f, -0.10f, -0.022f, 0.022f, 0.10f, 0.022f, 0, wr, wg, wb, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw, 0.26f, 1.20f, 0.34f, 0, -0.010f, -0.24f, -0.010f, 0.010f, 0.24f, 0.010f, 0, 224, 224, 232, 255);
            }
            break;
        }
        case MOB_CREEPER: {
            bool flash = (m->fuse_timer > 0.0f) && (((int)(m->fuse_timer * 10.0f)) % 2 == 0);
            float sw = 1.0f + m->fuse_timer * 0.22f;
            uint8_t gr = flash ? 255 : mod_c(62, rm),  gg = flash ? 255 : mod_c(172, gm), gb = flash ? 255 : mod_c(64, bm);
            uint8_t lr = flash ? 255 : mod_c(104, rm), lg = flash ? 255 : mod_c(206, gm), lb = flash ? 255 : mod_c(92, bm);
            uint8_t dr = flash ? 255 : mod_c(40, rm),  dg = flash ? 255 : mod_c(126, gm), db = flash ? 255 : mod_c(42, bm);
            /* Head + mottled camo patches */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 1.42f * sw, 0, 0, -0.23f * sw, -0.23f * sw, -0.23f * sw, 0.23f * sw, 0.23f * sw, 0.23f * sw, 0, gr, gg, gb, 255);
            if (!flash) {
                float fz = 0.23f * sw;
                /* Iconic sunken Creeper dark eyes + vertical nose + downturned frown mouth */
                push_voxel_box(r, m->x, m->y, m->z, yaw, -0.10f * sw, 1.48f * sw, fz, 0, -0.055f, -0.055f, -0.01f, 0.055f, 0.055f, 0.02f, 0, 14, 18, 14, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.10f * sw, 1.48f * sw, fz, 0, -0.055f, -0.055f, -0.01f, 0.055f, 0.055f, 0.02f, 0, 14, 18, 14, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.00f,      1.39f * sw, fz, 0, -0.050f, -0.055f, -0.01f, 0.050f, 0.055f, 0.02f, 0, 14, 18, 14, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw, -0.08f * sw, 1.32f * sw, fz, 0, -0.035f, -0.065f, -0.01f, 0.035f, 0.045f, 0.02f, 0, 14, 18, 14, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.08f * sw, 1.32f * sw, fz, 0, -0.035f, -0.065f, -0.01f, 0.035f, 0.045f, 0.02f, 0, 14, 18, 14, 255);
            }
            /* Torso + layered mottled camo patches */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.80f * sw, 0, 0, -0.22f * sw, -0.38f * sw, -0.14f * sw, 0.22f * sw, 0.38f * sw, 0.14f * sw, 0, gr, gg, gb, 255);
            if (!flash) {
                push_voxel_box(r, m->x, m->y, m->z, yaw, -0.09f * sw, 0.96f * sw, 0.145f * sw, 0, -0.08f, -0.09f, -0.01f, 0.08f, 0.09f, 0.012f, 0, lr, lg, lb, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.10f * sw, 0.68f * sw, 0.145f * sw, 0, -0.08f, -0.10f, -0.01f, 0.08f, 0.10f, 0.012f, 0, dr, dg, db, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.08f * sw, 0.92f * sw,-0.145f * sw, 0, -0.09f, -0.10f, -0.012f,0.09f, 0.10f, 0.01f,  0, lr, lg, lb, 255);
            }
            /* 4 blocky feet with dark toe pads */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.14f, 0.42f,  0.16f,  swing, -0.10f, -0.36f, -0.10f, 0.10f, 0, 0.10f, 0, gr, gg, gb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.14f, 0.42f,  0.16f, -swing, -0.10f, -0.36f, -0.10f, 0.10f, 0, 0.10f, 0, gr, gg, gb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.14f, 0.42f, -0.16f, -swing, -0.10f, -0.36f, -0.10f, 0.10f, 0, 0.10f, 0, gr, gg, gb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.14f, 0.42f, -0.16f,  swing, -0.10f, -0.36f, -0.10f, 0.10f, 0, 0.10f, 0, gr, gg, gb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.14f, 0.42f,  0.16f,  swing, -0.10f, -0.42f, -0.10f, 0.10f, -0.36f, 0.10f, 0, dr, dg, db, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.14f, 0.42f,  0.16f, -swing, -0.10f, -0.42f, -0.10f, 0.10f, -0.36f, 0.10f, 0, dr, dg, db, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.14f, 0.42f, -0.16f, -swing, -0.10f, -0.42f, -0.10f, 0.10f, -0.36f, 0.10f, 0, dr, dg, db, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.14f, 0.42f, -0.16f,  swing, -0.10f, -0.42f, -0.10f, 0.10f, -0.36f, 0.10f, 0, dr, dg, db, 255);
            break;
        }
        case MOB_SPIDER: {
            uint8_t cr = mod_c(44, rm), cg = mod_c(38, gm), cb = mod_c(44, bm);
            uint8_t dr = mod_c(68, rm), dg = mod_c(54, gm), db = mod_c(58, bm);
            /* Segmented Abdomen + Thorax + Head */
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.45f, -0.32f, 0, -0.30f, -0.20f, -0.34f, 0.30f, 0.21f, 0.30f, 0, cr, cg, cb, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.66f, -0.34f, 0, -0.14f, -0.02f, -0.18f, 0.14f, 0.02f, 0.14f, 0, dr, dg, db, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.42f,  0.08f, 0, -0.16f, -0.13f, -0.14f, 0.16f, 0.14f, 0.14f, 0, dr, dg, db, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, 0, 0.44f,  0.36f, 0, -0.22f, -0.16f, -0.18f, 0.22f, 0.16f, 0.18f, 0, cr, cg, cb, 255);
            /* 8 bright glowing crimson eyes (emissive!) */
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.08f, 0.46f, 0.54f, 0, -0.035f, -0.030f, -0.01f, 0.035f, 0.030f, 0.018f, 0, 255, 24, 24, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.08f, 0.46f, 0.54f, 0, -0.035f, -0.030f, -0.01f, 0.035f, 0.030f, 0.018f, 0, 255, 24, 24, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.16f, 0.45f, 0.54f, 0, -0.025f, -0.025f, -0.01f, 0.025f, 0.025f, 0.018f, 0, 238, 18, 18, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.16f, 0.45f, 0.54f, 0, -0.025f, -0.025f, -0.01f, 0.025f, 0.025f, 0.018f, 0, 238, 18, 18, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.12f, 0.53f, 0.54f, 0, -0.020f, -0.020f, -0.01f, 0.020f, 0.020f, 0.018f, 0, 255, 42, 42, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.12f, 0.53f, 0.54f, 0, -0.020f, -0.020f, -0.01f, 0.020f, 0.020f, 0.018f, 0, 255, 42, 42, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw, -0.04f, 0.53f, 0.54f, 0, -0.018f, -0.018f, -0.01f, 0.018f, 0.018f, 0.018f, 0, 255, 42, 42, 255);
            push_voxel_box(r, m->x, m->y, m->z, yaw,  0.04f, 0.53f, 0.54f, 0, -0.018f, -0.018f, -0.01f, 0.018f, 0.018f, 0.018f, 0, 255, 42, 42, 255);
            /* 8 articulated 2-segment angled legs (4 per side) */
            for (int l = 0; l < 4; l++) {
                float lz = -0.14f + (float)l * 0.14f;
                float ls = (l % 2 == 0) ? swing * 0.7f : -swing * 0.7f;
                /* Upper femur outward + lower tibia down to ground */
                push_voxel_box(r, m->x, m->y, m->z, yaw, -0.34f, 0.44f, lz,  ls, -0.22f, -0.04f, -0.04f, 0.18f, 0.05f, 0.04f, 0, dr, dg, db, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.34f, 0.44f, lz, -ls, -0.18f, -0.04f, -0.04f, 0.22f, 0.05f, 0.04f, 0, dr, dg, db, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw, -0.60f, 0.24f, lz,  ls, -0.07f, -0.24f, -0.04f, 0.07f, 0.22f, 0.04f, 0, cr, cg, cb, 255);
                push_voxel_box(r, m->x, m->y, m->z, yaw,  0.60f, 0.24f, lz, -ls, -0.07f, -0.24f, -0.04f, 0.07f, 0.22f, 0.04f, 0, cr, cg, cb, 255);
            }
            break;
        }
        default: break;
    }
}

static bool visible(const Camera *cam, float x, float y, float z, float radius) {
    if (!cam) return true;
    for (int i = 0; i < 6; i++) {
        const float *p = cam->frustum[i];
        if (x * p[0] + y * p[1] + z * p[2] + p[3] < -radius) return false;
    }
    return true;
}

void entity_render_visible(Renderer *r, const GameState *gs, float sky_brightness,
                           const Camera *cam) {
    if (!gs) return;
    s_ent_cnt = 0;

    /* 1. Mobs */
    for (int i = 0; i < MAX_MOBS; i++) {
        const Mob *m = &gs->mobs[i];
        float radius = m->ai_state == MOB_AI_PULSE ? ORRERY_PULSE_RADIUS + 0.5f : 2.5f;
        if (m->active && visible(cam, m->x, m->y + 1.0f, m->z, radius)) {
            render_mob(r, m, sky_brightness);
        }
    }

    /* 2. Dropped Items (bobbing rotating mini-cubes) */
    uint8_t ilum = (uint8_t)(cz_clampf(sky_brightness, 0.35f, 1.0f) * 255.0f);
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        const DroppedItem *d = &gs->dropped_items[i];
        if (!d->active || !visible(cam, d->x, d->y + 0.16f, d->z, 0.32f)) continue;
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
        if (!p->active || !visible(cam, p->x, p->y, p->z, 0.3f)) continue;
        float yaw = atan2f(p->vx, p->vz);
        if (!p->from_player && gs->world && gs->world->dimension != DIM_OVERWORLD) {
            bool ember = gs->world->dimension == DIM_NETHER;
            push_voxel_box(r, p->x, p->y, p->z, yaw, 0, 0, 0, 0,
                           -.12f, -.12f, -.24f, .12f, .12f, .24f,
                           0, ember ? 255 : 111, ember ? 145 : 255, ember ? 40 : 245, 255);
            continue;
        }
        push_voxel_box(r, p->x, p->y, p->z, yaw,
                       0, 0, 0, 0,
                       -0.03f, -0.03f, -0.28f, 0.03f, 0.03f, 0.28f,
                       0, 146, 108, 62, 255);
    }

    /* 4. Primed TNT */
    for (int i = 0; i < MAX_TNT_PRIMED; i++) {
        const PrimedTNT *t = &gs->primed_tnt[i];
        if (!t->active || !visible(cam, t->x, t->y + 0.5f, t->z, 0.9f)) continue;
        bool flash = (((int)(t->fuse * 8.0f)) % 2) == 0;
        push_voxel_box(r, t->x, t->y + 0.5f, t->z, 0,
                       0, 0, 0, 0,
                       -0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f,
                       flash ? 0 : 57, 255, flash ? 255 : 220, flash ? 255 : 220, 255);
    }

    /* 5. Particles */
    for (int i = 0; i < MAX_PARTICLES; i++) {
        const Particle *p = &gs->particles[i];
        if (!p->active || !visible(cam, p->x, p->y, p->z, 1.74f * p->size)) continue;
        float s = p->size;
        push_voxel_box(r, p->x, p->y, p->z, 0,
                       0, 0, 0, 0,
                       -s, -s, -s, s, s, s,
                       0, p->r, p->g, p->b, p->a);
    }

    flush_ent_buf(r);
}

/* The software renderer has its own projection and clipping. */
void entity_render_all(Renderer *r, const GameState *gs, float sky_brightness) {
    entity_render_visible(r, gs, sky_brightness, NULL);
}
