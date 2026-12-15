#include "orbita_input.h"
#include <string.h>
int main(void) {
    orbita_input_state_t in;
    xcp_gamepad_t out;
    memset(&in, 0, sizeof(in));
    in.a = 1; in.left_x = 0.5f; in.right_y = -0.25f;
    orbita_input_to_xbox(&in, &out);
    return !(out.a == 1 && out.left_x > 0.49f && out.right_y < -0.24f);
}
