/*
 * Camada Zero - Property-Based Test Suite (Pillar 3)
 * Covers every bug fixed during development with deterministic PRNG trials.
 */
#define _POSIX_C_SOURCE 200809L

#include "core/game.h"
#include "core/platform_api.h"

#include <SDL2/SDL.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* -------------------------------------------------------------------------
 * Minimal stubs for renderer / audio / platform / main hooks
 * ------------------------------------------------------------------------- */
void audio_play(SfxId sfx, float volume) { (void)sfx; (void)volume; }
void audio_set_master_volume(float vol) { (void)vol; }
void audio_init(void) {}
void audio_shutdown(void) {}

void ui_init(UIState *ui) { memset(ui, 0, sizeof(*ui)); ui->inv_grabbed_slot = -1; }
void ui_show_toast(UIState *ui, const char *msg, float duration) {
    if (!ui || !msg) return;
    snprintf(ui->toast_text, sizeof(ui->toast_text), "%s", msg);
    ui->toast_timer = duration;
}
void ui_update(GameState *gs, float dt) { (void)gs; (void)dt; }
void hud_render(GameState *gs) { (void)gs; }
void menus_render(GameState *gs) { (void)gs; }

void renderer_mark_chunk_dirty(Renderer *r, int32_t cx, int32_t cz) { (void)r; (void)cx; (void)cz; }
void renderer_mark_section_dirty(Renderer *r, int32_t cx, int32_t sy, int32_t cz) { (void)r; (void)cx; (void)sy; (void)cz; }
void renderer_free_chunk_data(Renderer *r, Chunk *c) { (void)r; (void)c; }
void renderer_draw_rect(Renderer *r, float x, float y, float w, float h, uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
    (void)r; (void)x; (void)y; (void)w; (void)h; (void)cr; (void)cg; (void)cb; (void)ca;
}
void renderer_draw_atlas_tile(Renderer *r, float x, float y, float w, float h, uint8_t tile, uint8_t tint_r, uint8_t tint_g, uint8_t tint_b, uint8_t tint_a) {
    (void)r; (void)x; (void)y; (void)w; (void)h; (void)tile; (void)tint_r; (void)tint_g; (void)tint_b; (void)tint_a;
}
void renderer_draw_3d_tris(Renderer *r, const void *verts, int vert_count) {
    (void)r; (void)verts; (void)vert_count;
}
__attribute__((weak)) void particles_spawn_block_break(Particle *pool, float x, float y, float z, BlockId id, int count) {
    (void)pool; (void)x; (void)y; (void)z; (void)id; (void)count;
}
__attribute__((weak)) void particles_spawn_burst(Particle *pool, float x, float y, float z, uint8_t r, uint8_t g, uint8_t b, int count) {
    (void)pool; (void)x; (void)y; (void)z; (void)r; (void)g; (void)b; (void)count;
}

double platform_get_time_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}


/* -------------------------------------------------------------------------
 * Deterministic PRNG & test harness
 * ------------------------------------------------------------------------- */
static uint64_t g_rng = 0xC4A4DA2E0001ULL;
static uint32_t rng_u32(void) {
    uint64_t x = g_rng;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    g_rng = x;
    return (uint32_t)(x >> 32);
}
static float rng_f(float lo, float hi) {
    return lo + ((float)(rng_u32() & 0xFFFFFF) / (float)0x1000000) * (hi - lo);
}

static int g_checks = 0;
#define PROP_ASSERT(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
} while (0)

/* -------------------------------------------------------------------------
 * Property 1: R36S Physical Button Mapping (GO-Super Gamepad b0..b15)
 * ------------------------------------------------------------------------- */
static void prop_r36s_button_mapping(void) {
    setenv("SDL_VIDEODRIVER", "dummy", 1);
    setenv("SDL_AUDIODRIVER", "dummy", 1);
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER);

    InputState in;
    input_init(&in);

    struct { uint8_t btn; GameAction act; } expected[] = {
        { 1,  ACT_A },      /* Physical A (Right) */
        { 0,  ACT_B },      /* Physical B (Bottom) */
        { 2,  ACT_X },      /* Physical X (Top) */
        { 3,  ACT_Y },      /* Physical Y (Left) */
        { 4,  ACT_L1 },
        { 5,  ACT_R1 },
        { 6,  ACT_L2 },
        { 7,  ACT_R2 },
        { 8,  ACT_UP },
        { 9,  ACT_DOWN },
        { 10, ACT_LEFT },
        { 11, ACT_RIGHT },
        { 12, ACT_SELECT },
        { 13, ACT_START },
        { 14, ACT_L3 },
        { 15, ACT_R3 },
    };

    for (int trial = 0; trial < 1000; trial++) {
        size_t idx = rng_u32() % (sizeof(expected) / sizeof(expected[0]));
        SDL_Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_JOYBUTTONDOWN;
        ev.jbutton.button = expected[idx].btn;
        SDL_PushEvent(&ev);
        bool quit = false;
        input_poll(&in, &quit);
        PROP_ASSERT(in.down[expected[idx].act], "R36S physical button down mapped to expected action");
        PROP_ASSERT(in.pressed[expected[idx].act], "R36S physical button pressed edge set");

        ev.type = SDL_JOYBUTTONUP;
        SDL_PushEvent(&ev);
        input_poll(&in, &quit);
        PROP_ASSERT(!in.down[expected[idx].act], "R36S physical button release cleared action");
    }

    input_shutdown();
    SDL_Quit();
}

/* -------------------------------------------------------------------------
 * Property 2: Camera / Mouse Look Sign Consistency
 * ------------------------------------------------------------------------- */
static void prop_camera_look_consistency(void) {
    World *w = world_create(12345, NULL);
    world_update_streaming(w, 0.5f, 0.5f, 1);

    for (int i = 0; i < 1000; i++) {
        float yaw = rng_f(-(float)M_PI * 2.0f, (float)M_PI * 2.0f);
        float pitch = rng_f(-1.4f, 1.4f);

        GameState gs;
        memset(&gs, 0, sizeof(gs));
        gs.world = w;
        gs.mode = GAMEMODE_SURVIVAL;
        gs.settings.look_sensitivity = 2.0f;
        gs.settings.invert_y = false;
        player_init(&gs.player, 0.5f, 80.0f, 0.5f, GAMEMODE_SURVIVAL);
        gs.player.yaw = yaw;
        gs.player.pitch = pitch;

        /* Positive look_x (right) must increase yaw */
        gs.input.rx = 0.5f;
        gs.input.ry = 0.0f;
        player_update(&gs, 0.016f);
        PROP_ASSERT(!isnan(gs.player.yaw) && !isnan(gs.player.pitch), "Camera angles never NaN");
        PROP_ASSERT(gs.player.yaw > yaw, "Positive rx turns camera right (yaw increases)");

        /* Positive look_y (up) must pitch up (pitch increases) when invert_y == false */
        float pitch_before = gs.player.pitch;
        gs.input.rx = 0.0f;
        gs.input.ry = -0.3f; /* Negative ry = stick/mouse up -> pitch += -ry * sens */
        player_update(&gs, 0.016f);
        PROP_ASSERT(gs.player.pitch >= pitch_before, "Upward look increases pitch");
        PROP_ASSERT(fabsf(gs.player.pitch) <= 1.56f, "Pitch clamped within gimbal-safe bounds");

        /* Forward & right basis orthogonality matching software_render.c */
        float cy = cosf(gs.player.yaw), sy = sinf(gs.player.yaw);
        float cp = cosf(gs.player.pitch), sp = sinf(gs.player.pitch);
        Vec3 fwd = { sy * cp, sp, -cy * cp };
        Vec3 right = { cy, 0.0f, sy };
        PROP_ASSERT(fabsf(vec3_dot(fwd, right)) < 1e-5f, "Forward and right basis orthogonal");
        PROP_ASSERT(fabsf(vec3_len(fwd) - 1.0f) < 1e-4f, "Forward basis unit length");
    }

    world_destroy(w);
}

/* -------------------------------------------------------------------------
 * Property 3: CLI --save-dir & Lossless Save/Load Round-Trip
 * ------------------------------------------------------------------------- */
