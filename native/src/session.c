#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/game.h"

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

typedef struct {
    SavedPlayerBlob player;
    DroppedItem drops[MAX_DROPPED_ITEMS];
} SavedSession;

/* Bit test also works under the handheld's -ffast-math build. */
static bool bounded(float value, float limit) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return (bits & 0x7f800000u) != 0x7f800000u && fabsf(value) <= limit;
}

static bool valid_stack(ItemStack s) {
    return !s.count || ((unsigned)s.id < ITEM_COUNT && item_get_def(s.id)->name);
}

static bool valid_player(const SavedPlayerBlob *p) {
    if ((unsigned)p->mode > GAMEMODE_CREATIVE || (unsigned)p->difficulty > DIFF_HARD ||
        (unsigned)p->inv.selected_hotbar >= HOTBAR_SLOTS ||
        !bounded(p->x, 1e7f) || !bounded(p->y, 1e7f) || !bounded(p->z, 1e7f) ||
        !bounded(p->spawn_x, 1e7f) || !bounded(p->spawn_y, 1e7f) || !bounded(p->spawn_z, 1e7f) ||
        !bounded(p->yaw, 1e8f) || !bounded(p->pitch, 2) ||
        !bounded(p->health, 20) || !bounded(p->hunger, 20) || !bounded(p->saturation, 20) ||
        !bounded(p->xp_progress, 1) || p->xp_level < 0 || p->xp_level > 1000000 ||
        p->total_xp < 0) return false;
    for (int i = 0; i < INV_TOTAL_SLOTS; i++) if (!valid_stack(p->inv.slots[i])) return false;
    for (int i = 0; i < ARMOR_SLOTS; i++) if (!valid_stack(p->inv.armor[i])) return false;
    return true;
}

static void close_world(GameState *gs) {
    gs->furnace_accum = gs->crop_accum = 0;
    if (!gs->world) return;
    for (int i = 0; i < WORLD_MAX_CHUNKS; i++) {
        Chunk *c = gs->world->chunks[i];
        if (c) renderer_free_chunk_data(gs->renderer, c);
    }
    world_destroy(gs->world);
    gs->world = NULL;
}

void game_start_new_world(GameState *gs, uint32_t seed, GameMode mode, Difficulty diff) {
    World *world = world_create(seed, gs->autodemo_active && !gs->storage_benchmark ? NULL : gs->save_dir);
    if (!world) {
        ui_show_toast(&gs->ui, "Could not create world", 3.0f);
        return;
    }
    float sx = 8.0f, sy = 70.0f, sz = 8.0f;
    worldgen_find_spawn(world, &sx, &sy, &sz);

    /* Generate initial 3x3 spawn area synchronously around chosen clearing */
    world_update_streaming(world, sx, sz, gs->settings.render_distance);
    if (!world_get_chunk(world, world->center_cx, world->center_cz)) {
        world_destroy(world);
        ui_show_toast(&gs->ui, "Could not load spawn area", 3.0f);
        return;
    }
    close_world(gs);
    gs->mode = mode;
    gs->difficulty = diff;
    gs->world = world;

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
    uint64_t ticks = 0;
    SavedSession session = {0};
    if (!world_load_meta_with_ticks(gs->save_dir, &seed, &tod, &day, &ticks, &session, sizeof(session))) {
        memset(&session, 0, sizeof(session));
        if (!world_load_meta_with_ticks(gs->save_dir, &seed, &tod, &day, &ticks,
                                        &session.player, sizeof(session.player))) return false;
    }
    SavedPlayerBlob blob = session.player;
    if (!valid_player(&blob)) return false;
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        DroppedItem *d = &session.drops[i];
        if (*(unsigned char *)&d->active > 1) return false;
        if (d->active && (!valid_stack(d->stack) || !bounded(d->x, 1e7f) || !bounded(d->y, 1e7f) ||
            !bounded(d->z, 1e7f) || !bounded(d->vx, 1e4f) || !bounded(d->vy, 1e4f) ||
            !bounded(d->vz, 1e4f) || !bounded(d->age, 1e7f) || !bounded(d->pickup_delay, 1e7f))) return false;
    }
    World *world = world_create(seed, gs->save_dir);
    if (!world) return false;
    world->tick_count = ticks;
    world->time_of_day = tod;
    world->day_count = day;

    if (blob.health <= 0) {
        blob.x = blob.spawn_x;
        blob.y = blob.spawn_y;
        blob.z = blob.spawn_z;
    }
    world_update_streaming(world, blob.x, blob.z, gs->settings.render_distance);
    if (!world_get_chunk(world, world->center_cx, world->center_cz)) {
        world_destroy(world);
        return false;
    }
    close_world(gs);
    gs->mode = blob.mode;
    gs->difficulty = blob.difficulty;
    gs->world = world;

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
    if (blob.health <= 0) player_respawn(gs);

    mobs_init(gs);
    memset(gs->projectiles, 0, sizeof(gs->projectiles));
    memcpy(gs->dropped_items, session.drops, sizeof(session.drops));
    memset(gs->primed_tnt, 0, sizeof(gs->primed_tnt));
    particles_init(gs->particles);

    gs->ui.screen = SCREEN_PLAYING;
    gs->autosave_timer = 0.0f;
    ui_show_toast(&gs->ui, "World loaded", 2.0f);
    return true;
}

bool game_save_world(GameState *gs) {
    if (!gs->world || !gs->world->save_dir[0]) return false;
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

    SavedSession session = {.player = blob};
    memcpy(session.drops, gs->dropped_items, sizeof(session.drops));
    if (world_save_all(gs->world, &session, sizeof(session))) {
        ui_show_toast(&gs->ui, "World saved", 1.8f);
        return true;
    }
    ui_show_toast(&gs->ui, "Save failed - check free space", 4.0f);
    return false;
}

void game_return_to_title(GameState *gs, bool save_first) {
    if (save_first && gs->world && !game_save_world(gs)) return;
    close_world(gs);
    gs->ui.screen = SCREEN_TITLE;
    gs->ui.cursor = 0;
}
