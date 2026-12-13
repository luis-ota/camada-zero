#ifndef CZ_CORE_GAME_H
#define CZ_CORE_GAME_H

#include "types.h"
#include "blocks.h"
#include "world_api.h"
#include "render_api.h"
#include "gameplay_api.h"
#include "mobs_api.h"
#include "ui_input_audio_api.h"

typedef struct GameState {
    bool running;
    GameMode mode;
    Difficulty difficulty;
    GameSettings settings;

    World *world;
    bool end_defeated;
    float guardian_health;
    bool travel_pending;
    Dimension destination;
    Vec3 return_point;
    DroppedItem stored_drops[DIM_COUNT][MAX_DROPPED_ITEMS];
    Renderer *renderer;
    Player player;
    InputState input;
    UIState ui;

    Mob mobs[MAX_MOBS];
    Projectile projectiles[MAX_PROJECTILES];
    DroppedItem dropped_items[MAX_DROPPED_ITEMS];
    PrimedTNT primed_tnt[MAX_TNT_PRIMED];
    Particle particles[MAX_PARTICLES];

    /* Timing & FPS telemetry */
    float dt;
    float fps;
    float fps_accum;
    int fps_frames;
    float autosave_timer;
    float furnace_accum, crop_accum;
    float total_time;

    /* Autodemo state */
    bool autodemo_active;
    bool storage_benchmark, benchmark_failed;
    float autodemo_timer;
    float autodemo_duration;
    int autodemo_phase;

    /* Save directory path */
    char save_dir[256];
} GameState;

/* Core world start/load/save hooks implemented in main.c */
void game_start_new_world(GameState *gs, uint32_t seed, GameMode mode, Difficulty diff);
bool game_load_existing_world(GameState *gs);
bool game_save_world(GameState *gs);
bool game_commit_travel(GameState *gs);
void game_return_to_title(GameState *gs, bool save_first);

#endif /* CZ_CORE_GAME_H */
