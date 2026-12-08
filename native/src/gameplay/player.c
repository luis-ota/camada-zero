#include "core/gameplay_api.h"
#include "core/game.h"
#include <math.h>
#include <string.h>

#define PLAYER_HALF_W 0.3f
#define PLAYER_HEIGHT_STAND 1.8f
#define PLAYER_HEIGHT_SNEAK 1.5f
#define PLAYER_EYE_STAND 1.62f
#define PLAYER_EYE_SNEAK 1.27f

#define WALK_SPEED 4.317f
#define SPRINT_SPEED 5.612f
#define SNEAK_SPEED 1.3f
#define FLY_SPEED 10.9f
#define FLY_FAST_SPEED 18.0f
#define GRAVITY 28.0f
#define JUMP_VEL 8.8f

static AABB player_make_aabb(float x, float y, float z, float height) {
    return (AABB){
        x - PLAYER_HALF_W, y, z - PLAYER_HALF_W,
        x + PLAYER_HALF_W, y + height, z + PLAYER_HALF_W
    };
}

static bool block_get_collision_box(const World *w, int32_t bx, int32_t by, int32_t bz, AABB *out_box) {
    if (by < 0) {
        *out_box = (AABB){(float)bx, (float)by, (float)bz, (float)(bx + 1), (float)(by + 1), (float)(bz + 1)};
        return true;
    }
    if (by >= CHUNK_H) return false;

    BlockId id = world_get_block(w, bx, by, bz);
    if (!block_is_solid(id)) return false;

    /* Open doors allow passage */
    if (id == BLOCK_DOOR && (world_get_meta(w, bx, by, bz) & 0x04) != 0) {
        return false;
    }

    const BlockDef *def = block_get_def(id);
    float min_x = (float)bx, min_y = (float)by, min_z = (float)bz;
    float max_x = (float)(bx + 1), max_y = (float)(by + 1), max_z = (float)(bz + 1);

    if (def->shape == RENDER_SHAPE_SLAB || def->shape == RENDER_SHAPE_BED) {
        max_y = (float)by + 0.5f;
    } else if (def->shape == RENDER_SHAPE_SNOW_LAYER) {
        max_y = (float)by + 0.125f;
    } else if (def->shape == RENDER_SHAPE_CACTUS) {
        min_x += 0.0625f;
        max_x -= 0.0625f;
        min_z += 0.0625f;
        max_z -= 0.0625f;
    }

    *out_box = (AABB){min_x, min_y, min_z, max_x, max_y, max_z};
    return true;
}

static bool world_aabb_collides(const World *w, AABB box) {
    int32_t x0 = cz_floori(box.min_x);
    int32_t y0 = cz_floori(box.min_y);
    int32_t z0 = cz_floori(box.min_z);
    int32_t x1 = cz_floori(box.max_x - 0.0001f);
    int32_t y1 = cz_floori(box.max_y - 0.0001f);
    int32_t z1 = cz_floori(box.max_z - 0.0001f);

    for (int32_t by = y0; by <= y1; by++) {
        for (int32_t bz = z0; bz <= z1; bz++) {
            for (int32_t bx = x0; bx <= x1; bx++) {
                AABB blk;
                if (block_get_collision_box(w, bx, by, bz, &blk)) {
                    if (aabb_intersects(box, blk)) return true;
                }
            }
        }
    }
    return false;
}

static bool player_has_ground_support(const World *w, float x, float y, float z) {
    AABB probe = {
        x - PLAYER_HALF_W, y - 0.6f, z - PLAYER_HALF_W,
        x + PLAYER_HALF_W, y + 0.01f, z + PLAYER_HALF_W
    };
    return world_aabb_collides(w, probe);
}

