#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

#include "core/game.h"
#include "core/platform_api.h"

typedef struct {
    float x, y, z;
    float yaw, pitch;
    float health, hunger, saturation;
    int xp_level, total_xp;
    float xp_progress;
    float spawn_x, spawn_y, spawn_z;
    GameMode mode;
    Difficulty difficulty;
    Inventory inv;
} SavedPlayerBlob;

static void ensure_dir(const char *path) {
    mkdir(path, 0755);
}

static void init_default_settings(GameSettings *s) {
    s->look_sensitivity = 2.2f;
    s->invert_y = false;
    s->render_distance = 4;
    s->res_scale = 1.0f;
    s->ao_enabled = true;
    s->show_hud = true;
    s->show_fps = true;
    s->sfx_volume = 0.8f;
}

void game_start_new_world(GameState *gs, uint32_t seed, GameMode mode, Difficulty diff) {
    if (gs->world) {
        for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
            if (gs->world->chunks[i]) {
                renderer_free_chunk_data(gs->renderer, gs->world->chunks[i]);
            }
        }
        world_destroy(gs->world);
        gs->world = NULL;
    }

    gs->mode = mode;
    gs->difficulty = diff;
    gs->world = world_create(seed, gs->save_dir);

    float sx = 8.0f, sy = 70.0f, sz = 8.0f;
    worldgen_find_spawn(gs->world, &sx, &sy, &sz);

    /* Generate initial 3x3 spawn area synchronously around chosen clearing */
    world_update_streaming(gs->world, sx, sz, gs->settings.render_distance);

    player_init(&gs->player, sx, sy, sz, mode);
    mobs_init(gs);
    memset(gs->projectiles, 0, sizeof(gs->projectiles));
    memset(gs->dropped_items, 0, sizeof(gs->dropped_items));
    memset(gs->primed_tnt, 0, sizeof(gs->primed_tnt));
    particles_init(gs->particles);

    gs->ui.screen = SCREEN_PLAYING;
    gs->autosave_timer = 0.0f;
    ui_show_toast(&gs->ui, "New world created", 2.5f);
}

bool game_load_existing_world(GameState *gs) {
    uint32_t seed = 0, day = 0;
    float tod = 0.15f;
    SavedPlayerBlob blob;
    memset(&blob, 0, sizeof(blob));

    if (!world_load_meta(gs->save_dir, &seed, &tod, &day, &blob, sizeof(blob))) {
        return false;
    }

    if (gs->world) {
        for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
            if (gs->world->chunks[i]) {
                renderer_free_chunk_data(gs->renderer, gs->world->chunks[i]);
            }
        }
        world_destroy(gs->world);
        gs->world = NULL;
    }

    gs->mode = blob.mode;
    gs->difficulty = blob.difficulty;
    gs->world = world_create(seed, gs->save_dir);
    gs->world->time_of_day = tod;
    gs->world->day_count = day;

    world_update_streaming(gs->world, blob.x, blob.z, gs->settings.render_distance);

    player_init(&gs->player, blob.x, blob.y, blob.z, blob.mode);
    gs->player.yaw = blob.yaw;
    gs->player.pitch = blob.pitch;
    gs->player.health = blob.health > 0.0f ? blob.health : 20.0f;
    gs->player.hunger = blob.hunger;
    gs->player.saturation = blob.saturation;
    gs->player.xp_level = blob.xp_level;
    gs->player.total_xp = blob.total_xp;
    gs->player.xp_progress = blob.xp_progress;
    gs->player.spawn_x = blob.spawn_x;
    gs->player.spawn_y = blob.spawn_y;
    gs->player.spawn_z = blob.spawn_z;
    gs->player.inv = blob.inv;

    mobs_init(gs);
    memset(gs->projectiles, 0, sizeof(gs->projectiles));
    memset(gs->dropped_items, 0, sizeof(gs->dropped_items));
    memset(gs->primed_tnt, 0, sizeof(gs->primed_tnt));
    particles_init(gs->particles);

    gs->ui.screen = SCREEN_PLAYING;
    gs->autosave_timer = 0.0f;
    ui_show_toast(&gs->ui, "World loaded", 2.0f);
    return true;
}

void game_save_world(GameState *gs) {
    if (!gs->world) return;
    SavedPlayerBlob blob;
    memset(&blob, 0, sizeof(blob));
    blob.x = gs->player.x;
    blob.y = gs->player.y;
    blob.z = gs->player.z;
    blob.yaw = gs->player.yaw;
    blob.pitch = gs->player.pitch;
    blob.health = gs->player.health;
    blob.hunger = gs->player.hunger;
    blob.saturation = gs->player.saturation;
    blob.xp_level = gs->player.xp_level;
    blob.total_xp = gs->player.total_xp;
    blob.xp_progress = gs->player.xp_progress;
    blob.spawn_x = gs->player.spawn_x;
    blob.spawn_y = gs->player.spawn_y;
    blob.spawn_z = gs->player.spawn_z;
    blob.mode = gs->mode;
    blob.difficulty = gs->difficulty;
    blob.inv = gs->player.inv;

    if (world_save_all(gs->world, &blob, sizeof(blob))) {
        ui_show_toast(&gs->ui, "World saved", 1.8f);
    }
}

void game_return_to_title(GameState *gs, bool save_first) {
    if (save_first && gs->world) {
        game_save_world(gs);
    }
    if (gs->world) {
        for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
            if (gs->world->chunks[i]) {
                renderer_free_chunk_data(gs->renderer, gs->world->chunks[i]);
            }
        }
        world_destroy(gs->world);
        gs->world = NULL;
    }
    gs->ui.screen = SCREEN_TITLE;
    gs->ui.cursor = 0;
}

