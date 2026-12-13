#include "core/gameplay_api.h"
#include <stddef.h>

static const CraftingRecipe g_recipes[] = {
    /* Basic 2x2 Hand Recipes */
    {"Oak Planks",       (ItemId)BLOCK_OAK_PLANKS,     4, false, 1, {{(ItemId)BLOCK_OAK_LOG, 1}}},
    {"Birch Planks",     (ItemId)BLOCK_BIRCH_PLANKS,   4, false, 1, {{(ItemId)BLOCK_BIRCH_LOG, 1}}},
    {"Spruce Planks",    (ItemId)BLOCK_SPRUCE_PLANKS,  4, false, 1, {{(ItemId)BLOCK_SPRUCE_LOG, 1}}},
    {"Sticks (Oak)",     ITEM_STICK,                   4, false, 1, {{(ItemId)BLOCK_OAK_PLANKS, 2}}},
    {"Sticks (Birch)",   ITEM_STICK,                   4, false, 1, {{(ItemId)BLOCK_BIRCH_PLANKS, 2}}},
    {"Sticks (Spruce)",  ITEM_STICK,                   4, false, 1, {{(ItemId)BLOCK_SPRUCE_PLANKS, 2}}},
    {"Crafting Table",   (ItemId)BLOCK_CRAFTING_TABLE, 1, false, 1, {{(ItemId)BLOCK_OAK_PLANKS, 4}}},
    {"Torch",            (ItemId)BLOCK_TORCH,          4, false, 2, {{ITEM_COAL, 1}, {ITEM_STICK, 1}}},
    {"Sandstone",        (ItemId)BLOCK_SANDSTONE,      1, false, 1, {{(ItemId)BLOCK_SAND, 4}}},
    {"Clay Block",       (ItemId)BLOCK_CLAY,           1, false, 1, {{ITEM_CLAY_BALL, 4}}},
    {"Brick Block",      (ItemId)BLOCK_BRICK,          1, false, 1, {{ITEM_BRICK_ITEM, 4}}},
    {"Coal (Unpack)",    ITEM_COAL,                    9, false, 1, {{(ItemId)BLOCK_COAL_BLOCK, 1}}},
    {"Iron (Unpack)",    ITEM_IRON_INGOT,              9, false, 1, {{(ItemId)BLOCK_IRON_BLOCK, 1}}},
    {"Gold (Unpack)",    ITEM_GOLD_INGOT,              9, false, 1, {{(ItemId)BLOCK_GOLD_BLOCK, 1}}},
    {"Diamond (Unpack)", ITEM_DIAMOND,                 9, false, 1, {{(ItemId)BLOCK_DIAMOND_BLOCK, 1}}},

    /* Utility & Building 3x3 Recipes */
    {"Furnace",          (ItemId)BLOCK_FURNACE,        1, true,  1, {{(ItemId)BLOCK_COBBLESTONE, 8}}},
    {"Chest",            (ItemId)BLOCK_CHEST,          1, true,  1, {{(ItemId)BLOCK_OAK_PLANKS, 8}}},
    {"Ladder",           (ItemId)BLOCK_LADDER,         3, true,  1, {{ITEM_STICK, 7}}},
    {"Wooden Door",      (ItemId)BLOCK_DOOR,           3, true,  1, {{(ItemId)BLOCK_OAK_PLANKS, 6}}},
    {"Bed",              (ItemId)BLOCK_BED,            1, true,  2, {{(ItemId)BLOCK_WOOL_WHITE, 3}, {(ItemId)BLOCK_OAK_PLANKS, 3}}},
    {"TNT",              (ItemId)BLOCK_TNT,            1, true,  2, {{ITEM_GUNPOWDER, 5}, {(ItemId)BLOCK_SAND, 4}}},
    {"Wood Slab",        (ItemId)BLOCK_WOOD_SLAB,      6, true,  1, {{(ItemId)BLOCK_OAK_PLANKS, 3}}},
    {"Stone Slab",       (ItemId)BLOCK_STONE_SLAB,     6, true,  1, {{(ItemId)BLOCK_STONE, 3}}},
    {"Coal Block",       (ItemId)BLOCK_COAL_BLOCK,     1, true,  1, {{ITEM_COAL, 9}}},
    {"Iron Block",       (ItemId)BLOCK_IRON_BLOCK,     1, true,  1, {{ITEM_IRON_INGOT, 9}}},
    {"Gold Block",       (ItemId)BLOCK_GOLD_BLOCK,     1, true,  1, {{ITEM_GOLD_INGOT, 9}}},
    {"Diamond Block",    (ItemId)BLOCK_DIAMOND_BLOCK,  1, true,  1, {{ITEM_DIAMOND, 9}}},
    {"Bread",            ITEM_BREAD,                   1, true,  1, {{ITEM_WHEAT_ITEM, 3}}},
    {"Bucket",           ITEM_BUCKET_EMPTY,            1, true,  1, {{ITEM_IRON_INGOT, 3}}},
    {"Bow",              ITEM_BOW,                     1, true,  2, {{ITEM_STICK, 3}, {ITEM_STRING, 3}}},
    {"Arrows",           ITEM_ARROW,                   4, true,  3, {{ITEM_FLINT, 1}, {ITEM_STICK, 1}, {ITEM_FEATHER, 1}}},

    /* Wooden Tools */
    {"Wood Pickaxe",     ITEM_WOOD_PICKAXE,            1, true,  2, {{(ItemId)BLOCK_OAK_PLANKS, 3}, {ITEM_STICK, 2}}},
    {"Wood Axe",         ITEM_WOOD_AXE,                1, true,  2, {{(ItemId)BLOCK_OAK_PLANKS, 3}, {ITEM_STICK, 2}}},
    {"Wood Shovel",      ITEM_WOOD_SHOVEL,             1, true,  2, {{(ItemId)BLOCK_OAK_PLANKS, 1}, {ITEM_STICK, 2}}},
    {"Wood Sword",       ITEM_WOOD_SWORD,              1, true,  2, {{(ItemId)BLOCK_OAK_PLANKS, 2}, {ITEM_STICK, 1}}},
    {"Wood Hoe",         ITEM_WOOD_HOE,                1, true,  2, {{(ItemId)BLOCK_OAK_PLANKS, 2}, {ITEM_STICK, 2}}},

    /* Stone Tools */
    {"Stone Pickaxe",    ITEM_STONE_PICKAXE,           1, true,  2, {{(ItemId)BLOCK_COBBLESTONE, 3}, {ITEM_STICK, 2}}},
    {"Stone Axe",        ITEM_STONE_AXE,               1, true,  2, {{(ItemId)BLOCK_COBBLESTONE, 3}, {ITEM_STICK, 2}}},
    {"Stone Shovel",     ITEM_STONE_SHOVEL,            1, true,  2, {{(ItemId)BLOCK_COBBLESTONE, 1}, {ITEM_STICK, 2}}},
    {"Stone Sword",      ITEM_STONE_SWORD,             1, true,  2, {{(ItemId)BLOCK_COBBLESTONE, 2}, {ITEM_STICK, 1}}},
    {"Stone Hoe",        ITEM_STONE_HOE,               1, true,  2, {{(ItemId)BLOCK_COBBLESTONE, 2}, {ITEM_STICK, 2}}},

    /* Iron Tools */
    {"Iron Pickaxe",     ITEM_IRON_PICKAXE,            1, true,  2, {{ITEM_IRON_INGOT, 3}, {ITEM_STICK, 2}}},
    {"Iron Axe",         ITEM_IRON_AXE,                1, true,  2, {{ITEM_IRON_INGOT, 3}, {ITEM_STICK, 2}}},
    {"Iron Shovel",      ITEM_IRON_SHOVEL,             1, true,  2, {{ITEM_IRON_INGOT, 1}, {ITEM_STICK, 2}}},
    {"Iron Sword",       ITEM_IRON_SWORD,              1, true,  2, {{ITEM_IRON_INGOT, 2}, {ITEM_STICK, 1}}},
    {"Iron Hoe",         ITEM_IRON_HOE,                1, true,  2, {{ITEM_IRON_INGOT, 2}, {ITEM_STICK, 2}}},

    /* Gold Tools */
    {"Gold Pickaxe",     ITEM_GOLD_PICKAXE,            1, true,  2, {{ITEM_GOLD_INGOT, 3}, {ITEM_STICK, 2}}},
    {"Gold Axe",         ITEM_GOLD_AXE,                1, true,  2, {{ITEM_GOLD_INGOT, 3}, {ITEM_STICK, 2}}},
    {"Gold Shovel",      ITEM_GOLD_SHOVEL,             1, true,  2, {{ITEM_GOLD_INGOT, 1}, {ITEM_STICK, 2}}},
    {"Gold Sword",       ITEM_GOLD_SWORD,              1, true,  2, {{ITEM_GOLD_INGOT, 2}, {ITEM_STICK, 1}}},
    {"Gold Hoe",         ITEM_GOLD_HOE,                1, true,  2, {{ITEM_GOLD_INGOT, 2}, {ITEM_STICK, 2}}},

    /* Diamond Tools */
    {"Diamond Pickaxe",  ITEM_DIAMOND_PICKAXE,         1, true,  2, {{ITEM_DIAMOND, 3}, {ITEM_STICK, 2}}},
    {"Diamond Axe",      ITEM_DIAMOND_AXE,             1, true,  2, {{ITEM_DIAMOND, 3}, {ITEM_STICK, 2}}},
    {"Diamond Shovel",   ITEM_DIAMOND_SHOVEL,          1, true,  2, {{ITEM_DIAMOND, 1}, {ITEM_STICK, 2}}},
    {"Diamond Sword",    ITEM_DIAMOND_SWORD,           1, true,  2, {{ITEM_DIAMOND, 2}, {ITEM_STICK, 1}}},
    {"Diamond Hoe",      ITEM_DIAMOND_HOE,             1, true,  2, {{ITEM_DIAMOND, 2}, {ITEM_STICK, 2}}},

    /* Leather Armor */
    {"Leather Helmet",     ITEM_LEATHER_HELMET,        1, true,  1, {{ITEM_LEATHER, 5}}},
    {"Leather Chestplate", ITEM_LEATHER_CHESTPLATE,    1, true,  1, {{ITEM_LEATHER, 8}}},
    {"Leather Leggings",   ITEM_LEATHER_LEGGINGS,      1, true,  1, {{ITEM_LEATHER, 7}}},
    {"Leather Boots",      ITEM_LEATHER_BOOTS,         1, true,  1, {{ITEM_LEATHER, 4}}},

    /* Iron Armor */
    {"Iron Helmet",        ITEM_IRON_HELMET,           1, true,  1, {{ITEM_IRON_INGOT, 5}}},
    {"Iron Chestplate",    ITEM_IRON_CHESTPLATE,       1, true,  1, {{ITEM_IRON_INGOT, 8}}},
    {"Iron Leggings",      ITEM_IRON_LEGGINGS,         1, true,  1, {{ITEM_IRON_INGOT, 7}}},
    {"Iron Boots",         ITEM_IRON_BOOTS,            1, true,  1, {{ITEM_IRON_INGOT, 4}}},

    /* Gold Armor */
    {"Gold Helmet",        ITEM_GOLD_HELMET,           1, true,  1, {{ITEM_GOLD_INGOT, 5}}},
    {"Gold Chestplate",    ITEM_GOLD_CHESTPLATE,       1, true,  1, {{ITEM_GOLD_INGOT, 8}}},
    {"Gold Leggings",      ITEM_GOLD_LEGGINGS,         1, true,  1, {{ITEM_GOLD_INGOT, 7}}},
    {"Gold Boots",         ITEM_GOLD_BOOTS,            1, true,  1, {{ITEM_GOLD_INGOT, 4}}},

    /* Diamond Armor */
    {"Diamond Helmet",     ITEM_DIAMOND_HELMET,        1, true,  1, {{ITEM_DIAMOND, 5}}},
    {"Diamond Chestplate", ITEM_DIAMOND_CHESTPLATE,    1, true,  1, {{ITEM_DIAMOND, 8}}},
    {"Diamond Leggings",   ITEM_DIAMOND_LEGGINGS,      1, true,  1, {{ITEM_DIAMOND, 7}}},
    {"Diamond Boots",      ITEM_DIAMOND_BOOTS,         1, true,  1, {{ITEM_DIAMOND, 4}}},

    /* Keep the original recipe indices stable. */
    {"Table (Birch)",    (ItemId)BLOCK_CRAFTING_TABLE, 1, false, 1, {{(ItemId)BLOCK_BIRCH_PLANKS, 4}}},
    {"Table (Spruce)",   (ItemId)BLOCK_CRAFTING_TABLE, 1, false, 1, {{(ItemId)BLOCK_SPRUCE_PLANKS, 4}}},
    {"Chest (Birch)",    (ItemId)BLOCK_CHEST,          1, true,  1, {{(ItemId)BLOCK_BIRCH_PLANKS, 8}}},
    {"Chest (Spruce)",   (ItemId)BLOCK_CHEST,          1, true,  1, {{(ItemId)BLOCK_SPRUCE_PLANKS, 8}}},
    {"Door (Birch)",     (ItemId)BLOCK_DOOR,           3, true,  1, {{(ItemId)BLOCK_BIRCH_PLANKS, 6}}},
    {"Door (Spruce)",    (ItemId)BLOCK_DOOR,           3, true,  1, {{(ItemId)BLOCK_SPRUCE_PLANKS, 6}}},
    {"Bed (Birch)",      (ItemId)BLOCK_BED,            1, true,  2, {{(ItemId)BLOCK_WOOL_WHITE, 3}, {(ItemId)BLOCK_BIRCH_PLANKS, 3}}},
    {"Bed (Spruce)",     (ItemId)BLOCK_BED,            1, true,  2, {{(ItemId)BLOCK_WOOL_WHITE, 3}, {(ItemId)BLOCK_SPRUCE_PLANKS, 3}}},

    /* Realm travel, masonry and lighting */
    {"Nether Gate",      (ItemId)BLOCK_NETHER_GATE,    1, true,  3, {{(ItemId)BLOCK_COBBLESTONE, 6}, {ITEM_REDSTONE, 2}, {ITEM_IRON_INGOT, 1}}},
    {"End Gate",         (ItemId)BLOCK_END_GATE,       1, true,  3, {{(ItemId)BLOCK_EMBER_ORE, 4}, {(ItemId)BLOCK_CINDERSTONE, 4}, {ITEM_REDSTONE, 1}}},
    {"Void Brick",       (ItemId)BLOCK_VOID_BRICK,     4, false, 2, {{(ItemId)BLOCK_CINDERSTONE, 2}, {(ItemId)BLOCK_ENDSTONE, 2}}},
    {"Glow Crystal",     (ItemId)BLOCK_GLOW_CRYSTAL,   4, true,  2, {{(ItemId)BLOCK_GLASS, 4}, {(ItemId)BLOCK_EMBER_ORE, 1}}},
    {"Crystal Torches",  (ItemId)BLOCK_TORCH,          8, false, 2, {{(ItemId)BLOCK_GLOW_CRYSTAL, 1}, {ITEM_STICK, 2}}}
};

