#include "core/mobs_api.h"
#include "mobs/collision.h"
#include <math.h>
#include <string.h>

/* Internal AI tick implemented in mob_ai.c */
void mob_ai_tick(GameState *gs, Mob *m, int mob_idx, float dt);

static uint32_t s_mob_rng = 0x9E3779B9u;
static float s_spawn_timer = 0.0f;

static uint32_t mob_rand_u32(void) {
    uint32_t x = s_mob_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_mob_rng = x ? x : 0xA5A5A5A5u;
    return s_mob_rng;
}

static float mob_rand_f01(void) {
    return (float)(mob_rand_u32() & 0x00FFFFFFu) / (float)0x01000000u;
}

static int mob_rand_range(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + (int)(mob_rand_u32() % (uint32_t)(hi - lo + 1));
}

void mobs_init(GameState *gs) {
    if (!gs) return;
    memset(gs->mobs, 0, sizeof(gs->mobs));
    memset(gs->projectiles, 0, sizeof(gs->projectiles));
    /* Session travel restores the destination's dropped items before this call. */
    memset(gs->primed_tnt, 0, sizeof(gs->primed_tnt));
    s_mob_rng = (gs->world && gs->world->seed) ? (gs->world->seed ^ 0x517CC1B7u) : 0x9E3779B9u;
    s_spawn_timer = 0.5f;
}

bool mob_is_hostile(MobType type) {
    return type == MOB_ZOMBIE || type == MOB_SKELETON ||
           type == MOB_CREEPER || type == MOB_SPIDER ||
           type == MOB_SLAGBACK || type == MOB_CINDER_POD || type == MOB_SHARD_ORRERY;
}

const char *mob_get_name(MobType type) {
    switch (type) {
        case MOB_PIG:      return "Pig";
        case MOB_COW:      return "Cow";
        case MOB_SHEEP:    return "Sheep";
        case MOB_CHICKEN:  return "Chicken";
        case MOB_ZOMBIE:   return "Zombie";
        case MOB_SKELETON: return "Skeleton";
        case MOB_CREEPER:  return "Creeper";
        case MOB_SPIDER:   return "Spider";
        case MOB_SLAGBACK: return "Slagback";
        case MOB_CINDER_POD: return "Cinder Pod";
        case MOB_SHARD_ORRERY: return "Shard Orrery";
        default:           return "Mob";
    }
}

static void mob_get_stats(MobType type, float *out_w, float *out_h, float *out_hp) {
    switch (type) {
        case MOB_PIG:      *out_w = 0.90f; *out_h = 0.90f; *out_hp = 10.0f; break;
        case MOB_COW:      *out_w = 0.90f; *out_h = 1.40f; *out_hp = 10.0f; break;
        case MOB_SHEEP:    *out_w = 0.90f; *out_h = 1.30f; *out_hp = 8.0f;  break;
        case MOB_CHICKEN:  *out_w = 0.40f; *out_h = 0.70f; *out_hp = 4.0f;  break;
        case MOB_ZOMBIE:   *out_w = 0.60f; *out_h = 1.95f; *out_hp = 20.0f; break;
        case MOB_SKELETON: *out_w = 0.60f; *out_h = 1.99f; *out_hp = 20.0f; break;
        case MOB_CREEPER:  *out_w = 0.60f; *out_h = 1.70f; *out_hp = 20.0f; break;
        case MOB_SPIDER:   *out_w = 1.40f; *out_h = 0.90f; *out_hp = 16.0f; break;
        case MOB_SLAGBACK: *out_w = 0.96f; *out_h = 1.00f; *out_hp = 16.0f; break;
        case MOB_CINDER_POD: *out_w = 0.80f; *out_h = 1.65f; *out_hp = 12.0f; break;
        case MOB_SHARD_ORRERY: *out_w = 2.60f; *out_h = 3.0f; *out_hp = 96.0f; break;
        default:           *out_w = 0.60f; *out_h = 1.80f; *out_hp = 10.0f; break;
    }
}

