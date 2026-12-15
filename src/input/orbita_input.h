#ifndef ORBITA_ARKOS_INPUT_H
#define ORBITA_ARKOS_INPUT_H

#include <stdint.h>
#include "xc_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t connected;
    uint8_t a, b, x, y;
    uint8_t dpad_up, dpad_down, dpad_left, dpad_right;
    uint8_t left_shoulder, right_shoulder;
    uint8_t left_thumb, right_thumb;
    uint8_t menu, view, nexus;
    float left_x, left_y, right_x, right_y;
    float left_trigger, right_trigger;
} orbita_input_state_t;

int orbita_input_init(void);
void orbita_input_poll(orbita_input_state_t *out);
void orbita_input_to_xbox(const orbita_input_state_t *in, xcp_gamepad_t *out);
void orbita_input_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
