#include "orbita_core.h"
#include "http_parse.h"
#include "xc_proto.h"
#include "xc_jitter.h"
#include "xc_port.h"
#include <stdint.h>
#include <string.h>

int orbita_core_probe(void) {
    http_parser_t hp;
    hp_init(&hp, 32);
    const char response[] = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK";
    int parsed = hp_feed(&hp, (const uint8_t *)response, sizeof(response) - 1);
    int http_ok = parsed == HP_DONE && hp.status == 200 && hp.body_len == 2 &&
                  memcmp(hp.body, "OK", 2) == 0;
    hp_free(&hp);
    xcp_input_ser_t serializer = {0};
    uint8_t packet[64];
    int protocol_ok = xcp_client_metadata(&serializer, 0, packet) == XCP_CLIENT_METADATA_LEN;
    xcj_t jitter;
    memset(&jitter, 0, sizeof(jitter));
    int jitter_ok = xcj_init(&jitter) == 0;
    if (jitter_ok) xcj_free(&jitter);
    uint8_t entropy[16];
    int platform_ok = xcn_now_ms() > 0 && xc_seed_material(entropy, sizeof(entropy)) == sizeof(entropy);
    return http_ok && protocol_ok && jitter_ok && platform_ok ? 0 : -1;
}
