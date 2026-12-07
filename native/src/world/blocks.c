#include "core/blocks.h"
#include <string.h>

static BlockDef g_block_defs[BLOCK_COUNT];
static ItemDef g_item_defs[ITEM_COUNT];
static bool g_initialized = false;

static void set_block_cube(BlockId id, const char *name,
                           uint8_t top, uint8_t side, uint8_t bot,
                           float hardness, ToolType tool, ToolTier min_tier,
                           ItemId drop, uint8_t dmin, uint8_t dmax) {
    BlockDef *b = &g_block_defs[id];
    b->id = id;
    b->name = name;
    b->tile_top = top;
    b->tile_side = side;
    b->tile_bottom = bot;
    b->tile_front = side;
    b->shape = RENDER_SHAPE_CUBE;
    b->opaque = true;
    b->solid = true;
    b->transparent = false;
    b->fluid = false;
    b->gravity = false;
    b->flammable = false;
    b->replaceable = false;
    b->light_emit = 0;
    b->light_opacity = 15;
    b->hardness = hardness;
    b->preferred_tool = tool;
    b->min_tier = min_tier;
    b->drop_item = drop;
    b->drop_min = dmin;
    b->drop_max = dmax;
}

static void set_item(ItemId id, const char *name, uint8_t max_stack, uint8_t tile,
                     BlockId places, uint16_t fuel_ticks) {
    ItemDef *it = &g_item_defs[id];
    it->id = id;
    it->name = name;
    it->max_stack = max_stack;
    it->icon_tile = tile;
    it->places_block = places;
    it->fuel_ticks = fuel_ticks;
}

static void set_food(ItemId id, const char *name, uint8_t tile,
                     uint8_t hunger, float saturation) {
    ItemDef *it = &g_item_defs[id];
    it->id = id;
    it->name = name;
    it->max_stack = 64;
    it->icon_tile = tile;
    it->places_block = BLOCK_AIR;
    it->food_hunger = hunger;
    it->food_saturation = saturation;
}

static void set_tool(ItemId id, const char *name, uint8_t tile,
                     ToolType type, ToolTier tier, uint16_t dur,
                     float dmg, float speed, uint16_t fuel_ticks) {
    ItemDef *it = &g_item_defs[id];
    it->id = id;
    it->name = name;
    it->max_stack = 1;
    it->icon_tile = tile;
    it->places_block = BLOCK_AIR;
    it->tool_type = type;
    it->tool_tier = tier;
    it->max_durability = dur;
    it->attack_damage = dmg;
    it->mining_speed = speed;
    it->fuel_ticks = fuel_ticks;
}

static void set_armor(ItemId id, const char *name, uint8_t tile,
                      ArmorSlot slot, uint16_t dur, uint8_t defense) {
    ItemDef *it = &g_item_defs[id];
    it->id = id;
    it->name = name;
    it->max_stack = 1;
    it->icon_tile = tile;
    it->places_block = BLOCK_AIR;
    it->armor_slot = slot;
    it->max_durability = dur;
    it->armor_defense = defense;
}

