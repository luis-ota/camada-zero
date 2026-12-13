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

/* Fill compatible stacks before using empty slots. Leave overflow at source. */
static bool transfer_stack(ItemStack *src, ItemStack *slots, int n) {
    if (src->id == ITEM_NONE || !src->count) return false;
    const ItemDef *def = item_get_def(src->id);
    if (!def->max_stack || def->id != src->id) return false;
    uint8_t before = src->count;
    for (int pass = 0; pass < 2 && src->count; pass++) {
        for (int i = 0; i < n && src->count; i++) {
            ItemStack *dst = &slots[i];
            bool empty = dst->id == ITEM_NONE || !dst->count;
            if (empty != (pass == 1)) continue;
            if (empty) {
                *dst = (ItemStack){src->id, 0, src->durability};
                if (!dst->durability) dst->durability = def->max_durability;
            } else if (dst->id != src->id || dst->count >= def->max_stack) {
                continue;
            }
            uint8_t room = def->max_stack - dst->count;
            uint8_t moved = src->count < room ? src->count : room;
            dst->count += moved;
            src->count -= moved;
        }
    }
    if (!src->count) *src = (ItemStack){0};
    return before != src->count;
}

static ItemStack *container_slot(BlockEntity *be, Inventory *inv, int index) {
    if (!be || !be->active || !inv || index < 0) return NULL;
    if (be->type == BE_CHEST) {
        if (index < CHEST_SLOTS) return &be->data.chest.slots[index];
        index -= CHEST_SLOTS;
    } else if (be->type == BE_FURNACE) {
        if (index == 0) return &be->data.furnace.input;
        if (index == 1) return &be->data.furnace.fuel;
        if (index == 2) return &be->data.furnace.output;
        index -= 3;
    } else {
        return NULL;
    }
    return index < INV_TOTAL_SLOTS ? &inv->slots[index] : NULL;
}

static bool accepts_item(const BlockEntity *be, int slot, ItemId id) {
    if (be->type != BE_FURNACE || slot >= 3) return true;
    if (slot == 0) return furnace_get_smelt_result(id) != ITEM_NONE;
    if (slot == 1) return item_get_def(id)->fuel_ticks > 0;
    return false; /* Output is extraction-only, even during swaps. */
}

bool container_move(BlockEntity *be, Inventory *inv, int from, int to) {
    ItemStack *src = container_slot(be, inv, from);
    ItemStack *dst = container_slot(be, inv, to);
    if (!src || !dst || src == dst || !src->count || src->id == ITEM_NONE ||
        !accepts_item(be, to, src->id)) return false;

    ItemId old_input = be->type == BE_FURNACE ? be->data.furnace.input.id : ITEM_NONE;
    if (!dst->count || dst->id == ITEM_NONE ||
        (src->id == dst->id && item_get_def(src->id)->max_stack > 1)) {
        if (!transfer_stack(src, dst, 1)) return false;
    } else {
        if (!accepts_item(be, from, dst->id)) return false;
        ItemStack tmp = *src;
        *src = *dst;
        *dst = tmp;
    }
    if (be->type == BE_FURNACE && be->data.furnace.input.id != old_input)
        be->data.furnace.cook_ticks = 0;
    return true;
}

bool container_quick_move(BlockEntity *be, Inventory *inv, int from) {
    ItemStack *src = container_slot(be, inv, from);
    if (!src || !src->count || src->id == ITEM_NONE) return false;
    int size = be->type == BE_CHEST ? CHEST_SLOTS : 3;
    if (from < size) {
        if (!transfer_stack(src, inv->slots, INV_TOTAL_SLOTS)) return false;
        if (be->type == BE_FURNACE && from == 0 && !src->count)
            be->data.furnace.cook_ticks = 0;
        return true;
    }
    if (be->type == BE_CHEST)
        return transfer_stack(src, be->data.chest.slots, CHEST_SLOTS);

    /* Prefer smelting logs over burning them. Never displace another stack. */
    for (int i = 0; i < 2; i++) {
        ItemStack *dst = container_slot(be, inv, i);
        if (accepts_item(be, i, src->id) && transfer_stack(src, dst, 1)) return true;
    }
    return false;
}

bool inventory_add_item(Inventory *inv, ItemId id, uint8_t count, uint16_t durability) {
    if (!inv || !count) return false;
    Inventory next = *inv;
    ItemStack src = {id, count, durability};
    if (!transfer_stack(&src, next.slots, INV_TOTAL_SLOTS) || src.count) return false;
    *inv = next;
    return true;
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
                if (transfer_stack(&d->stack, p->inv.slots, INV_TOTAL_SLOTS)) {
                    d->active = d->stack.count > 0;
                    audio_play(SFX_PICKUP, gs->settings.sfx_volume);
                }
            }
        }
    }
}
