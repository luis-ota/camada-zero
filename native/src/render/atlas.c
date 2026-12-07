#include "core/render_api.h"
#include <string.h>

/* Deterministic integer hash for procedural pixel-art noise */
static inline uint32_t px_hash(uint32_t x, uint32_t y, uint32_t seed) {
    uint32_t h = x * 374761393u + y * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static inline uint8_t clamp_u8(int v) {
    return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static inline void set_px(uint8_t *rgba, int tile, int x, int y,
                          uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    int tx = (tile % ATLAS_COLS) * ATLAS_TILE_PX + x;
    int ty = (tile / ATLAS_COLS) * ATLAS_TILE_PX + y;
    int idx = (ty * ATLAS_W + tx) * 4;
    rgba[idx + 0] = r;
    rgba[idx + 1] = g;
    rgba[idx + 2] = b;
    rgba[idx + 3] = a;
}

static void fill_tile(uint8_t *rgba, int tile, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            set_px(rgba, tile, x, y, r, g, b, a);
        }
    }
}

static void paint_noise(uint8_t *rgba, int tile, uint32_t seed,
                        int r, int g, int b, int vary, uint8_t a) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, seed) % (uint32_t)(vary * 2 + 1)) - vary;
            set_px(rgba, tile, x, y, clamp_u8(r + n), clamp_u8(g + n), clamp_u8(b + n), a);
        }
    }
}

static void paint_ore(uint8_t *rgba, int tile, uint32_t seed,
                      uint8_t or_r, uint8_t or_g, uint8_t or_b) {
    paint_noise(rgba, tile, 104, 125, 125, 125, 14, 255);
    static const int pts[10][2] = {
        {3,3},{4,3},{3,4},{10,4},{11,4},{11,5},{5,10},{6,10},{5,11},{12,11}
    };
    for (int i = 0; i < 10; i++) {
        int px = (pts[i][0] + (int)(px_hash((uint32_t)i, 0, seed) % 2)) & 15;
        int py = (pts[i][1] + (int)(px_hash(0, (uint32_t)i, seed) % 2)) & 15;
        set_px(rgba, tile, px, py, or_r, or_g, or_b, 255);
        if (px + 1 < 16) {
            set_px(rgba, tile, px + 1, py, clamp_u8(or_r - 20), clamp_u8(or_g - 20), clamp_u8(or_b - 20), 255);
        }
    }
}

static void paint_mineral_block(uint8_t *rgba, int tile, uint8_t r, uint8_t g, uint8_t b) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int edge = (x == 0 || y == 0 || x == 15 || y == 15);
            int inner = (x == 1 || y == 1 || x == 14 || y == 14);
            int shine = (x == 2 && y >= 2 && y <= 6) || (y == 2 && x >= 2 && x <= 6);
            int delta = edge ? -45 : (inner ? 18 : (shine ? 42 : 0));
            set_px(rgba, tile, x, y, clamp_u8(r + delta), clamp_u8(g + delta), clamp_u8(b + delta), 255);
        }
    }
}

static void paint_planks(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b) {
    for (int y = 0; y < 16; y++) {
        int seam = (y % 4 == 0);
        for (int x = 0; x < 16; x++) {
            int v_seam = ((y / 4) % 2 == 0) ? (x == 0) : (x == 8);
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, seed) % 13) - 6;
            int d = (seam || v_seam) ? -32 : n;
            set_px(rgba, tile, x, y, clamp_u8(r + d), clamp_u8(g + d), clamp_u8(b + d), 255);
        }
    }
}

static void paint_log_top(uint8_t *rgba, int tile, int bark_r, int bark_g, int bark_b,
                          int wood_r, int wood_g, int wood_b) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            if (x == 0 || y == 0 || x == 15 || y == 15) {
                set_px(rgba, tile, x, y, (uint8_t)bark_r, (uint8_t)bark_g, (uint8_t)bark_b, 255);
            } else {
                int dx = x < 8 ? 7 - x : x - 8;
                int dy = y < 8 ? 7 - y : y - 8;
                int ring = (dx > dy ? dx : dy);
                int d = (ring % 2 == 0) ? 10 : -12;
                set_px(rgba, tile, x, y, clamp_u8(wood_r + d), clamp_u8(wood_g + d), clamp_u8(wood_b + d), 255);
            }
        }
    }
}

