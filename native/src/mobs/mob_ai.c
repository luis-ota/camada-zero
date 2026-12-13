#include "core/mobs_api.h"
#include "mobs/collision.h"
#include <math.h>

/* Internal combat helper implemented in combat.c */
void combat_explode(GameState *gs, float x, float y, float z, float radius, float max_damage);

static float ai_rand_f01(const Mob *m, const GameState *gs) {
    uint32_t h = (uint32_t)cz_floori(m->x) * 73856093u ^
                 (uint32_t)cz_floori(m->z) * 19349663u ^
                 gs->world->tick_count;
    h ^= h >> 16;
    h *= 0x45D9F3Bu;
    h ^= h >> 16;
    return (float)(h & 0x00FFFFFFu) / (float)0x01000000u;
}

static float wrap_angle(float a) {
    while (a > (float)M_PI) a -= (float)(2.0 * M_PI);
    while (a < -(float)M_PI) a += (float)(2.0 * M_PI);
    return a;
}

static float lerp_angle(float cur, float target, float t) {
    float diff = wrap_angle(target - cur);
    return wrap_angle(cur + diff * cz_clampf(t, 0.0f, 1.0f));
}

static bool mob_aabb_collides(const World *w, float x, float y, float z, float hw, float h) {
    return world_aabb_collides(w, (AABB){x - hw, y, z - hw, x + hw, y + h, z + hw});
}

static float mob_yaw_from_dir(float dx, float dz) {
    return atan2f(-dx, dz);
}

static float mob_fwd_x(float yaw) { return -sinf(yaw); }
static float mob_fwd_z(float yaw) { return  cosf(yaw); }

static bool mob_ahead_is_hazard(const World *w, float x, float y, float z, float yaw) {
    float ax = x + mob_fwd_x(yaw) * 0.9f;
    float az = z + mob_fwd_z(yaw) * 0.9f;
    int32_t bx = cz_floori(ax);
    int32_t bz = cz_floori(az);
    int32_t by = cz_floori(y);

    BlockId at_feet = world_get_block(w, bx, by, bz);
    BlockId below1 = world_get_block(w, bx, by - 1, bz);
    if (at_feet == BLOCK_LAVA || below1 == BLOCK_LAVA) return true;

    /* Avoid drops deeper than 2 blocks when wandering */
    if (!block_is_solid(below1) &&
        !block_is_solid(world_get_block(w, bx, by - 2, bz)) &&
        !block_is_solid(world_get_block(w, bx, by - 3, bz))) {
        return true;
    }
    return false;
}

static bool mob_has_line_of_sight(const World *w, Vec3 from, Vec3 to) {
    Vec3 d = vec3_sub(to, from);
    return !raycast_solid(w, from, d, vec3_len(d)).hit;
}

static void mob_apply_physics(GameState *gs, Mob *m, int mob_idx, float dt) {
    World *w = gs->world;
    float hw = m->width * 0.5f;

    BlockId body_b = world_get_block(w, cz_floori(m->x), cz_floori(m->y + 0.3f), cz_floori(m->z));
    BlockId feet_b = world_get_block(w, cz_floori(m->x), cz_floori(m->y), cz_floori(m->z));
    m->in_water = (body_b == BLOCK_WATER || feet_b == BLOCK_WATER);
    bool in_lava = (body_b == BLOCK_LAVA || feet_b == BLOCK_LAVA);

    if (in_lava && m->type != MOB_SLAGBACK && m->type != MOB_CINDER_POD) {
        m->burn_timer += dt * 3.0f;
        if (m->burn_timer >= 1.0f) {
            m->burn_timer -= 1.0f;
            combat_damage_mob(gs, mob_idx, 4.0f, 0.0f, 2.0f, 0.0f);
            if (!m->active) return;
        }
    }

    if (m->in_water) {
        m->vy += 18.0f * dt;
        if (m->vy > 4.0f) m->vy = 4.0f;
        float drag = powf(0.88f, dt * 60.0f);
        m->vx *= drag;
        m->vz *= drag;
    } else {
        m->vy -= 24.0f * dt;
        if (m->vy < -32.0f) m->vy = -32.0f;
    }

    /* Vertical collision */
    AABB body = {m->x - hw, m->y, m->z - hw, m->x + hw, m->y + m->height, m->z + hw};
    bool hit = body_sweep(w, body, m->vy * dt, &m->y);
    m->on_ground = hit && m->vy < 0.0f;
    if (hit) m->vy = 0.0f;

    /* Horizontal X with 1-block auto-jump */
    float nx = m->x + m->vx * dt;
    if (mob_aabb_collides(w, nx, m->y, m->z, hw, m->height)) {
        if (m->on_ground && !mob_aabb_collides(w, nx, m->y + 1.05f, m->z, hw, m->height)) {
            m->vy = 7.6f;
            m->on_ground = false;
        } else {
            m->vx = 0.0f;
        }
    } else {
        m->x = nx;
    }

    /* Horizontal Z with 1-block auto-jump */
    float nz = m->z + m->vz * dt;
    if (mob_aabb_collides(w, m->x, m->y, nz, hw, m->height)) {
        if (m->on_ground && !mob_aabb_collides(w, m->x, m->y + 1.05f, nz, hw, m->height)) {
            m->vy = 7.6f;
            m->on_ground = false;
        } else {
            m->vz = 0.0f;
        }
    } else {
        m->z = nz;
    }

    /* Ground friction */
    if (m->on_ground) {
        float drag = powf(0.78f, dt * 60.0f);
        m->vx *= drag;
        m->vz *= drag;
    }
}

