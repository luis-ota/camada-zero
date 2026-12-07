#include "core/game.h"
#include "core/render_api.h"
#include "core/ui_input_audio_api.h"
#include "core/gameplay_api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float g_nav_repeat_timer = 0.0f;
static bool g_focus_recipes = false;
static int g_recipe_cursor = 0;
static int g_recipe_scroll = 0;
static int g_catalog_cursor = 0;
static int g_catalog_scroll = 0;
static bool g_last_have_save = false;

static void draw_panel(Renderer *r, float x, float y, float w, float h, uint8_t a) {
    renderer_draw_rect(r, x - 2, y - 2, w + 4, h + 4, 80, 86, 102, a);
    renderer_draw_rect(r, x, y, w, h, 20, 22, 28, a);
}

static void draw_slot_box(Renderer *r, float x, float y, float sz, bool selected, bool grabbed) {
    if (grabbed) {
        renderer_draw_rect(r, x - 2, y - 2, sz + 4, sz + 4, 255, 210, 60, 255);
    } else if (selected) {
        renderer_draw_rect(r, x - 2, y - 2, sz + 4, sz + 4, 240, 245, 255, 255);
    }
    renderer_draw_rect(r, x, y, sz, sz, 44, 48, 58, 240);
}

static void draw_item_icon(Renderer *r, const ItemStack *st, float x, float y, float sz) {
    if (!st || st->id == ITEM_NONE || st->count == 0) return;
    const ItemDef *def = item_get_def(st->id);
    if (!def) return;
    if (def->icon_tile > 0) {
        renderer_draw_atlas_tile(r, x, y, sz, sz, def->icon_tile, 255, 255, 255, 255);
    } else {
        uint8_t cr = 185, cg = 195, cb = 210;
        if (def->tool_type != TOOL_NONE) {
            switch (def->tool_tier) {
                case TIER_WOOD:    cr = 156; cg = 116; cb = 70; break;
                case TIER_STONE:   cr = 140; cg = 140; cb = 145; break;
                case TIER_IRON:    cr = 215; cg = 215; cb = 222; break;
                case TIER_GOLD:    cr = 245; cg = 210; cb = 60; break;
                case TIER_DIAMOND: cr = 85;  cg = 230; cb = 225; break;
                default: break;
            }
        } else if (def->food_hunger > 0) {
            cr = 210; cg = 95; cb = 70;
        }
        renderer_draw_rect(r, x + 2, y + 2, sz - 4, sz - 4, cr, cg, cb, 255);
    }
    if (st->count > 1) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%d", st->count);
        float w = font_measure_width(buf, 1.0f);
        font_draw_text_shadow(r, x + sz - w, y + sz - 8, buf, 1.0f, 255, 255, 255, 255);
    }
}

static void swap_stacks(ItemStack *a, ItemStack *b) {
    if (!a || !b || a == b) return;
    if (a->id != ITEM_NONE && a->id == b->id) {
        const ItemDef *def = item_get_def(a->id);
        uint8_t max_s = def ? def->max_stack : 64;
        if (b->count < max_s) {
            int space = max_s - b->count;
            int move = a->count < space ? a->count : space;
            b->count += (uint8_t)move;
            a->count -= (uint8_t)move;
            if (a->count == 0) a->id = ITEM_NONE;
            return;
        }
    }
    ItemStack tmp = *a;
    *a = *b;
    *b = tmp;
}

static ItemStack *get_inv_slot_ptr(Player *p, int idx) {
    if (idx >= 0 && idx < INV_TOTAL_SLOTS) {
        return &p->inv.slots[idx];
    }
    if (idx >= INV_TOTAL_SLOTS && idx < INV_TOTAL_SLOTS + ARMOR_SLOTS) {
        return &p->inv.armor[idx - INV_TOTAL_SLOTS];
    }
    return NULL;
}

static void nav_directions(const InputState *in, float dt, bool *up, bool *down, bool *left, bool *right) {
    *up = in->pressed[ACT_UP];
    *down = in->pressed[ACT_DOWN];
    *left = in->pressed[ACT_LEFT];
    *right = in->pressed[ACT_RIGHT];

    bool stick_active = (fabsf(in->ly) > 0.55f || fabsf(in->lx) > 0.55f ||
                         in->down[ACT_UP] || in->down[ACT_DOWN] ||
                         in->down[ACT_LEFT] || in->down[ACT_RIGHT]);
    if (!stick_active) {
        g_nav_repeat_timer = 0.0f;
        return;
    }

    if (g_nav_repeat_timer <= 0.0f) {
        if (in->ly < -0.55f) *up = true;
        if (in->ly > 0.55f)  *down = true;
        if (in->lx < -0.55f) *left = true;
        if (in->lx > 0.55f)  *right = true;
        if (*up || *down || *left || *right) {
            g_nav_repeat_timer = 0.22f;
        }
    } else {
        g_nav_repeat_timer -= dt;
        if (g_nav_repeat_timer <= 0.0f) {
            if (in->down[ACT_UP] || in->ly < -0.55f) *up = true;
            if (in->down[ACT_DOWN] || in->ly > 0.55f) *down = true;
            if (in->down[ACT_LEFT] || in->lx < -0.55f) *left = true;
            if (in->down[ACT_RIGHT] || in->lx > 0.55f) *right = true;
            g_nav_repeat_timer = 0.13f;
        }
    }
}

void ui_init(UIState *ui) {
    memset(ui, 0, sizeof(*ui));
    ui->screen = SCREEN_TITLE;
    ui->inv_grabbed_slot = -1;
    ui->new_world_mode = GAMEMODE_SURVIVAL;
    ui->new_world_diff = DIFF_NORMAL;
    ui->new_world_seed = 1234567u;
}

void ui_show_toast(UIState *ui, const char *msg, float duration) {
    if (!ui || !msg) return;
    snprintf(ui->toast_text, sizeof(ui->toast_text), "%s", msg);
    ui->toast_timer = duration;
}

