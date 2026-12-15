#define _POSIX_C_SOURCE 200809L
#include "orbita_h264.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>

#ifdef ORBITA_HAVE_MPP
#include "rk_mpi.h"
#include "mpp_buffer.h"
#include "mpp_frame.h"
#include "mpp_packet.h"
#endif

#define ORBITA_H264_QUEUE 8
#define ORBITA_OUTPUT_WIDTH 1280
#define ORBITA_OUTPUT_HEIGHT 720

typedef struct { uint8_t *data; size_t size; int idr; } packet_slot_t;

struct orbita_h264_decoder {
    pthread_mutex_t lock;
    pthread_cond_t ready;
    pthread_t worker;
    int running;
    int stop;
    int reset_requested;
    packet_slot_t queue[ORBITA_H264_QUEUE];
    unsigned q_head, q_tail, q_count;
    uint8_t *yuv;
    size_t yuv_capacity;
    uint8_t *scratch_yuv;
    size_t scratch_capacity;
    int yuv_width, yuv_height, y_stride, c_stride;
    uint64_t frame_serial;
    uint64_t packets_submitted, packets_dropped, frames_decoded, decode_errors;
    uint64_t fps_start_us;
    uint32_t fps_frames, fps_window;
    int need_keyframe;
    int preferred_width, preferred_height;
    orbita_h264_backend_t backend;
    struct SwsContext *sws;
    AVCodecContext *avctx;
    AVPacket *avpkt;
    AVFrame *avframe;
#ifdef ORBITA_HAVE_MPP
    MppCtx mpp_ctx;
    MppApi *mpp_api;
#endif
};

