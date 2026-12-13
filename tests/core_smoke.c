#define _GNU_SOURCE
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include "http_parse.h"
#include "xc_proto.h"
#include "xc_jitter.h"
#include "xc_port.h"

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

    CHECK(xcn_now_ms() > 0);
    uint8_t entropy[16];
    CHECK(xc_seed_material(entropy, sizeof(entropy)) == sizeof(entropy));
    char temp[] = "/tmp/orbita-ci-XXXXXX";
    CHECK(mkdtemp(temp) != NULL);
    CHECK(setenv("ORBITA_DATA_DIR", temp, 1) == 0);
    const char saved[] = "persistent-state";
    CHECK(xc_store_save("state/test.bin", saved, sizeof(saved)) == 0);
    char loaded[sizeof(saved)] = {0};
    CHECK(xc_store_load("state/test.bin", loaded, sizeof(loaded)) == (int)sizeof(saved));
    CHECK(memcmp(saved, loaded, sizeof(saved)) == 0);
    CHECK(xc_store_remove("state/test.bin") == 0);
    puts("ORBITA portable core tests: PASS");
    return 0;
}
