#ifndef CZ_MOBS_COLLISION_H
#define CZ_MOBS_COLLISION_H

#include "core/game.h"

static inline AABB block_bounds(BlockId id, int x, int y, int z) {
    AABB b = {x, y, z, x + 1, y + 1, z + 1};
    switch (block_get_def(id)->shape) {
        case RENDER_SHAPE_SLAB:
        case RENDER_SHAPE_BED: b.max_y = y + 0.5f; break;
        case RENDER_SHAPE_SNOW_LAYER: b.max_y = y + 0.125f; break;
        case RENDER_SHAPE_CACTUS:
            b.min_x += 0.0625f;
            b.min_z += 0.0625f;
            b.max_x -= 0.0625f;
            b.max_z -= 0.0625f;
            break;
        default: break;
    }
    return b;
}

static inline AABB world_block_bounds(const World *w, BlockId id, int x, int y, int z) {
    return id == BLOCK_DOOR ? door_box(x, y, z, world_get_meta(w, x, y, z))
                            : block_bounds(id, x, y, z);
}

/* Sweep the full vertical interval and snap to the first crossed surface.
 * A zero displacement doubles as an overlap test. */
static inline bool body_sweep(const World *w, AABB box, float dy, float *feet) {
    bool hit = false;
    float dest = box.min_y + dy;
    float height = box.max_y - box.min_y;
    /* Include an exact landing/ceiling contact, but keep resting overlap
     * tests strict so touching surfaces do not block horizontal movement. */
    if (dy < 0) box.min_y += dy - 0.00001f;
    if (dy > 0) box.max_y += dy + 0.00001f;
    int y0 = cz_floori(box.min_y);
    int y1 = cz_floori(box.max_y);
    for (int y = y0; y <= y1; ++y) {
        if (y >= CHUNK_H) break;
        for (int z = cz_floori(box.min_z); z <= cz_floori(box.max_z); ++z) {
            for (int x = cz_floori(box.min_x); x <= cz_floori(box.max_x); ++x) {
                BlockId id = y < 0 && w->dimension != DIM_END ? BLOCK_BEDROCK : world_get_block(w, x, y, z);
                if (!block_is_solid(id)) continue;
                AABB b = world_block_bounds(w, id, x, y, z);
                if (!aabb_intersects(box, b)) continue;
                if (!feet) return true;
                if (dy < 0 && b.max_y > dest) dest = b.max_y;
                if (dy > 0 && b.min_y - height < dest) dest = b.min_y - height;
                hit = true;
            }
        }
    }
    if (feet) *feet = dest;
    return hit;
}

static inline bool world_aabb_collides(const World *w, AABB box) {
    return body_sweep(w, box, 0, NULL);
}

int melee_target(const GameState *gs, Vec3 origin, Vec3 dir);
void remove_destroyed_block(GameState *gs, int32_t x, int32_t y, int32_t z, BlockId id);

#endif
