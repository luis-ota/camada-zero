#include "core/world_api.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t hash3(uint32_t seed, int32_t x, int32_t y, int32_t z) {
    uint32_t h = seed ^ ((uint32_t)x * 374761393u) ^ ((uint32_t)y * 668265263u) ^ ((uint32_t)z * 2147483647u);
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static inline float hash_f2(uint32_t seed, int32_t x, int32_t z) {
    return (float)(hash3(seed, x, 0, z) & 0xFFFFu) * (1.0f / 65535.0f);
}

static inline float hash_f3(uint32_t seed, int32_t x, int32_t y, int32_t z) {
    return (float)(hash3(seed, x, y, z) & 0xFFFFu) * (1.0f / 65535.0f);
}

static inline float smoothstep(float t) { return t * t * (3.0f - 2.0f * t); }

static float value_noise2d(uint32_t seed, float x, float z) {
    int32_t ix = cz_floori(x), iz = cz_floori(z);
    float fx = smoothstep(x - (float)ix), fz = smoothstep(z - (float)iz);
    float v00 = hash_f2(seed, ix, iz), v10 = hash_f2(seed, ix + 1, iz);
    float v01 = hash_f2(seed, ix, iz + 1), v11 = hash_f2(seed, ix + 1, iz + 1);
    return cz_lerpf(cz_lerpf(v00, v10, fx), cz_lerpf(v01, v11, fx), fz) * 2.0f - 1.0f;
}

static float fbm2d(uint32_t seed, float x, float z, int octaves) {
    float sum = 0.0f, amp = 0.5f, freq = 1.0f, norm = 0.0f;
    for (int i = 0; i < octaves; i++) {
        sum += amp * value_noise2d(seed + (uint32_t)i * 1013u, x * freq, z * freq);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.03f;
    }
    return sum / norm;
}

static inline float value_noise3d(uint32_t seed, float x, float y, float z) {
    int32_t ix = cz_floori(x), iy = cz_floori(y), iz = cz_floori(z);
    float fx = smoothstep(x - (float)ix), fy = smoothstep(y - (float)iy), fz = smoothstep(z - (float)iz);
    float x00 = cz_lerpf(hash_f3(seed, ix, iy, iz),     hash_f3(seed, ix + 1, iy, iz), fx);
    float x10 = cz_lerpf(hash_f3(seed, ix, iy + 1, iz), hash_f3(seed, ix + 1, iy + 1, iz), fx);
    float x01 = cz_lerpf(hash_f3(seed, ix, iy, iz + 1), hash_f3(seed, ix + 1, iy, iz + 1), fx);
    float x11 = cz_lerpf(hash_f3(seed, ix, iy + 1, iz + 1), hash_f3(seed, ix + 1, iy + 1, iz + 1), fx);
    return cz_lerpf(cz_lerpf(x00, x10, fy), cz_lerpf(x01, x11, fy), fz) * 2.0f - 1.0f;
}

static inline BiomeId classify_biome(float cont, float temp, float moist) {
    if (cont < -0.22f) return BIOME_OCEAN;
    if (cont > 0.32f)  return BIOME_MOUNTAINS;
    if (temp < -0.22f) return BIOME_TAIGA;
    if (temp > 0.22f && moist < -0.05f) return BIOME_DESERT;
    if (moist > 0.28f && cont < 0.08f)  return BIOME_SWAMP;
    if (moist > 0.04f) return BIOME_FOREST;
    return BIOME_PLAINS;
}

BiomeId worldgen_sample_biome(uint32_t seed, int32_t x, int32_t z) {
    float wx = (float)x, wz = (float)z;
    float cont  = fbm2d(seed ^ 0x1A2B3C4Du, wx * 0.0035f, wz * 0.0035f, 3);
    float temp  = fbm2d(seed ^ 0x5E6F7A8Bu, wx * 0.0040f, wz * 0.0040f, 2);
    float moist = fbm2d(seed ^ 0x9C0D1E2Fu, wx * 0.0040f, wz * 0.0040f, 2);
    return classify_biome(cont, temp, moist);
}

