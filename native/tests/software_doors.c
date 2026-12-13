#include "core/game.h"
#include <assert.h>
#include <stdio.h>

static uint32_t pixels[CZ_SCREEN_W * CZ_SCREEN_H];
uint32_t *unkernel_fb_backbuffer(void) { return pixels; }
void entity_render_all(Renderer *r, const GameState *gs, float brightness) {
    (void)r; (void)gs; (void)brightness;
}

static uint32_t center_pixel(GameState *gs) {
    renderer_render_world(gs->renderer, gs);
    return pixels[(CZ_SCREEN_H / 2) * CZ_SCREEN_W + CZ_SCREEN_W / 2];
}

int main(void) {
    GameState gs = {0};
    World *w = gs.world = world_create(441, NULL);
    gs.renderer = renderer_create();
    assert(w && gs.renderer);
    world_update_streaming(w, 8, 8, 1);
    const int dx[] = {0, 1, 0, -1}, dz[] = {-1, 0, 1, 0};
    for (int f = 0; f < 4; f++) {
        gs.player = (Player){.x = 8.5f - 2*dx[f], .y = 110.4f,
                             .z = 8.5f - 2*dz[f], .yaw = f * (float)M_PI / 2};
        int x = 8 + 2*dx[f], z = 8 + 2*dz[f];
        world_set_block(w, x, 110, z, BLOCK_WOOL_RED, 0);
        uint32_t backdrop = center_pixel(&gs);
        world_set_block(w, 8, 110, 8, BLOCK_DOOR, f);
        assert(center_pixel(&gs) != backdrop);
        world_set_meta(w, 8, 110, 8, f | 4);
        assert(center_pixel(&gs) == backdrop);
        gs.player.x = gs.player.z = 8.5f;
        gs.player.yaw += (float)M_PI / 2;
        uint32_t panel = center_pixel(&gs);
        world_set_block(w, 8, 110, 8, BLOCK_AIR, 0);
        assert(center_pixel(&gs) != panel);
        world_set_block(w, x, 110, z, BLOCK_AIR, 0);
    }
    renderer_destroy(gs.renderer);
    world_destroy(w);
    puts("PASS software_doors (framebuffer: closed, open and side panel in 4 orientations)");
}
