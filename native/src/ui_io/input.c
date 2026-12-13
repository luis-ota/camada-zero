#include "core/ui_input_audio_api.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#define STICK_DEADZONE 0.18f

static SDL_GameController *g_controller = NULL;
static SDL_Joystick *g_joystick = NULL;
static SDL_JoystickID g_joy_id = -1;
static uint8_t g_kbd_down[ACT_COUNT]; /* One bit per keyboard alias. */
static bool g_joy_btn_down[ACT_COUNT];
static bool g_joy_hat_down[4]; /* up, down, left, right */
static bool g_mouse_btn_down[2]; /* 0=LMB(R1), 1=RMB(L1) */
static float g_mouse_rx = 0.0f;
static float g_mouse_ry = 0.0f;
static int g_wheel_dir = 0;

static void log_event(InputState *in, const char *msg) {
    if (!in || !msg) return;
    if (in->last_event_count < 8) {
        snprintf(in->last_events[in->last_event_count], 48, "%s", msg);
        in->last_event_count++;
    } else {
        for (int i = 0; i < 7; i++) {
            memcpy(in->last_events[i], in->last_events[i + 1], 48);
        }
        snprintf(in->last_events[7], 48, "%s", msg);
    }
}

static float apply_deadzone(float v, float dz) {
    float av = fabsf(v);
    if (av < dz) return 0.0f;
    float sign = v < 0.0f ? -1.0f : 1.0f;
    float norm = (av - dz) / (1.0f - dz);
    if (norm > 1.0f) norm = 1.0f;
    return sign * norm;
}

static bool is_r36s_gamepad(int dev_index) {
    const char *jname = SDL_JoystickNameForIndex(dev_index);
    if (jname && (strstr(jname, "GO-Super") != NULL || strstr(jname, "retrogame") != NULL)) {
        return true;
    }
    SDL_JoystickGUID guid = SDL_JoystickGetDeviceGUID(dev_index);
    char gstr[40];
    SDL_JoystickGetGUIDString(guid, gstr, sizeof(gstr));
    if (strcmp(gstr, "190000004b4800000011000000010000") == 0) {
        return true;
    }
    return false;
}

static void open_first_controller(InputState *in) {
    int num = SDL_NumJoysticks();

    /* First pass: detect R36S GO-Super Gamepad and open as raw SDL_Joystick so
     * SDL2's built-in Xbox GameController layout never swaps physical A/B/X/Y.
     * Verified against R36S /etc/emulationstation/es_input.cfg:
     *   b0=B(bottom), b1=A(right), b2=X(top), b3=Y(left),
     *   b4=L1, b5=R1, b6=L2, b7=R2,
     *   b8=UP, b9=DOWN, b10=LEFT, b11=RIGHT,
     *   b12=SELECT, b13=START, b14=L3, b15=R3.
     */
    for (int i = 0; i < num; i++) {
        if (is_r36s_gamepad(i)) {
            g_joystick = SDL_JoystickOpen(i);
            if (g_joystick) {
                g_controller = NULL;
                g_joy_id = SDL_JoystickInstanceID(g_joystick);
                const char *name = SDL_JoystickName(g_joystick);
                snprintf(in->controller_name, sizeof(in->controller_name), "%s (R36S)",
                         name ? name : "GO-Super Gamepad");
                SDL_JoystickGUID guid = SDL_JoystickGetGUID(g_joystick);
                SDL_JoystickGetGUIDString(guid, in->controller_guid, sizeof(in->controller_guid));
                in->using_gamepad = true;
                log_event(in, "R36S GO-Super Gamepad connected");
                return;
            }
        }
    }

    /* Second pass: standard PC/USB GameController */
    for (int i = 0; i < num; i++) {
        if (SDL_IsGameController(i)) {
            g_controller = SDL_GameControllerOpen(i);
            if (g_controller) {
                g_joystick = SDL_GameControllerGetJoystick(g_controller);
                g_joy_id = SDL_JoystickInstanceID(g_joystick);
                const char *name = SDL_GameControllerName(g_controller);
                snprintf(in->controller_name, sizeof(in->controller_name), "%s",
                         name ? name : "Unknown Controller");
                SDL_JoystickGUID guid = SDL_JoystickGetGUID(g_joystick);
                SDL_JoystickGetGUIDString(guid, in->controller_guid, sizeof(in->controller_guid));
                in->using_gamepad = true;
                log_event(in, "GameController connected");
                return;
            }
        }
    }

    /* Fallback: generic raw joystick */
    for (int i = 0; i < num; i++) {
        g_joystick = SDL_JoystickOpen(i);
        if (g_joystick) {
            g_controller = NULL;
            g_joy_id = SDL_JoystickInstanceID(g_joystick);
            const char *name = SDL_JoystickName(g_joystick);
            snprintf(in->controller_name, sizeof(in->controller_name), "%s",
                     name ? name : "Raw Joystick");
            SDL_JoystickGUID guid = SDL_JoystickGetGUID(g_joystick);
            SDL_JoystickGetGUIDString(guid, in->controller_guid, sizeof(in->controller_guid));
            in->using_gamepad = true;
            log_event(in, "Raw Joystick connected");
            return;
        }
    }

    snprintf(in->controller_name, sizeof(in->controller_name), "Keyboard + Mouse");
    snprintf(in->controller_guid, sizeof(in->controller_guid), "none");
    in->using_gamepad = false;
}

