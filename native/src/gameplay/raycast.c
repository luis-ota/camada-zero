#include "core/gameplay_api.h"
#include "mobs/collision.h"
#include <math.h>
#include <stdlib.h>

typedef enum { PICK_BLOCK, PICK_FLUID, SOLID_ONLY } RayMode;

static bool ray_aabb_intersect(Vec3 orig, Vec3 dir, AABB box, float max_dist, float *out_t, int *face);

static RaycastHit raycast_internal(const World *w, Vec3 origin, Vec3 dir, float max_dist, RayMode mode) {
    RaycastHit res = {0};
    if (!w || max_dist <= 0.0f) return res;

    float len = vec3_len(dir);
    if (len < 1e-6f) return res;
    float dx = dir.x / len;
    float dy = dir.y / len;
    float dz = dir.z / len;

    int32_t bx = cz_floori(origin.x);
    int32_t by = cz_floori(origin.y);
    int32_t bz = cz_floori(origin.z);

    int32_t step_x = (dx >= 0.0f) ? 1 : -1;
    int32_t step_y = (dy >= 0.0f) ? 1 : -1;
    int32_t step_z = (dz >= 0.0f) ? 1 : -1;

    float t_delta_x = (fabsf(dx) > 1e-6f) ? fabsf(1.0f / dx) : 1e30f;
    float t_delta_y = (fabsf(dy) > 1e-6f) ? fabsf(1.0f / dy) : 1e30f;
    float t_delta_z = (fabsf(dz) > 1e-6f) ? fabsf(1.0f / dz) : 1e30f;

    float t_max_x = (dx >= 0.0f) ? ((float)(bx + 1) - origin.x) * t_delta_x : (origin.x - (float)bx) * t_delta_x;
    float t_max_y = (dy >= 0.0f) ? ((float)(by + 1) - origin.y) * t_delta_y : (origin.y - (float)by) * t_delta_y;
    float t_max_z = (dz >= 0.0f) ? ((float)(bz + 1) - origin.z) * t_delta_z : (origin.z - (float)bz) * t_delta_z;

    int32_t nx = 0, ny = 0, nz = 0;
    float t = 0.0f;
    /* Resolve the streaming slot only when crossing a chunk boundary. */
    int lx = cz_mod_pos(bx, CHUNK_W), lz = cz_mod_pos(bz, CHUNK_D);
    int cx = cz_div_floor(bx, CHUNK_W), cz = cz_div_floor(bz, CHUNK_D);
    const Chunk *chunk = world_get_chunk_const(w, cx, cz);

    while (t <= max_dist) {
        if (chunk && (unsigned)by < CHUNK_H) {
            BlockId blk = (BlockId)chunk->blocks[chunk_idx(lx, by, lz)];
            if (blk != BLOCK_AIR && (mode == SOLID_ONLY ? blocks_motion(w, blk, bx, by, bz)
                                      : mode == PICK_FLUID || !block_is_fluid(blk))) {
                BlockRenderShape shape = block_get_def(blk)->shape;
                if (shape == RENDER_SHAPE_SLAB || shape == RENDER_SHAPE_BED ||
                    shape == RENDER_SHAPE_SNOW_LAYER || shape == RENDER_SHAPE_CACTUS) {
                    int face = -1;
                    if (!ray_aabb_intersect(origin, (Vec3){dx, dy, dz}, block_bounds(blk, bx, by, bz),
                                            max_dist, &t, &face)) goto advance;
                    nx = face == 0 ? -step_x : 0;
                    ny = face == 1 ? -step_y : 0;
                    nz = face == 2 ? -step_z : 0;
                }
                res.hit = true;
                res.bx = bx;
                res.by = by;
                res.bz = bz;
                res.nx = nx;
                res.ny = ny;
                res.nz = nz;
                res.dist = t;
                res.block = blk;
                return res;
            }
        }

advance:
        if (t_max_x < t_max_y && t_max_x < t_max_z) {
            t = t_max_x;
            t_max_x += t_delta_x;
            bx += step_x;
            lx += step_x;
            if ((unsigned)lx >= CHUNK_W) {
                lx -= step_x * CHUNK_W;
                cx += step_x;
                chunk = world_get_chunk_const(w, cx, cz);
            }
            nx = -step_x;
            ny = 0;
            nz = 0;
        } else if (t_max_y < t_max_z) {
            t = t_max_y;
            t_max_y += t_delta_y;
            by += step_y;
            nx = 0;
            ny = -step_y;
            nz = 0;
        } else {
            t = t_max_z;
            t_max_z += t_delta_z;
            bz += step_z;
            lz += step_z;
            if ((unsigned)lz >= CHUNK_D) {
                lz -= step_z * CHUNK_D;
                cz += step_z;
                chunk = world_get_chunk_const(w, cx, cz);
            }
            nx = 0;
            ny = 0;
            nz = -step_z;
        }
    }

    return res;
}