static const int g_recipe_count = (int)(sizeof(g_recipes) / sizeof(g_recipes[0]));

void crafting_init(void) {
    /* Static table; no runtime allocation needed */
}

int crafting_get_recipe_count(void) {
    return g_recipe_count;
}

const CraftingRecipe *crafting_get_recipe(int index) {
    if (index < 0 || index >= g_recipe_count) return NULL;
    return &g_recipes[index];
}

static bool prepare_craft(const Inventory *inv, const CraftingRecipe *r, bool at_table,
                          Inventory *next) {
    if (!inv || !r || !r->num_ingredients || r->num_ingredients > MAX_RECIPE_INGREDIENTS)
        return false;
    if (r->requires_table && !at_table) return false;

    /* Ingredients may free slots needed for the output (e.g. three doors). */
    *next = *inv;
    for (uint8_t i = 0; i < r->num_ingredients; i++) {
        if (!inventory_remove_item(next, r->ingredients[i].item, r->ingredients[i].count)) return false;
    }
    return inventory_add_item(next, r->output_item, r->output_count, 0);
}

bool crafting_can_craft(const Inventory *inv, const CraftingRecipe *r, bool at_table) {
    Inventory next;
    return prepare_craft(inv, r, at_table, &next);
}

bool crafting_execute(Inventory *inv, const CraftingRecipe *r, bool at_table) {
    Inventory next;
    if (!prepare_craft(inv, r, at_table, &next)) return false;
    *inv = next;
    return true;
}
