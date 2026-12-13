#include "core/blocks.h"
#include <string.h>

_Static_assert((int)BLOCK_COUNT <= (int)ITEM_STICK, "Block IDs overlap non-block items");
static BlockDef g_block_defs[BLOCK_COUNT];
static ItemDef g_item_defs[ITEM_COUNT];
static bool g_initialized = false;

static void reg_blk(BlockId id, const char *name, uint8_t top, uint8_t side, uint8_t bot,
                    uint8_t front, BlockRenderShape shape, uint8_t flags, uint8_t emit,
                    uint8_t opacity, float hard, ToolType tool, ToolTier tier,
                    ItemId drop, uint8_t dmin, uint8_t dmax) {
    /* flags: bit0=opaque, bit1=solid, bit2=transparent, bit3=fluid, bit4=gravity, bit5=flammable, bit6=replaceable */
    BlockDef *b = &g_block_defs[id];
    b->id = id; b->name = name;
    b->tile_top = top; b->tile_side = side; b->tile_bottom = bot; b->tile_front = front;
    b->shape = shape;
    b->opaque      = (flags & 0x01u) != 0;
    b->solid       = (flags & 0x02u) != 0;
    b->transparent = (flags & 0x04u) != 0;
    b->fluid       = (flags & 0x08u) != 0;
    b->gravity     = (flags & 0x10u) != 0;
    b->flammable   = (flags & 0x20u) != 0;
    b->replaceable = (flags & 0x40u) != 0;
    b->light_emit = emit; b->light_opacity = opacity;
    b->hardness = hard; b->preferred_tool = tool; b->min_tier = tier;
    b->drop_item = drop; b->drop_min = dmin; b->drop_max = dmax;
}

#define F_CUBE   0x03u /* opaque | solid */
#define F_FLAM   0x23u /* opaque | solid | flammable */
#define F_GRAV   0x13u /* opaque | solid | gravity */
#define F_LEAF   0x26u /* solid | transparent | flammable */
#define F_GLAS   0x06u /* solid | transparent */
#define F_FLUID  0x4Cu /* transparent | fluid | replaceable */
#define F_PLANT  0x44u /* transparent | replaceable */
#define F_DECO   0x04u /* transparent */

#define BLK(id, name, t, s, b, hard, tool, tier, drop) \
    reg_blk(id, name, t, s, b, s, RENDER_SHAPE_CUBE, F_CUBE, 0, 15, hard, tool, tier, (ItemId)(drop), 1, 1)
#define BLK_ALL(id, name, tile, hard, tool, tier, drop) \
    BLK(id, name, tile, tile, tile, hard, tool, tier, drop)
#define BLK_FLAM(id, name, t, s, b, hard, drop) \
    reg_blk(id, name, t, s, b, s, RENDER_SHAPE_CUBE, F_FLAM, 0, 15, hard, TOOL_AXE, TIER_HAND, (ItemId)(drop), 1, 1)

static void reg_item(ItemId id, const char *name, uint8_t stack, uint8_t tile, BlockId places, uint16_t fuel) {
    ItemDef *it = &g_item_defs[id];
    it->id = id; it->name = name; it->max_stack = stack;
    it->icon_tile = tile; it->places_block = places; it->fuel_ticks = fuel;
}

