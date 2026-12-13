#include "core/gameplay_api.h"
#include "core/game.h"
#include <math.h>
#include <stdlib.h>

ItemId furnace_get_smelt_result(ItemId input) {
    switch ((int)input) {
        case BLOCK_IRON_ORE:     return ITEM_IRON_INGOT;
        case BLOCK_GOLD_ORE:     return ITEM_GOLD_INGOT;
        case BLOCK_COAL_ORE:     return ITEM_COAL;
        case BLOCK_DIAMOND_ORE:  return ITEM_DIAMOND;
        case BLOCK_SAND:         return (ItemId)BLOCK_GLASS;
        case BLOCK_COBBLESTONE:  return (ItemId)BLOCK_STONE;
        case BLOCK_OAK_LOG:
        case BLOCK_BIRCH_LOG:
        case BLOCK_SPRUCE_LOG:   return ITEM_COAL;
        case ITEM_CLAY_BALL:     return ITEM_BRICK_ITEM;
        case ITEM_RAW_PORK:      return ITEM_COOKED_PORK;
        case ITEM_RAW_BEEF:      return ITEM_COOKED_BEEF;
        case ITEM_RAW_CHICKEN:   return ITEM_COOKED_CHICKEN;
        default:                 return ITEM_NONE;
    }
}

static void tick_furnaces(GameState *gs) {
    World *w = gs->world;
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        BlockEntity *be = &w->block_entities[i];
        if (!be->active || be->type != BE_FURNACE) continue;
        BlockId cur = world_get_block(w, be->x, be->y, be->z);
        if (cur != BLOCK_FURNACE && cur != BLOCK_FURNACE_LIT) continue;

        ItemStack *in = &be->data.furnace.input;
        ItemStack *fuel = &be->data.furnace.fuel;
        ItemStack *out = &be->data.furnace.output;

        ItemId result = (in->id != ITEM_NONE && in->count > 0) ? furnace_get_smelt_result(in->id) : ITEM_NONE;
        bool can_output = result != ITEM_NONE &&
                          (!out->count || (out->id == result && out->count < item_get_def(result)->max_stack));

        /* Ignite before cooking so the last smelt never consumes the next fuel. */
        if (!be->data.furnace.burn_ticks && can_output && fuel->count) {
            uint16_t ticks = item_get_def(fuel->id)->fuel_ticks;
            if (ticks && (fuel->id != ITEM_BUCKET_LAVA || fuel->count == 1)) {
                be->data.furnace.burn_ticks = be->data.furnace.burn_max = ticks;
                if (fuel->id == ITEM_BUCKET_LAVA)
                    *fuel = (ItemStack){ITEM_BUCKET_EMPTY, 1, 0};
                else if (--fuel->count == 0)
                    *fuel = (ItemStack){0};
            }
        }

        if (be->data.furnace.burn_ticks > 0) {
            be->data.furnace.burn_ticks--;
            if (can_output) {
                be->data.furnace.cook_max = 200;
                be->data.furnace.cook_ticks++;
                if (be->data.furnace.cook_ticks >= be->data.furnace.cook_max) {
                    be->data.furnace.cook_ticks = 0;
                    if (--in->count == 0) *in = (ItemStack){0};
                    *out = (ItemStack){result, (uint8_t)(out->count + 1), 0};
                }
            } else {
                be->data.furnace.cook_ticks = 0;
            }
        } else {
            be->data.furnace.cook_ticks = 0;
        }

        /* Sync lit/unlit furnace block state */
        bool should_lit = (be->data.furnace.burn_ticks > 0);
        if (should_lit && cur == BLOCK_FURNACE) {
            uint8_t meta = world_get_meta(w, be->x, be->y, be->z);
            world_set_block(w, be->x, be->y, be->z, BLOCK_FURNACE_LIT, meta);
            lighting_update_at(w, be->x, be->y, be->z);
        } else if (!should_lit && cur == BLOCK_FURNACE_LIT) {
            uint8_t meta = world_get_meta(w, be->x, be->y, be->z);
            world_set_block(w, be->x, be->y, be->z, BLOCK_FURNACE, meta);
            lighting_update_at(w, be->x, be->y, be->z);
        }
    }
}

