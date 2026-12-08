#include "core/gameplay_api.h"
#include "core/game.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void inventory_init_starter(Inventory *inv, GameMode mode) {
    if (!inv) return;
    memset(inv, 0, sizeof(*inv));
    inv->selected_hotbar = 0;

    if (mode == GAMEMODE_CREATIVE) {
        inventory_add_item(inv, (ItemId)BLOCK_GRASS, 64, 0);
        inventory_add_item(inv, (ItemId)BLOCK_STONE, 64, 0);
        inventory_add_item(inv, (ItemId)BLOCK_OAK_PLANKS, 64, 0);
        inventory_add_item(inv, (ItemId)BLOCK_COBBLESTONE, 64, 0);
        inventory_add_item(inv, (ItemId)BLOCK_GLASS, 64, 0);
        inventory_add_item(inv, (ItemId)BLOCK_TORCH, 64, 0);
        inventory_add_item(inv, (ItemId)BLOCK_TNT, 64, 0);
        inventory_add_item(inv, ITEM_DIAMOND_PICKAXE, 1, 0);
        inventory_add_item(inv, ITEM_DIAMOND_SWORD, 1, 0);
    } else {
        inventory_add_item(inv, ITEM_WOOD_PICKAXE, 1, 0);
        inventory_add_item(inv, ITEM_WOOD_AXE, 1, 0);
        inventory_add_item(inv, ITEM_APPLE, 4, 0);
        inventory_add_item(inv, (ItemId)BLOCK_TORCH, 8, 0);
    }
}

bool inventory_add_item(Inventory *inv, ItemId id, uint8_t count, uint16_t durability) {
    if (!inv || id == ITEM_NONE || count == 0) return false;

    const ItemDef *def = item_get_def(id);
    uint8_t max_stack = def->max_stack > 0 ? def->max_stack : 64;
    if (durability == 0 && def->max_durability > 0) {
        durability = def->max_durability;
    }

    uint8_t remaining = count;

    /* Pass 1: Merge into existing partial stacks */
    if (max_stack > 1) {
        for (int i = 0; i < INV_TOTAL_SLOTS && remaining > 0; i++) {
            ItemStack *s = &inv->slots[i];
            if (s->id == id && s->count < max_stack) {
                uint8_t space = (uint8_t)(max_stack - s->count);
                uint8_t add = remaining < space ? remaining : space;
                s->count += add;
                remaining -= add;
            }
        }
    }

    /* Pass 2: Fill empty slots */
    for (int i = 0; i < INV_TOTAL_SLOTS && remaining > 0; i++) {
        ItemStack *s = &inv->slots[i];
        if (s->id == ITEM_NONE || s->count == 0) {
            uint8_t add = remaining < max_stack ? remaining : max_stack;
            s->id = id;
            s->count = add;
            s->durability = durability;
            remaining -= add;
        }
    }

    return remaining == 0;
}

int inventory_count_item(const Inventory *inv, ItemId id) {
    if (!inv || id == ITEM_NONE) return 0;
    int total = 0;
    for (int i = 0; i < INV_TOTAL_SLOTS; i++) {
        if (inv->slots[i].id == id) {
            total += inv->slots[i].count;
        }
    }
    return total;
}

bool inventory_remove_item(Inventory *inv, ItemId id, uint8_t count) {
    if (!inv || id == ITEM_NONE || count == 0) return false;
    if (inventory_count_item(inv, id) < (int)count) return false;

    uint8_t remaining = count;
    for (int i = 0; i < INV_TOTAL_SLOTS && remaining > 0; i++) {
        ItemStack *s = &inv->slots[i];
        if (s->id == id && s->count > 0) {
            uint8_t take = remaining < s->count ? remaining : s->count;
            s->count -= take;
            remaining -= take;
            if (s->count == 0) {
                memset(s, 0, sizeof(*s));
            }
        }
    }
    return true;
}

ItemStack *inventory_get_held(Inventory *inv) {
    if (!inv) return NULL;
    int idx = cz_clampi(inv->selected_hotbar, 0, HOTBAR_SLOTS - 1);
    inv->selected_hotbar = idx;
    return &inv->slots[idx];
}

void inventory_damage_held_tool(Inventory *inv) {
    if (!inv) return;
    ItemStack *held = inventory_get_held(inv);
    if (!held || held->id == ITEM_NONE) return;

    const ItemDef *def = item_get_def(held->id);
    if (def->max_durability == 0) return;

    if (held->durability == 0) {
        held->durability = def->max_durability;
    }
    held->durability--;
    if (held->durability == 0) {
        memset(held, 0, sizeof(*held));
    }
}

