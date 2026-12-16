#define _POSIX_C_SOURCE 200809L
#include "orbita_runtime.h"

#include "orbita_audio.h"
#include "orbita_h264.h"
#include "orbita_input.h"
#include "xc_native.h"
#include "xc_proto.h"

#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>

static orbita_h264_decoder_t *g_video;
static int g_input_ready;
static int g_native_ready;
static int g_video_kbps = 2500;
static atomic_int g_playing;
static atomic_uint g_video_drops;
static atomic_uint_fast64_t g_last_video_serial;
static pthread_t g_network_thread;
static atomic_int g_network_running;
static int g_network_started;

static int media_inject_au(const uint8_t *au, size_t n, int idr, int params) {
    (void)idr;
    (void)params;
    if (!g_video) return -1;
    int rc = orbita_h264_submit_annexb(g_video, au, n, idr);
    if (rc != 0) atomic_fetch_add_explicit(&g_video_drops, 1, memory_order_relaxed);
    return rc;
}

static void media_audio(uint16_t sequence, uint32_t rtp_ts,
                        const uint8_t *opus, size_t length) {
    if (length > 0 && length <= 1500)
        (void)orbita_audio_submit_opus(sequence, rtp_ts, opus, (int)length);
}

static void runtime_log(const char *line) {
    fprintf(stderr, "[ORBITA-ARKOS] %s\n", line ? line : "");
}

static void *runtime_network_worker(void *unused) {
    (void)unused;
    const struct timespec tick = {0, 1000000L};
    while (atomic_load_explicit(&g_network_running, memory_order_acquire)) {
        xn_net_step();
        nanosleep(&tick, NULL);
    }
    return NULL;
}

int orbita_runtime_init(int video_kbps) {
    if (g_native_ready) return 0;
    g_video_kbps = video_kbps >= 500 ? video_kbps : 2500;

    /* The R36S panel is 640x480. Keep the 16:9 stream at 640x360 so the
       decoder output and SDL upload do not move 4x more pixels than the panel
       can display. Rockchip MPP remains the preferred H.264 decode backend. */
    g_video = orbita_h264_open(640, 360);
    if (!g_video) {
        fprintf(stderr, "[ORBITA-ARKOS] H.264 decoder initialization failed\n");
        return -1;
    }

    if (orbita_audio_init(60) != 0) {
        fprintf(stderr, "[ORBITA-ARKOS] Opus/SDL audio unavailable\n");
        orbita_h264_close(g_video);
        g_video = NULL;
        return -1;
    }

    if (orbita_input_init() != 0) {
        fprintf(stderr, "[ORBITA-ARKOS] SDL GameController init failed\n");
        orbita_audio_shutdown();
        orbita_h264_close(g_video);
        g_video = NULL;
        return -1;
    }
    g_input_ready = 1;

    xn_platform_t platform;
    memset(&platform, 0, sizeof(platform));
    platform.inject_au = media_inject_au;
    platform.audio = media_audio;
    platform.log = runtime_log;

    xn_cfg_t config;
    memset(&config, 0, sizeof(config));
    config.video_kbps = g_video_kbps;
    config.keepalive_ms = 5000;
    config.consent_ms = 0;
    config.max_attempts = 2;

    if (xn_init(&platform, &config) != XN_OK) {
        fprintf(stderr, "[ORBITA-ARKOS] original ORBITA session init failed\n");
        g_input_ready = 0;
        orbita_audio_shutdown();
        orbita_h264_close(g_video);
        g_video = NULL;
        return -1;
    }
    g_native_ready = 1;
    atomic_store_explicit(&g_network_running, 1, memory_order_release);
    if (pthread_create(&g_network_thread, NULL, runtime_network_worker, NULL) != 0) {
        atomic_store_explicit(&g_network_running, 0, memory_order_release);
        g_native_ready = 0;
        fprintf(stderr, "[ORBITA-ARKOS] network worker creation failed\n");
        g_input_ready = 0;
        orbita_audio_shutdown();
        orbita_h264_close(g_video);
        g_video = NULL;
        return -1;
    }
    g_network_started = 1;
    fprintf(stderr, "[ORBITA-ARKOS] native session runtime ready (%d kbps target)\n", g_video_kbps);
    return 0;
}

