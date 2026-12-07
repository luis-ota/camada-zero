#include "core/gameplay_api.h"
#include "core/game.h"
#include <math.h>
#include <stdlib.h>

static float g_furnace_tick_accum = 0.0f;
static float g_crop_tick_accum = 0.0f;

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

static uint16_t get_fuel_ticks(ItemId id) {
    if (id == ITEM_NONE) return 0;
    uint16_t t = item_get_def(id)->fuel_ticks;
    if (t > 0) return t;
    switch ((int)id) {
        case ITEM_COAL:           return 1600;
        case ITEM_STICK:          return 100;
        case BLOCK_OAK_PLANKS:
        case BLOCK_BIRCH_PLANKS:
        case BLOCK_SPRUCE_PLANKS:
        case BLOCK_OAK_LOG:
        case BLOCK_BIRCH_LOG:
        case BLOCK_SPRUCE_LOG:    return 300;
        case BLOCK_COAL_BLOCK:    return 16000;
        default:                  return 0;
    }
}

static void tick_furnaces(GameState *gs) {
    World *w = gs->world;
    for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
        BlockEntity *be = &w->block_entities[i];
        if (!be->active || be->type != BE_FURNACE) continue;

        ItemStack *in = &be->data.furnace.input;
        ItemStack *fuel = &be->data.furnace.fuel;
        ItemStack *out = &be->data.furnace.output;

        ItemId result = (in->id != ITEM_NONE && in->count > 0) ? furnace_get_smelt_result(in->id) : ITEM_NONE;
        bool can_output = (result != ITEM_NONE) &&
                          (out->id == ITEM_NONE || (out->id == result && out->count < 64));

        if (be->data.furnace.burn_ticks > 0) {
            be->data.furnace.burn_ticks--;
            if (can_output) {
                be->data.furnace.cook_max = 200;
                be->data.furnace.cook_ticks++;
                if (be->data.furnace.cook_ticks >= be->data.furnace.cook_max) {
                    be->data.furnace.cook_ticks = 0;
                    in->count--;
                    if (in->count == 0) in->id = ITEM_NONE;
                    if (out->id == ITEM_NONE) {
                        out->id = result;
                        out->count = 1;
                        out->durability = 0;
                    } else {
                        out->count++;
                    }
                }
            } else {
                be->data.furnace.cook_ticks = 0;
            }
        } else {
            be->data.furnace.cook_ticks = 0;
        }

        if (be->data.furnace.burn_ticks == 0 && can_output && fuel->id != ITEM_NONE && fuel->count > 0) {
            uint16_t ft = get_fuel_ticks(fuel->id);
            if (ft > 0) {
                be->data.furnace.burn_ticks = ft;
                be->data.furnace.burn_max = ft;
                fuel->count--;
                if (fuel->count == 0) fuel->id = ITEM_NONE;
            }
        }

        /* Sync lit/unlit furnace block state */
        BlockId cur = world_get_block(w, be->x, be->y, be->z);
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

    for (int s = 0; s < 12; s++) {
        int32_t x = px + (rand() % 33) - 16;
        int32_t z = pz + (rand() % 33) - 16;
        int32_t y = py + (rand() % 17) - 8;
        if (y < 1 || y >= CHUNK_H) continue;

        if (world_get_block(w, x, y, z) == BLOCK_WHEAT) {
            uint8_t stage = world_get_meta(w, x, y, z) & 0x07;
            if (stage < 7) {
                world_set_meta(w, x, y, z, (uint8_t)(stage + 1));
            }
        }
    }
}

