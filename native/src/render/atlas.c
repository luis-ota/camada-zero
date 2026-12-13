#include "core/render_api.h"
#include <string.h>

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
    rgba[idx + 0] = r; rgba[idx + 1] = g; rgba[idx + 2] = b; rgba[idx + 3] = a;
}

static void fill_tile(uint8_t *rgba, int tile, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            set_px(rgba, tile, x, y, r, g, b, a);
}

typedef struct { char ch; uint8_t r, g, b, a; } PalEntry;

/* Compact 16x16 pixel-art renderer from a 256-char string + palette */
static void draw_pattern16(uint8_t *rgba, int tile, const char *grid256,
                           const PalEntry *pal, int pal_count) {
    fill_tile(rgba, tile, 0, 0, 0, 0);
    for (int i = 0; i < 256 && grid256[i]; i++) {
        char c = grid256[i];
        if (c == '.' || c == ' ') continue;
        for (int p = 0; p < pal_count; p++) {
            if (pal[p].ch == c) {
                set_px(rgba, tile, i & 15, i >> 4, pal[p].r, pal[p].g, pal[p].b, pal[p].a);
                break;
            }
        }
    }
}

/* ==================== Procedural Block Textures ==================== */

static void paint_dirt(uint8_t *rgba, int tile, uint32_t seed) {
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        uint32_t h = px_hash((uint32_t)x, (uint32_t)y, seed);
        int m = (int)(h % 16), r = 132, g = 92, b = 60;
        if (m <= 1)      { r = 98;  g = 66;  b = 42; }
        else if (m == 2) { r = 158; g = 114; b = 78; }
        else if (m == 3) { r = 148; g = 142; b = 134; }
        else { int n = (int)((h >> 8) % 23) - 11; r += n; g += (n * 3) / 4; b += n / 2; }
        set_px(rgba, tile, x, y, clamp_u8(r), clamp_u8(g), clamp_u8(b), 255);
    }
}

static void paint_stone(uint8_t *rgba, int tile, uint32_t seed, int base_v) {
    for (int y = 0; y < 16; y++) {
        int band = (y == 3 || y == 9 || y == 14) ? -8 : ((y == 4 || y == 10) ? 7 : 0);
        for (int x = 0; x < 16; x++) {
            uint32_t h = px_hash((uint32_t)x, (uint32_t)y, seed);
            uint32_t h2 = px_hash((uint32_t)(x >> 1), (uint32_t)y, seed + 71);
            int v = base_v + band + (int)(h % 19) - 9 + (int)(h2 % 13) - 6;
            set_px(rgba, tile, x, y, clamp_u8(v), clamp_u8(v + 1), clamp_u8(v + 4), 255);
        }
    }
}

static void paint_cobble(uint8_t *rgba, int tile, uint32_t seed, bool mossy) {
    static const uint8_t mask[16][16] = {
        {0,1,1,1,1,0,2,2,2,2,2,0,1,1,1,0},{1,2,2,2,1,0,1,2,2,2,1,0,2,2,1,1},
        {1,2,2,1,1,0,1,1,1,1,1,0,1,2,1,1},{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {2,2,1,0,1,1,1,1,1,1,0,2,2,2,1,0},{1,2,1,0,2,2,2,2,1,1,0,1,2,2,1,0},
        {1,1,1,0,1,2,1,1,1,0,0,1,1,1,1,0},{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,1,1,1,0,2,2,2,1,0,1,1,1,1,1,0},{2,2,2,1,0,1,2,2,1,0,2,2,2,1,1,0},
        {1,2,1,1,0,1,1,1,1,0,1,1,1,1,0,0},{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {1,2,2,0,1,1,2,2,1,1,0,1,2,2,2,1},{1,2,1,0,1,2,2,1,1,1,0,1,2,1,1,1},
        {1,1,1,0,1,1,1,1,1,0,0,1,1,1,1,0},{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0}
    };
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        uint32_t h = px_hash((uint32_t)x, (uint32_t)y, seed);
        int n = (int)(h % 15) - 7;
        uint8_t m = mask[y][x];
        if (mossy && (m == 0 || (h % 5 == 0)))
            set_px(rgba, tile, x, y, clamp_u8(58 + n), clamp_u8(114 + n), clamp_u8(48 + n / 2), 255);
        else {
            int v = (m == 0) ? 64 + n / 2 : (m == 2 ? 148 + n : 116 + n);
            set_px(rgba, tile, x, y, clamp_u8(v), clamp_u8(v + (m != 0)), clamp_u8(v + 3 + (m == 2)), 255);
        }
    }
}

static void paint_ore(uint8_t *rgba, int tile, uint32_t seed,
                      uint8_t r0, uint8_t g0, uint8_t b0, uint8_t r1, uint8_t g1, uint8_t b1) {
    paint_stone(rgba, tile, 104, 124);
    static const int cl[4][2] = {{3, 3}, {10, 4}, {5, 10}, {11, 11}};
    for (int c = 0; c < 4; c++) {
        int cx = cl[c][0] + (int)(px_hash((uint32_t)c, 1, seed) % 2) - 1;
        int cy = cl[c][1] + (int)(px_hash(2, (uint32_t)c, seed) % 2) - 1;
        set_px(rgba, tile, cx, cy, r1, g1, b1, 255);
        set_px(rgba, tile, cx + 1, cy, r0, g0, b0, 255);
        set_px(rgba, tile, cx, cy + 1, r0, g0, b0, 255);
        set_px(rgba, tile, cx + 1, cy + 1, clamp_u8(r0 - 34), clamp_u8(g0 - 34), clamp_u8(b0 - 34), 255);
        set_px(rgba, tile, cx - 1, cy + 1, clamp_u8(r0 - 20), clamp_u8(g0 - 20), clamp_u8(b0 - 20), 255);
    }
}

static void paint_mineral_block(uint8_t *rgba, int tile, uint8_t r, uint8_t g, uint8_t b) {
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        bool outer = (x == 0 || y == 0 || x == 15 || y == 15);
        bool top_l = (x == 1 && y >= 1 && y <= 14) || (y == 1 && x >= 1 && x <= 14);
        bool bot_r = (x == 14 && y >= 2 && y <= 14) || (y == 14 && x >= 2 && x <= 14);
        bool glint = ((x + y == 6 || x + y == 7) && x >= 2 && x <= 6 && y >= 2 && y <= 6);
        int d = outer ? -52 : top_l ? 32 : bot_r ? -26 : glint ? 48 : (((x + y) % 3 == 0) ? 6 : -4);
        set_px(rgba, tile, x, y, clamp_u8(r + d), clamp_u8(g + d), clamp_u8(b + d), 255);
    }
}

static void paint_planks(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b) {
    for (int y = 0; y < 16; y++) {
        int pr = y / 4, ly = y % 4;
        for (int x = 0; x < 16; x++) {
            int v_seam = (pr % 2 == 0) ? (x == 0) : (x == 8);
            int d = (int)(px_hash((uint32_t)(x >> 1), (uint32_t)y, seed) % 15) - 7;
            if (ly == 0 || v_seam) d = -42; else if (ly == 1) d += 12; else if (ly == 3) d -= 10;
            set_px(rgba, tile, x, y, clamp_u8(r + d), clamp_u8(g + d), clamp_u8(b + d), 255);
        }
    }
}

