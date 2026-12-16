#ifndef ORBITA_ARKOS_RUNTIME_H
#define ORBITA_ARKOS_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t decoded_frames;
    uint32_t decoder_fps;
    uint32_t decoder_errors;
    uint32_t video_drops;
    uint32_t video_backend;
    int video_hardware_verified;
    int video_need_keyframe;
    int video_width;
    int video_height;
    uint64_t decode_time_us_avg, decode_time_us_max;
    uint64_t queue_wait_us_avg, queue_wait_us_max;
    uint64_t publish_time_us_avg, publish_time_us_max;
    uint32_t queue_depth;
    uint32_t audio_packets;
    uint32_t audio_underruns;
    uint32_t audio_decode_errors;
    uint32_t audio_fec_recovered;
    int audio_buffer_ms;
} orbita_runtime_stats_t;

/* Creates Rockchip MPP/FFmpeg decoder, original Opus engine and SDL input,
   then initializes the upstream native session/WebRTC state machine. */
int orbita_runtime_init(int video_kbps);
int orbita_runtime_play(const char *title_id, const char *name, int f2p);
int orbita_runtime_resume(const char *title_id);
int orbita_runtime_pause(void);
void orbita_runtime_stop(void);

/* Call network_tick from a dedicated thread at approximately 1 ms cadence.
   input_tick may be called from the SDL main thread at 8–16 ms cadence. */
void orbita_runtime_network_tick(void);
void orbita_runtime_input_tick(void);

/* Acquire pins the published NV12 buffer; release immediately after SDL upload. */
int orbita_runtime_acquire_video_nv12(const uint8_t **frame_data,
                                      int *width, int *height,
                                      int *y_stride, int *uv_stride,
                                      uint64_t *frame_serial,
                                      uint64_t *published_at_us);
void orbita_runtime_release_video_nv12(void);

/* Copy API retained for external/legacy callers. */

int orbita_runtime_copy_video_nv12(uint8_t *dst, size_t capacity,
                                   int *width, int *height,
                                   int *y_stride, int *uv_stride,
                                   uint64_t *frame_serial);
/* Legacy planar IYUV copy interface. */
int orbita_runtime_copy_video_yuv(uint8_t *dst, size_t capacity,
                                  int *width, int *height,
                                  int *y_stride, int *c_stride,
                                  uint64_t *frame_serial);
void orbita_runtime_stats(orbita_runtime_stats_t *out);
void orbita_runtime_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