static void mob_tick_sunlight_burn(GameState *gs, Mob *m, int mob_idx, float dt) {
    if (m->type != MOB_ZOMBIE && m->type != MOB_SKELETON) return;
    World *w = gs->world;
    bool day = (w->time_of_day < 0.48f || w->time_of_day > 0.96f);
    if (!day || m->in_water) return;

    uint8_t sky = light_get_sky(world_get_light(w, cz_floori(m->x), cz_floori(m->y + m->height * 0.5f), cz_floori(m->z)));
    if (sky >= 12) {
        m->burn_timer += dt;
        if (m->burn_timer >= 1.0f) {
            m->burn_timer -= 1.0f;
            particles_spawn_burst(gs->particles, m->x, m->y + m->height * 0.6f, m->z, 255, 140, 25, 4);
            combat_damage_mob(gs, mob_idx, 2.0f, 0.0f, 0.0f, 0.0f);
        }
    }
}

static void mob_wander_ai(GameState *gs, Mob *m, float speed, float dt) {
    if (m->ai_state != MOB_AI_IDLE && m->ai_state != MOB_AI_WANDER) {
        m->ai_state = MOB_AI_IDLE;
        m->ai_timer = 0.6f;
        m->target_yaw = m->yaw;
        m->vx = m->vz = 0.0f;
    }
    m->ai_timer -= dt;
    if (m->ai_state == MOB_AI_IDLE) {
        if (m->ai_timer <= 0.0f) {
            m->ai_state = MOB_AI_WANDER;
            m->target_yaw = ai_rand_f01(m, gs) * (float)(2.0 * M_PI) - (float)M_PI;
            m->ai_timer = 2.0f + ai_rand_f01(m, gs) * 3.0f;
        }
    } else {
        if (mob_ahead_is_hazard(gs->world, m->x, m->y, m->z, m->target_yaw)) {
            m->target_yaw = wrap_angle(m->target_yaw + (float)M_PI * 0.75f);
        }
        m->vx = mob_fwd_x(m->target_yaw) * speed;
        m->vz = mob_fwd_z(m->target_yaw) * speed;
        if (m->ai_timer <= 0.0f) {
            m->ai_state = MOB_AI_IDLE;
            m->ai_timer = 1.5f + ai_rand_f01(m, gs) * 2.5f;
        }
    }
    m->yaw = lerp_angle(m->yaw, m->target_yaw, dt * 6.0f);
    m->pitch = cz_lerpf(m->pitch, 0.0f, dt * 6.0f);
}

/* A volley commits to a bearing during its windup. Sidestepping beats tracking. */
static void fire_shards(GameState *gs, Mob *m, Vec3 origin, float range, int wings) {
    const float speed = 21.0f;
    float t = range / speed;
    float rise = gs->player.y + 1.0f - origin.y + 9.0f * t * t;
    for (int i = -wings; i <= wings; ++i) {
        float yaw = m->target_yaw + i * 0.18f;
        Vec3 aim = {mob_fwd_x(yaw) * range, rise, mob_fwd_z(yaw) * range};
        combat_fire_arrow(gs, false, origin, aim, speed, gs->difficulty == DIFF_HARD ? 4.0f : 3.0f);
    }
}