void blocks_init(void) {
    if (g_initialized) return;
    g_initialized = true;

    memset(g_block_defs, 0, sizeof(g_block_defs));
    memset(g_item_defs, 0, sizeof(g_item_defs));

    /* Air */
    g_block_defs[BLOCK_AIR].id = BLOCK_AIR;
    g_block_defs[BLOCK_AIR].name = "Air";
    g_block_defs[BLOCK_AIR].opaque = false;
    g_block_defs[BLOCK_AIR].solid = false;
    g_block_defs[BLOCK_AIR].transparent = true;
    g_block_defs[BLOCK_AIR].replaceable = true;
    g_block_defs[BLOCK_AIR].light_opacity = 0;
    g_block_defs[BLOCK_AIR].hardness = 0.0f;

    /* Natural terrain blocks */
    set_block_cube(BLOCK_GRASS, "Grass Block", 1, 2, 3, 0.6f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_DIRT, 1, 1);
    set_block_cube(BLOCK_DIRT, "Dirt", 3, 3, 3, 0.5f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_DIRT, 1, 1);
    set_block_cube(BLOCK_STONE, "Stone", 4, 4, 4, 1.5f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_COBBLESTONE, 1, 1);
    set_block_cube(BLOCK_COBBLESTONE, "Cobblestone", 5, 5, 5, 2.0f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_COBBLESTONE, 1, 1);
    set_block_cube(BLOCK_BEDROCK, "Bedrock", 6, 6, 6, -1.0f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);

    set_block_cube(BLOCK_SAND, "Sand", 7, 7, 7, 0.5f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_SAND, 1, 1);
    g_block_defs[BLOCK_SAND].gravity = true;

    set_block_cube(BLOCK_GRAVEL, "Gravel", 8, 8, 8, 0.6f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_GRAVEL, 1, 1);
    g_block_defs[BLOCK_GRAVEL].gravity = true;

    set_block_cube(BLOCK_SANDSTONE, "Sandstone", 9, 10, 11, 0.8f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_SANDSTONE, 1, 1);
    set_block_cube(BLOCK_CLAY, "Clay", 12, 12, 12, 0.6f, TOOL_SHOVEL, TIER_HAND, ITEM_CLAY_BALL, 4, 4);
    set_block_cube(BLOCK_MOSSY_COBBLE, "Mossy Cobblestone", 13, 13, 13, 2.0f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_MOSSY_COBBLE, 1, 1);

    /* Wood & Foliage */
    set_block_cube(BLOCK_OAK_LOG, "Oak Log", 16, 17, 16, 2.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_OAK_LOG, 1, 1);
    g_block_defs[BLOCK_OAK_LOG].flammable = true;

    set_block_cube(BLOCK_BIRCH_LOG, "Birch Log", 18, 19, 18, 2.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_BIRCH_LOG, 1, 1);
    g_block_defs[BLOCK_BIRCH_LOG].flammable = true;

    set_block_cube(BLOCK_SPRUCE_LOG, "Spruce Log", 20, 21, 20, 2.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_SPRUCE_LOG, 1, 1);
    g_block_defs[BLOCK_SPRUCE_LOG].flammable = true;

    set_block_cube(BLOCK_OAK_PLANKS, "Oak Planks", 22, 22, 22, 2.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_OAK_PLANKS, 1, 1);
    g_block_defs[BLOCK_OAK_PLANKS].flammable = true;

    set_block_cube(BLOCK_BIRCH_PLANKS, "Birch Planks", 23, 23, 23, 2.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_BIRCH_PLANKS, 1, 1);
    g_block_defs[BLOCK_BIRCH_PLANKS].flammable = true;

    set_block_cube(BLOCK_SPRUCE_PLANKS, "Spruce Planks", 24, 24, 24, 2.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_SPRUCE_PLANKS, 1, 1);
    g_block_defs[BLOCK_SPRUCE_PLANKS].flammable = true;

    set_block_cube(BLOCK_OAK_LEAVES, "Oak Leaves", 25, 25, 25, 0.2f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    g_block_defs[BLOCK_OAK_LEAVES].opaque = false;
    g_block_defs[BLOCK_OAK_LEAVES].transparent = true;
    g_block_defs[BLOCK_OAK_LEAVES].flammable = true;
    g_block_defs[BLOCK_OAK_LEAVES].light_opacity = 1;

    set_block_cube(BLOCK_BIRCH_LEAVES, "Birch Leaves", 26, 26, 26, 0.2f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    g_block_defs[BLOCK_BIRCH_LEAVES].opaque = false;
    g_block_defs[BLOCK_BIRCH_LEAVES].transparent = true;
    g_block_defs[BLOCK_BIRCH_LEAVES].flammable = true;
    g_block_defs[BLOCK_BIRCH_LEAVES].light_opacity = 1;

    set_block_cube(BLOCK_SPRUCE_LEAVES, "Spruce Leaves", 27, 27, 27, 0.2f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    g_block_defs[BLOCK_SPRUCE_LEAVES].opaque = false;
    g_block_defs[BLOCK_SPRUCE_LEAVES].transparent = true;
    g_block_defs[BLOCK_SPRUCE_LEAVES].flammable = true;
    g_block_defs[BLOCK_SPRUCE_LEAVES].light_opacity = 1;

    /* Glass & Bricks */
    set_block_cube(BLOCK_GLASS, "Glass", 42, 42, 42, 0.3f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    g_block_defs[BLOCK_GLASS].opaque = false;
    g_block_defs[BLOCK_GLASS].transparent = true;
    g_block_defs[BLOCK_GLASS].light_opacity = 0;

    set_block_cube(BLOCK_BRICK, "Bricks", 43, 43, 43, 2.0f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_BRICK, 1, 1);

    /* Ores & Mineral Blocks */
    set_block_cube(BLOCK_COAL_ORE, "Coal Ore", 32, 32, 32, 3.0f, TOOL_PICKAXE, TIER_WOOD, ITEM_COAL, 1, 1);
    set_block_cube(BLOCK_IRON_ORE, "Iron Ore", 33, 33, 33, 3.0f, TOOL_PICKAXE, TIER_STONE, (ItemId)BLOCK_IRON_ORE, 1, 1);
    set_block_cube(BLOCK_GOLD_ORE, "Gold Ore", 34, 34, 34, 3.0f, TOOL_PICKAXE, TIER_IRON, (ItemId)BLOCK_GOLD_ORE, 1, 1);
    set_block_cube(BLOCK_DIAMOND_ORE, "Diamond Ore", 35, 35, 35, 3.0f, TOOL_PICKAXE, TIER_IRON, ITEM_DIAMOND, 1, 1);
    set_block_cube(BLOCK_REDSTONE_ORE, "Redstone Ore", 36, 36, 36, 3.0f, TOOL_PICKAXE, TIER_IRON, ITEM_REDSTONE, 4, 5);
    set_block_cube(BLOCK_LAPIS_ORE, "Lapis Lazuli Ore", 37, 37, 37, 3.0f, TOOL_PICKAXE, TIER_STONE, ITEM_LAPIS, 4, 8);

    set_block_cube(BLOCK_COAL_BLOCK, "Block of Coal", 38, 38, 38, 5.0f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_COAL_BLOCK, 1, 1);
    set_block_cube(BLOCK_IRON_BLOCK, "Block of Iron", 39, 39, 39, 5.0f, TOOL_PICKAXE, TIER_STONE, (ItemId)BLOCK_IRON_BLOCK, 1, 1);
    set_block_cube(BLOCK_GOLD_BLOCK, "Block of Gold", 40, 40, 40, 3.0f, TOOL_PICKAXE, TIER_IRON, (ItemId)BLOCK_GOLD_BLOCK, 1, 1);
    set_block_cube(BLOCK_DIAMOND_BLOCK, "Block of Diamond", 41, 41, 41, 5.0f, TOOL_PICKAXE, TIER_IRON, (ItemId)BLOCK_DIAMOND_BLOCK, 1, 1);

    /* Utility & Functional Blocks */
    set_block_cube(BLOCK_CRAFTING_TABLE, "Crafting Table", 48, 49, 22, 2.5f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_CRAFTING_TABLE, 1, 1);
    g_block_defs[BLOCK_CRAFTING_TABLE].flammable = true;

    set_block_cube(BLOCK_FURNACE, "Furnace", 52, 52, 52, 3.5f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_FURNACE, 1, 1);
    g_block_defs[BLOCK_FURNACE].tile_front = 50;

    set_block_cube(BLOCK_FURNACE_LIT, "Lit Furnace", 52, 52, 52, 3.5f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_FURNACE, 1, 1);
    g_block_defs[BLOCK_FURNACE_LIT].tile_front = 51;
    g_block_defs[BLOCK_FURNACE_LIT].light_emit = 13;

    set_block_cube(BLOCK_CHEST, "Chest", 54, 54, 54, 2.5f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_CHEST, 1, 1);
    g_block_defs[BLOCK_CHEST].tile_front = 53;
    g_block_defs[BLOCK_CHEST].flammable = true;

    set_block_cube(BLOCK_TORCH, "Torch", 55, 55, 55, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_TORCH, 1, 1);
    g_block_defs[BLOCK_TORCH].shape = RENDER_SHAPE_TORCH;
    g_block_defs[BLOCK_TORCH].opaque = false;
    g_block_defs[BLOCK_TORCH].solid = false;
    g_block_defs[BLOCK_TORCH].transparent = true;
    g_block_defs[BLOCK_TORCH].light_emit = 14;
    g_block_defs[BLOCK_TORCH].light_opacity = 0;

    set_block_cube(BLOCK_GLOWSTONE, "Glowstone", 44, 44, 44, 0.3f, TOOL_PICKAXE, TIER_HAND, (ItemId)BLOCK_GLOWSTONE, 1, 1);
    g_block_defs[BLOCK_GLOWSTONE].light_emit = 15;

    set_block_cube(BLOCK_OBSIDIAN, "Obsidian", 14, 14, 14, 25.0f, TOOL_PICKAXE, TIER_DIAMOND, (ItemId)BLOCK_OBSIDIAN, 1, 1);

    set_block_cube(BLOCK_TNT, "TNT", 56, 57, 56, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_TNT, 1, 1);
    g_block_defs[BLOCK_TNT].flammable = true;

    /* Fluids */
    set_block_cube(BLOCK_WATER, "Water", 58, 58, 58, -1.0f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    g_block_defs[BLOCK_WATER].shape = RENDER_SHAPE_FLUID;
    g_block_defs[BLOCK_WATER].opaque = false;
    g_block_defs[BLOCK_WATER].solid = false;
    g_block_defs[BLOCK_WATER].transparent = true;
    g_block_defs[BLOCK_WATER].fluid = true;
    g_block_defs[BLOCK_WATER].replaceable = true;
    g_block_defs[BLOCK_WATER].light_opacity = 2;

    set_block_cube(BLOCK_LAVA, "Lava", 59, 59, 59, -1.0f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    g_block_defs[BLOCK_LAVA].shape = RENDER_SHAPE_FLUID;
    g_block_defs[BLOCK_LAVA].opaque = false;
    g_block_defs[BLOCK_LAVA].solid = false;
    g_block_defs[BLOCK_LAVA].transparent = true;
    g_block_defs[BLOCK_LAVA].fluid = true;
    g_block_defs[BLOCK_LAVA].replaceable = true;
    g_block_defs[BLOCK_LAVA].light_emit = 15;
    g_block_defs[BLOCK_LAVA].light_opacity = 1;

    /* Snow & Ice */
    set_block_cube(BLOCK_SNOW_BLOCK, "Snow Block", 15, 15, 15, 0.2f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_SNOW_BLOCK, 1, 1);

    set_block_cube(BLOCK_SNOW_LAYER, "Snow Layer", 15, 15, 15, 0.1f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_SNOW_LAYER, 1, 1);
    g_block_defs[BLOCK_SNOW_LAYER].shape = RENDER_SHAPE_SNOW_LAYER;
    g_block_defs[BLOCK_SNOW_LAYER].opaque = false;
    g_block_defs[BLOCK_SNOW_LAYER].solid = false;
    g_block_defs[BLOCK_SNOW_LAYER].transparent = true;
    g_block_defs[BLOCK_SNOW_LAYER].replaceable = true;
    g_block_defs[BLOCK_SNOW_LAYER].light_opacity = 0;

    set_block_cube(BLOCK_ICE, "Ice", 45, 45, 45, 0.5f, TOOL_PICKAXE, TIER_HAND, ITEM_NONE, 0, 0);
    g_block_defs[BLOCK_ICE].opaque = false;
    g_block_defs[BLOCK_ICE].transparent = true;
    g_block_defs[BLOCK_ICE].light_opacity = 2;

    /* Wool */
    set_block_cube(BLOCK_WOOL_WHITE, "White Wool", 64, 64, 64, 0.8f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_WOOL_WHITE, 1, 1);
    g_block_defs[BLOCK_WOOL_WHITE].flammable = true;
    set_block_cube(BLOCK_WOOL_RED, "Red Wool", 65, 65, 65, 0.8f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_WOOL_RED, 1, 1);
    g_block_defs[BLOCK_WOOL_RED].flammable = true;
    set_block_cube(BLOCK_WOOL_BLUE, "Blue Wool", 66, 66, 66, 0.8f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_WOOL_BLUE, 1, 1);
    g_block_defs[BLOCK_WOOL_BLUE].flammable = true;
    set_block_cube(BLOCK_WOOL_GREEN, "Green Wool", 67, 67, 67, 0.8f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_WOOL_GREEN, 1, 1);
    g_block_defs[BLOCK_WOOL_GREEN].flammable = true;
    set_block_cube(BLOCK_WOOL_YELLOW, "Yellow Wool", 68, 68, 68, 0.8f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_WOOL_YELLOW, 1, 1);
    g_block_defs[BLOCK_WOOL_YELLOW].flammable = true;

    /* Farming & Misc */
    set_block_cube(BLOCK_FARMLAND, "Farmland", 60, 3, 3, 0.6f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_DIRT, 1, 1);

    set_block_cube(BLOCK_WHEAT, "Wheat Crops", 61, 61, 61, 0.05f, TOOL_NONE, TIER_HAND, ITEM_WHEAT_ITEM, 1, 1);
    g_block_defs[BLOCK_WHEAT].shape = RENDER_SHAPE_CROSS;
    g_block_defs[BLOCK_WHEAT].opaque = false;
    g_block_defs[BLOCK_WHEAT].solid = false;
    g_block_defs[BLOCK_WHEAT].transparent = true;
    g_block_defs[BLOCK_WHEAT].light_opacity = 0;

    set_block_cube(BLOCK_BED, "Bed", 69, 70, 22, 0.2f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_BED, 1, 1);
    g_block_defs[BLOCK_BED].shape = RENDER_SHAPE_BED;
    g_block_defs[BLOCK_BED].opaque = false;
    g_block_defs[BLOCK_BED].transparent = true;
    g_block_defs[BLOCK_BED].flammable = true;
    g_block_defs[BLOCK_BED].light_opacity = 0;

    set_block_cube(BLOCK_LADDER, "Ladder", 62, 62, 62, 0.4f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_LADDER, 1, 1);
    g_block_defs[BLOCK_LADDER].shape = RENDER_SHAPE_LADDER;
    g_block_defs[BLOCK_LADDER].opaque = false;
    g_block_defs[BLOCK_LADDER].solid = false;
    g_block_defs[BLOCK_LADDER].transparent = true;
    g_block_defs[BLOCK_LADDER].flammable = true;
    g_block_defs[BLOCK_LADDER].light_opacity = 0;

    set_block_cube(BLOCK_DOOR, "Oak Door", 63, 63, 63, 3.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_DOOR, 1, 1);
    g_block_defs[BLOCK_DOOR].shape = RENDER_SHAPE_DOOR;
    g_block_defs[BLOCK_DOOR].opaque = false;
    g_block_defs[BLOCK_DOOR].transparent = true;
    g_block_defs[BLOCK_DOOR].flammable = true;
    g_block_defs[BLOCK_DOOR].light_opacity = 0;

    set_block_cube(BLOCK_WOOD_SLAB, "Oak Slab", 22, 22, 22, 2.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_WOOD_SLAB, 1, 1);
    g_block_defs[BLOCK_WOOD_SLAB].shape = RENDER_SHAPE_SLAB;
    g_block_defs[BLOCK_WOOD_SLAB].opaque = false;
    g_block_defs[BLOCK_WOOD_SLAB].transparent = true;
    g_block_defs[BLOCK_WOOD_SLAB].flammable = true;
    g_block_defs[BLOCK_WOOD_SLAB].light_opacity = 0;

    set_block_cube(BLOCK_STONE_SLAB, "Stone Slab", 72, 71, 72, 2.0f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_STONE_SLAB, 1, 1);
    g_block_defs[BLOCK_STONE_SLAB].shape = RENDER_SHAPE_SLAB;
    g_block_defs[BLOCK_STONE_SLAB].opaque = false;
    g_block_defs[BLOCK_STONE_SLAB].transparent = true;
    g_block_defs[BLOCK_STONE_SLAB].light_opacity = 0;

    /* Plants */
    set_block_cube(BLOCK_TALL_GRASS, "Tall Grass", 28, 28, 28, 0.05f, TOOL_NONE, TIER_HAND, ITEM_WHEAT_SEEDS, 0, 1);
    g_block_defs[BLOCK_TALL_GRASS].shape = RENDER_SHAPE_CROSS;
    g_block_defs[BLOCK_TALL_GRASS].opaque = false;
    g_block_defs[BLOCK_TALL_GRASS].solid = false;
    g_block_defs[BLOCK_TALL_GRASS].transparent = true;
    g_block_defs[BLOCK_TALL_GRASS].flammable = true;
    g_block_defs[BLOCK_TALL_GRASS].replaceable = true;
    g_block_defs[BLOCK_TALL_GRASS].light_opacity = 0;

    set_block_cube(BLOCK_FLOWER_RED, "Poppy", 29, 29, 29, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_FLOWER_RED, 1, 1);
    g_block_defs[BLOCK_FLOWER_RED].shape = RENDER_SHAPE_CROSS;
    g_block_defs[BLOCK_FLOWER_RED].opaque = false;
    g_block_defs[BLOCK_FLOWER_RED].solid = false;
    g_block_defs[BLOCK_FLOWER_RED].transparent = true;
    g_block_defs[BLOCK_FLOWER_RED].light_opacity = 0;

    set_block_cube(BLOCK_FLOWER_YELLOW, "Dandelion", 30, 30, 30, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_FLOWER_YELLOW, 1, 1);
    g_block_defs[BLOCK_FLOWER_YELLOW].shape = RENDER_SHAPE_CROSS;
    g_block_defs[BLOCK_FLOWER_YELLOW].opaque = false;
    g_block_defs[BLOCK_FLOWER_YELLOW].solid = false;
    g_block_defs[BLOCK_FLOWER_YELLOW].transparent = true;
    g_block_defs[BLOCK_FLOWER_YELLOW].light_opacity = 0;

    set_block_cube(BLOCK_CACTUS, "Cactus", 46, 47, 73, 0.4f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_CACTUS, 1, 1);
    g_block_defs[BLOCK_CACTUS].shape = RENDER_SHAPE_CACTUS;
    g_block_defs[BLOCK_CACTUS].opaque = false;
    g_block_defs[BLOCK_CACTUS].transparent = true;
    g_block_defs[BLOCK_CACTUS].light_opacity = 0;

    set_block_cube(BLOCK_SUGAR_CANE, "Sugar Cane", 31, 31, 31, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_SUGAR_CANE, 1, 1);
    g_block_defs[BLOCK_SUGAR_CANE].shape = RENDER_SHAPE_CROSS;
    g_block_defs[BLOCK_SUGAR_CANE].opaque = false;
    g_block_defs[BLOCK_SUGAR_CANE].solid = false;
    g_block_defs[BLOCK_SUGAR_CANE].transparent = true;
    g_block_defs[BLOCK_SUGAR_CANE].light_opacity = 0;

    /* Register Block Items (1 .. BLOCK_COUNT - 1) */
    for (int i = 1; i < BLOCK_COUNT; i++) {
        const BlockDef *b = &g_block_defs[i];
        uint16_t fuel = 0;
        if (i == BLOCK_OAK_LOG || i == BLOCK_BIRCH_LOG || i == BLOCK_SPRUCE_LOG ||
            i == BLOCK_OAK_PLANKS || i == BLOCK_BIRCH_PLANKS || i == BLOCK_SPRUCE_PLANKS ||
            i == BLOCK_CRAFTING_TABLE || i == BLOCK_CHEST) {
            fuel = 300;
        } else if (i == BLOCK_WOOD_SLAB) {
            fuel = 150;
        } else if (i == BLOCK_COAL_BLOCK) {
            fuel = 16000;
        }
        uint8_t stack = (i == BLOCK_BED || i == BLOCK_DOOR) ? 1 : 64;
        uint8_t icon = (b->tile_front != b->tile_side) ? b->tile_front : b->tile_side;
        set_item((ItemId)i, b->name ? b->name : "Block", stack, icon, (BlockId)i, fuel);
    }

    /* Materials & Misc Items */
    set_item(ITEM_STICK, "Stick", 64, 96, BLOCK_AIR, 100);
    set_item(ITEM_COAL, "Coal", 64, 97, BLOCK_AIR, 1600);
    set_item(ITEM_IRON_INGOT, "Iron Ingot", 64, 98, BLOCK_AIR, 0);
    set_item(ITEM_GOLD_INGOT, "Gold Ingot", 64, 99, BLOCK_AIR, 0);
    set_item(ITEM_DIAMOND, "Diamond", 64, 100, BLOCK_AIR, 0);
    set_item(ITEM_REDSTONE, "Redstone Dust", 64, 101, BLOCK_AIR, 0);
    set_item(ITEM_LAPIS, "Lapis Lazuli", 64, 102, BLOCK_AIR, 0);
    set_item(ITEM_FLINT, "Flint", 64, 103, BLOCK_AIR, 0);
    set_item(ITEM_STRING, "String", 64, 104, BLOCK_AIR, 0);
    set_item(ITEM_FEATHER, "Feather", 64, 105, BLOCK_AIR, 0);
    set_item(ITEM_LEATHER, "Leather", 64, 106, BLOCK_AIR, 0);
    set_item(ITEM_GUNPOWDER, "Gunpowder", 64, 107, BLOCK_AIR, 0);
    set_item(ITEM_BONE, "Bone", 64, 108, BLOCK_AIR, 0);
    set_item(ITEM_WHEAT_SEEDS, "Wheat Seeds", 64, 109, BLOCK_WHEAT, 0);
    set_item(ITEM_WHEAT_ITEM, "Wheat", 64, 110, BLOCK_AIR, 0);
    set_item(ITEM_CLAY_BALL, "Clay Ball", 64, 111, BLOCK_AIR, 0);
    set_item(ITEM_BRICK_ITEM, "Brick", 64, 112, BLOCK_AIR, 0);

    /* Food */
    set_food(ITEM_APPLE, "Apple", 113, 4, 2.4f);
    set_food(ITEM_BREAD, "Bread", 114, 5, 6.0f);
    set_food(ITEM_RAW_PORK, "Raw Porkchop", 115, 3, 1.8f);
    set_food(ITEM_COOKED_PORK, "Cooked Porkchop", 116, 8, 12.8f);
    set_food(ITEM_RAW_BEEF, "Raw Beef", 117, 3, 1.8f);
    set_food(ITEM_COOKED_BEEF, "Steak", 118, 8, 12.8f);
    set_food(ITEM_RAW_CHICKEN, "Raw Chicken", 119, 2, 1.2f);
    set_food(ITEM_COOKED_CHICKEN, "Cooked Chicken", 120, 6, 7.2f);
    set_food(ITEM_ROTTEN_FLESH, "Rotten Flesh", 121, 4, 0.8f);

    /* Buckets & Ranged */
    set_item(ITEM_BUCKET_EMPTY, "Bucket", 16, 122, BLOCK_AIR, 0);
    set_item(ITEM_BUCKET_WATER, "Water Bucket", 1, 123, BLOCK_WATER, 0);
    set_item(ITEM_BUCKET_LAVA, "Lava Bucket", 1, 124, BLOCK_LAVA, 20000);
    set_tool(ITEM_BOW, "Bow", 125, TOOL_BOW, TIER_HAND, 384, 1.0f, 1.0f, 300);
    set_item(ITEM_ARROW, "Arrow", 64, 126, BLOCK_AIR, 0);

    /* Tools: Wood */
    set_tool(ITEM_WOOD_PICKAXE, "Wooden Pickaxe", 128, TOOL_PICKAXE, TIER_WOOD, 59, 2.0f, 2.0f, 200);
    set_tool(ITEM_WOOD_AXE, "Wooden Axe", 129, TOOL_AXE, TIER_WOOD, 59, 3.0f, 2.0f, 200);
    set_tool(ITEM_WOOD_SHOVEL, "Wooden Shovel", 130, TOOL_SHOVEL, TIER_WOOD, 59, 1.5f, 2.0f, 200);
    set_tool(ITEM_WOOD_SWORD, "Wooden Sword", 131, TOOL_SWORD, TIER_WOOD, 59, 4.0f, 1.5f, 200);
    set_tool(ITEM_WOOD_HOE, "Wooden Hoe", 132, TOOL_HOE, TIER_WOOD, 59, 1.0f, 2.0f, 200);

    /* Tools: Stone */
    set_tool(ITEM_STONE_PICKAXE, "Stone Pickaxe", 133, TOOL_PICKAXE, TIER_STONE, 131, 3.0f, 4.0f, 0);
    set_tool(ITEM_STONE_AXE, "Stone Axe", 134, TOOL_AXE, TIER_STONE, 131, 4.0f, 4.0f, 0);
    set_tool(ITEM_STONE_SHOVEL, "Stone Shovel", 135, TOOL_SHOVEL, TIER_STONE, 131, 2.5f, 4.0f, 0);
    set_tool(ITEM_STONE_SWORD, "Stone Sword", 136, TOOL_SWORD, TIER_STONE, 131, 5.0f, 1.5f, 0);
    set_tool(ITEM_STONE_HOE, "Stone Hoe", 137, TOOL_HOE, TIER_STONE, 131, 1.0f, 4.0f, 0);

    /* Tools: Iron */
    set_tool(ITEM_IRON_PICKAXE, "Iron Pickaxe", 138, TOOL_PICKAXE, TIER_IRON, 250, 4.0f, 6.0f, 0);
    set_tool(ITEM_IRON_AXE, "Iron Axe", 139, TOOL_AXE, TIER_IRON, 250, 5.0f, 6.0f, 0);
    set_tool(ITEM_IRON_SHOVEL, "Iron Shovel", 140, TOOL_SHOVEL, TIER_IRON, 250, 3.5f, 6.0f, 0);
    set_tool(ITEM_IRON_SWORD, "Iron Sword", 141, TOOL_SWORD, TIER_IRON, 250, 6.0f, 1.5f, 0);
    set_tool(ITEM_IRON_HOE, "Iron Hoe", 142, TOOL_HOE, TIER_IRON, 250, 1.0f, 6.0f, 0);

    /* Tools: Gold */
    set_tool(ITEM_GOLD_PICKAXE, "Golden Pickaxe", 143, TOOL_PICKAXE, TIER_GOLD, 32, 2.0f, 12.0f, 0);
    set_tool(ITEM_GOLD_AXE, "Golden Axe", 144, TOOL_AXE, TIER_GOLD, 32, 3.0f, 12.0f, 0);
    set_tool(ITEM_GOLD_SHOVEL, "Golden Shovel", 145, TOOL_SHOVEL, TIER_GOLD, 32, 1.5f, 12.0f, 0);
    set_tool(ITEM_GOLD_SWORD, "Golden Sword", 146, TOOL_SWORD, TIER_GOLD, 32, 4.0f, 1.5f, 0);
    set_tool(ITEM_GOLD_HOE, "Golden Hoe", 147, TOOL_HOE, TIER_GOLD, 32, 1.0f, 12.0f, 0);

    /* Tools: Diamond */
    set_tool(ITEM_DIAMOND_PICKAXE, "Diamond Pickaxe", 148, TOOL_PICKAXE, TIER_DIAMOND, 1561, 5.0f, 8.0f, 0);
    set_tool(ITEM_DIAMOND_AXE, "Diamond Axe", 149, TOOL_AXE, TIER_DIAMOND, 1561, 6.0f, 8.0f, 0);
    set_tool(ITEM_DIAMOND_SHOVEL, "Diamond Shovel", 150, TOOL_SHOVEL, TIER_DIAMOND, 1561, 4.5f, 8.0f, 0);
    set_tool(ITEM_DIAMOND_SWORD, "Diamond Sword", 151, TOOL_SWORD, TIER_DIAMOND, 1561, 7.0f, 1.5f, 0);
    set_tool(ITEM_DIAMOND_HOE, "Diamond Hoe", 152, TOOL_HOE, TIER_DIAMOND, 1561, 1.0f, 8.0f, 0);

    /* Armor: Leather */
    set_armor(ITEM_LEATHER_HELMET, "Leather Cap", 160, ARMOR_HELMET, 55, 1);
    set_armor(ITEM_LEATHER_CHESTPLATE, "Leather Tunic", 161, ARMOR_CHESTPLATE, 80, 3);
    set_armor(ITEM_LEATHER_LEGGINGS, "Leather Pants", 162, ARMOR_LEGGINGS, 75, 2);
    set_armor(ITEM_LEATHER_BOOTS, "Leather Boots", 163, ARMOR_BOOTS, 65, 1);

    /* Armor: Iron */
    set_armor(ITEM_IRON_HELMET, "Iron Helmet", 164, ARMOR_HELMET, 165, 2);
    set_armor(ITEM_IRON_CHESTPLATE, "Iron Chestplate", 165, ARMOR_CHESTPLATE, 240, 6);
    set_armor(ITEM_IRON_LEGGINGS, "Iron Leggings", 166, ARMOR_LEGGINGS, 225, 5);
    set_armor(ITEM_IRON_BOOTS, "Iron Boots", 167, ARMOR_BOOTS, 195, 2);

    /* Armor: Gold */
    set_armor(ITEM_GOLD_HELMET, "Golden Helmet", 168, ARMOR_HELMET, 77, 2);
    set_armor(ITEM_GOLD_CHESTPLATE, "Golden Chestplate", 169, ARMOR_CHESTPLATE, 112, 5);
    set_armor(ITEM_GOLD_LEGGINGS, "Golden Leggings", 170, ARMOR_LEGGINGS, 105, 3);
    set_armor(ITEM_GOLD_BOOTS, "Golden Boots", 171, ARMOR_BOOTS, 91, 1);

    /* Armor: Diamond */
    set_armor(ITEM_DIAMOND_HELMET, "Diamond Helmet", 172, ARMOR_HELMET, 363, 3);
    set_armor(ITEM_DIAMOND_CHESTPLATE, "Diamond Chestplate", 173, ARMOR_CHESTPLATE, 528, 8);
    set_armor(ITEM_DIAMOND_LEGGINGS, "Diamond Leggings", 174, ARMOR_LEGGINGS, 495, 6);
    set_armor(ITEM_DIAMOND_BOOTS, "Diamond Boots", 175, ARMOR_BOOTS, 429, 3);
}

const BlockDef *block_get_def(BlockId id) {
    if (!g_initialized) blocks_init();
    if ((uint32_t)id >= BLOCK_COUNT) return &g_block_defs[BLOCK_AIR];
    return &g_block_defs[id];
}

const ItemDef *item_get_def(ItemId id) {
    if (!g_initialized) blocks_init();
    if ((uint32_t)id >= ITEM_COUNT) return &g_item_defs[ITEM_NONE];
    return &g_item_defs[id];
}

bool block_is_solid(BlockId id) {
    return block_get_def(id)->solid;
}

bool block_is_opaque(BlockId id) {
    return block_get_def(id)->opaque;
}

bool block_is_transparent(BlockId id) {
    return block_get_def(id)->transparent;
}

bool block_is_fluid(BlockId id) {
    return block_get_def(id)->fluid;
}

uint8_t block_light_emit(BlockId id) {
    return block_get_def(id)->light_emit;
}

float block_calc_break_time(BlockId id, ItemId held_item) {
    const BlockDef *b = block_get_def(id);
    if (b->hardness < 0.0f) return -1.0f;
    if (b->hardness == 0.0f) return 0.05f;

    const ItemDef *it = item_get_def(held_item);
    bool right_tool = (b->preferred_tool != TOOL_NONE && it->tool_type == b->preferred_tool);
    float speed = right_tool ? it->mining_speed : 1.0f;
    if (speed < 1.0f) speed = 1.0f;

    bool can_harvest = (b->min_tier == TIER_HAND) ||
                       (right_tool && it->tool_tier >= b->min_tier);

    float base = can_harvest ? (b->hardness * 1.5f) : (b->hardness * 5.0f);
    float t = base / speed;
    return t < 0.05f ? 0.05f : t;
}