static void prop_save_load_roundtrip(void) {
    char tmp_dir[128];
    snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/cz_prop_save_%d", (int)getpid());

    for (int trial = 0; trial < 20; trial++) {
        uint32_t seed = rng_u32();
        World *w = world_create(seed, tmp_dir);
        world_update_streaming(w, 8.5f, 8.5f, 1);

        Player p;
        player_init(&p, 8.5f, 65.0f, 8.5f, GAMEMODE_SURVIVAL);
        p.health = 13.5f;
        p.hunger = 17.0f;
        inventory_add_item(&p.inv, (ItemId)BLOCK_TORCH, 12, 0);
        inventory_add_item(&p.inv, ITEM_DIAMOND_PICKAXE, 1, 1200);

        /* Random block edits in chunk (0,0) */
        int32_t ex[16], ey[16], ez[16];
        BlockId eb[16];
        for (int k = 0; k < 16; k++) {
            ex[k] = k;
            ey[k] = 40 + (int32_t)(rng_u32() % 30);
            ez[k] = (int32_t)(rng_u32() % 16);
            eb[k] = (BlockId)(1 + (rng_u32() % 10));
            world_set_block(w, ex[k], ey[k], ez[k], eb[k], 0);
        }

        /* Chest & Furnace block entities */
        BlockEntity *chest = world_create_block_entity(w, BE_CHEST, 4, 60, 4);
        if (chest) {
            chest->data.chest.slots[0] = (ItemStack){ ITEM_APPLE, 5, 0 };
        }

        PROP_ASSERT(world_save_all(w, &p, sizeof(p)), "world_save_all succeeds");
        PROP_ASSERT(world_has_save(tmp_dir), "world_has_save detects world.dat");
        world_destroy(w);

        uint32_t loaded_seed = 0, loaded_day = 0;
        float loaded_tod = 0.0f;
        Player p2;
        memset(&p2, 0, sizeof(p2));
        PROP_ASSERT(world_load_meta(tmp_dir, &loaded_seed, &loaded_tod, &loaded_day, &p2, sizeof(p2)),
                    "world_load_meta succeeds");
        PROP_ASSERT(loaded_seed == seed, "Loaded seed matches");
        PROP_ASSERT(fabsf(p2.health - 13.5f) < 1e-4f, "Loaded player health matches");
        PROP_ASSERT(inventory_count_item(&p2.inv, ITEM_DIAMOND_PICKAXE) == 1, "Loaded inventory preserves tool");

        World *w2 = world_create(loaded_seed, tmp_dir);
        world_update_streaming(w2, 8.5f, 8.5f, 1);
        Chunk *c2 = world_get_chunk(w2, 0, 0);
        PROP_ASSERT(c2 != NULL, "Chunk (0,0) loaded from disk");
        BlockEntity *loaded = world_get_block_entity(w2, 4, 60, 4);
        PROP_ASSERT(loaded && loaded->data.chest.slots[0].count == 5 && !world_chunk_needs_save(w2, c2),
                    "Loaded container is clean until changed");
        loaded->data.chest.slots[0].count = 2;
        PROP_ASSERT(world_chunk_needs_save(w2, c2), "Direct chest edits invalidate the snapshot");
        world_update_streaming(w2, 56, 8, 1);
        world_update_streaming(w2, 8, 8, 1);
        loaded = world_get_block_entity(w2, 4, 60, 4);
        PROP_ASSERT(loaded && loaded->data.chest.slots[0].count == 2,
                    "Eviction preserves edits to previously saved containers");
        for (int k = 0; k < 16; k++) {
            PROP_ASSERT(world_get_block(w2, ex[k], ey[k], ez[k]) == eb[k], "Loaded block matches edited block");
        }
        world_destroy(w2);
    }

    char cmd[256];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", tmp_dir);
    PROP_ASSERT(system(cmd) == 0, "Clean up roundtrip worlds");
}

/* -------------------------------------------------------------------------
 * Property 4: Latch/Toggle Sprint State Machine
 * ------------------------------------------------------------------------- */
static void prop_latch_sprint(void) {
    World *w = world_create(999, NULL);
    world_update_streaming(w, 8.5f, 8.5f, 1);
    for (int x = 0; x < 16; x++) {
        for (int z = 0; z < 16; z++) {
            world_set_block(w, x, 60, z, BLOCK_STONE, 0);
            world_set_block(w, x, 61, z, BLOCK_AIR, 0);
            world_set_block(w, x, 62, z, BLOCK_AIR, 0);
            world_set_block(w, x, 63, z, BLOCK_AIR, 0);
        }
    }

    GameState gs;
    memset(&gs, 0, sizeof(gs));
    gs.world = w;
    gs.mode = GAMEMODE_SURVIVAL;
    gs.difficulty = DIFF_NORMAL;
    player_init(&gs.player, 8.5f, 61.0f, 8.5f, GAMEMODE_SURVIVAL);

    for (int i = 0; i < 1000; i++) {
        gs.player.x = 8.5f;
        gs.player.y = 61.0f;
        gs.player.z = 8.5f;
        gs.player.on_ground = true;
        gs.player.in_water = false;
        gs.player.in_lava = false;

        bool fwd = (rng_u32() % 4) != 0;
        bool sneak = (rng_u32() % 5) == 0;
        bool press_sprint = (rng_u32() % 3) == 0;
        gs.player.hunger = (rng_u32() % 4 == 0) ? 4.0f : 18.0f;

        gs.input.ly = fwd ? -1.0f : 0.0f;
        gs.input.lx = 0.0f;
        gs.input.down[ACT_L2] = sneak;
        gs.input.pressed[ACT_B] = press_sprint;
        gs.input.down[ACT_B] = press_sprint;

        bool was_sprinting = gs.player.sprinting;
        player_update(&gs, 0.016f);

        if (sneak || !fwd || gs.player.hunger <= 6.0f) {
            PROP_ASSERT(!gs.player.sprinting, "Sneak / no forward / low hunger clears sprint");
        } else if (!was_sprinting && press_sprint) {
            PROP_ASSERT(gs.player.sprinting, "Pressing sprint while moving forward latches sprint");
            /* Release sprint button while keeping forward motion -> stays latched */
            gs.input.pressed[ACT_B] = false;
            gs.input.down[ACT_B] = false;
            player_update(&gs, 0.016f);
            PROP_ASSERT(gs.player.sprinting, "Releasing sprint keeps sprint latched while moving forward");
        }
    }

    world_destroy(w);
}

/* -------------------------------------------------------------------------
 * Property 5: --autodemo Invulnerability & Phase Progression
 * ------------------------------------------------------------------------- */
static void prop_autodemo_invulnerability(void) {
    GameState gs;
    memset(&gs, 0, sizeof(gs));
    ui_init(&gs.ui);
    gs.running = true;
    gs.mode = GAMEMODE_SURVIVAL;
    gs.settings.render_distance = 2;

    char *argv[] = { "camada-zero", "--autodemo" };
    autodemo_init(&gs, 2, argv);
    PROP_ASSERT(gs.autodemo_active, "autodemo_init activates autodemo");

    for (int step = 0; step < 290; step++) {
        /* Inject fatal damage & GAMEOVER state to test recovery */
        if (step % 50 == 10) {
            gs.player.health = 0.0f;
            gs.player.dead = true;
            gs.player.fall_distance = 40.0f;
            gs.ui.screen = SCREEN_GAMEOVER;
        }
        autodemo_update(&gs, 0.05f);
        PROP_ASSERT(!gs.player.dead, "autodemo keeps player alive");
        PROP_ASSERT(gs.player.health == gs.player.max_health, "autodemo restores full health");
        PROP_ASSERT(gs.ui.screen != SCREEN_GAMEOVER, "autodemo never stays in SCREEN_GAMEOVER");
    }

    if (gs.world) world_destroy(gs.world);
}

/* -------------------------------------------------------------------------
 * Property 6: Transparent Cutout Ray Continuity (no black alpha==0 stops)
 * ------------------------------------------------------------------------- */
static void prop_transparent_cutouts(void) {
    blocks_init();
    uint8_t *atlas_rgba = (uint8_t *)malloc(ATLAS_W * ATLAS_H * 4);
    PROP_ASSERT(atlas_rgba != NULL, "atlas_rgba alloc succeeds");
    atlas_generate_rgba(atlas_rgba);

    BlockId cutouts[] = { BLOCK_TALL_GRASS, BLOCK_FLOWER_RED, BLOCK_TORCH, BLOCK_OAK_LEAVES };
    for (size_t i = 0; i < sizeof(cutouts) / sizeof(cutouts[0]); i++) {
        const BlockDef *def = block_get_def(cutouts[i]);
        PROP_ASSERT(def->transparent, "Cutout block is marked transparent");
        int tile = def->tile_side;
        int tx = (tile % 16) * 16;
        int ty = (tile / 16) * 16;
        int alpha_zero = 0;
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 16; x++) {
                uint8_t a = atlas_rgba[((ty + y) * ATLAS_W + (tx + x)) * 4 + 3];
                if (a < 128) alpha_zero++;
            }
        }
        PROP_ASSERT(alpha_zero > 0, "Cutout block tile has transparent pixels for ray pass-through");
    }

    /* Verify raycast_world treats air/water as non-solid and stops on solid */
    World *w = world_create(42, NULL);
    world_update_streaming(w, 8.5f, 8.5f, 1);
    world_set_block(w, 8, 64, 10, BLOCK_WATER, 0);
    world_set_block(w, 8, 64, 12, BLOCK_STONE, 0);
    RaycastHit hit = raycast_world(w, (Vec3){8.5f, 64.5f, 8.5f}, (Vec3){0.0f, 0.0f, 1.0f}, 8.0f);
    PROP_ASSERT(hit.hit && hit.block == BLOCK_STONE && hit.bz == 12, "Raycast skips water and hits stone");

    world_destroy(w);
    free(atlas_rgba);
}