static void orrery_tick(GameState *gs, Mob *m, float dt) {
    Player *p = &gs->player;
    bool fractured = m->health <= m->max_health * 0.5f;
    m->anim_phase += dt * (fractured ? 3.5f : 2.0f);
    float dx = p->x - m->x, dz = p->z - m->z;
    float range = sqrtf(dx * dx + dz * dz);
    Vec3 core = {m->x, m->y + 1.5f, m->z};
    Vec3 target = {p->x, p->y + 1.0f, p->z};
    bool engaged = !p->dead && range < 75.0f && fabsf(target.y - core.y) < 18.0f;
    bool attacks = engaged && gs->mode == GAMEMODE_SURVIVAL && gs->difficulty != DIFF_PEACEFUL;
    if (!attacks) m->ai_state = MOB_AI_IDLE;
    if (!engaged) return;

    m->ai_timer -= dt;
    if (m->ai_state == MOB_AI_RECOVER && m->ai_timer > 0) return;
    if (m->ai_state == MOB_AI_PULSE || m->ai_state == MOB_AI_VOLLEY) {
        if (m->ai_timer > 0) return;
        bool clear = mob_has_line_of_sight(gs->world, core, target);
        if (m->ai_state == MOB_AI_PULSE) {
            particles_spawn_burst(gs->particles, m->x, m->y, m->z, 255, 154, 55, 18);
            audio_play(SFX_EXPLODE, gs->settings.sfx_volume * 0.65f);
            if (clear && range <= ORRERY_PULSE_RADIUS && fabsf(target.y - core.y) < 3.0f) {
                float scale = 5.0f / fmaxf(0.1f, range);
                player_damage(gs, gs->difficulty == DIFF_HARD ? 6.0f : 4.0f,
                              dx * scale, 3.0f, dz * scale);
            }
        } else if (clear) {
            fire_shards(gs, m, core, range, fractured ? 2 : 1);
        }
        m->ai_state = MOB_AI_RECOVER;
        m->ai_timer = fractured ? 0.9f : 1.25f;
        m->attack_cooldown = fractured ? 1.7f : 2.5f;
        return;
    }

    m->yaw = mob_yaw_from_dir(dx, dz);
    m->ai_state = MOB_AI_CHASE;
    if (attacks && range <= 18.0f && m->attack_cooldown <= 0 &&
        mob_has_line_of_sight(gs->world, core, target)) {
        m->target_yaw = m->yaw;
        m->ai_state = range <= ORRERY_PULSE_RADIUS ? MOB_AI_PULSE : MOB_AI_VOLLEY;
        m->ai_timer = fractured ? 0.85f : 1.1f;
        audio_play(SFX_CREEPER_HISS, gs->settings.sfx_volume * 0.7f);
        return;
    }

    /* Hover over gaps, climb low obstacles, and stay on the main island. */
    float hw = m->width * 0.5f;
    float step = range > 2.8f ? dt * (fractured ? 4.4f : 3.3f) / range : 0;
    float nx = m->x + dx * step, nz = m->z + dz * step;
    float rx = nx - 8.5f, rz = nz - 8.5f;
    if (rx * rx + rz * rz > 29.0f * 29.0f) return;
    float goal = cz_clampf(p->y + 0.1f, 67.0f, 74.0f);
    if (mob_aabb_collides(gs->world, nx, m->y, nz, hw, m->height)) {
        goal = fminf(m->y + 1.0f, 76.0f);
    } else {
        m->x = nx;
        m->z = nz;
    }
    float ny = m->y + cz_clampf(goal - m->y, -dt * 4, dt * 4);
    if (ny != m->y && !mob_aabb_collides(gs->world, m->x, ny, m->z, hw, m->height))
        m->y = ny;
}

