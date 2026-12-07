#include "core/game.h"
#include "core/render_api.h"
#include "core/ui_input_audio_api.h"
#include "core/gameplay_api.h"
#include "core/mobs_api.h"
#include <stdio.h>
#include <string.h>

static int g_last_hotbar = -1;
static ItemId g_last_held_id = ITEM_NONE;
static float g_item_popup_timer = 0.0f;
static char g_item_popup_name[48];

static void draw_slot_item_icon(Renderer *r, const ItemStack *st, float x, float y, float size) {
    if (!st || st->id == ITEM_NONE || st->count == 0) return;
    const ItemDef *def = item_get_def(st->id);
    if (!def) return;

    if (def->icon_tile > 0) {
        renderer_draw_atlas_tile(r, x, y, size, size, def->icon_tile, 255, 255, 255, 255);
    } else {
        /* Distinct fallback color by category/tier */
        uint8_t cr = 200, cg = 200, cb = 200;
        if (def->tool_type != TOOL_NONE) {
            switch (def->tool_tier) {
                case TIER_WOOD:    cr = 156; cg = 116; cb = 70; break;
                case TIER_STONE:   cr = 140; cg = 140; cb = 145; break;
                case TIER_IRON:    cr = 215; cg = 215; cb = 222; break;
                case TIER_GOLD:    cr = 245; cg = 210; cb = 60; break;
                case TIER_DIAMOND: cr = 85;  cg = 230; cb = 225; break;
                default: break;
            }
            renderer_draw_rect(r, x + 4, y + 4, size - 8, size - 8, cr, cg, cb, 255);
            renderer_draw_rect(r, x + 6, y + 10, 4, size - 12, 110, 75, 42, 255);
        } else if (def->food_hunger > 0) {
            renderer_draw_rect(r, x + 4, y + 6, size - 8, size - 10, 210, 95, 70, 255);
        } else if (def->armor_slot != ARMOR_NONE) {
            renderer_draw_rect(r, x + 4, y + 4, size - 8, size - 8, 175, 195, 220, 255);
        } else {
            renderer_draw_rect(r, x + 4, y + 4, size - 8, size - 8, cr, cg, cb, 255);
        }
    }
}

static void draw_heart(Renderer *r, float x, float y, int state) {
    /* state: 0=empty, 1=half, 2=full */
    renderer_draw_rect(r, x + 1, y, 3, 2, 20, 20, 24, 220);
    renderer_draw_rect(r, x + 5, y, 3, 2, 20, 20, 24, 220);
    renderer_draw_rect(r, x, y + 2, 9, 3, 20, 20, 24, 220);
    renderer_draw_rect(r, x + 1, y + 5, 7, 2, 20, 20, 24, 220);
    renderer_draw_rect(r, x + 3, y + 7, 3, 2, 20, 20, 24, 220);

    if (state == 0) {
        renderer_draw_rect(r, x + 1, y + 2, 7, 3, 55, 25, 28, 180);
        return;
    }
    /* Left half */
    renderer_draw_rect(r, x + 1, y + 1, 3, 2, 225, 36, 44, 255);
    renderer_draw_rect(r, x + 1, y + 2, 4, 3, 225, 36, 44, 255);
    renderer_draw_rect(r, x + 2, y + 5, 3, 2, 205, 28, 36, 255);
    renderer_draw_rect(r, x + 4, y + 7, 1, 1, 180, 20, 28, 255);
    /* Highlight */
    renderer_draw_rect(r, x + 2, y + 2, 1, 1, 255, 175, 175, 255);

    if (state == 2) {
        renderer_draw_rect(r, x + 5, y + 1, 3, 2, 225, 36, 44, 255);
        renderer_draw_rect(r, x + 5, y + 2, 3, 3, 225, 36, 44, 255);
        renderer_draw_rect(r, x + 5, y + 5, 2, 2, 205, 28, 36, 255);
    }
}

static void draw_hunger_shank(Renderer *r, float x, float y, int state) {
    /* state: 0=empty, 1=half, 2=full */
    renderer_draw_rect(r, x, y + 1, 9, 7, 24, 18, 14, 220);
    if (state == 0) {
        renderer_draw_rect(r, x + 1, y + 2, 7, 5, 65, 48, 36, 180);
        return;
    }
    renderer_draw_rect(r, x + 1, y + 2, 4, 5, 196, 124, 62, 255);
    renderer_draw_rect(r, x + 2, y + 2, 2, 2, 230, 165, 95, 255);
    if (state == 2) {
        renderer_draw_rect(r, x + 5, y + 2, 3, 4, 178, 108, 52, 255);
        renderer_draw_rect(r, x + 6, y + 6, 2, 2, 230, 220, 200, 255);
    }
}