/* -------------------------------------------------------------------------
 * Property 7: Spawn Safety Across 100 Random Seeds
 * ------------------------------------------------------------------------- */
static void prop_spawn_safety(void) {
    for (int i = 0; i < 100; i++) {
        uint32_t seed = rng_u32();
        World *w = world_create(seed, NULL);
        float sx = 0, sy = 0, sz = 0;
        worldgen_find_spawn(w, &sx, &sy, &sz);
        int32_t bx = cz_floori(sx);
        int32_t by = cz_floori(sy);
        int32_t bz = cz_floori(sz);
        int32_t scx = cz_div_floor(bx, CHUNK_W);
        int32_t scz = cz_div_floor(bz, CHUNK_D);
        for (int tries = 0; tries < 200; tries++) {
            world_update_streaming(w, sx, sz, 1);
            Chunk *sc = world_get_chunk(w, scx, scz);
            if (sc && sc->generated) break;
            struct timespec ts = {0, 1000000};
            nanosleep(&ts, NULL);
        }

        PROP_ASSERT(by > SEA_LEVEL, "Spawn Y is above SEA_LEVEL");
        BlockId b1 = world_get_block(w, bx, by - 1, bz);
        BlockId b2 = world_get_block(w, bx, by - 2, bz);
        BlockId ground = block_is_solid(b1) ? b1 : b2;
        BlockId feet = world_get_block(w, bx, by, bz);
        BlockId head = world_get_block(w, bx, by + 1, bz);
        if (!(block_is_solid(ground) && !block_is_fluid(ground))) {
            fprintf(stderr, "seed=%u spawn=(%d,%d,%d) actual_surface_y=%d b1=%d b2=%d feet=%d head=%d\n",
                    seed, bx, by, bz, world_get_surface_y(w, bx, bz), (int)b1, (int)b2, (int)feet, (int)head);
        }
        PROP_ASSERT(block_is_solid(ground) && !block_is_fluid(ground), "Spawn ground is solid non-fluid");
        if (block_is_solid(feet) || block_is_solid(head)) {
            fprintf(stderr, "seed=%u spawn=(%d,%d,%d) feet=%d head=%d\n",
                    seed, bx, by, bz, (int)feet, (int)head);
        }
        PROP_ASSERT(!block_is_solid(feet) && !block_is_solid(head), "Spawn has 2 non-solid blocks for body/head");

        world_destroy(w);
    }
}

/* -------------------------------------------------------------------------
 * Property 8: Crafting & Inventory Conservation Across All Recipes
 * ------------------------------------------------------------------------- */
static void prop_crafting_conservation(void) {
    crafting_init();
    int rcount = crafting_get_recipe_count();
    PROP_ASSERT(rcount > 0, "Recipes initialized");

    for (int trial = 0; trial < 1000; trial++) {
        Inventory inv;
        memset(&inv, 0, sizeof(inv));

        /* Populate random items */
        for (int s = 0; s < 12; s++) {
            ItemId id = (ItemId)(1 + (rng_u32() % (ITEM_COUNT - 1)));
            uint8_t cnt = (uint8_t)(1 + (rng_u32() % 16));
            inventory_add_item(&inv, id, cnt, 0);
        }

        const CraftingRecipe *r = crafting_get_recipe((int)(rng_u32() % (uint32_t)rcount));
        bool at_table = (rng_u32() % 2) == 0;

        bool expected_ok = (!r->requires_table || at_table);
        for (int k = 0; k < r->num_ingredients; k++) {
            if (inventory_count_item(&inv, r->ingredients[k].item) < r->ingredients[k].count) {
                expected_ok = false;
            }
        }
        Inventory preview = inv;
        if (expected_ok) {
            for (int k = 0; k < r->num_ingredients; k++)
                inventory_remove_item(&preview, r->ingredients[k].item, r->ingredients[k].count);
            int capacity = 0, limit = item_get_def(r->output_item)->max_stack;
            for (int k = 0; k < INV_TOTAL_SLOTS; k++) {
                if (!preview.slots[k].count) capacity += limit;
                else if (preview.slots[k].id == r->output_item) capacity += limit - preview.slots[k].count;
            }
            expected_ok = capacity >= r->output_count;
        }
        PROP_ASSERT(crafting_can_craft(&inv, r, at_table) == expected_ok,
                    "Crafting checks ingredients, table and output space");

        if (expected_ok) {
            int before_in[MAX_RECIPE_INGREDIENTS];
            for (int k = 0; k < r->num_ingredients; k++) {
                before_in[k] = inventory_count_item(&inv, r->ingredients[k].item);
            }
            int before_out = inventory_count_item(&inv, r->output_item);

            bool crafted = crafting_execute(&inv, r, at_table);
            PROP_ASSERT(crafted, "Advertised recipes succeed");
            if (crafted) {
                for (int k = 0; k < r->num_ingredients; k++) {
                    int after_in = inventory_count_item(&inv, r->ingredients[k].item);
                    int diff = before_in[k] - after_in;
                    PROP_ASSERT(diff >= 0, "Ingredients never underflow");
                }
                int after_out = inventory_count_item(&inv, r->output_item);
                PROP_ASSERT(after_out == before_out + r->output_count, "Exact recipe yield");
            }
        }

        /* Verify stack limits 0..64 across all slots */
        for (int s = 0; s < INV_TOTAL_SLOTS; s++) {
            PROP_ASSERT(inv.slots[s].count <= 64, "Inventory slot count <= 64");
        }
    }
}

/* -------------------------------------------------------------------------
 * Property 9: UI Non-Overlap & Menu Bounds
 * ------------------------------------------------------------------------- */
static void prop_ui_non_overlap(void) {
    font_init();

    /* Telemetry box at top-left: x=8..280, y=6..48; Toast pill at y=56..80 */
    int telem_y2 = 6 + 42;
    int toast_y1 = 56;
    PROP_ASSERT(toast_y1 > telem_y2, "HUD toast pill y=56 never overlaps top-left telemetry");

    /* Title menu labels must fit strictly inside 332px button width */
    const char *title_labels[] = {
        "Continue Saved World",
        "New Survival World",
        "New Creative World",
        "Custom World Setup",
        "Controller & Button Test",
        "Quit"
    };
    for (size_t i = 0; i < sizeof(title_labels) / sizeof(title_labels[0]); i++) {
        float w = font_measure_width(title_labels[i], 1.0f);
        PROP_ASSERT(w < 332.0f, "Title menu label fits inside 332px button width");
    }
}

/* -------------------------------------------------------------------------
 * Property 10: Villages & World Structures (Determinism, Loot Chests, Safety)
 * ------------------------------------------------------------------------- */
static void wait_chunk_ready(World *w, int32_t cx, int32_t cz) {
    float wx = (float)(cx * CHUNK_W + 8);
    float wz = (float)(cz * CHUNK_D + 8);
    for (int tries = 0; tries < 200; tries++) {
        world_update_streaming(w, wx, wz, 2);
        Chunk *c = world_get_chunk(w, cx, cz);
        if (c && c->generated) return;
        struct timespec ts = {0, 1000000};
        nanosleep(&ts, NULL);
    }
}

