#define _POSIX_C_SOURCE 200809L
#include "core/types.h"
#include "core/blocks.h"
#include "core/world_api.h"
#include "core/gameplay_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Minimal link stubs for raycast.c's gameplay_update_interaction */
void particles_spawn_block_break(void *p, float x, float y, float z, BlockId id, int n) { (void)p;(void)x;(void)y;(void)z;(void)id;(void)n; }
void particles_spawn_burst(void *p, float x, float y, float z, uint8_t r, uint8_t g, uint8_t b, int n) { (void)p;(void)x;(void)y;(void)z;(void)r;(void)g;(void)b;(void)n; }
void audio_play(int id) { (void)id; }
void inventory_damage_held_tool(Inventory *inv) { (void)inv; }
void dropped_items_spawn(struct GameState *gs, float x, float y, float z, ItemStack s) { (void)gs;(void)x;(void)y;(void)z;(void)s; }
ItemStack *inventory_get_held(Inventory *inv) { (void)inv; return NULL; }
int inventory_count_item(const Inventory *inv, ItemId id) { (void)inv;(void)id; return 0; }
bool inventory_remove_item(Inventory *inv, ItemId id, uint8_t c) { (void)inv;(void)id;(void)c; return false; }
void combat_fire_arrow(struct GameState *gs, float x, float y, float z, float vx, float vy, float vz, bool p) { (void)gs;(void)x;(void)y;(void)z;(void)vx;(void)vy;(void)vz;(void)p; }
bool dynamics_try_interact_block(struct GameState *gs, int32_t x, int32_t y, int32_t z) { (void)gs;(void)x;(void)y;(void)z; return false; }
void combat_player_melee_attack(struct GameState *gs) { (void)gs; }

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

int main(void) {
    blocks_init();

    const char *bench_dir = "/tmp/cz_bench_save";
    World *w = world_create(0x1337BEEFu, bench_dir);
    if (!w) {
        fprintf(stderr, "Failed to create world\n");
        return 1;
    }

    /* 1. Benchmark Chunk Generation */
    const int N_CHUNKS = 256;
    Chunk *chunks = (Chunk *)calloc((size_t)N_CHUNKS, sizeof(Chunk));
    if (!chunks) return 1;

    double t0 = now_ms();
    for (int i = 0; i < N_CHUNKS; i++) {
        chunks[i].cx = (i % 16) - 8;
        chunks[i].cz = (i / 16) - 8;
        worldgen_generate_chunk(w, &chunks[i]);
    }
    double t1 = now_ms();
    double gen_ms = t1 - t0;
    printf("BENCH worldgen:  %d chunks in %.2f ms (%.3f ms/chunk, %.1f chunks/sec)\n",
           N_CHUNKS, gen_ms, gen_ms / N_CHUNKS, (N_CHUNKS * 1000.0) / gen_ms);

    /* 2. Benchmark Lighting Computation */
    t0 = now_ms();
    for (int i = 0; i < N_CHUNKS; i++) {
        lighting_compute_chunk(w, &chunks[i]);
    }
    t1 = now_ms();
    double light_ms = t1 - t0;
    printf("BENCH lighting:  %d chunks in %.2f ms (%.3f ms/chunk, %.1f chunks/sec)\n",
           N_CHUNKS, light_ms, light_ms / N_CHUNKS, (N_CHUNKS * 1000.0) / light_ms);

    /* 3. Benchmark Raycast DDA */
    world_update_streaming(w, 8.0f, 8.0f, 4);
    const int N_RAYS = 100000;
    volatile int hits = 0;
    t0 = now_ms();
    for (int i = 0; i < N_RAYS; i++) {
        float ang = (float)(i & 1023) * (6.2831853f / 1024.0f);
        Vec3 orig = {8.5f, 68.0f, 8.5f};
        Vec3 dir = {cosf(ang) * 0.9f, -0.35f, sinf(ang) * 0.9f};
        RaycastHit h = raycast_world(w, orig, dir, 32.0f);
        if (h.hit) hits++;
    }
    t1 = now_ms();
    double ray_ms = t1 - t0;
    printf("BENCH raycast:   %d rays in %.2f ms (%.1f Mrays/sec, hits=%d)\n",
           N_RAYS, ray_ms, (N_RAYS / 1e6) / (ray_ms / 1000.0), hits);

    /* 4. Benchmark World Save & Load */
    for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
        if (w->chunks[i]) w->chunks[i]->modified = true;
    }
    uint8_t dummy_player[128] = {0};
    t0 = now_ms();
    world_save_all(w, dummy_player, sizeof(dummy_player));
    t1 = now_ms();
    double save_ms = t1 - t0;

    int loaded = 0;
    t0 = now_ms();
    for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
        if (w->chunks[i] && world_load_chunk_disk(w, w->chunks[i])) loaded++;
    }
    t1 = now_ms();
    double load_ms = t1 - t0;
    printf("BENCH save/load: save=%.2f ms, load(%d chunks)=%.2f ms\n", save_ms, loaded, load_ms);

    free(chunks);
    world_destroy(w);
    return 0;
}