RaycastHit raycast_world(const World *w, Vec3 origin, Vec3 dir, float max_dist) {
    return raycast_internal(w, origin, dir, max_dist, PICK_BLOCK);
}

RaycastHit raycast_solid(const World *w, Vec3 origin, Vec3 dir, float reach) {
    return raycast_internal(w, origin, dir, reach, SOLID_ONLY);
}

static uint8_t player_facing_dir(float yaw) {
    /* 0=North(-Z), 1=East(+X), 2=South(+Z), 3=West(-X) */
    float deg = fmodf(yaw * (180.0f / (float)M_PI), 360.0f);
    if (deg < 0.0f) deg += 360.0f;
    if (deg >= 45.0f && deg < 135.0f) return 1;
    if (deg >= 135.0f && deg < 225.0f) return 2;
    if (deg >= 225.0f && deg < 315.0f) return 3;
    return 0;
}

static void drop_block_items(GameState *gs, int32_t bx, int32_t by, int32_t bz, BlockId blk, ItemId held_id) {
    const BlockDef *def = block_get_def(blk);
    const ItemDef *held_def = item_get_def(held_id);

    if (blk == BLOCK_WHEAT) {
        uint8_t stage = world_get_meta(gs->world, bx, by, bz) & 0x07;
        if (stage >= 7) {
            dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, (ItemStack){ITEM_WHEAT_ITEM, 1, 0});
            uint8_t seeds = (uint8_t)(1 + (rand() % 3));
            dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, (ItemStack){ITEM_WHEAT_SEEDS, seeds, 0});
        } else {
            dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, (ItemStack){ITEM_WHEAT_SEEDS, 1, 0});
        }
        return;
    }

    if (blk == BLOCK_CHEST || blk == BLOCK_FURNACE || blk == BLOCK_FURNACE_LIT) {
        BlockEntity *be = world_get_block_entity(gs->world, bx, by, bz);
        if (be) {
            if (be->type == BE_CHEST) {
                for (int i = 0; i < CHEST_SLOTS; i++) {
                    if (be->data.chest.slots[i].id != ITEM_NONE && be->data.chest.slots[i].count > 0) {
                        dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, be->data.chest.slots[i]);
                    }
                }
            } else if (be->type == BE_FURNACE) {
                if (be->data.furnace.input.id != ITEM_NONE)
                    dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, be->data.furnace.input);
                if (be->data.furnace.fuel.id != ITEM_NONE)
                    dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, be->data.furnace.fuel);
                if (be->data.furnace.output.id != ITEM_NONE)
                    dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, be->data.furnace.output);
            }
        }
    }

    bool tier_ok = (def->min_tier == TIER_HAND) ||
                   (held_def->tool_type == def->preferred_tool && held_def->tool_tier >= def->min_tier);

    if (tier_ok && def->drop_item != ITEM_NONE && def->drop_max > 0) {
        uint8_t cnt = def->drop_min;
        if (def->drop_max > def->drop_min) {
            cnt = (uint8_t)(def->drop_min + (rand() % (def->drop_max - def->drop_min + 1)));
        }
        if (cnt > 0) {
            dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, (ItemStack){def->drop_item, cnt, 0});
        }
    }
}