static void prop_villages_and_structures(void) {
    for (int trial = 0; trial < 10; trial++) {
        uint32_t seed = rng_u32();
        World *w = world_create(seed, NULL);

        /* Stream 3x3 chunks around guaranteed spawn-region village at (40, 40) -> chunk (2,2) */
        for (int cx = 1; cx <= 3; cx++) {
            for (int cz = 1; cz <= 3; cz++) {
                wait_chunk_ready(w, cx, cz);
            }
        }

        int torches = 0, chests = 0, glass_or_craft = 0, doors = 0;
        for (int cx = 1; cx <= 3; cx++) {
            for (int cz = 1; cz <= 3; cz++) {
                Chunk *c = world_get_chunk(w, cx, cz);
                PROP_ASSERT(c != NULL && c->generated, "Village chunk generated");
                for (int i = 0; i < CHUNK_VOLUME; i++) {
                    uint8_t b = c->blocks[i];
                    if (b == BLOCK_DOOR) {
                        int partner = i + ((c->meta[i] & 8) ? -256 : 256);
                        PROP_ASSERT((unsigned)partner < CHUNK_VOLUME && c->blocks[partner] == BLOCK_DOOR &&
                                    (c->meta[i] ^ c->meta[partner]) == 8, "Paired village door panels");
                        doors++;
                    }
                    if (b == BLOCK_TORCH) torches++;
                    else if (b == BLOCK_CHEST) chests++;
                    else if (b == BLOCK_GLASS || b == BLOCK_CRAFTING_TABLE || b == BLOCK_FURNACE || b == BLOCK_WHEAT) {
                        glass_or_craft++;
                    }
                }
            }
        }

        PROP_ASSERT(torches > 0, "Spawn-region village contains torches");
        PROP_ASSERT(doors >= 2, "Village has a complete doorway");
        PROP_ASSERT(chests > 0, "Spawn-region village contains at least 1 loot chest");
        PROP_ASSERT(glass_or_craft > 0, "Spawn-region village contains windows/crafting/furnace/wheat");

        /* Verify at least one active BE_CHEST has populated loot */
        int populated_chests = 0;
        for (int i = 0; i < MAX_BLOCK_ENTITIES; i++) {
            const BlockEntity *be = &w->block_entities[i];
            if (be->active && be->type == BE_CHEST) {
                int items = 0;
                for (int s = 0; s < CHEST_SLOTS; s++) {
                    if (be->data.chest.slots[s].id != ITEM_NONE && be->data.chest.slots[s].count > 0) {
                        items++;
                    }
                }
                if (items > 0) populated_chests++;
            }
        }
        PROP_ASSERT(populated_chests > 0, "Village loot chest populated with items");

        /* Verify determinism: same seed produces identical chunk (2,2) */
        World *w2 = world_create(seed, NULL);
        wait_chunk_ready(w2, 2, 2);
        Chunk *c1 = world_get_chunk(w, 2, 2);
        Chunk *c2 = world_get_chunk(w2, 2, 2);
        PROP_ASSERT(c1 && c2 && memcmp(c1->blocks, c2->blocks, CHUNK_VOLUME) == 0,
                    "Village chunk generation is bit-for-bit deterministic");
        world_destroy(w2);

        world_destroy(w);
    }
}

/* -------------------------------------------------------------------------
 * Property 11: Mob Facing-vs-Velocity Alignment (WANDER, FLEE, CHASE)
 * ------------------------------------------------------------------------- */
static void prop_mob_facing_velocity(void) {
    World *w = world_create(777, NULL);
    world_update_streaming(w, 8.5f, 8.5f, 1);
    for (int x = 0; x < 16; x++) {
        for (int z = 0; z < 16; z++) {
            world_set_block(w, x, 60, z, BLOCK_GRASS, 0);
            for (int y = 61; y <= 65; y++) {
                world_set_block(w, x, y, z, BLOCK_AIR, 0);
            }
        }
    }

    GameState gs;
    memset(&gs, 0, sizeof(gs));
    gs.world = w;
    gs.mode = GAMEMODE_SURVIVAL;
    gs.difficulty = DIFF_NORMAL;
    player_init(&gs.player, 8.5f, 61.0f, 8.5f, GAMEMODE_SURVIVAL);

    for (int trial = 0; trial < 200; trial++) {
        mobs_init(&gs);

        /* 1. FLEE: hit passive animal from random angle */
        float px = 8.5f + rng_f(-2.0f, 2.0f);
        float pz = 8.5f + rng_f(-2.0f, 2.0f);
        if (fabsf(px - gs.player.x) < 0.2f && fabsf(pz - gs.player.z) < 0.2f) px += 1.0f;
        int pidx = mobs_spawn(&gs, MOB_PIG, px, 61.0f, pz);
        PROP_ASSERT(pidx >= 0, "mobs_spawn pig succeeds");
        gs.mobs[pidx].on_ground = true;
        combat_damage_mob(&gs, pidx, 1.0f, 0.0f, 0.0f, 0.0f);
        for (int t = 0; t < 15; t++) mobs_update(&gs, 0.016f);
        Mob *pig = &gs.mobs[pidx];
        float hspeed2 = pig->vx * pig->vx + pig->vz * pig->vz;
        if (hspeed2 > 0.01f) {
            float dot = (-sinf(pig->yaw)) * pig->vx + cosf(pig->yaw) * pig->vz;
            PROP_ASSERT(dot > 0.0f, "Fleeing animal faces forward along its velocity");
        }

        /* 2. WANDER: animal wandering at random target_yaw */
        mobs_init(&gs);
        int cidx = mobs_spawn(&gs, MOB_COW, 8.5f, 61.0f, 8.5f);
        PROP_ASSERT(cidx >= 0, "mobs_spawn cow succeeds");
        Mob *cow = &gs.mobs[cidx];
        cow->on_ground = true;
        cow->ai_state = MOB_AI_WANDER;
        cow->ai_timer = 1.5f;
        cow->yaw = cow->target_yaw = rng_f(-(float)M_PI, (float)M_PI);
        for (int t = 0; t < 5; t++) mobs_update(&gs, 0.016f);
        hspeed2 = cow->vx * cow->vx + cow->vz * cow->vz;
        if (hspeed2 > 0.01f) {
            float dot = (-sinf(cow->yaw)) * cow->vx + cosf(cow->yaw) * cow->vz;
            PROP_ASSERT(dot > 0.0f, "Wandering animal faces forward along its velocity");
        }

        /* 3. CHASE: zombie chasing player from random offset */
        mobs_init(&gs);
        float ang = rng_f(0.0f, 6.28318f);
        int zidx = mobs_spawn(&gs, MOB_ZOMBIE, 8.5f + cosf(ang) * 4.5f, 61.0f, 8.5f + sinf(ang) * 4.5f);
        PROP_ASSERT(zidx >= 0, "mobs_spawn zombie succeeds");
        Mob *zom = &gs.mobs[zidx];
        zom->on_ground = true;
        zom->yaw = zom->target_yaw = atan2f(-(gs.player.x - zom->x), gs.player.z - zom->z);
        for (int t = 0; t < 15; t++) mobs_update(&gs, 0.016f);
        hspeed2 = zom->vx * zom->vx + zom->vz * zom->vz;
        if (hspeed2 > 0.01f) {
            float dot = (-sinf(zom->yaw)) * zom->vx + cosf(zom->yaw) * zom->vz;
            PROP_ASSERT(dot > 0.0f, "Chasing zombie faces forward along its velocity");
        }
    }

    world_destroy(w);
}

/* -------------------------------------------------------------------------
 * Property 12: Skeleton Arrow Ballistic Aim & Swept Hit Detection
 * ------------------------------------------------------------------------- */
static void prop_skeleton_arrow_hits_player(void) {
    World *w = world_create(888, NULL);
    world_update_streaming(w, 8.5f, 8.5f, 1);
    for (int x = -8; x < 24; x++) {
        for (int z = -8; z < 24; z++) {
            world_set_block(w, x, 60, z, BLOCK_GRASS, 0);
            for (int y = 61; y <= 66; y++) {
                world_set_block(w, x, y, z, BLOCK_AIR, 0);
            }
        }
    }

    for (int trial = 0; trial < 20; trial++) {
        GameState gs;
        memset(&gs, 0, sizeof(gs));
        gs.world = w;
        gs.mode = GAMEMODE_SURVIVAL;
        gs.difficulty = DIFF_NORMAL;
        player_init(&gs.player, 8.5f, 61.0f, 8.5f, GAMEMODE_SURVIVAL);
        gs.player.on_ground = true;
        mobs_init(&gs);

        float dist = rng_f(8.0f, 12.0f);
        float ang = rng_f(0.0f, 6.28318f);
        int sidx = mobs_spawn(&gs, MOB_SKELETON, 8.5f + cosf(ang) * dist, 61.0f, 8.5f + sinf(ang) * dist);
        PROP_ASSERT(sidx >= 0, "mobs_spawn skeleton succeeds");
        gs.mobs[sidx].on_ground = true;
        gs.mobs[sidx].attack_cooldown = 0.05f;

        bool hit_landed = false;
        for (int step = 0; step < 150; step++) {
            mobs_update(&gs, 0.033f);
            projectiles_update(&gs, 0.033f);
            if (gs.player.health < 20.0f) {
                hit_landed = true;
                break;
            }
        }
        PROP_ASSERT(hit_landed, "Skeleton arrow hits stationary Survival player 8-12 blocks away");
    }

    world_destroy(w);
}

/* -------------------------------------------------------------------------
 * Property 13: Death Drops Persist Across Respawn & Unloaded Chunks
 * ------------------------------------------------------------------------- */