void mob_ai_tick(GameState *gs, Mob *m, int mob_idx, float dt) {
    if (m->hurt_timer > 0.0f) {
        m->hurt_timer -= dt;
        if (m->hurt_timer < 0.0f) m->hurt_timer = 0.0f;
    }
    if (m->attack_cooldown > 0.0f) {
        m->attack_cooldown -= dt;
        if (m->attack_cooldown < 0.0f) m->attack_cooldown = 0.0f;
    }

    if (m->type == MOB_SHARD_ORRERY) {
        orrery_tick(gs, m, dt);
        return;
    }
    mob_tick_sunlight_burn(gs, m, mob_idx, dt);
    if (!m->active) return;

    Player *p = &gs->player;
    float dx = p->x - m->x;
    float dy = (p->y + p->eye_height * 0.5f) - (m->y + m->height * 0.75f);
    float dz = p->z - m->z;
    float horiz_dist = sqrtf(dx * dx + dz * dz);
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    Vec3 eyes = {m->x, m->y + m->height * 0.75f, m->z};
    Vec3 torso = {p->x, p->y + p->eye_height * 0.5f, p->z};
    bool can_target_player = m->hostile && !p->dead && gs->mode == GAMEMODE_SURVIVAL &&
                             gs->difficulty != DIFF_PEACEFUL && dist <= 20.0f &&
                             mob_has_line_of_sight(gs->world, eyes, torso);

    /* Give knockback time to move the mob before steering takes over. */
    if (m->hurt_timer > 0.25f && !m->on_ground) {
        if (m->hostile && !can_target_player) {
            m->ai_state = MOB_AI_IDLE;
            m->fuse_timer = 0.0f;
        }
        mob_apply_physics(gs, m, mob_idx, dt);
        return;
    }

    if (!m->hostile) {
        /* Passive mobs: IDLE, WANDER, FLEE */
        if (m->ai_state == MOB_AI_FLEE) {
            m->ai_timer -= dt;
            float flee_yaw = mob_has_line_of_sight(gs->world, eyes, torso)
                                 ? mob_yaw_from_dir(-dx, -dz) : m->target_yaw;
            if (mob_ahead_is_hazard(gs->world, m->x, m->y, m->z, flee_yaw))
                flee_yaw = wrap_angle(flee_yaw + (float)M_PI * 0.5f);
            m->target_yaw = flee_yaw;
            m->yaw = lerp_angle(m->yaw, m->target_yaw, dt * 16.0f);
            m->vx = mob_fwd_x(flee_yaw) * 3.8f;
            m->vz = mob_fwd_z(flee_yaw) * 3.8f;
            if (m->ai_timer <= 0.0f) {
                m->ai_state = MOB_AI_WANDER;
                m->ai_timer = 2.0f;
            }
        } else {
            float speed = (m->type == MOB_CHICKEN) ? 1.5f : 1.8f;
            mob_wander_ai(gs, m, speed, dt);
        }
    } else if (m->type == MOB_CINDER_POD || m->type == MOB_SLAGBACK) {
        if (!can_target_player) {
            mob_wander_ai(gs, m, 1.2f, dt);
        } else {
            bool pod = m->type == MOB_CINDER_POD;
            float facing = mob_yaw_from_dir(dx, dz);
            if (m->ai_state != MOB_AI_VOLLEY) m->target_yaw = facing;
            m->yaw = lerp_angle(m->yaw, m->target_yaw, dt * 12);
            float speed = pod ? 1.9f : 3.2f;
            if (pod && (m->ai_state == MOB_AI_VOLLEY || dist < 13.0f)) {
                speed = 0;
                if (m->ai_state == MOB_AI_VOLLEY) {
                    m->ai_timer -= dt;
                    if (m->ai_timer <= 0) {
                        fire_shards(gs, m, eyes, horiz_dist, 0);
                        m->attack_cooldown = 2.2f;
                        m->ai_state = MOB_AI_IDLE;
                    }
                } else if (m->attack_cooldown <= 0) {
                    m->ai_state = MOB_AI_VOLLEY;
                    m->ai_timer = 0.55f;
                }
            } else if (!pod && dist <= 1.65f) {
                speed = 0;
                if (m->attack_cooldown <= 0) {
                    player_damage(gs, gs->difficulty == DIFF_HARD ? 4.0f : 3.0f,
                                  mob_fwd_x(facing) * 4, 2.8f, mob_fwd_z(facing) * 4);
                    m->attack_cooldown = 1.4f;
                }
            } else {
                m->ai_state = MOB_AI_CHASE;
                if (!pod && dist < 5.0f && m->attack_cooldown <= 0) speed = 5.8f;
            }
            if (m->on_ground && mob_ahead_is_hazard(gs->world, m->x, m->y, m->z, facing)) speed = 0;
            m->vx = mob_fwd_x(facing) * speed;
            m->vz = mob_fwd_z(facing) * speed;
        }
    } else if (m->type == MOB_CREEPER) {
        if (can_target_player && m->ai_state == MOB_AI_FUSE) {
            m->vx = 0.0f;
            m->vz = 0.0f;
            m->target_yaw = mob_yaw_from_dir(dx, dz);
            m->yaw = lerp_angle(m->yaw, m->target_yaw, dt * 10.0f);
            m->pitch = atan2f(-dy, horiz_dist > 0.01f ? horiz_dist : 0.01f);

            if (dist > 4.5f) {
                m->fuse_timer -= dt * 1.5f;
                if (m->fuse_timer <= 0.0f) {
                    m->fuse_timer = 0.0f;
                    m->ai_state = MOB_AI_CHASE;
                }
            } else {
                m->fuse_timer += dt;
                if (m->fuse_timer >= 1.5f) {
                    m->active = false;
                    m->health = 0.0f;
                    combat_explode(gs, m->x, m->y + 0.5f, m->z, 3.2f, 22.0f);
                    return;
                }
            }
        } else if (can_target_player && dist <= 16.0f) {
            m->ai_state = MOB_AI_CHASE;
            m->target_yaw = mob_yaw_from_dir(dx, dz);
            m->yaw = lerp_angle(m->yaw, m->target_yaw, dt * 8.0f);
            m->pitch = atan2f(-dy, horiz_dist > 0.01f ? horiz_dist : 0.01f);
            m->vx = mob_fwd_x(m->target_yaw) * 2.4f;
            m->vz = mob_fwd_z(m->target_yaw) * 2.4f;
            if (dist <= 3.0f) {
                m->ai_state = MOB_AI_FUSE;
                m->fuse_timer = 0.0f;
                audio_play(SFX_CREEPER_HISS, gs->settings.sfx_volume * 0.9f);
            }
        } else {
            m->fuse_timer = 0.0f;
            mob_wander_ai(gs, m, 1.6f, dt);
        }
    } else if (m->type == MOB_SKELETON) {
        if (can_target_player && dist <= 20.0f) {
            m->ai_state = (dist <= 15.0f) ? MOB_AI_ATTACK : MOB_AI_CHASE;
            m->target_yaw = mob_yaw_from_dir(dx, dz);
            m->yaw = lerp_angle(m->yaw, m->target_yaw, dt * 8.0f);
            m->pitch = atan2f(-dy, horiz_dist > 0.01f ? horiz_dist : 0.01f);

            float move_fwd = 0.0f;
            if (dist > 10.0f) move_fwd = 2.5f;
            else if (dist < 5.0f) move_fwd = -2.0f;

            float strafe = sinf(gs->total_time * 1.7f + (float)mob_idx) * 1.8f;
            float fwd_x = mob_fwd_x(m->target_yaw);
            float fwd_z = mob_fwd_z(m->target_yaw);
            float right_x = fwd_z;
            float right_z = -fwd_x;
            m->vx = fwd_x * move_fwd + right_x * strafe;
            m->vz = fwd_z * move_fwd + right_z * strafe;

            if (dist <= 15.0f && m->attack_cooldown <= 0.0f) {
                Vec3 origin = {m->x, m->y + 1.40f, m->z};
                Vec3 target = {p->x, p->y + 1.10f, p->z};
                if (mob_has_line_of_sight(gs->world, origin, target)) {
                    const float arrow_speed = 22.0f;
                    const float arrow_grav = 18.0f;
                    Vec3 aim = vec3_sub(target, origin);
                    float hdist = sqrtf(aim.x * aim.x + aim.z * aim.z);
                    float t = (hdist > 0.01f) ? (hdist / arrow_speed) : 0.0f;
                    float dy_comp = aim.y + 0.5f * arrow_grav * t * t;
                    t = sqrtf(hdist * hdist + dy_comp * dy_comp) / arrow_speed;
                    aim.y += 0.5f * arrow_grav * t * t;

                    float spread = (gs->difficulty == DIFF_HARD) ? 0.012f : 0.022f;
                    aim.x += (ai_rand_f01(m, gs) - 0.5f) * 2.0f * spread * hdist;
                    aim.z += sinf((m->x + gs->total_time) * 17.3f) * spread * hdist;

                    float dmg = (gs->difficulty == DIFF_HARD) ? 4.0f : 3.0f;
                    combat_fire_arrow(gs, false, origin, aim, arrow_speed, dmg);
                    m->attack_cooldown = 1.8f;
                }
            }
        } else {
            mob_wander_ai(gs, m, 1.6f, dt);
        }
    } else if (m->type == MOB_SPIDER) {
        bool day = (gs->world->time_of_day < 0.48f || gs->world->time_of_day > 0.96f);
        uint8_t sky = light_get_sky(world_get_light(gs->world, cz_floori(m->x), cz_floori(m->y + 0.5f), cz_floori(m->z)));
        bool provoked = (m->hurt_timer > 0.0f || m->ai_state == MOB_AI_CHASE || m->ai_state == MOB_AI_ATTACK);
        bool spider_hostile = (!day || sky < 12 || provoked);

        if (can_target_player && spider_hostile && dist <= 16.0f) {
            m->target_yaw = mob_yaw_from_dir(dx, dz);
            m->yaw = lerp_angle(m->yaw, m->target_yaw, dt * 10.0f);
            m->pitch = atan2f(-dy, horiz_dist > 0.01f ? horiz_dist : 0.01f);

            if (dist <= 4.5f && dist > 1.8f && m->on_ground && m->attack_cooldown <= 0.0f) {
                m->ai_state = MOB_AI_ATTACK;
                m->vx = mob_fwd_x(m->target_yaw) * 6.2f;
                m->vz = mob_fwd_z(m->target_yaw) * 6.2f;
                m->vy = 6.2f;
                m->on_ground = false;
                m->attack_cooldown = 0.15f;
            } else if (m->ai_state == MOB_AI_ATTACK && !m->on_ground) {
                /* Maintain the leap until landing or contact. */
            } else {
                m->ai_state = MOB_AI_CHASE;
                m->vx = mob_fwd_x(m->target_yaw) * 3.8f;
                m->vz = mob_fwd_z(m->target_yaw) * 3.8f;
            }

            if (dist <= 1.6f && m->attack_cooldown <= 0.0f) {
                float dmg = (gs->difficulty == DIFF_HARD) ? 3.0f : 2.0f;
                float kb_len = (horiz_dist > 0.01f) ? horiz_dist : 1.0f;
                player_damage(gs, dmg, (dx / kb_len) * 5.0f, 3.5f, (dz / kb_len) * 5.0f);
                m->ai_state = MOB_AI_CHASE;
                m->attack_cooldown = 1.0f;
            }
        } else {
            mob_wander_ai(gs, m, 2.2f, dt);
        }
    } else {
        /* MOB_ZOMBIE */
        if (can_target_player && dist <= 20.0f) {
            m->ai_state = MOB_AI_CHASE;
            m->target_yaw = mob_yaw_from_dir(dx, dz);
            m->yaw = lerp_angle(m->yaw, m->target_yaw, dt * 8.0f);
            m->pitch = atan2f(-dy, horiz_dist > 0.01f ? horiz_dist : 0.01f);
            m->vx = mob_fwd_x(m->target_yaw) * 2.6f;
            m->vz = mob_fwd_z(m->target_yaw) * 2.6f;

            if (dist <= 1.7f && m->attack_cooldown <= 0.0f) {
                float dmg = (gs->difficulty == DIFF_HARD) ? 4.5f : 3.0f;
                float kb_len = (horiz_dist > 0.01f) ? horiz_dist : 1.0f;
                player_damage(gs, dmg, (dx / kb_len) * 5.5f, 3.8f, (dz / kb_len) * 5.5f);
                m->attack_cooldown = 1.0f;
            }
        } else {
            mob_wander_ai(gs, m, 1.5f, dt);
        }
    }

    mob_apply_physics(gs, m, mob_idx, dt);
    if (!m->active) return;

    float hspeed = sqrtf(m->vx * m->vx + m->vz * m->vz);
    if (hspeed > 0.15f) {
        m->anim_phase += hspeed * dt * 2.4f;
    } else {
        m->anim_phase *= 0.85f;
    }
}