static void tick_crops(GameState *gs) {
    World *w = gs->world;
    int32_t px = cz_floori(gs->player.x);
    int32_t py = cz_floori(gs->player.y);
    int32_t pz = cz_floori(gs->player.z);

    /* Sample columns, not isolated voxels. A plant in range gets a growth
       opportunity about every 45 seconds instead of every 13 minutes. */
    for (int s = 0; s < 12; s++) {
        int32_t x = px + (rand() % 33) - 16;
        int32_t z = pz + (rand() % 33) - 16;
        for (int y = cz_clampi(py - 8, 1, CHUNK_H); y <= py + 8 && y < CHUNK_H; y++) {
            if (world_get_block(w, x, y, z) != BLOCK_WHEAT ||
                world_get_block(w, x, y - 1, z) != BLOCK_FARMLAND) continue;
            uint8_t stage = world_get_meta(w, x, y, z) & 0x07;
            if (stage < 7) {
                world_set_meta(w, x, y, z, (uint8_t)(stage + 1));
            }
        }
    }
}

void dynamics_ignite_tnt(GameState *gs, int32_t x, int32_t y, int32_t z, float fuse_sec) {
    if (!gs || !gs->world) return;
    for (int i = 0; i < MAX_TNT_PRIMED; i++) {
        if (!gs->primed_tnt[i].active) {
            if (world_get_block(gs->world, x, y, z) == BLOCK_TNT) {
                world_set_block(gs->world, x, y, z, BLOCK_AIR, 0);
                lighting_update_at(gs->world, x, y, z);
            }
            PrimedTNT *t = &gs->primed_tnt[i];
            t->active = true;
            t->x = (float)x + 0.5f;
            t->y = (float)y + 0.05f;
            t->z = (float)z + 0.5f;
            t->vx = ((float)(rand() % 200) - 100.0f) * 0.01f;
            t->vy = 2.8f;
            t->vz = ((float)(rand() % 200) - 100.0f) * 0.01f;
            t->fuse = fuse_sec > 0.0f ? fuse_sec : 4.0f;
            audio_play(SFX_CREEPER_HISS, gs->settings.sfx_volume);
            break;
        }
    }
}

static int free_drop_slots(const GameState *gs) {
    int free_slots = 0;
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++)
        if (!gs->dropped_items[i].active) free_slots++;
    return free_slots;
}

static bool spill_container(GameState *gs, const BlockEntity *be) {
    if (!be) return true;
    ItemStack stacks[CHEST_SLOTS];
    int n = 0;
    if (be->type == BE_CHEST) {
        for (int i = 0; i < CHEST_SLOTS; i++)
            if (be->data.chest.slots[i].count) stacks[n++] = be->data.chest.slots[i];
    } else if (be->type == BE_FURNACE) {
        if (be->data.furnace.input.count) stacks[n++] = be->data.furnace.input;
        if (be->data.furnace.fuel.count) stacks[n++] = be->data.furnace.fuel;
        if (be->data.furnace.output.count) stacks[n++] = be->data.furnace.output;
    }
    /* Spare the container rather than evict drops when the pool is full. */
    if (n > free_drop_slots(gs)) return false;
    for (int i = 0; i < n; i++)
        dropped_items_spawn(gs, be->x + 0.5f, be->y + 0.5f, be->z + 0.5f, stacks[i]);
    return true;
}

