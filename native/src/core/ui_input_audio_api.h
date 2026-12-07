#ifndef CZ_CORE_UI_INPUT_AUDIO_API_H
#define CZ_CORE_UI_INPUT_AUDIO_API_H

#include "types.h"
#include "blocks.h"

typedef enum {
    ACT_A = 0,       /* Jump / Confirm */
    ACT_B,           /* Sprint / Back / Cancel */
    ACT_X,           /* Prev Hotbar / Inventory in some contexts */
    ACT_Y,           /* Next Hotbar / Open Inventory / Craft */
    ACT_L1,          /* Place / Use / Interact */
    ACT_R1,          /* Break / Attack */
    ACT_L2,          /* Sneak / Place alt */
    ACT_R2,          /* Break / Attack alt */
    ACT_UP,          /* D-pad Up */
    ACT_DOWN,        /* D-pad Down */
    ACT_LEFT,        /* D-pad Left */
    ACT_RIGHT,       /* D-pad Right */
    ACT_SELECT,      /* Raw btn 12 on R36S: Open Inventory / Combo with START to save&quit */
    ACT_START,       /* Raw btn 13 on R36S: Pause menu */
    ACT_L3,          /* Raw btn 14 on R36S: Toggle Sneak/Sprint or HUD */
    ACT_R3,          /* Right stick click */
    ACT_COUNT
} GameAction;

typedef struct {
    bool down[ACT_COUNT];
    bool pressed[ACT_COUNT];
    bool released[ACT_COUNT];
    float lx, ly;            /* Left stick (-1..1) with deadzone */
    float rx, ry;            /* Right stick (-1..1) with deadzone */

    /* Diagnostics for button test screen */
    char controller_name[64];
    char controller_guid[40];
    bool using_gamepad;
    char last_events[8][48];
    int last_event_count;
} InputState;

typedef enum {
    SCREEN_TITLE = 0,
    SCREEN_NEW_WORLD,
    SCREEN_LOADING,
    SCREEN_PLAYING,
    SCREEN_PAUSE,
    SCREEN_SETTINGS,
    SCREEN_INVENTORY,
    SCREEN_CRAFTING,
    SCREEN_FURNACE,
    SCREEN_CHEST,
    SCREEN_CREATIVE_CATALOG,
    SCREEN_GAMEOVER,
    SCREEN_BUTTON_TEST
} ScreenState;

typedef enum {
    SFX_BREAK = 0,
    SFX_PLACE,
    SFX_STEP,
    SFX_HURT,
    SFX_EAT,
    SFX_BOW,
    SFX_EXPLODE,
    SFX_CREEPER_HISS,
    SFX_PICKUP,
    SFX_UI_MOVE,
    SFX_UI_CONFIRM,
    SFX_LEVEL_UP,
    SFX_SPLASH,
    SFX_COUNT
} SfxId;

typedef struct {
    float look_sensitivity;
    bool invert_y;
    int render_distance;     /* 2..6 chunks */
    float res_scale;         /* 0.5, 0.75, 1.0 */
    bool ao_enabled;
    bool show_hud;
    bool show_fps;
    float sfx_volume;
} GameSettings;

typedef struct {
    ScreenState screen;
    int cursor;
    int scroll;
    int inv_cursor;          /* Selected slot in inventory/chest/furnace */
    int inv_grabbed_slot;    /* -1 if none, else slot index being swapped */
    bool crafting_at_table;
    int32_t open_be_x, open_be_y, open_be_z; /* Currently opened furnace/chest coords */

    /* New world setup options */
    int new_world_mode;      /* 0=Survival, 1=Creative */
    int new_world_diff;      /* 0=Peaceful, 1=Normal, 2=Hard */
    uint32_t new_world_seed;

    /* Toast notification */
    char toast_text[64];
    float toast_timer;
} UIState;

struct GameState;
struct Renderer;

/* Input (ui_io/input.c) - platform-agnostic API */
void input_init(InputState *in);
void input_shutdown(void);
void input_poll(InputState *in, bool *out_quit);

/* Font & 2D text (ui_io/font.c) */
void font_init(void);
void font_draw_text(struct Renderer *r, float x, float y, const char *text, float scale,
                    uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca);
void font_draw_text_shadow(struct Renderer *r, float x, float y, const char *text, float scale,
                           uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca);
float font_measure_width(const char *text, float scale);

/* HUD & Menus (ui_io/hud.c, ui_io/menus.c) */
void ui_init(UIState *ui);
void ui_show_toast(UIState *ui, const char *msg, float duration);
void ui_update(struct GameState *gs, float dt);
void hud_render(struct GameState *gs);
void menus_render(struct GameState *gs);

/* Audio (ui_io/audio.c) */
void audio_init(void);
void audio_shutdown(void);
void audio_play(SfxId sfx, float volume);
void audio_set_master_volume(float vol);

/* Autodemo & Benchmark (ui_io/autodemo.c) */
void autodemo_init(struct GameState *gs, int argc, char **argv);
void autodemo_update(struct GameState *gs, float dt);

#endif /* CZ_CORE_UI_INPUT_AUDIO_API_H */
