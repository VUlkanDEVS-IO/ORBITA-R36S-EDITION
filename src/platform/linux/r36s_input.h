#ifndef ORBITA_R36S_INPUT_H
#define ORBITA_R36S_INPUT_H

#include <stdint.h>
#include <SDL.h>

#define ORBITA_R36S_FN_JOYSTICK_BUTTON 16

static inline int orbita_r36s_is_nexus_pressed(int guide_pressed, int fn_pressed) {
    return guide_pressed || fn_pressed;
}

/* SDL's GameController Y axis is negative when pushed up and positive when
 * pushed down. Preserve that sign; the Xbox wire serializer performs the
 * one required Y inversion. Applying another inversion here breaks controls. */
static inline float orbita_r36s_sdl_axis_to_gamepad(int16_t value) {
    const int deadzone = 6000;
    if (value > -deadzone && value < deadzone) return 0.0f;
    if (value < 0) return (float)value / 32768.0f;
    return (float)value / 32767.0f;
}

/* Physical R36S menu labels: B confirms/actions, A backs out. */
static inline SDL_GameControllerButton orbita_r36s_map_menu_button(SDL_GameControllerButton button) {
    if (button == SDL_CONTROLLER_BUTTON_A) return SDL_CONTROLLER_BUTTON_B;
    if (button == SDL_CONTROLLER_BUTTON_B) return SDL_CONTROLLER_BUTTON_A;
    return button;
}

#endif