static void close_controller(InputState *in) {
    if (g_controller) {
        SDL_GameControllerClose(g_controller);
        g_controller = NULL;
        g_joystick = NULL;
    } else if (g_joystick) {
        SDL_JoystickClose(g_joystick);
        g_joystick = NULL;
    }
    g_joy_id = -1;
    memset(g_joy_btn_down, 0, sizeof(g_joy_btn_down));
    memset(g_joy_hat_down, 0, sizeof(g_joy_hat_down));
    if (in) {
        in->using_gamepad = false;
        snprintf(in->controller_name, sizeof(in->controller_name), "Keyboard + Mouse");
        snprintf(in->controller_guid, sizeof(in->controller_guid), "none");
    }
}

static int map_gc_button(uint8_t btn) {
    switch (btn) {
        case SDL_CONTROLLER_BUTTON_A:             return ACT_A;
        case SDL_CONTROLLER_BUTTON_B:             return ACT_B;
        case SDL_CONTROLLER_BUTTON_X:             return ACT_X;
        case SDL_CONTROLLER_BUTTON_Y:             return ACT_Y;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  return ACT_L1;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return ACT_R1;
        case SDL_CONTROLLER_BUTTON_DPAD_UP:       return ACT_UP;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:     return ACT_DOWN;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:     return ACT_LEFT;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:    return ACT_RIGHT;
        case SDL_CONTROLLER_BUTTON_BACK:          return ACT_SELECT;
        case SDL_CONTROLLER_BUTTON_START:         return ACT_START;
        case SDL_CONTROLLER_BUTTON_LEFTSTICK:     return ACT_L3;
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK:    return ACT_R3;
        default: return -1;
    }
}

/* Exact R36S GO-Super Gamepad raw joystick button mapping
 * (matches physical silkscreen labels & /etc/emulationstation/es_input.cfg):
 *   0=B (bottom), 1=A (right), 2=X (top), 3=Y (left),
 *   4=L1, 5=R1, 6=L2, 7=R2,
 *   8=UP, 9=DOWN, 10=LEFT, 11=RIGHT,
 *   12=SELECT, 13=START, 14=L3, 15=R3
 */
static int map_raw_joy_button(uint8_t btn) {
    switch (btn) {
        case 12: return ACT_SELECT;
        case 13: return ACT_START;
        case 14: return ACT_L3;
        case 15: return ACT_R3;
        case 0:  return ACT_B;
        case 1:  return ACT_A;
        case 2:  return ACT_X;
        case 3:  return ACT_Y;
        case 4:  return ACT_L1;
        case 5:  return ACT_R1;
        case 6:  return ACT_L2;
        case 7:  return ACT_R2;
        case 8:  return ACT_UP;
        case 9:  return ACT_DOWN;
        case 10: return ACT_LEFT;
        case 11: return ACT_RIGHT;
        default: return -1;
    }
}

