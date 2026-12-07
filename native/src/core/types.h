#ifndef CZ_CORE_TYPES_H
#define CZ_CORE_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Screen dimensions (R36S native 640x480) */
#define CZ_SCREEN_W 640
#define CZ_SCREEN_H 480

/* World & chunk constants */
#define CHUNK_W 16
#define CHUNK_H 128
#define CHUNK_D 16
#define SECTION_H 16
#define CHUNK_SECTIONS (CHUNK_H / SECTION_H)
#define CHUNK_VOLUME (CHUNK_W * CHUNK_H * CHUNK_D)
#define SEA_LEVEL 48

/* Maximum active chunk window (13x13 covers render radius up to 6) */
#define MAX_RENDER_RADIUS 6
#define WORLD_CHUNK_GRID 13
#define WORLD_MAX_CHUNKS (WORLD_CHUNK_GRID * WORLD_CHUNK_GRID)

/* Limits */
#define MAX_MOBS 64
#define MAX_PROJECTILES 64
#define MAX_DROPPED_ITEMS 128
#define MAX_PARTICLES 256
#define MAX_BLOCK_ENTITIES 256
#define MAX_TNT_PRIMED 32

typedef struct {
    float x, y, z;
} Vec3;

typedef struct {
    int32_t x, y, z;
} IVec3;

typedef struct {
    float m[16]; /* Column-major OpenGL matrix */
} Mat4;

typedef struct {
    float min_x, min_y, min_z;
    float max_x, max_y, max_z;
} AABB;

static inline float cz_clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline int cz_clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float cz_lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

static inline int32_t cz_floori(float v) {
    int32_t i = (int32_t)v;
    return v < (float)i ? i - 1 : i;
}

static inline int32_t cz_div_floor(int32_t a, int32_t b) {
    int32_t q = a / b;
    int32_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) q--;
    return q;
}

static inline int32_t cz_mod_pos(int32_t a, int32_t b) {
    int32_t r = a % b;
    return r < 0 ? r + b : r;
}

static inline Vec3 vec3_add(Vec3 a, Vec3 b) { return (Vec3){a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline Vec3 vec3_sub(Vec3 a, Vec3 b) { return (Vec3){a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline Vec3 vec3_scale(Vec3 a, float s) { return (Vec3){a.x * s, a.y * s, a.z * s}; }
static inline float vec3_dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline float vec3_len(Vec3 a) { return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); }
static inline float vec3_dist_sq(Vec3 a, Vec3 b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

static inline bool aabb_intersects(AABB a, AABB b) {
    return (a.min_x < b.max_x && a.max_x > b.min_x) &&
           (a.min_y < b.max_y && a.max_y > b.min_y) &&
           (a.min_z < b.max_z && a.max_z > b.min_z);
}

#endif /* CZ_CORE_TYPES_H */