void blocks_init(void) {
    if (g_initialized) return;
    g_initialized = true;
    memset(g_block_defs, 0, sizeof(g_block_defs));
    memset(g_item_defs, 0, sizeof(g_item_defs));

    reg_blk(BLOCK_AIR, "Air", 0, 0, 0, 0, RENDER_SHAPE_CUBE, 0x44u, 0, 0, 0.0f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);

    /* Terrain */
    BLK(BLOCK_GRASS, "Grass Block", 1, 2, 3, 0.6f, TOOL_SHOVEL, TIER_HAND, BLOCK_DIRT);
    BLK_ALL(BLOCK_DIRT, "Dirt", 3, 0.5f, TOOL_SHOVEL, TIER_HAND, BLOCK_DIRT);
    BLK_ALL(BLOCK_STONE, "Stone", 4, 1.5f, TOOL_PICKAXE, TIER_WOOD, BLOCK_COBBLESTONE);
    BLK_ALL(BLOCK_COBBLESTONE, "Cobblestone", 5, 2.0f, TOOL_PICKAXE, TIER_WOOD, BLOCK_COBBLESTONE);
    reg_blk(BLOCK_BEDROCK, "Bedrock", 6, 6, 6, 6, RENDER_SHAPE_CUBE, F_CUBE, 0, 15, -1.0f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    reg_blk(BLOCK_SAND, "Sand", 7, 7, 7, 7, RENDER_SHAPE_CUBE, F_GRAV, 0, 15, 0.5f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_SAND, 1, 1);
    reg_blk(BLOCK_GRAVEL, "Gravel", 8, 8, 8, 8, RENDER_SHAPE_CUBE, F_GRAV, 0, 15, 0.6f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_GRAVEL, 1, 1);
    BLK(BLOCK_SANDSTONE, "Sandstone", 9, 10, 11, 0.8f, TOOL_PICKAXE, TIER_WOOD, BLOCK_SANDSTONE);
    reg_blk(BLOCK_CLAY, "Clay", 12, 12, 12, 12, RENDER_SHAPE_CUBE, F_CUBE, 0, 15, 0.6f, TOOL_SHOVEL, TIER_HAND, ITEM_CLAY_BALL, 4, 4);
    BLK_ALL(BLOCK_MOSSY_COBBLE, "Mossy Cobblestone", 13, 2.0f, TOOL_PICKAXE, TIER_WOOD, BLOCK_MOSSY_COBBLE);

    /* Wood & Foliage */
    BLK_FLAM(BLOCK_OAK_LOG, "Oak Log", 16, 17, 16, 2.0f, BLOCK_OAK_LOG);
    BLK_FLAM(BLOCK_BIRCH_LOG, "Birch Log", 18, 19, 18, 2.0f, BLOCK_BIRCH_LOG);
    BLK_FLAM(BLOCK_SPRUCE_LOG, "Spruce Log", 20, 21, 20, 2.0f, BLOCK_SPRUCE_LOG);
    BLK_FLAM(BLOCK_OAK_PLANKS, "Oak Planks", 22, 22, 22, 2.0f, BLOCK_OAK_PLANKS);
    BLK_FLAM(BLOCK_BIRCH_PLANKS, "Birch Planks", 23, 23, 23, 2.0f, BLOCK_BIRCH_PLANKS);
    BLK_FLAM(BLOCK_SPRUCE_PLANKS, "Spruce Planks", 24, 24, 24, 2.0f, BLOCK_SPRUCE_PLANKS);
    reg_blk(BLOCK_OAK_LEAVES, "Oak Leaves", 25, 25, 25, 25, RENDER_SHAPE_CUBE, F_LEAF, 0, 1, 0.2f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    reg_blk(BLOCK_BIRCH_LEAVES, "Birch Leaves", 26, 26, 26, 26, RENDER_SHAPE_CUBE, F_LEAF, 0, 1, 0.2f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    reg_blk(BLOCK_SPRUCE_LEAVES, "Spruce Leaves", 27, 27, 27, 27, RENDER_SHAPE_CUBE, F_LEAF, 0, 1, 0.2f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    reg_blk(BLOCK_GLASS, "Glass", 42, 42, 42, 42, RENDER_SHAPE_CUBE, F_GLAS, 0, 0, 0.3f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    BLK_ALL(BLOCK_BRICK, "Bricks", 43, 2.0f, TOOL_PICKAXE, TIER_WOOD, BLOCK_BRICK);

    /* Ores & Mineral Blocks */
    reg_blk(BLOCK_COAL_ORE, "Coal Ore", 32, 32, 32, 32, RENDER_SHAPE_CUBE, F_CUBE, 0, 15, 3.0f, TOOL_PICKAXE, TIER_WOOD, ITEM_COAL, 1, 1);
    BLK_ALL(BLOCK_IRON_ORE, "Iron Ore", 33, 3.0f, TOOL_PICKAXE, TIER_STONE, BLOCK_IRON_ORE);
    BLK_ALL(BLOCK_GOLD_ORE, "Gold Ore", 34, 3.0f, TOOL_PICKAXE, TIER_IRON, BLOCK_GOLD_ORE);
    reg_blk(BLOCK_DIAMOND_ORE, "Diamond Ore", 35, 35, 35, 35, RENDER_SHAPE_CUBE, F_CUBE, 0, 15, 3.0f, TOOL_PICKAXE, TIER_IRON, ITEM_DIAMOND, 1, 1);
    reg_blk(BLOCK_REDSTONE_ORE, "Redstone Ore", 36, 36, 36, 36, RENDER_SHAPE_CUBE, F_CUBE, 0, 15, 3.0f, TOOL_PICKAXE, TIER_IRON, ITEM_REDSTONE, 4, 5);
    reg_blk(BLOCK_LAPIS_ORE, "Lapis Lazuli Ore", 37, 37, 37, 37, RENDER_SHAPE_CUBE, F_CUBE, 0, 15, 3.0f, TOOL_PICKAXE, TIER_STONE, ITEM_LAPIS, 4, 8);
    BLK_ALL(BLOCK_COAL_BLOCK, "Block of Coal", 38, 5.0f, TOOL_PICKAXE, TIER_WOOD, BLOCK_COAL_BLOCK);
    BLK_ALL(BLOCK_IRON_BLOCK, "Block of Iron", 39, 5.0f, TOOL_PICKAXE, TIER_STONE, BLOCK_IRON_BLOCK);
    BLK_ALL(BLOCK_GOLD_BLOCK, "Block of Gold", 40, 3.0f, TOOL_PICKAXE, TIER_IRON, BLOCK_GOLD_BLOCK);
    BLK_ALL(BLOCK_DIAMOND_BLOCK, "Block of Diamond", 41, 5.0f, TOOL_PICKAXE, TIER_IRON, BLOCK_DIAMOND_BLOCK);

    /* Utility & Functional */
    BLK_FLAM(BLOCK_CRAFTING_TABLE, "Crafting Table", 48, 49, 22, 2.5f, BLOCK_CRAFTING_TABLE);
    reg_blk(BLOCK_FURNACE, "Furnace", 52, 52, 52, 50, RENDER_SHAPE_CUBE, F_CUBE, 0, 15, 3.5f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_FURNACE, 1, 1);
    reg_blk(BLOCK_FURNACE_LIT, "Lit Furnace", 52, 52, 52, 51, RENDER_SHAPE_CUBE, F_CUBE, 13, 15, 3.5f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_FURNACE, 1, 1);
    reg_blk(BLOCK_CHEST, "Chest", 54, 54, 54, 53, RENDER_SHAPE_CUBE, F_FLAM, 0, 15, 2.5f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_CHEST, 1, 1);
    reg_blk(BLOCK_TORCH, "Torch", 55, 55, 55, 55, RENDER_SHAPE_TORCH, F_DECO, 14, 0, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_TORCH, 1, 1);
    reg_blk(BLOCK_GLOWSTONE, "Glowstone", 44, 44, 44, 44, RENDER_SHAPE_CUBE, F_CUBE, 15, 15, 0.3f, TOOL_PICKAXE, TIER_HAND, (ItemId)BLOCK_GLOWSTONE, 1, 1);
    BLK_ALL(BLOCK_OBSIDIAN, "Obsidian", 14, 25.0f, TOOL_PICKAXE, TIER_DIAMOND, BLOCK_OBSIDIAN);
    reg_blk(BLOCK_TNT, "TNT", 56, 57, 56, 57, RENDER_SHAPE_CUBE, F_FLAM, 0, 15, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_TNT, 1, 1);

    /* Fluids, Snow, Ice */
    reg_blk(BLOCK_WATER, "Water", 58, 58, 58, 58, RENDER_SHAPE_FLUID, F_FLUID, 0, 2, -1.0f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    reg_blk(BLOCK_LAVA, "Lava", 59, 59, 59, 59, RENDER_SHAPE_FLUID, F_FLUID, 15, 1, -1.0f, TOOL_NONE, TIER_HAND, ITEM_NONE, 0, 0);
    BLK_ALL(BLOCK_SNOW_BLOCK, "Snow Block", 15, 0.2f, TOOL_SHOVEL, TIER_HAND, BLOCK_SNOW_BLOCK);
    reg_blk(BLOCK_SNOW_LAYER, "Snow Layer", 15, 15, 15, 15, RENDER_SHAPE_SNOW_LAYER, F_PLANT, 0, 0, 0.1f, TOOL_SHOVEL, TIER_HAND, (ItemId)BLOCK_SNOW_LAYER, 1, 1);
    reg_blk(BLOCK_ICE, "Ice", 45, 45, 45, 45, RENDER_SHAPE_CUBE, F_GLAS, 0, 2, 0.5f, TOOL_PICKAXE, TIER_HAND, ITEM_NONE, 0, 0);

    /* Wool */
    static const char *wool_names[5] = {"White Wool", "Red Wool", "Blue Wool", "Green Wool", "Yellow Wool"};
    for (int i = 0; i < 5; i++) {
        reg_blk((BlockId)(BLOCK_WOOL_WHITE + i), wool_names[i], (uint8_t)(64 + i), (uint8_t)(64 + i),
                (uint8_t)(64 + i), (uint8_t)(64 + i), RENDER_SHAPE_CUBE, F_FLAM, 0, 15, 0.8f,
                TOOL_NONE, TIER_HAND, (ItemId)(BLOCK_WOOL_WHITE + i), 1, 1);
    }

    /* Farming, Misc, Plants */
    BLK(BLOCK_FARMLAND, "Farmland", 60, 3, 3, 0.6f, TOOL_SHOVEL, TIER_HAND, BLOCK_DIRT);
    reg_blk(BLOCK_WHEAT, "Wheat Crops", 61, 61, 61, 61, RENDER_SHAPE_CROSS, F_DECO, 0, 0, 0.05f, TOOL_NONE, TIER_HAND, ITEM_WHEAT_ITEM, 1, 1);
    reg_blk(BLOCK_BED, "Bed", 69, 70, 22, 70, RENDER_SHAPE_BED, 0x26u, 0, 0, 0.2f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_BED, 1, 1);
    reg_blk(BLOCK_LADDER, "Ladder", 62, 62, 62, 62, RENDER_SHAPE_LADDER, 0x24u, 0, 0, 0.4f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_LADDER, 1, 1);
    reg_blk(BLOCK_DOOR, "Oak Door", 63, 63, 63, 63, RENDER_SHAPE_DOOR, 0x26u, 0, 0, 3.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_DOOR, 1, 1);
    reg_blk(BLOCK_WOOD_SLAB, "Oak Slab", 22, 22, 22, 22, RENDER_SHAPE_SLAB, 0x26u, 0, 0, 2.0f, TOOL_AXE, TIER_HAND, (ItemId)BLOCK_WOOD_SLAB, 1, 1);
    reg_blk(BLOCK_STONE_SLAB, "Stone Slab", 72, 71, 72, 71, RENDER_SHAPE_SLAB, F_GLAS, 0, 0, 2.0f, TOOL_PICKAXE, TIER_WOOD, (ItemId)BLOCK_STONE_SLAB, 1, 1);
    reg_blk(BLOCK_TALL_GRASS, "Tall Grass", 28, 28, 28, 28, RENDER_SHAPE_CROSS, 0x64u, 0, 0, 0.05f, TOOL_NONE, TIER_HAND, ITEM_WHEAT_SEEDS, 0, 1);
    reg_blk(BLOCK_FLOWER_RED, "Poppy", 29, 29, 29, 29, RENDER_SHAPE_CROSS, F_DECO, 0, 0, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_FLOWER_RED, 1, 1);
    reg_blk(BLOCK_FLOWER_YELLOW, "Dandelion", 30, 30, 30, 30, RENDER_SHAPE_CROSS, F_DECO, 0, 0, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_FLOWER_YELLOW, 1, 1);
    reg_blk(BLOCK_CACTUS, "Cactus", 46, 47, 73, 47, RENDER_SHAPE_CACTUS, F_GLAS, 0, 0, 0.4f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_CACTUS, 1, 1);
    reg_blk(BLOCK_SUGAR_CANE, "Sugar Cane", 31, 31, 31, 31, RENDER_SHAPE_CROSS, F_DECO, 0, 0, 0.05f, TOOL_NONE, TIER_HAND, (ItemId)BLOCK_SUGAR_CANE, 1, 1);

    /* Other realms. Gates and the trophy can be recovered even by hand. */
    BLK_ALL(BLOCK_CINDERSTONE, "Cinderstone", 176, 1.2f, TOOL_PICKAXE, TIER_WOOD, BLOCK_CINDERSTONE);
    BLK_ALL(BLOCK_ENDSTONE, "Endstone", 177, 2.5f, TOOL_PICKAXE, TIER_STONE, BLOCK_ENDSTONE);
    reg_blk(BLOCK_GLOW_CRYSTAL, "Glow Crystal", 178, 178, 178, 178, RENDER_SHAPE_CUBE, F_CUBE, 15, 15, 0.6f, TOOL_PICKAXE, TIER_HAND, (ItemId)BLOCK_GLOW_CRYSTAL, 1, 1);
    BLK_ALL(BLOCK_VOID_BRICK, "Void Brick", 179, 4.0f, TOOL_PICKAXE, TIER_STONE, BLOCK_VOID_BRICK);
    reg_blk(BLOCK_EMBER_ORE, "Ember Ore", 180, 180, 180, 180, RENDER_SHAPE_CUBE, F_CUBE, 7, 15, 3.0f, TOOL_PICKAXE, TIER_IRON, (ItemId)BLOCK_EMBER_ORE, 1, 1);
    reg_blk(BLOCK_NETHER_GATE, "Nether Gate", 181, 181, 181, 181, RENDER_SHAPE_CUBE, F_CUBE, 15, 15, 3.0f, TOOL_PICKAXE, TIER_HAND, (ItemId)BLOCK_NETHER_GATE, 1, 1);
    reg_blk(BLOCK_END_GATE, "End Gate", 182, 182, 182, 182, RENDER_SHAPE_CUBE, F_CUBE, 15, 15, 3.0f, TOOL_PICKAXE, TIER_HAND, (ItemId)BLOCK_END_GATE, 1, 1);
    reg_blk(BLOCK_STAR_CORE, "Star Core", 183, 183, 183, 183, RENDER_SHAPE_CUBE, F_CUBE, 15, 15, 1.0f, TOOL_PICKAXE, TIER_HAND, (ItemId)BLOCK_STAR_CORE, 1, 1);

    /* Block Items (1 .. BLOCK_COUNT - 1) */
    for (int i = 1; i < BLOCK_COUNT; i++) {
        const BlockDef *b = &g_block_defs[i];
        uint16_t fuel = 0;
        if (i == BLOCK_OAK_LOG || i == BLOCK_BIRCH_LOG || i == BLOCK_SPRUCE_LOG ||
            i == BLOCK_OAK_PLANKS || i == BLOCK_BIRCH_PLANKS || i == BLOCK_SPRUCE_PLANKS ||
            i == BLOCK_CRAFTING_TABLE || i == BLOCK_CHEST) fuel = 300;
        else if (i == BLOCK_WOOD_SLAB) fuel = 150;
        else if (i == BLOCK_COAL_BLOCK) fuel = 16000;
        reg_item((ItemId)i, b->name ? b->name : "Block", (i == BLOCK_BED || i == BLOCK_DOOR || i == BLOCK_STAR_CORE) ? 1 : 64,
                 (b->tile_front != b->tile_side) ? b->tile_front : b->tile_side, (BlockId)i, fuel);
    }

    /* Materials, Food & Buckets */
    static const struct { ItemId id; const char *name; uint8_t stack; uint8_t tile; BlockId places; uint16_t fuel; } mat_tab[] = {
        {ITEM_STICK, "Stick", 64, 96, BLOCK_AIR, 100}, {ITEM_COAL, "Coal", 64, 97, BLOCK_AIR, 1600},
        {ITEM_IRON_INGOT, "Iron Ingot", 64, 98, BLOCK_AIR, 0}, {ITEM_GOLD_INGOT, "Gold Ingot", 64, 99, BLOCK_AIR, 0},
        {ITEM_DIAMOND, "Diamond", 64, 100, BLOCK_AIR, 0}, {ITEM_REDSTONE, "Redstone Dust", 64, 101, BLOCK_AIR, 0},
        {ITEM_LAPIS, "Lapis Lazuli", 64, 102, BLOCK_AIR, 0}, {ITEM_FLINT, "Flint", 64, 103, BLOCK_AIR, 0},
        {ITEM_STRING, "String", 64, 104, BLOCK_AIR, 0}, {ITEM_FEATHER, "Feather", 64, 105, BLOCK_AIR, 0},
        {ITEM_LEATHER, "Leather", 64, 106, BLOCK_AIR, 0}, {ITEM_GUNPOWDER, "Gunpowder", 64, 107, BLOCK_AIR, 0},
        {ITEM_BONE, "Bone", 64, 108, BLOCK_AIR, 0}, {ITEM_WHEAT_SEEDS, "Wheat Seeds", 64, 109, BLOCK_WHEAT, 0},
        {ITEM_WHEAT_ITEM, "Wheat", 64, 110, BLOCK_AIR, 0}, {ITEM_CLAY_BALL, "Clay Ball", 64, 111, BLOCK_AIR, 0},
        {ITEM_BRICK_ITEM, "Brick", 64, 112, BLOCK_AIR, 0},
        {ITEM_BUCKET_EMPTY, "Bucket", 16, 122, BLOCK_AIR, 0},
        {ITEM_BUCKET_WATER, "Water Bucket", 1, 123, BLOCK_WATER, 0},
        {ITEM_BUCKET_LAVA, "Lava Bucket", 1, 124, BLOCK_LAVA, 20000},
        {ITEM_ARROW, "Arrow", 64, 126, BLOCK_AIR, 0}
    };
    for (size_t i = 0; i < sizeof(mat_tab) / sizeof(mat_tab[0]); i++) {
        reg_item(mat_tab[i].id, mat_tab[i].name, mat_tab[i].stack, mat_tab[i].tile, mat_tab[i].places, mat_tab[i].fuel);
    }

    static const struct { ItemId id; const char *name; uint8_t tile; uint8_t hunger; float sat; } food_tab[] = {
        {ITEM_APPLE, "Apple", 113, 4, 2.4f}, {ITEM_BREAD, "Bread", 114, 5, 6.0f},
        {ITEM_RAW_PORK, "Raw Porkchop", 115, 3, 1.8f}, {ITEM_COOKED_PORK, "Cooked Porkchop", 116, 8, 12.8f},
        {ITEM_RAW_BEEF, "Raw Beef", 117, 3, 1.8f}, {ITEM_COOKED_BEEF, "Steak", 118, 8, 12.8f},
        {ITEM_RAW_CHICKEN, "Raw Chicken", 119, 2, 1.2f}, {ITEM_COOKED_CHICKEN, "Cooked Chicken", 120, 6, 7.2f},
        {ITEM_ROTTEN_FLESH, "Rotten Flesh", 121, 4, 0.8f}
    };
    for (size_t i = 0; i < sizeof(food_tab) / sizeof(food_tab[0]); i++) {
        reg_item(food_tab[i].id, food_tab[i].name, 64, food_tab[i].tile, BLOCK_AIR, 0);
        g_item_defs[food_tab[i].id].food_hunger = food_tab[i].hunger;
        g_item_defs[food_tab[i].id].food_saturation = food_tab[i].sat;
    }

    /* Bow */
    reg_item(ITEM_BOW, "Bow", 1, 125, BLOCK_AIR, 300);
    g_item_defs[ITEM_BOW].tool_type = TOOL_BOW;
    g_item_defs[ITEM_BOW].max_durability = 384;
    g_item_defs[ITEM_BOW].attack_damage = 1.0f;
    g_item_defs[ITEM_BOW].mining_speed = 1.0f;

    /* Tools: 5 tiers x 5 types */
    static const struct { ToolTier tier; const char *pfx; uint16_t dur; float spd; float dmg_base; uint16_t fuel; } t_tiers[5] = {
        {TIER_WOOD, "Wooden", 59, 2.0f, 2.0f, 200}, {TIER_STONE, "Stone", 131, 4.0f, 3.0f, 0},
        {TIER_IRON, "Iron", 250, 6.0f, 4.0f, 0}, {TIER_GOLD, "Golden", 32, 12.0f, 2.0f, 0},
        {TIER_DIAMOND, "Diamond", 1561, 8.0f, 5.0f, 0}
    };
    static const struct { ToolType type; const char *sfx; float dmg_off; bool use_spd; } t_types[5] = {
        {TOOL_PICKAXE, "Pickaxe", 0.0f, true}, {TOOL_AXE, "Axe", 1.0f, true},
        {TOOL_SHOVEL, "Shovel", -0.5f, true}, {TOOL_SWORD, "Sword", 2.0f, false},
        {TOOL_HOE, "Hoe", 0.0f, true}
    };
    static const char *tool_names[5][5] = {
        {"Wooden Pickaxe","Wooden Axe","Wooden Shovel","Wooden Sword","Wooden Hoe"},
        {"Stone Pickaxe","Stone Axe","Stone Shovel","Stone Sword","Stone Hoe"},
        {"Iron Pickaxe","Iron Axe","Iron Shovel","Iron Sword","Iron Hoe"},
        {"Golden Pickaxe","Golden Axe","Golden Shovel","Golden Sword","Golden Hoe"},
        {"Diamond Pickaxe","Diamond Axe","Diamond Shovel","Diamond Sword","Diamond Hoe"}
    };
    for (int tr = 0; tr < 5; tr++) {
        for (int ty = 0; ty < 5; ty++) {
            ItemId id = (ItemId)(ITEM_WOOD_PICKAXE + tr * 5 + ty);
            reg_item(id, tool_names[tr][ty], 1, (uint8_t)(128 + tr * 5 + ty), BLOCK_AIR, t_tiers[tr].fuel);
            g_item_defs[id].tool_type = t_types[ty].type;
            g_item_defs[id].tool_tier = t_tiers[tr].tier;
            g_item_defs[id].max_durability = t_tiers[tr].dur;
            g_item_defs[id].attack_damage = (ty == 4) ? 1.0f : (t_tiers[tr].dmg_base + t_types[ty].dmg_off);
            g_item_defs[id].mining_speed = t_types[ty].use_spd ? t_tiers[tr].spd : 1.5f;
        }
    }
    (void)t_types[0].sfx; (void)t_tiers[0].pfx;

    /* Armor: 4 tiers x 4 slots */
    static const uint16_t arm_dur[4][4] = {
        {55, 80, 75, 65}, {165, 240, 225, 195}, {77, 112, 105, 91}, {363, 528, 495, 429}
    };
    static const uint8_t arm_def[4][4] = {
        {1, 3, 2, 1}, {2, 6, 5, 2}, {2, 5, 3, 1}, {3, 8, 6, 3}
    };
    static const char *arm_names[4][4] = {
        {"Leather Cap","Leather Tunic","Leather Pants","Leather Boots"},
        {"Iron Helmet","Iron Chestplate","Iron Leggings","Iron Boots"},
        {"Golden Helmet","Golden Chestplate","Golden Leggings","Golden Boots"},
        {"Diamond Helmet","Diamond Chestplate","Diamond Leggings","Diamond Boots"}
    };
    for (int tr = 0; tr < 4; tr++) {
        for (int sl = 0; sl < 4; sl++) {
            ItemId id = (ItemId)(ITEM_LEATHER_HELMET + tr * 4 + sl);
            reg_item(id, arm_names[tr][sl], 1, (uint8_t)(160 + tr * 4 + sl), BLOCK_AIR, 0);
            g_item_defs[id].armor_slot = (ArmorSlot)(ARMOR_HELMET + sl);
            g_item_defs[id].max_durability = arm_dur[tr][sl];
            g_item_defs[id].armor_defense = arm_def[tr][sl];
        }
    }
}

const BlockDef *block_get_def(BlockId id) {
    if (!g_initialized) blocks_init();
    return &g_block_defs[(uint32_t)id < BLOCK_COUNT ? id : BLOCK_AIR];
}

const ItemDef *item_get_def(ItemId id) {
    if (!g_initialized) blocks_init();
    return &g_item_defs[(uint32_t)id < ITEM_COUNT ? id : ITEM_NONE];
}

bool block_is_solid(BlockId id)       { return block_get_def(id)->solid; }
bool block_is_opaque(BlockId id)      { return block_get_def(id)->opaque; }
bool block_is_transparent(BlockId id) { return block_get_def(id)->transparent; }
bool block_is_fluid(BlockId id)       { return block_get_def(id)->fluid; }
uint8_t block_light_emit(BlockId id)  { return block_get_def(id)->light_emit; }

float block_calc_break_time(BlockId id, ItemId held_item) {
    const BlockDef *b = block_get_def(id);
    if (b->hardness < 0.0f) return -1.0f;
    if (b->hardness == 0.0f) return 0.05f;
    const ItemDef *it = item_get_def(held_item);
    bool right_tool = (b->preferred_tool != TOOL_NONE && it->tool_type == b->preferred_tool);
    float speed = (right_tool && it->mining_speed > 1.0f) ? it->mining_speed : 1.0f;
    bool can_harvest = (b->min_tier == TIER_HAND) || (right_tool && it->tool_tier >= b->min_tier);
    float t = (b->hardness * (can_harvest ? 1.5f : 5.0f)) / speed;
    return t < 0.05f ? 0.05f : t;
}
