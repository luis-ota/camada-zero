#ifndef CZ_CORE_MOBS_API_H
#define CZ_CORE_MOBS_API_H

#include "types.h"
#include "blocks.h"

typedef enum {
    MOB_NONE = 0,
    /* Passive */
    MOB_PIG,
    MOB_COW,
    MOB_SHEEP,
    MOB_CHICKEN,
    /* Hostile */
    MOB_ZOMBIE,
    MOB_SKELETON,
    MOB_CREEPER,
    MOB_SPIDER,
    MOB_SLAGBACK,
    MOB_CINDER_POD,
    MOB_SHARD_ORRERY,
    MOB_TYPE_COUNT
} MobType;

typedef enum {
    MOB_AI_IDLE = 0,
    MOB_AI_WANDER,
    MOB_AI_FLEE,
    MOB_AI_CHASE,
    MOB_AI_ATTACK,
    MOB_AI_FUSE,
    MOB_AI_VOLLEY,
    MOB_AI_PULSE,
    MOB_AI_RECOVER
} MobAIState;

#define ORRERY_PULSE_RADIUS 4.5f

typedef struct {
    MobType type;
    bool active;
    bool hostile;

    float x, y, z;
    float vx, vy, vz;
    float yaw, pitch;
    float width, height;

    float health, max_health;
    float hurt_timer;
    float burn_timer;
    float attack_cooldown;
    float ai_timer;
    float anim_phase;
    float fuse_timer; /* For Creeper: counts up to 1.5s then explodes */
    bool on_ground;
    bool in_water;

    MobAIState ai_state;
    float target_yaw;
} Mob;

typedef struct {
    bool active;
    bool from_player;
    float x, y, z;
    float vx, vy, vz;
    float damage;
    float life;
    bool stuck;
} Projectile;

struct GameState;

/* Mob lifecycle, spawning & AI (mobs/mobs.c, mobs/mob_ai.c) */
void mobs_init(struct GameState *gs);
void mobs_update(struct GameState *gs, float dt);
int mobs_spawn(struct GameState *gs, MobType type, float x, float y, float z);
bool mob_is_hostile(MobType type);
const char *mob_get_name(MobType type);

/* Combat & projectiles (mobs/combat.c) */
bool combat_player_melee_attack(struct GameState *gs);
void combat_fire_arrow(struct GameState *gs, bool from_player, Vec3 origin, Vec3 dir, float speed, float damage);
void combat_damage_mob(struct GameState *gs, int mob_idx, float damage, float kb_x, float kb_y, float kb_z);
void projectiles_update(struct GameState *gs, float dt);

#endif /* CZ_CORE_MOBS_API_H */
