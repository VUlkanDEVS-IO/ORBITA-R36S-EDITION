#define _POSIX_C_SOURCE 200809L
#include "orbita_input.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define ORBITA_R36S_GO_SUPER_GUID "1900bb3e4b4800000011000000010000"
#define ORBITA_R36S_GO_SUPER_MAPPING \
    "1900bb3e4b4800000011000000010000,GO-Super Gamepad," \
    "a:b1,b:b0,back:b12,dpdown:b9,dpleft:b10,dpright:b11,dpup:b8," \
    "guide:b16,leftshoulder:b4,leftstick:b14,lefttrigger:b6," \
    "leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b15,righttrigger:b7," \
    "rightx:a2,righty:a3,start:b13,x:b2,y:b3,platform:Linux,"

static SDL_GameController *g_controller;
static SDL_Joystick *g_joystick;
static SDL_JoystickID g_instance = -1;
static int g_subsystem_owned;
static int g_r36s_mapping_registered;

static void register_r36s_mapping(void) {
    if (g_r36s_mapping_registered) return;
    int rc = SDL_GameControllerAddMapping(ORBITA_R36S_GO_SUPER_MAPPING);
    if (rc >= 0) {
        fprintf(stderr, "[ORBITA-ARKOS][INPUT] GO-Super mapping registered (rc=%d)\n", rc);
    } else {
        fprintf(stderr, "[ORBITA-ARKOS][INPUT] GO-Super mapping unavailable: %s\n", SDL_GetError());
    }
    g_r36s_mapping_registered = 1;
}

static int is_r36s_go_super(SDL_Joystick *joystick) {
    if (!joystick) return 0;
    char guid[33] = {0};
    SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(joystick), guid, sizeof(guid));
    const char *name = SDL_JoystickName(joystick);
    return strcmp(guid, ORBITA_R36S_GO_SUPER_GUID) == 0 ||
           (name && strcmp(name, "GO-Super Gamepad") == 0);
}

static float axis_norm(Sint16 v);

static float mapped_trigger(Sint16 value) {
    float result = axis_norm(value);
    return result > 0.0f ? result : 0.0f;
}

static float axis_norm(Sint16 v) {
    if (v < 0) return (float)v / 32768.0f;
    return (float)v / 32767.0f;
}
static float trigger_norm(Sint16 v) {
    float x = ((float)v + 32768.0f) / 65535.0f;
    if (x < 0.0f) return 0.0f;
    if (x > 1.0f) return 1.0f;
    return x;
}
static void radial_deadzone(float *x, float *y, float deadzone) {
    float mag = sqrtf((*x) * (*x) + (*y) * (*y));
    if (mag <= deadzone) { *x = 0.0f; *y = 0.0f; return; }
    if (mag > 1.0f) mag = 1.0f;
    float scaled = (mag - deadzone) / (1.0f - deadzone);
    float factor = scaled / mag;
    *x *= factor;
    *y *= factor;
}

static void try_open_controller(void) {
    if (g_controller || g_joystick) return;
    register_r36s_mapping();
    SDL_GameControllerUpdate();
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_IsGameController(i)) {
            g_controller = SDL_GameControllerOpen(i);
            if (g_controller) {
                SDL_Joystick *joystick = SDL_GameControllerGetJoystick(g_controller);
                g_instance = SDL_JoystickInstanceID(joystick);
                fprintf(stderr, "[ORBITA-ARKOS][INPUT] GameController: %s\n",
                        SDL_GameControllerName(g_controller));
                return;
            }
        }
    }
    /* Generic joystick fallback: common R36S mapping is left axes 0/1,
       right axes 2/3, buttons/d-pad exposed by SDL's joystick backend. */
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        g_joystick = SDL_JoystickOpen(i);
        if (g_joystick) {
            g_instance = SDL_JoystickInstanceID(g_joystick);
            fprintf(stderr, "[ORBITA-ARKOS][INPUT] Joystick: %s, axes=%d buttons=%d hats=%d\n",
                    SDL_JoystickName(g_joystick),
                    SDL_JoystickNumAxes(g_joystick),
                    SDL_JoystickNumButtons(g_joystick),
                    SDL_JoystickNumHats(g_joystick));
            return;
        }
    }
}

int orbita_input_init(void) {
    if (!(SDL_WasInit(SDL_INIT_GAMECONTROLLER) & SDL_INIT_GAMECONTROLLER)) {
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) return -1;
        g_subsystem_owned = 1;
    }
    (void)SDL_JoystickEventState(SDL_ENABLE);
    (void)SDL_GameControllerEventState(SDL_ENABLE);
    try_open_controller();
    return 0; /* a controller may be connected after startup */
}

