#define _POSIX_C_SOURCE 200809L
#include "core/game.h"
#include "core/ui_input_audio_api.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <stdlib.h>
#include <time.h>

static int g_demo_frames = 0;
static float g_demo_min_fps = 9999.0f;
static float g_demo_max_fps = 0.0f;
static float g_demo_time_accum = 0.0f;
static bool g_inv_opened = false;
static bool g_inv_closed = false;
static bool g_night_set = false;
static bool g_hotbar_switched = false;
static bool g_torch_placed = false;
static bool explore;
static bool storage;
static bool realms;
static int edited, verified, checkpoint;
static IVec3 markers[30];
static uint32_t installed, before_reload;
static int last_cx, last_cz;
static float start_x, start_z;

typedef struct {
    unsigned frames, over_33, bins[1001];
    double seconds;
    float worst_ms;
} FrameStats;

static FrameStats total, loading, crossing, window;

static double clock_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000. + ts.tv_nsec * 1e-6;
}

static bool storage_step(GameState *gs, double seconds) {
    /* One distinct edit per eastbound chunk. Validate in reverse order,
       including terrain evicted well before the checkpoint. */
    if (edited < 30 && seconds >= edited * 2 + .5) {
        IVec3 pos = {cz_floori(gs->player.x), 115, cz_floori(gs->player.z)};
        world_set_block(gs->world, pos.x, pos.y, pos.z, BLOCK_WOOL_RED, 0);
        if (world_get_block(gs->world, pos.x, pos.y, pos.z) != BLOCK_WOOL_RED) return false;
        markers[edited++] = pos;
    }
    if (checkpoint < 2 && seconds >= 30 * (checkpoint + 1)) {
        double start = clock_ms();
        if (!game_save_world(gs)) return false;
        double saved = clock_ms();
        checkpoint++;
        if (checkpoint == 2) {
            before_reload = gs->world->chunks_installed;
            if (!game_load_existing_world(gs)) return false;
        }
        fprintf(stderr, "STORAGE checkpoint=%d edits=%d save_ms=%.2f reload_ms=%.2f\n",
                checkpoint, edited, saved - start, clock_ms() - saved);
    }
    while (verified < edited && seconds >= 120. - ((edited - verified - 1) * 2 + .5)) {
        IVec3 pos = markers[edited - verified - 1];
        if (world_get_block(gs->world, pos.x, pos.y, pos.z) != BLOCK_WOOL_RED) return false;
        verified++;
    }
    return true;
}

static void record_frame(FrameStats *stats, float dt) {
    float ms = dt * 1000.f;
    stats->frames++;
    stats->seconds += dt;
    stats->bins[cz_clampi((int)ceilf(ms), 0, 1000)]++;
    if (dt > 1.f / 30.f) stats->over_33++;
    if (ms > stats->worst_ms) stats->worst_ms = ms;
}

static int percentile(const FrameStats *stats, unsigned pct) {
    unsigned cumulative = 0;
    for (int ms = 0; ms < 1000; ms++) {
        cumulative += stats->bins[ms];
        if (cumulative * 100 >= stats->frames * pct) return ms;
    }
    return 1000;
}

static void report(const char *name, const FrameStats *stats) {
    if (!stats->frames || !stats->seconds) return;
    fprintf(stderr, "EXPLORE %s frames=%u avg_fps=%.2f p50_ms=%d p95_ms=%d p99_ms=%d max_ms=%.2f over_33ms=%u\n",
            name, stats->frames, stats->frames / stats->seconds, percentile(stats, 50),
            percentile(stats, 95), percentile(stats, 99), stats->worst_ms, stats->over_33);
}

/* Record the previous presented frame, including its streaming work and swap.
   Use elapsed time for the route so faster devices cover the same terrain. */