static bool player_touching_block(const World *w, AABB box, BlockId target) {
    int32_t x0 = cz_floori(box.min_x);
    int32_t y0 = cz_floori(box.min_y);
    int32_t z0 = cz_floori(box.min_z);
    int32_t x1 = cz_floori(box.max_x - 0.0001f);
    int32_t y1 = cz_floori(box.max_y - 0.0001f);
    int32_t z1 = cz_floori(box.max_z - 0.0001f);

    for (int32_t by = y0; by <= y1; by++) {
        for (int32_t bz = z0; bz <= z1; bz++) {
            for (int32_t bx = x0; bx <= x1; bx++) {
                if (world_get_block(w, bx, by, bz) == target) return true;
            }
        }
    }
    return false;
}

void player_init(Player *p, float x, float y, float z, GameMode mode) {
    memset(p, 0, sizeof(*p));
    p->x = x;
    p->y = y;
    p->z = z;
    p->spawn_x = x;
    p->spawn_y = y;
    p->spawn_z = z;
    p->eye_height = PLAYER_EYE_STAND;
    p->health = 20.0f;
    p->max_health = 20.0f;
    p->hunger = 20.0f;
    p->saturation = 5.0f;
    p->air = 10.0f;
    inventory_init_starter(&p->inv, mode);
}

int player_get_armor_defense(const Player *p) {
    if (!p) return 0;
    int total = 0;
    for (int i = 0; i < ARMOR_SLOTS; i++) {
        ItemId id = p->inv.armor[i].id;
        if (id != ITEM_NONE) {
            total += item_get_def(id)->armor_defense;
        }
    }
    return cz_clampi(total, 0, 20);
}

void player_heal(Player *p, float amount) {
    if (!p || p->dead || amount <= 0.0f) return;
    p->health = cz_clampf(p->health + amount, 0.0f, p->max_health);
}

void player_add_xp(Player *p, int xp) {
    if (!p || xp <= 0) return;
    p->total_xp += xp;
    int needed = 7 + p->xp_level * 2;
    float gained = (float)xp / (float)needed;
    p->xp_progress += gained;
    while (p->xp_progress >= 1.0f) {
        p->xp_progress -= 1.0f;
        p->xp_level++;
        needed = 7 + p->xp_level * 2;
        if (p->xp_progress > 0.0f) {
            /* Scale remaining fraction to new level size */
            p->xp_progress *= (float)(needed - 2) / (float)needed;
        }
    }
}

void player_damage(GameState *gs, float amount, float kb_x, float kb_y, float kb_z) {
    if (!gs || !gs->world) return;
    Player *p = &gs->player;
    if (p->dead || gs->mode == GAMEMODE_CREATIVE || amount <= 0.0f) return;
    if (p->invuln_timer > 0.0f) return;

    int def = player_get_armor_defense(p);
    float reduced = amount * (1.0f - (float)def * 0.04f);
    if (reduced < 0.5f) reduced = 0.5f;

    /* Damage equipped armor pieces */
    if (def > 0) {
        for (int i = 0; i < ARMOR_SLOTS; i++) {
            ItemStack *armor = &p->inv.armor[i];
            if (armor->id != ITEM_NONE && armor->durability > 0) {
                armor->durability--;
                if (armor->durability == 0) {
                    memset(armor, 0, sizeof(*armor));
                }
            }
        }
    }

    p->health -= reduced;
    p->invuln_timer = 0.5f;
    p->hurt_flash = 0.35f;
    p->vx += kb_x;
    p->vy += kb_y;
    p->vz += kb_z;
    audio_play(SFX_HURT, gs->settings.sfx_volume);

    if (p->health <= 0.0f) {
        p->health = 0.0f;
        p->dead = true;
        p->breaking = false;
        /* Drop inventory and armor on death in Survival */
        float drop_y = (p->y > 1.0f ? p->y : 1.0f) + 0.5f;
        for (int i = 0; i < INV_TOTAL_SLOTS; i++) {
            if (p->inv.slots[i].id != ITEM_NONE && p->inv.slots[i].count > 0) {
                float ox = ((float)((i * 7) % 11) - 5.0f) * 0.08f;
                float oz = ((float)((i * 13) % 11) - 5.0f) * 0.08f;
                dropped_items_spawn(gs, p->x + ox, drop_y, p->z + oz, p->inv.slots[i]);
                memset(&p->inv.slots[i], 0, sizeof(ItemStack));
            }
        }
        for (int i = 0; i < ARMOR_SLOTS; i++) {
            if (p->inv.armor[i].id != ITEM_NONE && p->inv.armor[i].count > 0) {
                float ox = ((float)(i - 1)) * 0.12f;
                dropped_items_spawn(gs, p->x + ox, drop_y, p->z, p->inv.armor[i]);
                memset(&p->inv.armor[i], 0, sizeof(ItemStack));
            }
        }
        gs->ui.screen = SCREEN_GAMEOVER;
    }
}

