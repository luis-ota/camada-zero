#include "core/world_api.h"
#include <pthread.h>
#include <string.h>

static uint8_t opacity[256], emission[256];
static pthread_once_t lut_once = PTHREAD_ONCE_INIT;

static void init_lut(void) {
    blocks_init();
    for (int i = 0; i < BLOCK_COUNT; i++) {
        const BlockDef *d = block_get_def((BlockId)i);
        opacity[i] = d->light_opacity;
        emission[i] = d->light_emit;
    }
}

static inline int attenuate(int value, int cost) {
    return value > cost ? value - cost : 0;
}

static inline int cost_at(uint8_t id) {
    return opacity[id] ? opacity[id] : 1;
}

/* Independent worker-side flood. A cell is in the ring at most once; even
   a chunk full of emitters cannot truncate the wavefront. */
typedef struct {
    uint16_t cells[CHUNK_VOLUME];
    uint8_t queued[CHUNK_VOLUME / 8];
    unsigned head, tail;
} Flood;

static inline void push(Flood *q, int i) {
    uint8_t bit = (uint8_t)(1u << (i & 7));
    if (q->queued[i >> 3] & bit) return;
    q->queued[i >> 3] |= bit;
    q->cells[q->tail++ % CHUNK_VOLUME] = (uint16_t)i;
}

static inline void spread(Chunk *c, Flood *q, int i, int sky, int block) {
    int cost = cost_at(c->blocks[i]);
    int s = light_get_sky(c->light[i]), b = light_get_block(c->light[i]);
    if (sky - cost <= s && block - cost <= b) return;
    if (sky - cost > s) s = sky - cost;
    if (block - cost > b) b = block - cost;
    c->light[i] = light_pack(s, b);
    if (s > 1 || b > 1) push(q, i);
}

void lighting_compute_chunk(World *w, Chunk *c) {
    (void)w;
    if (!c) return;
    pthread_once(&lut_once, init_lut);
    Flood q;
    q.head = q.tail = 0;
    memset(q.queued, 0, sizeof(q.queued));
    int top = cz_clampi(c->max_y, 0, CHUNK_H - 1);
    int end = (top + 1) * 256;
    memset(c->light + end, 0xF0, CHUNK_VOLUME - end);

    /* Traverse contiguous slices, retaining vertical sun per column. */
    uint8_t sun[256], floor[256];
    memset(sun, 15, sizeof(sun));
    memset(floor, 0, sizeof(floor));
    for (int y = top; y >= 0; y--) {
        for (int col = 0; col < 256; col++) {
            int i = (y << 8) + col;
            uint8_t id = c->blocks[i];
            if (sun[col] == 15 && opacity[id]) floor[col] = (uint8_t)(y + 1);
            sun[col] = (uint8_t)attenuate(sun[col], opacity[id]);
            c->light[i] = light_pack(sun[col], emission[id]);
            if (emission[id] > 1 || (sun[col] > 1 && sun[col] < 15)) push(&q, i);
        }
    }
    /* Only full-sun cells alongside shade can brighten another column. */
    for (int col = 0; col < 256; col++) {
        int hi = floor[col];
        if ((col & 15) && floor[col - 1] > hi) hi = floor[col - 1];
        if ((col & 15) != 15 && floor[col + 1] > hi) hi = floor[col + 1];
        if (col >= 16 && floor[col - 16] > hi) hi = floor[col - 16];
        if (col < 240 && floor[col + 16] > hi) hi = floor[col + 16];
        for (int y = floor[col]; y < hi; y++) push(&q, (y << 8) + col);
    }
    while (q.head != q.tail) {
        int i = q.cells[q.head++ % CHUNK_VOLUME];
        q.queued[i >> 3] &= (uint8_t)~(1u << (i & 7));
        int s = light_get_sky(c->light[i]), b = light_get_block(c->light[i]);
        if (i & 15) spread(c, &q, i - 1, s, b);
        if ((i & 15) != 15) spread(c, &q, i + 1, s, b);
        if (i & 240) spread(c, &q, i - 16, s, b);
        if ((i & 240) != 240) spread(c, &q, i + 16, s, b);
        if (i >= 256) spread(c, &q, i - 256, s, b);
        if (i < CHUNK_VOLUME - 256) spread(c, &q, i + 256, s, b);
    }
    c->light_dirty = false;
}

/* Main-thread changes have at most 14 steps of lateral reach, so a 3x3
   neighborhood covers the entire wave, including a newly exposed shaft.
   Keep scratch off the handheld's small thread stacks. */
#define UPDATE_CELLS (9 * CHUNK_VOLUME)
typedef struct {
    Chunk *chunks[9];
    unsigned cells[UPDATE_CELLS];
    uint8_t queued[UPDATE_CELLS / 8];
    unsigned head, tail;
    unsigned stamp, valid[9][256];
    uint8_t direct[9][256][CHUNK_H];
} Update;

static Update update;

static void begin_update(World *w, Chunk *center) {
    pthread_once(&lut_once, init_lut);
    for (int i = 0; i < 9; i++)
        update.chunks[i] = world_get_chunk(w, center->cx + i % 3 - 1, center->cz + i / 3 - 1);
    update.head = update.tail = 0;
    if (++update.stamp == 0) {
        memset(update.valid, 0, sizeof(update.valid));
        update.stamp = 1;
    }
}

static inline void enqueue(int slot, int i) {
    unsigned key = slot * CHUNK_VOLUME + i;
    uint8_t bit = (uint8_t)(1u << (key & 7));
    if (update.queued[key >> 3] & bit) return;
    update.queued[key >> 3] |= bit;
    update.cells[update.tail++ % UPDATE_CELLS] = key;
}