static uint64_t monotonic_us(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static void record_decode_error(orbita_h264_decoder_t *d) {
    pthread_mutex_lock(&d->lock);
    d->decode_errors++;
    pthread_mutex_unlock(&d->lock);
}

static void store_yuv_frame(orbita_h264_decoder_t *d,
                            const uint8_t *const src_data[4],
                            const int src_linesize[4],
                            enum AVPixelFormat source_format,
                            int source_width, int source_height) {
    if (source_width <= 0 || source_height <= 0) return;

    int out_w = d->preferred_width > 0 ? d->preferred_width : ORBITA_OUTPUT_WIDTH;
    int max_h = d->preferred_height > 0 ? d->preferred_height : ORBITA_OUTPUT_HEIGHT;
    if (out_w > ORBITA_OUTPUT_WIDTH) out_w = ORBITA_OUTPUT_WIDTH;
    if (max_h > ORBITA_OUTPUT_HEIGHT) max_h = ORBITA_OUTPUT_HEIGHT;
    int out_h = (int)(((int64_t)source_height * out_w + source_width / 2) / source_width);
    if (out_h > max_h) {
        out_h = max_h;
        out_w = (int)(((int64_t)source_width * out_h + source_height / 2) / source_height);
    }
    if (out_w < 2) out_w = 2;
    if (out_h < 2) out_h = 2;

    /* Packed contiguous Y, U, V planes; pitch is tight so SDL can upload it
       directly as IYUV without an RGB conversion on the RK3326 CPU. */
    int y_stride = out_w;
    int c_stride = (out_w + 1) / 2;
    int c_height = (out_h + 1) / 2;
    size_t y_bytes = (size_t)y_stride * (size_t)out_h;
    size_t c_bytes = (size_t)c_stride * (size_t)c_height;
    size_t need = y_bytes + 2u * c_bytes;

    d->sws = sws_getCachedContext(d->sws, source_width, source_height, source_format,
                                  out_w, out_h, AV_PIX_FMT_YUV420P, SWS_FAST_BILINEAR,
                                  NULL, NULL, NULL);
    if (!d->sws) { record_decode_error(d); return; }

    /* One reusable scratch allocation; worker thread is the sole writer. */
    if (need > d->scratch_capacity) {
        uint8_t *replacement = (uint8_t *)realloc(d->scratch_yuv, need);
        if (!replacement) { record_decode_error(d); return; }
        d->scratch_yuv = replacement;
        d->scratch_capacity = need;
    }

    uint8_t *dst_data[4] = {
        d->scratch_yuv,
        d->scratch_yuv + y_bytes,
        d->scratch_yuv + y_bytes + c_bytes,
        NULL
    };
    int dst_linesize[4] = { y_stride, c_stride, c_stride, 0 };
    int rows = sws_scale(d->sws, src_data, src_linesize, 0, source_height,
                         dst_data, dst_linesize);
    if (rows <= 0) { record_decode_error(d); return; }

    pthread_mutex_lock(&d->lock);
    if (need > d->yuv_capacity) {
        uint8_t *replacement = (uint8_t *)realloc(d->yuv, need);
        if (!replacement) {
            pthread_mutex_unlock(&d->lock);
            record_decode_error(d);
            return;
        }
        d->yuv = replacement;
        d->yuv_capacity = need;
    }
    memcpy(d->yuv, d->scratch_yuv, need);
    d->yuv_width = out_w;
    d->yuv_height = out_h;
    d->y_stride = y_stride;
    d->c_stride = c_stride;
    d->frame_serial++;
    d->frames_decoded++;
    uint64_t now = monotonic_us();
    if (!d->fps_start_us) d->fps_start_us = now;
    d->fps_frames++;
    if (now - d->fps_start_us >= 1000000u) {
        d->fps_window = (uint32_t)(((uint64_t)d->fps_frames * 1000000u) /
                                   (now - d->fps_start_us));
        d->fps_frames = 0;
        d->fps_start_us = now;
    }
    pthread_mutex_unlock(&d->lock);
}

#ifdef ORBITA_HAVE_MPP
static int open_mpp(orbita_h264_decoder_t *d) {
    if (mpp_create(&d->mpp_ctx, &d->mpp_api) != MPP_OK) return -1;
    if (mpp_init(d->mpp_ctx, MPP_CTX_DEC, MPP_VIDEO_CodingAVC) != MPP_OK) {
        mpp_destroy(d->mpp_ctx);
        d->mpp_ctx = NULL;
        d->mpp_api = NULL;
        return -1;
    }
    MppFrameFormat output = MPP_FMT_YUV420SP;
    (void)d->mpp_api->control(d->mpp_ctx, MPP_DEC_SET_OUTPUT_FORMAT, &output);
    d->backend = ORBITA_H264_BACKEND_ROCKCHIP_MPP;
    fprintf(stderr, "[ORBITA-ARKOS][video] Rockchip MPP H.264 decoder selected\n");
    return 0;
}

static void mpp_drain(orbita_h264_decoder_t *d) {
    for (int count = 0; count < 24; ++count) {
        MppFrame frame = NULL;
        MPP_RET ret = d->mpp_api->decode_get_frame(d->mpp_ctx, &frame);
        if (ret == MPP_ERR_TIMEOUT || !frame) break;
        if (ret != MPP_OK) { record_decode_error(d); break; }

        if (mpp_frame_get_info_change(frame)) {
            (void)d->mpp_api->control(d->mpp_ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);
            mpp_frame_deinit(&frame);
            continue;
        }
        if (mpp_frame_get_errinfo(frame) || mpp_frame_get_discard(frame)) {
            mpp_frame_deinit(&frame);
            continue;
        }

        MppBuffer buffer = mpp_frame_get_buffer(frame);
        uint8_t *base = buffer ? (uint8_t *)mpp_buffer_get_ptr(buffer) : NULL;
        int w = (int)mpp_frame_get_width(frame);
        int h = (int)mpp_frame_get_height(frame);
        int hs = (int)mpp_frame_get_hor_stride(frame);
        int vs = (int)mpp_frame_get_ver_stride(frame);
        int ox = (int)mpp_frame_get_offset_x(frame);
        int oy = (int)mpp_frame_get_offset_y(frame);
        MppFrameFormat fmt = mpp_frame_get_fmt(frame);

        if (base && w > 0 && h > 0 && hs >= w + ox && vs >= h + oy &&
            (fmt == MPP_FMT_YUV420SP || fmt == MPP_FMT_YUV420SP_VU)) {
            const uint8_t *src[4] = {
                base + (size_t)oy * hs + ox,
                base + (size_t)hs * (size_t)vs + (size_t)(oy / 2) * hs + ox,
                NULL, NULL
            };
            int lines[4] = { hs, hs, 0, 0 };
            enum AVPixelFormat avfmt = fmt == MPP_FMT_YUV420SP ? AV_PIX_FMT_NV12 : AV_PIX_FMT_NV21;
            store_yuv_frame(d, src, lines, avfmt, w, h);
        } else {
            record_decode_error(d);
        }
        mpp_frame_deinit(&frame);
    }
}

static int decode_mpp(orbita_h264_decoder_t *d, const uint8_t *data, size_t size) {
    MppPacket packet = NULL;
    if (mpp_packet_init(&packet, (void *)data, size) != MPP_OK) return -1;
    mpp_packet_set_pos(packet, (void *)data);
    mpp_packet_set_length(packet, size);

    MPP_RET ret = MPP_NOK;
    for (int attempt = 0; attempt < 8; ++attempt) {
        ret = d->mpp_api->decode_put_packet(d->mpp_ctx, packet);
        if (ret == MPP_OK) break;
        mpp_drain(d);
        struct timespec pause = {0, 1000000L};
        nanosleep(&pause, NULL);
    }
    mpp_packet_deinit(&packet);
    if (ret != MPP_OK) return -1;
    mpp_drain(d);
    return 0;
}
#endif

static int init_ffmpeg_context(orbita_h264_decoder_t *d) {
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec) return -1;
    d->avctx = avcodec_alloc_context3(codec);
    d->avpkt = av_packet_alloc();
    d->avframe = av_frame_alloc();
    if (!d->avctx || !d->avpkt || !d->avframe) return -1;
    /* Slice threading keeps latency lower than frame threading. */
    d->avctx->thread_count = 2;
    d->avctx->thread_type = FF_THREAD_SLICE;
    d->avctx->flags2 |= AV_CODEC_FLAG2_FAST;
    if (avcodec_open2(d->avctx, codec, NULL) < 0) return -1;
    return 0;
}

