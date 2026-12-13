#ifndef CZ_CORE_BLOCKS_H
#define CZ_CORE_BLOCKS_H

#include "types.h"
#include "geometry.h"

typedef enum {
    BLOCK_AIR = 0,
    BLOCK_GRASS,
    BLOCK_DIRT,
    BLOCK_STONE,
    BLOCK_COBBLESTONE,
    BLOCK_BEDROCK,
    BLOCK_SAND,
    BLOCK_GRAVEL,
    BLOCK_SANDSTONE,
    BLOCK_OAK_LOG,
    BLOCK_BIRCH_LOG,
    BLOCK_SPRUCE_LOG,
    BLOCK_OAK_PLANKS,
    BLOCK_BIRCH_PLANKS,
    BLOCK_SPRUCE_PLANKS,
    BLOCK_OAK_LEAVES,
    BLOCK_BIRCH_LEAVES,
    BLOCK_SPRUCE_LEAVES,
    BLOCK_GLASS,
    BLOCK_BRICK,
    BLOCK_COAL_ORE,
    BLOCK_IRON_ORE,
    BLOCK_GOLD_ORE,
    BLOCK_DIAMOND_ORE,
    BLOCK_REDSTONE_ORE,
    BLOCK_LAPIS_ORE,
    BLOCK_COAL_BLOCK,
    BLOCK_IRON_BLOCK,
    BLOCK_GOLD_BLOCK,
    BLOCK_DIAMOND_BLOCK,
    BLOCK_CRAFTING_TABLE,
    BLOCK_FURNACE,
    BLOCK_FURNACE_LIT,
    BLOCK_CHEST,
    BLOCK_TORCH,
    BLOCK_GLOWSTONE,
    BLOCK_OBSIDIAN,
    BLOCK_TNT,
    BLOCK_WATER,
    BLOCK_LAVA,
    BLOCK_SNOW_BLOCK,
    BLOCK_SNOW_LAYER,
    BLOCK_ICE,
    BLOCK_WOOL_WHITE,
    BLOCK_WOOL_RED,
    BLOCK_WOOL_BLUE,
    BLOCK_WOOL_GREEN,
    BLOCK_WOOL_YELLOW,
    BLOCK_FARMLAND,
    BLOCK_WHEAT,
    BLOCK_BED,
    BLOCK_LADDER,
    BLOCK_DOOR,
    BLOCK_WOOD_SLAB,
    BLOCK_STONE_SLAB,
    BLOCK_TALL_GRASS,
    BLOCK_FLOWER_RED,
    BLOCK_FLOWER_YELLOW,
    BLOCK_CACTUS,
    BLOCK_SUGAR_CANE,
    BLOCK_MOSSY_COBBLE,
    BLOCK_CLAY,
    BLOCK_CINDERSTONE,
    BLOCK_ENDSTONE,
    BLOCK_GLOW_CRYSTAL,
    BLOCK_VOID_BRICK,
    BLOCK_EMBER_ORE,
    BLOCK_NETHER_GATE,
    BLOCK_END_GATE,
    BLOCK_STAR_CORE,
    BLOCK_COUNT
} BlockId;

typedef enum {
    RENDER_SHAPE_CUBE = 0,
    RENDER_SHAPE_CROSS,       /* Tall grass, flowers, sugar cane, wheat */
    RENDER_SHAPE_TORCH,       /* Torch stick */
    RENDER_SHAPE_SLAB,        /* Half-height block */
    RENDER_SHAPE_FLUID,       /* Water, lava */
    RENDER_SHAPE_SNOW_LAYER,  /* Thin snow layer */
    RENDER_SHAPE_DOOR,        /* Thin hinged door panel */
    RENDER_SHAPE_LADDER,      /* Thin wall-mounted ladder */
    RENDER_SHAPE_BED,         /* Half-height bed */
    RENDER_SHAPE_CACTUS       /* Slightly inset cube */
} BlockRenderShape;

typedef enum {
    TOOL_NONE = 0,
    TOOL_PICKAXE,
    TOOL_AXE,
    TOOL_SHOVEL,
    TOOL_SWORD,
    TOOL_HOE,
    TOOL_BOW
} ToolType;

typedef enum {
    TIER_HAND = 0,
    TIER_WOOD = 1,
    TIER_STONE = 2,
    TIER_IRON = 3,
    TIER_GOLD = 4,
    TIER_DIAMOND = 5
} ToolTier;

typedef enum {
    ARMOR_NONE = 0,
    ARMOR_HELMET,
    ARMOR_CHESTPLATE,
    ARMOR_LEGGINGS,
    ARMOR_BOOTS
} ArmorSlot;

