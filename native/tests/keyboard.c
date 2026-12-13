#define _POSIX_C_SOURCE 200809L
#include "core/game.h"
#include "core/ui_input_audio_api.h"
#include <assert.h>
#include <stdio.h>
#ifdef CZ_INPUT_TEST
#include <linux/input.h>
#include <unistd.h>
extern void test_input_fd(int fd);
#define KEY(sdl, linux_key) KEY_##linux_key
#else
#include <SDL2/SDL.h>
#define KEY(sdl, linux_key) SDLK_##sdl
#endif

static GameState gs;

static void tap(int key, int wheel) {
#ifdef CZ_INPUT_TEST
    FILE *events = tmpfile();
    assert(events);
    struct input_event ev = {.type = wheel ? EV_REL : EV_KEY,
                             .code = wheel ? REL_WHEEL : key, .value = wheel ? wheel : 1};
    assert(fwrite(&ev, sizeof(ev), 1, events) == 1);
    ev.value = 0;
    if (!wheel) assert(fwrite(&ev, sizeof(ev), 1, events) == 1);
    rewind(events);
    test_input_fd(fileno(events));
#else
    SDL_Event ev = {.type = wheel ? SDL_MOUSEWHEEL : SDL_KEYDOWN};
    if (wheel) ev.wheel.y = wheel;
    else ev.key.keysym.sym = key;
    assert(SDL_PushEvent(&ev) == 1);
    ev.type = SDL_KEYUP;
    if (!wheel) assert(SDL_PushEvent(&ev) == 1);
#endif
    input_poll(&gs.input, NULL);
    ui_update(&gs, .016f);
#ifdef CZ_INPUT_TEST
    fclose(events);
#endif
}

int main(void) {
#ifndef CZ_INPUT_TEST
    assert(SDL_Init(SDL_INIT_VIDEO) == 0);
    input_init(&gs.input);
#endif
    ui_init(&gs.ui);
    gs.mode = GAMEMODE_SURVIVAL;
    gs.ui.screen = SCREEN_PLAYING;
    tap(KEY(q,Q), 0);
    assert(gs.player.inv.selected_hotbar == HOTBAR_SLOTS - 1);
    tap(KEY(e,E), 0);
    assert(!gs.player.inv.selected_hotbar && gs.ui.screen == SCREEN_PLAYING);
    tap(0, -1);
    tap(0, -1);
    assert(gs.player.inv.selected_hotbar == 2);
    tap(0, 1);
    assert(gs.player.inv.selected_hotbar == 1);
    tap(KEY(TAB,TAB), 0);
    assert(gs.ui.screen == SCREEN_INVENTORY && !gs.settings.show_fps);
    tap(KEY(TAB,TAB), 0);
    assert(gs.ui.screen == SCREEN_PLAYING);
    tap(KEY(F3,F3), 0);
    assert(gs.settings.show_fps && gs.ui.screen == SCREEN_PLAYING);
    tap(KEY(f,F), 0);
    assert(gs.input.pressed[ACT_R1] && gs.input.released[ACT_R1]);
    tap(KEY(r,R), 0);
    assert(gs.input.pressed[ACT_L1] && !gs.input.pressed[ACT_Y]);
    tap(KEY(y,Y), 0);
    assert(gs.input.pressed[ACT_Y]);
#ifndef CZ_INPUT_TEST
    input_shutdown();
    SDL_Quit();
#endif
    puts("PASS keyboard (quick taps, hotbar, consecutive wheel, inventory, telemetry, actions)");
}