static int sample_height(uint32_t seed, int32_t wx, int32_t wz, BiomeId *out_biome) {
    /* Snap to 4-block coarse lattice so sample_height matches worldgen_generate_chunk bit-for-bit */
    int32_t gx0 = cz_div_floor(wx, 4) * 4;
    int32_t gz0 = cz_div_floor(wz, 4) * 4;
    float fx = (float)(wx - gx0) * 0.25f;
    float fz = (float)(wz - gz0) * 0.25f;

    float cont = cz_lerpf(
        cz_lerpf(fbm2d(seed ^ 0x1A2B3C4Du, (float)gx0 * 0.0035f, (float)gz0 * 0.0035f, 3),
                 fbm2d(seed ^ 0x1A2B3C4Du, (float)(gx0 + 4) * 0.0035f, (float)gz0 * 0.0035f, 3), fx),
        cz_lerpf(fbm2d(seed ^ 0x1A2B3C4Du, (float)gx0 * 0.0035f, (float)(gz0 + 4) * 0.0035f, 3),
                 fbm2d(seed ^ 0x1A2B3C4Du, (float)(gx0 + 4) * 0.0035f, (float)(gz0 + 4) * 0.0035f, 3), fx), fz);
    float temp = cz_lerpf(
        cz_lerpf(fbm2d(seed ^ 0x5E6F7A8Bu, (float)gx0 * 0.0040f, (float)gz0 * 0.0040f, 2),
                 fbm2d(seed ^ 0x5E6F7A8Bu, (float)(gx0 + 4) * 0.0040f, (float)gz0 * 0.0040f, 2), fx),
        cz_lerpf(fbm2d(seed ^ 0x5E6F7A8Bu, (float)gx0 * 0.0040f, (float)(gz0 + 4) * 0.0040f, 2),
                 fbm2d(seed ^ 0x5E6F7A8Bu, (float)(gx0 + 4) * 0.0040f, (float)(gz0 + 4) * 0.0040f, 2), fx), fz);
    float moist = cz_lerpf(
        cz_lerpf(fbm2d(seed ^ 0x9C0D1E2Fu, (float)gx0 * 0.0040f, (float)gz0 * 0.0040f, 2),
                 fbm2d(seed ^ 0x9C0D1E2Fu, (float)(gx0 + 4) * 0.0040f, (float)gz0 * 0.0040f, 2), fx),
        cz_lerpf(fbm2d(seed ^ 0x9C0D1E2Fu, (float)gx0 * 0.0040f, (float)(gz0 + 4) * 0.0040f, 2),
                 fbm2d(seed ^ 0x9C0D1E2Fu, (float)(gx0 + 4) * 0.0040f, (float)(gz0 + 4) * 0.0040f, 2), fx), fz);
    float hills = cz_lerpf(
        cz_lerpf(fbm2d(seed ^ 0x778899AAu, (float)gx0 * 0.0070f, (float)gz0 * 0.0070f, 2),
                 fbm2d(seed ^ 0x778899AAu, (float)(gx0 + 4) * 0.0070f, (float)gz0 * 0.0070f, 2), fx),
        cz_lerpf(fbm2d(seed ^ 0x778899AAu, (float)gx0 * 0.0070f, (float)(gz0 + 4) * 0.0070f, 2),
                 fbm2d(seed ^ 0x778899AAu, (float)(gx0 + 4) * 0.0070f, (float)(gz0 + 4) * 0.0070f, 2), fx), fz);

    BiomeId b = classify_biome(cont, temp, moist);
    if (out_biome) *out_biome = b;

    float detail = fbm2d(seed ^ 0x33445566u, (float)wx * 0.015f, (float)wz * 0.015f, 2);

    float base = 52.0f + cont * 24.0f;
    float amp = 6.0f;
    if (cont > 0.20f) {
        float m = (cont - 0.20f) * 2.0f;
        if (m > 1.0f) m = 1.0f;
        amp += m * 28.0f;
        base += m * 14.0f;
    } else if (cont < -0.15f) {
        float o = (-0.15f - cont) * 2.2222f;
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

static void place_oak_tree(Chunk *c, int x, int y, int z, uint32_t h, bool birch, uint8_t *max_y) {
    int height = 4 + (int)(h % 3);
    if (y + height + 2 >= CHUNK_H) return;
    BlockId log = birch ? BLOCK_BIRCH_LOG : BLOCK_OAK_LOG;
    BlockId leaves = birch ? BLOCK_BIRCH_LEAVES : BLOCK_OAK_LEAVES;

    for (int dy = height - 2; dy <= height + 1; dy++) {
        int rad = (dy >= height) ? 1 : 2;
        for (int dx = -rad; dx <= rad; dx++) {
            for (int dz = -rad; dz <= rad; dz++) {
                if (dx == 0 && dz == 0 && dy < height) continue;
                if (rad == 2 && (dx == -2 || dx == 2) && (dz == -2 || dz == 2) && (((dx + dz + dy) & 1) == 0)) continue;
                if (get_blk(c, x + dx, y + dy, z + dz) == BLOCK_AIR) {
                    set_blk(c, x + dx, y + dy, z + dz, leaves);
                }
            }
        }
    }
    for (int dy = 0; dy < height; dy++) set_blk(c, x, y + dy, z, log);
    if ((uint8_t)(y + height + 1) > *max_y) *max_y = (uint8_t)(y + height + 1);
}

static void place_spruce_tree(Chunk *c, int x, int y, int z, uint32_t h, uint8_t *max_y) {
    int height = 6 + (int)(h % 3);
    if (y + height + 2 >= CHUNK_H) return;

    for (int dy = 2; dy <= height + 1; dy++) {
        int rad = (dy == height + 1) ? 0 : (dy == height ? 1 : (dy >= height - 2 ? 2 : (((dy & 1) == 0) ? 2 : 1)));
        for (int dx = -rad; dx <= rad; dx++) {
            for (int dz = -rad; dz <= rad; dz++) {
                if (rad == 2 && (dx == -2 || dx == 2) && (dz == -2 || dz == 2)) continue;
                if (get_blk(c, x + dx, y + dy, z + dz) == BLOCK_AIR) {
                    set_blk(c, x + dx, y + dy, z + dz, BLOCK_SPRUCE_LEAVES);
                }
            }
        }
    }
    for (int dy = 0; dy < height; dy++) set_blk(c, x, y + dy, z, BLOCK_SPRUCE_LOG);
    if ((uint8_t)(y + height + 1) > *max_y) *max_y = (uint8_t)(y + height + 1);
}

static void place_ore_vein(Chunk *c, uint32_t seed, int x, int y, int z, BlockId ore, int size) {
    for (int i = 0; i < size; i++) {
        uint32_t r = hash3(seed + (uint32_t)i * 7919u, x, y, z);
        int ox = x + (int)(r % 3) - 1;
        int oy = y + (int)((r >> 4) % 3) - 1;
        int oz = z + (int)((r >> 8) % 3) - 1;
        if ((uint32_t)ox < CHUNK_W && (uint32_t)oy < CHUNK_H && (uint32_t)oz < CHUNK_D) {
            int idx = chunk_idx(ox, oy, oz);
            if (c->blocks[idx] == BLOCK_STONE) c->blocks[idx] = (uint8_t)ore;
        }
    }
}

static void place_region_structures(World *w, Chunk *c, int32_t bwx, int32_t bwz,
                                    const int surf_y[CHUNK_W][CHUNK_D], uint8_t *max_y);

#include "dimension_terrain.inc"

void worldgen_generate_chunk(World *w, Chunk *c) {
    if (!w || !c) return;
    uint32_t seed = w->seed;

    memset(c->meta, 0, sizeof(c->meta));
    if (w->dimension == DIM_NETHER || w->dimension == DIM_END) {
        generate_dimension(w, c);
        return;
    }

    int base_wx = c->cx * CHUNK_W;
    int base_wz = c->cz * CHUNK_D;

    int surf_y[CHUNK_W][CHUNK_D];
    int min_h = CHUNK_H - 1;
    int max_h = 0;

    /* 1. Compute 2D heightmap and biomes (coarse 5x5 grid for low-freq climate/hills) */
    float g_cont[5][5], g_temp[5][5], g_moist[5][5], g_hills[5][5];
    for (int gz = 0; gz < 5; gz++) {
        float fz = (float)(base_wz + (gz << 2));
        for (int gx = 0; gx < 5; gx++) {
            float fx = (float)(base_wx + (gx << 2));
            g_cont[gx][gz]  = fbm2d(seed ^ 0x1A2B3C4Du, fx * 0.0035f, fz * 0.0035f, 3);
            g_temp[gx][gz]  = fbm2d(seed ^ 0x5E6F7A8Bu, fx * 0.0040f, fz * 0.0040f, 2);
            g_moist[gx][gz] = fbm2d(seed ^ 0x9C0D1E2Fu, fx * 0.0040f, fz * 0.0040f, 2);
            g_hills[gx][gz] = fbm2d(seed ^ 0x778899AAu, fx * 0.0070f, fz * 0.0070f, 2);
        }
    }

    for (int z = 0; z < CHUNK_D; z++) {
        int gz = z >> 2;
        float fz = (float)(z & 3) * 0.25f;
        float wz_f = (float)(base_wz + z);
        for (int x = 0; x < CHUNK_W; x++) {
            int gx = x >> 2;
            float fx = (float)(x & 3) * 0.25f;
            float wx_f = (float)(base_wx + x);

            float cont  = cz_lerpf(cz_lerpf(g_cont[gx][gz],  g_cont[gx+1][gz],  fx), cz_lerpf(g_cont[gx][gz+1],  g_cont[gx+1][gz+1],  fx), fz);
            float temp  = cz_lerpf(cz_lerpf(g_temp[gx][gz],  g_temp[gx+1][gz],  fx), cz_lerpf(g_temp[gx][gz+1],  g_temp[gx+1][gz+1],  fx), fz);
            float moist = cz_lerpf(cz_lerpf(g_moist[gx][gz], g_moist[gx+1][gz], fx), cz_lerpf(g_moist[gx][gz+1], g_moist[gx+1][gz+1], fx), fz);
            float hills = cz_lerpf(cz_lerpf(g_hills[gx][gz], g_hills[gx+1][gz], fx), cz_lerpf(g_hills[gx][gz+1], g_hills[gx+1][gz+1], fx), fz);
            float detail = fbm2d(seed ^ 0x33445566u, wx_f * 0.015f, wz_f * 0.015f, 2);

            BiomeId b = classify_biome(cont, temp, moist);
            float base = 52.0f + cont * 24.0f, amp = 6.0f;
            if (cont > 0.20f) {
                float m = (cont - 0.20f) * 2.0f; if (m > 1.0f) m = 1.0f;
                amp += m * 28.0f; base += m * 14.0f;
            } else if (cont < -0.15f) {
                float o = (-0.15f - cont) * 2.2222f; if (o > 1.0f) o = 1.0f;
                base -= o * 14.0f; amp = 4.0f;
            } else if (b == BIOME_SWAMP) {
                base = 48.0f + cont * 4.0f; amp = 2.5f;
            } else if (b == BIOME_PLAINS || b == BIOME_DESERT) {
                amp = 4.5f;
            }
            int h = cz_clampi((int)(base + detail * amp + hills * (amp * 0.6f)), 8, CHUNK_H - 16);

            surf_y[x][z] = h;
            c->biomes[z * CHUNK_W + x] = (uint8_t)b;
            if (h < min_h) min_h = h;
            if (h > max_h) max_h = h;
        }
    }

    int top_fill = (max_h > SEA_LEVEL) ? max_h : SEA_LEVEL;
    uint8_t max_y = (uint8_t)top_fill;

    /* Fast horizontal slice fills */
    memset(&c->blocks[0], BLOCK_BEDROCK, 256);
    int stone_solid_top = (min_h >= 7) ? (min_h - 4) : 2;
    memset(&c->blocks[3 << 8], BLOCK_STONE, (size_t)(stone_solid_top - 2) << 8);
    if (top_fill + 1 < CHUNK_H) {
        memset(&c->blocks[(top_fill + 1) << 8], BLOCK_AIR, (size_t)(CHUNK_H - 1 - top_fill) << 8);
    }

    /* Fill strata & water per column only in the transition band */
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int32_t wx = base_wx + x;
            int32_t wz = base_wz + z;
            int h = surf_y[x][z];
            BiomeId b = (BiomeId)c->biomes[z * CHUNK_W + x];

            c->blocks[chunk_idx(x, 1, z)] = (uint8_t)(((hash3(seed, wx, 1, wz) & 3u) != 0) ? BLOCK_BEDROCK : BLOCK_STONE);
            c->blocks[chunk_idx(x, 2, z)] = (uint8_t)(((hash3(seed, wx, 2, wz) & 3u) == 0) ? BLOCK_BEDROCK : BLOCK_STONE);

            for (int y = stone_solid_top + 1; y <= h - 4; y++) {
                c->blocks[chunk_idx(x, y, z)] = BLOCK_STONE;
            }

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
                    c->blocks[chunk_idx(x, y, z)] = (uint8_t)((b == BIOME_DESERT && y == h - 3) ? BLOCK_SANDSTONE : sub);
                }
            }
            c->blocks[chunk_idx(x, h, z)] = (uint8_t)top;

            if (h < SEA_LEVEL) {
                for (int y = h + 1; y <= SEA_LEVEL; y++) {
                    c->blocks[chunk_idx(x, y, z)] = (uint8_t)((b == BIOME_TAIGA && y == SEA_LEVEL) ? BLOCK_ICE : BLOCK_WATER);
                }
                for (int y = SEA_LEVEL + 1; y <= top_fill; y++) {
                    c->blocks[chunk_idx(x, y, z)] = BLOCK_AIR;
                }
            } else {
                for (int y = h + 1; y <= top_fill; y++) {
                    c->blocks[chunk_idx(x, y, z)] = BLOCK_AIR;
                }
            }
        }
    }

    /* 2. Fast 4x4x4 lattice-interpolated 3D Caves & Ravines (never evaluated above surface!) */
    int max_cave_y = (max_h < SEA_LEVEL) ? max_h : max_h - 1;
    if (max_cave_y > 3) {
        int gy_max = (max_cave_y >> 2) + 2;
        if (gy_max > 32) gy_max = 32;
        float n1_grid[5][33][5];
        float n2_grid[5][33][5];

        for (int gz = 0; gz < 5; gz++) {
            float wz = (float)(base_wz + (gz << 2));
            for (int gx = 0; gx < 5; gx++) {
                float wx = (float)(base_wx + (gx << 2));
                for (int gy = 0; gy < gy_max; gy++) {
                    float wy = (float)(gy << 2);
                    n1_grid[gx][gy][gz] = value_noise3d(seed ^ 0x11112222u, wx * 0.045f, wy * 0.065f, wz * 0.045f);
                    n2_grid[gx][gy][gz] = value_noise3d(seed ^ 0x33334444u, wx * 0.045f, wy * 0.065f, wz * 0.045f);
                }
            }
        }

        for (int z = 0; z < CHUNK_D; z++) {
            int gz = z >> 2;
            float fz = (float)(z & 3) * 0.25f;
            for (int x = 0; x < CHUNK_W; x++) {
                int gx = x >> 2;
                float fx = (float)(x & 3) * 0.25f;
                int h = surf_y[x][z];
                int col_max_y = (h < SEA_LEVEL) ? (h - 3) : (h - 1);
                float ravine = value_noise2d(seed ^ 0xCAFEBABEu, (float)(base_wx + x) * 0.012f, (float)(base_wz + z) * 0.012f);
                bool in_ravine = fabsf(ravine) < 0.022f && h >= SEA_LEVEL;

                for (int y = 3; y <= col_max_y; y++) {
                    if (in_ravine && y >= 18) {
                        c->blocks[chunk_idx(x, y, z)] = BLOCK_AIR;
                        continue;
                    }
                    int gy = y >> 2;
                    float fy = (float)(y & 3) * 0.25f;
                    float n1 = cz_lerpf(
                        cz_lerpf(cz_lerpf(n1_grid[gx][gy][gz],     n1_grid[gx+1][gy][gz], fx),
                                 cz_lerpf(n1_grid[gx][gy+1][gz],   n1_grid[gx+1][gy+1][gz], fx), fy),
                        cz_lerpf(cz_lerpf(n1_grid[gx][gy][gz+1],   n1_grid[gx+1][gy][gz+1], fx),
                                 cz_lerpf(n1_grid[gx][gy+1][gz+1], n1_grid[gx+1][gy+1][gz+1], fx), fy), fz);
                    if (n1 * n1 >= 0.014f) continue;
                    float n2 = cz_lerpf(
                        cz_lerpf(cz_lerpf(n2_grid[gx][gy][gz],     n2_grid[gx+1][gy][gz], fx),
                                 cz_lerpf(n2_grid[gx][gy+1][gz],   n2_grid[gx+1][gy+1][gz], fx), fy),
                        cz_lerpf(cz_lerpf(n2_grid[gx][gy][gz+1],   n2_grid[gx+1][gy][gz+1], fx),
                                 cz_lerpf(n2_grid[gx][gy+1][gz+1], n2_grid[gx+1][gy+1][gz+1], fx), fy), fz);

                    if (n1 * n1 + n2 * n2 < 0.014f) {
                        c->blocks[chunk_idx(x, y, z)] = (y <= 10) ? BLOCK_LAVA : BLOCK_AIR;
                    }
                }
            }
        }
    }

    /* 3. Ores */
    for (int i = 0; i < 14; i++) {
        uint32_t r = hash3(seed ^ 0xA0A0u, c->cx, i, c->cz);
        place_ore_vein(c, seed + (uint32_t)i, (int)(r & 15u), 6 + (int)((r >> 8) % 80u), (int)((r >> 4) & 15u), BLOCK_COAL_ORE, 6);
    }
    for (int i = 0; i < 10; i++) {
        uint32_t r = hash3(seed ^ 0xB0B0u, c->cx, i, c->cz);
        place_ore_vein(c, seed + (uint32_t)i, (int)(r & 15u), 5 + (int)((r >> 8) % 56u), (int)((r >> 4) & 15u), BLOCK_IRON_ORE, 5);
    }
    for (int i = 0; i < 3; i++) {
        uint32_t r = hash3(seed ^ 0xC0C0u, c->cx, i, c->cz);
        place_ore_vein(c, seed + (uint32_t)i, (int)(r & 15u), 5 + (int)((r >> 8) % 28u), (int)((r >> 4) & 15u), BLOCK_GOLD_ORE, 4);
    }
    for (int i = 0; i < 4; i++) {
        uint32_t r = hash3(seed ^ 0xD0D0u, c->cx, i, c->cz);
        place_ore_vein(c, seed + (uint32_t)i, (int)(r & 15u), 5 + (int)((r >> 8) % 14u), (int)((r >> 4) & 15u), BLOCK_REDSTONE_ORE, 4);
    }
    for (int i = 0; i < 2; i++) {
        uint32_t r = hash3(seed ^ 0xE0E0u, c->cx, i, c->cz);
        place_ore_vein(c, seed + (uint32_t)i, (int)(r & 15u), 10 + (int)((r >> 8) % 22u), (int)((r >> 4) & 15u), BLOCK_LAPIS_ORE, 4);
    }
    {
        uint32_t r = hash3(seed ^ 0xF0F0u, c->cx, 0, c->cz);
        if ((r & 1u) == 0) {
            place_ore_vein(c, seed + 99u, (int)((r >> 2) & 15u), 4 + (int)((r >> 10) % 12u), (int)((r >> 6) & 15u), BLOCK_DIAMOND_ORE, 4);
        }
    }

    /* 4. Surface Features */
    for (int z = 0; z < CHUNK_D; z++) {
        for (int x = 0; x < CHUNK_W; x++) {
            int h = surf_y[x][z];
            if (h < SEA_LEVEL) continue;
            BlockId top = (BlockId)c->blocks[chunk_idx(x, h, z)];
            if (c->blocks[chunk_idx(x, h + 1, z)] != BLOCK_AIR) continue;

            BiomeId b = (BiomeId)c->biomes[z * CHUNK_W + x];
            uint32_t rh = hash3(seed ^ 0x55AA55AAu, base_wx + x, h, base_wz + z);

            if (b == BIOME_TAIGA && top == BLOCK_GRASS) {
                set_blk(c, x, h + 1, z, BLOCK_SNOW_LAYER);
                if ((uint8_t)(h + 1) > max_y) max_y = (uint8_t)(h + 1);
            }

            if (x >= 2 && x <= 13 && z >= 2 && z <= 13) {
                if (b == BIOME_FOREST && top == BLOCK_GRASS && (rh % 35u) == 0) {
                    place_oak_tree(c, x, h + 1, z, rh >> 8, (rh & 64u) != 0, &max_y);
                    continue;
                }
                if (b == BIOME_PLAINS && top == BLOCK_GRASS && (rh % 180u) == 0) {
                    place_oak_tree(c, x, h + 1, z, rh >> 8, false, &max_y);
                    continue;
                }
                if (b == BIOME_SWAMP && top == BLOCK_GRASS && (rh % 65u) == 0) {
                    place_oak_tree(c, x, h + 1, z, rh >> 8, false, &max_y);
                    continue;
                }
                if (b == BIOME_TAIGA && top == BLOCK_GRASS && (rh % 40u) == 0) {
                    place_spruce_tree(c, x, h + 1, z, rh >> 8, &max_y);
                    continue;
                }
            }

            if (b == BIOME_DESERT && top == BLOCK_SAND && (rh % 90u) == 0) {
                int ch = 2 + (int)((rh >> 8) & 1u);
                for (int dy = 1; dy <= ch && h + dy < CHUNK_H; dy++) {
                    set_blk(c, x, h + dy, z, BLOCK_CACTUS);
                    if ((uint8_t)(h + dy) > max_y) max_y = (uint8_t)(h + dy);
                }
                continue;
            }

            if ((top == BLOCK_SAND || top == BLOCK_GRASS) && h == SEA_LEVEL && (rh % 28u) == 0) {
                if (get_blk(c, x - 1, h, z) == BLOCK_WATER || get_blk(c, x + 1, h, z) == BLOCK_WATER ||
                    get_blk(c, x, h, z - 1) == BLOCK_WATER || get_blk(c, x, h, z + 1) == BLOCK_WATER) {
                    int sh = 2 + (int)((rh >> 8) & 1u);
                    for (int dy = 1; dy <= sh && h + dy < CHUNK_H; dy++) {
                        set_blk(c, x, h + dy, z, BLOCK_SUGAR_CANE);
                        if ((uint8_t)(h + dy) > max_y) max_y = (uint8_t)(h + dy);
                    }
                    continue;
                }
            }

            if (top == BLOCK_GRASS && (b == BIOME_PLAINS || b == BIOME_FOREST || b == BIOME_SWAMP)) {
                uint32_t pf = rh % 100u;
                if (pf < 12u)      { set_blk(c, x, h + 1, z, BLOCK_TALL_GRASS);    if ((uint8_t)(h + 1) > max_y) max_y = (uint8_t)(h + 1); }
                else if (pf == 12u){ set_blk(c, x, h + 1, z, BLOCK_FLOWER_RED);    if ((uint8_t)(h + 1) > max_y) max_y = (uint8_t)(h + 1); }
                else if (pf == 13u){ set_blk(c, x, h + 1, z, BLOCK_FLOWER_YELLOW); if ((uint8_t)(h + 1) > max_y) max_y = (uint8_t)(h + 1); }
            }
        }
    }

    /* 5. Occasional underground mossy stone dungeon */
    {
        uint32_t dr = hash3(seed ^ 0xDEAD1234u, c->cx, 42, c->cz);
        if ((dr % 48u) == 0) {
            int rx = 5, rz = 5, ry = 20 + (int)((dr >> 8) % 16u);
            for (int dy = 0; dy <= 4; dy++) {
                for (int dx = 0; dx <= 5; dx++) {
                    for (int dz = 0; dz <= 5; dz++) {
                        bool wall = (dy == 0 || dy == 4 || dx == 0 || dx == 5 || dz == 0 || dz == 5);
                        set_blk(c, rx + dx, ry + dy, rz + dz,
                                wall ? ((((dx + dz + dy) & 1) == 0) ? BLOCK_MOSSY_COBBLE : BLOCK_COBBLESTONE) : BLOCK_AIR);
                    }
                }
            }
            set_blk(c, rx + 2, ry + 1, rz + 2, BLOCK_CHEST);
            set_blk(c, rx + 3, ry + 1, rz + 3, BLOCK_TORCH);
        }
    }

    /* 5b. Deterministic Macro-Grid Villages & Wilderness Structures */
    place_region_structures(w, c, base_wx, base_wz, surf_y, &max_y);

    /* 6. Fast section_empty / section_dirty flags using max_y */
    /* Foundations and roads can remove the previous highest block. */
    while (max_y > 0) {
        const uint8_t *row = &c->blocks[max_y << 8];
        int i = 0;
        while (i < 256 && row[i] == BLOCK_AIR) i++;
        if (i < 256) break;
        max_y--;
    }
    int max_sec = max_y / SECTION_H;
    for (int s = 0; s < CHUNK_SECTIONS; s++) {
        if (s > max_sec) {
            c->section_empty[s] = 1;
            c->section_dirty[s] = 0;
        } else {
            c->section_empty[s] = 0;
            c->section_dirty[s] = 1;
        }
    }
    c->max_y = max_y;
    c->generated = true;
    c->light_dirty = true;
}