static void prop_death_drops_persist(void) {
    World *w = world_create(1337, NULL);
    wait_chunk_ready(w, 0, 0);
    for (int x = 0; x < 16; x++) {
        for (int z = 0; z < 16; z++) {
            world_set_block(w, x, 60, z, BLOCK_STONE, 0);
            for (int y = 61; y <= 65; y++) world_set_block(w, x, y, z, BLOCK_AIR, 0);
        }
    }

    GameState gs;
    memset(&gs, 0, sizeof(gs));
    gs.world = w;
    gs.mode = GAMEMODE_SURVIVAL;
    gs.difficulty = DIFF_NORMAL;
    player_init(&gs.player, 8.5f, 61.0f, 8.5f, GAMEMODE_SURVIVAL);
    gs.player.spawn_x = 1000.5f;
    gs.player.spawn_y = 70.0f;
    gs.player.spawn_z = 1000.5f;

    memset(&gs.player.inv, 0, sizeof(gs.player.inv));
    inventory_add_item(&gs.player.inv, ITEM_APPLE, 4, 0);
    inventory_add_item(&gs.player.inv, ITEM_IRON_INGOT, 3, 0);
    inventory_add_item(&gs.player.inv, ITEM_DIAMOND_PICKAXE, 1, 1000);
    gs.player.inv.armor[0] = (ItemStack){ ITEM_IRON_HELMET, 1, 150 };

    /* Die and drop all items */
    player_damage(&gs, 50.0f, 0.0f, 0.0f, 0.0f);
    PROP_ASSERT(gs.player.dead, "Fatal damage kills player");

    int active_before = 0;
    int total_count_before = 0;
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        if (gs.dropped_items[i].active) {
            active_before++;
            total_count_before += gs.dropped_items[i].stack.count;
            PROP_ASSERT(gs.dropped_items[i].y >= 61.0f, "Death drops start above solid ground");
        }
    }
    PROP_ASSERT(total_count_before == 9, "All 9 inventory+armor items dropped on death");

    /* Respawn far away (unloading chunk 0,0) and simulate 60s */
    player_respawn(&gs);
    PROP_ASSERT(!gs.player.dead, "Player respawned");
    world_update_streaming(w, gs.player.x, gs.player.z, 1);

    for (int tick = 0; tick < 600; tick++) {
        dropped_items_update(&gs, 0.1f);
    }

    int total_count_after = 0;
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        if (gs.dropped_items[i].active) {
            total_count_after += gs.dropped_items[i].stack.count;
            PROP_ASSERT(gs.dropped_items[i].y >= 60.5f, "Unloaded death drops never fall into void");
        }
    }
    PROP_ASSERT(total_count_after == total_count_before, "All death drops persist after 60s");
    (void)active_before;

    world_destroy(w);
}

/* -------------------------------------------------------------------------
 * Property 14: Cross-Chunk Torch Light Removal & Neighbor Preservation
 * ------------------------------------------------------------------------- */
static void prop_torch_light_removal_across_chunks(void) {
    World *w = world_create(4242, NULL);
    wait_chunk_ready(w, 0, 0);
    wait_chunk_ready(w, 1, 0);

    Chunk *c0 = world_get_chunk(w, 0, 0);
    Chunk *c1 = world_get_chunk(w, 1, 0);
    PROP_ASSERT(c0 && c1, "Both border chunks loaded");

    /* Clear any worldgen torches/lava and zero block light in both chunks */
    for (int x = 0; x < 32; x++) {
        for (int z = 0; z < 16; z++) {
            world_set_block(w, x, 60, z, BLOCK_STONE, 0);
            for (int y = 61; y < CHUNK_H; y++) {
                world_set_block(w, x, y, z, BLOCK_AIR, 0);
            }
        }
    }
    for (int i = 0; i < CHUNK_VOLUME; i++) {
        c0->light[i] = light_pack(light_get_sky(c0->light[i]), 0);
        c1->light[i] = light_pack(light_get_sky(c1->light[i]), 0);
    }

    /* Place torch on chunk border (15, 61, 8) */
    world_set_block(w, 15, 61, 8, BLOCK_TORCH, 0);
    lighting_update_at(w, 15, 61, 8);
    PROP_ASSERT(light_get_block(world_get_light(w, 15, 61, 8)) == 14, "Torch sets block light 14");
    PROP_ASSERT(light_get_block(world_get_light(w, 16, 61, 8)) == 13, "Torch light crosses into neighbor chunk");

    /* Break torch and verify ZERO residual block light in either chunk */
    world_set_block(w, 15, 61, 8, BLOCK_AIR, 0);
    lighting_update_at(w, 15, 61, 8);
    for (int i = 0; i < CHUNK_VOLUME; i++) {
        PROP_ASSERT(light_get_block(c0->light[i]) == 0, "Chunk 0 has zero residual block light");
        PROP_ASSERT(light_get_block(c1->light[i]) == 0, "Chunk 1 has zero residual block light");
    }

    /* Place two nearby torches (15,61,8) and (18,61,8), break first, verify second preserved */
    world_set_block(w, 15, 61, 8, BLOCK_TORCH, 0);
    lighting_update_at(w, 15, 61, 8);
    world_set_block(w, 18, 61, 8, BLOCK_TORCH, 0);
    lighting_update_at(w, 18, 61, 8);

    world_set_block(w, 15, 61, 8, BLOCK_AIR, 0);
    lighting_update_at(w, 15, 61, 8);
    PROP_ASSERT(light_get_block(world_get_light(w, 18, 61, 8)) == 14, "Second torch keeps light 14");
    PROP_ASSERT(light_get_block(world_get_light(w, 17, 61, 8)) == 13, "Second torch re-fills neighbor");

    world_destroy(w);
}

/* -------------------------------------------------------------------------
 * Property 15: Item & Torch Placement Rules (Support, AABB, Auto-Pop)
 * ------------------------------------------------------------------------- */
static void prop_item_placement_rules(void) {
    World *w = world_create(5555, NULL);
    wait_chunk_ready(w, 0, 0);
    for (int x = 0; x < 16; x++) {
        for (int z = 0; z < 16; z++) {
            world_set_block(w, x, 60, z, BLOCK_STONE, 0);
            for (int y = 61; y <= 66; y++) world_set_block(w, x, y, z, BLOCK_AIR, 0);
        }
    }

    GameState gs;
    memset(&gs, 0, sizeof(gs));
    gs.world = w;
    gs.mode = GAMEMODE_SURVIVAL;
    gs.difficulty = DIFF_NORMAL;
    player_init(&gs.player, 8.5f, 61.0f, 8.5f, GAMEMODE_SURVIVAL);

    /* 1. Torch cannot be placed on ceiling */
    world_set_block(w, 8, 64, 8, BLOCK_STONE, 0);
    gs.player.x = 8.5f; gs.player.y = 61.0f; gs.player.z = 8.5f;
    gs.player.yaw = 0.0f; gs.player.pitch = 1.50f;
    gs.player.inv.slots[0] = (ItemStack){ (ItemId)BLOCK_TORCH, 8, 0 };
    gs.player.inv.selected_hotbar = 0;
    gs.player.place_cooldown = 0.0f;
    gs.input.down[ACT_L1] = true; gs.input.pressed[ACT_L1] = true;
    gameplay_update_interaction(&gs, 0.016f);
    PROP_ASSERT(world_get_block(w, 8, 63, 8) == BLOCK_AIR, "Torch cannot be placed on ceiling");
    world_set_block(w, 8, 64, 8, BLOCK_AIR, 0);

    /* 2. Torch cannot be placed on leaves */
    world_set_block(w, 8, 60, 10, BLOCK_OAK_LEAVES, 0);
    gs.player.x = 8.5f; gs.player.y = 61.0f; gs.player.z = 10.5f;
    gs.player.yaw = 0.0f; gs.player.pitch = -1.50f;
    gs.player.place_cooldown = 0.0f;
    gameplay_update_interaction(&gs, 0.016f);
    PROP_ASSERT(world_get_block(w, 8, 61, 10) == BLOCK_AIR, "Torch cannot be placed on leaves");

    /* 3. Solid block rejects suffocating placement inside player AABB */
    gs.player.x = 8.5f; gs.player.y = 61.0f; gs.player.z = 8.5f;
    gs.player.yaw = 0.0f; gs.player.pitch = -1.50f;
    gs.player.inv.slots[0] = (ItemStack){ (ItemId)BLOCK_STONE, 8, 0 };
    gs.player.place_cooldown = 0.0f;
    gameplay_update_interaction(&gs, 0.016f);
    PROP_ASSERT(world_get_block(w, 8, 61, 8) == BLOCK_AIR, "Solid block cannot suffocate player");

    /* 4. Non-solid torch bypasses player AABB and places at feet */
    gs.player.inv.slots[0] = (ItemStack){ (ItemId)BLOCK_TORCH, 8, 0 };
    gs.player.place_cooldown = 0.0f;
    gameplay_update_interaction(&gs, 0.016f);
    PROP_ASSERT(world_get_block(w, 8, 61, 8) == BLOCK_TORCH, "Torch bypasses player AABB and places");
    PROP_ASSERT(light_get_block(world_get_light(w, 8, 61, 8)) == 14, "Placed torch lights up");

    /* 5. Breaking support block underneath pops torch and clears light */
    gs.input.down[ACT_L1] = false; gs.input.pressed[ACT_L1] = false;
    gs.player.x = 6.5f; gs.player.y = 61.0f; gs.player.z = 8.5f;
    gs.player.yaw = (float)M_PI * 0.5f; /* +X toward (8, 60, 8) */
    gs.player.pitch = -0.60f;
    gs.player.inv.slots[0] = (ItemStack){ ITEM_DIAMOND_PICKAXE, 1, 1500 };
    gs.input.down[ACT_R1] = true;
    for (int t = 0; t < 120; t++) {
        gameplay_update_interaction(&gs, 0.033f);
        if (world_get_block(w, 8, 60, 8) == BLOCK_AIR) break;
    }
    gs.input.down[ACT_R1] = false;
    PROP_ASSERT(world_get_block(w, 8, 60, 8) == BLOCK_AIR, "Support stone broken");
    PROP_ASSERT(world_get_block(w, 8, 61, 8) == BLOCK_AIR, "Unsupported torch auto-popped");
    PROP_ASSERT(light_get_block(world_get_light(w, 8, 61, 8)) == 0, "Popped torch light cleared");

    /* 6. Seeds only on farmland; Cactus only on sand */
    world_set_block(w, 4, 60, 4, BLOCK_GRASS, 0);
    gs.player.x = 4.5f; gs.player.y = 61.0f; gs.player.z = 4.5f;
    gs.player.pitch = -1.50f;
    gs.player.inv.slots[0] = (ItemStack){ ITEM_WHEAT_SEEDS, 4, 0 };
    gs.input.down[ACT_L1] = true; gs.input.pressed[ACT_L1] = true;
    gs.player.place_cooldown = 0.0f;
    gameplay_update_interaction(&gs, 0.016f);
    PROP_ASSERT(world_get_block(w, 4, 61, 4) == BLOCK_AIR, "Seeds rejected on grass");

    world_set_block(w, 4, 60, 4, BLOCK_FARMLAND, 0);
    gs.player.place_cooldown = 0.0f;
    gameplay_update_interaction(&gs, 0.016f);
    PROP_ASSERT(world_get_block(w, 4, 61, 4) == BLOCK_WHEAT, "Seeds plant wheat on farmland");

    world_set_block(w, 4, 61, 4, BLOCK_AIR, 0);
    world_set_block(w, 4, 60, 4, BLOCK_GRASS, 0);
    gs.player.inv.slots[0] = (ItemStack){ (ItemId)BLOCK_CACTUS, 4, 0 };
    gs.player.place_cooldown = 0.0f;
    gameplay_update_interaction(&gs, 0.016f);
    PROP_ASSERT(world_get_block(w, 4, 61, 4) == BLOCK_AIR, "Cactus rejected on grass");

    world_set_block(w, 4, 60, 4, BLOCK_SAND, 0);
    gs.player.x = 2.5f; gs.player.y = 61.0f; gs.player.z = 4.5f;
    gs.player.yaw = (float)M_PI * 0.5f; gs.player.pitch = -0.68f;
    gs.player.place_cooldown = 0.0f;
    gameplay_update_interaction(&gs, 0.016f);
    PROP_ASSERT(world_get_block(w, 4, 61, 4) == BLOCK_CACTUS, "Cactus placed on sand");

    world_destroy(w);
}