static void paint_log_side(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b, bool birch) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)(y / 2), seed) % 21) - 10;
            if (birch) {
                bool spot = (px_hash((uint32_t)(x / 2), (uint32_t)y, seed + 7) % 11) == 0;
                if (spot) {
                    set_px(rgba, tile, x, y, 52, 50, 48, 255);
                } else {
                    set_px(rgba, tile, x, y, clamp_u8(232 + n / 2), clamp_u8(228 + n / 2), clamp_u8(218 + n / 2), 255);
                }
            } else {
                int streak = (x % 3 == 0) ? -14 : 6;
                set_px(rgba, tile, x, y, clamp_u8(r + n + streak), clamp_u8(g + n + streak), clamp_u8(b + n + streak), 255);
            }
        }
    }
}

static void paint_leaves(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)y, seed);
            if ((h % 5) == 0) {
                set_px(rgba, tile, x, y, 0, 0, 0, 0);
            } else {
                int d = (int)(h % 35) - 17;
                set_px(rgba, tile, x, y, clamp_u8(r + d), clamp_u8(g + d), clamp_u8(b + d), 255);
            }
        }
    }
}

static void paint_wool(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, seed) % 19) - 9;
            int weave = ((x + y) % 2 == 0) ? 5 : -5;
            set_px(rgba, tile, x, y, clamp_u8(r + n + weave), clamp_u8(g + n + weave), clamp_u8(b + n + weave), 255);
        }
    }
}

static void paint_tool_icon(uint8_t *rgba, int tile, int kind,
                            uint8_t hr, uint8_t hg, uint8_t hb) {
    fill_tile(rgba, tile, 0, 0, 0, 0);
    /* Wooden handle diagonal */
    for (int i = 2; i <= 10; i++) {
        set_px(rgba, tile, i, 15 - i, 118, 82, 42, 255);
        if (i > 2 && i < 10) {
            set_px(rgba, tile, i - 1, 15 - i, 96, 65, 32, 255);
        }
    }
    if (kind == 0) {
        /* Pickaxe */
        for (int x = 6; x <= 13; x++) set_px(rgba, tile, x, 2, hr, hg, hb, 255);
        for (int y = 2; y <= 9; y++) set_px(rgba, tile, 13, y, hr, hg, hb, 255);
        set_px(rgba, tile, 11, 3, hr, hg, hb, 255);
        set_px(rgba, tile, 12, 3, hr, hg, hb, 255);
        set_px(rgba, tile, 12, 4, hr, hg, hb, 255);
    } else if (kind == 1) {
        /* Axe */
        for (int y = 2; y <= 7; y++) {
            for (int x = 9; x <= 13; x++) {
                if (x + y >= 12) set_px(rgba, tile, x, y, hr, hg, hb, 255);
            }
        }
    } else if (kind == 2) {
        /* Shovel */
        for (int y = 2; y <= 5; y++) {
            for (int x = 10; x <= 13; x++) {
                set_px(rgba, tile, x, y, hr, hg, hb, 255);
            }
        }
    } else if (kind == 3) {
        /* Sword */
        for (int i = 2; i <= 5; i++) set_px(rgba, tile, i, 15 - i, 118, 82, 42, 255);
        set_px(rgba, tile, 5, 8, 90, 90, 90, 255);
        set_px(rgba, tile, 7, 10, 90, 90, 90, 255);
        for (int i = 6; i <= 13; i++) {
            set_px(rgba, tile, i, 15 - i, hr, hg, hb, 255);
            set_px(rgba, tile, i - 1, 15 - i, clamp_u8(hr + 25), clamp_u8(hg + 25), clamp_u8(hb + 25), 255);
        }
    } else {
        /* Hoe */
        for (int x = 7; x <= 13; x++) set_px(rgba, tile, x, 2, hr, hg, hb, 255);
        set_px(rgba, tile, 13, 3, hr, hg, hb, 255);
        set_px(rgba, tile, 12, 3, hr, hg, hb, 255);
    }
}