static const char *action_short_name(int act) {
    static const char *names[ACT_COUNT] = {
        "A", "B", "X", "Y", "L1", "R1", "L2", "R2",
        "UP", "DOWN", "LEFT", "RIGHT", "SELECT", "START", "L3", "R3"
    };
    if (act >= 0 && act < ACT_COUNT) return names[act];
    return "?";
}

void input_init(InputState *in) {
    memset(in, 0, sizeof(*in));
    close_controller(NULL);
    memset(g_kbd_down, 0, sizeof(g_kbd_down));
    memset(g_joy_btn_down, 0, sizeof(g_joy_btn_down));
    memset(g_joy_hat_down, 0, sizeof(g_joy_hat_down));
    memset(g_mouse_btn_down, 0, sizeof(g_mouse_btn_down));
    g_mouse_rx = 0.0f;
    g_mouse_ry = 0.0f;
    g_wheel_dir = 0;

    if ((SDL_WasInit(SDL_INIT_GAMECONTROLLER) & SDL_INIT_GAMECONTROLLER) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
            fprintf(stderr, "Controller input unavailable: %s\n", SDL_GetError());
            close_controller(in);
            return;
        }
    }
    SDL_GameControllerEventState(SDL_ENABLE);
    SDL_JoystickEventState(SDL_ENABLE);
    open_first_controller(in);
}

void input_shutdown(void) {
    close_controller(NULL);
}

/* Preserve transitions even when a complete tap arrives between two frames. */
static void update_action(InputState *in, int act, bool trigger) {
    bool down = g_kbd_down[act] || g_joy_btn_down[act] || trigger;
    if (act >= ACT_UP && act <= ACT_RIGHT) down |= g_joy_hat_down[act - ACT_UP];
    if (act == ACT_R1) down |= g_mouse_btn_down[0];
    if (act == ACT_L1) down |= g_mouse_btn_down[1];
    if (act == ACT_LEFT) down |= g_wheel_dir < 0;
    if (act == ACT_RIGHT) down |= g_wheel_dir > 0;
    if (down != in->down[act]) {
        if (down) in->pressed[act] = true;
        else in->released[act] = true;
        in->down[act] = down;
    }
}

static void key_action(InputState *in, SDL_Keycode key, bool down) {
    static const SDL_Keycode bindings[ACT_COUNT][3] = {
        [ACT_A] = { SDLK_SPACE, SDLK_RETURN },
        [ACT_B] = { SDLK_LSHIFT, SDLK_RSHIFT, SDLK_BACKSPACE },
        [ACT_X] = { SDLK_TAB }, [ACT_Y] = { SDLK_y },
        [ACT_R1] = { SDLK_x, SDLK_f }, [ACT_L1] = { SDLK_c, SDLK_r, SDLK_v },
        [ACT_L2] = { SDLK_LCTRL, SDLK_RCTRL }, [ACT_R2] = { SDLK_z },
        [ACT_UP] = { SDLK_UP }, [ACT_DOWN] = { SDLK_DOWN },
        [ACT_LEFT] = { SDLK_LEFT, SDLK_LEFTBRACKET, SDLK_q },
        [ACT_RIGHT] = { SDLK_RIGHT, SDLK_RIGHTBRACKET, SDLK_e },
        [ACT_START] = { SDLK_ESCAPE }, [ACT_SELECT] = { SDLK_F3 },
        [ACT_L3] = { SDLK_F5 }, [ACT_R3] = { SDLK_F6 }
    };
    for (int act = 0; act < ACT_COUNT; act++) {
        for (int i = 0; i < 3 && bindings[act][i]; i++) {
            if (bindings[act][i] != key) continue;
            uint8_t bit = (uint8_t)(1u << i);
            if (down) g_kbd_down[act] |= bit;
            else g_kbd_down[act] &= (uint8_t)~bit;
            update_action(in, act, false);
            return;
        }
    }
}