static bool is_torch_support(const World *w, int32_t x, int32_t y, int32_t z) {
    if (y < 0 || y >= CHUNK_H) return false;
    BlockId b = world_get_block(w, x, y, z);
    if (!block_is_solid(b)) return false;
    if (b == BLOCK_OAK_LEAVES || b == BLOCK_BIRCH_LEAVES || b == BLOCK_SPRUCE_LEAVES ||
        b == BLOCK_GLASS || b == BLOCK_ICE) {
        return false;
    }
    return true;
}

static bool has_any_torch_support(const World *w, int32_t x, int32_t y, int32_t z) {
    return is_torch_support(w, x, y - 1, z) ||
           is_torch_support(w, x - 1, y, z) ||
           is_torch_support(w, x + 1, y, z) ||
           is_torch_support(w, x, y, z - 1) ||
           is_torch_support(w, x, y, z + 1);
}

static bool has_solid_wall_neighbor(const World *w, int32_t x, int32_t y, int32_t z) {
    return block_is_solid(world_get_block(w, x - 1, y, z)) ||
           block_is_solid(world_get_block(w, x + 1, y, z)) ||
           block_is_solid(world_get_block(w, x, y, z - 1)) ||
           block_is_solid(world_get_block(w, x, y, z + 1));
}

static bool can_place_block_at(World *w, BlockId place_blk, int32_t px, int32_t py, int32_t pz, int32_t hit_ny) {
    if (py < 0 || py >= CHUNK_H) return false;
    if (!world_get_chunk(w, cz_div_floor(px, CHUNK_W), cz_div_floor(pz, CHUNK_D))) return false;
    BlockId existing = world_get_block(w, px, py, pz);
    if (existing != BLOCK_AIR && !block_get_def(existing)->replaceable) return false;

    BlockId below = (py > 0) ? world_get_block(w, px, py - 1, pz) : BLOCK_AIR;
    switch (place_blk) {
        case BLOCK_TORCH:
            if (hit_ny == -1 || block_is_fluid(existing)) return false;
            return has_any_torch_support(w, px, py, pz);

        case BLOCK_LADDER:
            if (block_is_fluid(existing)) return false;
            return has_solid_wall_neighbor(w, px, py, pz);

        case BLOCK_FLOWER_RED:
        case BLOCK_FLOWER_YELLOW:
        case BLOCK_TALL_GRASS:
            return (below == BLOCK_GRASS || below == BLOCK_DIRT);

        case BLOCK_WHEAT:
            return (below == BLOCK_FARMLAND);

        case BLOCK_SUGAR_CANE:
            if (below == BLOCK_SUGAR_CANE) return true;
            if (below != BLOCK_SAND && below != BLOCK_DIRT && below != BLOCK_GRASS) return false;
            return (world_get_block(w, px - 1, py - 1, pz) == BLOCK_WATER ||
                    world_get_block(w, px + 1, py - 1, pz) == BLOCK_WATER ||
                    world_get_block(w, px, py - 1, pz - 1) == BLOCK_WATER ||
                    world_get_block(w, px, py - 1, pz + 1) == BLOCK_WATER);

        case BLOCK_CACTUS:
            if (below != BLOCK_SAND && below != BLOCK_CACTUS) return false;
            return !has_solid_wall_neighbor(w, px, py, pz);

        case BLOCK_BED:
        case BLOCK_DOOR: {
            if (py <= 0 || !block_is_solid(below) || below == BLOCK_DOOR || below == BLOCK_CACTUS ||
                block_bounds(below, px, py - 1, pz).max_y < py || block_is_fluid(existing)) return false;
            if (place_blk == BLOCK_BED) return true;
            if (py + 1 >= CHUNK_H) return false;
            BlockId above = world_get_block(w, px, py + 1, pz);
            return above == BLOCK_AIR || (block_get_def(above)->replaceable && !block_is_fluid(above));
        }

        default:
            return true;
    }
}