int mobs_spawn(GameState *gs, MobType type, float x, float y, float z) {
    if (!gs || type <= MOB_NONE || type >= MOB_TYPE_COUNT) return -1;

    bool hostile = mob_is_hostile(type);
    if (type == MOB_SHARD_ORRERY) {
        if (!gs->world || gs->world->dimension != DIM_END || gs->end_defeated) return -1;
        for (int i = 0; i < MAX_MOBS; ++i)
            if (gs->mobs[i].active && gs->mobs[i].type == type) return -1;
    } else if (hostile && gs->difficulty == DIFF_PEACEFUL) return -1;

    int slot = -1;
    for (int i = 0; i < MAX_MOBS; i++) {
        if (!gs->mobs[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return -1;

    Mob *m = &gs->mobs[slot];
    memset(m, 0, sizeof(*m));
    m->type = type;
    m->active = true;
    m->hostile = hostile;
    m->x = x;
    m->y = y;
    m->z = z;
    m->yaw = mob_rand_f01() * (float)(2.0 * M_PI);
    m->target_yaw = m->yaw;
    mob_get_stats(type, &m->width, &m->height, &m->max_health);
    m->health = m->max_health;
    m->ai_state = MOB_AI_IDLE;
    m->ai_timer = 1.0f + mob_rand_f01() * 2.5f;
    if (type == MOB_SHARD_ORRERY) {
        m->attack_cooldown = 2.5f;
        if (gs->guardian_health > 0) m->health = gs->guardian_health;
    }
    return slot;
}

static bool mob_space_clear(const World *w, int32_t x, int32_t y, int32_t z, int height_blocks) {
    if (y <= 1 || y + height_blocks >= CHUNK_H - 1) return false;
    BlockId floor_b = world_get_block(w, x, y - 1, z);
    if (!block_is_solid(floor_b) || floor_b == BLOCK_CACTUS || floor_b == BLOCK_DOOR ||
        block_bounds(floor_b, x, y - 1, z).max_y < y) return false;

    for (int dy = 0; dy < height_blocks; dy++) {
        BlockId b = world_get_block(w, x, y + dy, z);
        if (block_is_solid(b) || block_is_fluid(b)) return false;
    }
    return true;
}

static bool is_daytime(const World *w) {
    return w->time_of_day < 0.48f || w->time_of_day > 0.96f;
}

static uint8_t effective_light_at(const World *w, int32_t x, int32_t y, int32_t z) {
    uint8_t packed = world_get_light(w, x, y, z);
    uint8_t sky = light_get_sky(packed);
    uint8_t blk = light_get_block(packed);
    if (!is_daytime(w)) {
        sky = (sky > 4) ? 4 : sky;
    }
    return (blk > sky) ? blk : sky;
}

static void mobs_try_natural_spawn(GameState *gs, int passive_count, int hostile_count) {
    World *w = gs->world;
    if (!w) return;

    bool nether = w->dimension == DIM_NETHER;
    const int max_passive = 16;
    const int max_hostile = nether ? 7 : 24;
    bool want_passive = !nether && (passive_count < max_passive) && is_daytime(w);
    bool want_hostile = (hostile_count < max_hostile) && (gs->difficulty != DIFF_PEACEFUL);
    if (!want_passive && !want_hostile) return;

    float angle = mob_rand_f01() * (float)(2.0 * M_PI);
    float dist = nether ? 10.0f + mob_rand_f01() * 9.0f : 14.0f + mob_rand_f01() * 28.0f;
    int32_t sx = cz_floori(gs->player.x + cosf(angle) * dist);
    int32_t sz = cz_floori(gs->player.z + sinf(angle) * dist);

    int32_t cx = cz_div_floor(sx, CHUNK_W);
    int32_t cz = cz_div_floor(sz, CHUNK_D);
    if (!world_get_chunk(w, cx, cz)) return;

    if (nether) {
        /* Probe near the player's floor, not the top of the cavern roof. */
        int py = cz_floori(gs->player.y);
        for (int i = 0; i <= 16; ++i) {
            int sy = py + ((i & 1) ? -(i + 1) / 2 : i / 2);
            if (!mob_space_clear(w, sx, sy, sz, 2)) continue;
            MobType type = mob_rand_range(0, 2) ? MOB_SLAGBACK : MOB_CINDER_POD;
            mobs_spawn(gs, type, sx + 0.5f, sy + 0.02f, sz + 0.5f);
            break;
        }
        return;
    }

    /* Try passive spawn on sunlit grass */
    if (want_passive && (mob_rand_u32() & 1u) == 0u) {
        int32_t sy = world_get_surface_y(w, sx, sz) + 1;
        if (sy > SEA_LEVEL && sy < CHUNK_H - 3) {
            BlockId ground = world_get_block(w, sx, sy - 1, sz);
            if (ground == BLOCK_GRASS && mob_space_clear(w, sx, sy, sz, 2)) {
                uint8_t sky = light_get_sky(world_get_light(w, sx, sy, sz));
                if (sky >= 9) {
                    static const MobType passive_types[4] = {
                        MOB_PIG, MOB_COW, MOB_SHEEP, MOB_CHICKEN
                    };
                    MobType t = passive_types[mob_rand_range(0, 3)];
                    mobs_spawn(gs, t, (float)sx + 0.5f, (float)sy + 0.02f, (float)sz + 0.5f);
                    return;
                }
            }
        }
    }

    /* Try hostile spawn at night or in dark caves (light <= 7) */
    if (want_hostile) {
        int32_t sy;
        if (!is_daytime(w) && (mob_rand_u32() & 1u) == 0u) {
            sy = world_get_surface_y(w, sx, sz) + 1;
        } else {
            int32_t py = cz_floori(gs->player.y);
            int32_t lo = cz_clampi(py - 18, 4, CHUNK_H - 4);
            int32_t hi = cz_clampi(py + 12, 4, CHUNK_H - 4);
            sy = mob_rand_range(lo, hi);
        }

        if (mob_space_clear(w, sx, sy, sz, 2) && effective_light_at(w, sx, sy, sz) <= 7) {
            static const MobType hostile_types[4] = {
                MOB_ZOMBIE, MOB_SKELETON, MOB_CREEPER, MOB_SPIDER
            };
            MobType t = hostile_types[mob_rand_range(0, 3)];
            /* A spider extends into the eight cells around its spawn column. */
            if (t == MOB_SPIDER && world_aabb_collides(w, (AABB){
                    sx - 0.2f, sy, sz - 0.2f, sx + 1.2f, sy + 0.92f, sz + 1.2f})) return;
            mobs_spawn(gs, t, (float)sx + 0.5f, (float)sy + 0.02f, (float)sz + 0.5f);
        }
    }
}

void mobs_update(GameState *gs, float dt) {
    if (!gs || !gs->world) return;
    if (dt > 0.05f) dt = 0.05f;
    if (dt <= 0.0f) return;

    int passive_count = 0;
    int hostile_count = 0;
    bool in_end = gs->world->dimension == DIM_END;
    bool boss_alive = false;
    const float despawn_dist_sq = 56.0f * 56.0f;

    for (int i = 0; i < MAX_MOBS; i++) {
        Mob *m = &gs->mobs[i];
        if (!m->active) continue;

        if (m->type == MOB_SHARD_ORRERY) {
            if (!in_end || gs->end_defeated || boss_alive) {
                m->active = false;
                continue;
            }
            boss_alive = true;
            mob_ai_tick(gs, m, i, dt);
            continue;
        }

        bool nether_mob = m->type == MOB_SLAGBACK || m->type == MOB_CINDER_POD;
        if (in_end || nether_mob != (gs->world->dimension == DIM_NETHER) ||
            (m->hostile && gs->difficulty == DIFF_PEACEFUL)) {
            m->active = false;
            continue;
        }

        float dx = m->x - gs->player.x;
        float dy = m->y - gs->player.y;
        float dz = m->z - gs->player.z;
        float dist_sq = dx * dx + dy * dy + dz * dz;

        if (dist_sq > despawn_dist_sq || m->y < -16.0f) {
            m->active = false;
            continue;
        }

        mob_ai_tick(gs, m, i, dt);

        if (m->active) {
            if (m->hostile) hostile_count++;
            else passive_count++;
        }
    }

    if (in_end) {
        if (!boss_alive && !gs->end_defeated && !gs->player.dead) {
            /* In front of the arrival pad, clear of the return gate. */
            float x = 14.5f, y = 71.1f, z = -3.5f;
            while (y < CHUNK_H - 4 && world_aabb_collides(gs->world,
                   (AABB){x - 1.3f, y, z - 1.3f, x + 1.3f, y + 3.0f, z + 1.3f})) y += 1.0f;
            if (mobs_spawn(gs, MOB_SHARD_ORRERY, x, y, z) >= 0)
                ui_show_toast(&gs->ui, "The End - Defeat the Shard Orrery", 2.5f);
        }
        return;
    }
    s_spawn_timer -= dt;
    if (s_spawn_timer <= 0.0f) {
        s_spawn_timer = gs->world->dimension == DIM_NETHER ? 2.8f : 0.8f;
        mobs_try_natural_spawn(gs, passive_count, hostile_count);
    }
}
