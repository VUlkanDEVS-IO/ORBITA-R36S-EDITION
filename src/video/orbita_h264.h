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
    uint64_t decode_time_us_avg, decode_time_us_max;
    uint64_t queue_wait_us_avg, queue_wait_us_max;
    uint64_t publish_time_us_avg, publish_time_us_max;
    uint32_t queue_depth;
    uint32_t fps_window;
    uint32_t width;
    uint32_t height;
    orbita_h264_backend_t backend;
    int hardware_verified;
    int need_keyframe;
} orbita_h264_stats_t;

/* Produces packed NV12 up to 1280x720. MPP is preferred on RK3326; FFmpeg
   software decode is the fallback. The legacy IYUV copy API remains available. */
orbita_h264_decoder_t *orbita_h264_open(int preferred_width, int preferred_height);
void orbita_h264_reset(orbita_h264_decoder_t *decoder);
int orbita_h264_submit_annexb(orbita_h264_decoder_t *decoder,
                              const uint8_t *access_unit, size_t length, int is_idr);
/* Copies packed NV12: Y followed by interleaved UV. Required bytes are
   y_stride*height + uv_stride*(height/2). Returns 1 new frame, 0 no new frame,
   -1 when the destination is too small. */
/* Acquire pins the latest NV12 buffer and holds the decoder mutex until release.
   Returns 1 for a new frame, 0 when unchanged, or -1 on invalid arguments. */
int orbita_h264_acquire_latest_nv12(orbita_h264_decoder_t *decoder,
                                    const uint8_t **frame_data,
                                    int *width, int *height,
                                    int *y_stride, int *uv_stride,
                                    uint64_t *last_serial,
                                    uint64_t *published_at_us);
void orbita_h264_release_latest_nv12(orbita_h264_decoder_t *decoder);

int orbita_h264_copy_latest_nv12(orbita_h264_decoder_t *decoder,
                                 uint8_t *dst, size_t capacity,
                                 int *width, int *height,
                                 int *y_stride, int *uv_stride,
                                 uint64_t *last_serial);
/* Compatibility copy for older planar IYUV consumers. */
int orbita_h264_copy_latest_yuv420p(orbita_h264_decoder_t *decoder,
                                    uint8_t *dst, size_t capacity,
                                    int *width, int *height,
                                    int *y_stride, int *c_stride,
                                    uint64_t *last_serial);
void orbita_h264_get_stats(orbita_h264_decoder_t *decoder, orbita_h264_stats_t *out);
void orbita_h264_close(orbita_h264_decoder_t *decoder);

#ifdef __cplusplus
}
#endif
#endif
