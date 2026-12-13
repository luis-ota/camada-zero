#ifndef CZ_CORE_GEOMETRY_H
#define CZ_CORE_GEOMETRY_H

#include "types.h"

/* North, east, south, west. Opening rotates around the same corner.
 * Bounds are min X/Z, max X/Z in sixteenths of a block. */
static inline const int16_t *door_bounds(uint8_t meta) {
    static const int16_t bounds[4][4] = {
        {0, 0, 16, 3}, {13, 0, 16, 16}, {0, 13, 16, 16}, {0, 0, 3, 16}
    };
    return bounds[((meta & 3) + ((meta & 0x04) != 0)) & 3];
}
static inline AABB door_box(int x, int y, int z, uint8_t meta) {
    const int16_t *b = door_bounds(meta);
    return (AABB){x + b[0]/16.f, y, z + b[1]/16.f, x + b[2]/16.f, y + 1, z + b[3]/16.f};
}

static inline bool ray_aabb_intersect(Vec3 orig, Vec3 dir, AABB box, float max_dist, float *out_t, int *face) {
    float tmin = 0.0f;
    float tmax = max_dist;
    const float o[3] = {orig.x, orig.y, orig.z};
    const float d[3] = {dir.x, dir.y, dir.z};
    const float bmin[3] = {box.min_x, box.min_y, box.min_z};
    const float bmax[3] = {box.max_x, box.max_y, box.max_z};

    for (int i = 0; i < 3; i++) {
        if (fabsf(d[i]) < 1e-6f) {
            if (o[i] < bmin[i] || o[i] > bmax[i]) return false;
        } else {
            float inv = 1.0f / d[i];
            float t1 = (bmin[i] - o[i]) * inv;
            float t2 = (bmax[i] - o[i]) * inv;
            if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; }
            if (t1 > tmin) {
                tmin = t1;
                if (face) *face = i;
            }
            if (t2 < tmax) tmax = t2;
            if (tmin > tmax) return false;
        }
    }
    *out_t = tmin;
    return true;
}

#endif