void player_respawn(GameState *gs) {
    if (!gs) return;
    Player *p = &gs->player;
    p->dead = false;
    p->health = p->max_health;
    p->hunger = 20.0f;
    p->saturation = 5.0f;
    p->exhaustion = 0.0f;
    p->air = 10.0f;
    p->burn_timer = 0.0f;
    p->invuln_timer = 1.0f;
    p->hurt_flash = 0.0f;
    p->fall_distance = 0.0f;
    p->vx = 0.0f;
    p->vy = 0.0f;
    p->vz = 0.0f;
    p->x = p->spawn_x;
    p->y = p->spawn_y;
    p->z = p->spawn_z;
    p->eye_height = PLAYER_EYE_STAND;
    gs->ui.screen = SCREEN_PLAYING;
}

void player_update(GameState *gs, float dt) {
    if (!gs || !gs->world || dt <= 0.0f) return;
    Player *p = &gs->player;
    if (p->dead) return;

    if (dt > 0.05f) dt = 0.05f;
    const InputState *in = &gs->input;
    const World *w = gs->world;

    /* Timers */
    if (p->invuln_timer > 0.0f) p->invuln_timer = cz_clampf(p->invuln_timer - dt, 0.0f, 10.0f);
    if (p->hurt_flash > 0.0f) p->hurt_flash = cz_clampf(p->hurt_flash - dt, 0.0f, 1.0f);
    if (p->swing_timer > 0.0f) p->swing_timer = cz_clampf(p->swing_timer - dt, 0.0f, 1.0f);
    if (p->place_cooldown > 0.0f) p->place_cooldown = cz_clampf(p->place_cooldown - dt, 0.0f, 1.0f);
    if (p->attack_cooldown > 0.0f) p->attack_cooldown = cz_clampf(p->attack_cooldown - dt, 0.0f, 1.0f);
    if (p->fly_tap_timer > 0.0f) p->fly_tap_timer = cz_clampf(p->fly_tap_timer - dt, 0.0f, 1.0f);

    /* Camera look from right stick */
    float sens = (gs->settings.look_sensitivity > 0.01f ? gs->settings.look_sensitivity : 1.0f) * 2.4f;
    p->yaw += in->rx * sens * dt;
    float ry = gs->settings.invert_y ? -in->ry : in->ry;
    p->pitch = cz_clampf(p->pitch - ry * sens * dt, -1.5533f, 1.5533f);

    /* Creative double-tap A to toggle flight */
    if (gs->mode == GAMEMODE_CREATIVE) {
        if (in->pressed[ACT_A]) {
            if (p->fly_tap_timer > 0.0f) {
                p->flying = !p->flying;
                p->fly_tap_timer = 0.0f;
                p->vy = 0.0f;
                p->fall_distance = 0.0f;
            } else {
                p->fly_tap_timer = 0.30f;
            }
        }
    } else {
        p->flying = false;
    }

    /* Sneak & Sprint */
    if (in->pressed[ACT_L3]) {
        p->sneaking = !p->sneaking;
    }
    bool sneak_held = in->down[ACT_L2] || p->sneaking;
    float height = sneak_held ? PLAYER_HEIGHT_SNEAK : PLAYER_HEIGHT_STAND;
    float target_eye = sneak_held ? PLAYER_EYE_SNEAK : PLAYER_EYE_STAND;
    p->eye_height = cz_lerpf(p->eye_height, target_eye, cz_clampf(dt * 15.0f, 0.0f, 1.0f));

    /* Movement input */
    float fwd_in = -in->ly;
    float str_in = in->lx;
    float in_len = sqrtf(fwd_in * fwd_in + str_in * str_in);
    if (in_len > 1.0f) {
        fwd_in /= in_len;
        str_in /= in_len;
    }

    bool moving_fwd = fwd_in > 0.25f;
    bool can_sprint = !sneak_held && moving_fwd && !p->in_water && !p->in_lava &&
                      (gs->mode == GAMEMODE_CREATIVE || p->hunger > 6.0f);
    if (in->pressed[ACT_B]) {
        if (p->sprinting) {
            p->sprinting = false;
        } else if (can_sprint) {
            p->sprinting = true;
        }
    }
    if (!can_sprint) {
        p->sprinting = false;
    }

    /* Fluid & ladder checks */
    AABB body_box = player_make_aabb(p->x, p->y, p->z, height);
    bool was_in_water = p->in_water;
    p->in_water = player_touching_block(w, body_box, BLOCK_WATER);
    p->in_lava = player_touching_block(w, body_box, BLOCK_LAVA);
    bool on_ladder = player_touching_block(w, body_box, BLOCK_LADDER);

    if (!was_in_water && p->in_water && p->vy < -3.0f) {
        audio_play(SFX_SPLASH, gs->settings.sfx_volume);
    }

    BlockId eye_blk = world_get_block(w, cz_floori(p->x), cz_floori(p->y + p->eye_height), cz_floori(p->z));
    p->head_underwater = (eye_blk == BLOCK_WATER);

    /* Horizontal velocity */
    float sin_y = sinf(p->yaw);
    float cos_y = cosf(p->yaw);
    float dir_x = sin_y * fwd_in + cos_y * str_in;
    float dir_z = -cos_y * fwd_in + sin_y * str_in;

    float move_speed = WALK_SPEED;
    if (p->flying) {
        move_speed = p->sprinting ? FLY_FAST_SPEED : FLY_SPEED;
    } else if (sneak_held) {
        move_speed = SNEAK_SPEED;
    } else if (p->sprinting) {
        move_speed = SPRINT_SPEED;
    }

    float accel = (p->on_ground || p->flying) ? 18.0f : 6.0f;
    if (p->in_water || p->in_lava) accel = 7.0f;

    float target_vx = dir_x * move_speed;
    float target_vz = dir_z * move_speed;
    p->vx = cz_lerpf(p->vx, target_vx, cz_clampf(accel * dt, 0.0f, 1.0f));
    p->vz = cz_lerpf(p->vz, target_vz, cz_clampf(accel * dt, 0.0f, 1.0f));

    /* Vertical velocity */
    if (p->flying) {
        float fly_v = 0.0f;
        if (in->down[ACT_A]) fly_v += 8.5f;
        if (in->down[ACT_L2] || p->sneaking) fly_v -= 8.5f;
        p->vy = cz_lerpf(p->vy, fly_v, cz_clampf(12.0f * dt, 0.0f, 1.0f));
        p->fall_distance = 0.0f;
    } else if (on_ladder) {
        p->fall_distance = 0.0f;
        if (in->down[ACT_A] || fwd_in > 0.25f) {
            p->vy = 3.2f;
        } else if (sneak_held) {
            p->vy = 0.0f;
        } else {
            p->vy = cz_clampf(p->vy - GRAVITY * 0.5f * dt, -2.5f, 3.2f);
        }
    } else if (p->in_water || p->in_lava) {
        p->fall_distance = 0.0f;
        float drag = p->in_lava ? 0.5f : 0.8f;
        p->vx *= powf(drag, dt * 10.0f);
        p->vz *= powf(drag, dt * 10.0f);
        if (in->down[ACT_A]) {
            p->vy = cz_clampf(p->vy + 18.0f * dt, -4.0f, 3.8f);
        } else {
            p->vy = cz_clampf(p->vy - 5.0f * dt, -3.5f, 4.0f);
        }
    } else {
        p->vy -= GRAVITY * dt;
        if (p->vy < -50.0f) p->vy = -50.0f;
        if (p->on_ground && in->down[ACT_A]) {
            p->vy = JUMP_VEL;
            p->on_ground = false;
            if (gs->mode == GAMEMODE_SURVIVAL) {
                p->exhaustion += p->sprinting ? 0.2f : 0.05f;
            }
        }
    }

    /* Axis-separated collision */
    float dx = p->vx * dt;
    float dy = p->vy * dt;
    float dz = p->vz * dt;
    bool hit_wall = false;

    /* Sneak edge guard on X */
    if (sneak_held && p->on_ground && !p->flying) {
        if (fabsf(dx) > 0.0001f && !player_has_ground_support(w, p->x + dx, p->y, p->z)) {
            dx = 0.0f;
            p->vx = 0.0f;
        }
    }
    AABB test_x = player_make_aabb(p->x + dx, p->y, p->z, height);
    if (!world_aabb_collides(w, test_x)) {
        p->x += dx;
    } else if (p->on_ground && !sneak_held) {
        /* Try half-block step-up (slabs/snow/beds) */
        AABB step_x = player_make_aabb(p->x + dx, p->y + 0.55f, p->z, height);
        AABB head_chk = player_make_aabb(p->x, p->y + 0.55f, p->z, height);
        if (!world_aabb_collides(w, head_chk) && !world_aabb_collides(w, step_x)) {
            p->x += dx;
            p->y += 0.55f;
        } else {
            p->vx = 0.0f;
            hit_wall = true;
        }
    } else {
        p->vx = 0.0f;
        hit_wall = true;
    }

    /* Sneak edge guard on Z */
    if (sneak_held && p->on_ground && !p->flying) {
        if (fabsf(dz) > 0.0001f && !player_has_ground_support(w, p->x, p->y, p->z + dz)) {
            dz = 0.0f;
            p->vz = 0.0f;
        }
    }
    AABB test_z = player_make_aabb(p->x, p->y, p->z + dz, height);
    if (!world_aabb_collides(w, test_z)) {
        p->z += dz;
    } else if (p->on_ground && !sneak_held) {
        AABB step_z = player_make_aabb(p->x, p->y + 0.55f, p->z + dz, height);
        AABB head_chk = player_make_aabb(p->x, p->y + 0.55f, p->z, height);
        if (!world_aabb_collides(w, head_chk) && !world_aabb_collides(w, step_z)) {
            p->z += dz;
            p->y += 0.55f;
        } else {
            p->vz = 0.0f;
            hit_wall = true;
        }
    } else {
        p->vz = 0.0f;
        hit_wall = true;
    }

    if (hit_wall && (p->vx * p->vx + p->vz * p->vz) < 0.04f) {
        p->sprinting = false;
    }

    /* Y axis */
    bool was_on_ground = p->on_ground;
    AABB test_y = player_make_aabb(p->x, p->y + dy, p->z, height);
    if (!world_aabb_collides(w, test_y)) {
        p->y += dy;
        p->on_ground = false;
        if (!p->flying && !p->in_water && !p->in_lava && !on_ladder && dy < 0.0f) {
            p->fall_distance += -dy;
        }
    } else {
        if (dy < 0.0f) {
            /* Landed */
            p->on_ground = true;
            if (!was_on_ground && p->fall_distance > 3.0f && gs->mode == GAMEMODE_SURVIVAL) {
                float fall_dmg = floorf(p->fall_distance - 3.0f);
                if (fall_dmg > 0.0f) {
                    player_damage(gs, fall_dmg, 0.0f, 0.0f, 0.0f);
                }
            }
            p->fall_distance = 0.0f;
        }
        p->vy = 0.0f;
    }

    /* Step sound & exhaustion */
    float horiz_dist = sqrtf(dx * dx + dz * dz);
    if (p->on_ground && horiz_dist > 0.001f) {
        p->step_dist += horiz_dist;
        if (p->step_dist >= 2.2f) {
            p->step_dist = 0.0f;
            if (!sneak_held) {
                audio_play(SFX_STEP, gs->settings.sfx_volume * 0.6f);
            }
        }
        if (gs->mode == GAMEMODE_SURVIVAL) {
            p->exhaustion += horiz_dist * (p->sprinting ? 0.1f : 0.01f);
        }
    }

    /* Survival stats: hunger, regen, drowning, fire, cactus */
    if (gs->mode == GAMEMODE_SURVIVAL && !p->dead) {
        while (p->exhaustion >= 4.0f) {
            p->exhaustion -= 4.0f;
            if (p->saturation > 0.0f) {
                p->saturation = cz_clampf(p->saturation - 1.0f, 0.0f, 20.0f);
            } else {
                p->hunger = cz_clampf(p->hunger - 1.0f, 0.0f, 20.0f);
            }
        }

        if (p->hunger >= 18.0f && p->health < p->max_health) {
            p->regen_timer += dt;
            float interval = (p->saturation > 0.0f) ? 1.0f : 4.0f;
            if (p->regen_timer >= interval) {
                p->regen_timer = 0.0f;
                player_heal(p, 1.0f);
                p->exhaustion += 3.0f;
            }
        } else if (p->hunger <= 0.0f) {
            p->regen_timer += dt;
            if (p->regen_timer >= 4.0f) {
                p->regen_timer = 0.0f;
                float min_hp = (gs->difficulty == DIFF_HARD) ? 0.0f : 1.0f;
                if (p->health > min_hp) {
                    player_damage(gs, 1.0f, 0.0f, 0.0f, 0.0f);
                }
            }
        } else {
            p->regen_timer = 0.0f;
        }

        /* Drowning */
        if (p->head_underwater) {
            p->air -= dt;
            if (p->air <= 0.0f) {
                p->air = 0.0f;
                if (p->invuln_timer <= 0.0f) {
                    player_damage(gs, 2.0f, 0.0f, 0.0f, 0.0f);
                    p->invuln_timer = 1.0f;
                }
            }
        } else {
            p->air = cz_clampf(p->air + dt * 5.0f, 0.0f, 10.0f);
        }

        /* Lava, fire, and cactus */
        if (p->in_lava) {
            p->burn_timer = 4.0f;
            player_damage(gs, 4.0f, 0.0f, 0.0f, 0.0f);
        } else if (p->in_water) {
            p->burn_timer = 0.0f;
        } else if (p->burn_timer > 0.0f) {
            p->burn_timer = cz_clampf(p->burn_timer - dt, 0.0f, 10.0f);
            if (p->invuln_timer <= 0.0f) {
                player_damage(gs, 1.0f, 0.0f, 0.0f, 0.0f);
                p->invuln_timer = 1.0f;
            }
        }

        AABB cactus_probe = {
            p->x - PLAYER_HALF_W - 0.05f, p->y, p->z - PLAYER_HALF_W - 0.05f,
            p->x + PLAYER_HALF_W + 0.05f, p->y + height, p->z + PLAYER_HALF_W + 0.05f
        };
        if (player_touching_block(w, cactus_probe, BLOCK_CACTUS)) {
            player_damage(gs, 1.0f, 0.0f, 2.0f, 0.0f);
        }

        /* Void damage */
        if (p->y < -16.0f) {
            player_damage(gs, 4.0f, 0.0f, 0.0f, 0.0f);
        }
    }
}