int main(int argc, char **argv) {
    srand((unsigned int)time(NULL));

    if (!platform_init("Camada Zero", CZ_SCREEN_W, CZ_SCREEN_H)) {
        return 1;
    }

    GameState *gs = (GameState *)calloc(1, sizeof(GameState));
    if (!gs) {
        fprintf(stderr, "Out of memory allocating GameState\n");
        return 1;
    }

    gs->running = true;
    init_default_settings(&gs->settings);

    const char *cli_save_dir = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--save-dir") == 0 && i + 1 < argc) {
            cli_save_dir = argv[++i];
        } else if (strncmp(argv[i], "--save-dir=", 11) == 0) {
            cli_save_dir = argv[i] + 11;
        }
    }

    if (cli_save_dir && cli_save_dir[0]) {
        snprintf(gs->save_dir, sizeof(gs->save_dir), "%s", cli_save_dir);
    } else {
        const char *home = getenv("HOME");
        if (home && home[0]) {
            snprintf(gs->save_dir, sizeof(gs->save_dir), "%s/.camada-zero-save", home);
        } else {
            snprintf(gs->save_dir, sizeof(gs->save_dir), "./save");
        }
    }
    ensure_dir(gs->save_dir);

    /* Initialize core registries and subsystems */
    blocks_init();
    crafting_init();
    audio_init();
    audio_set_master_volume(gs->settings.sfx_volume);
    input_init(&gs->input);
    font_init();
    ui_init(&gs->ui);
    gs->renderer = renderer_create();
    if (!gs->renderer) {
        fprintf(stderr, "renderer_create failed\n");
        return 1;
    }
    renderer_set_render_distance(gs->renderer, gs->settings.render_distance);
    renderer_set_ao(gs->renderer, gs->settings.ao_enabled);

    autodemo_init(gs, argc, argv);

    double last_time = platform_time_sec();
    float fluid_accum = 0.0f;

    while (gs->running) {
        double now = platform_time_sec();
        float dt = (float)(now - last_time);
        last_time = now;
        if (dt > 0.05f) dt = 0.05f;
        if (dt < 0.0001f) dt = 0.0001f;
        gs->dt = dt;
        gs->total_time += dt;

        /* FPS telemetry */
        gs->fps_accum += dt;
        gs->fps_frames++;
        if (gs->fps_accum >= 0.5f) {
            gs->fps = (float)gs->fps_frames / gs->fps_accum;
            gs->fps_accum = 0.0f;
            gs->fps_frames = 0;
        }

        /* Input polling */
        bool quit_requested = false;
        input_poll(&gs->input, &quit_requested);
        if (quit_requested) {
            gs->running = false;
        }

        /* Global R36S hardware exit combo: SELECT + START */
        if (gs->input.down[ACT_SELECT] && gs->input.pressed[ACT_START]) {
            if (gs->world) game_save_world(gs);
            gs->running = false;
            break;
        }

        if (gs->autodemo_active) {
            autodemo_update(gs, dt);
        }

        /* UI & menu navigation */
        ui_update(gs, dt);

        /* Active simulation when playing */
        if (gs->world && gs->ui.screen == SCREEN_PLAYING) {
            /* Day/night cycle: 10 minutes per full day (600 seconds) */
            gs->world->time_of_day += dt / 600.0f;
            if (gs->world->time_of_day >= 1.0f) {
                gs->world->time_of_day -= 1.0f;
                gs->world->day_count++;
            }
            gs->world->tick_count++;

            world_update_streaming(gs->world, gs->player.x, gs->player.z, gs->settings.render_distance);
            player_update(gs, dt);
            gameplay_update_interaction(gs, dt);
            dropped_items_update(gs, dt);
            dynamics_update(gs, dt);
            mobs_update(gs, dt);
            projectiles_update(gs, dt);
            particles_update(gs->particles, dt);

            /* Fluids & gravity tick at 5 Hz */
            fluid_accum += dt;
            if (fluid_accum >= 0.2f) {
                fluid_accum -= 0.2f;
                fluids_tick(gs->world);
            }

            /* Autosave every 60 seconds */
            gs->autosave_timer += dt;
            if (gs->autosave_timer >= 60.0f) {
                gs->autosave_timer = 0.0f;
                game_save_world(gs);
            }
        }

        /* Render */
        renderer_begin_frame(gs->renderer, gs);
        if (gs->world && gs->ui.screen != SCREEN_TITLE && gs->ui.screen != SCREEN_NEW_WORLD) {
            renderer_render_world(gs->renderer, gs);
        }
        renderer_begin_2d(gs->renderer);
        if (gs->world && gs->ui.screen == SCREEN_PLAYING && gs->settings.show_hud) {
            hud_render(gs);
        }
        menus_render(gs);
        renderer_end_2d(gs->renderer);
        renderer_end_frame(gs->renderer);

        platform_swap_buffers();
    }

    /* Clean shutdown */
    if (gs->world) {
        game_save_world(gs);
        for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
            if (gs->world->chunks[i]) {
                renderer_free_chunk_data(gs->renderer, gs->world->chunks[i]);
            }
        }
        world_destroy(gs->world);
    }
    renderer_destroy(gs->renderer);
    input_shutdown();
    audio_shutdown();
    free(gs);

    platform_shutdown();
    return 0;
}
