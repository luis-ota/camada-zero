#include "core/render_api.h"
#include <string.h>

/* Deterministic integer hash for procedural pixel-art micro-texture */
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
    if (x < 0 || x >= 16 || y < 0 || y >= 16) return;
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

typedef struct {
    char ch;
    uint8_t r, g, b, a;
} PalEntry;

/* Paint a hand-crafted 16x16 pixel-art sprite from an ASCII art grid + palette */
static void paint_sprite(uint8_t *rgba, int tile, const char *rows[16],
                         const PalEntry *pal, int pal_count) {
    fill_tile(rgba, tile, 0, 0, 0, 0);
    for (int y = 0; y < 16; y++) {
        const char *row = rows[y];
        for (int x = 0; x < 16 && row[x]; x++) {
            char c = row[x];
            if (c == '.' || c == ' ') continue;
            for (int p = 0; p < pal_count; p++) {
                if (pal[p].ch == c) {
                    set_px(rgba, tile, x, y, pal[p].r, pal[p].g, pal[p].b, pal[p].a);
                    break;
                }
            }
        }
    }
}

/* ==================== Rich Procedural Block Textures ==================== */

static void paint_dirt_base(uint8_t *rgba, int tile, uint32_t seed) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)y, seed);
            int mode = (int)(h % 16);
            int r = 132, g = 92, b = 60;
            if (mode == 0 || mode == 1) { r = 98; g = 66; b = 42; }        /* dark earth clod */
            else if (mode == 2)         { r = 158; g = 114; b = 78; }      /* warm highlight */
            else if (mode == 3)         { r = 148; g = 142; b = 134; }     /* tiny stone pebble */
            else {
                int n = (int)((h >> 8) % 23) - 11;
                r += n; g += (n * 3) / 4; b += n / 2;
            }
            set_px(rgba, tile, x, y, clamp_u8(r), clamp_u8(g), clamp_u8(b), 255);
        }
    }
}

static void paint_stone_base(uint8_t *rgba, int tile, uint32_t seed, int base_v) {
    for (int y = 0; y < 16; y++) {
        int band = ((y == 3 || y == 9 || y == 14) ? -8 : ((y == 4 || y == 10) ? 7 : 0));
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)y, seed);
            uint32_t h2 = px_hash((uint32_t)(x >> 1), (uint32_t)y, seed + 71);
            int n = (int)(h % 19) - 9 + (int)(h2 % 13) - 6;
            int v = base_v + band + n;
            set_px(rgba, tile, x, y, clamp_u8(v), clamp_u8(v + 1), clamp_u8(v + 4), 255);
        }
    }
}

static void paint_cobble(uint8_t *rgba, int tile, uint32_t seed, bool mossy) {
    /* Hand-tuned staggered cobblestone pattern with crisp dark mortar & top bevel */
    static const uint8_t mask[16][16] = {
        {0,1,1,1,1,0,2,2,2,2,2,0,1,1,1,0},
        {1,2,2,2,1,0,1,2,2,2,1,0,2,2,1,1},
        {1,2,2,1,1,0,1,1,1,1,1,0,1,2,1,1},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {2,2,1,0,1,1,1,1,1,1,0,2,2,2,1,0},
        {1,2,1,0,2,2,2,2,1,1,0,1,2,2,1,0},
        {1,1,1,0,1,2,1,1,1,0,0,1,1,1,1,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,1,1,1,0,2,2,2,1,0,1,1,1,1,1,0},
        {2,2,2,1,0,1,2,2,1,0,2,2,2,1,1,0},
        {1,2,1,1,0,1,1,1,1,0,1,1,1,1,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,2,2,0,1,1,2,2,1,1,0,1,2,2,2,1},
        {1,2,1,0,1,2,2,1,1,1,0,1,2,1,1,1},
        {1,1,1,0,1,1,1,1,1,0,0,1,1,1,1,0},
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0}
    };
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)y, seed);
            int n = (int)(h % 15) - 7;
            uint8_t m = mask[y][x];
            if (mossy && (m == 0 || (h % 5 == 0))) {
                int mr = 58 + n, mg = 114 + n, mb = 48 + n / 2;
                set_px(rgba, tile, x, y, clamp_u8(mr), clamp_u8(mg), clamp_u8(mb), 255);
            } else if (m == 0) {
                int v = 64 + n / 2;
                set_px(rgba, tile, x, y, clamp_u8(v), clamp_u8(v), clamp_u8(v + 3), 255);
            } else if (m == 2) {
                int v = 148 + n;
                set_px(rgba, tile, x, y, clamp_u8(v), clamp_u8(v + 1), clamp_u8(v + 4), 255);
            } else {
                int v = 116 + n;
                set_px(rgba, tile, x, y, clamp_u8(v), clamp_u8(v + 1), clamp_u8(v + 3), 255);
            }
        }
    }
}

static void paint_ore(uint8_t *rgba, int tile, uint32_t seed,
                      uint8_t r0, uint8_t g0, uint8_t b0,
                      uint8_t r1, uint8_t g1, uint8_t b1) {
    paint_stone_base(rgba, tile, 104, 124);
    /* Faceted ore clusters with dark rim + bright highlight core */
    static const int clusters[4][2] = {{3, 3}, {10, 4}, {5, 10}, {11, 11}};
    for (int c = 0; c < 4; c++) {
        int cx = clusters[c][0] + (int)(px_hash((uint32_t)c, 1, seed) % 2) - 1;
        int cy = clusters[c][1] + (int)(px_hash(2, (uint32_t)c, seed) % 2) - 1;
        set_px(rgba, tile, cx,     cy,     r1, g1, b1, 255);
        set_px(rgba, tile, cx + 1, cy,     r0, g0, b0, 255);
        set_px(rgba, tile, cx,     cy + 1, r0, g0, b0, 255);
        set_px(rgba, tile, cx + 1, cy + 1, clamp_u8(r0 - 34), clamp_u8(g0 - 34), clamp_u8(b0 - 34), 255);
        set_px(rgba, tile, cx - 1, cy + 1, clamp_u8(r0 - 20), clamp_u8(g0 - 20), clamp_u8(b0 - 20), 255);
    }
}

static void paint_mineral_block(uint8_t *rgba, int tile, uint8_t r, uint8_t g, uint8_t b) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool outer = (x == 0 || y == 0 || x == 15 || y == 15);
            bool top_l = (x == 1 && y >= 1 && y <= 14) || (y == 1 && x >= 1 && x <= 14);
            bool bot_r = (x == 14 && y >= 2 && y <= 14) || (y == 14 && x >= 2 && x <= 14);
            bool glint = ((x + y == 6 || x + y == 7) && x >= 2 && x <= 6 && y >= 2 && y <= 6);
            int d = 0;
            if (outer) d = -52;
            else if (top_l) d = 32;
            else if (bot_r) d = -26;
            else if (glint) d = 48;
            else d = ((x + y) % 3 == 0) ? 6 : -4;
            set_px(rgba, tile, x, y, clamp_u8(r + d), clamp_u8(g + d), clamp_u8(b + d), 255);
        }
    }
}

static void paint_planks(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b) {
    for (int y = 0; y < 16; y++) {
        int plank_row = y / 4;
        int local_y = y % 4;
        for (int x = 0; x < 16; x++) {
            int v_seam = (plank_row % 2 == 0) ? (x == 0) : (x == 8);
            int n = (int)(px_hash((uint32_t)(x >> 1), (uint32_t)y, seed) % 15) - 7;
            int d = n;
            if (local_y == 0 || v_seam) d = -42;      /* dark groove */
            else if (local_y == 1) d += 12;            /* top plank bevel */
            else if (local_y == 3) d -= 10;            /* bottom shade */
            set_px(rgba, tile, x, y, clamp_u8(r + d), clamp_u8(g + d), clamp_u8(b + d), 255);
        }
    }
}

