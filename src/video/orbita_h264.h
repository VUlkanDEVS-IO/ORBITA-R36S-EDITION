#ifndef ORBITA_ARKOS_H264_H
#define ORBITA_ARKOS_H264_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct orbita_h264_decoder orbita_h264_decoder_t;
typedef enum {
    ORBITA_H264_BACKEND_NONE = 0,
    ORBITA_H264_BACKEND_ROCKCHIP_MPP = 1,
    ORBITA_H264_BACKEND_FFMPEG = 2
} orbita_h264_backend_t;

typedef struct {
    uint64_t packets_submitted;
    uint64_t packets_dropped;
    uint64_t frames_decoded;
    uint64_t decode_errors;
    uint32_t fps_window;
    uint32_t width;
    uint32_t height;
    orbita_h264_backend_t backend;
    int need_keyframe;
} orbita_h264_stats_t;

/* Produces a 640-wide (or smaller) RGB24 frame with aspect ratio preserved.
   MPP is preferred on RK3326; FFmpeg software decode is the fallback. */
orbita_h264_decoder_t *orbita_h264_open(int preferred_width, int preferred_height);
int orbita_h264_submit_annexb(orbita_h264_decoder_t *decoder,
                              const uint8_t *access_unit, size_t length);
/* Copies a new frame when available. Returns 1 new frame, 0 no new frame,
   -1 destination buffer too small. last_serial may be NULL. */
int orbita_h264_copy_latest_rgb(orbita_h264_decoder_t *decoder,
                                uint8_t *dst, size_t capacity,
                                int *width, int *height, int *stride,
                                uint64_t *last_serial);
void orbita_h264_get_stats(orbita_h264_decoder_t *decoder, orbita_h264_stats_t *out);
void orbita_h264_close(orbita_h264_decoder_t *decoder);

#ifdef __cplusplus
}
#endif
#endif