void ui_update(GameState *gs, float dt) {
    if (!gs) return;
    UIState *ui = &gs->ui;
    InputState *in = &gs->input;

    if (ui->toast_timer > 0.0f) {
        ui->toast_timer -= dt;
        if (ui->toast_timer < 0.0f) ui->toast_timer = 0.0f;
    }

    /* Handle death transition */
    if (ui->screen == SCREEN_PLAYING && gs->player.dead) {
        ui->screen = SCREEN_GAMEOVER;
        ui->cursor = 0;
        return;
    }

    if (ui->screen == SCREEN_PLAYING) {
        if (in->pressed[ACT_START]) {
            ui->screen = SCREEN_PAUSE;
            ui->cursor = 0;
            audio_play(SFX_UI_CONFIRM, 0.7f);
            return;
        }
        if (in->pressed[ACT_SELECT]) {
            gs->settings.show_fps = !gs->settings.show_fps;
            ui_show_toast(ui, gs->settings.show_fps ? "Telemetry: ON" : "Telemetry: OFF", 1.2f);
            audio_play(SFX_UI_MOVE, 0.5f);
        }
        if (in->pressed[ACT_X]) {
            if (gs->mode == GAMEMODE_CREATIVE) {
                ui->screen = SCREEN_CREATIVE_CATALOG;
                g_catalog_cursor = 0;
                g_catalog_scroll = 0;
            } else {
                ui->screen = SCREEN_INVENTORY;
                ui->crafting_at_table = false;
                ui->inv_cursor = 0;
                ui->inv_grabbed_slot = -1;
                g_focus_recipes = false;
            }
            audio_play(SFX_UI_CONFIRM, 0.6f);
            return;
        }
        if (in->pressed[ACT_UP]) {
            gs->settings.show_hud = !gs->settings.show_hud;
            audio_play(SFX_UI_MOVE, 0.4f);
        }
        if (in->pressed[ACT_DOWN]) {
            gs->player.sneaking = !gs->player.sneaking;
            ui_show_toast(ui, gs->player.sneaking ? "Sneak: ON" : "Sneak: OFF", 1.0f);
        }
        if (in->pressed[ACT_LEFT]) {
            gs->player.inv.selected_hotbar = (gs->player.inv.selected_hotbar + HOTBAR_SLOTS - 1) % HOTBAR_SLOTS;
            audio_play(SFX_UI_MOVE, 0.35f);
        }
        if (in->pressed[ACT_RIGHT]) {
            gs->player.inv.selected_hotbar = (gs->player.inv.selected_hotbar + 1) % HOTBAR_SLOTS;
            audio_play(SFX_UI_MOVE, 0.35f);
        }
        return;
    }

    bool up, down, left, right;
    nav_directions(in, dt, &up, &down, &left, &right);
    bool confirm = in->pressed[ACT_A];
    bool back = in->pressed[ACT_B];

    switch (ui->screen) {
        case SCREEN_TITLE: {
            g_last_have_save = world_has_save(gs->save_dir);
            int count = g_last_have_save ? 6 : 5;
            if (up)   { ui->cursor = (ui->cursor + count - 1) % count; audio_play(SFX_UI_MOVE, 0.5f); }
            if (down) { ui->cursor = (ui->cursor + 1) % count; audio_play(SFX_UI_MOVE, 0.5f); }
            if (confirm) {
                audio_play(SFX_UI_CONFIRM, 0.7f);
                int idx = ui->cursor;
                if (!g_last_have_save) idx++; /* shift past Continue */
                if (idx == 0) {
                    if (!game_load_existing_world(gs)) {
                        ui_show_toast(ui, "Failed to load save", 2.0f);
                    }
                } else if (idx == 1) {
                    game_start_new_world(gs, (uint32_t)rand(), GAMEMODE_SURVIVAL, DIFF_NORMAL);
                } else if (idx == 2) {
                    game_start_new_world(gs, (uint32_t)rand(), GAMEMODE_CREATIVE, DIFF_PEACEFUL);
                } else if (idx == 3) {
                    ui->screen = SCREEN_NEW_WORLD;
                    ui->cursor = 0;
                } else if (idx == 4) {
                    ui->screen = SCREEN_BUTTON_TEST;
                    ui->cursor = 0;
                } else if (idx == 5) {
                    gs->running = false;
                }
            }
            break;
        }

        case SCREEN_NEW_WORLD: {
            const int count = 5;
            if (up)   { ui->cursor = (ui->cursor + count - 1) % count; audio_play(SFX_UI_MOVE, 0.5f); }
            if (down) { ui->cursor = (ui->cursor + 1) % count; audio_play(SFX_UI_MOVE, 0.5f); }
            if (ui->cursor == 0 && (left || right || confirm)) {
                ui->new_world_mode = (ui->new_world_mode == GAMEMODE_SURVIVAL) ? GAMEMODE_CREATIVE : GAMEMODE_SURVIVAL;
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 1 && (left || right || confirm)) {
                ui->new_world_diff = (ui->new_world_diff + 1) % 3;
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 2 && (left || right || confirm)) {
                ui->new_world_seed = (uint32_t)rand() ^ 0x5A17u;
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 3 && confirm) {
                audio_play(SFX_UI_CONFIRM, 0.8f);
                game_start_new_world(gs, ui->new_world_seed, (GameMode)ui->new_world_mode, (Difficulty)ui->new_world_diff);
            } else if ((ui->cursor == 4 && confirm) || back) {
                audio_play(SFX_UI_MOVE, 0.5f);
                ui->screen = SCREEN_TITLE;
                ui->cursor = 0;
            }
            break;
        }

        case SCREEN_PAUSE: {
            const int count = 9;
            if (up)   { ui->cursor = (ui->cursor + count - 1) % count; audio_play(SFX_UI_MOVE, 0.5f); }
            if (down) { ui->cursor = (ui->cursor + 1) % count; audio_play(SFX_UI_MOVE, 0.5f); }
            if (back || in->pressed[ACT_START]) {
                ui->screen = SCREEN_PLAYING;
                audio_play(SFX_UI_CONFIRM, 0.6f);
                break;
            }
            if (ui->cursor == 0 && confirm) {
                ui->screen = SCREEN_PLAYING;
                audio_play(SFX_UI_CONFIRM, 0.6f);
            } else if (ui->cursor == 1 && (left || right || confirm)) {
                gs->mode = (gs->mode == GAMEMODE_SURVIVAL) ? GAMEMODE_CREATIVE : GAMEMODE_SURVIVAL;
                gs->player.flying = (gs->mode == GAMEMODE_CREATIVE) ? gs->player.flying : false;
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 2 && (left || right || confirm)) {
                gs->difficulty = (Difficulty)((gs->difficulty + 1) % 3);
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 3 && (left || right)) {
                gs->settings.render_distance = cz_clampi(gs->settings.render_distance + (right ? 1 : -1), 2, 6);
                renderer_set_render_distance(gs->renderer, gs->settings.render_distance);
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 4 && (left || right)) {
                gs->settings.look_sensitivity = cz_clampf(gs->settings.look_sensitivity + (right ? 0.2f : -0.2f), 0.6f, 5.0f);
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 5 && (left || right || confirm)) {
                gs->settings.invert_y = !gs->settings.invert_y;
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 6 && confirm) {
                ui->screen = SCREEN_SETTINGS;
                ui->cursor = 0;
                audio_play(SFX_UI_CONFIRM, 0.6f);
            } else if (ui->cursor == 7 && confirm) {
                game_save_world(gs);
                audio_play(SFX_UI_CONFIRM, 0.7f);
            } else if (ui->cursor == 8 && confirm) {
                audio_play(SFX_UI_CONFIRM, 0.7f);
                game_return_to_title(gs, true);
            }
            break;
        }

        case SCREEN_SETTINGS: {
            const int count = 10;
            if (up)   { ui->cursor = (ui->cursor + count - 1) % count; audio_play(SFX_UI_MOVE, 0.5f); }
            if (down) { ui->cursor = (ui->cursor + 1) % count; audio_play(SFX_UI_MOVE, 0.5f); }
            if (back) {
                ui->screen = gs->world ? SCREEN_PAUSE : SCREEN_TITLE;
                ui->cursor = 0;
                audio_play(SFX_UI_MOVE, 0.5f);
                break;
            }
            if (ui->cursor == 0 && (left || right)) {
                gs->settings.render_distance = cz_clampi(gs->settings.render_distance + (right ? 1 : -1), 2, 6);
                renderer_set_render_distance(gs->renderer, gs->settings.render_distance);
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 1 && (left || right || confirm)) {
                if (gs->settings.res_scale < 0.6f) gs->settings.res_scale = 0.75f;
                else if (gs->settings.res_scale < 0.9f) gs->settings.res_scale = 1.0f;
                else gs->settings.res_scale = 0.5f;
                renderer_set_resolution_scale(gs->renderer, gs->settings.res_scale);
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 2 && (left || right || confirm)) {
                gs->settings.ao_enabled = !gs->settings.ao_enabled;
                renderer_set_ao(gs->renderer, gs->settings.ao_enabled);
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 3 && (left || right)) {
                gs->settings.look_sensitivity = cz_clampf(gs->settings.look_sensitivity + (right ? 0.2f : -0.2f), 0.6f, 5.0f);
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 4 && (left || right || confirm)) {
                gs->settings.invert_y = !gs->settings.invert_y;
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 5 && (left || right || confirm)) {
                gs->settings.show_hud = !gs->settings.show_hud;
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 6 && (left || right || confirm)) {
                gs->settings.show_fps = !gs->settings.show_fps;
                audio_play(SFX_UI_MOVE, 0.5f);
            } else if (ui->cursor == 7 && (left || right)) {
                gs->settings.sfx_volume = cz_clampf(gs->settings.sfx_volume + (right ? 0.1f : -0.1f), 0.0f, 1.0f);
                audio_set_master_volume(gs->settings.sfx_volume);
                audio_play(SFX_UI_MOVE, 0.6f);
            } else if (ui->cursor == 8 && confirm) {
                ui->screen = SCREEN_BUTTON_TEST;
                audio_play(SFX_UI_CONFIRM, 0.6f);
            } else if (ui->cursor == 9 && confirm) {
                ui->screen = gs->world ? SCREEN_PAUSE : SCREEN_TITLE;
                ui->cursor = 0;
                audio_play(SFX_UI_MOVE, 0.5f);
            }
            break;
        }

        case SCREEN_INVENTORY:
        case SCREEN_CRAFTING: {
            if (back || in->pressed[ACT_X] || in->pressed[ACT_START]) {
                ui->inv_grabbed_slot = -1;
                ui->screen = SCREEN_PLAYING;
                audio_play(SFX_UI_MOVE, 0.5f);
                break;
            }
            if (in->pressed[ACT_L1] || in->pressed[ACT_R1]) {
                g_focus_recipes = !g_focus_recipes;
                audio_play(SFX_UI_MOVE, 0.5f);
            }
            if (!g_focus_recipes) {
                int total = INV_TOTAL_SLOTS + ARMOR_SLOTS;
                if (left)  ui->inv_cursor = (ui->inv_cursor + total - 1) % total;
                if (right) ui->inv_cursor = (ui->inv_cursor + 1) % total;
                if (up)    ui->inv_cursor = (ui->inv_cursor + total - 9) % total;
                if (down)  ui->inv_cursor = (ui->inv_cursor + 9) % total;
                if (confirm) {
                    if (ui->inv_grabbed_slot < 0) {
                        ItemStack *st = get_inv_slot_ptr(&gs->player, ui->inv_cursor);
                        if (st && st->id != ITEM_NONE) {
                            ui->inv_grabbed_slot = ui->inv_cursor;
                            audio_play(SFX_UI_MOVE, 0.5f);
                        }
                    } else {
                        ItemStack *src = get_inv_slot_ptr(&gs->player, ui->inv_grabbed_slot);
                        ItemStack *dst = get_inv_slot_ptr(&gs->player, ui->inv_cursor);
                        swap_stacks(src, dst);
                        ui->inv_grabbed_slot = -1;
                        audio_play(SFX_UI_CONFIRM, 0.6f);
                    }
                }
            } else {
                int rcount = crafting_get_recipe_count();
                if (rcount > 0) {
                    if (up)   { g_recipe_cursor = (g_recipe_cursor + rcount - 1) % rcount; audio_play(SFX_UI_MOVE, 0.4f); }
                    if (down) { g_recipe_cursor = (g_recipe_cursor + 1) % rcount; audio_play(SFX_UI_MOVE, 0.4f); }
                    if (g_recipe_cursor < g_recipe_scroll) g_recipe_scroll = g_recipe_cursor;
                    if (g_recipe_cursor >= g_recipe_scroll + 10) g_recipe_scroll = g_recipe_cursor - 9;
                    if (confirm) {
                        const CraftingRecipe *rec = crafting_get_recipe(g_recipe_cursor);
                        if (rec && crafting_execute(&gs->player.inv, rec, ui->crafting_at_table)) {
                            audio_play(SFX_UI_CONFIRM, 0.8f);
                            ui_show_toast(ui, rec->name ? rec->name : "Crafted!", 1.2f);
                        } else {
                            ui_show_toast(ui, "Missing ingredients or Crafting Table", 1.4f);
                        }
                    }
                }
            }
            break;
        }

        case SCREEN_FURNACE: {
            /* Slots: 0=input, 1=fuel, 2=output, 3..38=player inv */
            const int total = 3 + INV_TOTAL_SLOTS;
            if (back || in->pressed[ACT_START]) {
                ui->inv_grabbed_slot = -1;
                ui->screen = SCREEN_PLAYING;
                audio_play(SFX_UI_MOVE, 0.5f);
                break;
            }
            if (left)  ui->inv_cursor = (ui->inv_cursor + total - 1) % total;
            if (right) ui->inv_cursor = (ui->inv_cursor + 1) % total;
            if (up)    ui->inv_cursor = (ui->inv_cursor + total - 9) % total;
            if (down)  ui->inv_cursor = (ui->inv_cursor + 9) % total;
            if (confirm) {
                BlockEntity *be = world_get_block_entity(gs->world, ui->open_be_x, ui->open_be_y, ui->open_be_z);
                if (!be || be->type != BE_FURNACE) {
                    ui->screen = SCREEN_PLAYING;
                    break;
                }
                auto ItemStack *(*slot_fn)(BlockEntity *, Player *, int) = NULL;
                (void)slot_fn;
                ItemStack *cur_ptr = NULL;
                if (ui->inv_cursor == 0) cur_ptr = &be->data.furnace.input;
                else if (ui->inv_cursor == 1) cur_ptr = &be->data.furnace.fuel;
                else if (ui->inv_cursor == 2) cur_ptr = &be->data.furnace.output;
                else cur_ptr = &gs->player.inv.slots[ui->inv_cursor - 3];

                if (ui->inv_grabbed_slot < 0) {
                    if (cur_ptr && cur_ptr->id != ITEM_NONE) {
                        ui->inv_grabbed_slot = ui->inv_cursor;
                        audio_play(SFX_UI_MOVE, 0.5f);
                    }
                } else {
                    ItemStack *src_ptr = NULL;
                    if (ui->inv_grabbed_slot == 0) src_ptr = &be->data.furnace.input;
                    else if (ui->inv_grabbed_slot == 1) src_ptr = &be->data.furnace.fuel;
                    else if (ui->inv_grabbed_slot == 2) src_ptr = &be->data.furnace.output;
                    else src_ptr = &gs->player.inv.slots[ui->inv_grabbed_slot - 3];
                    swap_stacks(src_ptr, cur_ptr);
                    ui->inv_grabbed_slot = -1;
                    audio_play(SFX_UI_CONFIRM, 0.6f);
                }
            }
            break;
        }

        case SCREEN_CHEST: {
            const int total = CHEST_SLOTS + INV_TOTAL_SLOTS;
            if (back || in->pressed[ACT_START]) {
                ui->inv_grabbed_slot = -1;
                ui->screen = SCREEN_PLAYING;
                audio_play(SFX_UI_MOVE, 0.5f);
                break;
            }
            if (left)  ui->inv_cursor = (ui->inv_cursor + total - 1) % total;
            if (right) ui->inv_cursor = (ui->inv_cursor + 1) % total;
            if (up)    ui->inv_cursor = (ui->inv_cursor + total - 9) % total;
            if (down)  ui->inv_cursor = (ui->inv_cursor + 9) % total;
            if (confirm) {
                BlockEntity *be = world_get_block_entity(gs->world, ui->open_be_x, ui->open_be_y, ui->open_be_z);
                if (!be || be->type != BE_CHEST) {
                    ui->screen = SCREEN_PLAYING;
                    break;
                }
                ItemStack *cur_ptr = (ui->inv_cursor < CHEST_SLOTS)
                    ? &be->data.chest.slots[ui->inv_cursor]
                    : &gs->player.inv.slots[ui->inv_cursor - CHEST_SLOTS];

                if (ui->inv_grabbed_slot < 0) {
                    if (cur_ptr->id != ITEM_NONE) {
                        ui->inv_grabbed_slot = ui->inv_cursor;
                        audio_play(SFX_UI_MOVE, 0.5f);
                    }
                } else {
                    ItemStack *src_ptr = (ui->inv_grabbed_slot < CHEST_SLOTS)
                        ? &be->data.chest.slots[ui->inv_grabbed_slot]
                        : &gs->player.inv.slots[ui->inv_grabbed_slot - CHEST_SLOTS];
                    swap_stacks(src_ptr, cur_ptr);
                    ui->inv_grabbed_slot = -1;
                    audio_play(SFX_UI_CONFIRM, 0.6f);
                }
            }
            break;
        }

        case SCREEN_CREATIVE_CATALOG: {
            if (back || in->pressed[ACT_X] || in->pressed[ACT_START]) {
                ui->screen = SCREEN_PLAYING;
                audio_play(SFX_UI_MOVE, 0.5f);
                break;
            }
            int valid_items[ITEM_COUNT];
            int nvalid = 0;
            for (int i = 1; i < ITEM_COUNT; i++) {
                const ItemDef *d = item_get_def((ItemId)i);
                if (d && d->name && d->id != ITEM_NONE) {
                    valid_items[nvalid++] = i;
                }
            }
            if (nvalid > 0) {
                if (left)  g_catalog_cursor = (g_catalog_cursor + nvalid - 1) % nvalid;
                if (right) g_catalog_cursor = (g_catalog_cursor + 1) % nvalid;
                if (up)    g_catalog_cursor = (g_catalog_cursor + nvalid - 9) % nvalid;
                if (down)  g_catalog_cursor = (g_catalog_cursor + 9) % nvalid;
                int row = g_catalog_cursor / 9;
                if (row < g_catalog_scroll) g_catalog_scroll = row;
                if (row >= g_catalog_scroll + 5) g_catalog_scroll = row - 4;
                if (confirm) {
                    ItemId id = (ItemId)valid_items[g_catalog_cursor];
                    const ItemDef *d = item_get_def(id);
                    ItemStack *slot = &gs->player.inv.slots[gs->player.inv.selected_hotbar];
                    slot->id = id;
                    slot->count = d ? d->max_stack : 64;
                    slot->durability = d ? d->max_durability : 0;
                    audio_play(SFX_PICKUP, 0.7f);
                    ui_show_toast(ui, d && d->name ? d->name : "Item added", 1.0f);
                }
            }
            break;
        }

        case SCREEN_GAMEOVER: {
            if (confirm) {
                player_respawn(gs);
                ui->screen = SCREEN_PLAYING;
                audio_play(SFX_UI_CONFIRM, 0.7f);
            } else if (back) {
                game_return_to_title(gs, false);
                audio_play(SFX_UI_MOVE, 0.6f);
            }
            break;
        }

        case SCREEN_BUTTON_TEST: {
            if (in->pressed[ACT_START] || (in->down[ACT_B] && in->pressed[ACT_SELECT])) {
                ui->screen = gs->world ? SCREEN_SETTINGS : SCREEN_TITLE;
                ui->cursor = 0;
                audio_play(SFX_UI_MOVE, 0.5f);
            }
            break;
        }

        default:
            break;
    }
}