static inline void set_wblk(Chunk *c, int32_t bwx, int32_t bwz,
                            int32_t wx, int y, int32_t wz, BlockId id, uint8_t *max_y) {
    int lx = wx - bwx;
    int lz = wz - bwz;
    if ((uint32_t)lx < CHUNK_W && (uint32_t)lz < CHUNK_D && y >= 1 && y < CHUNK_H - 1) {
        c->blocks[chunk_idx(lx, y, lz)] = (uint8_t)id;
        if (id != BLOCK_AIR && (uint8_t)y > *max_y) *max_y = (uint8_t)y;
    }
}

static void level_foundation(Chunk *c, int32_t bwx, int32_t bwz,
                             int32_t x0, int32_t z0, int32_t x1, int32_t z1,
                             int fy, BlockId base_blk, int clear_h, uint8_t *max_y) {
    int32_t cx0 = (x0 > bwx) ? x0 : bwx;
    int32_t cx1 = (x1 < bwx + 15) ? x1 : bwx + 15;
    int32_t cz0 = (z0 > bwz) ? z0 : bwz;
    int32_t cz1 = (z1 < bwz + 15) ? z1 : bwz + 15;
    if (cx0 > cx1 || cz0 > cz1) return;

    for (int32_t wz = cz0; wz <= cz1; wz++) {
        int lz = wz - bwz;
        for (int32_t wx = cx0; wx <= cx1; wx++) {
            int lx = wx - bwx;
            c->blocks[chunk_idx(lx, fy, lz)] = (uint8_t)base_blk;
            if ((uint8_t)fy > *max_y) *max_y = (uint8_t)fy;
            for (int y = fy - 1; y >= 2 && y >= fy - 10; y--) {
                BlockId cur = (BlockId)c->blocks[chunk_idx(lx, y, lz)];
                if (cur != BLOCK_AIR && cur != BLOCK_WATER && cur != BLOCK_TALL_GRASS && cur != BLOCK_SNOW_LAYER) break;
                c->blocks[chunk_idx(lx, y, lz)] = (uint8_t)base_blk;
            }
            for (int y = fy + 1; y <= fy + clear_h && y < CHUNK_H - 1; y++) {
                c->blocks[chunk_idx(lx, y, lz)] = BLOCK_AIR;
            }
        }
    }
}