void dynamics_explode(GameState *gs, float x, float y, float z, float radius) {
    if (!gs || !gs->world || radius <= 0.0f) return;
    World *w = gs->world;
    int32_t r = (int32_t)ceilf(radius);
    int32_t cx = cz_floori(x);
    int32_t cy = cz_floori(y);
    int32_t cz = cz_floori(z);

    /* Blast damage & knockback to player */
    float blast_range = radius * 1.6f;
    float pdx = gs->player.x - x;
    float pdy = (gs->player.y + 0.9f) - y;
    float pdz = gs->player.z - z;
    float pdist = sqrtf(pdx * pdx + pdy * pdy + pdz * pdz);
    Vec3 origin = {x, y, z};
    if (pdist < blast_range && pdist > 0.001f &&
        !raycast_solid(w, origin, vec3_scale((Vec3){pdx,pdy,pdz}, 1.f/pdist), pdist).hit) {
        float impact = 1.0f - (pdist / blast_range);
        float dmg = impact * 18.0f;
        float kb = impact * 10.0f;
        player_damage(gs, dmg, (pdx / pdist) * kb, 4.0f * impact, (pdz / pdist) * kb);
    }

    /* Blast damage & knockback to mobs */
    for (int i = 0; i < MAX_MOBS; i++) {
        Mob *m = &gs->mobs[i];
        if (!m->active) continue;
        float mdx = m->x - x;
        float mdy = (m->y + m->height * 0.5f) - y;
        float mdz = m->z - z;
        float mdist = sqrtf(mdx * mdx + mdy * mdy + mdz * mdz);
        if (mdist < blast_range && mdist > 0.001f &&
            !raycast_solid(w, origin, vec3_scale((Vec3){mdx,mdy,mdz}, 1.f/mdist), mdist).hit) {
            float impact = 1.0f - (mdist / blast_range);
            float dmg = impact * 20.0f;
            float kb = impact * 10.0f;
            combat_damage_mob(gs, i, dmg, (mdx / mdist) * kb, 4.0f * impact, (mdz / mdist) * kb);
        }
    }
    for (int32_t dy = -r; dy <= r; dy++) {
        int32_t by = cy + dy;
        if (by <= 0 || by >= CHUNK_H) continue;
        for (int32_t dz = -r; dz <= r; dz++) {
            int32_t bz = cz + dz;
            for (int32_t dx = -r; dx <= r; dx++) {
                int32_t bx = cx + dx;
                float dist = sqrtf((float)(dx * dx + dy * dy + dz * dz));
                if (dist > radius) continue;

                BlockId blk = world_get_block(w, bx, by, bz);
                if (blk == BLOCK_NETHER_GATE || blk == BLOCK_END_GATE ||
                    blk == BLOCK_AIR || blk == BLOCK_BEDROCK || blk == BLOCK_OBSIDIAN ||
                    blk == BLOCK_WATER || blk == BLOCK_LAVA) {
                    continue;
                }
                if (blk == BLOCK_TNT) {
                    dynamics_ignite_tnt(gs, bx, by, bz, 0.35f);
                    continue;
                }

                const BlockDef *def = block_get_def(blk);
                if (def->hardness < 0.0f) continue;
                /* Outer shell spares very hard blocks occasionally */
                if (dist > radius * 0.75f && def->hardness > 2.0f && (rand() % 3) != 0) {
                    continue;
                }

                if (blk == BLOCK_CHEST || blk == BLOCK_FURNACE || blk == BLOCK_FURNACE_LIT) {
                    if (!spill_container(gs, world_get_block_entity(w, bx, by, bz))) continue;
                    world_remove_block_entity(w, bx, by, bz);
                } else if (blk == BLOCK_DOOR) {
                    uint8_t meta = world_get_meta(w, bx, by, bz);
                    int32_t other = by + ((meta & 0x08) ? -1 : 1);
                    if (world_get_block(w, bx, other, bz) == BLOCK_DOOR &&
                        ((meta ^ world_get_meta(w, bx, other, bz)) & 0x08)) {
                        world_set_block(w, bx, other, bz, BLOCK_AIR, 0);
                        fluids_schedule_around(w, bx, other, bz);
                    }
                }
                if ((rand() % 4) == 0 && def->drop_item != ITEM_NONE && free_drop_slots(gs)) {
                    dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, (ItemStack){def->drop_item, 1, 0});
                }
                world_set_block(w, bx, by, bz, BLOCK_AIR, 0);
                fluids_schedule_around(w, bx, by, bz);
            }
        }
    }

    lighting_update_at(w, cx, cy, cz);
    particles_spawn_burst(gs->particles, x, y, z, 230, 180, 120, 24);
    audio_play(SFX_EXPLODE, gs->settings.sfx_volume);

}

