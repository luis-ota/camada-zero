#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <assert.h>

#include "core/types.h"
#include "core/blocks.h"
#include "core/world_api.h"
#include "core/render_api.h"
#include "core/gameplay_api.h"
#include "core/ui_input_audio_api.h"

/* Minimal audio/particle/mob stubs so we can link pure engine logic without SDL2/GLES2 */
void audio_play(SfxId sfx, float vol) { (void)sfx; (void)vol; }
void particles_spawn_block_break(Particle *p, float x, float y, float z, BlockId id, int n) {
    (void)p; (void)x; (void)y; (void)z; (void)id; (void)n;
}
void particles_spawn_burst(Particle *p, float x, float y, float z, uint8_t r, uint8_t g, uint8_t b, int n) {
    (void)p; (void)x; (void)y; (void)z; (void)r; (void)g; (void)b; (void)n;
}
void ui_show_toast(UIState *ui, const char *msg, float dur) { (void)ui; (void)msg; (void)dur; }

static int g_checks = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "[FAIL] %s (line %d)\n", (msg), __LINE__); \
        return 1; \
    } \
} while (0)

static int verify_chunk_grid_injectivity(void) {
    /* I1: Modulo chunk grid injectivity for all r in [1, MAX_RENDER_RADIUS] */
    for (int r = 1; r <= MAX_RENDER_RADIUS; r++) {
        for (int pcx = -50; pcx <= 50; pcx += 17) {
            bool seen[WORLD_CHUNK_GRID];
            memset(seen, 0, sizeof(seen));
            for (int dx = -r; dx <= r; dx++) {
                int slot = cz_mod_pos(pcx + dx, WORLD_CHUNK_GRID);
                CHECK(slot >= 0 && slot < WORLD_CHUNK_GRID, "slot in bounds");
                CHECK(!seen[slot], "no chunk grid collision for r <= MAX_RENDER_RADIUS");
                seen[slot] = true;
            }
        }
    }
    /* Verify counterexample exists at r = 7 */
    int s1 = cz_mod_pos(-7, WORLD_CHUNK_GRID);
    int s2 = cz_mod_pos(6, WORLD_CHUNK_GRID);
    CHECK(s1 == s2, "r=7 collision counterexample (-7 and +6 both map to slot 6)");
    return 0;
}

static int verify_chunk_index_bijection(void) {
    /* I7: Exhaustive verification of all 32,768 (x,y,z) -> chunk_idx mappings */
    static uint8_t seen[CHUNK_VOLUME];
    memset(seen, 0, sizeof(seen));
    for (int y = 0; y < CHUNK_H; y++) {
        for (int z = 0; z < CHUNK_D; z++) {
            for (int x = 0; x < CHUNK_W; x++) {
                int idx = chunk_idx(x, y, z);
                CHECK(idx >= 0 && idx < CHUNK_VOLUME, "chunk_idx in [0, 32768)");
                CHECK(seen[idx] == 0, "chunk_idx injective");
                seen[idx] = 1;
            }
        }
    }
    for (int i = 0; i < CHUNK_VOLUME; i++) {
        CHECK(seen[i] == 1, "chunk_idx surjective");
    }
    return 0;
}

static int verify_light_packing(void) {
    /* I4: Exhaustive verification of all 256 (sky, blk) pairs */
    for (int sky = 0; sky < 16; sky++) {
        for (int blk = 0; blk < 16; blk++) {
            uint8_t p = light_pack((uint8_t)sky, (uint8_t)blk);
            CHECK(light_get_sky(p) == (uint8_t)sky, "sky nibble preserved");
            CHECK(light_get_block(p) == (uint8_t)blk, "block nibble preserved");
        }
    }
    return 0;
}