static int open_ffmpeg(orbita_h264_decoder_t *d) {
    if (init_ffmpeg_context(d) != 0) return -1;
    d->backend = ORBITA_H264_BACKEND_FFMPEG;
    fprintf(stderr, "[ORBITA-ARKOS][video] FFmpeg H.264 software fallback selected\\n");
    return 0;
}

static int decode_ffmpeg(orbita_h264_decoder_t *d, const uint8_t *data, size_t size) {
    av_packet_unref(d->avpkt);
    if (av_new_packet(d->avpkt, (int)size) < 0) return -1;
    memcpy(d->avpkt->data, data, size);
    if (avcodec_send_packet(d->avctx, d->avpkt) < 0) return -1;
    for (;;) {
        int ret = avcodec_receive_frame(d->avctx, d->avframe);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
        if (ret < 0) return -1;
        const uint8_t *src[4] = {
            d->avframe->data[0], d->avframe->data[1],
            d->avframe->data[2], d->avframe->data[3]
        };
        store_yuv_frame(d, src, d->avframe->linesize, (enum AVPixelFormat)d->avframe->format,
                        d->avframe->width, d->avframe->height);
        av_frame_unref(d->avframe);
    }
    av_packet_unref(d->avpkt);
    return 0;
}

static void *decoder_worker(void *arg) {
    orbita_h264_decoder_t *d = (orbita_h264_decoder_t *)arg;
    for (;;) {
        pthread_mutex_lock(&d->lock);
        while (!d->stop && !d->reset_requested && d->q_count == 0)
            pthread_cond_wait(&d->ready, &d->lock);
        if (d->stop) { pthread_mutex_unlock(&d->lock); break; }

        if (d->reset_requested) {
            for (unsigned i = 0; i < ORBITA_H264_QUEUE; ++i) {
                free(d->queue[i].data);
                memset(&d->queue[i], 0, sizeof(d->queue[i]));
            }
            d->q_head = d->q_tail = d->q_count = 0;
            if (d->avctx) avcodec_flush_buffers(d->avctx);
#ifdef ORBITA_HAVE_MPP
            if (d->mpp_ctx) {
                mpp_destroy(d->mpp_ctx);
                d->mpp_ctx = NULL;
                d->mpp_api = NULL;
                if (open_mpp(d) != 0) {
                    d->backend = ORBITA_H264_BACKEND_FFMPEG;
                    fprintf(stderr, "[ORBITA-ARKOS][video] MPP session reset failed; keeping FFmpeg fallback\\n");
                }
            }
#endif
            d->yuv_width = d->yuv_height = 0;
            d->y_stride = d->c_stride = 0;
            d->frame_serial = 0;
            d->frames_decoded = 0;
            d->packets_submitted = 0;
            d->packets_dropped = 0;
            d->decode_errors = 0;
            d->fps_frames = d->fps_window = 0;
            d->fps_start_us = 0;
            d->need_keyframe = 1;
            d->reset_requested = 0;
            pthread_cond_broadcast(&d->ready);
            pthread_mutex_unlock(&d->lock);
            continue;
        }

        packet_slot_t item = d->queue[d->q_tail];
        d->queue[d->q_tail].data = NULL;
        d->queue[d->q_tail].size = 0;
        d->queue[d->q_tail].idr = 0;
        d->q_tail = (d->q_tail + 1u) % ORBITA_H264_QUEUE;
        d->q_count--;
        int wait_for_idr = d->need_keyframe && !item.idr;
        if (wait_for_idr) d->packets_dropped++;
        pthread_mutex_unlock(&d->lock);

        if (wait_for_idr) {
            free(item.data);
            continue;
        }

        int ret = -1;
#ifdef ORBITA_HAVE_MPP
        if (d->backend == ORBITA_H264_BACKEND_ROCKCHIP_MPP) {
            ret = decode_mpp(d, item.data, item.size);
            if (ret != 0) {
                /* If the kernel driver is missing/incompatible, switch once to
                   software only when the fallback context was prepared. */
                pthread_mutex_lock(&d->lock);
                d->decode_errors++;
                d->need_keyframe = 1;
                int can_fallback = d->avctx != NULL;
                if (can_fallback) d->backend = ORBITA_H264_BACKEND_FFMPEG;
                pthread_mutex_unlock(&d->lock);
                if (can_fallback) {
                    fprintf(stderr, "[ORBITA-ARKOS][video] MPP failed; switching to FFmpeg fallback\\n");
                    ret = decode_ffmpeg(d, item.data, item.size);
                }
            }
        } else
#endif
        {
            ret = decode_ffmpeg(d, item.data, item.size);
        }
        pthread_mutex_lock(&d->lock);
        if (ret != 0) {
            d->decode_errors++;
            d->need_keyframe = 1;
        } else if (item.idr) {
            /* A complete IDR AU is the only safe recovery point after loss. */
            d->need_keyframe = 0;
        }
        pthread_mutex_unlock(&d->lock);
        free(item.data);
    }
    return NULL;
}