void furnaces_update(GameState *gs, float dt) {
    gs->furnace_accum += dt;
    while (gs->furnace_accum >= 0.05f) {
        gs->furnace_accum -= 0.05f;
        tick_furnaces(gs);
    }
}

void dynamics_update(GameState *gs, float dt) {
    if (!gs || !gs->world || dt <= 0.0f) return;
    if (dt > 0.05f) dt = 0.05f;
    furnaces_update(gs, dt);

    /* Crop growth ticks */
    gs->crop_accum += dt;
    if (gs->crop_accum >= 0.5f) {
        gs->crop_accum -= 0.5f;
        tick_crops(gs);
    }

    /* Primed TNT physics & detonation */
    for (int i = 0; i < MAX_TNT_PRIMED; i++) {
        PrimedTNT *t = &gs->primed_tnt[i];
        if (!t->active) continue;

        t->fuse -= dt;
        t->vy -= 22.0f * dt;
        float nx = t->x + t->vx * dt;
        float ny = t->y + t->vy * dt;
        float nz = t->z + t->vz * dt;

        if (!block_is_solid(world_get_block(gs->world, cz_floori(nx), cz_floori(t->y + 0.1f), cz_floori(t->z)))) {
            t->x = nx;
        } else {
            t->vx = 0.0f;
        }
        if (!block_is_solid(world_get_block(gs->world, cz_floori(t->x), cz_floori(t->y + 0.1f), cz_floori(nz)))) {
            t->z = nz;
        } else {
            t->vz = 0.0f;
        }
        int32_t by = cz_floori(ny);
        if (t->vy <= 0.0f && by >= 0 && block_is_solid(world_get_block(gs->world, cz_floori(t->x), by, cz_floori(t->z)))) {
            t->y = (float)(by + 1);
            t->vy = 0.0f;
            t->vx *= 0.7f;
            t->vz *= 0.7f;
        } else {
            t->y = ny;
        }

        if (t->fuse <= 0.0f) {
            t->active = false;
            dynamics_explode(gs, t->x, t->y + 0.5f, t->z, 4.0f);
        }
    }
}

static void toggle_door(GameState *gs, int32_t x, int32_t y, int32_t z) {
    World *w = gs->world;
    uint8_t meta = world_get_meta(w, x, y, z);
    bool top = (meta & 0x08) != 0;
    int32_t other = top ? y - 1 : y + 1;
    BlockId neighbor = world_get_block(w, x, other, z);
    uint8_t other_meta = world_get_meta(w, x, other, z);
    bool paired = neighbor == BLOCK_DOOR && ((meta ^ other_meta) & 0x08);
    /* Older villages generated only the bottom panel. */
    bool restore_top = !top && other < CHUNK_H && neighbor == BLOCK_AIR;
    if (paired && top) meta = other_meta;
    uint8_t bottom_meta = (uint8_t)((meta & ~0x08) ^ 0x04);
    int32_t base = top && paired ? other : y;
    int height = paired || restore_top ? 2 : 1;
    Player *p = &gs->player;
    AABB body = {p->x - 0.3f, p->y, p->z - 0.3f,
                 p->x + 0.3f, p->y + (p->sneaking ? 1.5f : 1.8f), p->z + 0.3f};
    AABB panel = door_box(x, base, z, bottom_meta);
    panel.max_y = base + height;
    if (aabb_intersects(body, panel)) {
        ui_show_toast(&gs->ui, "Step out of the doorway", 1.5f);
        return;
    }
    world_set_meta(w, x, base, z, top && !paired ? bottom_meta | 0x08 : bottom_meta);
    if (restore_top)
        world_set_block(w, x, base + 1, z, BLOCK_DOOR, bottom_meta | 0x08);
    else if (paired)
        world_set_meta(w, x, base + 1, z, bottom_meta | 0x08);
    audio_play(SFX_PLACE, gs->settings.sfx_volume);
}

