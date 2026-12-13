#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "http_parse.h"
#include "xc_proto.h"
#include "xc_jitter.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void) {
    http_parser_t hp;
    hp_init(&hp, 1024);
    const char *a = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Type: text/plain\r\n\r\nhe";
    const char *b = "llo";
    int r = hp_feed(&hp, (const uint8_t *)a, strlen(a));
    CHECK(r == HP_OK_MORE || r == HP_DONE);
    if (r != HP_DONE) r = hp_feed(&hp, (const uint8_t *)b, strlen(b));
    CHECK(r == HP_DONE);
    CHECK(hp.status == 200 && hp.body_len == 5 && memcmp(hp.body, "hello", 5) == 0);
    hp_free(&hp);

    xcp_input_ser_t seq = {0};
    uint8_t packet[64] = {0};
    CHECK(xcp_client_metadata(&seq, 0, packet) == XCP_CLIENT_METADATA_LEN);
    xcp_gamepad_t pad;
    memset(&pad, 0, sizeof(pad));
    pad.a = 1; pad.left_x = 0.5f; pad.right_y = -0.5f; pad.left_trigger = 0.25f;
    CHECK(xcp_gamepad_packet(&seq, &pad, 16.0, packet) == XCP_GAMEPAD_PACKET_LEN);

    xcj_t jitter;
    memset(&jitter, 0, sizeof(jitter));
    CHECK(xcj_init(&jitter) == 0);
    CHECK(xcj_waiting_keyframe(&jitter));
    xcj_free(&jitter);

    puts("ORBITA portable core tests: PASS");
    return 0;
}