static void place_door(Chunk *c, int32_t bwx, int32_t bwz, int32_t x, int floor_y,
                       int32_t z, uint8_t facing, uint8_t *max_y) {
    int lx = x - bwx, lz = z - bwz;
    if ((unsigned)lx >= CHUNK_W || (unsigned)lz >= CHUNK_D) return;
    for (int half = 0; half < 2; half++) {
        int y = floor_y + 1 + half;
        set_wblk(c, bwx, bwz, x, y, z, BLOCK_DOOR, max_y);
        c->meta[chunk_idx(lx, y, lz)] = (uint8_t)(facing | (half << 3));
    }
}

static void build_village(Chunk *c, int32_t bwx, int32_t bwz,
                          const int surf_y[CHUNK_W][CHUNK_D],
                          int32_t vx, int vy, int32_t vz, BiomeId vb, uint8_t *max_y) {
    if (vx + 16 < bwx || vx - 16 > bwx + 15 || vz + 16 < bwz || vz - 16 > bwz + 15) return;

    BlockId wall   = (vb == BIOME_DESERT) ? BLOCK_SANDSTONE : (vb == BIOME_TAIGA ? BLOCK_SPRUCE_PLANKS : BLOCK_OAK_PLANKS);
    BlockId log    = (vb == BIOME_DESERT) ? BLOCK_SANDSTONE : (vb == BIOME_TAIGA ? BLOCK_SPRUCE_LOG    : BLOCK_OAK_LOG);
    BlockId slab   = (vb == BIOME_DESERT) ? BLOCK_STONE_SLAB : BLOCK_WOOD_SLAB;
    BlockId cobble = (vb == BIOME_DESERT) ? BLOCK_SANDSTONE : BLOCK_COBBLESTONE;
    BlockId path   = (vb == BIOME_DESERT) ? BLOCK_SANDSTONE : BLOCK_GRAVEL;

    /* 1. Level roads and lamp posts */
    for (int32_t wz = bwz; wz < bwz + CHUNK_D; wz++) {
        for (int32_t wx = bwx; wx < bwx + CHUNK_W; wx++) {
            bool on_ew = (wz >= vz - 1 && wz <= vz + 1 && wx >= vx - 14 && wx <= vx + 14);
            bool on_ns = (wx >= vx - 1 && wx <= vx + 1 && wz >= vz - 14 && wz <= vz + 14);
            if (on_ew || on_ns) {
                /* Keep the central streets level with both thresholds, even over water. */
                level_foundation(c, bwx, bwz, wx, wz, wx, wz, vy, cobble, 3, max_y);
                set_wblk(c, bwx, bwz, wx, vy, wz, path, max_y);
            }
        }
    }
    static const int32_t lamps[4][2] = {{-4, -4}, {4, -4}, {-4, 4}, {4, 4}};
    for (int i = 0; i < 4; i++) {
        int32_t lx = vx + lamps[i][0], lz = vz + lamps[i][1];
        if (lx >= bwx && lx <= bwx + 15 && lz >= bwz && lz <= bwz + 15) {
            int ly = surf_y[lx - bwx][lz - bwz];
            if (ly < vy - 4) ly = vy;
            set_wblk(c, bwx, bwz, lx, ly + 1, lz, log, max_y);
            set_wblk(c, bwx, bwz, lx, ly + 2, lz, log, max_y);
            set_wblk(c, bwx, bwz, lx, ly + 3, lz, log, max_y);
            set_wblk(c, bwx, bwz, lx, ly + 4, lz, BLOCK_TORCH, max_y);
        }
    }

    /* 2. Central Well [vx-2..vx+2] x [vz-2..vz+2] */
    level_foundation(c, bwx, bwz, vx - 2, vz - 2, vx + 2, vz + 2, vy, cobble, 5, max_y);
    for (int dx = -2; dx <= 2; dx++) {
        for (int dz = -2; dz <= 2; dz++) {
            bool rim = (dx == -2 || dx == 2 || dz == -2 || dz == 2);
            set_wblk(c, bwx, bwz, vx + dx, vy, vz + dz, rim ? cobble : BLOCK_WATER, max_y);
            set_wblk(c, bwx, bwz, vx + dx, vy + 4, vz + dz, slab, max_y);
        }
    }
    for (int dx = -2; dx <= 2; dx += 4) {
        for (int dz = -2; dz <= 2; dz += 4) {
            for (int dy = 1; dy <= 3; dy++) set_wblk(c, bwx, bwz, vx + dx, vy + dy, vz + dz, log, max_y);
            set_wblk(c, bwx, bwz, vx + dx, vy + 3, vz + dz + (dz < 0 ? -1 : 1), BLOCK_TORCH, max_y);
        }
    }

    /* 3. Two Cottages */
    static const int32_t cottages[2][4] = {
        { 5, -10,  5, -7}, /* x0, z0, door_dx, door_dz */
        {-11,  5, -8,  5}
    };
    for (int ci = 0; ci < 2; ci++) {
        int32_t hx = vx + cottages[ci][0], hz = vz + cottages[ci][1];
        level_foundation(c, bwx, bwz, hx, hz, hx + 6, hz + 6, vy, cobble, 6, max_y);
        for (int dx = 0; dx <= 6; dx++) {
            for (int dz = 0; dz <= 6; dz++) {
                bool edge = (dx == 0 || dx == 6 || dz == 0 || dz == 6);
                bool corner = (dx == 0 || dx == 6) && (dz == 0 || dz == 6);
                set_wblk(c, bwx, bwz, hx + dx, vy, hz + dz, edge ? cobble : wall, max_y);
                if (edge) {
                    for (int dy = 1; dy <= 3; dy++) {
                        bool win = (dy == 2 && !corner && (dx == 3 || dz == 3));
                        set_wblk(c, bwx, bwz, hx + dx, vy + dy, hz + dz,
                                 corner ? log : (win ? BLOCK_GLASS : wall), max_y);
                    }
                }
                set_wblk(c, bwx, bwz, hx + dx, vy + 4, hz + dz,
                         (dx >= 1 && dx <= 5 && dz >= 1 && dz <= 5) ? wall : slab, max_y);
                if (dx >= 2 && dx <= 4 && dz >= 2 && dz <= 4) {
                    set_wblk(c, bwx, bwz, hx + dx, vy + 5, hz + dz, slab, max_y);
                }
            }
        }
        int32_t ddx = vx + cottages[ci][2], ddz = vz + cottages[ci][3];
        /* West and north doors respectively. Clip each approach independently of
           the doorway so the path also exists across a chunk boundary. */
        if (ci == 0)
            level_foundation(c, bwx, bwz, vx + 2, ddz - 1, ddx - 1, ddz + 1, vy, cobble, 3, max_y);
        else
            level_foundation(c, bwx, bwz, ddx - 1, vz + 2, ddx + 1, ddz - 1, vy, cobble, 3, max_y);
        place_door(c, bwx, bwz, ddx, vy, ddz, ci == 0 ? 3 : 0, max_y);
        set_wblk(c, bwx, bwz, hx + 3, vy + 3, hz + 3, BLOCK_TORCH, max_y);
        set_wblk(c, bwx, bwz, hx + 1, vy + 1, hz + 1, (ci == 0) ? BLOCK_CRAFTING_TABLE : BLOCK_FURNACE, max_y);
        set_wblk(c, bwx, bwz, hx + 5, vy + 1, hz + 5, BLOCK_BED, max_y);
    }

    /* 4. Blacksmith / Forge [vx-12..vx-5] x [vz-11..vz-5] */
    {
        int32_t bx = vx - 12, bz = vz - 11;
        level_foundation(c, bwx, bwz, bx, bz, bx + 7, bz + 6, vy, cobble, 5, max_y);
        for (int dx = 0; dx <= 7; dx++) {
            for (int dz = 0; dz <= 6; dz++) {
                set_wblk(c, bwx, bwz, bx + dx, vy, bz + dz, cobble, max_y);
                set_wblk(c, bwx, bwz, bx + dx, vy + 4, bz + dz, cobble, max_y);
                if (dx == 0 || dx == 7 || dz == 0) {
                    for (int dy = 1; dy <= 3; dy++) {
                        set_wblk(c, bwx, bwz, bx + dx, vy + dy, bz + dz, cobble, max_y);
                    }
                }
            }
        }
        for (int dy = 1; dy <= 3; dy++) {
            set_wblk(c, bwx, bwz, bx, vy + dy, bz + 6, log, max_y);
            set_wblk(c, bwx, bwz, bx + 7, vy + dy, bz + 6, log, max_y);
        }
        set_wblk(c, bwx, bwz, bx + 2, vy, bz + 2, BLOCK_LAVA, max_y);
        set_wblk(c, bwx, bwz, bx + 1, vy + 1, bz + 1, BLOCK_FURNACE, max_y);
        set_wblk(c, bwx, bwz, bx + 2, vy + 1, bz + 1, BLOCK_FURNACE, max_y);
        set_wblk(c, bwx, bwz, bx + 5, vy + 1, bz + 2, BLOCK_CHEST, max_y);
        set_wblk(c, bwx, bwz, bx + 4, vy + 3, bz + 1, BLOCK_TORCH, max_y);
    }

    /* 5. Farm Plot [vx+5..vx+11] x [vz+5..vz+11] */
    {
        int32_t fx = vx + 5, fz = vz + 5;
        level_foundation(c, bwx, bwz, fx, fz, fx + 6, fz + 6, vy, BLOCK_DIRT, 3, max_y);
        for (int dx = 0; dx <= 6; dx++) {
            for (int dz = 0; dz <= 6; dz++) {
                bool border = (dx == 0 || dx == 6 || dz == 0 || dz == 6);
                if (border) {
                    set_wblk(c, bwx, bwz, fx + dx, vy, fz + dz, log, max_y);
                } else if (dx == 3) {
                    set_wblk(c, bwx, bwz, fx + dx, vy, fz + dz, BLOCK_WATER, max_y);
                } else {
                    set_wblk(c, bwx, bwz, fx + dx, vy, fz + dz, BLOCK_FARMLAND, max_y);
                    set_wblk(c, bwx, bwz, fx + dx, vy + 1, fz + dz, BLOCK_WHEAT, max_y);
                    int lx = (fx + dx) - bwx, lz = (fz + dz) - bwz;
                    if ((uint32_t)lx < CHUNK_W && (uint32_t)lz < CHUNK_D) {
                        c->meta[chunk_idx(lx, vy + 1, lz)] = (uint8_t)(5 + ((dx + dz) & 2));
                    }
                }
            }
        }
    }
}