static void check_break_unsupported_neighbors(GameState *gs, int32_t bx, int32_t by, int32_t bz) {
    static const int32_t offsets[5][3] = {
        {0, 1, 0}, {-1, 0, 0}, {1, 0, 0}, {0, 0, -1}, {0, 0, 1}
    };
    World *w = gs->world;
    for (int i = 0; i < 5; i++) {
        int32_t nx = bx + offsets[i][0];
        int32_t ny = by + offsets[i][1];
        int32_t nz = bz + offsets[i][2];
        if (ny < 0 || ny >= CHUNK_H) continue;

        BlockId nb = world_get_block(w, nx, ny, nz);
        bool lost_support = false;
        if (nb == BLOCK_TORCH) {
            lost_support = !has_any_torch_support(w, nx, ny, nz);
        } else if (nb == BLOCK_LADDER) {
            lost_support = !has_solid_wall_neighbor(w, nx, ny, nz);
        } else if (i == 0 && (nb == BLOCK_FLOWER_RED || nb == BLOCK_FLOWER_YELLOW ||
                              nb == BLOCK_TALL_GRASS || nb == BLOCK_WHEAT ||
                              nb == BLOCK_SUGAR_CANE || nb == BLOCK_CACTUS ||
                              nb == BLOCK_BED || nb == BLOCK_DOOR)) {
            lost_support = true;
        }

        if (lost_support) {
            if (gs->mode == GAMEMODE_SURVIVAL) {
                drop_block_items(gs, nx, ny, nz, nb, ITEM_NONE);
            }
            remove_destroyed_block(gs, nx, ny, nz, nb);
        }
    }
}

static void break_block_at(GameState *gs, int32_t bx, int32_t by, int32_t bz, BlockId blk, ItemId held_id) {
    particles_spawn_block_break(gs->particles, (float)bx + 0.5f, (float)by + 0.5f, (float)bz + 0.5f, blk, 12);
    audio_play(SFX_BREAK, gs->settings.sfx_volume);

    if (gs->mode == GAMEMODE_SURVIVAL) {
        drop_block_items(gs, bx, by, bz, blk, held_id);
        inventory_damage_held_tool(&gs->player.inv);
        gs->player.exhaustion += 0.025f;
    }
    remove_destroyed_block(gs, bx, by, bz, blk);
}

void remove_destroyed_block(GameState *gs, int32_t bx, int32_t by, int32_t bz, BlockId blk) {
    if (blk == BLOCK_CHEST || blk == BLOCK_FURNACE || blk == BLOCK_FURNACE_LIT)
        world_remove_block_entity(gs->world, bx, by, bz);
    int32_t other_y = -1;
    /* Handle two-block-tall doors */
    if (blk == BLOCK_DOOR) {
        uint8_t meta = world_get_meta(gs->world, bx, by, bz);
        int32_t partner = (meta & 0x08) ? (by - 1) : (by + 1);
        if (partner >= 0 && partner < CHUNK_H && world_get_block(gs->world, bx, partner, bz) == BLOCK_DOOR &&
            ((world_get_meta(gs->world, bx, partner, bz) ^ meta) & 0x08)) {
            other_y = partner;
            world_set_block(gs->world, bx, other_y, bz, BLOCK_AIR, 0);
            lighting_update_at(gs->world, bx, other_y, bz);
            fluids_schedule_around(gs->world, bx, other_y, bz);
        }
    }

    world_set_block(gs->world, bx, by, bz, BLOCK_AIR, 0);
    lighting_update_at(gs->world, bx, by, bz);
    fluids_schedule_around(gs->world, bx, by, bz);
    if (block_is_solid(blk) || blk == BLOCK_SUGAR_CANE)
        check_break_unsupported_neighbors(gs, bx, by, bz);
    if (other_y >= 0) check_break_unsupported_neighbors(gs, bx, other_y, bz);
}

static bool ray_aabb_intersect(Vec3 orig, Vec3 dir, AABB box, float max_dist, float *out_t, int *face) {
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
            if (t1 > tmin) {
                tmin = t1;
                if (face) *face = i;
            }
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }
    *out_t = tmin;
    return true;
}