void input_poll(InputState *in, bool *out_quit) {
    if (out_quit) *out_quit = false;

    memset(in->pressed, 0, sizeof(in->pressed));
    memset(in->released, 0, sizeof(in->released));

    g_mouse_rx = 0.0f;
    g_mouse_ry = 0.0f;
    g_wheel_dir = 0;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT:
                if (out_quit) *out_quit = true;
                break;

            case SDL_WINDOWEVENT:
                if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                    memset(g_kbd_down, 0, sizeof(g_kbd_down));
                    memset(g_mouse_btn_down, 0, sizeof(g_mouse_btn_down));
                    g_mouse_rx = g_mouse_ry = 0.0f;
                }
                break;

            case SDL_CONTROLLERDEVICEADDED:
                if (!g_controller && !g_joystick) {
                    open_first_controller(in);
                }
                break;

            case SDL_CONTROLLERDEVICEREMOVED:
                if (g_controller && ev.cdevice.which == g_joy_id) {
                    log_event(in, "Controller removed");
                    close_controller(in);
                    open_first_controller(in);
                }
                break;

            case SDL_JOYDEVICEADDED:
                if (!g_joystick) {
                    open_first_controller(in);
                }
                break;

            case SDL_JOYDEVICEREMOVED:
                if (g_joystick && ev.jdevice.which == g_joy_id) {
                    log_event(in, "Joystick removed");
                    close_controller(in);
                    open_first_controller(in);
                }
                break;

            case SDL_CONTROLLERBUTTONDOWN:
            case SDL_CONTROLLERBUTTONUP: {
                if (!g_controller || ev.cbutton.which != g_joy_id) break;
                bool is_down = (ev.type == SDL_CONTROLLERBUTTONDOWN);
                int act = map_gc_button(ev.cbutton.button);
                if (act >= 0 && act < ACT_COUNT) {
                    g_joy_btn_down[act] = is_down;
                    update_action(in, act, false);
                    if (is_down) {
                        char buf[48];
                        snprintf(buf, sizeof(buf), "GC btn %d -> %s", ev.cbutton.button, action_short_name(act));
                        log_event(in, buf);
                    }
                }
                in->using_gamepad = true;
                break;
            }

            case SDL_JOYBUTTONDOWN:
            case SDL_JOYBUTTONUP: {
                /* Allow synthetic device zero for the headless input harness. */
                if (g_controller || ev.jbutton.which != (g_joystick ? g_joy_id : 0)) break;
                bool is_down = (ev.type == SDL_JOYBUTTONDOWN);
                int act = map_raw_joy_button(ev.jbutton.button);
                if (act >= 0 && act < ACT_COUNT) {
                    g_joy_btn_down[act] = is_down;
                    update_action(in, act, false);
                    if (is_down) {
                        char buf[48];
                        snprintf(buf, sizeof(buf), "JOY btn %d -> %s", ev.jbutton.button, action_short_name(act));
                        log_event(in, buf);
                    }
                }
                in->using_gamepad = true;
                break;
            }

            case SDL_JOYHATMOTION: {
                if (g_controller || ev.jhat.which != (g_joystick ? g_joy_id : 0) || ev.jhat.hat != 0) break;
                uint8_t val = ev.jhat.value;
                g_joy_hat_down[0] = (val & SDL_HAT_UP) != 0;
                g_joy_hat_down[1] = (val & SDL_HAT_DOWN) != 0;
                g_joy_hat_down[2] = (val & SDL_HAT_LEFT) != 0;
                g_joy_hat_down[3] = (val & SDL_HAT_RIGHT) != 0;
                for (int act = ACT_UP; act <= ACT_RIGHT; act++) update_action(in, act, false);
                in->using_gamepad = true;
                break;
            }

            case SDL_MOUSEMOTION: {
                if (SDL_GetRelativeMouseMode() || (ev.motion.state & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK))) {
                    g_mouse_rx += (float)ev.motion.xrel * 0.08f;
                    g_mouse_ry += (float)ev.motion.yrel * 0.08f;
                }
                break;
            }

            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP: {
                bool is_down = (ev.type == SDL_MOUSEBUTTONDOWN);
                if (ev.button.button == SDL_BUTTON_LEFT) {
                    g_mouse_btn_down[0] = is_down;
                    update_action(in, ACT_R1, false);
                } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                    g_mouse_btn_down[1] = is_down;
                    update_action(in, ACT_L1, false);
                }
                break;
            }

            case SDL_MOUSEWHEEL: {
                if (ev.wheel.y > 0) g_wheel_dir = -1;
                else if (ev.wheel.y < 0) g_wheel_dir = 1;
                if (ev.wheel.y) in->pressed[g_wheel_dir < 0 ? ACT_LEFT : ACT_RIGHT] = true;
                break;
            }

            case SDL_KEYDOWN:
            case SDL_KEYUP: {
                bool is_down = (ev.type == SDL_KEYDOWN);
                if (!ev.key.repeat) key_action(in, ev.key.keysym.sym, is_down);
                if (is_down && !ev.key.repeat) {
                    char buf[48];
                    snprintf(buf, sizeof(buf), "KEY %s", SDL_GetKeyName(ev.key.keysym.sym));
                    log_event(in, buf);
                }
                break;
            }

            default:
                break;
        }
    }

    /* Read analog sticks & triggers */
    float lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f;
    bool trig_l2 = false, trig_r2 = false;

    if (g_controller) {
        lx = (float)SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
        ly = (float)SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
        rx = (float)SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f;
        ry = (float)SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;

        float l2v = (float)SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT) / 32767.0f;
        float r2v = (float)SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) / 32767.0f;
        trig_l2 = (l2v > 0.35f);
        trig_r2 = (r2v > 0.35f);
    } else if (g_joystick) {
        int naxes = SDL_JoystickNumAxes(g_joystick);
        if (naxes >= 2) {
            lx = (float)SDL_JoystickGetAxis(g_joystick, 0) / 32767.0f;
            ly = (float)SDL_JoystickGetAxis(g_joystick, 1) / 32767.0f;
        }
        if (naxes >= 4) {
            rx = (float)SDL_JoystickGetAxis(g_joystick, 2) / 32767.0f;
            ry = (float)SDL_JoystickGetAxis(g_joystick, 3) / 32767.0f;
        }
    }

    lx = apply_deadzone(lx, STICK_DEADZONE);
    ly = apply_deadzone(ly, STICK_DEADZONE);
    rx = apply_deadzone(rx, STICK_DEADZONE);
    ry = apply_deadzone(ry, STICK_DEADZONE);

    /* Combine keyboard WASD + IJKL + mouse look */
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    if (keys) {
        if (keys[SDL_SCANCODE_A]) lx -= 1.0f;
        if (keys[SDL_SCANCODE_D]) lx += 1.0f;
        if (keys[SDL_SCANCODE_W]) ly -= 1.0f;
        if (keys[SDL_SCANCODE_S]) ly += 1.0f;
        if (keys[SDL_SCANCODE_J]) rx -= 0.8f;
        if (keys[SDL_SCANCODE_L]) rx += 0.8f;
        if (keys[SDL_SCANCODE_I]) ry -= 0.8f;
        if (keys[SDL_SCANCODE_K]) ry += 0.8f;
    }

    rx += g_mouse_rx;
    ry += g_mouse_ry;

    in->lx = cz_clampf(lx, -1.0f, 1.0f);
    in->ly = cz_clampf(ly, -1.0f, 1.0f);
    in->rx = cz_clampf(rx, -1.5f, 1.5f);
    in->ry = cz_clampf(ry, -1.5f, 1.5f);

    for (int i = 0; i < ACT_COUNT; i++) {
        update_action(in, i, (i == ACT_L2 && trig_l2) || (i == ACT_R2 && trig_r2));
    }
}
