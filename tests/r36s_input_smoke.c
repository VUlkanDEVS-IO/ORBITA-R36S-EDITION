#include "r36s_input.h"
#include "xc_proto.h"

#include <stdint.h>
#include <stdio.h>

static int16_t read_i16le(const uint8_t *p) {
    return (int16_t)(uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static int check(int ok, const char *message) {
    if (ok) return 0;
    fprintf(stderr, "FAIL: %s\n", message);
    return 1;
}

int main(void) {
    int failures = 0;
    failures += check(orbita_r36s_sdl_axis_to_gamepad(-32768) < -0.99f,
                      "SDL up must remain negative before Xbox serialization");
    failures += check(orbita_r36s_sdl_axis_to_gamepad(32767) > 0.99f,
                      "SDL down must remain positive before Xbox serialization");
    failures += check(orbita_r36s_sdl_axis_to_gamepad(1000) == 0.0f,
                      "small stick noise must remain inside the deadzone");

    xcp_gamepad_t pad = {0};
    pad.left_y = orbita_r36s_sdl_axis_to_gamepad(-32768);
    pad.right_y = orbita_r36s_sdl_axis_to_gamepad(-32768);
    xcp_input_ser_t serializer = {0};
    uint8_t packet[XCP_GAMEPAD_PACKET_LEN] = {0};
    size_t written = xcp_gamepad_packet(&serializer, &pad, 4.0, packet);
    failures += check(written == XCP_GAMEPAD_PACKET_LEN,
                      "gamepad packet must retain its 38-byte wire format");
    failures += check(read_i16le(packet + 20) > 30000,
                      "left stick up must serialize as positive Xbox Y");
    failures += check(read_i16le(packet + 24) > 30000,
                      "right stick up must serialize as positive Xbox Y");

    pad.left_y = orbita_r36s_sdl_axis_to_gamepad(32767);
    pad.right_y = orbita_r36s_sdl_axis_to_gamepad(32767);
    serializer.sequence = 0;
    written = xcp_gamepad_packet(&serializer, &pad, 4.0, packet);
    failures += check(written == XCP_GAMEPAD_PACKET_LEN && read_i16le(packet + 20) < -30000,
                      "left stick down must serialize opposite to up");
    failures += check(read_i16le(packet + 24) < -30000,
                      "right stick down must serialize opposite to up");

    if (failures) return 1;
    puts("R36S SDL-to-Xbox axis mapping PASS");
    return 0;
}