static void paint_log_top(uint8_t *rgba, int tile, int bark_r, int bark_g, int bark_b,
                          int wood_r, int wood_g, int wood_b) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int dx = x < 8 ? 7 - x : x - 8;
            int dy = y < 8 ? 7 - y : y - 8;
            int ring = (dx > dy ? dx : dy);
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, (uint32_t)(tile + 50)) % 11) - 5;
            if (ring == 7) {
                set_px(rgba, tile, x, y, clamp_u8(bark_r + n), clamp_u8(bark_g + n), clamp_u8(bark_b + n), 255);
            } else if (ring == 6) {
                set_px(rgba, tile, x, y, clamp_u8(bark_r + 22 + n), clamp_u8(bark_g + 18 + n), clamp_u8(bark_b + 14 + n), 255);
            } else {
                int d = (ring % 2 == 0) ? 14 : -14;
                set_px(rgba, tile, x, y, clamp_u8(wood_r + d + n), clamp_u8(wood_g + d + n), clamp_u8(wood_b + d + n), 255);
            }
        }
    }
}

static void paint_log_side(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b, bool birch) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)(y >> 1), seed);
            int n = (int)(h % 19) - 9;
            if (birch) {
                uint32_t sh = px_hash((uint32_t)(x >> 2), (uint32_t)y, seed + 17);
                bool knot = (sh % 9 == 0) && (x % 4 != 3);
                bool faint = (sh % 9 == 1);
                if (knot) {
                    set_px(rgba, tile, x, y, 42, 40, 38, 255);
                } else if (faint) {
                    set_px(rgba, tile, x, y, 165, 160, 152, 255);
                } else {
                    int v = 232 + n / 2;
                    set_px(rgba, tile, x, y, clamp_u8(v), clamp_u8(v - 3), clamp_u8(v - 10), 255);
                }
            } else {
                /* Rich vertical bark ridges */
                int ridge = (x % 4 == 0) ? -26 : (x % 4 == 1) ? 14 : (x % 4 == 2) ? -6 : 6;
                if ((px_hash((uint32_t)x, (uint32_t)y, seed + 3) % 13) == 0) ridge -= 16;
                set_px(rgba, tile, x, y, clamp_u8(r + ridge + n), clamp_u8(g + ridge + n), clamp_u8(b + ridge + n), 255);
            }
        }
    }
}

static void paint_leaves(uint8_t *rgba, int tile, uint32_t seed,
                         int r, int g, int b) {
    /* Clustered leafy voxel look with crisp alpha holes & bright/dark leaf clusters */
    static const uint8_t leaf_map[16][16] = {
        {1,2,2,0,1,2,3,2,0,1,2,2,1,0,2,2},
        {2,3,2,1,2,3,2,1,1,2,3,2,1,1,2,3},
        {1,2,1,0,1,2,1,0,2,2,2,1,0,2,3,2},
        {0,1,1,2,2,1,0,1,2,3,2,0,1,2,2,1},
        {2,2,3,2,1,0,2,2,3,2,1,1,2,1,0,1},
        {1,2,2,1,0,1,2,3,2,1,2,2,3,2,1,2},
        {0,1,2,1,2,2,2,1,0,2,3,2,2,1,2,1},
        {1,2,3,2,2,1,0,1,2,2,2,1,0,1,2,0},
        {2,3,2,1,0,1,2,2,3,1,0,1,2,2,3,2},
        {1,2,1,0,2,2,3,2,1,0,2,2,3,2,2,1},
        {0,1,2,2,2,3,2,1,1,2,3,2,1,0,1,2},
        {1,2,2,1,1,2,1,0,2,2,2,1,1,2,2,3},
        {2,3,1,0,2,1,0,1,2,3,1,0,2,3,2,1},
        {1,2,2,1,2,2,2,2,1,2,2,1,2,2,1,0},
        {0,1,3,2,1,0,2,3,2,1,0,2,1,0,1,2},
        {1,2,2,1,0,1,2,2,1,0,1,2,2,1,2,1}
    };
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint8_t m = leaf_map[y][x];
            if (m == 0) {
                set_px(rgba, tile, x, y, 0, 0, 0, 0);
            } else {
                int n = (int)(px_hash((uint32_t)x, (uint32_t)y, seed) % 15) - 7;
                int d = (m == 1) ? -26 : (m == 3) ? 26 : 0;
                set_px(rgba, tile, x, y, clamp_u8(r + d + n), clamp_u8(g + d + n), clamp_u8(b + d + n / 2), 255);
            }
        }
    }
}

static void paint_wool(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b) {
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, seed) % 19) - 9;
            int weave = (((x ^ y) & 1) == 0) ? 7 : -7;
            set_px(rgba, tile, x, y, clamp_u8(r + n + weave), clamp_u8(g + n + weave), clamp_u8(b + n + weave), 255);
        }
    }
}

/* ==================== Hand-Crafted 16x16 Tool & Armor Pixel Art ==================== */

static void paint_tool_icon(uint8_t *rgba, int tile, int kind,
                            uint8_t hr, uint8_t hg, uint8_t hb) {
    /* 3 shades of head material + crisp dark outline + sleek warm wooden handle */
    PalEntry pal[8] = {
        {'O', clamp_u8(hr / 3), clamp_u8(hg / 3), clamp_u8(hb / 3), 255},           /* Head dark outline */
        {'D', clamp_u8((int)hr - 36), clamp_u8((int)hg - 36), clamp_u8((int)hb - 36), 255}, /* Head shade */
        {'M', hr, hg, hb, 255},                                                     /* Head mid */
        {'L', clamp_u8((int)hr + 46), clamp_u8((int)hg + 46), clamp_u8((int)hb + 46), 255}, /* Head specular */
        {'k', 74, 48, 22, 255},                                                     /* Handle dark wood */
        {'w', 132, 92, 46, 255},                                                    /* Handle mid wood */
        {'h', 168, 124, 68, 255},                                                   /* Handle highlight */
        {'g', 96, 98, 106, 255}                                                     /* Guard metal */
    };

    if (kind == 0) {
        /* Crisp symmetrical Minecraft Pickaxe */
        static const char *spr[16] = {
            "................",
            ".....OOOOOO.....",
            "....OLLLLMMO....",
            "...OLMDOOOMMO...",
            "...OOD...OkMMO..",
            "..........hwMO..",
            ".........hwOMO..",
            "........hwO.MO..",
            ".......hwO..MO..",
            "......hwO...DO..",
            ".....hwO....OO..",
            "....hwO.........",
            "...hwO..........",
            "..hwO...........",
            "..wk............",
            "................"
        };
        paint_sprite(rgba, tile, spr, pal, 8);
    } else if (kind == 1) {
        /* Sharp angular Minecraft Axe (flat back, curved gleaming blade on one side, under-notch) */
        static const char *spr[16] = {
            "................",
            "........OOOO....",
            ".......OLLMOO...",
            "......OLLMMMO...",
            ".....OLMMMDMO...",
            ".....OLMMOhwO...",
            ".....ODDOhwO....",
            "......OOhwO.....",
            ".......hwO......",
            "......hwO.......",
            ".....hwO........",
            "....hwO.........",
            "...hwO..........",
            "..hwO...........",
            "..wk............",
            "................"
        };
        paint_sprite(rgba, tile, spr, pal, 8);
    } else if (kind == 2) {
        /* Crisp Shovel */
        static const char *spr[16] = {
            "................",
            "..........OOOO..",
            ".........OLLMO..",
            "........OLMMMO..",
            "........OMMMDO..",
            "........hwMDO...",
            ".......hwkOO....",
            "......hwO.......",
            ".....hwO........",
            "....hwO.........",
            "...hwO..........",
            "..hwO...........",
            "..wk............",
            "................",
            "................",
            "................"
        };
        paint_sprite(rgba, tile, spr, pal, 8);
    } else if (kind == 3) {
        /* Crisp Sword */
        static const char *spr[16] = {
            "................",
            "............OOO.",
            "...........OLMO.",
            "..........OLMDO.",
            ".........OLMDO..",
            "........OLMDO...",
            ".......OLMDO....",
            "......OLMDO.....",
            "..OO.OLMDO......",
            "..OggLMDO.......",
            "...OggDO........",
            "...hwggO........",
            "..hwO.OO........",
            "..wk............",
            "................",
            "................"
        };
        paint_sprite(rgba, tile, spr, pal, 8);
    } else {
        /* Crisp Hoe */
        static const char *spr[16] = {
            "................",
            "......OOOOOO....",
            ".....OLLMMLOO...",
            ".....ODDDOMkO...",
            ".........hwO....",
            "........hwO.....",
            ".......hwO......",
            "......hwO.......",
            ".....hwO........",
            "....hwO.........",
            "...hwO..........",
            "..hwO...........",
            "..wk............",
            "................",
            "................",
            "................"
        };
        paint_sprite(rgba, tile, spr, pal, 8);
    }
}

