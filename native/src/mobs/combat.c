#include "core/mobs_api.h"
#include "core/game.h"
#include <math.h>

static uint32_t s_combat_rng = 0x13579BDFu;

static int combat_rand_range(int lo, int hi) {
    uint32_t x = s_combat_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_combat_rng = x ? x : 0x2468ACE1u;
    if (hi <= lo) return lo;
    return lo + (int)(s_combat_rng % (uint32_t)(hi - lo + 1));
}

static bool ray_aabb_hit(Vec3 orig, Vec3 dir, AABB box, float max_dist, float *out_t) {
    float tmin = 0.0f;
    float tmax = max_dist;

    const float o[3] = {orig.x, orig.y, orig.z};
    const float d[3] = {dir.x, dir.y, dir.z};
    const float bmin[3] = {box.min_x, box.min_y, box.min_z};
    const float bmax[3] = {box.max_x, box.max_y, box.max_z};

    for (int i = 0; i < 3; i++) {
        if (fabsf(d[i]) < 1e-6f) {
            if (o[i] < bmin[i] || o[i] > bmax[i]) return false;
        } else {
            float inv = 1.0f / d[i];
            float t1 = (bmin[i] - o[i]) * inv;
            float t2 = (bmax[i] - o[i]) * inv;
            if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
            if (t1 > tmin) tmin = t1;
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }
    *out_t = tmin;
    return true;
}

static void mob_drop_loot(GameState *gs, const Mob *m) {
    float dx = m->x;
    float dy = m->y + 0.5f;
    float dz = m->z;

    switch (m->type) {
        case MOB_PIG: {
            int n = combat_rand_range(1, 2);
            dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_RAW_PORK, (uint8_t)n, 0});
            break;
        }
        case MOB_COW: {
            int beef = combat_rand_range(1, 2);
            int leather = combat_rand_range(0, 2);
            dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_RAW_BEEF, (uint8_t)beef, 0});
            if (leather > 0) {
                dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_LEATHER, (uint8_t)leather, 0});
            }
            break;
        }
        case MOB_SHEEP: {
            int wool = combat_rand_range(1, 2);
            dropped_items_spawn(gs, dx, dy, dz, (ItemStack){(ItemId)BLOCK_WOOL_WHITE, (uint8_t)wool, 0});
            break;
        }
        case MOB_CHICKEN: {
            dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_RAW_CHICKEN, 1, 0});
            int feathers = combat_rand_range(0, 2);
            if (feathers > 0) {
                dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_FEATHER, (uint8_t)feathers, 0});
            }
            break;
        }
        case MOB_ZOMBIE: {
            int flesh = combat_rand_range(0, 2);
            if (flesh > 0) {
                dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_ROTTEN_FLESH, (uint8_t)flesh, 0});
            }
            break;
        }
        case MOB_SKELETON: {
            int bones = combat_rand_range(0, 2);
            int arrows = combat_rand_range(0, 2);
            if (bones > 0) {
                dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_BONE, (uint8_t)bones, 0});
            }
            if (arrows > 0) {
                dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_ARROW, (uint8_t)arrows, 0});
            }
            break;
        }
        case MOB_CREEPER: {
            int gp = combat_rand_range(0, 2);
            if (gp > 0) {
                dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_GUNPOWDER, (uint8_t)gp, 0});
            }
            break;
        }
        case MOB_SPIDER: {
            int str = combat_rand_range(0, 2);
            if (str > 0) {
                dropped_items_spawn(gs, dx, dy, dz, (ItemStack){ITEM_STRING, (uint8_t)str, 0});
            }
            break;
        }
        default:
            break;
    }
}

