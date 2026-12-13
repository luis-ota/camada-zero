/* Private to worldgen.c. Features are sampled in world space so generation
   never depends on neighboring chunks being resident. */

static void nether_column(Chunk *c, int x, int z, uint32_t seed, int wx, int wz) {
    enum { LAVA_LINE = 53 };
    float dx = (float)wx - 8, dz = (float)wz - 8;
    float r = sqrtf(dx * dx + dz * dz);
    float hills = fbm2d(seed, wx * .026f, wz * .026f, 3);
    float ribs = value_noise2d(seed ^ 0x39adu, wx * .061f, wz * .061f);
    float vault = fbm2d(seed ^ 0xb48cu, wx * .036f, wz * .036f, 2);
    float pier = fmaxf(0, ribs - .46f);
    float ground = 61 + 27 * hills + 6 * ribs + 66 * pier;
    float roof = 101 + 14 * vault - 57 * pier;

    /* A sheltered shelf overlooking a crescent of lava under the viaduct. */
    if (r < 32) {
        float blend = smoothstep(cz_clampf((r - 19) / 13, 0, 1));
        float shelf = 70 - fmaxf(0, r - 9) * .65f;
        float cut = fabsf(dx - 18 + 3 * ribs);
        shelf -= 22 * smoothstep(cz_clampf((6 - cut) / 4, 0, 1));
        ground = cz_lerpf(shelf, ground, blend);
        roof = cz_lerpf(102 + 9 * vault, roof, blend);
    }
    int top = cz_clampi((int)ground, 30, CHUNK_H - 4);
    int ceiling = cz_clampi((int)roof, 58, CHUNK_H - 3);
    c->biomes[z * CHUNK_W + x] = top > 74 ? BIOME_MOUNTAINS : BIOME_DESERT;

    set_blk(c, x, 0, z, BLOCK_BEDROCK);
    set_blk(c, x, CHUNK_H - 1, z, BLOCK_BEDROCK);
    for (int y = 1; y < CHUNK_H - 1; y++) {
        bool open = y > top && y < ceiling;
        /* Secondary galleries wind through the rock and breach the lake bed. */
        if (!open && y > 9 && y < 58) {
            float cave = value_noise3d(seed ^ 0x714eu, wx * .055f, y * .095f, wz * .055f);
            open = cave > .49f;
        }
        if (open) {
            if (y <= 20 || (y > top && y <= LAVA_LINE))
                set_blk(c, x, y, z, BLOCK_LAVA);
            continue;
        }
        uint32_t vein = hash3(seed ^ 0xced5u, cz_div_floor(wx, 2), y / 2, cz_div_floor(wz, 2));
        bool ore = (vein & 31u) == 0 && (hash3(seed, wx, y, wz) & 3u);
        set_blk(c, x, y, z, ore ? BLOCK_EMBER_ORE : BLOCK_CINDERSTONE);
    }

    uint32_t h = hash3(seed, wx, 77, wz);
    if (ceiling - top > 12 && (h % 29u) == 0) {
        int tip = ceiling - 1 - (int)((h >> 8) % 6u);
        for (int y = tip; y < ceiling; y++)
            set_blk(c, x, y, z, y == tip ? BLOCK_GLOW_CRYSTAL : BLOCK_CINDERSTONE);
    }
    /* Expose a starter seam on the west lip, clear of the landing. */
    if (wx >= 1 && wx <= 2 && wz >= 6 && wz <= 9) {
        set_blk(c, x, top, z, BLOCK_EMBER_ORE);
        if (h & 1u) set_blk(c, x, top - 1, z, BLOCK_EMBER_ORE);
    } else if (top >= LAVA_LINE && top + 1 < ceiling && h % 53u == 0) {
        set_blk(c, x, top + 1, z, BLOCK_GLOW_CRYSTAL);
    }

    /* Broken arcades recur in staggered halls. The first spans the inlet. */
    int rx = cz_div_floor(wx + 12, 64), rz = cz_div_floor(wz + 24, 64);
    uint32_t hall = hash3(seed, rx, 31, rz);
    bool first = rx == 0 && rz == 0;
    int u = wx - (rx * 64 + 20);
    int v = wz - (rz * 64 + 8);
    if (!first && (hall & 1u)) {
        int t = u; u = v; v = t;
    }
    if (abs(u) > 13 || abs(v) > 3 || (!first && hall % 3u == 0)) return;
    int deck = first ? 70 : 60 + (int)((hall >> 8) % 11u);
    int span = (u + 12) % 6;
    bool support = span == 0 && abs(v) >= 2;
    if (support)
        for (int y = deck - 2; y > top; y--) set_blk(c, x, y, z, BLOCK_VOID_BRICK);
    if (abs(v) == 3 && !support && h % 3u == 0) return;
    for (int y = deck - 1; y <= deck + 9; y++)
        set_blk(c, x, y, z, y <= deck ? BLOCK_VOID_BRICK : BLOCK_AIR);
    if (span != 0) return;
    int height = 2 + (int)(h % 4u);
    bool intact = u == 0 || u == -6 || u == 12;
    for (int dy = 1; dy <= 8; dy++) {
        if (!intact && dy > height) break;
        if (abs(v) == 3 || dy + abs(v) >= 8)
            set_blk(c, x, deck + dy, z, v == 0 ? BLOCK_GLOW_CRYSTAL : BLOCK_VOID_BRICK);
    }
}