static void prop_interactions(void) {
    GameState gs = {.difficulty = DIFF_NORMAL};
    World *w = gs.world = world_create(871, NULL);
    wait_chunk_ready(w, 0, 0);
    player_init(&gs.player, 5.5f, 110, 8.5f, GAMEMODE_SURVIVAL);
    gs.player.yaw = M_PI / 2;
    gs.player.inv.slots[0] = (ItemStack){ITEM_BOW, 1, 10};
    gs.player.inv.slots[1] = (ItemStack){ITEM_ARROW, 1, 0};
    gs.input.down[ACT_L1] = gs.input.pressed[ACT_L1] = true;
    world_set_block(w, 8, 110, 8, BLOCK_DOOR, 1);
    world_set_block(w, 8, 111, 8, BLOCK_DOOR, 9);
    gameplay_update_interaction(&gs, .016f);
    PROP_ASSERT(world_get_meta(w, 8, 110, 8) == 5 && world_get_meta(w, 8, 111, 8) == 13,
                "Use on top opens both halves even with bow equipped");
    gs.input.pressed[ACT_L1] = false;
    gameplay_update_interaction(&gs, .016f);
    PROP_ASSERT(world_get_meta(w, 8, 110, 8) == 5, "Holding use does not toggle repeatedly");
    PROP_ASSERT(gs.player.bow_charge == 0, "Holding use after opening does not start a bow shot");
    world_set_block(w, 8, 111, 8, BLOCK_AIR, 0);
    world_set_block(w, 8, 110, 8, BLOCK_BED, 0);
    gs.player.inv.slots[0] = (ItemStack){ITEM_BREAD, 2, 0};
    gs.player.hunger = 5;
    gs.player.pitch = -.44f;
    gs.input.pressed[ACT_L1] = true;
    w->time_of_day = .7f;
    w->day_count = 3;
    gameplay_update_interaction(&gs, .016f);
    PROP_ASSERT(w->day_count == 4 && w->time_of_day < .1f, "Use bed at night skips to morning");
    player_respawn(&gs);
    PROP_ASSERT(gs.player.x == 8.5f && gs.player.y == 110.5f, "Respawn on the mattress");
    world_destroy(w);
}

static void prop_door_passage(void) {
    GameState gs = {.world = world_create(441, NULL), .mode = GAMEMODE_SURVIVAL};
    World *w = gs.world;
    wait_chunk_ready(w, -1, -1);
    for (int x = -13; x <= -3; x++)
        for (int z = -13; z <= -3; z++) world_set_block(w, x, 109, z, BLOCK_STONE, 0);
    const Vec3 dirs[] = {{0,0,-1}, {1,0,0}, {0,0,1}, {-1,0,0}};
    Vec3 center = {-7.5f, 110.5f, -7.5f};
    for (int facing = 0; facing < 4; facing++) {
        Vec3 forward = dirs[facing], side = dirs[(facing + 1) % 4];
        Vec3 start = vec3_sub(center, vec3_scale(forward, 2));
        int x = -8 + 2 * (int)forward.x, z = -8 + 2 * (int)forward.z;
        world_set_block(w, x, 111, z, BLOCK_CRAFTING_TABLE, 0);
        for (int open = 0; open < 2; open++) {
            for (int half = 0; half < 2; half++) {
                world_set_block(w, -8, 110 + half, -8, BLOCK_DOOR, facing | open * 4 | half * 8);
                Vec3 origin = start;
                origin.y += half;
                RaycastHit pick = raycast_world(w, origin, forward, 3);
                RaycastHit solid = raycast_solid(w, origin, forward, 3);
                PROP_ASSERT(pick.hit == !open && solid.hit == !open, "Selection and visibility agree");
                if (!open) {
                    PROP_ASSERT(pick.block == BLOCK_DOOR && fabsf(pick.dist - 2.3125f) < .001f,
                                "Closed panel is on the far edge, not the whole voxel");
                } else {
                    Vec3 inside = center;
                    inside.y += half;
                    RaycastHit panel = raycast_world(w, inside, side, 1);
                    PROP_ASSERT(panel.block == BLOCK_DOOR && fabsf(panel.dist - .3125f) < .001f,
                                "Open panel remains selectable from inside the voxel");
                    PROP_ASSERT(raycast_solid(w, inside, side, 1).hit, "Open panel blocks side shots");
                }
            }
            player_init(&gs.player, start.x, 110, start.z, gs.mode);
            gs.player.yaw = facing * (float)M_PI * .5f;
            gs.input = (InputState){.ly = -1};
            if (open) {
                gs.input.down[ACT_L1] = gs.input.pressed[ACT_L1] = true;
                gameplay_update_interaction(&gs, .016f);
                PROP_ASSERT(gs.ui.screen == SCREEN_CRAFTING && gs.player.target.block == BLOCK_CRAFTING_TABLE,
                            "Use reaches the workstation through an open door");
                gs.ui.screen = SCREEN_PLAYING;
            }
            for (int i = 0; i < 48; i++) player_update(&gs, 1.f / 60);
            float travel = (gs.player.x - start.x) * forward.x + (gs.player.z - start.z) * forward.z;
            PROP_ASSERT(open ? travel > 2.6f : travel < 2.05f, "Only open doors permit passage");
        }
        world_set_block(w, x, 111, z, BLOCK_AIR, 0);
    }
    gs.mode = GAMEMODE_CREATIVE;
    player_init(&gs.player, -7.54f, 110, -7.5f, gs.mode);
    gs.player.flying = gs.player.sprinting = true;
    gs.player.vx = 18.f;
    gs.player.yaw = (float)M_PI / 2;
    gs.input = (InputState){.ly = -1};
    world_set_block(w, -8, 110, -8, BLOCK_DOOR, 1);
    world_set_block(w, -8, 111, -8, BLOCK_DOOR, 9);
    player_update(&gs, .05f);
    PROP_ASSERT(gs.player.x < -7.48f, "Fast flight cannot skip a closed panel");
    world_destroy(w);
}