void combat_damage_mob(GameState *gs, int mob_idx, float damage, float kb_x, float kb_y, float kb_z) {
    if (!gs || mob_idx < 0 || mob_idx >= MAX_MOBS) return;
    Mob *m = &gs->mobs[mob_idx];
    if (!m->active) return;

    /* Brief invulnerability window prevents multi-hit per swing */
    if (m->hurt_timer > 0.25f) return;

    m->health -= damage;
    m->hurt_timer = 0.45f;
    m->vx += kb_x;
    m->vy += kb_y;
    m->vz += kb_z;
    if (kb_y > 0.5f) m->on_ground = false;

    audio_play(SFX_HURT, 0.75f);
    particles_spawn_burst(gs->particles, m->x, m->y + m->height * 0.5f, m->z, 220, 40, 40, 8);

    if (!m->hostile) {
        m->ai_state = MOB_AI_FLEE;
        m->ai_timer = 4.0f;
        m->target_yaw = atan2f(-(m->x - gs->player.x), m->z - gs->player.z);
        m->yaw = m->target_yaw;
    } else if (m->type == MOB_SPIDER) {
        m->ai_state = MOB_AI_CHASE;
    }

    if (m->health <= 0.0f) {
        m->health = 0.0f;
        m->active = false;
        particles_spawn_burst(gs->particles, m->x, m->y + 0.5f, m->z, 235, 235, 235, 12);
        player_add_xp(&gs->player, m->hostile ? 5 : 2);
        mob_drop_loot(gs, m);
    }
}

bool combat_player_melee_attack(GameState *gs) {
    if (!gs || gs->player.dead) return false;
    Player *p = &gs->player;
    if (p->attack_cooldown > 0.0f) return false;

    p->attack_cooldown = 0.35f;
    p->swing_timer = 0.25f;

    float cp = cosf(p->pitch);
    Vec3 dir = {
        sinf(p->yaw) * cp,
        sinf(p->pitch),
        cosf(p->yaw) * cp
    };
    Vec3 origin = {p->x, p->y + p->eye_height, p->z};

    const float reach = 3.6f;
    int best_idx = -1;
    float best_t = reach + 1.0f;

    for (int i = 0; i < MAX_MOBS; i++) {
        const Mob *m = &gs->mobs[i];
        if (!m->active) continue;

        float hw = m->width * 0.5f + 0.15f;
        AABB box = {
            m->x - hw, m->y - 0.1f, m->z - hw,
            m->x + hw, m->y + m->height + 0.1f, m->z + hw
        };
        float t = 0.0f;
        if (ray_aabb_hit(origin, dir, box, reach, &t) && t < best_t) {
            best_t = t;
            best_idx = i;
        }
    }

    if (best_idx < 0) return false;

    ItemStack *held = inventory_get_held(&p->inv);
    const ItemDef *def = (held && held->id != ITEM_NONE) ? item_get_def(held->id) : NULL;
    float dmg = (def && def->attack_damage > 0.0f) ? def->attack_damage : 1.0f;

    bool crit = (!p->on_ground && !p->in_water && p->vy < -0.5f);
    if (crit) dmg *= 1.5f;

    Mob *target = &gs->mobs[best_idx];
    float dx = target->x - p->x;
    float dz = target->z - p->z;
    float hlen = sqrtf(dx * dx + dz * dz);
    if (hlen < 0.01f) hlen = 1.0f;
    float kb_strength = crit ? 7.0f : 5.2f;

    combat_damage_mob(gs, best_idx, dmg, (dx / hlen) * kb_strength, 4.2f, (dz / hlen) * kb_strength);
    if (crit) {
        particles_spawn_burst(gs->particles, target->x, target->y + target->height * 0.7f, target->z, 255, 230, 80, 10);
    }
    inventory_damage_held_tool(&p->inv);
    return true;
}

