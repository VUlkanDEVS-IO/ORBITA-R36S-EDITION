#include "xc_webrtc.h"
#include <stdio.h>
int main(void) {
    if (xcw_global_init() != 0) {
        fputs("xcw_global_init failed\n", stderr);
        return 1;
    }
    xcw_global_deinit();
    puts("ORBITA libpeer/DTLS-SRTP/SCTP link smoke: OK");
    return 0;
}