static void build_desert_pyramid(Chunk *c, int32_t bwx, int32_t bwz,
                                 int32_t sx, int sy, int32_t sz, uint8_t *max_y) {
    if (sx + 6 < bwx || sx - 6 > bwx + 15 || sz + 6 < bwz || sz - 6 > bwz + 15) return;
    level_foundation(c, bwx, bwz, sx - 5, sz - 5, sx + 5, sz + 5, sy, BLOCK_SANDSTONE, 7, max_y);
    for (int layer = 0; layer <= 5; layer++) {
        int r = 5 - layer;
        for (int dx = -r; dx <= r; dx++) {
            for (int dz = -r; dz <= r; dz++) {
                bool shell = (layer == 0 || layer == 5 || dx == -r || dx == r || dz == -r || dz == r);
                if (shell) {
                    BlockId b = BLOCK_SANDSTONE;
                    if (layer == 0 && ((abs(dx) == 2 && abs(dz) == 2) || (dx == 0 && dz == 0))) b = BLOCK_WOOL_BLUE;
                    else if (layer == 0 && (abs(dx) + abs(dz) == 2)) b = BLOCK_WOOL_YELLOW;
                    set_wblk(c, bwx, bwz, sx + dx, sy + layer, sz + dz, b, max_y);
                }
            }
        }
    }
    set_wblk(c, bwx, bwz, sx, sy + 1, sz + 4, BLOCK_AIR, max_y);
    set_wblk(c, bwx, bwz, sx, sy + 2, sz + 4, BLOCK_AIR, max_y);
    set_wblk(c, bwx, bwz, sx, sy + 1, sz, BLOCK_CHEST, max_y);
    set_wblk(c, bwx, bwz, sx - 2, sy + 2, sz - 2, BLOCK_TORCH, max_y);
    set_wblk(c, bwx, bwz, sx + 2, sy + 2, sz - 2, BLOCK_TORCH, max_y);
}