static void paint_armor_icon(uint8_t *rgba, int tile, int slot,
                             uint8_t r, uint8_t g, uint8_t b) {
    PalEntry pal[4] = {
        {'O', clamp_u8(r / 3), clamp_u8(g / 3), clamp_u8(b / 3), 255},
        {'D', clamp_u8((int)r - 36), clamp_u8((int)g - 36), clamp_u8((int)b - 36), 255},
        {'M', r, g, b, 255},
        {'L', clamp_u8((int)r + 42), clamp_u8((int)g + 42), clamp_u8((int)b + 42), 255}
    };
    if (slot == 0) {
        static const char *spr[16] = {
            "................",
            "................",
            "....OOOOOOOO....",
            "...OLLLLMMMDO...",
            "..OLLMMMMMMMDO..",
            "..OLMMMMMMMMDO..",
            "..OMMOOOOOOMDO..",
            "..OMMO....OMDO..",
            "..OMMO....OMDO..",
            "..ODDO....ODDO..",
            "...OO......OO...",
            "................",
            "................",
            "................",
            "................",
            "................"
        };
        paint_sprite(rgba, tile, spr, pal, 4);
    } else if (slot == 1) {
        static const char *spr[16] = {
            "................",
            "..OOOO....OOOO..",
            ".OLLMMOOOOLLMDO.",
            ".OLMMMMMMMMMMDO.",
            ".OLMMMMMMMMMMDO.",
            ".OOMMMMMMMMMDOO.",
            "..OOMMMMMMMDOO..",
            "...OLMMMMMMDO...",
            "...OMMMMMMMDO...",
            "...OMMMMMMMDO...",
            "...OMMMMMMMDO...",
            "...ODDDDDDDDO...",
            "....OOOOOOOO....",
            "................",
            "................",
            "................"
        };
        paint_sprite(rgba, tile, spr, pal, 4);
    } else if (slot == 2) {
        static const char *spr[16] = {
            "................",
            "...OOOOOOOOOO...",
            "...OLLMMMMMDO...",
            "...OLMMMMMMDO...",
            "...OMMMOOMMDO...",
            "...OMMO..OMDO...",
            "...OMMO..OMDO...",
            "...OMMO..OMDO...",
            "...OMMO..OMDO...",
            "...OMMO..OMDO...",
            "...ODDO..ODDO...",
            "...OOOO..OOOO...",
            "................",
            "................",
            "................",
            "................"
        };
        paint_sprite(rgba, tile, spr, pal, 4);
    } else {
        static const char *spr[16] = {
            "................",
            "................",
            "................",
            "................",
            "................",
            "..OOOO....OOOO..",
            "..OLMO....OLMO..",
            "..OMDO....OMDO..",
            ".OLMDO....OMDLO.",
            ".OMMMO....OMMMO.",
            ".ODDDDO..ODDDDO.",
            ".OOOOOO..OOOOOO.",
            "................",
            "................",
            "................",
            "................"
        };
        paint_sprite(rgba, tile, spr, pal, 4);
    }
}