static void paint_log_top(uint8_t *rgba, int tile, int br, int bg, int bb, int wr, int wg, int wb) {
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        int dx = x < 8 ? 7 - x : x - 8, dy = y < 8 ? 7 - y : y - 8;
        int ring = dx > dy ? dx : dy;
        int n = (int)(px_hash((uint32_t)x, (uint32_t)y, (uint32_t)(tile + 50)) % 11) - 5;
        if (ring >= 6) {
            int off = (ring == 6) ? 20 : 0;
            set_px(rgba, tile, x, y, clamp_u8(br + off + n), clamp_u8(bg + off + n), clamp_u8(bb + off + n), 255);
        } else {
            int d = (ring % 2 == 0) ? 14 : -14;
            set_px(rgba, tile, x, y, clamp_u8(wr + d + n), clamp_u8(wg + d + n), clamp_u8(wb + d + n), 255);
        }
    }
}

static void paint_log_side(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b, bool birch) {
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        int n = (int)(px_hash((uint32_t)x, (uint32_t)(y >> 1), seed) % 19) - 9;
        if (birch) {
            uint32_t sh = px_hash((uint32_t)(x >> 2), (uint32_t)y, seed + 17);
            if ((sh % 9 == 0) && (x % 4 != 3)) set_px(rgba, tile, x, y, 42, 40, 38, 255);
            else if (sh % 9 == 1) set_px(rgba, tile, x, y, 165, 160, 152, 255);
            else { int v = 232 + n / 2; set_px(rgba, tile, x, y, clamp_u8(v), clamp_u8(v - 3), clamp_u8(v - 10), 255); }
        } else {
            int ridge = (x % 4 == 0) ? -26 : (x % 4 == 1) ? 14 : (x % 4 == 2) ? -6 : 6;
            if ((px_hash((uint32_t)x, (uint32_t)y, seed + 3) % 13) == 0) ridge -= 16;
            set_px(rgba, tile, x, y, clamp_u8(r + ridge + n), clamp_u8(g + ridge + n), clamp_u8(b + ridge + n), 255);
        }
    }
}

static void paint_leaves(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b) {
    static const char *lmap =
        "1220123201221022" "2321232112321123" "1210121022210232" "0112210123201221"
        "2232102232112101" "1221012321223212" "0121222102322121" "1232210122210120"
        "2321012231012232" "1210223210223221" "0122232112321012" "1221121022211223"
        "2310210123102321" "1221222212212210" "0132102321021012" "1221012210122121";
    for (int i = 0; i < 256; i++) {
        char m = lmap[i];
        int x = i & 15, y = i >> 4;
        if (m == '0') set_px(rgba, tile, x, y, 0, 0, 0, 0);
        else {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, seed) % 15) - 7;
            int d = (m == '1') ? -26 : (m == '3') ? 26 : 0;
            set_px(rgba, tile, x, y, clamp_u8(r + d + n), clamp_u8(g + d + n), clamp_u8(b + d + n / 2), 255);
        }
    }
}

static void paint_wool(uint8_t *rgba, int tile, uint32_t seed, int r, int g, int b) {
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        int n = (int)(px_hash((uint32_t)x, (uint32_t)y, seed) % 19) - 9;
        int w = (((x ^ y) & 1) == 0) ? 7 : -7;
        set_px(rgba, tile, x, y, clamp_u8(r + n + w), clamp_u8(g + n + w), clamp_u8(b + n + w), 255);
    }
}

static void paint_realm_blocks(uint8_t *rgba) {
    /* Fractured basalt, porous ivory stone, prismatic glass and violet masonry. */
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        uint32_t h = px_hash((uint32_t)x, (uint32_t)y, 176);
        int grain = (int)(h % 13) - 6;
        int seam = (x + y / 2 + (y / 4) * 2) % 8;
        int ash = grain + (seam == 0 ? -32 : seam == 1 ? 19 : (int)((h >> 8) % 23) - 11);
        set_px(rgba, 176, x, y, clamp_u8(107 + ash), clamp_u8(43 + ash / 2), clamp_u8(51 + ash / 2), 255);
        set_px(rgba, 180, x, y, clamp_u8(107 + ash), clamp_u8(43 + ash / 2), clamp_u8(51 + ash / 2), 255);

        uint32_t pore = px_hash((uint32_t)(x / 2), (uint32_t)(y / 2), 177);
        int chalk = grain + (pore % 6 == 0 ? (y % 2 ? 15 : -40) : (int)(pore % 19) - 9);
        set_px(rgba, 177, x, y, clamp_u8(224 + chalk), clamp_u8(220 + chalk), clamp_u8(171 + chalk), 255);

        int u = (x + y) % 8, v = (x + 16 - y) % 8;
        int facet = (u == 0 || v == 0) ? 94 : (u < v ? 32 : -28);
        set_px(rgba, 178, x, y, clamp_u8(93 + facet), clamp_u8(205 + facet), clamp_u8(239 + facet / 2), 255);

        int bx = (x + (y / 4) * 4) % 8, by = y % 4;
        int bevel = (bx == 0 || by == 0) ? -32 : (bx == 1 || by == 1) ? 26 : grain;
        set_px(rgba, 179, x, y, clamp_u8(48 + bevel), clamp_u8(34 + bevel), clamp_u8(79 + bevel * 2), 255);
    }

    /* Hot inclusions in the same rock as the surrounding cinderstone. */
    static const int sparks[][2] = {{3, 3}, {11, 5}, {6, 9}, {12, 13}, {2, 12}};
    for (size_t i = 0; i < sizeof(sparks) / sizeof(sparks[0]); i++) {
        int x = sparks[i][0], y = sparks[i][1];
        set_px(rgba, 180, x + 1, y - 2, 255, 96, 22, 255);
        set_px(rgba, 180, x, y - 1, 255, 187, 40, 255);
        set_px(rgba, 180, x + 1, y - 1, 233, 65, 17, 255);
        set_px(rgba, 180, x - 1, y, 255, 136, 24, 255);
        set_px(rgba, 180, x, y, 255, 250, 151, 255);
        set_px(rgba, 180, x, y + 1, 238, 65, 19, 255);
    }

    /* A round fire well, a diamond rift and a four-pointed trophy star. */
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        int dx = x < 8 ? 7 - x : x - 8, dy = y < 8 ? 7 - y : y - 8;
        int radius = dx * dx + dy * dy;
        int diamond = dx + dy;
        bool stud = dx == 6 && dy == 6;
        bool mote = px_hash((uint32_t)x, (uint32_t)y, 181) % 17 == 0;
        if (stud || (radius >= 22 && radius <= 32))
            set_px(rgba, 181, x, y, 255, 220, 98, 255);
        else if (radius < 42) {
            int heat = radius * 5 + (mote ? 70 : 0);
            set_px(rgba, 181, x, y, clamp_u8(62 + heat), clamp_u8(9 + heat / 3), 35, 255);
        } else set_px(rgba, 181, x, y, 46, 23, 37, 255);

        if (stud || diamond == 6) set_px(rgba, 182, x, y, 129, 255, 218, 255);
        else if (diamond == 5 || diamond == 7) set_px(rgba, 182, x, y, 24, 143, 154, 255);
        else if (diamond < 5 && mote) set_px(rgba, 182, x, y, 216, 161, 255, 255);
        else set_px(rgba, 182, x, y, 30, 16, diamond < 5 ? 78 : 42, 255);

        int ray = diamond + 2 * (dx < dy ? dx : dy);
        if (ray <= 4) set_px(rgba, 183, x, y, 255, 255, 226, 255);
        else if (ray <= 6) set_px(rgba, 183, x, y, 255, 191, 46, 255);
        else if (radius < 22) set_px(rgba, 183, x, y, 219, 79, 119, 255);
        else if (mote) set_px(rgba, 183, x, y, 164, 192, 255, 255);
        else set_px(rgba, 183, x, y, 42, 30, 89, 255);
    }
}