static void explore_update(GameState *gs, float dt) {
    World *w = gs->world;
    if (g_demo_frames++ > 0) {
        record_frame(&total, dt);
        record_frame(&window, dt);
        if (before_reload + w->chunks_installed != installed) record_frame(&loading, dt);
        if (w->center_cx != last_cx || w->center_cz != last_cz) record_frame(&crossing, dt);
    }
    last_cx = w->center_cx;
    last_cz = w->center_cz;
    installed = before_reload + w->chunks_installed;
    if (storage) {
        if (!storage_step(gs, total.seconds)) {
            fprintf(stderr, "STORAGE_FAILED edited=%d verified=%d\n", edited, verified);
            gs->benchmark_failed = true;
            gs->running = false;
            return;
        }
    }
    if (total.seconds >= (gs->autodemo_phase + 1) * 30) {
        report("window", &window);
        window = (FrameStats){0};
        gs->autodemo_phase++;
    }
    if (total.seconds >= gs->autodemo_duration) {
        if (storage) {
            fprintf(stderr, "STORAGE edited=%d verified=%d\n", edited, verified);
            gs->benchmark_failed = edited != 30 || verified != edited;
        }
        report("all", &total);
        report("chunk_install", &loading);
        report("boundary", &crossing);
        fprintf(stderr, "EXPLORE_COMPLETE seconds=%.3f chunks=%u crossings=%u\n",
                total.seconds, installed, crossing.frames);
        gs->autodemo_active = gs->running = false;
        return;
    }
    float t = (float)total.seconds;
    bool returning = storage && t >= 60.f;
    if (returning) t = 120.f - t;
    gs->player.x = start_x + 8.f * t;
    gs->player.z = start_z + 16.f * sinf(t * .24f);
    gs->player.y = 82.f + 4.f * sinf(t * .35f);
    gs->player.yaw = (float)M_PI / 2 + .48f * cosf(t * .24f);
    if (returning) gs->player.yaw += (float)M_PI;
    gs->player.pitch = -.55f;
    gs->player.flying = true;
    gs->input = (InputState){0};
}

static bool file_exists(const char *path) {
    return access(path, F_OK) == 0;
}

/* Scripted smoke test using the player's melee targeting and cooldown.
   Keep the test player invulnerable to isolate travel and encounter logic. */
static bool realm_step(GameState *gs, float dt) {
    gs->input = (InputState){0};
    gs->player.invuln_timer = 2;
    int phase = gs->autodemo_phase;
    if (phase == 0 || phase == 3) {
        int x = cz_floori(gs->player.x), z = cz_floori(gs->player.z) - 2;
        int y = cz_floori(gs->player.y);
        world_set_block(gs->world, x, y, z, phase ? BLOCK_END_GATE : BLOCK_NETHER_GATE, 0);
        if (!dynamics_try_interact_block(gs, x, y, z) || !game_commit_travel(gs)) return false;
    } else {
        record_frame(&window, dt);
        gs->player.yaw = (float)window.seconds * .65f;
        if ((phase == 4 || phase == 5) && !gs->end_defeated) {
            for (int i = 0; i < MAX_MOBS; i++) {
                Mob *boss = &gs->mobs[i];
                if (!boss->active || boss->type != MOB_SHARD_ORRERY) continue;
                gs->player.yaw = atan2f(boss->x - gs->player.x, gs->player.z - boss->z);
                if (phase == 5 || boss->health > boss->max_health * .5f)
                    combat_player_melee_attack(gs);
            }
        }
        if (window.seconds < 8) return true;
        report(phase <= 2 ? "nether" : "end", &window);
        window = (FrameStats){0};
        if (phase == 1 || phase == 6) {
            Dimension expected = gs->world->dimension;
            if (!game_save_world(gs) || !game_load_existing_world(gs) ||
                gs->world->dimension != expected) return false;
        } else if (phase == 4 || phase == 5) {
            if (phase == 4 && (gs->guardian_health <= 0 || gs->guardian_health > 48)) return false;
            if (gs->end_defeated != (phase == 5)) return false;
            fprintf(stderr, "REALMS guardian_hp=%.1f\n", gs->guardian_health);
        } else {
            if (!dynamics_try_interact_block(gs, 8, 71, 5) || !game_commit_travel(gs) ||
                gs->world->dimension != DIM_OVERWORLD) return false;
            if (phase == 7) {
                if (!gs->end_defeated || inventory_count_item(&gs->player.inv, (ItemId)BLOCK_STAR_CORE) != 1)
                    return false;
                fprintf(stderr, "REALMS_COMPLETE nether=1 end=1 reloads=2 boss_defeated=1 star_core=1 returned=1\n");
                gs->running = false;
            }
        }
    }
    fprintf(stderr, "REALMS phase=%d dimension=%d victory=%d\n", phase, gs->world->dimension, gs->end_defeated);
    gs->autodemo_phase++;
    return true;
}

