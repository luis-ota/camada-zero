#include "core/world_api.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Fast deterministic integer hash */
static inline uint32_t hash3(uint32_t seed, int32_t x, int32_t y, int32_t z) {
    uint32_t h = seed;
    h ^= (uint32_t)x * 374761393u;
    h ^= (uint32_t)y * 668265263u;
    h ^= (uint32_t)z * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static inline float hash_f2(uint32_t seed, int32_t x, int32_t z) {
    uint32_t h = hash3(seed, x, 0, z);
    return (float)(h & 0xFFFFu) * (1.0f / 65535.0f);
}

static inline float hash_f3(uint32_t seed, int32_t x, int32_t y, int32_t z) {
    uint32_t h = hash3(seed, x, y, z);
    return (float)(h & 0xFFFFu) * (1.0f / 65535.0f);
}

static inline float smoothstep(float t) {
    return t * t * (3.0f - 2.0f * t);
}

static float value_noise2d(uint32_t seed, float x, float z) {
    int32_t ix = cz_floori(x);
    int32_t iz = cz_floori(z);
    float fx = smoothstep(x - (float)ix);
    float fz = smoothstep(z - (float)iz);

    float v00 = hash_f2(seed, ix, iz);
    float v10 = hash_f2(seed, ix + 1, iz);
    float v01 = hash_f2(seed, ix, iz + 1);
    float v11 = hash_f2(seed, ix + 1, iz + 1);

    float a = cz_lerpf(v00, v10, fx);
    float b = cz_lerpf(v01, v11, fx);
    return cz_lerpf(a, b, fz) * 2.0f - 1.0f;
}

static float fbm2d(uint32_t seed, float x, float z, int octaves) {
    float sum = 0.0f;
    float amp = 0.5f;
    float freq = 1.0f;
    float norm = 0.0f;
    for (int i = 0; i < octaves; i++) {
        sum += amp * value_noise2d(seed + (uint32_t)i * 1013u, x * freq, z * freq);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.03f;
    }
    return sum / norm;
}

static float value_noise3d(uint32_t seed, float x, float y, float z) {
    int32_t ix = cz_floori(x);
    int32_t iy = cz_floori(y);
    int32_t iz = cz_floori(z);
    float fx = smoothstep(x - (float)ix);
    float fy = smoothstep(y - (float)iy);
    float fz = smoothstep(z - (float)iz);

    float c000 = hash_f3(seed, ix, iy, iz);
    float c100 = hash_f3(seed, ix + 1, iy, iz);
    float c010 = hash_f3(seed, ix, iy + 1, iz);
    float c110 = hash_f3(seed, ix + 1, iy + 1, iz);
    float c001 = hash_f3(seed, ix, iy, iz + 1);
    float c101 = hash_f3(seed, ix + 1, iy, iz + 1);
    float c011 = hash_f3(seed, ix, iy + 1, iz + 1);
    float c111 = hash_f3(seed, ix + 1, iy + 1, iz + 1);

    float x00 = cz_lerpf(c000, c100, fx);
    float x10 = cz_lerpf(c010, c110, fx);
    float x01 = cz_lerpf(c001, c101, fx);
    float x11 = cz_lerpf(c011, c111, fx);

    float y0 = cz_lerpf(x00, x10, fy);
    float y1 = cz_lerpf(x01, x11, fy);
    return cz_lerpf(y0, y1, fz) * 2.0f - 1.0f;
}

static void sample_climate(uint32_t seed, int32_t x, int32_t z,
                           float *out_cont, float *out_temp, float *out_moist) {
    float wx = (float)x;
    float wz = (float)z;
    *out_cont  = fbm2d(seed ^ 0x1A2B3C4Du, wx * 0.0035f, wz * 0.0035f, 3);
    *out_temp  = fbm2d(seed ^ 0x5E6F7A8Bu, wx * 0.0040f, wz * 0.0040f, 2);
    *out_moist = fbm2d(seed ^ 0x9C0D1E2Fu, wx * 0.0040f, wz * 0.0040f, 2);
}

BiomeId worldgen_sample_biome(uint32_t seed, int32_t x, int32_t z) {
    float cont, temp, moist;
    sample_climate(seed, x, z, &cont, &temp, &moist);

    if (cont < -0.22f) return BIOME_OCEAN;
    if (cont > 0.32f)  return BIOME_MOUNTAINS;
    if (temp < -0.22f) return BIOME_TAIGA;
    if (temp > 0.22f && moist < -0.05f) return BIOME_DESERT;
    if (moist > 0.28f && cont < 0.08f)  return BIOME_SWAMP;
    if (moist > 0.04f) return BIOME_FOREST;
    return BIOME_PLAINS;
}

static int sample_height(uint32_t seed, int32_t wx, int32_t wz, BiomeId *out_biome) {
    float cont, temp, moist;
    sample_climate(seed, wx, wz, &cont, &temp, &moist);

    BiomeId b = BIOME_PLAINS;
    if (cont < -0.22f) b = BIOME_OCEAN;
    else if (cont > 0.32f) b = BIOME_MOUNTAINS;
    else if (temp < -0.22f) b = BIOME_TAIGA;
    else if (temp > 0.22f && moist < -0.05f) b = BIOME_DESERT;
    else if (moist > 0.28f && cont < 0.08f) b = BIOME_SWAMP;
    else if (moist > 0.04f) b = BIOME_FOREST;
    if (out_biome) *out_biome = b;

    float detail = fbm2d(seed ^ 0x33445566u, (float)wx * 0.015f, (float)wz * 0.015f, 3);
    float hills  = fbm2d(seed ^ 0x778899AAu, (float)wx * 0.007f, (float)wz * 0.007f, 2);

    /* Base terrain height driven continuously by continentalness */
    float base = 52.0f + cont * 24.0f;
    float amp = 6.0f;

    if (cont > 0.20f) {
        float m = (cont - 0.20f) / 0.50f;
        if (m > 1.0f) m = 1.0f;
        amp += m * 28.0f;
        base += m * 14.0f;
    } else if (cont < -0.15f) {
        float o = (-0.15f - cont) / 0.45f;
        if (o > 1.0f) o = 1.0f;
        base -= o * 14.0f;
        amp = 4.0f;
    } else if (b == BIOME_SWAMP) {
        base = 48.0f + cont * 4.0f;
        amp = 2.5f;
    } else if (b == BIOME_PLAINS || b == BIOME_DESERT) {
        amp = 4.5f;
    }

    int h = (int)(base + detail * amp + hills * (amp * 0.6f));
    return cz_clampi(h, 8, CHUNK_H - 16);
}

static inline void set_blk(Chunk *c, int x, int y, int z, BlockId id) {
    if ((uint32_t)x < CHUNK_W && (uint32_t)y < CHUNK_H && (uint32_t)z < CHUNK_D) {
        c->blocks[chunk_idx(x, y, z)] = (uint8_t)id;
    }
}

static inline BlockId get_blk(const Chunk *c, int x, int y, int z) {
    if ((uint32_t)x < CHUNK_W && (uint32_t)y < CHUNK_H && (uint32_t)z < CHUNK_D) {
        return (BlockId)c->blocks[chunk_idx(x, y, z)];
    }
    return BLOCK_AIR;
}

static void place_oak_tree(Chunk *c, int x, int y, int z, uint32_t h, bool birch) {
    int height = 4 + (int)(h % 3);
    if (y + height + 2 >= CHUNK_H) return;

    BlockId log = birch ? BLOCK_BIRCH_LOG : BLOCK_OAK_LOG;
    BlockId leaves = birch ? BLOCK_BIRCH_LEAVES : BLOCK_OAK_LEAVES;

    for (int dy = height - 2; dy <= height + 1; dy++) {
        int rad = (dy >= height) ? 1 : 2;
        for (int dx = -rad; dx <= rad; dx++) {
            for (int dz = -rad; dz <= rad; dz++) {
                if (dx == 0 && dz == 0 && dy < height) continue;
                if (rad == 2 && (dx == -2 || dx == 2) && (dz == -2 || dz == 2)) {
                    if (((dx + dz + dy) & 1) == 0) continue;
                }
                if (get_blk(c, x + dx, y + dy, z + dz) == BLOCK_AIR) {
                    set_blk(c, x + dx, y + dy, z + dz, leaves);
                }
            }
        }
    }
    for (int dy = 0; dy < height; dy++) {
        set_blk(c, x, y + dy, z, log);
    }
}

static void place_spruce_tree(Chunk *c, int x, int y, int z, uint32_t h) {
    int height = 6 + (int)(h % 3);
    if (y + height + 2 >= CHUNK_H) return;

    for (int dy = 2; dy <= height + 1; dy++) {
        int rad = 0;
        if (dy == height + 1) rad = 0;
        else if (dy == height) rad = 1;
        else if (dy >= height - 2) rad = 2;
        else if (dy >= 3) rad = ((dy & 1) == 0) ? 2 : 1;

        for (int dx = -rad; dx <= rad; dx++) {
            for (int dz = -rad; dz <= rad; dz++) {
                if (rad == 2 && (dx == -2 || dx == 2) && (dz == -2 || dz == 2)) continue;
                if (get_blk(c, x + dx, y + dy, z + dz) == BLOCK_AIR) {
                    set_blk(c, x + dx, y + dy, z + dz, BLOCK_SPRUCE_LEAVES);
                }
            }
        }
    }
    for (int dy = 0; dy < height; dy++) {
        set_blk(c, x, y + dy, z, BLOCK_SPRUCE_LOG);
    }
}

static void place_ore_vein(Chunk *c, uint32_t seed, int x, int y, int z, BlockId ore, int size) {
    for (int i = 0; i < size; i++) {
        uint32_t r = hash3(seed + (uint32_t)i * 7919u, x, y, z);
        int ox = x + (int)(r % 3) - 1;
        int oy = y + (int)((r >> 4) % 3) - 1;
        int oz = z + (int)((r >> 8) % 3) - 1;
        if (get_blk(c, ox, oy, oz) == BLOCK_STONE) {
            set_blk(c, ox, oy, oz, ore);
        }
    }
}

void worldgen_generate_chunk(World *w, Chunk *c) {
    if (!w || !c) return;
    uint32_t seed = w->seed;

    memset(c->blocks, 0, sizeof(c->blocks));
    memset(c->meta, 0, sizeof(c->meta));
    memset(c->light, 0, sizeof(c->light));

    int base_wx = c->cx * CHUNK_W;
    int base_wz = c->cz * CHUNK_D;

    int surf_y[CHUNK_W][CHUNK_D];
    BiomeId col_biome[CHUNK_W][CHUNK_D];

    /* 1. Heightmap, Biomes, Strata, Water */
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int32_t wx = base_wx + x;
            int32_t wz = base_wz + z;
            BiomeId b = BIOME_PLAINS;
            int h = sample_height(seed, wx, wz, &b);
            surf_y[x][z] = h;
            col_biome[x][z] = b;
            c->biomes[z * CHUNK_W + x] = (uint8_t)b;

            /* Bedrock at Y=0..2 */
            set_blk(c, x, 0, z, BLOCK_BEDROCK);
            if ((hash3(seed, wx, 1, wz) & 3u) != 0) set_blk(c, x, 1, z, BLOCK_BEDROCK);
            else set_blk(c, x, 1, z, BLOCK_STONE);
            if ((hash3(seed, wx, 2, wz) & 3u) == 0) set_blk(c, x, 2, z, BLOCK_BEDROCK);
            else set_blk(c, x, 2, z, BLOCK_STONE);

            /* Stone up to h - 4 */
            for (int y = 3; y <= h - 4; y++) {
                set_blk(c, x, y, z, BLOCK_STONE);
            }

            /* Subsurface & surface */
            BlockId top = BLOCK_GRASS;
            BlockId sub = BLOCK_DIRT;
            if (b == BIOME_DESERT) {
                top = BLOCK_SAND;
                sub = BLOCK_SAND;
            } else if (b == BIOME_OCEAN || h <= SEA_LEVEL + 1) {
                top = (h < SEA_LEVEL - 3 && (hash3(seed, wx, h, wz) & 7u) == 0) ? BLOCK_CLAY : BLOCK_SAND;
                sub = (b == BIOME_OCEAN) ? BLOCK_SANDSTONE : BLOCK_SAND;
            } else if (b == BIOME_MOUNTAINS && h > 72) {
                top = (h > 82) ? BLOCK_SNOW_BLOCK : BLOCK_STONE;
                sub = BLOCK_STONE;
            }

            for (int y = h - 3; y < h; y++) {
                if (y >= 3) {
                    set_blk(c, x, y, z, (b == BIOME_DESERT && y == h - 3) ? BLOCK_SANDSTONE : sub);
                }
            }
            set_blk(c, x, h, z, top);

            /* Water up to SEA_LEVEL */
            if (h < SEA_LEVEL) {
                for (int y = h + 1; y <= SEA_LEVEL; y++) {
                    if (b == BIOME_TAIGA && y == SEA_LEVEL) {
                        set_blk(c, x, y, z, BLOCK_ICE);
                    } else {
                        set_blk(c, x, y, z, BLOCK_WATER);
                    }
                }
            }
        }
    }

    /* 2. 3D Caves & Ravines + Deep Lava Pools */
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int32_t wx = base_wx + x;
            int32_t wz = base_wz + z;
            int h = surf_y[x][z];
            int max_carve_y = (h < SEA_LEVEL) ? (h - 3) : h;

            float ravine = value_noise2d(seed ^ 0xCAFEBABEu, (float)wx * 0.012f, (float)wz * 0.012f);
            bool in_ravine = fabsf(ravine) < 0.022f && h >= SEA_LEVEL;

            for (int y = 3; y <= max_carve_y; y++) {
                bool carve = false;
                if (in_ravine && y >= 18) {
                    carve = true;
                } else if (y < h - 1) {
                    float n1 = value_noise3d(seed ^ 0x11112222u, (float)wx * 0.045f, (float)y * 0.065f, (float)wz * 0.045f);
                    float n2 = value_noise3d(seed ^ 0x33334444u, (float)wx * 0.045f, (float)y * 0.065f, (float)wz * 0.045f);
                    if (n1 * n1 + n2 * n2 < 0.014f) {
                        carve = true;
                    }
                }
                if (carve) {
                    set_blk(c, x, y, z, (y <= 10) ? BLOCK_LAVA : BLOCK_AIR);
                }
            }
        }
    }

    /* 3. Ores */
    for (int i = 0; i < 14; i++) {
        uint32_t r = hash3(seed ^ 0xA0A0u, c->cx, i, c->cz);
        int ox = (int)(r & 15u);
        int oz = (int)((r >> 4) & 15u);
        int oy = 6 + (int)((r >> 8) % 80u);
        place_ore_vein(c, seed + (uint32_t)i, ox, oy, oz, BLOCK_COAL_ORE, 6);
    }
    for (int i = 0; i < 10; i++) {
        uint32_t r = hash3(seed ^ 0xB0B0u, c->cx, i, c->cz);
        int ox = (int)(r & 15u);
        int oz = (int)((r >> 4) & 15u);
        int oy = 5 + (int)((r >> 8) % 56u);
        place_ore_vein(c, seed + (uint32_t)i, ox, oy, oz, BLOCK_IRON_ORE, 5);
    }
    for (int i = 0; i < 3; i++) {
        uint32_t r = hash3(seed ^ 0xC0C0u, c->cx, i, c->cz);
        int ox = (int)(r & 15u);
        int oz = (int)((r >> 4) & 15u);
        int oy = 5 + (int)((r >> 8) % 28u);
        place_ore_vein(c, seed + (uint32_t)i, ox, oy, oz, BLOCK_GOLD_ORE, 4);
    }
    for (int i = 0; i < 4; i++) {
        uint32_t r = hash3(seed ^ 0xD0D0u, c->cx, i, c->cz);
        int ox = (int)(r & 15u);
        int oz = (int)((r >> 4) & 15u);
        int oy = 5 + (int)((r >> 8) % 14u);
        place_ore_vein(c, seed + (uint32_t)i, ox, oy, oz, BLOCK_REDSTONE_ORE, 4);
    }
    for (int i = 0; i < 2; i++) {
        uint32_t r = hash3(seed ^ 0xE0E0u, c->cx, i, c->cz);
        int ox = (int)(r & 15u);
        int oz = (int)((r >> 4) & 15u);
        int oy = 10 + (int)((r >> 8) % 22u);
        place_ore_vein(c, seed + (uint32_t)i, ox, oy, oz, BLOCK_LAPIS_ORE, 4);
    }
    {
        uint32_t r = hash3(seed ^ 0xF0F0u, c->cx, 0, c->cz);
        if ((r & 1u) == 0) {
            int ox = (int)((r >> 2) & 15u);
            int oz = (int)((r >> 6) & 15u);
            int oy = 4 + (int)((r >> 10) % 12u);
            place_ore_vein(c, seed + 99u, ox, oy, oz, BLOCK_DIAMOND_ORE, 4);
        }
    }

    /* 4. Surface Features: Trees, Flora, Snow Layers */
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int32_t wx = base_wx + x;
            int32_t wz = base_wz + z;
            int h = surf_y[x][z];
            BiomeId b = col_biome[x][z];
            BlockId top = get_blk(c, x, h, z);
            if (h < SEA_LEVEL || get_blk(c, x, h + 1, z) != BLOCK_AIR) continue;

            uint32_t rh = hash3(seed ^ 0x55AA55AAu, wx, h, wz);

            /* Snow layer in Taiga or high Mountains */
            if (b == BIOME_TAIGA && top == BLOCK_GRASS) {
                set_blk(c, x, h + 1, z, BLOCK_SNOW_LAYER);
            }

            /* Trees (kept in interior 2..13 so canopy stays inside chunk) */
            if (x >= 2 && x <= 13 && z >= 2 && z <= 13) {
                if (b == BIOME_FOREST && top == BLOCK_GRASS && (rh % 35u) == 0) {
                    place_oak_tree(c, x, h + 1, z, rh >> 8, (rh & 64u) != 0);
                    continue;
                }
                if (b == BIOME_PLAINS && top == BLOCK_GRASS && (rh % 180u) == 0) {
                    place_oak_tree(c, x, h + 1, z, rh >> 8, false);
                    continue;
                }
                if (b == BIOME_SWAMP && top == BLOCK_GRASS && (rh % 65u) == 0) {
                    place_oak_tree(c, x, h + 1, z, rh >> 8, false);
                    continue;
                }
                if (b == BIOME_TAIGA && top == BLOCK_GRASS && (rh % 40u) == 0) {
                    place_spruce_tree(c, x, h + 1, z, rh >> 8);
                    continue;
                }
            }

            /* Cacti in Desert */
            if (b == BIOME_DESERT && top == BLOCK_SAND && (rh % 90u) == 0) {
                int ch = 2 + (int)((rh >> 8) & 1u);
                for (int dy = 1; dy <= ch && h + dy < CHUNK_H; dy++) {
                    set_blk(c, x, h + dy, z, BLOCK_CACTUS);
                }
                continue;
            }

            /* Sugar cane near water */
            if ((top == BLOCK_SAND || top == BLOCK_GRASS) && h == SEA_LEVEL && (rh % 28u) == 0) {
                bool near_water = (get_blk(c, x - 1, h, z) == BLOCK_WATER) ||
                                  (get_blk(c, x + 1, h, z) == BLOCK_WATER) ||
                                  (get_blk(c, x, h, z - 1) == BLOCK_WATER) ||
                                  (get_blk(c, x, h, z + 1) == BLOCK_WATER);
                if (near_water) {
                    int sh = 2 + (int)((rh >> 8) & 1u);
                    for (int dy = 1; dy <= sh && h + dy < CHUNK_H; dy++) {
                        set_blk(c, x, h + dy, z, BLOCK_SUGAR_CANE);
                    }
                    continue;
                }
            }

            /* Tall grass & flowers */
            if (top == BLOCK_GRASS && (b == BIOME_PLAINS || b == BIOME_FOREST || b == BIOME_SWAMP)) {
                uint32_t pf = rh % 100u;
                if (pf < 12u) {
                    set_blk(c, x, h + 1, z, BLOCK_TALL_GRASS);
                } else if (pf == 12u) {
                    set_blk(c, x, h + 1, z, BLOCK_FLOWER_RED);
                } else if (pf == 13u) {
                    set_blk(c, x, h + 1, z, BLOCK_FLOWER_YELLOW);
                }
            }
        }
    }

    /* 5. Occasional underground mossy stone dungeon */
    {
        uint32_t dr = hash3(seed ^ 0xDEAD1234u, c->cx, 42, c->cz);
        if ((dr % 48u) == 0) {
            int rx = 5, rz = 5;
            int ry = 20 + (int)((dr >> 8) % 16u);
            for (int dy = 0; dy <= 4; dy++) {
                for (int dx = 0; dx <= 5; dx++) {
                    for (int dz = 0; dz <= 5; dz++) {
                        bool wall = (dy == 0 || dy == 4 || dx == 0 || dx == 5 || dz == 0 || dz == 5);
                        if (wall) {
                            BlockId wb = (((dx + dz + dy) & 1) == 0) ? BLOCK_MOSSY_COBBLE : BLOCK_COBBLESTONE;
                            set_blk(c, rx + dx, ry + dy, rz + dz, wb);
                        } else {
                            set_blk(c, rx + dx, ry + dy, rz + dz, BLOCK_AIR);
                        }
                    }
                }
            }
            set_blk(c, rx + 2, ry + 1, rz + 2, BLOCK_CHEST);
            set_blk(c, rx + 3, ry + 1, rz + 3, BLOCK_TORCH);
        }
    }

    /* 6. Compute max_y and section_empty flags */
    uint8_t max_y = 0;
    for (int s = 0; s < CHUNK_SECTIONS; s++) {
        bool empty = true;
        int y0 = s * SECTION_H;
        int y1 = y0 + SECTION_H;
        for (int y = y0; y < y1; y++) {
            const uint8_t *row = &c->blocks[y << 8];
            for (int i = 0; i < 256; i++) {
                if (row[i] != BLOCK_AIR) {
                    empty = false;
                    if ((uint8_t)y > max_y) max_y = (uint8_t)y;
                }
            }
        }
        c->section_empty[s] = empty ? 1 : 0;
        c->section_dirty[s] = empty ? 0 : 1;
    }
    c->max_y = max_y;
    c->generated = true;
    c->light_dirty = true;
}