typedef enum {
    ITEM_NONE = 0,
    /* 1 .. BLOCK_COUNT-1 correspond directly to BlockId */
    ITEM_STICK = 100,
    ITEM_COAL,
    ITEM_IRON_INGOT,
    ITEM_GOLD_INGOT,
    ITEM_DIAMOND,
    ITEM_REDSTONE,
    ITEM_LAPIS,
    ITEM_FLINT,
    ITEM_STRING,
    ITEM_FEATHER,
    ITEM_LEATHER,
    ITEM_GUNPOWDER,
    ITEM_BONE,
    ITEM_WHEAT_SEEDS,
    ITEM_WHEAT_ITEM,
    ITEM_CLAY_BALL,
    ITEM_BRICK_ITEM,

    /* Food */
    ITEM_APPLE,
    ITEM_BREAD,
    ITEM_RAW_PORK,
    ITEM_COOKED_PORK,
    ITEM_RAW_BEEF,
    ITEM_COOKED_BEEF,
    ITEM_RAW_CHICKEN,
    ITEM_COOKED_CHICKEN,
    ITEM_ROTTEN_FLESH,

    /* Buckets & ranged */
    ITEM_BUCKET_EMPTY,
    ITEM_BUCKET_WATER,
    ITEM_BUCKET_LAVA,
    ITEM_BOW,
    ITEM_ARROW,

    /* Tools: Wood */
    ITEM_WOOD_PICKAXE,
    ITEM_WOOD_AXE,
    ITEM_WOOD_SHOVEL,
    ITEM_WOOD_SWORD,
    ITEM_WOOD_HOE,
    /* Tools: Stone */
    ITEM_STONE_PICKAXE,
    ITEM_STONE_AXE,
    ITEM_STONE_SHOVEL,
    ITEM_STONE_SWORD,
    ITEM_STONE_HOE,
    /* Tools: Iron */
    ITEM_IRON_PICKAXE,
    ITEM_IRON_AXE,
    ITEM_IRON_SHOVEL,
    ITEM_IRON_SWORD,
    ITEM_IRON_HOE,
    /* Tools: Gold */
    ITEM_GOLD_PICKAXE,
    ITEM_GOLD_AXE,
    ITEM_GOLD_SHOVEL,
    ITEM_GOLD_SWORD,
    ITEM_GOLD_HOE,
    /* Tools: Diamond */
    ITEM_DIAMOND_PICKAXE,
    ITEM_DIAMOND_AXE,
    ITEM_DIAMOND_SHOVEL,
    ITEM_DIAMOND_SWORD,
    ITEM_DIAMOND_HOE,

    /* Armor: Leather */
    ITEM_LEATHER_HELMET,
    ITEM_LEATHER_CHESTPLATE,
    ITEM_LEATHER_LEGGINGS,
    ITEM_LEATHER_BOOTS,
    /* Armor: Iron */
    ITEM_IRON_HELMET,
    ITEM_IRON_CHESTPLATE,
    ITEM_IRON_LEGGINGS,
    ITEM_IRON_BOOTS,
    /* Armor: Gold */
    ITEM_GOLD_HELMET,
    ITEM_GOLD_CHESTPLATE,
    ITEM_GOLD_LEGGINGS,
    ITEM_GOLD_BOOTS,
    /* Armor: Diamond */
    ITEM_DIAMOND_HELMET,
    ITEM_DIAMOND_CHESTPLATE,
    ITEM_DIAMOND_LEGGINGS,
    ITEM_DIAMOND_BOOTS,

    ITEM_COUNT
} ItemId;

typedef struct {
    BlockId id;
    const char *name;
    uint8_t tile_top;
    uint8_t tile_side;
    uint8_t tile_bottom;
    uint8_t tile_front;       /* For directional blocks like furnace/chest */
    BlockRenderShape shape;
    bool opaque;              /* Occludes neighbor faces & casts AO */
    bool solid;               /* Player/mob collision */
    bool transparent;         /* Rendered in cutout/translucent pass */
    bool fluid;               /* Water or lava */
    bool gravity;             /* Sand, gravel */
    bool flammable;
    bool replaceable;         /* Can be overwritten when placing blocks (air, water, tall grass) */
    uint8_t light_emit;       /* 0..15 block light emission */
    uint8_t light_opacity;    /* 0..15 light reduction passing through */
    float hardness;           /* Base break time in seconds (< 0 means unbreakable) */
    ToolType preferred_tool;
    ToolTier min_tier;        /* Minimum tool tier required to drop item */
    ItemId drop_item;
    uint8_t drop_min;
    uint8_t drop_max;
} BlockDef;

typedef struct {
    ItemId id;
    const char *name;
    uint8_t max_stack;
    uint8_t icon_tile;        /* Atlas tile index for 2D UI icon */
    BlockId places_block;     /* BLOCK_AIR if not a placeable block */
    ToolType tool_type;
    ToolTier tool_tier;
    uint16_t max_durability;
    float attack_damage;
    float mining_speed;
    ArmorSlot armor_slot;
    uint8_t armor_defense;
    uint8_t food_hunger;      /* Hunger points restored (0..20) */
    float food_saturation;
    uint16_t fuel_ticks;      /* Furnace burn time in ticks (20 ticks/sec) */
} ItemDef;

typedef struct {
    ItemId id;
    uint8_t count;
    uint16_t durability;      /* Remaining durability for tools/armor */
} ItemStack;

/* Lookup functions implemented in world/blocks.c */
void blocks_init(void);
const BlockDef *block_get_def(BlockId id);
const ItemDef *item_get_def(ItemId id);
bool block_is_solid(BlockId id);
bool block_is_opaque(BlockId id);
bool block_is_transparent(BlockId id);
bool block_is_fluid(BlockId id);
uint8_t block_light_emit(BlockId id);
float block_calc_break_time(BlockId id, ItemId held_item);

#endif /* CZ_CORE_BLOCKS_H */