static void press_action(InputState *in, GameAction act) {
    if (!in->down[act]) {
        in->pressed[act] = true;
    }
    in->down[act] = true;
}

void autodemo_init(GameState *gs, int argc, char **argv) {
    if (!gs) return;
    bool trigger = file_exists("/tmp/camada_zero_autodemo") || file_exists("./autodemo.flag");
    storage = explore = realms = false;
    for (int i = 1; i < argc; i++) {
        if (argv[i] && strcmp(argv[i], "--realms-bench") == 0) {
            trigger = storage = realms = true;
            break;
        }
        if (argv[i] && strcmp(argv[i], "--storage-bench") == 0) {
            trigger = explore = storage = true;
            break;
        }
        if (argv[i] && strcmp(argv[i], "--explore-bench") == 0) {
            trigger = explore = true;
            break;
        }
        if (argv[i] && strcmp(argv[i], "--autodemo") == 0) {
            trigger = true;
            break;
        }
    }
    if (!trigger) return;

    gs->autodemo_active = true;
    gs->autodemo_timer = 0.0f;
    gs->autodemo_duration = realms ? 48.f : explore ? 120.f : 15.f;
    gs->autodemo_phase = 0;
    g_demo_frames = 0;
    g_demo_min_fps = 9999.0f;
    g_demo_max_fps = 0.0f;
    g_demo_time_accum = 0.0f;
    g_inv_opened = false;
    g_inv_closed = false;
    g_night_set = false;
    g_hotbar_switched = false;
    g_torch_placed = false;

    fprintf(stderr, "AUTODEMO_START duration=%.1fs\n", gs->autodemo_duration);
    fflush(stderr);

    if (storage) {
        char path[sizeof(gs->save_dir)];
        int n = snprintf(path, sizeof(path), "%s/storage-XXXXXX", gs->save_dir);
        if (n < 0 || (size_t)n >= sizeof(path) || !mkdtemp(path)) {
            fprintf(stderr, "STORAGE_FAILED cannot create isolated directory\n");
            gs->benchmark_failed = true;
            gs->running = false;
            return;
        }
        strcpy(gs->save_dir, path);
        fprintf(stderr, "STORAGE isolated_dir=%s\n", path);
        edited = verified = checkpoint = 0;
        gs->storage_benchmark = true;
    }
    game_start_new_world(gs, 421337u, explore ? GAMEMODE_CREATIVE : GAMEMODE_SURVIVAL, DIFF_NORMAL);
    if (!gs->world) {
        gs->benchmark_failed = true;
        gs->running = false;
        return;
    }
    if (realms) {
        window = (FrameStats){0};
        gs->player.inv.selected_hotbar = 0;
        gs->player.inv.slots[0] = (ItemStack){ITEM_DIAMOND_SWORD, 1, 500};
        return;
    }
    if (explore) {
        before_reload = 0;
        total = loading = crossing = window = (FrameStats){0};
        start_x = gs->player.x;
        start_z = gs->player.z;
        return;
    }
    gs->player.pitch = -0.04f;
    ui_show_toast(&gs->ui, "Autodemo Showcase", 2.5f);
}