int melee_target(const GameState *gs, Vec3 origin, Vec3 dir) {
    const float max_dist = 4.2f;
    int best_idx = -1;
    RaycastHit wall = raycast_solid(gs->world, origin, dir, max_dist);
    float best_t = wall.hit ? wall.dist : max_dist + 1.0f;

    for (int i = 0; i < MAX_MOBS; i++) {
        const Mob *m = &gs->mobs[i];
        if (!m->active) continue;

        float hw = (m->width > 0.0f ? m->width * 0.5f : 0.35f) + 0.30f;
        float mh = (m->height > 0.0f ? m->height : 1.0f);
        AABB box = {
            m->x - hw, m->y - 0.15f, m->z - hw,
            m->x + hw, m->y + mh + 0.25f, m->z + hw
        };
        float t = 0.0f;
        if (ray_aabb_intersect(origin, dir, box, max_dist, &t, NULL) && t < best_t) {
            /* Aim assistance must not reach around corners. */
            Vec3 center = {m->x, m->y + mh * 0.5f, m->z};
            Vec3 delta = vec3_sub(center, origin);
            if (raycast_solid(gs->world, origin, delta, vec3_len(delta)).hit) continue;
            best_t = t;
            best_idx = i;
        }
    }
    return best_idx;
}

static bool mob_occupies(const GameState *gs, AABB box) {
    for (int i = 0; i < MAX_MOBS; ++i) {
        const Mob *m = &gs->mobs[i];
        if (!m->active) continue;
        float r = m->width * 0.5f;
        AABB body = {m->x - r, m->y, m->z - r, m->x + r, m->y + m->height, m->z + r};
        if (aabb_intersects(body, box)) return true;
    }
    return false;
}