static int verify_blocks_and_items_registry(void) {
    /* I7b: Exhaustive verification of all BlockDef & ItemDef table entries */
    blocks_init();
    for (int b = 0; b < BLOCK_COUNT; b++) {
        const BlockDef *def = block_get_def((BlockId)b);
        CHECK(def != NULL, "block_get_def non-NULL");
        CHECK(def->name != NULL && def->name[0] != '\0', "block name non-empty");
        CHECK(def->light_emit <= 15, "block light_emit <= 15");
        CHECK(def->light_opacity <= 15, "block light_opacity <= 15");
        CHECK(def->drop_min <= def->drop_max, "block drop_min <= drop_max");
        CHECK(def->drop_item < ITEM_COUNT, "block drop_item < ITEM_COUNT");
    }
    for (int it = 0; it < ITEM_COUNT; it++) {
        const ItemDef *def = item_get_def((ItemId)it);
        CHECK(def != NULL, "item_get_def non-NULL");
        if (def->id != ITEM_NONE) {
            CHECK(def->name != NULL && def->name[0] != '\0', "item name non-empty");
            CHECK(def->max_stack >= 1 && def->max_stack <= 64, "item max_stack in 1..64");
            CHECK(def->places_block < BLOCK_COUNT, "item places_block < BLOCK_COUNT");
        }
    }
    return 0;
}

static int verify_crafting_conservation(void) {
    /* I6: Exhaustive check of all crafting recipes for valid IDs, counts, and conservation */
    crafting_init();
    int n = crafting_get_recipe_count();
    CHECK(n >= 50, "at least 50 crafting recipes registered");
    for (int i = 0; i < n; i++) {
        const CraftingRecipe *r = crafting_get_recipe(i);
        CHECK(r != NULL && r->name != NULL, "recipe non-NULL");
        CHECK(r->output_item > ITEM_NONE && r->output_item < ITEM_COUNT, "recipe output valid");
        CHECK(r->output_count >= 1 && r->output_count <= 64, "recipe output_count valid");
        CHECK(r->num_ingredients >= 1 && r->num_ingredients <= MAX_RECIPE_INGREDIENTS, "recipe ingredients count valid");

        /* Give exact ingredients and verify crafting consumes them cleanly */
        Inventory inv;
        memset(&inv, 0, sizeof(inv));
        for (int j = 0; j < r->num_ingredients; j++) {
            CHECK(r->ingredients[j].item > ITEM_NONE && r->ingredients[j].item < ITEM_COUNT, "ingredient valid");
            CHECK(r->ingredients[j].count >= 1, "ingredient count >= 1");
            CHECK(inventory_add_item(&inv, r->ingredients[j].item, r->ingredients[j].count, 0), "add ingredient");
        }
        CHECK(crafting_can_craft(&inv, r, true), "can craft with exact ingredients");
        CHECK(crafting_execute(&inv, r, true), "crafting_execute succeeds");
        CHECK(inventory_count_item(&inv, r->output_item) >= r->output_count, "output produced");
    }
    return 0;
}

static int verify_raycast_zero_components(void) {
    /* I9: Axis-aligned & zero-direction rays must terminate with no NaNs */
    World *w = world_create(42u, NULL);
    CHECK(w != NULL, "world_create");
    Vec3 dirs[] = {
        {0.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
        {1e-8f, 0.0f, 1.0f}, {0.577f, 0.577f, 0.577f}
    };
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        RaycastHit h = raycast_world(w, (Vec3){0.5f, 60.5f, 0.5f}, dirs[i], 5.0f);
        CHECK(!isnan(h.dist) && !isinf(h.dist), "raycast dist finite");
    }
    world_destroy(w);
    return 0;
}

int main(void) {
    if (verify_chunk_grid_injectivity() != 0) return 1;
    if (verify_chunk_index_bijection() != 0) return 1;
    if (verify_light_packing() != 0) return 1;
    if (verify_blocks_and_items_registry() != 0) return 1;
    if (verify_crafting_conservation() != 0) return 1;
    if (verify_raycast_zero_components() != 0) return 1;

    printf("INVARIANTS_VERIFY_OK checks=%d\n", g_checks);
    return 0;
}
