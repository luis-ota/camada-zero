#include "core/ui_input_audio_api.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#define STICK_DEADZONE 0.18f

static SDL_GameController *g_controller = NULL;
static SDL_Joystick *g_joystick = NULL;
static SDL_JoystickID g_joy_id = -1;
static bool g_is_r36s_pad = false;

static bool g_raw_down[ACT_COUNT];
static bool g_kbd_down[ACT_COUNT];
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
                g_is_r36s_pad = true;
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
                g_is_r36s_pad = false;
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
            g_is_r36s_pad = false;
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
    g_is_r36s_pad = false;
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
static int map_raw_joy_button(uint8_t btn, bool has_gc) {
    switch (btn) {
        case 12: return ACT_SELECT;
        case 13: return ACT_START;
        case 14: return ACT_L3;
        case 15: return ACT_R3;
        default: break;
    }
    if (has_gc) return -1;
    switch (btn) {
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
    memset(g_raw_down, 0, sizeof(g_raw_down));
    memset(g_kbd_down, 0, sizeof(g_kbd_down));
    memset(g_joy_btn_down, 0, sizeof(g_joy_btn_down));
    memset(g_joy_hat_down, 0, sizeof(g_joy_hat_down));
    memset(g_mouse_btn_down, 0, sizeof(g_mouse_btn_down));
    g_mouse_rx = 0.0f;
    g_mouse_ry = 0.0f;
    g_wheel_dir = 0;

    if ((SDL_WasInit(SDL_INIT_GAMECONTROLLER) & SDL_INIT_GAMECONTROLLER) == 0) {
        SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK);
    }
    SDL_GameControllerEventState(SDL_ENABLE);
    SDL_JoystickEventState(SDL_ENABLE);
    open_first_controller(in);
}

void input_shutdown(void) {
    close_controller(NULL);
}

void input_poll(InputState *in, bool *out_quit) {
    if (out_quit) *out_quit = false;

    bool prev_down[ACT_COUNT];
    memcpy(prev_down, in->down, sizeof(prev_down));

    g_mouse_rx = 0.0f;
    g_mouse_ry = 0.0f;
    g_wheel_dir = 0;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT:
                if (out_quit) *out_quit = true;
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
                if (g_is_r36s_pad) break;
                bool is_down = (ev.type == SDL_CONTROLLERBUTTONDOWN);
                int act = map_gc_button(ev.cbutton.button);
                if (act >= 0 && act < ACT_COUNT) {
                    g_raw_down[act] = is_down;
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
                bool is_down = (ev.type == SDL_JOYBUTTONDOWN);
                int act = map_raw_joy_button(ev.jbutton.button, g_controller != NULL);
                if (act >= 0 && act < ACT_COUNT) {
                    g_joy_btn_down[act] = is_down;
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
                uint8_t val = ev.jhat.value;
                g_joy_hat_down[0] = (val & SDL_HAT_UP) != 0;
                g_joy_hat_down[1] = (val & SDL_HAT_DOWN) != 0;
                g_joy_hat_down[2] = (val & SDL_HAT_LEFT) != 0;
                g_joy_hat_down[3] = (val & SDL_HAT_RIGHT) != 0;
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
                } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                    g_mouse_btn_down[1] = is_down;
                }
                break;
            }

            case SDL_MOUSEWHEEL: {
                if (ev.wheel.y > 0) g_wheel_dir = -1;
                else if (ev.wheel.y < 0) g_wheel_dir = 1;
                break;
            }

            case SDL_KEYDOWN:
            case SDL_KEYUP: {
                bool is_down = (ev.type == SDL_KEYDOWN);
                switch (ev.key.keysym.sym) {
                    case SDLK_SPACE:
                    case SDLK_RETURN:    g_kbd_down[ACT_A] = is_down; break;
                    case SDLK_LSHIFT:
                    case SDLK_RSHIFT:
                    case SDLK_BACKSPACE: g_kbd_down[ACT_B] = is_down; break;
                    case SDLK_e:
                    case SDLK_q:         g_kbd_down[ACT_X] = is_down; break;
                    case SDLK_r:         g_kbd_down[ACT_Y] = is_down; break;
                    case SDLK_x:         g_kbd_down[ACT_R1] = is_down; break;
                    case SDLK_c:
                    case SDLK_v:         g_kbd_down[ACT_L1] = is_down; break;
                    case SDLK_LCTRL:
                    case SDLK_RCTRL:     g_kbd_down[ACT_L2] = is_down; break;
                    case SDLK_UP:        g_kbd_down[ACT_UP] = is_down; break;
                    case SDLK_DOWN:      g_kbd_down[ACT_DOWN] = is_down; break;
                    case SDLK_LEFT:
                    case SDLK_LEFTBRACKET:  g_kbd_down[ACT_LEFT] = is_down; break;
                    case SDLK_RIGHT:
                    case SDLK_RIGHTBRACKET: g_kbd_down[ACT_RIGHT] = is_down; break;
                    case SDLK_ESCAPE:    g_kbd_down[ACT_START] = is_down; break;
                    case SDLK_F3:
                    case SDLK_TAB:       g_kbd_down[ACT_SELECT] = is_down; break;
                    case SDLK_F5:        g_kbd_down[ACT_L3] = is_down; break;
                    default: break;
                }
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

    if (g_controller && !g_is_r36s_pad) {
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
        bool d = g_raw_down[i] || g_kbd_down[i] || g_joy_btn_down[i];
        if (i == ACT_L2 && trig_l2) d = true;
        if (i == ACT_R2 && trig_r2) d = true;
        if (i == ACT_R1 && g_mouse_btn_down[0]) d = true;
        if (i == ACT_L1 && g_mouse_btn_down[1]) d = true;
        if (i == ACT_UP && g_joy_hat_down[0]) d = true;
        if (i == ACT_DOWN && g_joy_hat_down[1]) d = true;
        if (i == ACT_LEFT && (g_joy_hat_down[2] || g_wheel_dir < 0)) d = true;
        if (i == ACT_RIGHT && (g_joy_hat_down[3] || g_wheel_dir > 0)) d = true;

        in->down[i] = d;
        in->pressed[i] = d && !prev_down[i];
        in->released[i] = !d && prev_down[i];
    }
}