/* ==================== Shared Tool & Armor Sprite Tables ==================== */

static void paint_tool_icon(uint8_t *rgba, int tile, int kind, uint8_t hr, uint8_t hg, uint8_t hb) {
    PalEntry pal[8] = {
        {'O', clamp_u8(hr / 3), clamp_u8(hg / 3), clamp_u8(hb / 3), 255},
        {'D', clamp_u8((int)hr - 36), clamp_u8((int)hg - 36), clamp_u8((int)hb - 36), 255},
        {'M', hr, hg, hb, 255},
        {'L', clamp_u8((int)hr + 46), clamp_u8((int)hg + 46), clamp_u8((int)hb + 46), 255},
        {'k', 74, 48, 22, 255}, {'w', 132, 92, 46, 255}, {'h', 168, 124, 68, 255}, {'g', 96, 98, 106, 255}
    };
    static const char *grids[5] = {
        /* 0: Pickaxe */
        "................" ".....OOOOOO....." "....OLLLLMMO...." "...OLMDOOOMMO..."
        "...OOD...OkMMO.." "..........hwMO.." ".........hwOMO.." "........hwO.MO.."
        ".......hwO..MO.." "......hwO...DO.." ".....hwO....OO.." "....hwO........."
        "...hwO.........." "..hwO..........." "..wk............" "................",
        /* 1: Axe */
        "................" "........OOOO...." ".......OLLMOO..." "......OLLMMMO..."
        ".....OLMMMDMO..." ".....OLMMOhwO..." ".....ODDOhwO...." "......OOhwO....."
        ".......hwO......" "......hwO......." ".....hwO........" "....hwO........."
        "...hwO.........." "..hwO..........." "..wk............" "................",
        /* 2: Shovel */
        "................" "..........OOOO.." ".........OLLMO.." "........OLMMMO.."
        "........OMMMDO.." "........hwMDO..." ".......hwkOO...." "......hwO......."
        ".....hwO........" "....hwO........." "...hwO.........." "..hwO..........."
        "..wk............" "................" "................" "................",
        /* 3: Sword */
        "................" "............OOO." "...........OLMO." "..........OLMDO."
        ".........OLMDO.." "........OLMDO..." ".......OLMDO...." "......OLMDO....."
        "..OO.OLMDO......" "..OggLMDO......." "...OggDO........" "...hwggO........"
        "..hwO.OO........" "..wk............" "................" "................",
        /* 4: Hoe */
        "................" "......OOOOOO...." ".....OLLMMLOO..." ".....ODDDOMkO..."
        ".........hwO...." "........hwO....." ".......hwO......" "......hwO......."
        ".....hwO........" "....hwO........." "...hwO.........." "..hwO..........."
        "..wk............" "................" "................" "................"
    };
    draw_pattern16(rgba, tile, grids[kind], pal, 8);
}

static void paint_armor_icon(uint8_t *rgba, int tile, int slot, uint8_t r, uint8_t g, uint8_t b) {
    PalEntry pal[4] = {
        {'O', clamp_u8(r / 3), clamp_u8(g / 3), clamp_u8(b / 3), 255},
        {'D', clamp_u8((int)r - 36), clamp_u8((int)g - 36), clamp_u8((int)b - 36), 255},
        {'M', r, g, b, 255},
        {'L', clamp_u8((int)r + 42), clamp_u8((int)g + 42), clamp_u8((int)b + 42), 255}
    };
    static const char *grids[4] = {
        /* Helmet */
        "................" "................" "....OOOOOOOO...." "...OLLLLMMMDO..."
        "..OLLMMMMMMMDO.." "..OLMMMMMMMMDO.." "..OMMOOOOOOMDO.." "..OMMO....OMDO.."
        "..OMMO....OMDO.." "..ODDO....ODDO.." "...OO......OO..." "................"
        "................" "................" "................" "................",
        /* Chestplate */
        "................" "..OOOO....OOOO.." ".OLLMMOOOOLLMDO." ".OLMMMMMMMMMMDO."
        ".OLMMMMMMMMMMDO." ".OOMMMMMMMMMDOO." "..OOMMMMMMMDOO.." "...OLMMMMMMDO..."
        "...OMMMMMMMDO..." "...OMMMMMMMDO..." "...OMMMMMMMDO..." "...ODDDDDDDDO..."
        "....OOOOOOOO...." "................" "................" "................",
        /* Leggings */
        "................" "...OOOOOOOOOO..." "...OLLMMMMMDO..." "...OLMMMMMMDO..."
        "...OMMMOOMMDO..." "...OMMO..OMDO..." "...OMMO..OMDO..." "...OMMO..OMDO..."
        "...OMMO..OMDO..." "...OMMO..OMDO..." "...ODDO..ODDO..." "...OOOO..OOOO..."
        "................" "................" "................" "................",
        /* Boots */
        "................" "................" "................" "................"
        "................" "..OOOO....OOOO.." "..OLMO....OLMO.." "..OMDO....OMDO.."
        ".OLMDO....OMDLO." ".OMMMO....OMMMO." ".ODDDDO..ODDDDO." ".OOOOOO..OOOOOO."
        "................" "................" "................" "................"
    };
    draw_pattern16(rgba, tile, grids[slot], pal, 4);
}