static void build_watchtower(Chunk *c, int32_t bwx, int32_t bwz,
                             int32_t sx, int sy, int32_t sz, uint8_t *max_y) {
    if (sx + 3 < bwx || sx - 3 > bwx + 15 || sz + 3 < bwz || sz - 3 > bwz + 15) return;
    level_foundation(c, bwx, bwz, sx - 2, sz - 2, sx + 2, sz + 2, sy, BLOCK_COBBLESTONE, 12, max_y);
    for (int dy = 1; dy <= 8; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            for (int dz = -2; dz <= 2; dz++) {
                bool edge = (dx == -2 || dx == 2 || dz == -2 || dz == 2);
                bool corner = (dx == -2 || dx == 2) && (dz == -2 || dz == 2);
                if (dy == 8) {
                    set_wblk(c, bwx, bwz, sx + dx, sy + dy, sz + dz, BLOCK_OAK_PLANKS, max_y);
                } else if (edge) {
                    BlockId b = corner ? BLOCK_OAK_LOG : (dy <= 4 ? BLOCK_COBBLESTONE : BLOCK_OAK_PLANKS);
                    set_wblk(c, bwx, bwz, sx + dx, sy + dy, sz + dz, b, max_y);
                }
            }
        }
        set_wblk(c, bwx, bwz, sx, sy + dy, sz - 1, BLOCK_LADDER, max_y);
    }
    level_foundation(c, bwx, bwz, sx - 1, sz + 3, sx + 1, sz + 3, sy, BLOCK_COBBLESTONE, 3, max_y);
    place_door(c, bwx, bwz, sx, sy, sz + 2, 2, max_y);
    for (int dx = -2; dx <= 2; dx++) {
        for (int dz = -2; dz <= 2; dz++) {
            if ((dx == -2 || dx == 2 || dz == -2 || dz == 2) && (((dx + dz) & 1) == 0)) {
                set_wblk(c, bwx, bwz, sx + dx, sy + 9, sz + dz, BLOCK_COBBLESTONE, max_y);
            }
        }
    }
    set_wblk(c, bwx, bwz, sx - 2, sy + 10, sz - 2, BLOCK_TORCH, max_y);
    set_wblk(c, bwx, bwz, sx + 2, sy + 10, sz + 2, BLOCK_TORCH, max_y);
    set_wblk(c, bwx, bwz, sx + 1, sy + 9, sz + 1, BLOCK_CHEST, max_y);
}