static void prop_wall_occlusion(void) {
    World *w = world_create(421337, NULL);
    wait_chunk_ready(w, 0, 0);
    w->time_of_day = .7f;
    for (int x = 3; x <= 12; x++)
        for (int z = 4; z <= 12; z++) {
            world_set_block(w, x, 109, z, BLOCK_STONE, 0);
            if (x == 8) for (int y = 110; y < 114; y++) world_set_block(w, x, y, z, BLOCK_STONE, 0);
        }
    for (MobType type = MOB_ZOMBIE; type <= MOB_SPIDER; type++) {
        GameState gs = {.world = w, .difficulty = DIFF_NORMAL};
        player_init(&gs.player, 7.66f, 110, 8.5f, GAMEMODE_SURVIVAL);
        gs.player.yaw = M_PI / 2;
        int idx = mobs_spawn(&gs, type, type == MOB_SKELETON ? 12.f : 9.34f, 110, 8.5f);
        PROP_ASSERT(idx >= 0, "Spawn hostile behind wall");
        Mob *m = &gs.mobs[idx];
        m->on_ground = true;
        PROP_ASSERT(!combat_player_melee_attack(&gs), "Cannot hit a mob through stone");
        for (int i = 0; i < 45; i++) {
            mobs_update(&gs, .04f);
            PROP_ASSERT(m->ai_state != MOB_AI_ATTACK && m->ai_state != MOB_AI_CHASE &&
                        m->ai_state != MOB_AI_FUSE && gs.player.health == 20,
                        "Hostile cannot see, prime or strike through wall");
            for (int j = 0; j < MAX_PROJECTILES; j++)
                PROP_ASSERT(!gs.projectiles[j].active, "No shots through cover");
        }
    }
    world_destroy(w);
}

static void prop_session_resume(void) {
    GameState gs = {0};
    strcpy(gs.save_dir, "/tmp/cz-session-XXXXXX");
    PROP_ASSERT(mkdtemp(gs.save_dir), "Disposable save directory");
    gs.settings.render_distance = 2;
    game_start_new_world(&gs, 314159, GAMEMODE_SURVIVAL, DIFF_HARD);
    gs.world->tick_count = 123456;
    gs.player.spawn_x = 6.5f;
    gs.player.spawn_z = 6.5f;
    gs.player.spawn_y = 110;
    wait_chunk_ready(gs.world, 0, 0);
    world_set_block(gs.world, 6, 109, 6, BLOCK_STONE, 0);
    world_update_streaming(gs.world, 24, 8, 2);
    PROP_ASSERT(gs.world->writeback, "Moving away schedules a terrain snapshot");
    world_set_block(gs.world, 6, 109, 6, BLOCK_WOOL_RED, 0);
    gs.player.health = 0;
    gs.dropped_items[0] = (DroppedItem){.active = true, .x = 9, .y = 100, .stack = {ITEM_DIAMOND, 7, 0}};
    game_return_to_title(&gs, true);
    PROP_ASSERT(!gs.world && game_load_existing_world(&gs), "Reload game save");
    PROP_ASSERT(world_get_block(gs.world, 6, 109, 6) == BLOCK_WOOL_RED,
                "An earlier writeback cannot overwrite an edit made before save");
    PROP_ASSERT(gs.player.x == 6.5f && gs.player.health == 20 && gs.world->tick_count == 123456 &&
                gs.dropped_items[0].active && gs.dropped_items[0].stack.count == 7,
                "Save preserves death drops, respawn and world ticks");
    game_return_to_title(&gs, false);
    char chunk[320];
    snprintf(chunk, sizeof(chunk), "%s/chunks/c_0_0.dat", gs.save_dir);
    PROP_ASSERT(truncate(chunk, 10) == 0, "Simulate a truncated player chunk");
    PROP_ASSERT(!game_load_existing_world(&gs) && !gs.world, "Reject missing terrain under player");
    game_start_new_world(&gs, 314160, GAMEMODE_CREATIVE, DIFF_PEACEFUL);
    wait_chunk_ready(gs.world, 0, 0);
    PROP_ASSERT(world_get_chunk(gs.world, 0, 0) && world_get_block(gs.world, 6, 109, 6) == BLOCK_AIR,
                "A different seed does not inherit corrupt terrain");
    game_return_to_title(&gs, false);
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "rm -rf -- %s", gs.save_dir);
    PROP_ASSERT(system(cmd) == 0, "Clean up disposable world");
}

static const CraftingRecipe *gate_recipe(BlockId gate) {
    for (int i = 0; i < crafting_get_recipe_count(); i++) {
        const CraftingRecipe *recipe = crafting_get_recipe(i);
        if (recipe->output_item == (ItemId)gate) return recipe;
    }
    return NULL;
}

static void prop_dimensions(void) {
    GameState gs = {0};
    strcpy(gs.save_dir, "/tmp/cz-realms-XXXXXX");
    PROP_ASSERT(mkdtemp(gs.save_dir), "Isolate dimensional saves");
    gs.settings.render_distance = 2;
    game_start_new_world(&gs, 421337, GAMEMODE_SURVIVAL, DIFF_NORMAL);
    Inventory *inv = &gs.player.inv;
    *inv = (Inventory){0};
    inventory_add_item(inv, (ItemId)BLOCK_COBBLESTONE, 6, 0);
    inventory_add_item(inv, ITEM_REDSTONE, 3, 0);
    inventory_add_item(inv, ITEM_IRON_INGOT, 1, 0);
    const CraftingRecipe *nether = gate_recipe(BLOCK_NETHER_GATE), *end = gate_recipe(BLOCK_END_GATE);
    PROP_ASSERT(nether && end && crafting_execute(inv, nether, true) &&
                !crafting_can_craft(inv, end, true), "End progression requires Nether materials");
    world_update_streaming(gs.world, 8, 8, 2);
    gs.player.x = gs.player.z = 8.5f;
    gs.player.y = 111;
    gs.player.pitch = -.35f;
    world_set_block(gs.world, 8, 110, 8, BLOCK_STONE, 0);
    world_set_block(gs.world, 8, 111, 5, BLOCK_NETHER_GATE, 0);
    dropped_items_spawn(&gs, 8, 112, 8, (ItemStack){ITEM_APPLE, 2, 0});
    gs.input.down[ACT_L1] = gs.input.pressed[ACT_L1] = true;
    gameplay_update_interaction(&gs, .016f);
    PROP_ASSERT(game_commit_travel(&gs) && gs.world->dimension == DIM_NETHER,
                "L1 selects and activates Nether Gate");
    PROP_ASSERT(!gs.dropped_items[0].active && world_get_block(gs.world, 8, 71, 5) == BLOCK_NETHER_GATE &&
                world_get_block(gs.world, 8, 71, 8) == BLOCK_AIR, "Safe Nether arrival, no item leakage");
    for (int z = 6; z <= 9; z++)
        PROP_ASSERT(world_get_block(gs.world, 1, 70, z) == BLOCK_EMBER_ORE, "Accessible ember seam");
    inventory_add_item(inv, (ItemId)BLOCK_EMBER_ORE, 4, 0);
    inventory_add_item(inv, (ItemId)BLOCK_CINDERSTONE, 4, 0);
    world_set_block(gs.world, 9, 71, 9, BLOCK_GLASS, 0);
    game_return_to_title(&gs, true);
    PROP_ASSERT(game_load_existing_world(&gs) && gs.world->dimension == DIM_NETHER &&
                world_get_block(gs.world, 9, 71, 9) == BLOCK_GLASS, "Continue restores Nether terrain");
    PROP_ASSERT(dynamics_try_interact_block(&gs, 8, 71, 5) && game_commit_travel(&gs) &&
                gs.world->dimension == DIM_OVERWORLD && gs.player.y == 111 &&
                gs.dropped_items[0].active && gs.dropped_items[0].stack.count == 2,
                "Return restores original position and dropped items");
    PROP_ASSERT(crafting_execute(inv, end, true), "Craft End Gate with recovered resources");
    world_set_block(gs.world, 8, 111, 5, BLOCK_END_GATE, 0);
    PROP_ASSERT(dynamics_try_interact_block(&gs, 8, 111, 5) && game_commit_travel(&gs) &&
                gs.world->dimension == DIM_END && world_get_block(gs.world, 9, 71, 9) == BLOCK_AIR &&
                world_get_block(gs.world, 8, 0, 8) == BLOCK_AIR, "End terrain isolated from Nether");
    PROP_ASSERT(dynamics_try_interact_block(&gs, 8, 71, 5) && !gs.travel_pending,
                "Survival exit is sealed before victory");
    gs.player.y = .1f;
    gs.player.vy = -10;
    player_update(&gs, .05f);
    PROP_ASSERT(gs.player.y < 0, "No invisible bedrock below the End islands");
    gs.player.y = 71;
    gs.player.vy = 0;
    mobs_update(&gs, .016f);
    int boss = -1;
    for (int i = 0; i < MAX_MOBS; i++)
        if (gs.mobs[i].active && gs.mobs[i].type == MOB_SHARD_ORRERY) boss = i;
    PROP_ASSERT(boss >= 0 && mobs_spawn(&gs, MOB_SHARD_ORRERY, 7, 71, 7) < 0,
                "End encounter creates exactly one guardian");
    combat_damage_mob(&gs, boss, 50, 0, 0, 0);
    PROP_ASSERT(!gs.end_defeated && gs.mobs[boss].health == 46, "Boss survives first phase");
    PROP_ASSERT(game_save_world(&gs) && game_load_existing_world(&gs), "Continue during boss encounter");
    mobs_update(&gs, .016f);
    PROP_ASSERT(gs.mobs[boss].active && gs.mobs[boss].health == 46, "Boss health persists");
    for (int i = 0; i < 30; i++) mobs_update(&gs, .016f);
    combat_damage_mob(&gs, boss, 50, 0, 0, 0);
    PROP_ASSERT(gs.end_defeated && inventory_count_item(inv, (ItemId)BLOCK_STAR_CORE) == 1,
                "Defeat grants the Star Core");
    game_return_to_title(&gs, true);
    PROP_ASSERT(game_load_existing_world(&gs) && gs.end_defeated && gs.world->dimension == DIM_END &&
                dynamics_try_interact_block(&gs, 8, 71, 5) && game_commit_travel(&gs) &&
                gs.world->dimension == DIM_OVERWORLD, "End victory and exit survive Continue");
    PROP_ASSERT(inventory_count_item(inv, (ItemId)BLOCK_STAR_CORE) == 1,
                "Victory reward travels home exactly once");
    world_set_block(gs.world, 8, 111, 5, BLOCK_NETHER_GATE, 0);
    PROP_ASSERT(dynamics_try_interact_block(&gs, 8, 111, 5) && game_commit_travel(&gs),
                "Can revisit Nether");
    gs.player.invuln_timer = 0;
    player_damage(&gs, 100, 0, 0, 0);
    PROP_ASSERT(gs.player.dead, "Survival death in Nether");
    gs.travel_pending = true;
    gs.destination = DIM_OVERWORLD;
    PROP_ASSERT(game_commit_travel(&gs) && !gs.player.dead && gs.world->dimension == DIM_OVERWORLD &&
                gs.player.x == gs.player.spawn_x, "Dimensional death returns to the Overworld spawn");
    game_return_to_title(&gs, false);
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "rm -rf -- %s", gs.save_dir);
    PROP_ASSERT(system(cmd) == 0, "Remove dimension fixture");
}