static void draw_armor_icon(Renderer *r, float x, float y, int state) {
    renderer_draw_rect(r, x + 1, y, 7, 8, 20, 22, 26, 220);
    if (state == 0) {
        renderer_draw_rect(r, x + 2, y + 1, 5, 6, 60, 64, 72, 180);
        return;
    }
    renderer_draw_rect(r, x + 2, y + 1, 3, 6, 195, 205, 220, 255);
    if (state == 2) {
        renderer_draw_rect(r, x + 5, y + 1, 2, 6, 165, 175, 192, 255);
    }
}

static void draw_bubble(Renderer *r, float x, float y, bool full) {
    if (!full) {
        renderer_draw_rect(r, x + 2, y + 2, 4, 4, 90, 170, 255, 90);
        return;
    }
    renderer_draw_rect(r, x + 1, y + 1, 7, 7, 40, 140, 240, 230);
    renderer_draw_rect(r, x + 2, y + 2, 5, 5, 110, 200, 255, 240);
    renderer_draw_rect(r, x + 2, y + 2, 2, 2, 240, 250, 255, 255);
}

static const char *time_phase_name(float tod) {
    if (tod < 0.12f) return "Dawn";
    if (tod < 0.45f) return "Day";
    if (tod < 0.58f) return "Sunset";
    if (tod < 0.90f) return "Night";
    return "Dawn";
}