void orbita_input_poll(orbita_input_state_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    SDL_GameControllerUpdate();
    SDL_JoystickUpdate();
    if (!g_controller && !g_joystick) try_open_controller();

    if (g_controller) {
        if (!SDL_GameControllerGetAttached(g_controller)) {
            SDL_GameControllerClose(g_controller);
            g_controller = NULL;
            g_instance = -1;
            return;
        }
        out->connected = 1;
#define BTN(dst, id) out->dst = (uint8_t)SDL_GameControllerGetButton(g_controller, id)
        BTN(a, SDL_CONTROLLER_BUTTON_A); BTN(b, SDL_CONTROLLER_BUTTON_B);
        BTN(x, SDL_CONTROLLER_BUTTON_X); BTN(y, SDL_CONTROLLER_BUTTON_Y);
        BTN(dpad_up, SDL_CONTROLLER_BUTTON_DPAD_UP); BTN(dpad_down, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
        BTN(dpad_left, SDL_CONTROLLER_BUTTON_DPAD_LEFT); BTN(dpad_right, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
        BTN(left_shoulder, SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
        BTN(right_shoulder, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        BTN(left_thumb, SDL_CONTROLLER_BUTTON_LEFTSTICK);
        BTN(right_thumb, SDL_CONTROLLER_BUTTON_RIGHTSTICK);
        BTN(menu, SDL_CONTROLLER_BUTTON_START); BTN(view, SDL_CONTROLLER_BUTTON_BACK);
        BTN(nexus, SDL_CONTROLLER_BUTTON_GUIDE);
#undef BTN
        out->left_x = axis_norm(SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_LEFTX));
        out->left_y = -axis_norm(SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_LEFTY));
        out->right_x = axis_norm(SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_RIGHTX));
        out->right_y = -axis_norm(SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_RIGHTY));
        /* SDL button-backed triggers (GO-Super b6/b7) rest at 0, not -32768. */
        out->left_trigger = mapped_trigger(SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT));
        out->right_trigger = mapped_trigger(SDL_GameControllerGetAxis(g_controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
    } else if (g_joystick) {
        if (!SDL_JoystickGetAttached(g_joystick)) {
            SDL_JoystickClose(g_joystick);
            g_joystick = NULL;
            g_instance = -1;
            return;
        }
        out->connected = 1;
        int na = SDL_JoystickNumAxes(g_joystick);
        int nb = SDL_JoystickNumButtons(g_joystick);
        int nh = SDL_JoystickNumHats(g_joystick);
        if (na > 0) out->left_x = axis_norm(SDL_JoystickGetAxis(g_joystick, 0));
        if (na > 1) out->left_y = -axis_norm(SDL_JoystickGetAxis(g_joystick, 1));
        if (na > 2) out->right_x = axis_norm(SDL_JoystickGetAxis(g_joystick, 2));
        if (na > 3) out->right_y = -axis_norm(SDL_JoystickGetAxis(g_joystick, 3));
        if (na > 4) out->left_trigger = trigger_norm(SDL_JoystickGetAxis(g_joystick, 4));
        if (na > 5) out->right_trigger = trigger_norm(SDL_JoystickGetAxis(g_joystick, 5));
        if (is_r36s_go_super(g_joystick)) {
            /* GO-Super Gamepad: exact ArkOS/R36S button indices. */
            if (nb > 1) out->a = SDL_JoystickGetButton(g_joystick, 1);
            if (nb > 0) out->b = SDL_JoystickGetButton(g_joystick, 0);
            if (nb > 2) out->x = SDL_JoystickGetButton(g_joystick, 2);
            if (nb > 3) out->y = SDL_JoystickGetButton(g_joystick, 3);
            if (nb > 4) out->left_shoulder = SDL_JoystickGetButton(g_joystick, 4);
            if (nb > 5) out->right_shoulder = SDL_JoystickGetButton(g_joystick, 5);
            if (nb > 6) out->left_trigger = SDL_JoystickGetButton(g_joystick, 6) ? 1.0f : 0.0f;
            if (nb > 7) out->right_trigger = SDL_JoystickGetButton(g_joystick, 7) ? 1.0f : 0.0f;
            if (nb > 8) out->dpad_up = SDL_JoystickGetButton(g_joystick, 8);
            if (nb > 9) out->dpad_down = SDL_JoystickGetButton(g_joystick, 9);
            if (nb > 10) out->dpad_left = SDL_JoystickGetButton(g_joystick, 10);
            if (nb > 11) out->dpad_right = SDL_JoystickGetButton(g_joystick, 11);
            if (nb > 12) out->view = SDL_JoystickGetButton(g_joystick, 12);
            if (nb > 13) out->menu = SDL_JoystickGetButton(g_joystick, 13);
            if (nb > 14) out->left_thumb = SDL_JoystickGetButton(g_joystick, 14);
            if (nb > 15) out->right_thumb = SDL_JoystickGetButton(g_joystick, 15);
            if (nb > 16) out->nexus = SDL_JoystickGetButton(g_joystick, 16);
            if (na > 0) out->left_x = axis_norm(SDL_JoystickGetAxis(g_joystick, 0));
            if (na > 1) out->left_y = -axis_norm(SDL_JoystickGetAxis(g_joystick, 1));
            if (na > 2) out->right_x = axis_norm(SDL_JoystickGetAxis(g_joystick, 2));
            if (na > 3) out->right_y = -axis_norm(SDL_JoystickGetAxis(g_joystick, 3));
        } else {
            if (nb > 0) out->a = SDL_JoystickGetButton(g_joystick, 0);
            if (nb > 1) out->b = SDL_JoystickGetButton(g_joystick, 1);
            if (nb > 2) out->x = SDL_JoystickGetButton(g_joystick, 2);
            if (nb > 3) out->y = SDL_JoystickGetButton(g_joystick, 3);
            if (nb > 4) out->left_shoulder = SDL_JoystickGetButton(g_joystick, 4);
            if (nb > 5) out->right_shoulder = SDL_JoystickGetButton(g_joystick, 5);
            if (nb > 6) out->view = SDL_JoystickGetButton(g_joystick, 6);
            if (nb > 7) out->menu = SDL_JoystickGetButton(g_joystick, 7);
            if (nb > 8) out->left_thumb = SDL_JoystickGetButton(g_joystick, 8);
            if (nb > 9) out->right_thumb = SDL_JoystickGetButton(g_joystick, 9);
            if (nh > 0) {
                Uint8 hat = SDL_JoystickGetHat(g_joystick, 0);
                out->dpad_up = !!(hat & SDL_HAT_UP); out->dpad_down = !!(hat & SDL_HAT_DOWN);
                out->dpad_left = !!(hat & SDL_HAT_LEFT); out->dpad_right = !!(hat & SDL_HAT_RIGHT);
            }
            if (na > 4) out->left_trigger = trigger_norm(SDL_JoystickGetAxis(g_joystick, 4));
            if (na > 5) out->right_trigger = trigger_norm(SDL_JoystickGetAxis(g_joystick, 5));
            if (na > 0) out->left_x = axis_norm(SDL_JoystickGetAxis(g_joystick, 0));
            if (na > 1) out->left_y = -axis_norm(SDL_JoystickGetAxis(g_joystick, 1));
            if (na > 2) out->right_x = axis_norm(SDL_JoystickGetAxis(g_joystick, 2));
            if (na > 3) out->right_y = -axis_norm(SDL_JoystickGetAxis(g_joystick, 3));
        }
    }

    radial_deadzone(&out->left_x, &out->left_y, 0.16f);
    radial_deadzone(&out->right_x, &out->right_y, 0.16f);
}

void orbita_input_to_xbox(const orbita_input_state_t *in, xcp_gamepad_t *out) {
    if (!in || !out) return;
    memset(out, 0, sizeof(*out));
    out->a = in->a; out->b = in->b; out->x = in->x; out->y = in->y;
    out->dpad_up = in->dpad_up; out->dpad_down = in->dpad_down;
    out->dpad_left = in->dpad_left; out->dpad_right = in->dpad_right;
    out->left_shoulder = in->left_shoulder; out->right_shoulder = in->right_shoulder;
    out->left_thumb = in->left_thumb; out->right_thumb = in->right_thumb;
    out->menu = in->menu; out->view = in->view; out->nexus = in->nexus;
    out->left_x = in->left_x; out->left_y = in->left_y;
    out->right_x = in->right_x; out->right_y = in->right_y;
    out->left_trigger = in->left_trigger; out->right_trigger = in->right_trigger;
}

void orbita_input_shutdown(void) {
    if (g_controller) SDL_GameControllerClose(g_controller);
    if (g_joystick) SDL_JoystickClose(g_joystick);
    g_controller = NULL;
    g_joystick = NULL;
    g_instance = -1;
    if (g_subsystem_owned) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    g_subsystem_owned = 0;
}
