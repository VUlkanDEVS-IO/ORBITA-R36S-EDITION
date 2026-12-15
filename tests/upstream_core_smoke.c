#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "xc_jitter.h"
#include "xc_proto.h"

int main(void) {
    xcp_input_ser_t serial = {0};
    uint8_t packet[64] = {0};

    size_t n = xcp_client_metadata(&serial, 0, packet);
    assert(n == XCP_CLIENT_METADATA_LEN);
    assert(packet[0] == 8 && packet[1] == 0);
    assert(serial.sequence == 1);

    xcp_gamepad_t pad;
    memset(&pad, 0, sizeof(pad));
    pad.index = 0;
    pad.a = 1;
    pad.left_x = 0.5f;
    pad.right_y = -0.25f;
    n = xcp_gamepad_packet(&serial, &pad, 16.0, packet);
    assert(n == XCP_GAMEPAD_PACKET_LEN);
    assert(packet[0] == 2 && packet[1] == 0);
    assert(serial.sequence == 2);

    xcj_t jitter;
    assert(xcj_init(&jitter) == 0);
    xcj_free(&jitter);

    puts("ORBITA upstream GPL core smoke: OK");
    return 0;
}