static void paint_armor_icon(uint8_t *rgba, int tile, int slot,
                             uint8_t r, uint8_t g, uint8_t b) {
    fill_tile(rgba, tile, 0, 0, 0, 0);
    if (slot == 0) {
        /* Helmet */
        for (int y = 4; y <= 11; y++) {
            for (int x = 3; x <= 12; x++) {
                if (y >= 8 && x >= 5 && x <= 10) continue;
                set_px(rgba, tile, x, y, r, g, b, 255);
            }
        }
    } else if (slot == 1) {
        /* Chestplate */
        for (int y = 3; y <= 13; y++) {
            for (int x = 2; x <= 13; x++) {
                if (y > 7 && (x < 4 || x > 11)) continue;
                if (y == 3 && x >= 6 && x <= 9) continue;
                set_px(rgba, tile, x, y, r, g, b, 255);
            }
        }
    } else if (slot == 2) {
        /* Leggings */
        for (int y = 3; y <= 13; y++) {
            for (int x = 4; x <= 11; x++) {
                if (y >= 7 && x >= 7 && x <= 8) continue;
                set_px(rgba, tile, x, y, r, g, b, 255);
            }
        }
    } else {
        /* Boots */
        for (int y = 7; y <= 13; y++) {
            for (int x = 2; x <= 6; x++) set_px(rgba, tile, x, y, r, g, b, 255);
            for (int x = 9; x <= 13; x++) set_px(rgba, tile, x, y, r, g, b, 255);
        }
    }
}