int orbita_runtime_play(const char *title_id, const char *name, int f2p) {
    if (!g_native_ready) return -1;
    if (!title_id || !*title_id) return -1;
    orbita_h264_stats_t video_stats;
    (void)video_stats;
    orbita_audio_reset();
    if (g_video) orbita_h264_reset(g_video);
    atomic_store_explicit(&g_last_video_serial, 0, memory_order_release);
    int rc = xn_play(title_id, name ? name : title_id, f2p);
    if (rc == XN_OK) atomic_store_explicit(&g_playing, 1, memory_order_release);
    return rc;
}

int orbita_runtime_resume(const char *title_id) {
    if (!g_native_ready || !title_id || !*title_id) return XN_EINIT;
    orbita_audio_reset();
    if (g_video) orbita_h264_reset(g_video);
    atomic_store_explicit(&g_last_video_serial, 0, memory_order_release);
    int rc = xn_resume(title_id);
    if (rc == XN_OK) atomic_store_explicit(&g_playing, 1, memory_order_release);
    return rc;
}

int orbita_runtime_pause(void) {
    if (!g_native_ready) return XN_EINIT;
    int rc = xn_pause();
    if (rc == XN_OK) atomic_store_explicit(&g_playing, 0, memory_order_release);
    return rc;
}

void orbita_runtime_stop(void) {
    if (!g_native_ready) return;
    xn_stop();
    atomic_store_explicit(&g_playing, 0, memory_order_release);
}

void orbita_runtime_network_tick(void) {
    /* The dedicated 1 ms worker owns xn_net_step once runtime_init succeeds.
       This function remains as a compatibility hook for external schedulers. */
    if (g_native_ready && !g_network_started) xn_net_step();
}

void orbita_runtime_input_tick(void) {
    if (!g_native_ready || !g_input_ready) return;
    orbita_input_state_t in;
    orbita_input_poll(&in);

    uint8_t wire[24] = {0};
    wire[0] = 0;
    wire[1] = (uint8_t)((in.a ? 1 : 0) | (in.b ? 2 : 0) | (in.x ? 4 : 0) |
                        (in.y ? 8 : 0) | (in.dpad_up ? 16 : 0) | (in.dpad_down ? 32 : 0) |
                        (in.dpad_left ? 64 : 0) | (in.dpad_right ? 128 : 0));
    wire[2] = (uint8_t)((in.menu ? 1 : 0) | (in.view ? 2 : 0) | (in.nexus ? 4 : 0) |
                        (in.left_shoulder ? 8 : 0) | (in.right_shoulder ? 16 : 0) |
                        (in.left_thumb ? 32 : 0) | (in.right_thumb ? 64 : 0));
    const float axes[6] = { in.left_trigger, in.right_trigger,
                            in.left_x, in.left_y, in.right_x, in.right_y };
    for (int i = 0; i < 6; ++i) {
        int value = i < 2 ? (int)(axes[i] * 65535.0f) :
                            (int)(axes[i] * 32767.0f);
        if (value < 0) value = 0; /* triggers */
        if (i >= 2 && axes[i] < 0) value = (int)(axes[i] * 32768.0f);
        wire[3 + 2 * i] = (uint8_t)(value & 0xff);
        wire[4 + 2 * i] = (uint8_t)((value >> 8) & 0xff);
    }
    xn_pad_frame(wire, sizeof(wire));
}