void menus_render(GameState *gs) {
    if (!gs || !gs->renderer) return;
    Renderer *r = gs->renderer;
    UIState *ui = &gs->ui;

    if (ui->screen == SCREEN_PLAYING) return;

    /* Dim background for overlays */
    if (ui->screen != SCREEN_TITLE && ui->screen != SCREEN_NEW_WORLD) {
        renderer_draw_rect(r, 0, 0, CZ_SCREEN_W, CZ_SCREEN_H, 8, 10, 14, 165);
    } else {
        renderer_draw_rect(r, 0, 0, CZ_SCREEN_W, CZ_SCREEN_H, 24, 34, 52, 255);
        renderer_draw_rect(r, 0, 260, CZ_SCREEN_W, 220, 32, 54, 36, 255);
    }

    switch (ui->screen) {
        case SCREEN_TITLE: {
            draw_panel(r, 120, 44, 400, 76, 220);
            const char *title = "CAMADA ZERO";
            float tw = font_measure_width(title, 3.0f);
            font_draw_text_shadow(r, (CZ_SCREEN_W - tw) * 0.5f, 62, title, 3.0f, 110, 235, 115, 255);
            const char *sub = "R36S Edition - Native C11 + GLES2";
            float sw = font_measure_width(sub, 1.0f);
            font_draw_text_shadow(r, (CZ_SCREEN_W - sw) * 0.5f, 98, sub, 1.0f, 200, 210, 225, 255);

            const char *opts[6];
            int count = 0;
            if (g_last_have_save) opts[count++] = "Continue World";
            opts[count++] = "New Survival World";
            opts[count++] = "New Creative World";
            opts[count++] = "Custom World Setup";
            opts[count++] = "Controller & Button Test";
            opts[count++] = "Quit";

            draw_panel(r, 140, 150, 360, (float)count * 34.0f + 24.0f, 220);
            for (int i = 0; i < count; i++) {
                float y = 166.0f + (float)i * 34.0f;
                bool sel = (i == ui->cursor);
                if (sel) renderer_draw_rect(r, 154, y - 5, 332, 24, 65, 115, 78, 240);
                font_draw_text_shadow(r, 170, y, opts[i], 1.5f,
                                      sel ? 255 : 205, sel ? 255 : 210, sel ? 180 : 220, 255);
            }

            const char *hint = "D-Pad/Stick: Move   A: Confirm   SELECT+START: Exit";
            float hw = font_measure_width(hint, 1.0f);
            font_draw_text_shadow(r, (CZ_SCREEN_W - hw) * 0.5f, 452, hint, 1.0f, 180, 190, 205, 255);
            break;
        }

        case SCREEN_NEW_WORLD: {
            draw_panel(r, 130, 80, 380, 270, 230);
            font_draw_text_shadow(r, 215, 96, "NEW WORLD SETUP", 2.0f, 255, 235, 130, 255);

            const char *diff_names[3] = { "Peaceful", "Normal", "Hard" };
            char lines[5][64];
            snprintf(lines[0], 64, "Game Mode:   %s", ui->new_world_mode == GAMEMODE_SURVIVAL ? "Survival" : "Creative");
            snprintf(lines[1], 64, "Difficulty:  %s", diff_names[ui->new_world_diff % 3]);
            snprintf(lines[2], 64, "World Seed:  %u", ui->new_world_seed);
            snprintf(lines[3], 64, "Create World");
            snprintf(lines[4], 64, "Back");

            for (int i = 0; i < 5; i++) {
                float y = 148.0f + (float)i * 34.0f;
                bool sel = (i == ui->cursor);
                if (sel) renderer_draw_rect(r, 146, y - 5, 348, 24, 65, 105, 135, 235);
                font_draw_text_shadow(r, 162, y, lines[i], 1.5f, sel ? 255 : 210, sel ? 255 : 215, sel ? 190 : 225, 255);
            }
            break;
        }

        case SCREEN_PAUSE: {
            draw_panel(r, 130, 54, 380, 360, 230);
            font_draw_text_shadow(r, 248, 68, "PAUSED", 2.0f, 255, 235, 130, 255);

            const char *diff_names[3] = { "Peaceful", "Normal", "Hard" };
            char lines[9][64];
            snprintf(lines[0], 64, "Resume Game");
            snprintf(lines[1], 64, "Game Mode:   %s", gs->mode == GAMEMODE_SURVIVAL ? "Survival" : "Creative");
            snprintf(lines[2], 64, "Difficulty:  %s", diff_names[gs->difficulty % 3]);
            snprintf(lines[3], 64, "Render Dist: %d chunks", gs->settings.render_distance);
            snprintf(lines[4], 64, "Sensitivity: %.1f", gs->settings.look_sensitivity);
            snprintf(lines[5], 64, "Invert Y:    %s", gs->settings.invert_y ? "ON" : "OFF");
            snprintf(lines[6], 64, "Video & Audio Settings");
            snprintf(lines[7], 64, "Save World");
            snprintf(lines[8], 64, "Save & Quit to Title");

            for (int i = 0; i < 9; i++) {
                float y = 108.0f + (float)i * 32.0f;
                bool sel = (i == ui->cursor);
                if (sel) renderer_draw_rect(r, 146, y - 4, 348, 22, 65, 115, 78, 235);
                font_draw_text_shadow(r, 162, y, lines[i], 1.3f, sel ? 255 : 210, sel ? 255 : 215, sel ? 185 : 225, 255);
            }
            break;
        }

        case SCREEN_SETTINGS: {
            draw_panel(r, 120, 44, 400, 386, 235);
            font_draw_text_shadow(r, 235, 58, "SETTINGS", 2.0f, 160, 220, 255, 255);

            char lines[10][64];
            snprintf(lines[0], 64, "Render Distance: %d chunks", gs->settings.render_distance);
            snprintf(lines[1], 64, "Resolution Scale: %.2fx", gs->settings.res_scale);
            snprintf(lines[2], 64, "Ambient Occlusion: %s", gs->settings.ao_enabled ? "ON" : "OFF");
            snprintf(lines[3], 64, "Look Sensitivity: %.1f", gs->settings.look_sensitivity);
            snprintf(lines[4], 64, "Invert Y Axis: %s", gs->settings.invert_y ? "ON" : "OFF");
            snprintf(lines[5], 64, "Show HUD: %s", gs->settings.show_hud ? "ON" : "OFF");
            snprintf(lines[6], 64, "Show Telemetry: %s", gs->settings.show_fps ? "ON" : "OFF");
            snprintf(lines[7], 64, "SFX Volume: %d%%", (int)(gs->settings.sfx_volume * 100.0f + 0.5f));
            snprintf(lines[8], 64, "Controller & Button Test");
            snprintf(lines[9], 64, "Back");

            for (int i = 0; i < 10; i++) {
                float y = 96.0f + (float)i * 31.0f;
                bool sel = (i == ui->cursor);
                if (sel) renderer_draw_rect(r, 136, y - 4, 368, 22, 65, 105, 135, 235);
                font_draw_text_shadow(r, 152, y, lines[i], 1.25f, sel ? 255 : 210, sel ? 255 : 215, sel ? 185 : 225, 255);
            }
            break;
        }

        case SCREEN_INVENTORY:
        case SCREEN_CRAFTING: {
            draw_panel(r, 24, 34, 592, 412, 235);
            font_draw_text_shadow(r, 40, 46,
                                  ui->crafting_at_table ? "CRAFTING TABLE & INVENTORY" : "INVENTORY & CRAFTING",
                                  1.5f, 255, 235, 140, 255);
            font_draw_text_shadow(r, 40, 66, "L1/R1: Switch Panel   A: Move/Craft   B/X: Close", 1.0f, 180, 195, 215, 255);

            /* Left panel: Armor + Backpack (27) + Hotbar (9) */
            const float sz = 28.0f;
            const float gap = 3.0f;
            const float lx = 38.0f;
            font_draw_text_shadow(r, lx, 88, g_focus_recipes ? "Inventory" : "> Inventory", 1.2f, 220, 235, 255, 255);

            /* Armor row (slots 36..39) */
            for (int a = 0; a < ARMOR_SLOTS; a++) {
                int idx = INV_TOTAL_SLOTS + a;
                float sx = lx + (float)a * (sz + gap);
                float sy = 108.0f;
                draw_slot_box(r, sx, sy, sz, !g_focus_recipes && ui->inv_cursor == idx, ui->inv_grabbed_slot == idx);
                draw_item_icon(r, &gs->player.inv.armor[a], sx + 2, sy + 2, sz - 4);
            }
            font_draw_text_shadow(r, lx + 132, 118, "Armor Slots", 1.0f, 165, 175, 195, 255);

            /* Backpack 3x9 (slots 9..35) */
            for (int row = 0; row < 3; row++) {
                for (int col = 0; col < 9; col++) {
                    int idx = HOTBAR_SLOTS + row * 9 + col;
                    float sx = lx + (float)col * (sz + gap);
                    float sy = 152.0f + (float)row * (sz + gap);
                    draw_slot_box(r, sx, sy, sz, !g_focus_recipes && ui->inv_cursor == idx, ui->inv_grabbed_slot == idx);
                    draw_item_icon(r, &gs->player.inv.slots[idx], sx + 2, sy + 2, sz - 4);
                }
            }

            /* Hotbar 1x9 (slots 0..8) */
            for (int col = 0; col < 9; col++) {
                float sx = lx + (float)col * (sz + gap);
                float sy = 258.0f;
                draw_slot_box(r, sx, sy, sz, !g_focus_recipes && ui->inv_cursor == col, ui->inv_grabbed_slot == col);
                draw_item_icon(r, &gs->player.inv.slots[col], sx + 2, sy + 2, sz - 4);
            }

            /* Selected item info */
            if (!g_focus_recipes) {
                ItemStack *cur = get_inv_slot_ptr(&gs->player, ui->inv_cursor);
                if (cur && cur->id != ITEM_NONE) {
                    const ItemDef *d = item_get_def(cur->id);
                    font_draw_text_shadow(r, lx, 304, d && d->name ? d->name : "Item", 1.2f, 255, 240, 170, 255);
                }
            }

            /* Right panel: Recipe Book */
            const float rx = 340.0f;
            font_draw_text_shadow(r, rx, 88, g_focus_recipes ? "> Recipe Book" : "Recipe Book", 1.2f, 170, 245, 170, 255);
            int rcount = crafting_get_recipe_count();
            int visible = 10;
            for (int i = 0; i < visible && (g_recipe_scroll + i) < rcount; i++) {
                int ridx = g_recipe_scroll + i;
                const CraftingRecipe *rec = crafting_get_recipe(ridx);
                if (!rec) continue;
                bool can = crafting_can_craft(&gs->player.inv, rec, ui->crafting_at_table);
                bool sel = g_focus_recipes && (ridx == g_recipe_cursor);
                float ry = 108.0f + (float)i * 24.0f;
                if (sel) renderer_draw_rect(r, rx - 4, ry - 2, 260, 22, 65, 115, 78, 235);
                char rline[64];
                snprintf(rline, sizeof(rline), "%s x%d%s", rec->name ? rec->name : "Recipe",
                         rec->output_count, rec->requires_table ? " [T]" : "");
                font_draw_text_shadow(r, rx, ry + 3, rline, 1.0f,
                                      can ? 150 : 125, can ? 255 : 130, can ? 150 : 140, 255);
            }

            /* Ingredients preview for highlighted recipe */
            if (rcount > 0 && g_recipe_cursor < rcount) {
                const CraftingRecipe *rec = crafting_get_recipe(g_recipe_cursor);
                if (rec) {
                    renderer_draw_rect(r, rx - 4, 356, 260, 72, 14, 16, 20, 220);
                    font_draw_text_shadow(r, rx, 362, "Ingredients:", 1.0f, 220, 220, 235, 255);
                    for (int k = 0; k < rec->num_ingredients && k < MAX_RECIPE_INGREDIENTS; k++) {
                        const ItemDef *id_def = item_get_def(rec->ingredients[k].item);
                        int have = inventory_count_item(&gs->player.inv, rec->ingredients[k].item);
                        char ing[64];
                        snprintf(ing, sizeof(ing), "- %s (%d/%d)",
                                 (id_def && id_def->name) ? id_def->name : "?",
                                 have, rec->ingredients[k].count);
                        bool ok = (have >= rec->ingredients[k].count);
                        font_draw_text_shadow(r, rx + 4, 376.0f + (float)k * 12.0f, ing, 1.0f,
                                              ok ? 140 : 240, ok ? 245 : 120, ok ? 140 : 120, 255);
                    }
                }
            }
            break;
        }

        case SCREEN_FURNACE: {
            draw_panel(r, 120, 54, 400, 360, 235);
            font_draw_text_shadow(r, 255, 68, "FURNACE", 1.8f, 255, 190, 110, 255);
            BlockEntity *be = world_get_block_entity(gs->world, ui->open_be_x, ui->open_be_y, ui->open_be_z);
            const float sz = 32.0f;
            if (be && be->type == BE_FURNACE) {
                draw_slot_box(r, 200, 106, sz, ui->inv_cursor == 0, ui->inv_grabbed_slot == 0);
                draw_item_icon(r, &be->data.furnace.input, 202, 108, sz - 4);
                font_draw_text_shadow(r, 152, 116, "Input", 1.0f, 210, 215, 225, 255);

                draw_slot_box(r, 200, 154, sz, ui->inv_cursor == 1, ui->inv_grabbed_slot == 1);
                draw_item_icon(r, &be->data.furnace.fuel, 202, 156, sz - 4);
                font_draw_text_shadow(r, 156, 164, "Fuel", 1.0f, 210, 215, 225, 255);

                /* Progress flame & arrow */
                float burn_f = be->data.furnace.burn_max > 0
                    ? (float)be->data.furnace.burn_ticks / (float)be->data.furnace.burn_max : 0.0f;
                float cook_f = be->data.furnace.cook_max > 0
                    ? (float)be->data.furnace.cook_ticks / (float)be->data.furnace.cook_max : 0.0f;
                renderer_draw_rect(r, 256, 158, 22, 22, 30, 25, 20, 220);
                if (burn_f > 0.0f) {
                    renderer_draw_rect(r, 258, 178 - 18.0f * burn_f, 18, 18.0f * burn_f, 255, 130, 35, 255);
                }
                renderer_draw_rect(r, 256, 118, 44, 8, 35, 38, 44, 220);
                if (cook_f > 0.0f) {
                    renderer_draw_rect(r, 256, 118, 44.0f * cook_f, 8, 120, 235, 130, 255);
                }

                draw_slot_box(r, 320, 106, sz, ui->inv_cursor == 2, ui->inv_grabbed_slot == 2);
                draw_item_icon(r, &be->data.furnace.output, 322, 108, sz - 4);
                font_draw_text_shadow(r, 360, 116, "Output", 1.0f, 210, 215, 225, 255);
            }

            /* Player inventory */
            for (int row = 0; row < 4; row++) {
                for (int col = 0; col < 9; col++) {
                    int inv_idx = (row == 3) ? col : (HOTBAR_SLOTS + row * 9 + col);
                    int cur_idx = 3 + inv_idx;
                    float sx = 156.0f + (float)col * 36.0f;
                    float sy = 216.0f + (float)row * 38.0f;
                    draw_slot_box(r, sx, sy, sz, ui->inv_cursor == cur_idx, ui->inv_grabbed_slot == cur_idx);
                    draw_item_icon(r, &gs->player.inv.slots[inv_idx], sx + 2, sy + 2, sz - 4);
                }
            }
            break;
        }

        case SCREEN_CHEST: {
            draw_panel(r, 120, 34, 400, 412, 235);
            font_draw_text_shadow(r, 275, 48, "CHEST", 1.8f, 240, 200, 120, 255);
            BlockEntity *be = world_get_block_entity(gs->world, ui->open_be_x, ui->open_be_y, ui->open_be_z);
            const float sz = 30.0f;
            if (be && be->type == BE_CHEST) {
                for (int row = 0; row < 3; row++) {
                    for (int col = 0; col < 9; col++) {
                        int idx = row * 9 + col;
                        float sx = 160.0f + (float)col * 35.0f;
                        float sy = 80.0f + (float)row * 35.0f;
                        draw_slot_box(r, sx, sy, sz, ui->inv_cursor == idx, ui->inv_grabbed_slot == idx);
                        draw_item_icon(r, &be->data.chest.slots[idx], sx + 2, sy + 2, sz - 4);
                    }
                }
            }
            font_draw_text_shadow(r, 160, 198, "Inventory", 1.2f, 200, 210, 225, 255);
            for (int row = 0; row < 4; row++) {
                for (int col = 0; col < 9; col++) {
                    int inv_idx = (row == 3) ? col : (HOTBAR_SLOTS + row * 9 + col);
                    int cur_idx = CHEST_SLOTS + inv_idx;
                    float sx = 160.0f + (float)col * 35.0f;
                    float sy = 218.0f + (float)row * 36.0f + (row == 3 ? 8.0f : 0.0f);
                    draw_slot_box(r, sx, sy, sz, ui->inv_cursor == cur_idx, ui->inv_grabbed_slot == cur_idx);
                    draw_item_icon(r, &gs->player.inv.slots[inv_idx], sx + 2, sy + 2, sz - 4);
                }
            }
            break;
        }

        case SCREEN_CREATIVE_CATALOG: {
            draw_panel(r, 90, 44, 460, 380, 235);
            font_draw_text_shadow(r, 195, 58, "CREATIVE CATALOG", 1.8f, 130, 235, 255, 255);
            font_draw_text_shadow(r, 130, 82, "A: Put in Selected Hotbar Slot   B/X: Close", 1.0f, 190, 200, 215, 255);

            int valid_items[ITEM_COUNT];
            int nvalid = 0;
            for (int i = 1; i < ITEM_COUNT; i++) {
                const ItemDef *d = item_get_def((ItemId)i);
                if (d && d->name && d->id != ITEM_NONE) {
                    valid_items[nvalid++] = i;
                }
            }
            const float sz = 36.0f;
            for (int r_i = 0; r_i < 5; r_i++) {
                for (int c_i = 0; c_i < 9; c_i++) {
                    int idx = (g_catalog_scroll + r_i) * 9 + c_i;
                    if (idx >= nvalid) break;
                    float sx = 138.0f + (float)c_i * 42.0f;
                    float sy = 112.0f + (float)r_i * 44.0f;
                    draw_slot_box(r, sx, sy, sz, idx == g_catalog_cursor, false);
                    ItemStack tmp = { (ItemId)valid_items[idx], 1, 0 };
                    draw_item_icon(r, &tmp, sx + 3, sy + 3, sz - 6);
                }
            }
            if (nvalid > 0 && g_catalog_cursor < nvalid) {
                const ItemDef *d = item_get_def((ItemId)valid_items[g_catalog_cursor]);
                if (d && d->name) {
                    font_draw_text_shadow(r, 138, 354, d->name, 1.5f, 255, 240, 150, 255);
                }
            }
            break;
        }

        case SCREEN_GAMEOVER: {
            renderer_draw_rect(r, 0, 0, CZ_SCREEN_W, CZ_SCREEN_H, 165, 20, 20, 145);
            const char *msg = "YOU DIED!";
            float mw = font_measure_width(msg, 3.0f);
            font_draw_text_shadow(r, (CZ_SCREEN_W - mw) * 0.5f, 150, msg, 3.0f, 255, 95, 95, 255);

            const char *sub1 = "Press A to Respawn";
            float s1w = font_measure_width(sub1, 1.5f);
            font_draw_text_shadow(r, (CZ_SCREEN_W - s1w) * 0.5f, 240, sub1, 1.5f, 255, 255, 255, 255);

            const char *sub2 = "Press B for Title Screen";
            float s2w = font_measure_width(sub2, 1.5f);
            font_draw_text_shadow(r, (CZ_SCREEN_W - s2w) * 0.5f, 276, sub2, 1.5f, 210, 210, 220, 255);
            break;
        }

        case SCREEN_BUTTON_TEST: {
            draw_panel(r, 24, 24, 592, 432, 240);
            font_draw_text_shadow(r, 40, 38, "R36S CONTROLLER & BUTTON TEST", 1.5f, 130, 235, 255, 255);
            font_draw_text_shadow(r, 40, 58, "Press START to return", 1.0f, 200, 210, 220, 255);

            char info[128];
            snprintf(info, sizeof(info), "Device: %s (GUID: %s)", gs->input.controller_name, gs->input.controller_guid);
            font_draw_text_shadow(r, 40, 78, info, 1.0f, 245, 235, 150, 255);

            snprintf(info, sizeof(info), "Left Stick: (%.2f, %.2f)   Right Stick: (%.2f, %.2f)",
                     gs->input.lx, gs->input.ly, gs->input.rx, gs->input.ry);
            font_draw_text_shadow(r, 40, 96, info, 1.0f, 200, 245, 200, 255);

            static const char *act_names[ACT_COUNT] = {
                "A", "B", "X", "Y", "L1", "R1", "L2", "R2",
                "UP", "DOWN", "LEFT", "RIGHT", "SELECT(12)", "START(13)", "L3(14)", "R3(15)"
            };
            for (int i = 0; i < ACT_COUNT; i++) {
                int col = i % 4;
                int row = i / 4;
                float bx = 40.0f + (float)col * 140.0f;
                float by = 126.0f + (float)row * 30.0f;
                bool d = gs->input.down[i];
                renderer_draw_rect(r, bx, by, 130, 22, d ? 65 : 36, d ? 190 : 40, d ? 85 : 48, 240);
                font_draw_text_shadow(r, bx + 8, by + 7, act_names[i], 1.0f, 255, 255, 255, 255);
            }

            font_draw_text_shadow(r, 40, 262, "Recent Raw Events:", 1.2f, 200, 220, 245, 255);
            for (int i = 0; i < gs->input.last_event_count && i < 8; i++) {
                font_draw_text_shadow(r, 48, 282.0f + (float)i * 16.0f, gs->input.last_events[i], 1.0f, 210, 215, 225, 255);
            }
            break;
        }

        default:
            break;
    }
}