void dropped_items_spawn(GameState *gs, float x, float y, float z, ItemStack stack) {
    if (!gs || stack.id == ITEM_NONE || stack.count == 0) return;

    const ItemDef *def = item_get_def(stack.id);
    uint8_t max_stack = def->max_stack > 0 ? def->max_stack : 64;

    /* Try merging with a nearby stackable dropped item first */
    if (max_stack > 1) {
        for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
            DroppedItem *existing = &gs->dropped_items[i];
            if (!existing->active || existing->stack.id != stack.id) continue;
            if (existing->stack.count >= max_stack) continue;
            float dx = existing->x - x;
            float dy = existing->y - y;
            float dz = existing->z - z;
            if (dx * dx + dy * dy + dz * dz < 2.25f) {
                uint8_t space = (uint8_t)(max_stack - existing->stack.count);
                uint8_t add = stack.count < space ? stack.count : space;
                existing->stack.count += add;
                existing->age = 0.0f;
                stack.count -= add;
                if (stack.count == 0) return;
            }
        }
    }

    int slot = -1;
    float oldest_age = -1.0f;
    int oldest_idx = 0;

    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        if (!gs->dropped_items[i].active) {
            slot = i;
            break;
        }
        if (gs->dropped_items[i].age > oldest_age) {
            oldest_age = gs->dropped_items[i].age;
            oldest_idx = i;
        }
    }
    if (slot < 0) slot = oldest_idx;

    DroppedItem *d = &gs->dropped_items[slot];
    d->active = true;
    d->x = x;
    d->y = y;
    d->z = z;
    float angle = ((float)(rand() % 360)) * ((float)M_PI / 180.0f);
    float speed = 1.2f + ((float)(rand() % 100)) * 0.015f;
    d->vx = cosf(angle) * speed;
    d->vy = 3.2f;
    d->vz = sinf(angle) * speed;
    d->stack = stack;
    d->age = 0.0f;
    d->pickup_delay = 0.4f;
}

void dropped_items_update(GameState *gs, float dt) {
    if (!gs || !gs->world || dt <= 0.0f) return;
    if (dt > 0.05f) dt = 0.05f;

    Player *p = &gs->player;
    float px = p->x;
    float py = p->y + 0.8f;
    float pz = p->z;

    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        DroppedItem *d = &gs->dropped_items[i];
        if (!d->active) continue;

        /* Keep dropped items suspended if their chunk is unloaded (e.g. far death spot) */
        int32_t cx = cz_div_floor(cz_floori(d->x), CHUNK_W);
        int32_t cz = cz_div_floor(cz_floori(d->z), CHUNK_D);
        Chunk *c = world_get_chunk(gs->world, cx, cz);
        if (!c || !c->loaded || !c->generated) {
            continue;
        }

        d->age += dt;
        if (d->age >= 300.0f) {
            d->active = false;
            continue;
        }
        if (d->pickup_delay > 0.0f) {
            d->pickup_delay -= dt;
        }

        /* Gravity and simple block collision */
        d->vy -= 18.0f * dt;
        if (d->vy < -20.0f) d->vy = -20.0f;

        float nx = d->x + d->vx * dt;
        float nz = d->z + d->vz * dt;
        if (!block_is_solid(world_get_block(gs->world, cz_floori(nx), cz_floori(d->y + 0.1f), cz_floori(d->z)))) {
            d->x = nx;
        } else {
            d->vx = 0.0f;
        }
        if (!block_is_solid(world_get_block(gs->world, cz_floori(d->x), cz_floori(d->y + 0.1f), cz_floori(nz)))) {
            d->z = nz;
        } else {
            d->vz = 0.0f;
        }

        float ny = d->y + d->vy * dt;
        int32_t by = cz_floori(ny);
        if (d->vy <= 0.0f && by >= 0 && block_is_solid(world_get_block(gs->world, cz_floori(d->x), by, cz_floori(d->z)))) {
            d->y = (float)(by + 1);
            d->vy = 0.0f;
            d->vx *= 0.8f;
            d->vz *= 0.8f;
        } else {
            d->y = ny;
        }

        /* Player magnet & auto-pickup */
        if (!p->dead && d->pickup_delay <= 0.0f) {
            float dx = px - d->x;
            float dy = py - d->y;
            float dz = pz - d->z;
            float dist_sq = dx * dx + dy * dy + dz * dz;
            if (dist_sq < 4.84f && dist_sq > 0.001f) {
                float dist = sqrtf(dist_sq);
                d->x += (dx / dist) * 6.0f * dt;
                d->y += (dy / dist) * 6.0f * dt;
                d->z += (dz / dist) * 6.0f * dt;
            }
            if (dist_sq < 1.21f) {
                if (inventory_add_item(&p->inv, d->stack.id, d->stack.count, d->stack.durability)) {
                    d->active = false;
                    audio_play(SFX_PICKUP, gs->settings.sfx_volume);
                }
            }
        }
    }
}