orbita_h264_decoder_t *orbita_h264_open(int preferred_width, int preferred_height) {
    orbita_h264_decoder_t *d = (orbita_h264_decoder_t *)calloc(1, sizeof(*d));
    if (!d) return NULL;
    pthread_mutex_init(&d->lock, NULL);
    pthread_cond_init(&d->ready, NULL);
    d->preferred_width = preferred_width > 0 ? preferred_width : ORBITA_OUTPUT_WIDTH;
    d->preferred_height = preferred_height > 0 ? preferred_height : ORBITA_OUTPUT_HEIGHT;
    if (d->preferred_width > ORBITA_OUTPUT_WIDTH) d->preferred_width = ORBITA_OUTPUT_WIDTH;
    if (d->preferred_height > ORBITA_OUTPUT_HEIGHT) d->preferred_height = ORBITA_OUTPUT_HEIGHT;

#ifdef ORBITA_HAVE_MPP
    if (open_mpp(d) != 0)
        fprintf(stderr, "[ORBITA-ARKOS][video] Rockchip MPP not ready; probing FFmpeg\\n");
#endif
    if (d->backend == ORBITA_H264_BACKEND_ROCKCHIP_MPP) {
        /* Prepare the software fallback in advance. */
        if (init_ffmpeg_context(d) != 0)
            fprintf(stderr, "[ORBITA-ARKOS][video] FFmpeg fallback unavailable; staying on MPP\\n");
    } else if (open_ffmpeg(d) != 0) {
#ifdef ORBITA_HAVE_MPP
        if (d->mpp_ctx) { mpp_destroy(d->mpp_ctx); }
#endif
        pthread_cond_destroy(&d->ready);
        pthread_mutex_destroy(&d->lock);
        free(d);
        return NULL;
    }

    d->running = 1;
    if (pthread_create(&d->worker, NULL, decoder_worker, d) != 0) {
        d->running = 0;
        if (d->avctx) avcodec_free_context(&d->avctx);
        if (d->avpkt) av_packet_free(&d->avpkt);
        if (d->avframe) av_frame_free(&d->avframe);
#ifdef ORBITA_HAVE_MPP
        if (d->mpp_ctx) { mpp_destroy(d->mpp_ctx); }
#endif
        pthread_cond_destroy(&d->ready);
        pthread_mutex_destroy(&d->lock);
        free(d);
        return NULL;
    }
    return d;
}