void atlas_generate_rgba(uint8_t *out_rgba) {
    memset(out_rgba, 0, ATLAS_W * ATLAS_H * 4);
    fill_tile(out_rgba, 0, 255, 255, 255, 255);

    /* 1..2: Grass Top & Side */
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        uint32_t h = px_hash((uint32_t)x, (uint32_t)y, 101);
        int m = (int)(h % 10), r = 92, g = 164, b = 56;
        if (m == 0) { r = 68; g = 132; b = 40; } else if (m == 1) { r = 118; g = 188; b = 70; }
        else { int n = (int)((h >> 8) % 21) - 10; r += n; g += n; b += n / 2; }
        set_px(out_rgba, 1, x, y, clamp_u8(r), clamp_u8(g), clamp_u8(b), 255);
    }
    paint_dirt(out_rgba, 2, 103);
    static const int overhang[16] = {3,4,5,4,3,4,6,5,3,4,5,4,3,5,4,3};
    for (int x = 0; x < 16; x++) {
        int oh = overhang[x];
        for (int y = 0; y < oh; y++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 101) % 21) - 10;
            int sh = (y == oh - 1) ? -14 : (y == 0 ? 12 : 0);
            set_px(out_rgba, 2, x, y, clamp_u8(90 + n + sh), clamp_u8(162 + n + sh), clamp_u8(54 + n / 2 + sh / 2), 255);
        }
        if (oh < 16) set_px(out_rgba, 2, x, oh, 82, 54, 34, 255);
    }

    /* 3..15: Dirt, Stone, Cobble, Bedrock, Sand, Gravel, Sandstone, Clay, Mossy, Obsidian, Snow */
    paint_dirt(out_rgba, 3, 103);
    paint_stone(out_rgba, 4, 104, 126);
    paint_cobble(out_rgba, 5, 105, false);
    paint_stone(out_rgba, 6, 106, 48);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        uint32_t h = px_hash((uint32_t)x, (uint32_t)y, 606);
        if (h % 3 == 0) set_px(out_rgba, 6, x, y, 22, 22, 26, 255);
        else if (h % 5 == 0) set_px(out_rgba, 6, x, y, 88, 88, 92, 255);
    }
    for (int y = 0; y < 16; y++) {
        int rp = (y % 4 == 0) ? 6 : (y % 4 == 2 ? -6 : 0);
        for (int x = 0; x < 16; x++) {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 107) % 17) - 8;
            set_px(out_rgba, 7, x, y, clamp_u8(224 + rp + n), clamp_u8(208 + rp + n), clamp_u8(152 + n), 255);
            uint32_t hg = px_hash((uint32_t)x, (uint32_t)y, 108);
            int gv = (hg % 4 == 0) ? 94 : (hg % 4 == 1) ? 148 : 122, gw = (hg % 3 == 0) ? 8 : 0;
            set_px(out_rgba, 8, x, y, clamp_u8(gv + gw), clamp_u8(gv + gw / 2), clamp_u8(gv), 255);
            int ns = (int)(px_hash((uint32_t)x, (uint32_t)y, 109) % 15) - 7;
            int d = (x == 0 || y == 0 || x == 15 || y == 15) ? -14 : 0;
            set_px(out_rgba, 9,  x, y, clamp_u8(220 + ns + d), clamp_u8(202 + ns + d), clamp_u8(146 + ns + d), 255);
            set_px(out_rgba, 11, x, y, clamp_u8(202 + ns), clamp_u8(184 + ns), clamp_u8(130 + ns), 255);
            int sb = (y < 3) ? 14 : (y == 3 || y == 11) ? -22 : (y == 4 ? 8 : 0);
            int sc = (y >= 5 && y <= 9 && x % 4 == 0) ? -14 : 0;
            set_px(out_rgba, 10, x, y, clamp_u8(216 + sb + ns + sc), clamp_u8(198 + sb + ns + sc), clamp_u8(142 + sb + ns + sc), 255);
        }
    }
    paint_stone(out_rgba, 12, 112, 158);
    paint_cobble(out_rgba, 13, 113, true);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        uint32_t h = px_hash((uint32_t)x, (uint32_t)y, 114);
        if (h % 9 == 0) set_px(out_rgba, 14, x, y, 72, 46, 112, 255);
        else if (h % 4 == 0) set_px(out_rgba, 14, x, y, 18, 12, 30, 255);
        else set_px(out_rgba, 14, x, y, 36, 24, 58, 255);
        int sn = (int)(px_hash((uint32_t)x, (uint32_t)y, 115) % 11) - 5;
        set_px(out_rgba, 15, x, y, clamp_u8(242 + sn), clamp_u8(248 + sn), 255, 255);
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

    /* 28..31: Tall Grass, Flowers, Sugar Cane */
    {
        static const PalEntry gp[3] = {{'d',46,112,32,255},{'g',78,156,48,255},{'l',112,188,66,255}};
        draw_pattern16(out_rgba, 28,
            "................" "................" ".......l........" "..l....g...l...."
            "...g...g..g....." "...g..dg..g..l.." ".l.gd.dg..gd.g.." "..g.d.gg.dgd.g.."
            "..g.g.gg.gg..g.." "..gdg.gg.gg.dg.." "..ggg.dgdgg.gg.." ".dggggdggggdgg.."
            ".dggggdggggdgg.." ".ddggddggggddg.." "..ddd..dddd.dd.." "..ddd..dddd.dd..", gp, 3);
        static const PalEntry frp[6] = {{'d',36,98,28,255},{'g',62,142,44,255},{'o',128,16,16,255},{'r',220,34,32,255},{'h',252,92,78,255},{'c',38,24,24,255}};
        draw_pattern16(out_rgba, 29,
            "................" "................" "......oooo......" ".....ohrrro....."
            "....ohrrccro...." "....orrcrcro...." ".....orrrro....." "......oooo......"
            ".......gd......." ".....g.gd......." "......ggd.g....." ".......gdg......"
            ".......gd......." ".......gd......." ".......dd......." "................", frp, 6);
        static const PalEntry fyp[5] = {{'d',36,98,28,255},{'g',62,142,44,255},{'o',164,126,18,255},{'y',246,214,42,255},{'l',255,246,138,255}};
        draw_pattern16(out_rgba, 30,
            "................" "................" "................" "......oooo......"
            ".....ollyyo....." "....ollyyyyo...." ".....oyyyyo....." "......oooo......"
            ".......gd......." "......ggd......." ".......gdg......" ".......gd......."
            ".......gd......." ".......dd......." "................" "................", fyp, 5);
        static const PalEntry scp[3] = {{'d',76,136,48,255},{'g',124,192,82,255},{'l',164,224,114,255}};
        draw_pattern16(out_rgba, 31,
            "..dg......dg...." "..lg..dg..lg...." "..dg..lg..dg...." "..dg..dg..dg...."
            "..dd..dg..dd...." "..lg..dd..lg...." "..dg..lg..dg...." "..dg..dg..dg...."
            "..dg..dg..dg...." "..dd..dd..dd...." "..lg..lg..lg...." "..dg..dg..dg...."
            "..dg..dg..dg...." "..dd..dg..dd...." "..lg..dd..lg...." "..dg..dg..dg....", scp, 3);
    }

    /* 32..41: Ores & Mineral Blocks */
    paint_ore(out_rgba, 32, 201, 32, 32, 36, 62, 62, 68);
    paint_ore(out_rgba, 33, 202, 212, 168, 138, 242, 208, 182);
    paint_ore(out_rgba, 34, 203, 242, 198, 42, 255, 244, 128);
    paint_ore(out_rgba, 35, 204, 62, 226, 216, 156, 255, 250);
    paint_ore(out_rgba, 36, 205, 216, 28, 28, 255, 96, 86);
    paint_ore(out_rgba, 37, 206, 38, 78, 212, 98, 148, 255);
    paint_mineral_block(out_rgba, 38, 44, 44, 50);
    paint_mineral_block(out_rgba, 39, 212, 216, 222);
    paint_mineral_block(out_rgba, 40, 246, 204, 46);
    paint_mineral_block(out_rgba, 41, 78, 228, 220);

    /* 42..47: Glass, Brick, Glowstone, Ice, Cactus */
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        bool out = (x == 0 || y == 0 || x == 15 || y == 15), in = (x == 1 || y == 1 || x == 14 || y == 14);
        bool sh = ((x + y == 5) && x >= 2 && x <= 4) || ((x + y == 25) && x >= 11 && x <= 13);
        if (out) set_px(out_rgba, 42, x, y, 164, 214, 232, 245);
        else if (in) set_px(out_rgba, 42, x, y, 214, 242, 252, 150);
        else if (sh) set_px(out_rgba, 42, x, y, 245, 255, 255, 220);
        else set_px(out_rgba, 42, x, y, 168, 224, 244, 26);

        int ly = y % 4, lx = ((y / 4) % 2 == 0) ? (x % 8) : ((x + 4) % 8);
        if (ly == 0 || lx == 0) set_px(out_rgba, 43, x, y, 184, 178, 168, 255);
        else {
            int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 143) % 19) - 9;
            int bv = (ly == 1) ? 14 : (ly == 3 ? -12 : 0);
            set_px(out_rgba, 43, x, y, clamp_u8(162 + n + bv), clamp_u8(70 + n / 2 + bv / 2), clamp_u8(54 + n / 2), 255);
        }

        uint32_t hg = px_hash((uint32_t)(x >> 1), (uint32_t)(y >> 1), 144);
        if ((x % 4 == 0 && (hg & 1)) || (y % 4 == 0 && (hg & 2))) set_px(out_rgba, 44, x, y, 152, 98, 38, 255);
        else if (hg % 3 == 0) set_px(out_rgba, 44, x, y, 255, 242, 164, 255);
        else set_px(out_rgba, 44, x, y, 238, 186, 84, 255);

        bool ig = ((x + y) % 8 == 0) || ((x + y) % 8 == 1 && x % 3 == 0);
        set_px(out_rgba, 45, x, y, ig ? 218 : 138, ig ? 242 : 192, 255, 190);

        int cn = (int)(px_hash((uint32_t)x, (uint32_t)y, 146) % 15) - 7;
        set_px(out_rgba, 46, x, y, clamp_u8(62 + cn), clamp_u8(136 + cn), clamp_u8(48 + cn), 255);
        int rib = (x % 4 == 0) ? -26 : (x % 4 == 1 ? 12 : 0);
        if (x % 4 == 2 && y % 4 == 1) set_px(out_rgba, 47, x, y, 232, 226, 196, 255);
        else set_px(out_rgba, 47, x, y, clamp_u8(56 + rib + cn / 2), clamp_u8(128 + rib + cn / 2), clamp_u8(46 + rib / 2), 255);
    }

    /* 48..54: Crafting Table, Furnace, Chest */
    paint_planks(out_rgba, 48, 148, 170, 122, 68);
    paint_planks(out_rgba, 49, 149, 166, 118, 66);
    for (int i = 0; i < 16; i++) {
        set_px(out_rgba, 48, i, 0, 74, 48, 24, 255); set_px(out_rgba, 48, i, 15, 74, 48, 24, 255);
        set_px(out_rgba, 48, 0, i, 74, 48, 24, 255); set_px(out_rgba, 48, 15, i, 74, 48, 24, 255);
        set_px(out_rgba, 48, i, 5, 62, 40, 20, 255); set_px(out_rgba, 48, i, 10, 62, 40, 20, 255);
        set_px(out_rgba, 48, 5, i, 62, 40, 20, 255); set_px(out_rgba, 48, 10, i, 62, 40, 20, 255);
        set_px(out_rgba, 49, i, 0, 74, 48, 24, 255); set_px(out_rgba, 49, i, 1, 96, 66, 36, 255);
    }
    for (int y = 4; y <= 12; y++) {
        set_px(out_rgba, 49, 4, y, 178, 186, 196, 255); set_px(out_rgba, 49, 5, y, 138, 146, 156, 255);
        set_px(out_rgba, 49, 11, y, 88, 58, 30, 255);
    }
    for (int x = 9; x <= 13; x++) set_px(out_rgba, 49, x, 4, 158, 164, 172, 255);

    paint_stone(out_rgba, 52, 152, 122);
    paint_stone(out_rgba, 50, 152, 122);
    paint_stone(out_rgba, 51, 152, 122);
    for (int i = 0; i < 16; i++) {
        set_px(out_rgba, 50, i, 0, 72, 72, 76, 255); set_px(out_rgba, 50, i, 15, 72, 72, 76, 255);
        set_px(out_rgba, 51, i, 0, 72, 72, 76, 255); set_px(out_rgba, 51, i, 15, 72, 72, 76, 255);
    }
    for (int y = 9; y <= 14; y++) for (int x = 3; x <= 12; x++) {
        set_px(out_rgba, 50, x, y, 24, 24, 28, 255);
        set_px(out_rgba, 51, x, y, y >= 11 ? 255 : 238, y >= 12 ? 228 : (y == 11 ? 156 : 92), 26, 255);
    }
    for (int y = 3; y <= 6; y++) for (int x = 4; x <= 11; x++) {
        set_px(out_rgba, 50, x, y, 36, 36, 40, 255); set_px(out_rgba, 51, x, y, 36, 36, 40, 255);
    }

    paint_planks(out_rgba, 54, 154, 168, 118, 56);
    paint_planks(out_rgba, 53, 154, 168, 118, 56);
    for (int i = 0; i < 16; i++) {
        set_px(out_rgba, 53, i, 0, 68, 46, 22, 255); set_px(out_rgba, 53, i, 15, 68, 46, 22, 255);
        set_px(out_rgba, 53, 0, i, 68, 46, 22, 255); set_px(out_rgba, 53, 15, i, 68, 46, 22, 255);
        set_px(out_rgba, 53, i, 5, 52, 34, 16, 255);
        set_px(out_rgba, 54, i, 0, 68, 46, 22, 255); set_px(out_rgba, 54, i, 15, 68, 46, 22, 255);
        set_px(out_rgba, 54, i, 5, 52, 34, 16, 255);
    }
    for (int y = 4; y <= 7; y++) for (int x = 7; x <= 8; x++)
        set_px(out_rgba, 53, x, y, y == 4 ? 236 : 194, y == 4 ? 236 : 196, 206, 255);

    /* 55: Torch */
    {
        static const PalEntry tp[7] = {
            {'o',74,48,22,255},{'w',142,98,48,255},{'l',176,128,68,255},
            {'r',238,92,24,255},{'a',255,168,32,255},{'y',255,232,86,255},{'h',255,252,210,255}
        };
        draw_pattern16(out_rgba, 55,
            "................" "................" ".......a........" "......aya......."
            ".......hy......." ".......ya......." ".......rw......." ".......lw......."
            ".......wo......." ".......lw......." ".......wo......." ".......lw......."
            ".......wo......." ".......lw......." ".......wo......." ".......oo.......", tp, 7);
    }

    /* 56..63: TNT, Water, Lava, Farmland, Wheat, Ladder, Door */
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        int n = (int)(px_hash((uint32_t)x, (uint32_t)y, 156) % 17) - 8;
        if (x <= 1 || y <= 1 || x >= 14 || y >= 14) set_px(out_rgba, 56, x, y, clamp_u8(192 + n), 44, 38, 255);
        else set_px(out_rgba, 56, x, y, clamp_u8(74 + n), clamp_u8(70 + n), clamp_u8(66 + n), 255);
        if (y >= 5 && y <= 10) {
            int s = (y == 5 || y == 10) ? -14 : 0;
            set_px(out_rgba, 57, x, y, clamp_u8(238 + s), clamp_u8(236 + s), clamp_u8(230 + s), 255);
        } else {
            int s = (x % 3 == 0) ? -22 : (x % 3 == 1 ? 14 : 0);
            set_px(out_rgba, 57, x, y, clamp_u8(194 + s), clamp_u8(44 + s / 4), clamp_u8(38 + s / 4), 255);
        }
        int wv = (x + y * 2) % 8;
        set_px(out_rgba, 58, x, y, wv == 0 ? 108 : (wv == 1 || wv == 4 ? 64 : 42), wv == 0 ? 182 : (wv == 1 || wv == 4 ? 136 : 104), wv == 0 ? 248 : (wv == 1 || wv == 4 ? 224 : 206), wv == 0 ? 185 : 175);
        uint32_t hl = px_hash((uint32_t)(x >> 1), (uint32_t)(y >> 1), 159);
        if (hl % 5 == 0) set_px(out_rgba, 59, x, y, 255, 232, 82, 255);
        else if (hl % 5 <= 2) set_px(out_rgba, 59, x, y, 242, 118, 24, 255);
        else set_px(out_rgba, 59, x, y, 186, 42, 14, 255);
        int rg = (y % 4 == 0) ? -28 : (y % 4 == 1 ? 10 : 0), fn = (int)(px_hash((uint32_t)x, (uint32_t)y, 160) % 13) - 6;
        set_px(out_rgba, 60, x, y, clamp_u8(94 + rg + fn), clamp_u8(62 + rg + fn / 2), clamp_u8(40 + rg / 2), 255);
    }
    for (int x = 2; x <= 4; x++) set_px(out_rgba, 57, x, 6, 26, 26, 28, 255);
    for (int y = 6; y <= 9; y++) {
        set_px(out_rgba, 57, 3, y, 26, 26, 28, 255); set_px(out_rgba, 57, 6, y, 26, 26, 28, 255);
        set_px(out_rgba, 57, 9, y, 26, 26, 28, 255); set_px(out_rgba, 57, 12, y, 26, 26, 28, 255);
    }
    set_px(out_rgba, 57, 7, 7, 26, 26, 28, 255); set_px(out_rgba, 57, 8, 8, 26, 26, 28, 255);
    for (int x = 11; x <= 13; x++) set_px(out_rgba, 57, x, 6, 26, 26, 28, 255);
    for (int x = 2; x <= 14; x += 3) for (int y = 3; y < 16; y++) {
        set_px(out_rgba, 61, x, y, y < 8 ? 236 : 168, y < 8 ? 202 : 156, 46, 255);
        if (y >= 4 && y <= 7) set_px(out_rgba, 61, x + 1, y, 212, 172, 36, 255);
    }
    for (int y = 0; y < 16; y++) {
        set_px(out_rgba, 62, 2, y, 152, 112, 60, 255); set_px(out_rgba, 62, 3, y, 108, 74, 38, 255);
        set_px(out_rgba, 62, 12, y, 152, 112, 60, 255); set_px(out_rgba, 62, 13, y, 108, 74, 38, 255);
        if (y == 2 || y == 6 || y == 10 || y == 14) for (int x = 3; x <= 12; x++) {
            set_px(out_rgba, 62, x, y, 168, 126, 70, 255);
            if (y + 1 < 16) set_px(out_rgba, 62, x, y + 1, 98, 66, 34, 255);
        }
    }
    paint_planks(out_rgba, 63, 163, 156, 112, 62);
    for (int y = 2; y <= 6; y++) for (int x = 4; x <= 11; x++) {
        if (x == 7 || x == 8 || y == 4) set_px(out_rgba, 63, x, y, 112, 78, 42, 255);
        else set_px(out_rgba, 63, x, y, 0, 0, 0, 0);
    }
    set_px(out_rgba, 63, 12, 9, 46, 46, 52, 255); set_px(out_rgba, 63, 13, 9, 86, 86, 94, 255);

    /* 64..73: Wool, Bed, Slabs, CactusBot */
    paint_wool(out_rgba, 64, 164, 238, 238, 238);
    paint_wool(out_rgba, 65, 165, 192, 46, 42);
    paint_wool(out_rgba, 66, 166, 48, 82, 188);
    paint_wool(out_rgba, 67, 167, 64, 146, 52);
    paint_wool(out_rgba, 68, 168, 232, 202, 48);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        if (y < 5) set_px(out_rgba, 69, x, y, 240, 240, 244, 255);
        else if (y == 5) set_px(out_rgba, 69, x, y, 212, 212, 218, 255);
        else set_px(out_rgba, 69, x, y, 188, 42, 42, 255);
    }
    paint_planks(out_rgba, 70, 170, 156, 114, 64);
    paint_stone(out_rgba, 71, 171, 162);
    for (int x = 0; x < 16; x++) { set_px(out_rgba, 71, x, 7, 104, 104, 110, 255); set_px(out_rgba, 71, x, 8, 192, 192, 198, 255); }
    paint_stone(out_rgba, 72, 172, 168);
    paint_stone(out_rgba, 73, 173, 134);

    /* Keep tile 63 for the inventory. The two world panels share one frame. */
    for (int tile = 74; tile <= 75; tile++) {
        paint_planks(out_rgba, tile, 163, 156, 112, 62);
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 16; x++) {
                if (x < 2 || x > 13 || (tile == 74 ? y >= 14 : y < 2))
                    set_px(out_rgba, tile, x, y, 113, 74, 38, 255);
                else if (tile == 75 && x >= 3 && x <= 12 && y >= 3 && y <= 12) {
                    if (x == 7 || x == 8 || y == 7 || y == 8)
                        set_px(out_rgba, tile, x, y, 113, 74, 38, 255);
                    else
                        set_px(out_rgba, tile, x, y, 0, 0, 0, 0);
                }
            }
        }
    }
    set_px(out_rgba, 74, 12, 1, 244, 199, 87, 255);
    set_px(out_rgba, 74, 13, 1, 192, 139, 54, 255);
    set_px(out_rgba, 74, 12, 2, 83, 55, 28, 255);
    set_px(out_rgba, 74, 13, 2, 83, 55, 28, 255);

    /* 80..89: Breaking Crack Stages 0..9 */
    for (int stage = 0; stage < 10; stage++) {
        for (int l = 0; l < 2 + stage * 2; l++) {
            int cx = 8, cy = 8;
            uint32_t dir = px_hash((uint32_t)l, (uint32_t)stage, 900);
            int dx = (int)(dir % 3) - 1, dy = (int)((dir >> 4) % 3) - 1;
            if (dx == 0 && dy == 0) dx = 1;
            for (int step = 0; step < 2 + stage; step++) {
                cx = cz_clampi(cx + dx, 0, 15); cy = cz_clampi(cy + dy, 0, 15);
                set_px(out_rgba, 80 + stage, cx, cy, 14, 14, 16, 205);
                if (((dir >> (step & 7)) & 1) && cx + 1 < 16) cx++;
            }
        }
    }

    /* 96..126: Hand-crafted 16x16 Item Icons */
    static const PalEntry pal_stick[3]  = {{'o',68,44,20,255},{'w',134,94,48,255},{'l',168,124,68,255}};
    static const PalEntry pal_coal[4]   = {{'o',16,16,20,255},{'d',34,34,40,255},{'m',56,56,64,255},{'l',88,88,98,255}};
    static const PalEntry pal_iron[4]   = {{'o',74,78,86,255},{'D',154,158,166,255},{'M',212,216,222,255},{'L',248,250,255,255}};
    static const PalEntry pal_gold[4]   = {{'o',124,86,14,255},{'D',204,154,28,255},{'M',248,208,52,255},{'L',255,248,148,255}};
    static const PalEntry pal_diam[5]   = {{'o',22,94,104,255},{'d',42,174,178,255},{'m',74,234,226,255},{'l',168,255,250,255},{'w',242,255,255,255}};
    static const PalEntry pal_red[4]    = {{'o',104,12,12,255},{'d',168,20,20,255},{'m',228,36,32,255},{'l',255,112,96,255}};
    static const PalEntry pal_lap[4]    = {{'o',18,34,112,255},{'d',32,64,178,255},{'m',56,102,232,255},{'l',128,174,255,255}};
    static const PalEntry pal_flint[3]  = {{'o',24,24,28,255},{'m',64,66,72,255},{'l',112,114,124,255}};
    static const PalEntry pal_str[2]    = {{'o',142,144,152,255},{'w',236,238,244,255}};
    static const PalEntry pal_fea[3]    = {{'o',138,138,144,255},{'w',246,246,250,255},{'s',206,204,196,255}};
    static const PalEntry pal_lea[3]    = {{'o',76,42,18,255},{'m',156,92,46,255},{'l',188,122,68,255}};
    static const PalEntry pal_gun[3]    = {{'o',44,44,48,255},{'m',96,96,102,255},{'l',138,138,146,255}};
    static const PalEntry pal_bone[3]   = {{'o',124,118,108,255},{'w',242,238,226,255},{'s',212,206,192,255}};
    static const PalEntry pal_seed[3]   = {{'o',38,78,24,255},{'g',96,168,52,255},{'l',154,214,88,255}};
    static const PalEntry pal_wht[3]    = {{'o',122,94,24,255},{'y',228,194,64,255},{'l',252,232,128,255}};
    static const PalEntry pal_clay[3]   = {{'o',88,96,108,255},{'m',162,172,184,255},{'l',198,208,222,255}};
    static const PalEntry pal_brk[4]    = {{'o',84,34,26,255},{'D',132,56,42,255},{'M',174,76,58,255},{'L',206,104,84,255}};
    static const PalEntry pal_apple[7]  = {{'o',92,14,16,255},{'d',164,22,24,255},{'r',222,34,34,255},{'l',252,92,84,255},{'w',255,232,232,255},{'s',102,64,32,255},{'g',78,178,52,255}};
    static const PalEntry pal_bread[4]  = {{'o',96,62,22,255},{'d',158,108,42,255},{'m',208,154,68,255},{'l',242,204,116,255}};
    static const PalEntry pal_bow[4]    = {{'o',68,42,18,255},{'w',148,98,46,255},{'l',184,132,68,255},{'s',222,222,228,255}};
    static const PalEntry pal_arr[5]    = {{'o',68,46,24,255},{'w',148,108,58,255},{'m',186,192,200,255},{'l',234,238,246,255},{'f',242,242,246,255}};

    static const char *spr_ingot = "................" "................" "................" "................"
                                   ".....ooooooo...." "....oLLLLLLmo..." "...oLLMMMMMMmo.." "..oLMMMMMMMMMdo."
                                   "..oMMDDDDDDDDdo." "..oMDDDDDDDDdo.." "...oDDDDDDDdo..." "....oooooooo...."
                                   "................" "................" "................" "................";
    static const char *spr_dust  = "................" "................" "................" "......ooo......."
                                   "....oolmmoo....." "...olmmmmmmo...." "..olmmmmmmmmo..." "..ommmmmmmmmdo.."
                                   "..ommmmmmmddo..." "...ommmmmddo...." "....oodddoo....." "......ooo......."
                                   "................" "................" "................" "................";
    static const char *spr_lump  = "................" "................" ".......ooo......" "......olmo......"
                                   ".....olmmmo....." "....olmmmmo....." "...olmmmmmmo...." "...ommmmmmmo...."
                                   "...ommmmmmmo...." "....ommmmmo....." ".....ooooo......" "................"
                                   "................" "................" "................" "................";
    static const char *spr_chop  = "................" "................" ".....oooooo....." "....olllllmo...."
                                   "...olmmmmmmdo..." "..olmmmlmmmdo..." "..ommmmmmmmmdo.." "..ommmmmmmdmdo.."
                                   "..ommmmmddmdo..." "...ommmddddo...." "....oodddoo....." "......oooo......"
                                   "................" "................" "................" "................";
    static const char *spr_bkt   = "................" "................" "....oooooooo...." "...oLffffffMo..."
                                   "..oLffffffffMo.." "..oMooooooooMo.." "..oLMMMMMMMMDo.." "..oLMMMMMMMMDo.."
                                   "...oLMMMMMMDo..." "...oLMMMMMMDo..." "...oLMMMMMMDo..." "....oDDDDDDo...."
                                   ".....oooooo....." "................" "................" "................";

    draw_pattern16(out_rgba, 96,
        "................" "................" "............oo.." "...........olo.."
        "..........olwo.." ".........olwo..." "........olwo...." ".......olwo....."
        "......olwo......" ".....olwo......." "....olwo........" "...olwo........."
        "..olwo.........." "..owo..........." "..oo............" "................", pal_stick, 3);
    draw_pattern16(out_rgba, 97,
        "................" "................" "......oooo......" "....oolmmmo....."
        "...olmmmdmmo...." "...ommdmdmdo...." "..ommddmdmdmo..." "..omddddmdddo..."
        "..odddmdddddo..." "...odddddmdo...." "...oddddddo....." "....oodddo......"
        ".....oooo......." "................" "................" "................", pal_coal, 4);
    draw_pattern16(out_rgba, 98, spr_ingot, pal_iron, 4);
    draw_pattern16(out_rgba, 99, spr_ingot, pal_gold, 4);
    draw_pattern16(out_rgba, 100,
        "................" "................" ".....oooooo....." "....olwmmmdo...."
        "...olwmmmmmdo..." "..olwmmmmmmmdo.." "..ommmmmmmmmdo.." "..ommmmmmmmmdo.."
        "...ommmmmmmdo..." "....ommmmmdo...." ".....ommmdo....." "......omdo......"
        ".......oo......." "................" "................" "................", pal_diam, 5);
    draw_pattern16(out_rgba, 101, spr_dust, pal_red, 4);
    draw_pattern16(out_rgba, 102, spr_dust, pal_lap, 4);
    draw_pattern16(out_rgba, 103, spr_lump, pal_flint, 3);
    draw_pattern16(out_rgba, 104,
        "................" "................" "......oooo......" "....oowwwwo....."
        "...owwo..owo...." "...owo...owo...." "....oowwwwo....." ".....owwo......."
        "....owo........." "...owo...oo....." "...owwoowwo....." "....oooooo......"
        "................" "................" "................" "................", pal_str, 2);
    draw_pattern16(out_rgba, 105,
        "................" ".........ooo...." "........owwwo..." ".......owwwwwo.."
        "......owwwswwo.." ".....owwwswwwo.." "....owwwswwo...." "...owwwswwo....."
        "...owwswwo......" "...ooswo........" "....oso........." "...oso.........."
        "..oso..........." "..oo............" "................" "................", pal_fea, 3);
    draw_pattern16(out_rgba, 106,
        "................" "................" "...ooo....ooo..." "..olmmmooommmo.."
        "..olmmmmmmmmmo.." "...ommmmmmmmo..." "...ommmmmmmmo..." "...ommmmmmmmo..."
        "..ommmmmmmmmmo.." "..ommmmmmmmmmo.." "..oommmooommoo.." "...oooo...ooo..."
        "................" "................" "................" "................", pal_lea, 3);
    draw_pattern16(out_rgba, 107, spr_lump, pal_gun, 3);
    draw_pattern16(out_rgba, 108,
        "................" "..........ooo..." ".........owwwo.." "........owwswo.."
        "........oowso..." ".......owwso...." "......owwso....." ".....owwso......"
        "....owwso......." "...owwso........" "..oowso........." ".owwswo........."
        ".owwwo.........." "..ooo..........." "................" "................", pal_bone, 3);
    draw_pattern16(out_rgba, 109,
        "................" "................" "................" "......oo........"
        ".....olgo..oo..." ".....oggo.olgo.." "......oo..oggo.." "...oo......oo..."
        "..olgo..oo......" "..oggo.olgo....." "...oo..oggo....." "........oo......"
        "................" "................" "................" "................", pal_seed, 3);
    draw_pattern16(out_rgba, 110,
        "................" "..........oo...." ".........olyo..." "........olyyo..."
        ".......olyyo...." "......olyyo....." ".....olyyo......" "....olyyo......."
        "...olyyo........" "...oyyo........." "..oyo..........." "..oo............"
        "................" "................" "................" "................", pal_wht, 3);
    draw_pattern16(out_rgba, 111, spr_lump, pal_clay, 3);
    draw_pattern16(out_rgba, 112, spr_ingot, pal_brk, 4);
    draw_pattern16(out_rgba, 113,
        "................" "........ss......" ".......sgg......" "......osgg......"
        "....ooosoooo...." "...olwrrrrrro..." "..olwrrrrrrrdo.." "..olrrrrrrrrdo.."
        "..orrrrrrrrrdo.." "..orrrrrrrrddo.." "..orrrrrrrrddo.." "...orrrrrrdoo..."
        "...odrrrrdddo..." "....ooddddoo...." ".....oo..oo....." "................", pal_apple, 7);
    draw_pattern16(out_rgba, 114,
        "................" "................" "................" "......oooooo...."
        "....oollllmmmo.." "...ollmmlmmlmmo." "..olmmlmmlmmmdo." "..ommmmmmmmddo.."
        "..ommmmmmmdddo.." "..odddddddddo..." "...ooooooooo...." "................"
        "................" "................" "................" "................", pal_bread, 4);

    static const PalEntry meat_pals[7][4] = {
        {{'o',124,54,54,255},{'d',202,102,102,255},{'m',238,148,148,255},{'l',252,202,202,255}},
        {{'o',84,46,22,255}, {'d',146,84,46,255},  {'m',192,122,72,255}, {'l',228,174,118,255}},
        {{'o',98,22,22,255}, {'d',162,38,38,255},  {'m',208,64,64,255},  {'l',242,142,138,255}},
        {{'o',58,28,14,255}, {'d',98,52,28,255},   {'m',138,76,44,255},  {'l',178,118,76,255}},
        {{'o',134,94,82,255},{'d',212,162,146,255},{'m',242,202,188,255},{'l',255,232,224,255}},
        {{'o',96,52,18,255}, {'d',164,98,42,255},  {'m',208,138,68,255}, {'l',242,188,118,255}},
        {{'o',52,68,28,255}, {'d',88,116,48,255},  {'m',122,154,68,255}, {'l',164,132,76,255}}
    };
    for (int i = 0; i < 7; i++) draw_pattern16(out_rgba, 115 + i, spr_chop, meat_pals[i], 4);

    static const uint8_t bkt_fill[3][3] = {{88,92,98},{52,126,238},{248,128,24}};
    for (int i = 0; i < 3; i++) {
        PalEntry bp[5] = {{'o',68,72,78,255},{'D',132,138,146,255},{'M',184,190,198,255},{'L',228,232,238,255},{'f',bkt_fill[i][0],bkt_fill[i][1],bkt_fill[i][2],255}};
        draw_pattern16(out_rgba, 122 + i, spr_bkt, bp, 5);
    }
    draw_pattern16(out_rgba, 125,
        "................" "....ooo........." "....oswo........" "....os.lwo......"
        "....os..lwo....." "....os...lwo...." "....os....lwo..." "....os....lwo..."
        "....os....lwo..." "....os...lwo...." "....os..lwo....." "....os.lwo......"
        "....oswo........" "....ooo........." "................" "................", pal_bow, 4);
    draw_pattern16(out_rgba, 126,
        "................" "...........ooo.." "..........olmo.." ".........olmmmo."
        ".........ommmmo." "........owmooo.." ".......owwo....." "......owwo......"
        ".....owwo......." "....owwo........" "..ffwwo........." "..ffwo.........."
        "..fffo.........." "...ff..........." "................" "................", pal_arr, 5);

    /* 128..152: Tools (5 tiers x 5) & 160..175: Armor (4 tiers x 4) */
    static const uint8_t tier_rgb[5][3] = {{162,120,64},{138,140,146},{214,218,224},{248,208,48},{72,232,222}};
    for (int t = 0; t < 5; t++)
        for (int k = 0; k < 5; k++)
            paint_tool_icon(out_rgba, 128 + t * 5 + k, k, tier_rgb[t][0], tier_rgb[t][1], tier_rgb[t][2]);

    static const uint8_t armor_rgb[4][3] = {{162,98,52},{212,216,224},{248,208,48},{72,232,222}};
    for (int t = 0; t < 4; t++)
        for (int s = 0; s < 4; s++)
            paint_armor_icon(out_rgba, 160 + t * 4 + s, s, armor_rgb[t][0], armor_rgb[t][1], armor_rgb[t][2]);

    /* 176..183: Realm blocks and their inventory icons */
    paint_realm_blocks(out_rgba);
}