void atlas_generate_rgba(uint8_t *out_rgba) {
    memset(out_rgba, 0, ATLAS_W * ATLAS_H * 4);

    /* 0: Solid White */
    fill_tile(out_rgba, 0, 255, 255, 255, 255);

    /* 1: Grass Top (lush dappled blades with subtle dark tufts & sun highlights) */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)y, 101);
            int m = (int)(h % 10);
            int r = 92, g = 164, b = 56;
            if (m == 0)      { r = 68; g = 132; b = 40; }
            else if (m == 1) { r = 118; g = 188; b = 70; }
            else {
                int n = (int)((h >> 8) % 21) - 10;
                r += n; g += n; b += n / 2;
            }
            set_px(out_rgba, 1, x, y, clamp_u8(r), clamp_u8(g), clamp_u8(b), 255);
        }
    }

    /* 2: Grass Side (earthy dirt + jagged grass overhang + dark shadow pixel line right below!) */
    paint_dirt_base(out_rgba, 2, 103);
    static const int overhang[16] = {3,4,5,4,3,4,6,5,3,4,5,4,3,5,4,3};
    for (int x = 0; x < 16; x++) {
        int oh = overhang[x];
        for (int y = 0; y < oh; y++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 101) % 21) - 10;
            int shade = (y == oh - 1) ? -14 : (y == 0 ? 12 : 0);
            set_px(out_rgba, 2, x, y, clamp_u8(90 + n + shade), clamp_u8(162 + n + shade), clamp_u8(54 + n / 2 + shade / 2), 255);
        }
        /* Crisp ambient shadow right underneath grass overhang */
        if (oh < 16) {
            set_px(out_rgba, 2, x, oh, 82, 54, 34, 255);
        }
    }

    /* 3: Dirt */
    paint_dirt_base(out_rgba, 3, 103);
    /* 4: Stone */
    paint_stone_base(out_rgba, 4, 104, 126);
    /* 5: Cobblestone */
    paint_cobble(out_rgba, 5, 105, false);
    /* 6: Bedrock */
    paint_stone_base(out_rgba, 6, 106, 48);
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)y, 606);
            if (h % 3 == 0) set_px(out_rgba, 6, x, y, 22, 22, 26, 255);
            else if (h % 5 == 0) set_px(out_rgba, 6, x, y, 88, 88, 92, 255);
        }
    }
    /* 7: Sand */
    for (int y = 0; y < 16; y++) {
        int ripple = ((y % 4 == 0) ? 6 : (y % 4 == 2) ? -6 : 0);
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 107) % 17) - 8;
            set_px(out_rgba, 7, x, y, clamp_u8(224 + ripple + n), clamp_u8(208 + ripple + n), clamp_u8(152 + n), 255);
        }
    }
    /* 8: Gravel */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)y, 108);
            int v = (h % 4 == 0) ? 94 : (h % 4 == 1) ? 148 : 122;
            int warm = (h % 3 == 0) ? 8 : 0;
            set_px(out_rgba, 8, x, y, clamp_u8(v + warm), clamp_u8(v + warm / 2), clamp_u8(v), 255);
        }
    }
    /* 9..11: Sandstone Top, Side, Bottom */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 109) % 15) - 7;
            bool rim = (x == 0 || y == 0 || x == 15 || y == 15);
            int d = rim ? -14 : 0;
            set_px(out_rgba, 9, x, y, clamp_u8(220 + n + d), clamp_u8(202 + n + d), clamp_u8(146 + n + d), 255);
            set_px(out_rgba, 11, x, y, clamp_u8(202 + n), clamp_u8(184 + n), clamp_u8(130 + n), 255);
        }
    }
    for (int y = 0; y < 16; y++) {
        int band = (y < 3) ? 14 : (y == 3 || y == 11) ? -22 : (y == 4) ? 8 : 0;
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 110) % 13) - 6;
            int carve = (y >= 5 && y <= 9 && x % 4 == 0) ? -14 : 0;
            set_px(out_rgba, 10, x, y, clamp_u8(216 + band + n + carve), clamp_u8(198 + band + n + carve), clamp_u8(142 + band + n + carve), 255);
        }
    }
    /* 12: Clay */
    paint_stone_base(out_rgba, 12, 112, 158);
    /* 13: Mossy Cobblestone */
    paint_cobble(out_rgba, 13, 113, true);
    /* 14: Obsidian */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)y, 114);
            if (h % 9 == 0) set_px(out_rgba, 14, x, y, 72, 46, 112, 255);
            else if (h % 4 == 0) set_px(out_rgba, 14, x, y, 18, 12, 30, 255);
            else set_px(out_rgba, 14, x, y, 36, 24, 58, 255);
        }
    }
    /* 15: Snow */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 115) % 11) - 5;
            set_px(out_rgba, 15, x, y, clamp_u8(242 + n), clamp_u8(248 + n), 255, 255);
        }
    }

    /* 16..27: Logs, Planks, Leaves */
    paint_log_top(out_rgba, 16, 98, 72, 42, 184, 146, 94);
    paint_log_side(out_rgba, 17, 117, 102, 74, 44, false);
    paint_log_top(out_rgba, 18, 224, 220, 210, 198, 182, 138);
    paint_log_side(out_rgba, 19, 119, 224, 220, 210, true);
    paint_log_top(out_rgba, 20, 68, 46, 28, 142, 104, 66);
    paint_log_side(out_rgba, 21, 121, 68, 46, 28, false);

    paint_planks(out_rgba, 22, 122, 174, 132, 78);
    paint_planks(out_rgba, 23, 123, 210, 192, 140);
    paint_planks(out_rgba, 24, 124, 124, 88, 52);

    paint_leaves(out_rgba, 25, 125, 62, 142, 44);
    paint_leaves(out_rgba, 26, 126, 92, 162, 68);
    paint_leaves(out_rgba, 27, 127, 44, 104, 54);

    /* 28: Tall Grass (hand-crafted slender curved blades) */
    {
        static const PalEntry pal[3] = {
            {'d', 46, 112, 32, 255},
            {'g', 78, 156, 48, 255},
            {'l', 112, 188, 66, 255}
        };
        static const char *spr[16] = {
            "................",
            "................",
            ".......l........",
            "..l....g...l....",
            "...g...g..g.....",
            "...g..dg..g..l..",
            ".l.gd.dg..gd.g..",
            "..g.d.gg.dgd.g..",
            "..g.g.gg.gg..g..",
            "..gdg.gg.gg.dg..",
            "..ggg.dgdgg.gg..",
            ".dggggdggggdgg..",
            ".dggggdggggdgg..",
            ".ddggddggggddg..",
            "..ddd..dddd.dd..",
            "..ddd..dddd.dd.."
        };
        paint_sprite(out_rgba, 28, spr, pal, 3);
    }

    /* 29: Flower Red (Poppy) */
    {
        static const PalEntry pal[6] = {
            {'d', 36, 98, 28, 255},
            {'g', 62, 142, 44, 255},
            {'o', 128, 16, 16, 255},
            {'r', 220, 34, 32, 255},
            {'h', 252, 92, 78, 255},
            {'c', 38, 24, 24, 255}
        };
        static const char *spr[16] = {
            "................",
            "................",
            "......oooo......",
            ".....ohrrro.....",
            "....ohrrccro....",
            "....orrcrcro....",
            ".....orrrro.....",
            "......oooo......",
            ".......gd.......",
            ".....g.gd.......",
            "......ggd.g.....",
            ".......gdg......",
            ".......gd.......",
            ".......gd.......",
            ".......dd.......",
            "................"
        };
        paint_sprite(out_rgba, 29, spr, pal, 6);
    }

    /* 30: Flower Yellow (Dandelion) */
    {
        static const PalEntry pal[5] = {
            {'d', 36, 98, 28, 255},
            {'g', 62, 142, 44, 255},
            {'o', 164, 126, 18, 255},
            {'y', 246, 214, 42, 255},
            {'l', 255, 246, 138, 255}
        };
        static const char *spr[16] = {
            "................",
            "................",
            "................",
            "......oooo......",
            ".....ollyyo.....",
            "....ollyyyyo....",
            ".....oyyyyo.....",
            "......oooo......",
            ".......gd.......",
            "......ggd.......",
            ".......gdg......",
            ".......gd.......",
            ".......gd.......",
            ".......dd.......",
            "................",
            "................"
        };
        paint_sprite(out_rgba, 30, spr, pal, 5);
    }

    /* 31: Sugar Cane */
    {
        static const PalEntry pal[3] = {
            {'d', 76, 136, 48, 255},
            {'g', 124, 192, 82, 255},
            {'l', 164, 224, 114, 255}
        };
        static const char *spr[16] = {
            "..dg......dg....",
            "..lg..dg..lg....",
            "..dg..lg..dg....",
            "..dg..dg..dg....",
            "..dd..dg..dd....",
            "..lg..dd..lg....",
            "..dg..lg..dg....",
            "..dg..dg..dg....",
            "..dg..dg..dg....",
            "..dd..dd..dd....",
            "..lg..lg..lg....",
            "..dg..dg..dg....",
            "..dg..dg..dg....",
            "..dd..dg..dd....",
            "..lg..dd..lg....",
            "..dg..dg..dg...."
        };
        paint_sprite(out_rgba, 31, spr, pal, 3);
    }

    /* 32..37: Ores */
    paint_ore(out_rgba, 32, 201, 32, 32, 36, 62, 62, 68);       /* Coal */
    paint_ore(out_rgba, 33, 202, 212, 168, 138, 242, 208, 182); /* Iron */
    paint_ore(out_rgba, 34, 203, 242, 198, 42, 255, 244, 128);  /* Gold */
    paint_ore(out_rgba, 35, 204, 62, 226, 216, 156, 255, 250);  /* Diamond */
    paint_ore(out_rgba, 36, 205, 216, 28, 28, 255, 96, 86);     /* Redstone */
    paint_ore(out_rgba, 37, 206, 38, 78, 212, 98, 148, 255);    /* Lapis */

    /* 38..41: Mineral Blocks */
    paint_mineral_block(out_rgba, 38, 44, 44, 50);
    paint_mineral_block(out_rgba, 39, 212, 216, 222);
    paint_mineral_block(out_rgba, 40, 246, 204, 46);
    paint_mineral_block(out_rgba, 41, 78, 228, 220);

    /* 42: Glass (crisp beveled frame + clean diagonal specular shine) */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool outer = (x == 0 || y == 0 || x == 15 || y == 15);
            bool inner = (x == 1 || y == 1 || x == 14 || y == 14);
            bool shine = ((x + y == 5) && x >= 2 && x <= 4) || ((x + y == 25) && x >= 11 && x <= 13);
            if (outer) set_px(out_rgba, 42, x, y, 164, 214, 232, 245);
            else if (inner) set_px(out_rgba, 42, x, y, 214, 242, 252, 150);
            else if (shine) set_px(out_rgba, 42, x, y, 245, 255, 255, 220);
            else set_px(out_rgba, 42, x, y, 168, 224, 244, 26);
        }
    }

    /* 43: Brick (rich terracotta with shaded mortar + top brick highlight) */
    for (int y = 0; y < 16; y++) {
        int ly = y % 4;
        for (int x = 0; x < 16; x++) {
            int lx = ((y / 4) % 2 == 0) ? (x % 8) : ((x + 4) % 8);
            if (ly == 0 || lx == 0) {
                set_px(out_rgba, 43, x, y, 184, 178, 168, 255);
            } else {
                int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 143) % 19) - 9;
                int bev = (ly == 1) ? 14 : (ly == 3 ? -12 : 0);
                set_px(out_rgba, 43, x, y, clamp_u8(162 + n + bev), clamp_u8(70 + n / 2 + bev / 2), clamp_u8(54 + n / 2), 255);
            }
        }
    }

    /* 44: Glowstone (warm amber crystal mosaic) */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)(x >> 1), (uint32_t)(y >> 1), 144);
            bool crack = (x % 4 == 0 && (h & 1)) || (y % 4 == 0 && (h & 2));
            if (crack) set_px(out_rgba, 44, x, y, 152, 98, 38, 255);
            else if (h % 3 == 0) set_px(out_rgba, 44, x, y, 255, 242, 164, 255);
            else set_px(out_rgba, 44, x, y, 238, 186, 84, 255);
        }
    }

    /* 45: Ice */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool glint = ((x + y) % 8 == 0) || ((x + y) % 8 == 1 && x % 3 == 0);
            set_px(out_rgba, 45, x, y, glint ? 218 : 138, glint ? 242 : 192, 255, 190);
        }
    }

    /* 46..47: Cactus Top & Side */
    paint_leaves(out_rgba, 46, 146, 56, 128, 44);
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 146) % 15) - 7;
            set_px(out_rgba, 46, x, y, clamp_u8(62 + n), clamp_u8(136 + n), clamp_u8(48 + n), 255);
            int rib = (x % 4 == 0) ? -26 : (x % 4 == 1 ? 12 : 0);
            bool spine = (x % 4 == 2 && y % 4 == 1);
            if (spine) set_px(out_rgba, 47, x, y, 232, 226, 196, 255);
            else set_px(out_rgba, 47, x, y, clamp_u8(56 + rib + n / 2), clamp_u8(128 + rib + n / 2), clamp_u8(46 + rib / 2), 255);
        }
    }

    /* 48..49: Crafting Table Top & Side */
    paint_planks(out_rgba, 48, 148, 170, 122, 68);
    for (int i = 0; i < 16; i++) {
        set_px(out_rgba, 48, i, 0, 74, 48, 24, 255);
        set_px(out_rgba, 48, i, 15, 74, 48, 24, 255);
        set_px(out_rgba, 48, 0, i, 74, 48, 24, 255);
        set_px(out_rgba, 48, 15, i, 74, 48, 24, 255);
        set_px(out_rgba, 48, i, 5, 62, 40, 20, 255);
        set_px(out_rgba, 48, i, 10, 62, 40, 20, 255);
        set_px(out_rgba, 48, 5, i, 62, 40, 20, 255);
        set_px(out_rgba, 48, 10, i, 62, 40, 20, 255);
    }
    paint_planks(out_rgba, 49, 149, 166, 118, 66);
    for (int i = 0; i < 16; i++) {
        set_px(out_rgba, 49, i, 0, 74, 48, 24, 255);
        set_px(out_rgba, 49, i, 1, 96, 66, 36, 255);
    }
    for (int y = 4; y <= 12; y++) {
        set_px(out_rgba, 49, 4, y, 178, 186, 196, 255);
        set_px(out_rgba, 49, 5, y, 138, 146, 156, 255);
        set_px(out_rgba, 49, 11, y, 88, 58, 30, 255);
    }
    for (int x = 9; x <= 13; x++) set_px(out_rgba, 49, x, 4, 158, 164, 172, 255);

    /* 50..52: Furnace Front, Lit Front, Side */
    paint_stone_base(out_rgba, 52, 152, 122);
    paint_stone_base(out_rgba, 50, 152, 122);
    paint_stone_base(out_rgba, 51, 152, 122);
    for (int i = 0; i < 16; i++) {
        set_px(out_rgba, 50, i, 0, 72, 72, 76, 255);
        set_px(out_rgba, 50, i, 15, 72, 72, 76, 255);
        set_px(out_rgba, 51, i, 0, 72, 72, 76, 255);
        set_px(out_rgba, 51, i, 15, 72, 72, 76, 255);
    }
    for (int y = 9; y <= 14; y++) {
        for (int x = 3; x <= 12; x++) {
            set_px(out_rgba, 50, x, y, 24, 24, 28, 255);
            uint8_t fr = (y >= 11) ? 255 : 238;
            uint8_t fg = (y >= 12) ? 228 : (y == 11 ? 156 : 92);
            set_px(out_rgba, 51, x, y, fr, fg, 26, 255);
        }
    }
    for (int y = 3; y <= 6; y++) {
        for (int x = 4; x <= 11; x++) {
            set_px(out_rgba, 50, x, y, 36, 36, 40, 255);
            set_px(out_rgba, 51, x, y, 36, 36, 40, 255);
        }
    }

    /* 53..54: Chest Front & Side */
    paint_planks(out_rgba, 54, 154, 168, 118, 56);
    paint_planks(out_rgba, 53, 154, 168, 118, 56);
    for (int i = 0; i < 16; i++) {
        set_px(out_rgba, 53, i, 0, 68, 46, 22, 255);
        set_px(out_rgba, 53, i, 15, 68, 46, 22, 255);
        set_px(out_rgba, 53, 0, i, 68, 46, 22, 255);
        set_px(out_rgba, 53, 15, i, 68, 46, 22, 255);
        set_px(out_rgba, 53, i, 5, 52, 34, 16, 255);
        set_px(out_rgba, 54, i, 0, 68, 46, 22, 255);
        set_px(out_rgba, 54, i, 15, 68, 46, 22, 255);
        set_px(out_rgba, 54, i, 5, 52, 34, 16, 255);
    }
    for (int y = 4; y <= 7; y++) {
        for (int x = 7; x <= 8; x++) {
            set_px(out_rgba, 53, x, y, (y == 4) ? 236 : 194, (y == 4) ? 236 : 196, 206, 255);
        }
    }

    /* 55: Torch (2px centered shaft x=7..8, y=6..15 + glowing flame x=7..8, y=4..5 + soft ember tips)
     * NOTE: mesher.c maps u=7..9, v=4..16 directly onto the 3D torch box so it's 100% crisp! */
    {
        static const PalEntry pal[7] = {
            {'o', 74, 48, 22, 255},
            {'w', 142, 98, 48, 255},
            {'l', 176, 128, 68, 255},
            {'r', 238, 92, 24, 255},
            {'a', 255, 168, 32, 255},
            {'y', 255, 232, 86, 255},
            {'h', 255, 252, 210, 255}
        };
        static const char *spr[16] = {
            "................",
            "................",
            ".......a........",
            "......aya.......",
            ".......hy.......",
            ".......ya.......",
            ".......rw.......",
            ".......lw.......",
            ".......wo.......",
            ".......lw.......",
            ".......wo.......",
            ".......lw.......",
            ".......wo.......",
            ".......lw.......",
            ".......wo.......",
            ".......oo......."
        };
        paint_sprite(out_rgba, 55, spr, pal, 7);
    }

    /* 56..57: TNT Top & Side */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool rim = (x <= 1 || y <= 1 || x >= 14 || y >= 14);
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 156) % 17) - 8;
            if (rim) set_px(out_rgba, 56, x, y, clamp_u8(192 + n), 44, 38, 255);
            else set_px(out_rgba, 56, x, y, clamp_u8(74 + n), clamp_u8(70 + n), clamp_u8(66 + n), 255);
        }
    }
    for (int y = 0; y < 16; y++) {
        bool band = (y >= 5 && y <= 10);
        for (int x = 0; x < 16; x++) {
            if (band) {
                int s = (y == 5 || y == 10) ? -14 : 0;
                set_px(out_rgba, 57, x, y, clamp_u8(238 + s), clamp_u8(236 + s), clamp_u8(230 + s), 255);
            } else {
                int s = (x % 3 == 0) ? -22 : (x % 3 == 1 ? 14 : 0);
                set_px(out_rgba, 57, x, y, clamp_u8(194 + s), clamp_u8(44 + s / 4), clamp_u8(38 + s / 4), 255);
            }
        }
    }
    for (int x = 2; x <= 4; x++) set_px(out_rgba, 57, x, 6, 26, 26, 28, 255);
    for (int y = 6; y <= 9; y++) set_px(out_rgba, 57, 3, y, 26, 26, 28, 255);
    for (int y = 6; y <= 9; y++) { set_px(out_rgba, 57, 6, y, 26, 26, 28, 255); set_px(out_rgba, 57, 9, y, 26, 26, 28, 255); }
    set_px(out_rgba, 57, 7, 7, 26, 26, 28, 255); set_px(out_rgba, 57, 8, 8, 26, 26, 28, 255);
    for (int x = 11; x <= 13; x++) set_px(out_rgba, 57, x, 6, 26, 26, 28, 255);
    for (int y = 6; y <= 9; y++) set_px(out_rgba, 57, 12, y, 26, 26, 28, 255);

    /* 58: Water (luminous rippled translucent blue) */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            int wave = ((x + y * 2) % 8);
            if (wave == 0) set_px(out_rgba, 58, x, y, 108, 182, 248, 185);
            else if (wave == 1 || wave == 4) set_px(out_rgba, 58, x, y, 64, 136, 224, 178);
            else set_px(out_rgba, 58, x, y, 42, 104, 206, 172);
        }
    }

    /* 59: Lava (glowing molten magma veins) */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)(x >> 1), (uint32_t)(y >> 1), 159);
            if (h % 5 == 0) set_px(out_rgba, 59, x, y, 255, 232, 82, 255);
            else if (h % 5 <= 2) set_px(out_rgba, 59, x, y, 242, 118, 24, 255);
            else set_px(out_rgba, 59, x, y, 186, 42, 14, 255);
        }
    }

    /* 60: Farmland */
    for (int y = 0; y < 16; y++) {
        int ridge = (y % 4 == 0) ? -28 : (y % 4 == 1 ? 10 : 0);
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 160) % 13) - 6;
            set_px(out_rgba, 60, x, y, clamp_u8(94 + ridge + n), clamp_u8(62 + ridge + n / 2), clamp_u8(40 + ridge / 2), 255);
        }
    }

    /* 61: Wheat */
    for (int x = 2; x <= 14; x += 3) {
        for (int y = 3; y < 16; y++) {
            set_px(out_rgba, 61, x, y, y < 8 ? 236 : 168, y < 8 ? 202 : 156, 46, 255);
            if (y >= 4 && y <= 7) set_px(out_rgba, 61, x + 1, y, 212, 172, 36, 255);
        }
    }

    /* 62: Ladder */
    for (int y = 0; y < 16; y++) {
        set_px(out_rgba, 62, 2, y, 152, 112, 60, 255);
        set_px(out_rgba, 62, 3, y, 108, 74, 38, 255);
        set_px(out_rgba, 62, 12, y, 152, 112, 60, 255);
        set_px(out_rgba, 62, 13, y, 108, 74, 38, 255);
        if (y == 2 || y == 6 || y == 10 || y == 14) {
            for (int x = 3; x <= 12; x++) {
                set_px(out_rgba, 62, x, y, 168, 126, 70, 255);
                if (y + 1 < 16) set_px(out_rgba, 62, x, y + 1, 98, 66, 34, 255);
            }
        }
    }

    /* 63: Door */
    paint_planks(out_rgba, 63, 163, 156, 112, 62);
    for (int y = 2; y <= 6; y++) {
        for (int x = 4; x <= 11; x++) {
            if (x == 7 || x == 8 || y == 4) set_px(out_rgba, 63, x, y, 112, 78, 42, 255);
            else set_px(out_rgba, 63, x, y, 0, 0, 0, 0);
        }
    }
    set_px(out_rgba, 63, 12, 9, 46, 46, 52, 255);
    set_px(out_rgba, 63, 13, 9, 86, 86, 94, 255);

    /* 64..68: Wool */
    paint_wool(out_rgba, 64, 164, 238, 238, 238);
    paint_wool(out_rgba, 65, 165, 192, 46, 42);
    paint_wool(out_rgba, 66, 166, 48, 82, 188);
    paint_wool(out_rgba, 67, 167, 64, 146, 52);
    paint_wool(out_rgba, 68, 168, 232, 202, 48);

    /* 69..70: Bed Top & Side */
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            if (y < 5) set_px(out_rgba, 69, x, y, 240, 240, 244, 255);
            else if (y == 5) set_px(out_rgba, 69, x, y, 212, 212, 218, 255);
            else set_px(out_rgba, 69, x, y, 188, 42, 42, 255);
        }
    }
    paint_planks(out_rgba, 70, 170, 156, 114, 64);

    /* 71..72: Stone Slab Side & Top */
    paint_stone_base(out_rgba, 71, 171, 162);
    for (int x = 0; x < 16; x++) {
        set_px(out_rgba, 71, x, 7, 104, 104, 110, 255);
        set_px(out_rgba, 71, x, 8, 192, 192, 198, 255);
    }
    paint_stone_base(out_rgba, 72, 172, 168);
    paint_stone_base(out_rgba, 73, 173, 134);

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
                set_px(out_rgba, tile, cx, cy, 14, 14, 16, 205);
                if (((dir >> (step & 7)) & 1) && cx + 1 < 16) cx++;
            }
        }
    }

    /* ==================== Hand-Crafted 16x16 Item Pixel Art (96..126) ==================== */

    /* 96: Stick */
    {
        static const PalEntry pal[3] = {{'o',68,44,20,255},{'w',134,94,48,255},{'l',168,124,68,255}};
        static const char *spr[16] = {
            "................","................","............oo..","...........olo..",
            "..........olwo..",".........olwo...","........olwo....",".......olwo.....",
            "......olwo......",".....olwo.......","....olwo........","...olwo.........",
            "..olwo..........","..owo...........","..oo............","................"
        };
        paint_sprite(out_rgba, 96, spr, pal, 3);
    }

    /* 97: Coal */
    {
        static const PalEntry pal[4] = {{'o',16,16,20,255},{'d',34,34,40,255},{'m',56,56,64,255},{'l',88,88,98,255}};
        static const char *spr[16] = {
            "................","................","......oooo......","....oolmmmo.....",
            "...olmmmdmmo....","...ommdmdmdo....","..ommddmdmdmo...","..omddddmdddo...",
            "..odddmdddddo...","...odddddmdo....","...oddddddo.....","....oodddo......",
            ".....oooo.......","................","................","................"
        };
        paint_sprite(out_rgba, 97, spr, pal, 4);
    }

    /* 98..99: Iron & Gold Ingots */
    {
        static const char *ingot_spr[16] = {
            "................","................","................","................",
            ".....ooooooo....","....oLLLLLLmo...","...oLLMMMMMMmo..","..oLMMMMMMMMMdo.",
            "..oMMDDDDDDDDdo.","..oMDDDDDDDDdo..","...oDDDDDDDdo...","....oooooooo....",
            "................","................","................","................"
        };
        static const PalEntry iron_pal[4] = {{'o',74,78,86,255},{'D',154,158,166,255},{'M',212,216,222,255},{'L',248,250,255,255}};
        static const PalEntry gold_pal[4] = {{'o',124,86,14,255},{'D',204,154,28,255},{'M',248,208,52,255},{'L',255,248,148,255}};
        paint_sprite(out_rgba, 98, ingot_spr, iron_pal, 4);
        paint_sprite(out_rgba, 99, ingot_spr, gold_pal, 4);
    }

    /* 100: Diamond */
    {
        static const PalEntry pal[5] = {
            {'o',22,94,104,255},{'d',42,174,178,255},{'m',74,234,226,255},
            {'l',168,255,250,255},{'w',242,255,255,255}
        };
        static const char *spr[16] = {
            "................","................",".....oooooo.....","....olwmmmdo....",
            "...olwmmmmmdo...","..olwmmmmmmmdo..","..ommmmmmmmmdo..","..ommmmmmmmmdo..",
            "...ommmmmmmdo...","....ommmmmdo....",".....ommmdo.....","......omdo......",
            ".......oo.......","................","................","................"
        };
        paint_sprite(out_rgba, 100, spr, pal, 5);
    }

    /* 101..102: Redstone & Lapis */
    {
        static const char *dust_spr[16] = {
            "................","................","................","......ooo.......",
            "....oolmmoo.....","...olmmmmmmo....","..olmmmmmmmmo...", "..ommmmmmmmmdo..",
            "..ommmmmmmddo...","...ommmmmddo....","....oodddoo.....","......ooo.......",
            "................","................","................","................"
        };
        static const PalEntry red_pal[4] = {{'o',104,12,12,255},{'d',168,20,20,255},{'m',228,36,32,255},{'l',255,112,96,255}};
        static const PalEntry lap_pal[4] = {{'o',18,34,112,255},{'d',32,64,178,255},{'m',56,102,232,255},{'l',128,174,255,255}};
        paint_sprite(out_rgba, 101, dust_spr, red_pal, 4);
        paint_sprite(out_rgba, 102, dust_spr, lap_pal, 4);
    }

    /* 103..112: Flint, String, Feather, Leather, Gunpowder, Bone, Seeds, Wheat, Clay, Brick */
    {
        static const PalEntry flint_p[3] = {{'o',24,24,28,255},{'m',64,66,72,255},{'l',112,114,124,255}};
        static const char *flint_s[16] = {
            "................","................",".......ooo......","......olmo......",
            ".....olmmmo.....","....olmmmmo.....","...olmmmmmmo....","...ommmmmmmo....",
            "...ommmmmmmo....","....ommmmmo.....",".....ooooo......","................",
            "................","................","................","................"
        };
        paint_sprite(out_rgba, 103, flint_s, flint_p, 3);

        static const PalEntry str_p[2] = {{'o',142,144,152,255},{'w',236,238,244,255}};
        static const char *str_s[16] = {
            "................","................","......oooo......","....oowwwwo.....",
            "...owwo..owo....","...owo...owo....","....oowwwwo.....",".....owwo.......",
            "....owo.........","...owo...oo.....","...owwoowwo.....","....oooooo......",
            "................","................","................","................"
        };
        paint_sprite(out_rgba, 104, str_s, str_p, 2);

        static const PalEntry fea_p[3] = {{'o',138,138,144,255},{'w',246,246,250,255},{'s',206,204,196,255}};
        static const char *fea_s[16] = {
            "................",".........ooo....","........owwwo...",".......owwwwwo..",
            "......owwwswwo..",".....owwwswwwo..","....owwwswwo....","...owwwswwo.....",
            "...owwswwo......","...ooswo........","....oso.........","...oso..........",
            "..oso...........","..oo............","................","................"
        };
        paint_sprite(out_rgba, 105, fea_s, fea_p, 3);

        static const PalEntry lea_p[3] = {{'o',76,42,18,255},{'m',156,92,46,255},{'l',188,122,68,255}};
        static const char *lea_s[16] = {
            "................","................","...ooo....ooo...","..olmmmooommmo..",
            "..olmmmmmmmmmo..","...ommmmmmmmo...","...ommmmmmmmo...","...ommmmmmmmo..",
            "..ommmmmmmmmmo..","..ommmmmmmmmmo..","..oommmooommoo..","...oooo...ooo...",
            "................","................","................","................"
        };
        paint_sprite(out_rgba, 106, lea_s, lea_p, 3);

        static const PalEntry gun_p[3] = {{'o',44,44,48,255},{'m',96,96,102,255},{'l',138,138,146,255}};
        paint_sprite(out_rgba, 107, flint_s, gun_p, 3);

        static const PalEntry bone_p[3] = {{'o',124,118,108,255},{'w',242,238,226,255},{'s',212,206,192,255}};
        static const char *bone_s[16] = {
            "................","..........ooo...",".........owwwo..","........owwswo..",
            "........oowso...",".......owwso....","......owwso.....",".....owwso......",
            "....owwso.......","...owwso........","..oowso.........",".owwswo.........",
            ".owwwo..........","..ooo...........","................","................"
        };
        paint_sprite(out_rgba, 108, bone_s, bone_p, 3);

        static const PalEntry seed_p[3] = {{'o',38,78,24,255},{'g',96,168,52,255},{'l',154,214,88,255}};
        static const char *seed_s[16] = {
            "................","................","................","......oo........",
            ".....olgo..oo...",".....oggo.olgo..","......oo..oggo..", "...oo......oo...",
            "..olgo..oo......","..oggo.olgo.....","...oo..oggo.....","........oo......",
            "................","................","................","................"
        };
        paint_sprite(out_rgba, 109, seed_s, seed_p, 3);

        static const PalEntry wht_p[3] = {{'o',122,94,24,255},{'y',228,194,64,255},{'l',252,232,128,255}};
        static const char *wht_s[16] = {
            "................","..........oo....",".........olyo...", "........olyyo...",
            ".......olyyo....","......olyyo.....",".....olyyo......","....olyyo.......",
            "...olyyo........","...oyyo.........","..oyo...........","..oo............",
            "................","................","................","................"
        };
        paint_sprite(out_rgba, 110, wht_s, wht_p, 3);

        static const PalEntry clay_p[3] = {{'o',88,96,108,255},{'m',162,172,184,255},{'l',198,208,222,255}};
        paint_sprite(out_rgba, 111, flint_s, clay_p, 3);

        static const PalEntry brk_p[4] = {{'o',84,34,26,255},{'D',132,56,42,255},{'M',174,76,58,255},{'L',206,104,84,255}};
        static const char *brk_s[16] = {
            "................","................","................","................",
            ".....ooooooo....","....oLLLLLLmo...","...oLLMMMMMMmo..","..oLMMMMMMMMMdo.",
            "..oMMDDDDDDDDdo.","..oMDDDDDDDDdo..","...oDDDDDDDdo...","....oooooooo....",
            "................","................","................","................"
        };
        paint_sprite(out_rgba, 112, brk_s, brk_p, 4);
    }

    /* 113: APPLE (Hand-crafted glossy red apple with dark outline, specular white highlight, stem & green leaf!) */
    {
        static const PalEntry pal[7] = {
            {'o', 92, 14, 16, 255},   /* dark crimson outline */
            {'d', 164, 22, 24, 255},  /* deep red shade */
            {'r', 222, 34, 34, 255},  /* vibrant apple red */
            {'l', 252, 92, 84, 255},  /* bright red highlight */
            {'w', 255, 232, 232, 255},/* specular glint */
            {'s', 102, 64, 32, 255},  /* brown stem */
            {'g', 78, 178, 52, 255}   /* bright green leaf */
        };
        static const char *apple_spr[16] = {
            "................",
            "........ss......",
            ".......sgg......",
            "......osgg......",
            "....ooosoooo....",
            "...olwrrrrrro...",
            "..olwrrrrrrrdo..",
            "..olrrrrrrrrdo..",
            "..orrrrrrrrrdo..",
            "..orrrrrrrrddo..",
            "..orrrrrrrrddo..",
            "...orrrrrrdoo...",
            "...odrrrrdddo...",
            "....ooddddoo....",
            ".....oo..oo.....",
            "................"
        };
        paint_sprite(out_rgba, 113, apple_spr, pal, 7);
    }

    /* 114: Bread */
    {
        static const PalEntry pal[4] = {
            {'o', 96, 62, 22, 255}, {'d', 158, 108, 42, 255},
            {'m', 208, 154, 68, 255}, {'l', 242, 204, 116, 255}
        };
        static const char *spr[16] = {
            "................","................","................","......oooooo....",
            "....oollllmmmo..","...ollmmlmmlmmo.","..olmmlmmlmmmdo.","..ommmmmmmmddo..",
            "..ommmmmmmdddo..","..odddddddddo...","...ooooooooo....","................",
            "................","................","................","................"
        };
        paint_sprite(out_rgba, 114, spr, pal, 4);
    }

    /* 115..121: Meats & Rotten Flesh */
    {
        static const char *chop_spr[16] = {
            "................","................",".....oooooo.....","....olllllmo....",
            "...olmmmmmmdo...","..olmmmlmmmdo...","..ommmmmmmmmdo..","..ommmmmmmdmdo..",
            "..ommmmmddmdo...","...ommmddddo....","....oodddoo.....","......oooo......",
            "................","................","................","................"
        };
        static const PalEntry rpork[4]  = {{'o',124,54,54,255},{'d',202,102,102,255},{'m',238,148,148,255},{'l',252,202,202,255}};
        static const PalEntry cpork[4]  = {{'o',84,46,22,255}, {'d',146,84,46,255},  {'m',192,122,72,255}, {'l',228,174,118,255}};
        static const PalEntry rbeef[4]  = {{'o',98,22,22,255}, {'d',162,38,38,255},  {'m',208,64,64,255},  {'l',242,142,138,255}};
        static const PalEntry cbeef[4]  = {{'o',58,28,14,255}, {'d',98,52,28,255},   {'m',138,76,44,255},  {'l',178,118,76,255}};
        static const PalEntry rchick[4] = {{'o',134,94,82,255},{'d',212,162,146,255},{'m',242,202,188,255},{'l',255,232,224,255}};
        static const PalEntry cchick[4] = {{'o',96,52,18,255}, {'d',164,98,42,255},  {'m',208,138,68,255}, {'l',242,188,118,255}};
        static const PalEntry rotten[4] = {{'o',52,68,28,255}, {'d',88,116,48,255},  {'m',122,154,68,255}, {'l',164,132,76,255}};
        paint_sprite(out_rgba, 115, chop_spr, rpork, 4);
        paint_sprite(out_rgba, 116, chop_spr, cpork, 4);
        paint_sprite(out_rgba, 117, chop_spr, rbeef, 4);
        paint_sprite(out_rgba, 118, chop_spr, cbeef, 4);
        paint_sprite(out_rgba, 119, chop_spr, rchick, 4);
        paint_sprite(out_rgba, 120, chop_spr, cchick, 4);
        paint_sprite(out_rgba, 121, chop_spr, rotten, 4);
    }

    /* 122..124: Buckets (Empty, Water, Lava) */
    {
        static const char *bkt_spr[16] = {
            "................","................","....oooooooo....","...oLffffffMo...",
            "..oLffffffffMo..","..oMooooooooMo..","..oLMMMMMMMMDo..","..oLMMMMMMMMDo..",
            "...oLMMMMMMDo...","...oLMMMMMMDo...","...oLMMMMMMDo...","....oDDDDDDo....",
            ".....oooooo.....","................","................","................"
        };
        static const PalEntry b_emp[5] = {{'o',68,72,78,255},{'D',132,138,146,255},{'M',184,190,198,255},{'L',228,232,238,255},{'f',88,92,98,255}};
        static const PalEntry b_wat[5] = {{'o',68,72,78,255},{'D',132,138,146,255},{'M',184,190,198,255},{'L',228,232,238,255},{'f',52,126,238,255}};
        static const PalEntry b_lav[5] = {{'o',68,72,78,255},{'D',132,138,146,255},{'M',184,190,198,255},{'L',228,232,238,255},{'f',248,128,24,255}};
        paint_sprite(out_rgba, 122, bkt_spr, b_emp, 5);
        paint_sprite(out_rgba, 123, bkt_spr, b_wat, 5);
        paint_sprite(out_rgba, 124, bkt_spr, b_lav, 5);
    }

    /* 125: Bow */
    {
        static const PalEntry pal[4] = {{'o',68,42,18,255},{'w',148,98,46,255},{'l',184,132,68,255},{'s',222,222,228,255}};
        static const char *spr[16] = {
            "................","....ooo.........","....oswo........","....os.lwo......",
            "....os..lwo.....","....os...lwo....","....os....lwo...","....os....lwo...",
            "....os....lwo...","....os...lwo....","....os..lwo.....","....os.lwo......",
            "....oswo........","....ooo.........","................","................"
        };
        paint_sprite(out_rgba, 125, spr, pal, 4);
    }

    /* 126: Arrow */
    {
        static const PalEntry pal[5] = {
            {'o',68,46,24,255},{'w',148,108,58,255},{'m',186,192,200,255},
            {'l',234,238,246,255},{'f',242,242,246,255}
        };
        static const char *spr[16] = {
            "................","...........ooo..","..........olmo..",".........olmmmo.",
            ".........ommmmo.","........owmooo..",".......owwo.....","......owwo......",
            ".....owwo.......","....owwo........","..ffwwo.........","..ffwo..........",
            "..fffo..........","...ff...........","................","................"
        };
        paint_sprite(out_rgba, 126, spr, pal, 5);
    }

    /* 128..152: Tools (5 tiers x 5 kinds) */
    static const uint8_t tier_rgb[5][3] = {
        {162, 120, 64},  /* Wood */
        {138, 140, 146}, /* Stone */
        {214, 218, 224}, /* Iron */
        {248, 208, 48},  /* Gold */
        {72, 232, 222}   /* Diamond */
    };
    for (int t = 0; t < 5; t++) {
        for (int k = 0; k < 5; k++) {
            paint_tool_icon(out_rgba, 128 + t * 5 + k, k,
                            tier_rgb[t][0], tier_rgb[t][1], tier_rgb[t][2]);
        }
    }

    /* 160..175: Armor (4 tiers x 4 slots) */
    static const uint8_t armor_rgb[4][3] = {
        {162, 98, 52},   /* Leather */
        {212, 216, 224}, /* Iron */
        {248, 208, 48},  /* Gold */
        {72, 232, 222}   /* Diamond */
    };
    for (int t = 0; t < 4; t++) {
        for (int s = 0; s < 4; s++) {
            paint_armor_icon(out_rgba, 160 + t * 4 + s, s,
                             armor_rgb[t][0], armor_rgb[t][1], armor_rgb[t][2]);
        }
    }
}