static bool is_safe_flat_spawn(uint32_t seed, int32_t x, int32_t z, int *out_h, BiomeId *out_b) {
    BiomeId b = BIOME_PLAINS;
    int h = sample_height(seed, x, z, &b);
    if (b == BIOME_OCEAN || h < SEA_LEVEL + 2 || h > SEA_LEVEL + 20) return false;

    /* Avoid ravines and ravine edges */
    for (int oz = -4; oz <= 4; oz += 4) {
        for (int ox = -4; ox <= 4; ox += 4) {
            float rv = value_noise2d(seed ^ 0xCAFEBABEu, (float)(x + ox) * 0.012f, (float)(z + oz) * 0.012f);
            if (fabsf(rv) < 0.045f) return false;
        }
    }

    /* Require gentle terrain slope */
    int h_e = sample_height(seed, x + 3, z, NULL);
    int h_w = sample_height(seed, x - 3, z, NULL);
    int h_n = sample_height(seed, x, z - 3, NULL);
    int h_s = sample_height(seed, x, z + 3, NULL);
    if (abs(h_e - h) > 2 || abs(h_w - h) > 2 || abs(h_n - h) > 2 || abs(h_s - h) > 2) {
        return false;
    }

    *out_h = h;
    *out_b = b;
    return true;
}