void autodemo_update(GameState *gs, float dt) {
    if (!gs || !gs->autodemo_active) return;
    if (realms) {
        if (!realm_step(gs, dt)) {
            fprintf(stderr, "REALMS_FAILED phase=%d\n", gs->autodemo_phase);
            gs->benchmark_failed = true;
            gs->running = false;
        }
        return;
    }
    if (explore) {
        explore_update(gs, dt);
        return;
    }

    gs->autodemo_timer += dt;
    g_demo_time_accum += dt;
    g_demo_frames++;

    /* Keep showcase player alive & immune to fall damage so Crafting/Night never interrupt */
    gs->player.fall_distance = 0.0f;
    gs->player.health = gs->player.max_health;
    gs->player.dead = false;
    if (gs->ui.screen == SCREEN_GAMEOVER) {
        gs->ui.screen = SCREEN_PLAYING;
    }

    if (dt > 0.0001f && gs->autodemo_timer > 0.5f) {
        float inst_fps = 1.0f / dt;
        if (inst_fps < g_demo_min_fps) g_demo_min_fps = inst_fps;
        if (inst_fps > g_demo_max_fps) g_demo_max_fps = inst_fps;
    }

    InputState *in = &gs->input;
    memset(in->down, 0, sizeof(in->down));
    memset(in->pressed, 0, sizeof(in->pressed));
    memset(in->released, 0, sizeof(in->released));
    in->lx = 0.0f;
    in->ly = 0.0f;
    in->rx = 0.0f;
    in->ry = 0.0f;

    float t = gs->autodemo_timer;

    if (t < 3.0f) {
        /* Phase 0: Level horizon pan across spawn terrain, trees, water & mobs */
        gs->autodemo_phase = 0;
        gs->player.pitch = -0.04f;
        in->rx = 0.42f * sinf(t * 1.5f);
    } else if (t < 6.0f) {
        /* Phase 1: Walk forward, sprint & jump with level horizon view */
        gs->autodemo_phase = 1;
        gs->player.pitch = -0.03f;
        in->ly = -0.95f;
        in->down[ACT_B] = true;
        in->rx = 0.18f * sinf(t * 2.0f);
        if (fmodf(t, 1.1f) < 0.15f) {
            press_action(in, ACT_A);
        }
    } else if (t < 8.0f) {
        /* Phase 2: Briefly look down to mine & place a block, then level out */
        gs->autodemo_phase = 2;
        if (t < 6.4f) {
            in->ry = 0.45f;
        } else if (t < 7.2f) {
            in->down[ACT_R1] = true;
        } else if (t < 7.5f) {
            if (!g_hotbar_switched) {
                press_action(in, ACT_RIGHT);
                g_hotbar_switched = true;
            }
        } else {
            in->down[ACT_L1] = true;
        }
    } else if (t < 10.2f) {
        /* Phase 3: Show Inventory & Crafting menu cleanly for ~2s */
        gs->autodemo_phase = 3;
        gs->player.pitch = -0.05f;
        if (t < 8.4f && !g_inv_opened) {
            press_action(in, ACT_X);
            g_inv_opened = true;
        } else if (t >= 10.0f && !g_inv_closed) {
            press_action(in, ACT_B);
            g_inv_closed = true;
        }
    } else if (t < gs->autodemo_duration) {
        /* Phase 4: Sunset/night showcase with warm torch light, stars & mobs */
        gs->autodemo_phase = 4;
        if (!g_night_set && gs->world) {
            gs->world->time_of_day = 0.62f;
            g_night_set = true;
            ui_show_toast(&gs->ui, "Night & Torch Showcase", 2.0f);
        }
        if (!g_torch_placed && gs->world) {
            int32_t tx = cz_floori(gs->player.x + cosf(gs->player.yaw) * 2.0f);
            int32_t tz = cz_floori(gs->player.z + sinf(gs->player.yaw) * 2.0f);
            int32_t ty = world_get_surface_y(gs->world, tx, tz);
            if (ty > 1 && ty < CHUNK_H - 2 && world_get_block(gs->world, tx, ty + 1, tz) == BLOCK_AIR) {
                world_set_block(gs->world, tx, ty + 1, tz, BLOCK_TORCH, 0);
                lighting_update_at(gs->world, tx, ty + 1, tz);
            }
            g_torch_placed = true;
        }
        gs->player.pitch = -0.08f;
        in->rx = 0.30f;
    } else {
        float avg_fps = g_demo_time_accum > 0.0f ? ((float)g_demo_frames / g_demo_time_accum) : 0.0f;
        if (g_demo_min_fps > 9000.0f) g_demo_min_fps = avg_fps;
        fprintf(stdout, "AUTODEMO_COMPLETE avg_fps=%.2f min_fps=%.2f max_fps=%.2f frames=%d\n",
                avg_fps, g_demo_min_fps, g_demo_max_fps, g_demo_frames);
        fprintf(stderr, "AUTODEMO_COMPLETE avg_fps=%.2f min_fps=%.2f max_fps=%.2f frames=%d\n",
                avg_fps, g_demo_min_fps, g_demo_max_fps, g_demo_frames);
        fflush(stdout);
        fflush(stderr);
        gs->autodemo_active = false;
        gs->running = false;
    }
}