static void build_ruined_portal(Chunk *c, int32_t bwx, int32_t bwz,
                                int32_t sx, int sy, int32_t sz, uint8_t *max_y) {
    if (sx + 4 < bwx || sx - 4 > bwx + 15 || sz + 4 < bwz || sz - 4 > bwz + 15) return;
    level_foundation(c, bwx, bwz, sx - 3, sz - 3, sx + 3, sz + 3, sy, BLOCK_MOSSY_COBBLE, 6, max_y);
    for (int dx = -1; dx <= 2; dx++) {
        set_wblk(c, bwx, bwz, sx + dx, sy + 1, sz, BLOCK_OBSIDIAN, max_y);
        if (dx < 2) set_wblk(c, bwx, bwz, sx + dx, sy + 5, sz, BLOCK_OBSIDIAN, max_y);
    }
    for (int dy = 2; dy <= 4; dy++) {
        set_wblk(c, bwx, bwz, sx - 1, sy + dy, sz, BLOCK_OBSIDIAN, max_y);
        if (dy <= 3) set_wblk(c, bwx, bwz, sx + 2, sy + dy, sz, BLOCK_OBSIDIAN, max_y);
    }
    set_wblk(c, bwx, bwz, sx, sy, sz + 1, BLOCK_LAVA, max_y);
    set_wblk(c, bwx, bwz, sx - 2, sy + 1, sz - 1, BLOCK_GLOWSTONE, max_y);
    set_wblk(c, bwx, bwz, sx + 2, sy + 1, sz + 2, BLOCK_CHEST, max_y);
}

