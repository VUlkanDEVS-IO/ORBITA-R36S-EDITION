#include "orbita_h264.h"
#include <stdio.h>

int main(void) {
    orbita_h264_decoder_t *d = orbita_h264_open(640, 360);
    if (!d) {
        puts("H.264 decoder unavailable (FFmpeg fallback not built)");
        return 1;
    }
    const uint8_t *frame = NULL;
    uint64_t serial = 0;
    if (orbita_h264_acquire_latest_nv12(d, &frame, NULL, NULL, NULL, NULL, &serial, NULL) != 0 || frame) return 4;
    orbita_h264_stats_t s;
    orbita_h264_get_stats(d, &s);
    if (s.backend < ORBITA_H264_BACKEND_NONE ||
        s.backend > ORBITA_H264_BACKEND_FFMPEG) return 2;
    if (s.hardware_verified && s.backend != ORBITA_H264_BACKEND_ROCKCHIP_MPP) return 3;
    orbita_h264_close(d);
    puts("ORBITA H.264 backend smoke: OK");
    return 0;
}