void hud_render(GameState *gs) {
    if (!gs || !gs->renderer || !gs->world) return;
    if (gs->ui.screen != SCREEN_PLAYING) return;

    Renderer *r = gs->renderer;
    Player *p = &gs->player;

    /* Underwater / Lava screen tint */
    if (p->in_lava) {
        renderer_draw_rect(r, 0, 0, CZ_SCREEN_W, CZ_SCREEN_H, 230, 75, 15, 120);
    } else if (p->head_underwater) {
        renderer_draw_rect(r, 0, 0, CZ_SCREEN_W, CZ_SCREEN_H, 22, 70, 185, 95);
    }

    /* Damage red vignette flash */
    if (p->hurt_flash > 0.0f) {
        float alpha = cz_clampf(p->hurt_flash * 2.5f, 0.0f, 1.0f);
        uint8_t a = (uint8_t)(alpha * 150.0f);
        renderer_draw_rect(r, 0, 0, CZ_SCREEN_W, 28, 220, 20, 20, a);
        renderer_draw_rect(r, 0, CZ_SCREEN_H - 28, CZ_SCREEN_W, 28, 220, 20, 20, a);
        renderer_draw_rect(r, 0, 28, 28, CZ_SCREEN_H - 56, 220, 20, 20, a);
        renderer_draw_rect(r, CZ_SCREEN_W - 28, 28, 28, CZ_SCREEN_H - 56, 220, 20, 20, a);
    }

    /* Center crosshair */
    float cx = CZ_SCREEN_W * 0.5f;
    float cy = CZ_SCREEN_H * 0.5f;
    renderer_draw_rect(r, cx - 7, cy - 1, 14, 2, 20, 20, 20, 140);
    renderer_draw_rect(r, cx - 1, cy - 7, 2, 14, 20, 20, 20, 140);
    renderer_draw_rect(r, cx - 6, cy - 1, 12, 2, 255, 255, 255, 220);
    renderer_draw_rect(r, cx - 1, cy - 6, 2, 12, 255, 255, 255, 220);

    /* Block breaking progress bar under crosshair */
    if (p->breaking && p->break_time_needed > 0.0f) {
        float frac = cz_clampf(p->break_progress / p->break_time_needed, 0.0f, 1.0f);
        renderer_draw_rect(r, cx - 22, cy + 12, 44, 5, 16, 16, 20, 200);
        renderer_draw_rect(r, cx - 21, cy + 13, 42.0f * frac, 3, 240, 210, 80, 240);
    }

    /* Hotbar geometry */
    const float slot_sz = 34.0f;
    const float slot_gap = 2.0f;
    const float hb_w = HOTBAR_SLOTS * slot_sz + (HOTBAR_SLOTS - 1) * slot_gap;
    const float hb_x = (CZ_SCREEN_W - hb_w) * 0.5f;
    const float hb_y = CZ_SCREEN_H - 42.0f;

    /* Item name popup tracking */
    ItemStack *held = &p->inv.slots[p->inv.selected_hotbar];
    if (p->inv.selected_hotbar != g_last_hotbar || held->id != g_last_held_id) {
        g_last_hotbar = p->inv.selected_hotbar;
        g_last_held_id = held->id;
        if (held->id != ITEM_NONE && held->count > 0) {
            const ItemDef *def = item_get_def(held->id);
            snprintf(g_item_popup_name, sizeof(g_item_popup_name), "%s",
                     (def && def->name) ? def->name : "Item");
            g_item_popup_timer = 2.0f;
        } else {
            g_item_popup_timer = 0.0f;
        }
    } else if (g_item_popup_timer > 0.0f) {
        g_item_popup_timer -= gs->dt;
        if (g_item_popup_timer < 0.0f) g_item_popup_timer = 0.0f;
    }

    /* Survival bars above hotbar */
    if (gs->mode == GAMEMODE_SURVIVAL) {
        /* XP bar */
        float xp_y = hb_y - 9.0f;
        renderer_draw_rect(r, hb_x, xp_y, hb_w, 5.0f, 16, 16, 20, 210);
        float xp_fill = cz_clampf(p->xp_progress, 0.0f, 1.0f);
        if (xp_fill > 0.0f) {
            renderer_draw_rect(r, hb_x + 1, xp_y + 1, (hb_w - 2.0f) * xp_fill, 3.0f, 128, 255, 64, 245);
        }
        if (p->xp_level > 0) {
            char lvl[16];
            snprintf(lvl, sizeof(lvl), "%d", p->xp_level);
            float lw = font_measure_width(lvl, 1.0f);
            font_draw_text_shadow(r, (CZ_SCREEN_W - lw) * 0.5f, xp_y - 9.0f, lvl, 1.0f, 140, 255, 80, 255);
        }

        /* 10 Hearts (left side) */
        float bar_y = hb_y - 22.0f;
        int hp = (int)ceilf(p->health);
        for (int i = 0; i < 10; i++) {
            int rem = hp - i * 2;
            int st = (rem >= 2) ? 2 : (rem == 1 ? 1 : 0);
            draw_heart(r, hb_x + (float)i * 10.0f, bar_y, st);
        }

        /* 10 Hunger shanks (right side, right-to-left) */
        int hg = (int)ceilf(p->hunger);
        for (int i = 0; i < 10; i++) {
            int rem = hg - i * 2;
            int st = (rem >= 2) ? 2 : (rem == 1 ? 1 : 0);
            float sx = hb_x + hb_w - (float)(i + 1) * 10.0f;
            draw_hunger_shank(r, sx, bar_y, st);
        }

        /* Armor icons (above hearts if > 0) */
        int armor_def = player_get_armor_defense(p);
        if (armor_def > 0) {
            float ay = bar_y - 11.0f;
            for (int i = 0; i < 10; i++) {
                int rem = armor_def - i * 2;
                int st = (rem >= 2) ? 2 : (rem == 1 ? 1 : 0);
                draw_armor_icon(r, hb_x + (float)i * 10.0f, ay, st);
            }
        }

        /* Oxygen bubbles (above hunger if underwater or air < 10) */
        if (p->head_underwater || p->air < 9.9f) {
            float oy = bar_y - 11.0f;
            int bubbles = (int)ceilf(p->air);
            for (int i = 0; i < 10; i++) {
                float bx = hb_x + hb_w - (float)(i + 1) * 10.0f;
                draw_bubble(r, bx, oy, i < bubbles);
            }
        }
    }

    /* Fading item name popup */
    if (g_item_popup_timer > 0.0f && g_item_popup_name[0]) {
        float fade = cz_clampf(g_item_popup_timer / 0.5f, 0.0f, 1.0f);
        uint8_t a = (uint8_t)(fade * 255.0f);
        float pw = font_measure_width(g_item_popup_name, 1.0f);
        float py = (gs->mode == GAMEMODE_SURVIVAL) ? (hb_y - 44.0f) : (hb_y - 22.0f);
        font_draw_text_shadow(r, (CZ_SCREEN_W - pw) * 0.5f, py, g_item_popup_name, 1.0f, 255, 255, 255, a);
    }

    /* Hotbar background & slots */
    renderer_draw_rect(r, hb_x - 3, hb_y - 3, hb_w + 6, slot_sz + 6, 12, 12, 16, 190);
    for (int i = 0; i < HOTBAR_SLOTS; i++) {
        float sx = hb_x + (float)i * (slot_sz + slot_gap);
        bool sel = (i == p->inv.selected_hotbar);

        if (sel) {
            renderer_draw_rect(r, sx - 2, hb_y - 2, slot_sz + 4, slot_sz + 4, 245, 245, 245, 255);
            renderer_draw_rect(r, sx, hb_y, slot_sz, slot_sz, 48, 52, 60, 235);
        } else {
            renderer_draw_rect(r, sx, hb_y, slot_sz, slot_sz, 28, 30, 36, 215);
        }

        const ItemStack *st = &p->inv.slots[i];
        if (st->id != ITEM_NONE && st->count > 0) {
            draw_slot_item_icon(r, st, sx + 5, hb_y + 4, slot_sz - 10);

            if (st->count > 1) {
                char cnt[8];
                snprintf(cnt, sizeof(cnt), "%d", st->count);
                float cw = font_measure_width(cnt, 1.0f);
                font_draw_text_shadow(r, sx + slot_sz - cw - 2, hb_y + slot_sz - 10, cnt, 1.0f, 255, 255, 255, 255);
            }

            const ItemDef *def = item_get_def(st->id);
            if (def && def->max_durability > 0 && st->durability < def->max_durability) {
                float frac = cz_clampf((float)st->durability / (float)def->max_durability, 0.0f, 1.0f);
                uint8_t dr = (uint8_t)((1.0f - frac) * 240.0f);
                uint8_t dg = (uint8_t)(frac * 235.0f);
                renderer_draw_rect(r, sx + 4, hb_y + slot_sz - 5, slot_sz - 8, 3, 12, 12, 14, 230);
                renderer_draw_rect(r, sx + 4, hb_y + slot_sz - 5, (slot_sz - 8) * frac, 2, dr, dg, 40, 255);
            }
        }
    }

    /* Top-left live telemetry (toggleable with SELECT / F3) */
    if (gs->settings.show_fps) {
        BiomeId biome = world_get_biome(gs->world, cz_floori(p->x), cz_floori(p->z));
        int active_mobs = 0;
        for (int i = 0; i < MAX_MOBS; i++) {
            if (gs->mobs[i].active) active_mobs++;
        }
        int total_mins = (int)(gs->world->time_of_day * 24.0f * 60.0f) + 360; /* 0.0 = 06:00 */
        int hh = (total_mins / 60) % 24;
        int mm = total_mins % 60;

        char line1[64], line2[64], line3[64];
        snprintf(line1, sizeof(line1), "FPS: %.0f | %s | Mobs: %d",
                 gs->fps, gs->mode == GAMEMODE_SURVIVAL ? "Survival" : "Creative", active_mobs);
        snprintf(line2, sizeof(line2), "XYZ: %.1f / %.1f / %.1f", p->x, p->y, p->z);
        snprintf(line3, sizeof(line3), "Biome: %s | %s (%02d:%02d)",
                 biome_get_name(biome), time_phase_name(gs->world->time_of_day), hh, mm);

        renderer_draw_rect(r, 6, 6, 276, 38, 12, 14, 18, 155);
        font_draw_text_shadow(r, 10, 10, line1, 1.0f, 240, 240, 245, 255);
        font_draw_text_shadow(r, 10, 21, line2, 1.0f, 210, 225, 240, 255);
        font_draw_text_shadow(r, 10, 32, line3, 1.0f, 200, 235, 190, 255);
    }

    /* Toast notification */
    if (gs->ui.toast_timer > 0.0f && gs->ui.toast_text[0]) {
        float tw = font_measure_width(gs->ui.toast_text, 1.0f);
        float tx = (CZ_SCREEN_W - tw) * 0.5f;
        renderer_draw_rect(r, tx - 10, 14, tw + 20, 18, 16, 18, 24, 210);
        font_draw_text_shadow(r, tx, 19, gs->ui.toast_text, 1.0f, 255, 235, 130, 255);
    }
}