static int direct_sky(int slot, int i) {
    int col = i & 255;
    uint8_t *values = update.direct[slot][col];
    if (update.valid[slot][col] != update.stamp) {
        update.valid[slot][col] = update.stamp;
        const Chunk *c = update.chunks[slot];
        int s = 15, y = c->max_y;
        memset(values + y + 1, 15, CHUNK_H - y - 1);
        for (; y >= 0 && s; y--) {
            s = attenuate(s, opacity[c->blocks[(y << 8) + col]]);
            values[y] = (uint8_t)s;
        }
        memset(values, 0, (size_t)(y + 1));
    }
    return values[i >> 8];
}

/* Relax from current neighbors, never from a stale queued light value.
   The intrinsic source is a lower bound even during removal. Each edge
   costs at least one, so unsupported cycles decay to zero. */
static void settle(void) {
    while (update.head != update.tail) {
        unsigned key = update.cells[update.head++ % UPDATE_CELLS];
        update.queued[key >> 3] &= (uint8_t)~(1u << (key & 7));
        int slot = key / CHUNK_VOLUME, i = key % CHUNK_VOLUME;
        Chunk *c = update.chunks[slot];
        int x = i & 15, z = (i >> 4) & 15, y = i >> 8;
        int ns[6] = {slot, slot, slot, slot, slot, slot};
        int ni[6] = {i - 1, i + 1, i - 16, i + 16, i - 256, i + 256};
        if (!x) { ns[0] = slot % 3 ? slot - 1 : -1; ni[0] += 16; }
        if (x == 15) { ns[1] = slot % 3 != 2 ? slot + 1 : -1; ni[1] -= 16; }
        if (!z) { ns[2] = slot >= 3 ? slot - 3 : -1; ni[2] += 256; }
        if (z == 15) { ns[3] = slot < 6 ? slot + 3 : -1; ni[3] -= 256; }
        if (!y) ns[4] = -1;
        if (y == CHUNK_H - 1) ns[5] = -1;

        uint8_t id = c->blocks[i];
        int cost = cost_at(id);
        int s = opacity[id] == 15 ? 0 : direct_sky(slot, i);
        int b = emission[id];
        for (int d = 0; d < 6; d++) {
            if (ns[d] < 0 || !update.chunks[ns[d]]) continue;
            uint8_t light = update.chunks[ns[d]]->light[ni[d]];
            int sky = light_get_sky(light) - cost, block = light_get_block(light) - cost;
            if (sky > s) s = sky;
            if (block > b) b = block;
        }
        uint8_t prev = c->light[i];
        if (prev == light_pack(s, b)) continue;
        c->light[i] = light_pack(s, b);
        c->section_dirty[y / SECTION_H] = 1;
        int os = light_get_sky(prev), ob = light_get_block(prev);
        for (int d = 0; d < 6; d++) {
            if (ns[d] < 0) continue;
            Chunk *n = update.chunks[ns[d]];
            if (!n) continue;
            int j = ni[d];
            n->section_dirty[j / (SECTION_H * 256)] = 1;
            int loss = cost_at(n->blocks[j]);
            int sky = light_get_sky(n->light[j]), block = light_get_block(n->light[j]);
            if (s - loss > sky || b - loss > block ||
                (s < os && sky && os - loss == sky) ||
                (b < ob && block && ob - loss == block)) enqueue(ns[d], j);
        }
    }
}

void lighting_update_at(World *w, int32_t x, int32_t y, int32_t z) {
    if (!w || (unsigned)y >= CHUNK_H) return;
    Chunk *c = world_get_chunk(w, cz_div_floor(x, CHUNK_W), cz_div_floor(z, CHUNK_D));
    if (!c) return;
    begin_update(w, c);
    int i = chunk_idx(cz_mod_pos(x, CHUNK_W), y, cz_mod_pos(z, CHUNK_D));
    enqueue(4, i);
    for (i -= 256; i >= 0 && opacity[c->blocks[i]] < 15; i -= 256) {
        if (direct_sky(4, i) != light_get_sky(c->light[i])) enqueue(4, i);
    }
    settle();
}

/* Called after publishing or detaching c, while its old light is still available. */
void lighting_sync_edges(World *w, Chunk *c, bool removing) {
    begin_update(w, c);
    static const int slots[4] = {3, 5, 1, 7};
    for (int d = 0; d < 4; d++) {
        int slot = slots[d];
        Chunk *n = update.chunks[slot];
        if (!n) continue;
        int top = (c->max_y > n->max_y ? c->max_y : n->max_y) + 14;
        if (top >= CHUNK_H) top = CHUNK_H - 1;
        for (int y = 0; y <= top; y++) {
            for (int k = 0; k < 16; k++) {
                int i = (y << 8) + (d < 2 ? k * 16 : k);
                int j = i + (d < 2 ? 15 : 240);
                if (d & 1) { int t = i; i = j; j = t; }
                uint8_t a = c->light[i], b = n->light[j];
                if (a == b) continue;
                int ds = light_get_sky(a) - light_get_sky(b);
                int db = light_get_block(a) - light_get_block(b);
                int cost = cost_at(n->blocks[j]);
                if (removing) {
                    if ((ds == cost && light_get_sky(b)) || (db == cost && light_get_block(b)))
                        enqueue(slot, j);
                } else {
                    if (ds > cost || db > cost) enqueue(slot, j);
                    cost = cost_at(c->blocks[i]);
                    if (-ds > cost || -db > cost) enqueue(4, i);
                }
            }
        }
    }
    settle();
}