void dynamics_ignite_tnt(GameState *gs, int32_t x, int32_t y, int32_t z, float fuse_sec) {
    if (!gs || !gs->world) return;
    if (world_get_block(gs->world, x, y, z) == BLOCK_TNT) {
        world_set_block(gs->world, x, y, z, BLOCK_AIR, 0);
        lighting_update_at(gs->world, x, y, z);
    }

    for (int i = 0; i < MAX_TNT_PRIMED; i++) {
        if (!gs->primed_tnt[i].active) {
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

void dynamics_explode(GameState *gs, float x, float y, float z, float radius) {
    if (!gs || !gs->world || radius <= 0.0f) return;
    World *w = gs->world;
    int32_t r = (int32_t)ceilf(radius);
    int32_t cx = cz_floori(x);
    int32_t cy = cz_floori(y);
    int32_t cz = cz_floori(z);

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
                if (blk == BLOCK_AIR || blk == BLOCK_BEDROCK || blk == BLOCK_OBSIDIAN ||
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

                if ((rand() % 4) == 0 && def->drop_item != ITEM_NONE) {
                    dropped_items_spawn(gs, bx + 0.5f, by + 0.5f, bz + 0.5f, (ItemStack){def->drop_item, 1, 0});
                }
                world_remove_block_entity(w, bx, by, bz);
                world_set_block(w, bx, by, bz, BLOCK_AIR, 0);
                fluids_schedule_around(w, bx, by, bz);
            }
        }
    }

    lighting_update_at(w, cx, cy, cz);
    particles_spawn_burst(gs->particles, x, y, z, 230, 180, 120, 24);
    audio_play(SFX_EXPLODE, gs->settings.sfx_volume);

    /* Blast damage & knockback to player */
    float blast_range = radius * 1.6f;
    float pdx = gs->player.x - x;
    float pdy = (gs->player.y + 0.9f) - y;
    float pdz = gs->player.z - z;
    float pdist = sqrtf(pdx * pdx + pdy * pdy + pdz * pdz);
    if (pdist < blast_range && pdist > 0.001f) {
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
        if (mdist < blast_range && mdist > 0.001f) {
            float impact = 1.0f - (mdist / blast_range);
            float dmg = impact * 20.0f;
            float kb = impact * 10.0f;
            combat_damage_mob(gs, i, dmg, (mdx / mdist) * kb, 4.0f * impact, (mdz / mdist) * kb);
        }
    }
}

void dynamics_update(GameState *gs, float dt) {
    if (!gs || !gs->world || dt <= 0.0f) return;
    if (dt > 0.05f) dt = 0.05f;

    /* 20 Hz furnace ticking */
    g_furnace_tick_accum += dt;
    while (g_furnace_tick_accum >= 0.05f) {
        g_furnace_tick_accum -= 0.05f;
        tick_furnaces(gs);
    }

    /* Crop growth ticks */
    g_crop_tick_accum += dt;
    if (g_crop_tick_accum >= 0.5f) {
        g_crop_tick_accum -= 0.5f;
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

bool dynamics_try_interact_block(GameState *gs, int32_t x, int32_t y, int32_t z) {
    if (!gs || !gs->world) return false;
    World *w = gs->world;
    BlockId blk = world_get_block(w, x, y, z);

    switch (blk) {
        case BLOCK_CRAFTING_TABLE:
            gs->ui.crafting_at_table = true;
            gs->ui.screen = SCREEN_CRAFTING;
            gs->ui.cursor = 0;
            gs->ui.scroll = 0;
            audio_play(SFX_UI_CONFIRM, gs->settings.sfx_volume);
            return true;

        case BLOCK_FURNACE:
        case BLOCK_FURNACE_LIT:
            if (!world_get_block_entity(w, x, y, z)) {
                world_create_block_entity(w, BE_FURNACE, x, y, z);
            }
            gs->ui.open_be_x = x;
            gs->ui.open_be_y = y;
            gs->ui.open_be_z = z;
            gs->ui.inv_cursor = 0;
            gs->ui.inv_grabbed_slot = -1;
            gs->ui.screen = SCREEN_FURNACE;
            audio_play(SFX_UI_CONFIRM, gs->settings.sfx_volume);
            return true;

        case BLOCK_CHEST:
            if (!world_get_block_entity(w, x, y, z)) {
                world_create_block_entity(w, BE_CHEST, x, y, z);
            }
            gs->ui.open_be_x = x;
            gs->ui.open_be_y = y;
            gs->ui.open_be_z = z;
            gs->ui.inv_cursor = 0;
            gs->ui.inv_grabbed_slot = -1;
            gs->ui.screen = SCREEN_CHEST;
            audio_play(SFX_UI_CONFIRM, gs->settings.sfx_volume);
            return true;

        case BLOCK_DOOR: {
            uint8_t meta = world_get_meta(w, x, y, z);
            uint8_t new_meta = meta ^ 0x04;
            world_set_meta(w, x, y, z, new_meta);
            int32_t other_y = (meta & 0x08) ? (y - 1) : (y + 1);
            if (other_y >= 0 && other_y < CHUNK_H && world_get_block(w, x, other_y, z) == BLOCK_DOOR) {
                uint8_t ometa = world_get_meta(w, x, other_y, z);
                world_set_meta(w, x, other_y, z, (uint8_t)((ometa & ~0x04) | (new_meta & 0x04)));
            }
            audio_play(SFX_PLACE, gs->settings.sfx_volume);
            return true;
        }

        case BLOCK_BED:
            gs->player.spawn_x = (float)x + 0.5f;
            gs->player.spawn_y = (float)y + 0.6f;
            gs->player.spawn_z = (float)z + 0.5f;
            if (w->time_of_day >= 0.48f || w->time_of_day < 0.02f) {
                w->time_of_day = 0.02f;
                w->day_count++;
                ui_show_toast(&gs->ui, "Respawn point set - Slept until dawn", 2.5f);
            } else {
                ui_show_toast(&gs->ui, "Respawn point set", 2.0f);
            }
            audio_play(SFX_UI_CONFIRM, gs->settings.sfx_volume);
            return true;

        case BLOCK_TNT:
            dynamics_ignite_tnt(gs, x, y, z, 4.0f);
            return true;

        default:
            return false;
    }
}