void gameplay_update_interaction(GameState *gs, float dt) {
    if (!gs || !gs->world) return;
    Player *p = &gs->player;
    if (p->dead) return;

    const InputState *in = &gs->input;
    Vec3 origin = {p->x, p->y + p->eye_height, p->z};
    float cp = cosf(p->pitch);
    Vec3 look = {sinf(p->yaw) * cp, sinf(p->pitch), -cosf(p->yaw) * cp};

    BlockId previous_block = p->target.block;
    p->target = raycast_world(gs->world, origin, look, 5.0f);

    ItemStack *held = inventory_get_held(&p->inv);
    ItemId held_id = held ? held->id : ITEM_NONE;
    const ItemDef *held_def = item_get_def(held_id);

    /* Use takes priority over charging, eating, equipping and placing.
     * Sneak deliberately bypasses interaction for adjacent placement. */
    if ((in->pressed[ACT_L1] || in->down[ACT_L1]) && !p->sneaking && !in->down[ACT_L2] && p->target.hit) {
        int x = p->target.bx, y = p->target.by, z = p->target.bz;
        BlockId id = p->target.block;
        if (id == BLOCK_DOOR || id == BLOCK_BED || id == BLOCK_CHEST || id == BLOCK_CRAFTING_TABLE ||
            id == BLOCK_FURNACE || id == BLOCK_FURNACE_LIT || id == BLOCK_TNT) {
            p->bow_charge = p->eat_timer = p->break_progress = 0.0f;
            p->breaking = false;
            if (!in->pressed[ACT_L1]) return;
            if (id == BLOCK_DOOR) {
                uint8_t meta = world_get_meta(gs->world, x, y, z);
                if (meta & 4) {
                    int base = y - ((meta & 8) != 0);
                    if (mob_occupies(gs, (AABB){x, base, z, x + 1, base + 2, z + 1})) return;
                }
            }
            if (dynamics_try_interact_block(gs, x, y, z)) {
                p->swing_timer = 0.2f;
                return;
            }
        }
    }

    /* Break / Melee Attack (R1 or R2) */
    bool attack_pressed = in->pressed[ACT_R1] || in->pressed[ACT_R2];
    bool attack_held = in->down[ACT_R1] || in->down[ACT_R2];

    if (attack_pressed || attack_held) {
        if (attack_pressed) p->swing_timer = 0.25f;
        if (melee_target(gs, origin, look) >= 0) {
            if (p->attack_cooldown <= 0.0f) combat_player_melee_attack(gs);
            p->breaking = false;
            p->break_progress = 0.0f;
            p->bow_charge = p->eat_timer = 0.0f;
            return;
        }
    }

    if ((attack_pressed || attack_held) && p->target.hit) {
        int32_t bx = p->target.bx, by = p->target.by, bz = p->target.bz;
        if (gs->mode == GAMEMODE_CREATIVE) {
            if (attack_pressed || p->place_cooldown <= 0.0f) {
                break_block_at(gs, bx, by, bz, p->target.block, held_id);
                p->place_cooldown = 0.18f;
            }
            p->breaking = false;
            p->break_progress = 0.0f;
        } else {
            float needed = block_calc_break_time(p->target.block, held_id);
            if (!p->breaking || p->break_x != bx || p->break_y != by || p->break_z != bz ||
                previous_block != p->target.block || p->break_time_needed != needed) {
                p->breaking = true;
                p->break_x = bx;
                p->break_y = by;
                p->break_z = bz;
                p->break_progress = 0.0f;
                p->break_time_needed = needed;
            }
            if (p->break_time_needed < 0.0f) {
                /* Unbreakable (e.g. Bedrock) */
                p->breaking = false;
                p->break_progress = 0.0f;
            } else {
                float speed_time = p->break_time_needed > 0.05f ? p->break_time_needed : 0.05f;
                p->break_progress += dt / speed_time;
                p->swing_timer = 0.2f;
                if (p->break_progress >= 1.0f) {
                    break_block_at(gs, bx, by, bz, p->target.block, held_id);
                    p->breaking = false;
                    p->break_progress = 0.0f;
                }
            }
        }
        p->bow_charge = p->eat_timer = 0.0f;
        return;
    } else {
        p->breaking = false;
        p->break_progress = 0.0f;
    }

    /* Bow aiming & firing */
    if (held_id == ITEM_BOW) {
        p->eat_timer = 0.0f;
        bool has_arrow = (gs->mode == GAMEMODE_CREATIVE) || (inventory_count_item(&p->inv, ITEM_ARROW) > 0);
        if (in->down[ACT_L1] && has_arrow) {
            p->bow_charge = cz_clampf(p->bow_charge + dt, 0.0f, 1.0f);
        } else if (in->released[ACT_L1] && p->bow_charge > 0.15f && has_arrow) {
            float power = p->bow_charge;
            p->bow_charge = 0.0f;
            int slot = 0;
            while (slot < MAX_PROJECTILES && gs->projectiles[slot].active) ++slot;
            if (slot == MAX_PROJECTILES) return;
            combat_fire_arrow(gs, true, origin, look, 18.0f + 18.0f * power, 4.0f + 6.0f * power);
            if (gs->mode == GAMEMODE_SURVIVAL) {
                inventory_remove_item(&p->inv, ITEM_ARROW, 1);
                inventory_damage_held_tool(&p->inv);
            }
        } else if (!in->down[ACT_L1]) {
            p->bow_charge = 0.0f;
        }
        return;
    }
    p->bow_charge = 0.0f;

    /* Eating food */
    if (held_def->food_hunger > 0 && gs->mode == GAMEMODE_SURVIVAL && p->hunger < 20.0f && in->down[ACT_L1]) {
        p->eat_timer += dt;
        if (p->eat_timer >= 1.2f) {
            p->hunger = cz_clampf(p->hunger + (float)held_def->food_hunger, 0.0f, 20.0f);
            p->saturation = cz_clampf(p->saturation + held_def->food_saturation, 0.0f, p->hunger);
            held->count--;
            if (held->count == 0) held->id = ITEM_NONE;
            audio_play(SFX_EAT, gs->settings.sfx_volume);
            p->eat_timer = 0.0f;
        }
        return;
    }
    p->eat_timer = 0.0f;

    /* Use / Interact / Place (L1) */
    if (in->pressed[ACT_L1]) {
        /* 2. Equip armor on Use */
        if (held_def->armor_slot != ARMOR_NONE && held && held->count > 0) {
            int idx = (int)held_def->armor_slot - 1;
            ItemStack tmp = p->inv.armor[idx];
            p->inv.armor[idx] = *held;
            *held = tmp;
            audio_play(SFX_UI_CONFIRM, gs->settings.sfx_volume);
            return;
        }

        /* 3. Buckets */
        if (held_id == ITEM_BUCKET_EMPTY) {
            RaycastHit fhit = raycast_internal(gs->world, origin, look, 5.0f, PICK_FLUID);
            if (fhit.hit && (fhit.block == BLOCK_WATER || fhit.block == BLOCK_LAVA)) {
                if (world_get_meta(gs->world, fhit.bx, fhit.by, fhit.bz) != 0) return;
                ItemId filled = (fhit.block == BLOCK_WATER) ? ITEM_BUCKET_WATER : ITEM_BUCKET_LAVA;
                if (gs->mode == GAMEMODE_SURVIVAL) {
                    if (held->count > 1) {
                        int slot = 0;
                        while (slot < INV_TOTAL_SLOTS && p->inv.slots[slot].count) ++slot;
                        if (slot == INV_TOTAL_SLOTS) return;
                        p->inv.slots[slot] = (ItemStack){filled, 1, 0};
                        held->count--;
                    } else {
                        held->id = filled;
                    }
                }
                world_set_block(gs->world, fhit.bx, fhit.by, fhit.bz, BLOCK_AIR, 0);
                lighting_update_at(gs->world, fhit.bx, fhit.by, fhit.bz);
                fluids_schedule_around(gs->world, fhit.bx, fhit.by, fhit.bz);
                audio_play(SFX_SPLASH, gs->settings.sfx_volume);
                return;
            }
        } else if ((held_id == ITEM_BUCKET_WATER || held_id == ITEM_BUCKET_LAVA) && p->target.hit) {
            const BlockDef *tdef = block_get_def(p->target.block);
            int32_t px = tdef->replaceable ? p->target.bx : (p->target.bx + p->target.nx);
            int32_t py = tdef->replaceable ? p->target.by : (p->target.by + p->target.ny);
            int32_t pz = tdef->replaceable ? p->target.bz : (p->target.bz + p->target.nz);
            BlockId fluid = (held_id == ITEM_BUCKET_WATER) ? BLOCK_WATER : BLOCK_LAVA;
            if (can_place_block_at(gs->world, fluid, px, py, pz, p->target.ny) &&
                !block_is_fluid(world_get_block(gs->world, px, py, pz))) {
                world_set_block(gs->world, px, py, pz, fluid, 0);
                lighting_update_at(gs->world, px, py, pz);
                fluids_schedule_around(gs->world, px, py, pz);
                if (gs->mode == GAMEMODE_SURVIVAL) {
                    held->id = ITEM_BUCKET_EMPTY;
                }
                audio_play(SFX_SPLASH, gs->settings.sfx_volume);
                return;
            }
        }

        /* 4. Hoe tilling, Wheat seeds, Bone meal */
        if (p->target.hit) {
            int32_t bx = p->target.bx, by = p->target.by, bz = p->target.bz;
            if (held_def->tool_type == TOOL_HOE &&
                (p->target.block == BLOCK_GRASS || p->target.block == BLOCK_DIRT) &&
                by + 1 < CHUNK_H && world_get_block(gs->world, bx, by + 1, bz) == BLOCK_AIR) {
                world_set_block(gs->world, bx, by, bz, BLOCK_FARMLAND, 0);
                if (gs->mode == GAMEMODE_SURVIVAL) inventory_damage_held_tool(&p->inv);
                audio_play(SFX_PLACE, gs->settings.sfx_volume);
                p->swing_timer = 0.2f;
                return;
            }
            if (held_id == ITEM_WHEAT_SEEDS && p->target.block == BLOCK_FARMLAND &&
                by + 1 < CHUNK_H && world_get_block(gs->world, bx, by + 1, bz) == BLOCK_AIR) {
                world_set_block(gs->world, bx, by + 1, bz, BLOCK_WHEAT, 0);
                if (gs->mode == GAMEMODE_SURVIVAL) {
                    held->count--;
                    if (held->count == 0) held->id = ITEM_NONE;
                }
                audio_play(SFX_PLACE, gs->settings.sfx_volume);
                p->swing_timer = 0.2f;
                return;
            }
            if (held_id == ITEM_BONE && p->target.block == BLOCK_WHEAT) {
                uint8_t stage = world_get_meta(gs->world, bx, by, bz) & 0x07;
                if (stage < 7) {
                    stage = (uint8_t)cz_clampi((int)stage + 2 + (rand() % 3), 0, 7);
                    world_set_meta(gs->world, bx, by, bz, stage);
                    if (gs->mode == GAMEMODE_SURVIVAL) {
                        held->count--;
                        if (held->count == 0) held->id = ITEM_NONE;
                    }
                    particles_spawn_burst(gs->particles, bx + 0.5f, by + 0.5f, bz + 0.5f, 120, 220, 90, 8);
                    p->swing_timer = 0.2f;
                    return;
                }
            }
        }
    }

    /* 5. Block placement */
    /* Buckets and seeds have their own consumption and metadata rules. */
    if (held_id == ITEM_BUCKET_WATER || held_id == ITEM_BUCKET_LAVA || held_id == ITEM_WHEAT_SEEDS) return;
    if ((in->pressed[ACT_L1] || in->down[ACT_L1]) && p->place_cooldown <= 0.0f && p->target.hit &&
        held && held->count > 0 && held_def->places_block != BLOCK_AIR) {
        BlockId place_blk = held_def->places_block;
        const BlockDef *target_def = block_get_def(p->target.block);
        int32_t px = target_def->replaceable ? p->target.bx : (p->target.bx + p->target.nx);
        int32_t py = target_def->replaceable ? p->target.by : (p->target.by + p->target.ny);
        int32_t pz = target_def->replaceable ? p->target.bz : (p->target.bz + p->target.nz);
        int32_t hit_ny = target_def->replaceable ? 0 : p->target.ny;

        if (can_place_block_at(gs->world, place_blk, px, py, pz, hit_ny)) {
            AABB b_box = block_bounds(place_blk, px, py, pz);
            if (place_blk == BLOCK_DOOR) b_box.max_y += 1.0f;
            float height = p->sneaking || in->down[ACT_L2] ? 1.5f : 1.8f;
            AABB body = {p->x - 0.3f, p->y, p->z - 0.3f, p->x + 0.3f, p->y + height, p->z + 0.3f};
            if (!block_is_solid(place_blk) || (!aabb_intersects(body, b_box) && !mob_occupies(gs, b_box))) {
                uint8_t meta = player_facing_dir(p->yaw);
                if (place_blk == BLOCK_DOOR) {
                    world_set_block(gs->world, px, py, pz, BLOCK_DOOR, meta);
                    world_set_block(gs->world, px, py + 1, pz, BLOCK_DOOR, (uint8_t)(meta | 0x08));
                    lighting_update_at(gs->world, px, py + 1, pz);
                    fluids_schedule_around(gs->world, px, py + 1, pz);
                } else {
                    world_set_block(gs->world, px, py, pz, place_blk, meta);
                    if (place_blk == BLOCK_CHEST) {
                        world_create_block_entity(gs->world, BE_CHEST, px, py, pz);
                    } else if (place_blk == BLOCK_FURNACE) {
                        world_create_block_entity(gs->world, BE_FURNACE, px, py, pz);
                    }
                }

                lighting_update_at(gs->world, px, py, pz);
                fluids_schedule_around(gs->world, px, py, pz);
                audio_play(SFX_PLACE, gs->settings.sfx_volume);
                p->swing_timer = 0.2f;
                p->place_cooldown = 0.22f;

                if (gs->mode == GAMEMODE_SURVIVAL) {
                    held->count--;
                    if (held->count == 0) held->id = ITEM_NONE;
                }
            }
        }
    }
}