void atlas_generate_rgba(uint8_t *out_rgba) {
    memset(out_rgba, 0, ATLAS_W * ATLAS_H * 4);

    /* 0: Solid White */
    fill_tile(out_rgba, 0, 255, 255, 255, 255);

    /* 1: Grass Top */
    paint_noise(out_rgba, 1, 101, 98, 172, 62, 18, 255);

    /* 2: Grass Side */
    paint_noise(out_rgba, 2, 103, 134, 96, 67, 14, 255);
    for (int x = 0; x < 16; x++) {
        int overhang = 3 + (int)(px_hash((uint32_t)x, 9, 202) % 3);
        for (int y = 0; y < overhang; y++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 101) % 24) - 12;
            set_px(out_rgba, 2, x, y, clamp_u8(94 + n), clamp_u8(168 + n), clamp_u8(60 + n), 255);
        }
    }

    /* 3: Dirt */
    paint_noise(out_rgba, 3, 103, 134, 96, 67, 14, 255);
    /* 4: Stone */
    paint_noise(out_rgba, 4, 104, 126, 126, 128, 14, 255);
    /* 5: Cobblestone */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool mortar = (y % 4 == 0) || (((y / 4) % 2 == 0) ? (x % 6 == 0) : ((x + 3) % 6 == 0));
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 105) % 20) - 10;
            int base = mortar ? 74 : 122 + n;
            set_px(out_rgba, 5, x, y, clamp_u8(base), clamp_u8(base), clamp_u8(base + 2), 255);
        }
    }
    /* 6: Bedrock */
    paint_noise(out_rgba, 6, 106, 52, 52, 54, 34, 255);
    /* 7: Sand */
    paint_noise(out_rgba, 7, 107, 224, 208, 152, 11, 255);
    /* 8: Gravel */
    paint_noise(out_rgba, 8, 108, 130, 124, 120, 26, 255);
    /* 9..11: Sandstone Top, Side, Bottom */
    paint_noise(out_rgba, 9, 109, 218, 200, 146, 10, 255);
    for (int y = 0; y < 16; y++) {
        int band = (y < 3) ? 14 : (y == 3 || y == 12) ? -18 : 0;
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 110) % 13) - 6;
            set_px(out_rgba, 10, x, y, clamp_u8(214 + band + n), clamp_u8(196 + band + n), clamp_u8(140 + band + n), 255);
        }
    }
    paint_noise(out_rgba, 11, 111, 204, 186, 132, 12, 255);
    /* 12: Clay */
    paint_noise(out_rgba, 12, 112, 158, 166, 178, 10, 255);
    /* 13: Mossy Cobblestone */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool mortar = (y % 4 == 0) || (((y / 4) % 2 == 0) ? (x % 6 == 0) : ((x + 3) % 6 == 0));
            bool moss = (px_hash((uint32_t)x, (uint32_t)y, 113) % 4) == 0;
            if (moss) {
                set_px(out_rgba, 13, x, y, 68, 116, 56, 255);
            } else {
                int base = mortar ? 74 : 118;
                set_px(out_rgba, 13, x, y, (uint8_t)base, (uint8_t)base, (uint8_t)base, 255);
            }
        }
    }
    /* 14: Obsidian */
    paint_noise(out_rgba, 14, 114, 34, 24, 52, 16, 255);
    /* 15: Snow */
    paint_noise(out_rgba, 15, 115, 244, 248, 255, 6, 255);

    /* 16..27: Logs, Planks, Leaves */
    paint_log_top(out_rgba, 16, 104, 78, 48, 184, 146, 94);
    paint_log_side(out_rgba, 17, 117, 104, 78, 48, false);
    paint_log_top(out_rgba, 18, 224, 220, 210, 198, 182, 138);
    paint_log_side(out_rgba, 19, 119, 224, 220, 210, true);
    paint_log_top(out_rgba, 20, 72, 50, 32, 142, 104, 66);
    paint_log_side(out_rgba, 21, 121, 72, 50, 32, false);

    paint_planks(out_rgba, 22, 122, 172, 132, 78);
    paint_planks(out_rgba, 23, 123, 206, 188, 136);
    paint_planks(out_rgba, 24, 124, 124, 88, 52);

    paint_leaves(out_rgba, 25, 125, 64, 144, 46);
    paint_leaves(out_rgba, 26, 126, 96, 166, 72);
    paint_leaves(out_rgba, 27, 127, 46, 102, 56);

    /* 28: Tall Grass (cutout) */
    for (int x = 1; x < 15; x += 2) {
        int h = 6 + (int)(px_hash((uint32_t)x, 1, 128) % 9);
        for (int y = 15; y >= 15 - h; y--) {
            set_px(out_rgba, 28, x, y, 76, 158, 48, 255);
            if (y > 10) set_px(out_rgba, 28, x + 1, y, 58, 128, 38, 255);
        }
    }
    /* 29: Flower Red */
    for (int y = 8; y < 16; y++) set_px(out_rgba, 29, 7, y, 54, 132, 42, 255);
    for (int y = 3; y <= 7; y++) {
        for (int x = 5; x <= 10; x++) {
            set_px(out_rgba, 29, x, y, 216, 36, 32, 255);
        }
    }
    set_px(out_rgba, 29, 7, 5, 40, 20, 20, 255);
    set_px(out_rgba, 29, 8, 5, 40, 20, 20, 255);

    /* 30: Flower Yellow */
    for (int y = 8; y < 16; y++) set_px(out_rgba, 30, 7, y, 54, 132, 42, 255);
    for (int y = 4; y <= 7; y++) {
        for (int x = 5; x <= 10; x++) {
            set_px(out_rgba, 30, x, y, 245, 214, 42, 255);
        }
    }

    /* 31: Sugar Cane */
    for (int y = 0; y < 16; y++) {
        int node = (y % 5 == 0) ? -22 : 0;
        for (int x = 4; x <= 6; x++) set_px(out_rgba, 31, x, y, clamp_u8(122 + node), clamp_u8(192 + node), clamp_u8(84 + node), 255);
        for (int x = 10; x <= 12; x++) set_px(out_rgba, 31, x, y, clamp_u8(116 + node), clamp_u8(184 + node), clamp_u8(78 + node), 255);
    }

    /* 32..37: Ores */
    paint_ore(out_rgba, 32, 201, 34, 34, 38);     /* Coal */
    paint_ore(out_rgba, 33, 202, 216, 174, 148);  /* Iron */
    paint_ore(out_rgba, 34, 203, 248, 212, 54);   /* Gold */
    paint_ore(out_rgba, 35, 204, 72, 234, 224);   /* Diamond */
    paint_ore(out_rgba, 36, 205, 224, 34, 34);    /* Redstone */
    paint_ore(out_rgba, 37, 206, 42, 86, 218);    /* Lapis */

    /* 38..41: Mineral Blocks */
    paint_mineral_block(out_rgba, 38, 42, 42, 46);
    paint_mineral_block(out_rgba, 39, 212, 214, 218);
    paint_mineral_block(out_rgba, 40, 248, 208, 52);
    paint_mineral_block(out_rgba, 41, 86, 232, 224);

    /* 42: Glass */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool border = (x == 0 || y == 0 || x == 15 || y == 15);
            bool glint = (x + y == 5 || x + y == 6) && x >= 2 && x <= 5;
            if (border) {
                set_px(out_rgba, 42, x, y, 186, 226, 236, 235);
            } else if (glint) {
                set_px(out_rgba, 42, x, y, 235, 250, 255, 200);
            } else {
                set_px(out_rgba, 42, x, y, 160, 215, 235, 36);
            }
        }
    }

    /* 43: Brick */
    for (int y = 0; y < 16; y++) {
        bool mortar_h = (y % 4 == 0);
        for (int x = 0; x < 16; x++) {
            bool mortar_v = ((y / 4) % 2 == 0) ? (x % 8 == 0) : ((x + 4) % 8 == 0);
            if (mortar_h || mortar_v) {
                set_px(out_rgba, 43, x, y, 194, 188, 178, 255);
            } else {
                int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 143) % 16) - 8;
                set_px(out_rgba, 43, x, y, clamp_u8(162 + n), clamp_u8(74 + n / 2), clamp_u8(58 + n / 2), 255);
            }
        }
    }

    /* 44: Glowstone */
    paint_noise(out_rgba, 44, 144, 236, 186, 86, 36, 255);

    /* 45: Ice */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool glint = ((x + y) % 9 == 0);
            set_px(out_rgba, 45, x, y, glint ? 210 : 148, glint ? 236 : 196, 252, 185);
        }
    }

    /* 46..47: Cactus Top & Side */
    paint_noise(out_rgba, 46, 146, 62, 134, 48, 12, 255);
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int rib = (x % 4 == 0) ? -22 : 8;
            bool spine = (x % 4 == 2 && y % 4 == 1);
            if (spine) {
                set_px(out_rgba, 47, x, y, 224, 220, 190, 255);
            } else {
                set_px(out_rgba, 47, x, y, clamp_u8(56 + rib), clamp_u8(126 + rib), clamp_u8(46 + rib), 255);
            }
        }
    }

    /* 48..49: Crafting Table Top & Side */
    paint_planks(out_rgba, 48, 148, 168, 122, 68);
    for (int i = 0; i < 16; i++) {
        set_px(out_rgba, 48, i, 5, 72, 48, 28, 255);
        set_px(out_rgba, 48, i, 10, 72, 48, 28, 255);
        set_px(out_rgba, 48, 5, i, 72, 48, 28, 255);
        set_px(out_rgba, 48, 10, i, 72, 48, 28, 255);
    }
    paint_planks(out_rgba, 49, 149, 164, 118, 66);
    for (int y = 4; y <= 11; y++) {
        set_px(out_rgba, 49, 4, y, 160, 168, 176, 255);
        set_px(out_rgba, 49, 5, y, 140, 148, 156, 255);
        set_px(out_rgba, 49, 11, y, 92, 62, 34, 255);
    }

    /* 50..52: Furnace Front, Lit Front, Side */
    paint_noise(out_rgba, 52, 152, 118, 118, 122, 12, 255);
    paint_noise(out_rgba, 50, 152, 118, 118, 122, 12, 255);
    paint_noise(out_rgba, 51, 152, 118, 118, 122, 12, 255);
    for (int y = 9; y <= 14; y++) {
        for (int x = 4; x <= 11; x++) {
            set_px(out_rgba, 50, x, y, 28, 28, 30, 255);
            uint8_t fr = (y >= 12) ? 255 : 238;
            uint8_t fg = (y >= 12) ? 210 : 122;
            set_px(out_rgba, 51, x, y, fr, fg, 28, 255);
        }
    }

    /* 53..54: Chest Front & Side */
    paint_planks(out_rgba, 54, 154, 166, 118, 58);
    paint_planks(out_rgba, 53, 154, 166, 118, 58);
    for (int i = 0; i < 16; i++) {
        set_px(out_rgba, 53, i, 0, 74, 52, 26, 255);
        set_px(out_rgba, 53, i, 15, 74, 52, 26, 255);
        set_px(out_rgba, 53, 0, i, 74, 52, 26, 255);
        set_px(out_rgba, 53, 15, i, 74, 52, 26, 255);
        set_px(out_rgba, 53, i, 5, 58, 40, 20, 255);
    }
    set_px(out_rgba, 53, 7, 4, 210, 210, 218, 255);
    set_px(out_rgba, 53, 8, 4, 210, 210, 218, 255);
    set_px(out_rgba, 53, 7, 5, 210, 210, 218, 255);
    set_px(out_rgba, 53, 8, 5, 210, 210, 218, 255);

    /* 55: Torch */
    for (int y = 6; y < 16; y++) {
        set_px(out_rgba, 55, 7, y, 134, 96, 52, 255);
        set_px(out_rgba, 55, 8, y, 116, 80, 42, 255);
    }
    for (int y = 2; y <= 5; y++) {
        for (int x = 6; x <= 9; x++) {
            uint8_t fg = (y >= 3 && x >= 7 && x <= 8) ? 245 : 165;
            set_px(out_rgba, 55, x, y, 255, fg, 36, 255);
        }
    }

    /* 56..57: TNT Top & Side */
    paint_noise(out_rgba, 56, 156, 178, 54, 46, 14, 255);
    for (int y = 0; y < 16; y++) {
        bool band = (y >= 5 && y <= 10);
        for (int x = 0; x < 16; x++) {
            if (band) {
                set_px(out_rgba, 57, x, y, 236, 234, 228, 255);
            } else {
                int s = (x % 2 == 0) ? 10 : -10;
                set_px(out_rgba, 57, x, y, clamp_u8(196 + s), 44, 38, 255);
            }
        }
    }
    /* Crisp 'TNT' pixels in the white band */
    for (int x = 2; x <= 4; x++) set_px(out_rgba, 57, x, 6, 30, 30, 30, 255);
    for (int y = 6; y <= 9; y++) set_px(out_rgba, 57, 3, y, 30, 30, 30, 255);
    for (int y = 6; y <= 9; y++) { set_px(out_rgba, 57, 6, y, 30, 30, 30, 255); set_px(out_rgba, 57, 9, y, 30, 30, 30, 255); }
    set_px(out_rgba, 57, 7, 7, 30, 30, 30, 255); set_px(out_rgba, 57, 8, 8, 30, 30, 30, 255);
    for (int x = 11; x <= 13; x++) set_px(out_rgba, 57, x, 6, 30, 30, 30, 255);
    for (int y = 6; y <= 9; y++) set_px(out_rgba, 57, 12, y, 30, 30, 30, 255);

    /* 58: Water */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool ripple = ((x + y * 2) % 7 == 0);
            set_px(out_rgba, 58, x, y, ripple ? 84 : 44, ripple ? 156 : 108, ripple ? 236 : 212, 175);
        }
    }

    /* 59: Lava */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)(x / 2), (uint32_t)(y / 2), 159) % 3;
            if (h == 0) set_px(out_rgba, 59, x, y, 255, 214, 48, 255);
            else if (h == 1) set_px(out_rgba, 59, x, y, 238, 108, 22, 255);
            else set_px(out_rgba, 59, x, y, 198, 48, 16, 255);
        }
    }

    /* 60: Farmland */
    for (int y = 0; y < 16; y++) {
        int ridge = (y % 4 == 0) ? -24 : 8;
        for (int x = 0; x < 16; x++) {
            set_px(out_rgba, 60, x, y, clamp_u8(96 + ridge), clamp_u8(64 + ridge), clamp_u8(42 + ridge), 255);
        }
    }

    /* 61: Wheat */
    for (int x = 2; x <= 14; x += 3) {
        for (int y = 4; y < 16; y++) {
            set_px(out_rgba, 61, x, y, y < 8 ? 228 : 162, y < 8 ? 196 : 154, 46, 255);
        }
    }

    /* 62: Ladder */
    for (int y = 0; y < 16; y++) {
        set_px(out_rgba, 62, 2, y, 146, 106, 58, 255);
        set_px(out_rgba, 62, 3, y, 126, 88, 48, 255);
        set_px(out_rgba, 62, 12, y, 146, 106, 58, 255);
        set_px(out_rgba, 62, 13, y, 126, 88, 48, 255);
        if (y == 2 || y == 6 || y == 10 || y == 14) {
            for (int x = 3; x <= 12; x++) {
                set_px(out_rgba, 62, x, y, 158, 118, 66, 255);
            }
        }
    }

    /* 63: Door */
    paint_planks(out_rgba, 63, 163, 152, 112, 62);
    for (int y = 2; y <= 6; y++) {
        for (int x = 4; x <= 11; x++) {
            if (x == 7 || x == 8 || y == 4) {
                set_px(out_rgba, 63, x, y, 120, 86, 46, 255);
            } else {
                set_px(out_rgba, 63, x, y, 0, 0, 0, 0);
            }
        }
    }
    set_px(out_rgba, 63, 12, 9, 54, 54, 58, 255);

    /* 64..68: Wool */
    paint_wool(out_rgba, 64, 164, 236, 236, 236);
    paint_wool(out_rgba, 65, 165, 188, 46, 42);
    paint_wool(out_rgba, 66, 166, 48, 76, 182);
    paint_wool(out_rgba, 67, 167, 64, 142, 52);
    paint_wool(out_rgba, 68, 168, 228, 198, 48);

    /* 69..70: Bed Top & Side */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            if (y < 4) set_px(out_rgba, 69, x, y, 238, 238, 240, 255);
            else set_px(out_rgba, 69, x, y, 186, 42, 42, 255);
        }
    }
    paint_planks(out_rgba, 70, 170, 156, 114, 64);

    /* 71..72: Stone Slab Side & Top */
    paint_noise(out_rgba, 71, 171, 164, 164, 168, 8, 255);
    for (int x = 0; x < 16; x++) {
        set_px(out_rgba, 71, x, 7, 108, 108, 112, 255);
        set_px(out_rgba, 71, x, 8, 108, 108, 112, 255);
    }
    paint_noise(out_rgba, 72, 172, 168, 168, 172, 6, 255);
    /* 73: Cactus Bottom */
    paint_noise(out_rgba, 73, 173, 134, 152, 92, 12, 255);

    /* 80..89: Breaking Crack Overlay Stages 0..9 */
    for (int stage = 0; stage < 10; stage++) {
        int tile = 80 + stage;
        int lines = 2 + stage * 2;
        for (int l = 0; l < lines; l++) {
            int cx = 8, cy = 8;
            uint32_t dir = px_hash((uint32_t)l, (uint32_t)stage, 900);
            int dx = (int)(dir % 3) - 1;
            int dy = (int)((dir >> 4) % 3) - 1;
            if (dx == 0 && dy == 0) dx = 1;
            for (int step = 0; step < 2 + stage; step++) {
                cx = cz_clampi(cx + dx, 0, 15);
                cy = cz_clampi(cy + dy, 0, 15);
                set_px(out_rgba, tile, cx, cy, 18, 18, 18, 195);
                if (((dir >> (step & 7)) & 1) && cx + 1 < 16) {
                    cx++;
                }
            }
        }
    }

    /* 96..126: Item Icons */
    /* 96: Stick */
    for (int i = 3; i <= 12; i++) set_px(out_rgba, 96, i, 15 - i, 134, 94, 48, 255);
    /* 97: Coal */
    for (int y = 4; y <= 11; y++) for (int x = 4; x <= 11; x++) set_px(out_rgba, 97, x, y, 36, 36, 40, 255);
    /* 98..100: Iron/Gold Ingot, Diamond */
    for (int y = 5; y <= 10; y++) for (int x = 3; x <= 12; x++) {
        set_px(out_rgba, 98, x, y, 212, 214, 218, 255);
        set_px(out_rgba, 99, x, y, 248, 208, 52, 255);
    }
    for (int y = 4; y <= 11; y++) for (int x = 4; x <= 11; x++) {
        if (x + y >= 10 && x + y <= 20) set_px(out_rgba, 100, x, y, 76, 236, 226, 255);
    }
    /* 101..102: Redstone, Lapis */
    paint_noise(out_rgba, 101, 201, 216, 32, 32, 25, 255);
    paint_noise(out_rgba, 102, 202, 46, 88, 216, 25, 255);
    /* 103..112: Misc Materials */
    for (int y = 5; y <= 11; y++) for (int x = 5; x <= 10; x++) {
        set_px(out_rgba, 103, x, y, 52, 52, 58, 255);   /* Flint */
        set_px(out_rgba, 104, x, y, 230, 230, 235, 255); /* String */
        set_px(out_rgba, 105, x, y, 245, 245, 245, 255); /* Feather */
        set_px(out_rgba, 106, x, y, 152, 92, 48, 255);   /* Leather */
        set_px(out_rgba, 107, x, y, 88, 88, 92, 255);    /* Gunpowder */
        set_px(out_rgba, 108, x, y, 228, 224, 210, 255); /* Bone */
        set_px(out_rgba, 109, x, y, 96, 166, 52, 255);   /* Seeds */
        set_px(out_rgba, 110, x, y, 224, 192, 64, 255);  /* Wheat */
        set_px(out_rgba, 111, x, y, 158, 166, 178, 255); /* Clay Ball */
        set_px(out_rgba, 112, x, y, 162, 74, 58, 255);   /* Brick Item */
    }
    /* 113..121: Food */
    for (int y = 4; y <= 11; y++) for (int x = 4; x <= 11; x++) {
        set_px(out_rgba, 113, x, y, 214, 34, 34, 255);   /* Apple */
        set_px(out_rgba, 114, x, y, 198, 148, 68, 255);  /* Bread */
        set_px(out_rgba, 115, x, y, 234, 142, 142, 255); /* Raw Pork */
        set_px(out_rgba, 116, x, y, 186, 112, 66, 255);  /* Cooked Pork */
        set_px(out_rgba, 117, x, y, 198, 64, 64, 255);   /* Raw Beef */
        set_px(out_rgba, 118, x, y, 134, 72, 42, 255);   /* Cooked Beef */
        set_px(out_rgba, 119, x, y, 238, 198, 182, 255); /* Raw Chicken */
        set_px(out_rgba, 120, x, y, 198, 134, 72, 255);  /* Cooked Chicken */
        set_px(out_rgba, 121, x, y, 116, 148, 72, 255);  /* Rotten Flesh */
    }
    /* 122..124: Buckets */
    for (int y = 4; y <= 12; y++) for (int x = 4; x <= 11; x++) {
        uint8_t ir = 186, ig = 192, ib = 198;
        set_px(out_rgba, 122, x, y, ir, ig, ib, 255);
        set_px(out_rgba, 123, x, y, y <= 6 ? 48 : ir, y <= 6 ? 116 : ig, y <= 6 ? 228 : ib, 255);
        set_px(out_rgba, 124, x, y, y <= 6 ? 245 : ir, y <= 6 ? 124 : ig, y <= 6 ? 24 : ib, 255);
    }
    /* 125: Bow */
    for (int y = 2; y <= 13; y++) {
        set_px(out_rgba, 125, 4, y, 210, 210, 210, 255);
        int bx = 4 + (y < 8 ? (y - 1) : (14 - y));
        set_px(out_rgba, 125, bx, y, 146, 98, 48, 255);
    }
    /* 126: Arrow */
    for (int i = 3; i <= 12; i++) set_px(out_rgba, 126, i, 15 - i, 146, 108, 62, 255);
    set_px(out_rgba, 126, 12, 2, 196, 196, 202, 255);
    set_px(out_rgba, 126, 13, 2, 196, 196, 202, 255);
    set_px(out_rgba, 126, 13, 3, 196, 196, 202, 255);

    /* 128..152: Tools (5 tiers x 5 kinds) */
    static const uint8_t tier_rgb[5][3] = {
        {162, 122, 68},  /* Wood */
        {138, 138, 142}, /* Stone */
        {214, 218, 224}, /* Iron */
        {248, 212, 54},  /* Gold */
        {78, 234, 224}   /* Diamond */
    };
    for (int t = 0; t < 5; t++) {
        for (int k = 0; k < 5; k++) {
            paint_tool_icon(out_rgba, 128 + t * 5 + k, k,
                            tier_rgb[t][0], tier_rgb[t][1], tier_rgb[t][2]);
        }
    }

    /* 160..175: Armor (4 tiers x 4 slots) */
    static const uint8_t armor_rgb[4][3] = {
        {158, 96, 52},   /* Leather */
        {212, 216, 222}, /* Iron */
        {248, 210, 52},  /* Gold */
        {78, 232, 224}   /* Diamond */
    };
    for (int t = 0; t < 4; t++) {
        for (int s = 0; s < 4; s++) {
            paint_armor_icon(out_rgba, 160 + t * 4 + s, s,
                             armor_rgb[t][0], armor_rgb[t][1], armor_rgb[t][2]);
        }
    }
}