void combat_fire_arrow(GameState *gs, bool from_player, Vec3 origin, Vec3 dir, float speed, float damage) {
    if (!gs) return;
    float len = vec3_len(dir);
    if (len < 1e-5f) return;
    Vec3 ndir = vec3_scale(dir, 1.0f / len);

    for (int i = 0; i < MAX_PROJECTILES; i++) {
        Projectile *pr = &gs->projectiles[i];
        if (!pr->active) {
            pr->active = true;
            pr->from_player = from_player;
            pr->x = origin.x;
            pr->y = origin.y;
            pr->z = origin.z;
            pr->vx = ndir.x * speed;
            pr->vy = ndir.y * speed;
            pr->vz = ndir.z * speed;
            pr->damage = damage;
            pr->life = 60.0f;
            pr->stuck = false;
            audio_play(SFX_BOW, 0.7f);
            return;
        }
    }
}

void combat_explode(GameState *gs, float x, float y, float z, float radius, float max_damage) {
    if (!gs || !gs->world) return;
    World *w = gs->world;

    int32_t r_ceil = (int32_t)ceilf(radius);
    int32_t cx = cz_floori(x);
    int32_t cy = cz_floori(y);
    int32_t cz = cz_floori(z);

    for (int32_t dy = -r_ceil; dy <= r_ceil; dy++) {
        int32_t by = cy + dy;
        if (by <= 1 || by >= CHUNK_H - 1) continue;
        for (int32_t dz = -r_ceil; dz <= r_ceil; dz++) {
            for (int32_t dx = -r_ceil; dx <= r_ceil; dx++) {
                float d2 = (float)(dx * dx + dy * dy + dz * dz);
                if (d2 > radius * radius) continue;

                int32_t bx = cx + dx;
                int32_t bz = cz + dz;
                BlockId b = world_get_block(w, bx, by, bz);
                if (b == BLOCK_AIR || b == BLOCK_BEDROCK || b == BLOCK_OBSIDIAN || block_is_fluid(b)) {
                    continue;
                }
                world_set_block(w, bx, by, bz, BLOCK_AIR, 0);
                lighting_update_at(w, bx, by, bz);
                fluids_schedule_around(w, bx, by, bz);
            }
        }
    }

    float dmg_radius = radius * 1.6f;
    for (int i = 0; i < MAX_MOBS; i++) {
        Mob *m = &gs->mobs[i];
        if (!m->active) continue;
        float dx = m->x - x;
        float dy = (m->y + m->height * 0.5f) - y;
        float dz = m->z - z;
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d < dmg_radius) {
            float falloff = 1.0f - (d / dmg_radius);
            float inv = (d > 0.05f) ? (1.0f / d) : 1.0f;
            combat_damage_mob(gs, i, max_damage * falloff,
                              dx * inv * 8.0f * falloff,
                              5.0f * falloff,
                              dz * inv * 8.0f * falloff);
        }
    }

    Player *p = &gs->player;
    if (!p->dead && gs->mode == GAMEMODE_SURVIVAL) {
        float dx = p->x - x;
        float dy = (p->y + p->eye_height * 0.5f) - y;
        float dz = p->z - z;
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d < dmg_radius) {
            float falloff = 1.0f - (d / dmg_radius);
            float inv = (d > 0.05f) ? (1.0f / d) : 1.0f;
            player_damage(gs, max_damage * falloff,
                          dx * inv * 9.0f * falloff,
                          6.0f * falloff,
                          dz * inv * 9.0f * falloff);
        }
    }

    particles_spawn_burst(gs->particles, x, y, z, 240, 210, 140, 24);
    audio_play(SFX_EXPLODE, 1.0f);
}