static void end_tower(Chunk *c, int x, int z, uint32_t seed, int dx, int dz) {
    /* Eight fluted spires with split crowns around a luminous suspended core. */
    int tx = abs(dx) < 6 ? 0 : (abs(dz) < 6 ? 34 : 24);
    int tz = abs(dz) < 6 ? 0 : (abs(dx) < 6 ? 34 : 24);
    if (!tx && !tz) return;
    int a = abs(abs(dx) - tx), b = abs(abs(dz) - tz);
    if (a + b > 5) return;
    uint32_t h = hash3(seed, dx < 0 ? -tx : tx, 91, dz < 0 ? -tz : tz);
    int neck = 14 + (int)(h % 19u);
    for (int y = 0; y <= neck + 8; y++) {
        int d = a + b;
        bool flute = (a == 0 || b == 0) && d == 3;
        if (y <= neck) {
            if (d <= 2 || flute || d + y <= 5 || d + neck - y <= 4)
                set_blk(c, x, 70 + y, z, flute && y % 7 == 0 ? BLOCK_GLOW_CRYSTAL : BLOCK_VOID_BRICK);
        } else if (flute) {
            set_blk(c, x, 70 + y, z, BLOCK_VOID_BRICK);
        } else if (d + abs(y - neck - 5) <= 1) {
            set_blk(c, x, 70 + y, z, BLOCK_GLOW_CRYSTAL);
        }
    }
}

static void end_column(Chunk *c, int x, int z, uint32_t seed, int wx, int wz) {
    float dx = (float)wx - 8, dz = (float)wz - 8;
    float r = sqrtf(dx * dx + dz * dz);
    float crag = fbm2d(seed, wx * .052f, wz * .052f, 3);
    float edge = 49 + 6 * crag - r;
    bool arena = edge >= 0;
    int top = 70;
    c->biomes[z * CHUNK_W + x] = arena ? BIOME_PLAINS : BIOME_MOUNTAINS;
    if (!arena) {
        /* Keep each jittered island inside its cell, leaving a navigable
           chain of short gaps beyond the arena's continuous moat. */
        if (r < 63) return;
        int gx = cz_div_floor(wx + 16, 48), gz = cz_div_floor(wz + 16, 48);
        uint32_t h = hash3(seed, gx, 38, gz);
        float ax = wx - (gx * 48 + 4 + (int)(h % 9u));
        float az = wz - (gz * 48 + 4 + (int)((h >> 4) % 9u));
        edge = 10 + (int)((h >> 8) % 8u) + 2 * crag - sqrtf(ax * ax + az * az);
        if (edge < 0) return;
        top = 59 + (int)((h >> 16) % 24u) + (int)(crag * 5);
    }
    float ridges = value_noise2d(seed ^ 0x136du, wx * .12f, wz * .12f);
    int depth = 3 + (int)(edge * (.78f + .22f * ridges));
    for (int y = top - depth; y <= top; y++) set_blk(c, x, y, z, BLOCK_ENDSTONE);
    if (arena) {
        int a = abs(wx - 8), b = abs(wz - 8);
        bool spoke = a == 0 || b == 0 || a == b;
        if ((int)r == 15 || (int)r == 34 || (spoke && r < 34))
            set_blk(c, x, top, z, spoke && (int)r % 5 == 0 ? BLOCK_GLOW_CRYSTAL : BLOCK_VOID_BRICK);
        if (r > 28 && r < 40) end_tower(c, x, z, seed, wx - 8, wz - 8);
    } else if (edge > 3 && ridges > .55f) {
        int height = 1 + (int)((ridges - .55f) * 15);
        for (int y = 1; y <= height; y++)
            set_blk(c, x, top + y, z, y == height ? BLOCK_GLOW_CRYSTAL : BLOCK_VOID_BRICK);
    }
}

static void generate_dimension(const World *w, Chunk *c) {
    bool nether = w->dimension == DIM_NETHER;
    uint32_t seed = w->seed ^ (nether ? 0xc1ade57eu : 0xe0d519d5u);
    memset(c->blocks, BLOCK_AIR, sizeof(c->blocks));
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int wx = c->cx * CHUNK_W + x, wz = c->cz * CHUNK_D + z;
            if (nether) nether_column(c, x, z, seed, wx, wz);
            else end_column(c, x, z, seed, wx, wz);
        }
    }
    /* Reserve the landing last so even decoration cannot obstruct the gate. */
    if (c->cx == 0 && c->cz == 0) {
        for (int z = 4; z <= 12; z++) {
            for (int x = 4; x <= 12; x++) {
                bool corner = abs(x - 8) == 4 && abs(z - 8) == 4;
                set_blk(c, x, 69, z, BLOCK_VOID_BRICK);
                set_blk(c, x, 70, z, corner ? BLOCK_GLOW_CRYSTAL : BLOCK_VOID_BRICK);
                for (int y = 71; y <= 75; y++) set_blk(c, x, y, z, BLOCK_AIR);
            }
        }
        set_blk(c, 8, 71, 5, nether ? BLOCK_NETHER_GATE : BLOCK_END_GATE);
    }

    /* A floating island can leave any section empty, including section 0. */
    c->max_y = 0;
    memset(c->section_empty, 1, sizeof(c->section_empty));
    for (int i = 0; i < CHUNK_VOLUME; i++) {
        if (c->blocks[i] == BLOCK_AIR) continue;
        int y = i / (CHUNK_W * CHUNK_D);
        c->max_y = (uint8_t)y;
        c->section_empty[y / SECTION_H] = 0;
    }
    for (int s = 0; s < CHUNK_SECTIONS; s++)
        c->section_dirty[s] = !c->section_empty[s] || c->render_data != NULL;
    c->generated = true;
    c->light_dirty = true;
}