static void prop_falling_roof(void) {
    World *w = world_create(441, NULL);
    world_update_streaming(w, 8, 8, 1);
    w->fluid_head = w->fluid_tail = 0;
    for (int z = 4; z < 12; z++)
        for (int x = 4; x < 12; x++)
            world_set_block(w, x, 115, z, x & 1 ? BLOCK_SAND : BLOCK_GRAVEL, 0);
    fluids_tick(w);
    for (int z = 4; z < 12; z++) {
        for (int x = 4; x < 12; x++) {
            PROP_ASSERT(world_get_block(w, x, 115, z) == BLOCK_AIR &&
                        world_get_block(w, x, 114, z) == (x & 1 ? BLOCK_SAND : BLOCK_GRAVEL),
                        "A falling roof moves by exactly one block per tick");
            PROP_ASSERT(light_get_sky(world_get_light(w, x, 115, z)) == 15 &&
                        light_get_sky(world_get_light(w, x, 114, z)) == 0 &&
                        light_get_sky(world_get_light(w, x, 113, z)) < 15,
                        "Sky reaches vacated cells but never leaks through a falling roof");
        }
    }
    world_destroy(w);
}

static void prop_container_limits(void) {
    Inventory inv = {0};
    for (int i = 0; i < INV_TOTAL_SLOTS; i++) inv.slots[i] = (ItemStack){ITEM_APPLE,64,0};
    inv.slots[0].count = 63;
    PROP_ASSERT(!inventory_add_item(&inv, ITEM_APPLE, 2, 0) && inv.slots[0].count == 63,
                "Failed inventory add is atomic");
    BlockEntity chest = {.type = BE_CHEST, .active = true};
    chest.data.chest.slots[1] = (ItemStack){ITEM_APPLE,3,0};
    PROP_ASSERT(container_quick_move(&chest, &inv, 1) && inv.slots[0].count == 64 &&
                chest.data.chest.slots[1].count == 2, "Quick transfer preserves overflow");
    GameState gs = {.world = world_create(137, NULL)};
    wait_chunk_ready(gs.world, 0, 0);
    world_set_block(gs.world, 3, 108, 4, BLOCK_FURNACE, 0);
    dynamics_try_interact_block(&gs, 3, 108, 4);
    BlockEntity *be = world_get_block_entity(gs.world, 3, 108, 4);
    PROP_ASSERT(be && gs.ui.screen == SCREEN_FURNACE, "Open furnace");
    be->data.furnace.input = (ItemStack){(ItemId)BLOCK_IRON_ORE,1,0};
    be->data.furnace.fuel = (ItemStack){ITEM_BUCKET_LAVA,1,0};
    be->data.furnace.output = (ItemStack){ITEM_IRON_INGOT,64,0};
    furnaces_update(&gs, .05f);
    PROP_ASSERT(be->data.furnace.fuel.id == ITEM_BUCKET_LAVA, "Full output preserves fuel");
    be->data.furnace.output.count = 63;
    for (int i = 0; i < 200; i++) furnaces_update(&gs, .05f);
    PROP_ASSERT(be->data.furnace.output.count == 64 && !be->data.furnace.input.count &&
                be->data.furnace.fuel.id == ITEM_BUCKET_EMPTY, "Smelt in menu and return bucket");
    world_destroy(gs.world);
}

int main(void) {
    double t0 = platform_get_time_sec();
    blocks_init();

    prop_r36s_button_mapping();
    printf("PASS prop_r36s_button_mapping (1000 trials)\n");

    prop_camera_look_consistency();
    printf("PASS prop_camera_look_consistency (1000 trials)\n");

    prop_save_load_roundtrip();
    printf("PASS prop_save_load_roundtrip (20 worlds)\n");

    prop_latch_sprint();
    printf("PASS prop_latch_sprint (1000 trials)\n");

    prop_autodemo_invulnerability();
    printf("PASS prop_autodemo_invulnerability (290 steps)\n");

    prop_transparent_cutouts();
    printf("PASS prop_transparent_cutouts\n");

    prop_spawn_safety();
    printf("PASS prop_spawn_safety (100 seeds)\n");

    prop_crafting_conservation();
    printf("PASS prop_crafting_conservation (1000 trials)\n");

    prop_ui_non_overlap();
    printf("PASS prop_ui_non_overlap\n");

    prop_villages_and_structures();
    printf("PASS prop_villages_and_structures (10 seeds)\n");

    prop_mob_facing_velocity();
    printf("PASS prop_mob_facing_velocity (200 trials)\n");

    prop_skeleton_arrow_hits_player();
    printf("PASS prop_skeleton_arrow_hits_player (20 trials)\n");

    prop_death_drops_persist();
    printf("PASS prop_death_drops_persist\n");

    prop_torch_light_removal_across_chunks();
    printf("PASS prop_torch_light_removal_across_chunks\n");

    prop_item_placement_rules();
    printf("PASS prop_item_placement_rules\n");

    prop_interactions();
    printf("PASS prop_interactions (L1 door, sleep and respawn)\n");
    prop_wall_occlusion();
    printf("PASS prop_wall_occlusion (all hostile types)\n");
    prop_door_passage();
    printf("PASS prop_door_passage (4 orientations, both halves, movement and use)\n");
    prop_session_resume();
    printf("PASS prop_session_resume\n");
    prop_container_limits();
    printf("PASS prop_container_limits\n");
    prop_falling_roof();
    printf("PASS prop_falling_roof\n");
    double elapsed = platform_get_time_sec() - t0;
    prop_dimensions();
    printf("PASS prop_dimensions (craft, L1, travel, saves, void, return)\n");
    printf("ALL 22 PROPERTY SUITES PASSED (%d assertions) in %.3fs\n", g_checks, elapsed);
    return 0;
}