void orbita_h264_reset(orbita_h264_decoder_t *d) {
    if (!d) return;
    pthread_mutex_lock(&d->lock);
    d->reset_requested = 1;
    pthread_cond_signal(&d->ready);
    while (d->reset_requested && !d->stop)
        pthread_cond_wait(&d->ready, &d->lock);
    pthread_mutex_unlock(&d->lock);
}

int orbita_h264_submit_annexb(orbita_h264_decoder_t *d,
                              const uint8_t *access_unit, size_t length, int is_idr) {
    if (!d || !access_unit || length == 0 || length > 2u * 1024u * 1024u) {
        if (d) {
            pthread_mutex_lock(&d->lock);
            d->need_keyframe = 1;
            d->packets_dropped++;
            pthread_mutex_unlock(&d->lock);
        }
        return -1;
    }
    uint8_t *copy = (uint8_t *)malloc(length);
    if (!copy) return -1;
    memcpy(copy, access_unit, length);

    pthread_mutex_lock(&d->lock);
    if (d->stop || d->q_count == ORBITA_H264_QUEUE) {
        d->packets_dropped++;
        d->need_keyframe = 1;
        pthread_mutex_unlock(&d->lock);
        free(copy);
        return -2;
    }
    packet_slot_t *slot = &d->queue[d->q_head];
    slot->data = copy;
    slot->size = length;
    slot->idr = is_idr != 0;
    d->q_head = (d->q_head + 1u) % ORBITA_H264_QUEUE;
    d->q_count++;
    d->packets_submitted++;
    pthread_cond_signal(&d->ready);
    pthread_mutex_unlock(&d->lock);
    return 0;
}

int orbita_h264_copy_latest_yuv420p(orbita_h264_decoder_t *d,
                                    uint8_t *dst, size_t capacity,
                                    int *width, int *height,
                                    int *y_stride, int *c_stride,
                                    uint64_t *last_serial) {
    if (!d || !dst) return -1;
    pthread_mutex_lock(&d->lock);
    int w = d->yuv_width, h = d->yuv_height;
    int ys = d->y_stride, cs = d->c_stride;
    size_t y_bytes = (size_t)ys * (size_t)h;
    size_t c_bytes = (size_t)cs * (size_t)((h + 1) / 2);
    size_t required = y_bytes + 2u * c_bytes;

    if (!d->frame_serial || !required ||
        (last_serial && *last_serial == d->frame_serial)) {
        pthread_mutex_unlock(&d->lock);
        return 0;
    }
    if (capacity < required) {
        pthread_mutex_unlock(&d->lock);
        return -1;
    }
    memcpy(dst, d->yuv, required);
    if (width) *width = w;
    if (height) *height = h;
    if (y_stride) *y_stride = ys;
    if (c_stride) *c_stride = cs;
    if (last_serial) *last_serial = d->frame_serial;
    pthread_mutex_unlock(&d->lock);
    return 1;
}

void orbita_h264_get_stats(orbita_h264_decoder_t *d, orbita_h264_stats_t *out) {
    if (!d || !out) return;
    pthread_mutex_lock(&d->lock);
    memset(out, 0, sizeof(*out));
    out->packets_submitted = d->packets_submitted;
    out->packets_dropped = d->packets_dropped;
    out->frames_decoded = d->frames_decoded;
    out->decode_errors = d->decode_errors;
    out->fps_window = d->fps_window;
    out->width = (uint32_t)d->yuv_width;
    out->height = (uint32_t)d->yuv_height;
    out->backend = d->backend;
    out->need_keyframe = d->need_keyframe;
    pthread_mutex_unlock(&d->lock);
}

void orbita_h264_close(orbita_h264_decoder_t *d) {
    if (!d) return;
    pthread_mutex_lock(&d->lock);
    d->stop = 1;
    pthread_cond_broadcast(&d->ready);
    pthread_mutex_unlock(&d->lock);
    pthread_join(d->worker, NULL);

    for (unsigned i = 0; i < ORBITA_H264_QUEUE; ++i) free(d->queue[i].data);
    avcodec_free_context(&d->avctx);
    av_packet_free(&d->avpkt);
    av_frame_free(&d->avframe);
    sws_freeContext(d->sws);
#ifdef ORBITA_HAVE_MPP
    if (d->mpp_ctx) {
        mpp_destroy(d->mpp_ctx);
    }
#endif
    free(d->yuv);
    free(d->scratch_yuv);
    pthread_cond_destroy(&d->ready);
    pthread_mutex_destroy(&d->lock);
    free(d);
}
