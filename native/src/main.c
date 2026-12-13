#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

#include "core/game.h"
#include "core/platform_api.h"

static void load_settings(GameState *gs) {
    char path[300];
    snprintf(path, sizeof(path), "%s/settings.cfg", gs->save_dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    int look, invert, distance, scale, ao, hud, fps, volume;
    int n = fscanf(f, "CZ1 %4d %2d %2d %4d %2d %2d %2d %4d",
                   &look, &invert, &distance, &scale, &ao, &hud, &fps, &volume);
    fclose(f);
    if (n != 8 || look < 6 || look > 50 || distance < 2 || distance > MAX_RENDER_RADIUS ||
        (scale != 50 && scale != 75 && scale != 100) || (unsigned)volume > 100 ||
        (unsigned)(invert | ao | hud | fps) > 1) return;
    gs->settings = (GameSettings){look / 10.f, invert, distance, scale / 100.f,
                                  ao, hud, fps, volume / 100.f};
}

static void save_settings(const GameState *gs) {
    char path[300], tmp[320];
    snprintf(path, sizeof(path), "%s/settings.cfg", gs->save_dir);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    const GameSettings *s = &gs->settings;
    int n = fprintf(f, "CZ1 %d %d %d %d %d %d %d %d\n", (int)(s->look_sensitivity * 10 + .5f),
                    s->invert_y, s->render_distance, (int)(s->res_scale * 100 + .5f),
                    s->ao_enabled, s->show_hud, s->show_fps, (int)(s->sfx_volume * 100 + .5f));
    if (fclose(f) || n < 0 || rename(tmp, path)) remove(tmp);
}

static void init_default_settings(GameSettings *s) {
    s->look_sensitivity = 2.2f;
    s->invert_y = false;
#ifdef CZ_PLATFORM_R36S
    s->render_distance = 3;
    s->res_scale = 0.75f;
#else
    s->render_distance = 4;
    s->res_scale = 1.0f;
#endif
    s->ao_enabled = true;
    s->show_hud = true;
    s->show_fps = true;
    s->sfx_volume = 0.8f;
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
    mkdir(gs->save_dir, 0755);
    load_settings(gs);
    GameSettings initial_settings = gs->settings;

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
    renderer_set_resolution_scale(gs->renderer, gs->settings.res_scale);

    autodemo_init(gs, argc, argv);
    const bool demo = gs->autodemo_active;

    double last_time = platform_time_sec();
    const double started = last_time;
    float fluid_accum = 0.0f;

    while (gs->running) {
        double now = platform_time_sec();
        float elapsed = (float)(now - last_time);
        float dt = elapsed;
        last_time = now;
        if (dt > 0.05f) dt = 0.05f;
        if (dt < 0.0001f) dt = 0.0001f;
        gs->dt = dt;
        gs->total_time += dt;

        /* FPS telemetry */
        gs->fps_accum += elapsed;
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
            break;
        }

        /* Global R36S hardware exit combo: SELECT + START */
        if ((gs->input.down[ACT_SELECT] && gs->input.pressed[ACT_START]) ||
            (gs->input.down[ACT_START] && gs->input.pressed[ACT_SELECT])) {
            if (!demo && gs->world) {
                game_return_to_title(gs, true);
                if (gs->world) continue;
            }
            break;
        }

        if (gs->autodemo_active) {
            autodemo_update(gs, elapsed);
            if (!gs->running) break;
        }

        /* UI & menu navigation */
        ScreenState before = gs->ui.screen;
        ui_update(gs, dt);
        if (!gs->world) fluid_accum = 0;
        if (gs->world && gs->ui.screen == SCREEN_FURNACE) furnaces_update(gs, dt);

        bool trace = gs->storage_benchmark && gs->world;
        double begin = trace ? platform_time_sec() : 0, streamed = begin;
        bool crossing = false;
        if (trace) gs->world->profile = (StreamProfile){.now = platform_time_sec};
        /* Active simulation when playing */
        if (gs->world && before == SCREEN_PLAYING && gs->ui.screen == SCREEN_PLAYING) {
            /* Day/night cycle: 10 minutes per full day (600 seconds) */
            gs->world->time_of_day += dt / 600.0f;
            if (gs->world->time_of_day >= 1.0f) {
                gs->world->time_of_day -= 1.0f;
                gs->world->day_count++;
            }
            gs->world->tick_count++;

            int cx = gs->world->center_cx, cz = gs->world->center_cz;
            world_update_streaming(gs->world, gs->player.x, gs->player.z, gs->settings.render_distance);
            if (trace) {
                streamed = platform_time_sec();
                crossing = cx != gs->world->center_cx || cz != gs->world->center_cz;
            }
            player_update(gs, dt);
            if (!gs->player.dead) gameplay_update_interaction(gs, dt);
            if (gs->travel_pending) {
                game_commit_travel(gs);
                fluid_accum = 0;
                continue;
            }
            dropped_items_update(gs, dt);
            dynamics_update(gs, dt);
            mobs_update(gs, dt);
            projectiles_update(gs, dt);
            particles_update(gs->particles, dt);

            /* Fluids & gravity tick at 5 Hz */
            fluid_accum += dt;
            if (fluid_accum >= 0.2f) {
                fluid_accum -= 0.2f;
                PROFILE_STAGE(&gs->world->profile, fluids, fluids_tick(gs->world));
            }

            /* Autosave every 60 seconds */
            gs->autosave_timer += dt;
            if (!demo && gs->autosave_timer >= 60.0f) {
                gs->autosave_timer = 0.0f;
                game_save_world(gs);
            }
        }

        double render = trace ? platform_time_sec() : 0;
        /* Render */
        renderer_begin_frame(gs->renderer, gs);
        if (gs->world && gs->ui.screen != SCREEN_TITLE && gs->ui.screen != SCREEN_NEW_WORLD) {
            renderer_render_world(gs->renderer, gs);
        }
        renderer_begin_2d(gs->renderer);
        if (gs->world && gs->ui.screen == SCREEN_PLAYING) {
            hud_render(gs);
        }
        menus_render(gs);
        renderer_end_2d(gs->renderer);
        renderer_end_frame(gs->renderer);

        double swap = trace ? platform_time_sec() : 0;
        platform_swap_buffers();
        if (trace) {
            double end = platform_time_sec();
            StreamProfile p = gs->world->profile;
            if (crossing || end - now > 1./30 || p.background > .033 || p.gravity >= 32)
                fprintf(stderr, "TRACE t=%.2f cross=%d ms=%.2f setup=%.2f stream=%.2f read=%.2f write=%.2f n=%u wait=%.2f bg=%.2f light=%.2f gen=%.2f free=%.2f sim=%.2f draw=%.2f mesh=%.2f swap=%.2f fluids=%.2f relight=%.2f falling=%u liquids=%u\n",
                        now-started, crossing, (end-now)*1000, (begin-now)*1000, (streamed-begin)*1000,
                        p.read*1000, p.write*1000, p.writes, p.wait*1000, p.background*1000, p.light*1000,
                        p.generate*1000, p.release*1000, (render-streamed)*1000, (swap-render)*1000,
                        p.mesh*1000, (end-swap)*1000, p.fluids*1000, p.relight*1000, p.gravity, p.liquids);
        }
    }

    /* Clean shutdown */
    if (!demo && memcmp(&initial_settings, &gs->settings, sizeof(initial_settings))) save_settings(gs);
    bool failed = !demo && gs->world && !game_save_world(gs);
    if (failed) fprintf(stderr, "Could not save world on exit\n");
    failed |= gs->benchmark_failed;
    game_return_to_title(gs, false);
    renderer_destroy(gs->renderer);
    input_shutdown();
    audio_shutdown();
    free(gs);

    platform_shutdown();
    return failed ? 1 : 0;
}