void worldgen_find_spawn(World *w, float *out_x, float *out_y, float *out_z) {
    uint32_t seed = w ? w->seed : 12345u;
    int32_t best_x = 8;
    int32_t best_z = 8;
    int best_h = 52;
    bool has_fallback = false;

    /* Search outward for a flat, scenic Plains or Forest clearing away from ravines */
    for (int r = 0; r <= 256; r += 8) {
        for (int dx = -r; dx <= r; dx += 8) {
            for (int dz = -r; dz <= r; dz += 8) {
                if (r > 0 && abs(dx) < r && abs(dz) < r) continue;
                int h = 0;
                BiomeId b = BIOME_PLAINS;
                if (!is_safe_flat_spawn(seed, dx, dz, &h, &b)) continue;

                if (b == BIOME_PLAINS || b == BIOME_FOREST) {
                    best_x = dx;
                    best_z = dz;
                    best_h = h;
                    goto found;
                }
                if (!has_fallback) {
                    best_x = dx;
                    best_z = dz;
                    best_h = h;
                    has_fallback = true;
                }
            }
        }
    }

    if (!has_fallback) {
        best_h = sample_height(seed, best_x, best_z, NULL);
    }

found:
    if (out_x) *out_x = (float)best_x + 0.5f;
    if (out_y) *out_y = (float)(best_h + 2);
    if (out_z) *out_z = (float)best_z + 0.5f;
}
