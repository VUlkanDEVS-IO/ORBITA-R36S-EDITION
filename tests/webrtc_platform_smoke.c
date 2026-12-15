#define _POSIX_C_SOURCE 200809L
#include "xcw_port.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    uint32_t local_ip = 0;
    (void)xcw_local_ipv4(&local_ip); /* offline hosts may have no non-loopback IP */

    uint16_t port = 0;
    int h = xcw_udp_open(0, &port);
    assert(h >= 1);
    assert(port != 0);

    uint32_t from_ip = 0;
    uint16_t from_port = 0;
    char buf[32];
    assert(xcw_udp_recv(h, &from_ip, &from_port, buf, sizeof(buf)) == 0);

    const char payload[] = "orbita-arkos-udp-smoke";
    assert(xcw_udp_send(h, 0x7f000001u, port, payload, (int)sizeof(payload)) == (int)sizeof(payload));

    int received = 0;
    for (int i = 0; i < 100 && received == 0; ++i) {
        received = xcw_udp_recv(h, &from_ip, &from_port, buf, sizeof(buf));
        if (received == 0) xcw_idle(1);
    }
    assert(received == (int)sizeof(payload));
    assert(memcmp(buf, payload, sizeof(payload)) == 0);
    assert(from_ip == 0x7f000001u);

    unsigned char random_bytes[32];
    memset(random_bytes, 0, sizeof(random_bytes));
    xcw_random(random_bytes, sizeof(random_bytes));

    xcw_udp_close(h);
    xcw_udp_close(h); /* idempotent */
    puts("ORBITA-ARKOS WebRTC POSIX platform smoke: OK");
    return 0;
}
