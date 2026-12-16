#include "orbita_h264.h"
#include <stdio.h>

int main(void) {
    orbita_h264_decoder_t *d = orbita_h264_open(640, 360);
    if (!d) {
        puts("H.264 decoder unavailable (FFmpeg fallback not built)");
        return 1;
    }
    orbita_h264_stats_t s;
    orbita_h264_get_stats(d, &s);
    if (s.backend < ORBITA_H264_BACKEND_NONE ||
        s.backend > ORBITA_H264_BACKEND_FFMPEG) return 2;
    if (s.hardware_verified && s.backend != ORBITA_H264_BACKEND_ROCKCHIP_MPP) return 3;
    orbita_h264_close(d);
    puts("ORBITA H.264 backend smoke: OK");
    return 0;
}
