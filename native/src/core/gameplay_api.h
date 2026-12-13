#ifndef CZ_CORE_GAMEPLAY_API_H
#define CZ_CORE_GAMEPLAY_API_H

#include "types.h"
#include "blocks.h"
#include "world_api.h"

typedef enum {
    GAMEMODE_SURVIVAL = 0,
    GAMEMODE_CREATIVE
} GameMode;

typedef enum {
    DIFF_PEACEFUL = 0,
    DIFF_NORMAL,
    DIFF_HARD
} Difficulty;

#define HOTBAR_SLOTS 9
#define BACKPACK_SLOTS 27
#define INV_TOTAL_SLOTS (HOTBAR_SLOTS + BACKPACK_SLOTS) /* 36 */
#define ARMOR_SLOTS 4 /* 0=helmet, 1=chest, 2=legs, 3=boots */

typedef struct {
    ItemStack slots[INV_TOTAL_SLOTS];
    ItemStack armor[ARMOR_SLOTS];
    int selected_hotbar; /* 0..8 */
} Inventory;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    ItemStack stack;
    float age;
    float pickup_delay;
    bool active;
} DroppedItem;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float fuse; /* Seconds until explosion */
    bool active;
} PrimedTNT;

typedef struct {
    bool hit;
    int32_t bx, by, bz;       /* Hit block coordinates */
    int32_t nx, ny, nz;       /* Hit face normal */
    float dist;
    BlockId block;
} RaycastHit;

typedef struct {
    float x, y, z;
    float vx, vy, vz;
    float yaw, pitch;
    float eye_height;

    bool on_ground;
    bool in_water;
    bool in_lava;
    bool head_underwater;
    bool sprinting;
    bool sneaking;
    bool flying;
    float fall_distance;
    float step_dist;

    /* Survival stats */
    float health;             /* 0..20 */
    float max_health;         /* 20 */
    float hunger;             /* 0..20 */
    float saturation;         /* 0..20 */
    float exhaustion;
    float air;                /* 0..10 seconds */
    float invuln_timer;       /* Post-hit invulnerability */
    float hurt_flash;         /* Red vignette flash timer */
    float regen_timer;
    float burn_timer;
    int xp_level;
    float xp_progress;        /* 0.0 .. 1.0 */
    int total_xp;

    /* Respawn point */
    float spawn_x, spawn_y, spawn_z;

    /* Block breaking & tool animation */
    bool breaking;
    int32_t break_x, break_y, break_z;
    float break_progress;     /* 0.0 .. 1.0 */
    float break_time_needed;
    float swing_timer;        /* First-person arm swing animation */
    float eat_timer;
    float bow_charge;
    float place_cooldown;
    bool use_consumed;
    float attack_cooldown;

    /* Double-tap A for creative fly */
    float fly_tap_timer;

    RaycastHit target;
    Inventory inv;
    bool dead;
} Player;

/* Recipe definition for gamepad-friendly 2x2 / 3x3 crafting */
#define MAX_RECIPE_INGREDIENTS 4
typedef struct {
    ItemId item;
    uint8_t count;
} RecipeIngredient;

typedef struct {
    const char *name;
    ItemId output_item;
    uint8_t output_count;
    bool requires_table; /* false = 2x2 hand craft, true = 3x3 crafting table */
    uint8_t num_ingredients;
    RecipeIngredient ingredients[MAX_RECIPE_INGREDIENTS];
} CraftingRecipe;

struct GameState;

/* Player physics & survival (gameplay/player.c) */
void player_init(Player *p, float x, float y, float z, GameMode mode);
void player_update(struct GameState *gs, float dt);
void player_damage(struct GameState *gs, float amount, float kb_x, float kb_y, float kb_z);
void player_heal(Player *p, float amount);
void player_add_xp(Player *p, int xp);
int player_get_armor_defense(const Player *p);
void player_respawn(struct GameState *gs);

/* Raycast & block interaction (gameplay/raycast.c) */
RaycastHit raycast_world(const World *w, Vec3 origin, Vec3 dir, float max_dist);
RaycastHit raycast_solid(const World *w, Vec3 origin, Vec3 dir, float reach);
void gameplay_update_interaction(struct GameState *gs, float dt);

/* Inventory & dropped items (gameplay/inventory.c) */
void inventory_init_starter(Inventory *inv, GameMode mode);
/* Add/remove are all-or-nothing, including multi-slot operations. */
bool inventory_add_item(Inventory *inv, ItemId id, uint8_t count, uint16_t durability);
bool inventory_remove_item(Inventory *inv, ItemId id, uint8_t count);
int inventory_count_item(const Inventory *inv, ItemId id);
ItemStack *inventory_get_held(Inventory *inv);
void inventory_damage_held_tool(Inventory *inv);
/* Menu indices: chest slots or furnace input/fuel/output, then inventory.
 * Quick move transfers to the opposite side, leaving overflow at the source. */
bool container_move(BlockEntity *be, Inventory *inv, int from, int to);
bool container_quick_move(BlockEntity *be, Inventory *inv, int from);
void dropped_items_spawn(struct GameState *gs, float x, float y, float z, ItemStack stack);
void dropped_items_update(struct GameState *gs, float dt);

/* Crafting (gameplay/crafting.c) */
void crafting_init(void);
int crafting_get_recipe_count(void);
const CraftingRecipe *crafting_get_recipe(int index);
bool crafting_can_craft(const Inventory *inv, const CraftingRecipe *r, bool at_table);
bool crafting_execute(Inventory *inv, const CraftingRecipe *r, bool at_table);

/* World dynamics: furnace, chest, bed, TNT, farming, buckets (gameplay/dynamics.c) */
void dynamics_update(struct GameState *gs, float dt);
void furnaces_update(struct GameState *gs, float dt);
void dynamics_ignite_tnt(struct GameState *gs, int32_t x, int32_t y, int32_t z, float fuse_sec);
void dynamics_explode(struct GameState *gs, float x, float y, float z, float radius);
bool dynamics_try_interact_block(struct GameState *gs, int32_t x, int32_t y, int32_t z);
ItemId furnace_get_smelt_result(ItemId input);

#endif /* CZ_CORE_GAMEPLAY_API_H */
