#ifndef ORBITA_H264_DECODER_H
#define ORBITA_H264_DECODER_H
#include <stddef.h>
#include <stdint.h>

typedef struct orbita_h264_decoder orbita_h264_decoder;

#define ORBITA_VIDEO_WIDTH 640
#define ORBITA_VIDEO_HEIGHT 360
#define ORBITA_VIDEO_Y_SIZE (ORBITA_VIDEO_WIDTH * ORBITA_VIDEO_HEIGHT)
#define ORBITA_VIDEO_C_SIZE ((ORBITA_VIDEO_WIDTH / 2) * (ORBITA_VIDEO_HEIGHT / 2))

typedef struct {
    int hardware;
    int ready;
    uint64_t frames_in;
    uint64_t frames_out;
    uint64_t frames_dropped;
    uint32_t queue_depth;
    uint32_t queue_high_water;
    uint32_t queue_overflows;
    uint64_t queue_bytes;
    uint64_t decode_last_us;
    uint64_t decode_max_us;
    int request_keyframe;
    char detail[160];
} orbita_h264_status;

/* Backend priority: V4L2 Request API, Rockchip MPP (/dev/mpp_service) for
 * legacy RK3326 kernels, then FFmpeg software H.264 as a last resort. */
orbita_h264_decoder *orbita_h264_decoder_create(void);
/* AU memory is copied; safe to call from the WebRTC callback thread. */
int orbita_h264_decoder_push(orbita_h264_decoder *decoder,
                             const uint8_t *annexb, size_t size, int is_idr);
/* Main/render thread: copies the newest 640x360 YUV420 frame. Returns 1 for
 * a new frame, 0 when no newer frame exists, or a negative error. */
int orbita_h264_decoder_copy_latest(orbita_h264_decoder *decoder,
                                    uint8_t *y, size_t y_cap,
                                    uint8_t *u, size_t u_cap,
                                    uint8_t *v, size_t v_cap,
                                    uint64_t *sequence);
void orbita_h264_decoder_get_status(orbita_h264_decoder *decoder,
                                    orbita_h264_status *out);
/* Consumes a one-shot keyframe request raised by a decoder recovery event. */
int orbita_h264_decoder_take_keyframe_request(orbita_h264_decoder *decoder);
void orbita_h264_decoder_destroy(orbita_h264_decoder *decoder);
#endif