static void use_bed(GameState *gs, int32_t x, int32_t y, int32_t z) {
    World *w = gs->world;
    /* A standing player on the half-height mattress spans two cells above it. */
    for (int dy = 1; dy <= 2; dy++) {
        BlockId above = world_get_block(w, x, y + dy, z);
        if (y + dy >= CHUNK_H || block_is_solid(above) || block_is_fluid(above)) {
            ui_show_toast(&gs->ui, "Clear the space above the bed", 2.0f);
            return;
        }
    }
    gs->player.spawn_x = x + 0.5f;
    gs->player.spawn_y = y + 0.5f;
    gs->player.spawn_z = z + 0.5f;
    /* Match the same night interval used by hostile mobs. */
    if (w->time_of_day >= 0.48f && w->time_of_day <= 0.96f) {
        w->time_of_day = 0.02f;
        w->day_count++;
        ui_show_toast(&gs->ui, "Respawn point set - Slept until dawn", 2.5f);
    } else {
        ui_show_toast(&gs->ui, "Respawn point set - Sleep at night", 2.0f);
    }
    audio_play(SFX_UI_CONFIRM, gs->settings.sfx_volume);
}

bool dynamics_try_interact_block(GameState *gs, int32_t x, int32_t y, int32_t z) {
    if (!gs || !gs->world) return false;
    World *w = gs->world;
    BlockId blk = world_get_block(w, x, y, z);

    switch (blk) {
        case BLOCK_NETHER_GATE:
        case BLOCK_END_GATE: {
            Dimension gate = blk == BLOCK_NETHER_GATE ? DIM_NETHER : DIM_END;
            if (w->dimension != DIM_OVERWORLD && w->dimension != gate) {
                ui_show_toast(&gs->ui, "Activate this gate in the Overworld", 2.5f);
            } else if (w->dimension == DIM_END && !gs->end_defeated && gs->mode != GAMEMODE_CREATIVE) {
                ui_show_toast(&gs->ui, "Defeat the guardian to unlock the exit", 3.f);
            } else {
                gs->destination = w->dimension == gate ? DIM_OVERWORLD : gate;
                gs->travel_pending = true;
            }
            return true;
        }
        case BLOCK_CRAFTING_TABLE:
            gs->ui.crafting_at_table = true;
            gs->ui.screen = SCREEN_CRAFTING;
            gs->ui.cursor = 0;
            gs->ui.scroll = 0;
            audio_play(SFX_UI_CONFIRM, gs->settings.sfx_volume);
            return true;

        case BLOCK_FURNACE:
        case BLOCK_FURNACE_LIT:
        case BLOCK_CHEST: {
            BlockEntityType type = blk == BLOCK_CHEST ? BE_CHEST : BE_FURNACE;
            BlockEntity *be = world_get_block_entity(w, x, y, z);
            if (!be) be = world_create_block_entity(w, type, x, y, z);
            if (!be || be->type != type) {
                ui_show_toast(&gs->ui, "Cannot open this container", 2.0f);
                return true;
            }
            gs->ui.open_be_x = x;
            gs->ui.open_be_y = y;
            gs->ui.open_be_z = z;
            gs->ui.inv_cursor = 0;
            gs->ui.inv_grabbed_slot = -1;
            gs->ui.screen = type == BE_CHEST ? SCREEN_CHEST : SCREEN_FURNACE;
            audio_play(SFX_UI_CONFIRM, gs->settings.sfx_volume);
            return true;
        }

        case BLOCK_DOOR:
            toggle_door(gs, x, y, z);
            return true;

        case BLOCK_BED:
            if (w->dimension != DIM_OVERWORLD) {
                ui_show_toast(&gs->ui, "Beds only work in the Overworld", 2.f);
                return true;
            }
            use_bed(gs, x, y, z);
            return true;

        case BLOCK_TNT:
            dynamics_ignite_tnt(gs, x, y, z, 4.0f);
            return true;

        default:
            return false;
    }
}