void projectiles_update(GameState *gs, float dt) {
    if (!gs || !gs->world) return;
    if (dt > 0.05f) dt = 0.05f;
    if (dt <= 0.0f) return;

    World *w = gs->world;
    Player *p = &gs->player;

    for (int i = 0; i < MAX_PROJECTILES; i++) {
        Projectile *pr = &gs->projectiles[i];
        if (!pr->active) continue;

        pr->life -= dt;
        if (pr->life <= 0.0f) {
            pr->active = false;
            continue;
        }

        if (pr->stuck) {
            if (!block_is_solid(world_get_block(w, cz_floori(pr->x), cz_floori(pr->y), cz_floori(pr->z)))) {
                pr->active = false;
            }
            continue;
        }

        pr->vy -= 18.0f * dt;

        Vec3 old_pos = {pr->x, pr->y, pr->z};
        Vec3 disp = {pr->vx * dt, pr->vy * dt, pr->vz * dt};
        float seg_len = vec3_len(disp);
        if (seg_len < 1e-6f) continue;
        Vec3 seg_dir = vec3_scale(disp, 1.0f / seg_len);

        /* Swept block collision along segment */
        bool block_hit = false;
        float t_block = seg_len;
        int bsteps = (int)ceilf(seg_len * 5.0f);
        if (bsteps < 1) bsteps = 1;
        for (int s = 1; s <= bsteps; s++) {
            float ts = seg_len * ((float)s / (float)bsteps);
            Vec3 sp = vec3_add(old_pos, vec3_scale(seg_dir, ts));
            if (block_is_solid(world_get_block(w, cz_floori(sp.x), cz_floori(sp.y), cz_floori(sp.z)))) {
                block_hit = true;
                t_block = ts;
                break;
            }
        }

        float max_t = block_hit ? t_block : seg_len;

        /* Swept segment-vs-AABB entity hit detection */
        if (pr->from_player) {
            int best_idx = -1;
            float best_t = max_t + 1.0f;
            for (int m_idx = 0; m_idx < MAX_MOBS; m_idx++) {
                Mob *m = &gs->mobs[m_idx];
                if (!m->active) continue;
                float hw = m->width * 0.5f + 0.15f;
                AABB mbox = {
                    m->x - hw, m->y - 0.1f, m->z - hw,
                    m->x + hw, m->y + m->height + 0.1f, m->z + hw
                };
                float t_hit = 0.0f;
                if (ray_aabb_hit(old_pos, seg_dir, mbox, max_t, &t_hit) && t_hit < best_t) {
                    best_t = t_hit;
                    best_idx = m_idx;
                }
            }
            if (best_idx >= 0) {
                float hlen = sqrtf(pr->vx * pr->vx + pr->vz * pr->vz);
                if (hlen < 0.01f) hlen = 1.0f;
                combat_damage_mob(gs, best_idx, pr->damage,
                                  (pr->vx / hlen) * 4.5f, 2.8f, (pr->vz / hlen) * 4.5f);
                pr->active = false;
                continue;
            }
        } else if (!p->dead && gs->mode == GAMEMODE_SURVIVAL) {
            AABB pbox = {
                p->x - 0.40f, p->y, p->z - 0.40f,
                p->x + 0.40f, p->y + 1.85f, p->z + 0.40f
            };
            float t_hit = 0.0f;
            if (ray_aabb_hit(old_pos, seg_dir, pbox, max_t, &t_hit)) {
                float hlen = sqrtf(pr->vx * pr->vx + pr->vz * pr->vz);
                if (hlen < 0.01f) hlen = 1.0f;
                player_damage(gs, pr->damage,
                              (pr->vx / hlen) * 4.0f, 2.5f, (pr->vz / hlen) * 4.0f);
                pr->active = false;
                continue;
            }
        }

        if (block_hit) {
            Vec3 hp = vec3_add(old_pos, vec3_scale(seg_dir, t_block));
            pr->x = hp.x;
            pr->y = hp.y;
            pr->z = hp.z;
            pr->vx = pr->vy = pr->vz = 0.0f;
            pr->stuck = true;
            if (pr->life > 8.0f) pr->life = 8.0f;
            particles_spawn_burst(gs->particles, pr->x, pr->y, pr->z, 190, 190, 190, 3);
        } else {
            pr->x = old_pos.x + disp.x;
            pr->y = old_pos.y + disp.y;
            pr->z = old_pos.z + disp.z;
        }
    }
}