int orbita_runtime_acquire_video_nv12(const uint8_t **frame_data,
                                     int *width, int *height,
                                     int *y_stride, int *uv_stride,
                                     uint64_t *frame_serial,
                                     uint64_t *published_at_us) {
    if (!g_video) return -1;
    return orbita_h264_acquire_latest_nv12(g_video, frame_data, width, height,
                                            y_stride, uv_stride, frame_serial,
                                            published_at_us);
}

void orbita_runtime_release_video_nv12(void) {
    if (g_video) orbita_h264_release_latest_nv12(g_video);
}

int orbita_runtime_copy_video_nv12(uint8_t *dst, size_t capacity,
                                   int *width, int *height,
                                   int *y_stride, int *uv_stride,
                                   uint64_t *frame_serial) {
    if (!g_video) return -1;
    return orbita_h264_copy_latest_nv12(g_video, dst, capacity, width, height,
                                        y_stride, uv_stride, frame_serial);
}

/* Kept for external/legacy callers that still expect planar IYUV. */
int orbita_runtime_copy_video_yuv(uint8_t *dst, size_t capacity,
                                  int *width, int *height,
                                  int *y_stride, int *c_stride,
                                  uint64_t *frame_serial) {
    if (!g_video) return -1;
    return orbita_h264_copy_latest_yuv420p(g_video, dst, capacity, width, height,
                                           y_stride, c_stride, frame_serial);
}

void orbita_runtime_stats(orbita_runtime_stats_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (g_video) {
        orbita_h264_stats_t v;
        orbita_h264_get_stats(g_video, &v);
        out->decoded_frames = (uint32_t)v.frames_decoded;
        out->decoder_fps = v.fps_window;
        out->decoder_errors = (uint32_t)v.decode_errors;
        out->video_drops = atomic_load_explicit(&g_video_drops, memory_order_relaxed) +
                           (uint32_t)v.packets_dropped;
        out->video_backend = (uint32_t)v.backend;
        out->video_hardware_verified = v.hardware_verified;
        out->video_need_keyframe = v.need_keyframe;
        out->video_width = (int)v.width;
        out->video_height = (int)v.height;
        out->decode_time_us_avg = v.decode_time_us_avg;
        out->decode_time_us_max = v.decode_time_us_max;
        out->queue_wait_us_avg = v.queue_wait_us_avg;
        out->queue_wait_us_max = v.queue_wait_us_max;
        out->publish_time_us_avg = v.publish_time_us_avg;
        out->publish_time_us_max = v.publish_time_us_max;
        out->queue_depth = v.queue_depth;
    }
    orbita_audio_stats_t a;
    memset(&a, 0, sizeof(a));
    orbita_audio_get_stats(&a);
    out->audio_packets = a.packets;
    out->audio_underruns = a.underruns;
    out->audio_decode_errors = a.decode_errors;
    out->audio_fec_recovered = a.fec_recovered;
    out->audio_buffer_ms = a.buffer_ms;
}

void orbita_runtime_shutdown(void) {
    if (!g_native_ready && !g_video) return;
    orbita_runtime_stop();

    /* Keep the network worker and media sinks alive until the upstream session
       has completed DELETE/detach. Otherwise callbacks could race freed media. */
    if (g_native_ready) {
        uint64_t deadline = (uint64_t)time(NULL) + 30u;
        while (xn_busy() && (uint64_t)time(NULL) < deadline) {
            struct timespec wait = {0, 10000000L};
            nanosleep(&wait, NULL);
        }
        if (xn_busy()) {
            fprintf(stderr, "[ORBITA-ARKOS] session teardown still pending; retaining media resources safely\n");
            return;
        }
    }
    if (g_network_started) {
        atomic_store_explicit(&g_network_running, 0, memory_order_release);
        pthread_join(g_network_thread, NULL);
        g_network_started = 0;
    }
    if (g_input_ready) {
        g_input_ready = 0;
    }
    if (g_video) {
        orbita_h264_close(g_video);
        g_video = NULL;
    }
    orbita_audio_shutdown();
    g_native_ready = 0;
}