static void place_region_structures(World *w, Chunk *c, int32_t bwx, int32_t bwz,
                                    const int surf_y[CHUNK_W][CHUNK_D], uint8_t *max_y) {
    const int REG = 80; /* 5x5 chunks */
    int32_t rx0 = cz_div_floor(bwx - 16, REG);
    int32_t rx1 = cz_div_floor(bwx + 31, REG);
    int32_t rz0 = cz_div_floor(bwz - 16, REG);
    int32_t rz1 = cz_div_floor(bwz + 31, REG);

    for (int32_t rz = rz0; rz <= rz1; rz++) {
        for (int32_t rx = rx0; rx <= rx1; rx++) {
            if (rx == 0 && rz == 0) {
                /* Guaranteed scenic village near spawn (~2.5 chunks from origin) */
                int32_t vx = 40, vz = 40;
                if (vx + 16 < bwx || vx - 16 > bwx + 15 || vz + 16 < bwz || vz - 16 > bwz + 15) continue;
                BiomeId vb = BIOME_PLAINS;
                int vy = sample_height(w->seed, vx, vz, &vb);
                if (vb == BIOME_OCEAN || vy < SEA_LEVEL + 2) {
                    vb = BIOME_PLAINS;
                    vy = SEA_LEVEL + 3;
                }
                build_village(c, bwx, bwz, surf_y, vx, vy, vz, vb, max_y);
                continue;
            }
            uint32_t rh = hash3(w->seed ^ 0x77112233u, rx, 0, rz);
            int32_t sx = rx * REG + 20 + (int32_t)(rh % 40u);
            int32_t sz = rz * REG + 20 + (int32_t)((rh >> 8) % 40u);
            uint32_t kind = rh & 3u;
            int reach = kind == 0 ? 16 : 6;
            if (kind > 1 || sx + reach < bwx || sx - reach > bwx + 15 ||
                sz + reach < bwz || sz - reach > bwz + 15) continue;
            BiomeId sb = BIOME_PLAINS;
            int sh = sample_height(w->seed, sx, sz, &sb);
            if (sb == BIOME_OCEAN || sh < SEA_LEVEL + 2 || sh > SEA_LEVEL + 24) continue;

            if (kind == 0u && (sb == BIOME_PLAINS || sb == BIOME_FOREST || sb == BIOME_DESERT || sb == BIOME_TAIGA)) {
                build_village(c, bwx, bwz, surf_y, sx, sh, sz, sb, max_y);
            } else if (kind == 1u) {
                if (sb == BIOME_DESERT) build_desert_pyramid(c, bwx, bwz, sx, sh, sz, max_y);
                else if (sb == BIOME_SWAMP || sb == BIOME_FOREST) build_ruined_portal(c, bwx, bwz, sx, sh, sz, max_y);
                else build_watchtower(c, bwx, bwz, sx, sh, sz, max_y);
            }
        }
    }
}

static bool is_safe_flat_spawn(uint32_t seed, int32_t x, int32_t z, int *out_h, BiomeId *out_b) {
    BiomeId b = BIOME_PLAINS;
    int h = sample_height(seed, x, z, &b);
    if (b == BIOME_OCEAN || h < SEA_LEVEL + 2 || h > SEA_LEVEL + 20) return false;

    for (int oz = -4; oz <= 4; oz += 4) {
        for (int ox = -4; ox <= 4; ox += 4) {
            if (fabsf(value_noise2d(seed ^ 0xCAFEBABEu, (float)(x + ox) * 0.012f, (float)(z + oz) * 0.012f)) < 0.045f) {
                return false;
            }
        }
    }

    int h_e = sample_height(seed, x + 3, z, NULL);
    int h_w = sample_height(seed, x - 3, z, NULL);
    int h_n = sample_height(seed, x, z - 3, NULL);
    int h_s = sample_height(seed, x, z + 3, NULL);
    if (abs(h_e - h) > 2 || abs(h_w - h) > 2 || abs(h_n - h) > 2 || abs(h_s - h) > 2) return false;

    *out_h = h;
    *out_b = b;
    return true;
}

static bool chunk_col_clear_at(World *w, Chunk *tmp, int32_t x, int32_t z, int h) {
    if (!w || !tmp || h < SEA_LEVEL + 1 || h + 3 >= CHUNK_H) return false;
    int32_t cx = cz_div_floor(x, CHUNK_W);
    int32_t cz = cz_div_floor(z, CHUNK_D);
    if (!tmp->generated || tmp->cx != cx || tmp->cz != cz) {
        tmp->cx = cx;
        tmp->cz = cz;
        worldgen_generate_chunk(w, tmp);
    }
    int lx = cz_mod_pos(x, CHUNK_W);
    int lz = cz_mod_pos(z, CHUNK_D);
    BlockId g = (BlockId)tmp->blocks[chunk_idx(lx, h, lz)];
    BlockId b1 = (BlockId)tmp->blocks[chunk_idx(lx, h + 1, lz)];
    BlockId b2 = (BlockId)tmp->blocks[chunk_idx(lx, h + 2, lz)];
    BlockId b3 = (BlockId)tmp->blocks[chunk_idx(lx, h + 3, lz)];
    bool nat = (g == BLOCK_GRASS || g == BLOCK_DIRT || g == BLOCK_SAND ||
                g == BLOCK_STONE || g == BLOCK_SNOW_BLOCK);
    return nat && b1 == BLOCK_AIR && b2 == BLOCK_AIR && b3 == BLOCK_AIR;
}

void worldgen_find_spawn(World *w, float *out_x, float *out_y, float *out_z) {
    if (w && (w->dimension == DIM_NETHER || w->dimension == DIM_END)) {
        if (out_x) *out_x = 8.5f;
        if (out_y) *out_y = 71.0f;
        if (out_z) *out_z = 8.5f;
        return;
    }
    uint32_t seed = w ? w->seed : 12345u;
    int32_t best_x = 8, best_z = 8;
    int best_h = 52;
    bool has_fallback = false;
    Chunk *tmp = w ? (Chunk *)calloc(1, sizeof(Chunk)) : NULL;

    for (int r = 0; r <= 256; r += 8) {
        for (int dx = -r; dx <= r; dx += 8) {
            for (int dz = -r; dz <= r; dz += 8) {
                if (r > 0 && abs(dx) < r && abs(dz) < r) continue;
                int h = 0;
                BiomeId b = BIOME_PLAINS;
                if (!is_safe_flat_spawn(seed, dx, dz, &h, &b)) continue;
                if (has_fallback && b != BIOME_PLAINS && b != BIOME_FOREST) continue;
                if (tmp && !chunk_col_clear_at(w, tmp, dx, dz, h)) continue;
                if (b == BIOME_PLAINS || b == BIOME_FOREST) {
                    best_x = dx; best_z = dz; best_h = h;
                    goto found;
                }
                if (!has_fallback) {
                    best_x = dx; best_z = dz; best_h = h;
                    has_fallback = true;
                }
            }
        }
    }
    if (!has_fallback) best_h = sample_height(seed, best_x, best_z, NULL);

found:
    free(tmp);
    if (out_x) *out_x = (float)best_x + 0.5f;
    if (out_y) *out_y = (float)(best_h + 2);
    if (out_z) *out_z = (float)best_z + 0.5f;
}
