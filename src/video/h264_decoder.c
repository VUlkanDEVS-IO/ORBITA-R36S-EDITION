#define _POSIX_C_SOURCE 200809L
#include "orbita_h264.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#if defined(__aarch64__) || defined(__ARM_NEON)
#include <arm_neon.h>
#endif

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

typedef struct { uint8_t *data; size_t size; int idr; uint64_t queued_us; } packet_slot_t;

struct orbita_h264_decoder {
    pthread_mutex_t lock;
    pthread_mutex_t frame_lock;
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
    uint64_t yuv_published_us;
    uint64_t packets_submitted, packets_dropped, frames_decoded, decode_errors;
    uint64_t decode_time_us_total, decode_time_us_max, decode_samples;
    uint64_t queue_wait_us_total, queue_wait_us_max, queue_samples;
    uint64_t publish_time_us_total, publish_time_us_max, publish_samples;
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
    MppBufferGroup mpp_group;
    int mpp_active;
    int mpp_frame_verified;
    unsigned mpp_consecutive_errors;
    unsigned mpp_no_output_access_units;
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
    if (source_width <= 0 || source_height <= 0 || !src_data[0]) return;
    uint64_t publish_started_us = monotonic_us();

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
    out_w &= ~1;
    out_h &= ~1;

    const int y_stride = out_w;
    const int uv_stride = out_w;
    const int uv_height = out_h / 2;
    const size_t y_bytes = (size_t)y_stride * (size_t)out_h;
    const size_t uv_bytes = (size_t)uv_stride * (size_t)uv_height;
    const size_t need = y_bytes + uv_bytes;

    if (need > d->scratch_capacity) {
        uint8_t *replacement = (uint8_t *)realloc(d->scratch_yuv, need);
        if (!replacement) { record_decode_error(d); return; }
        d->scratch_yuv = replacement;
        d->scratch_capacity = need;
    }

    int rows = 0;
    const int is_semiplanar = source_format == AV_PIX_FMT_NV12 ||
                              source_format == AV_PIX_FMT_NV21;
    const int native_640 = source_width == out_w && source_height == out_h &&
                           out_w == 640 && out_h == 360 && is_semiplanar &&
                           src_data[1] && src_linesize[0] >= source_width &&
                           src_linesize[1] >= source_width;
    const int downscale_2x = source_width == out_w * 2 &&
                             source_height == out_h * 2 &&
                             out_w == 640 && out_h == 360 && is_semiplanar &&
                             src_data[1] && src_linesize[0] >= source_width &&
                             src_linesize[1] >= source_width;

    if (native_640) {
        /* Preserve MPP's NV12/NV21 layout: one luma plane + interleaved UV. */
        for (int row = 0; row < out_h; ++row)
            memcpy(d->scratch_yuv + (size_t)row * y_stride,
                   src_data[0] + (size_t)row * src_linesize[0], (size_t)out_w);
        uint8_t *dst_uv = d->scratch_yuv + y_bytes;
        for (int row = 0; row < uv_height; ++row)
            memcpy(dst_uv + (size_t)row * uv_stride,
                   src_data[1] + (size_t)row * src_linesize[1], (size_t)out_w);
        rows = out_h;
    } else if (downscale_2x) {
        /* 1280x720 -> 640x360; box-filter luma and chroma without planar conversion. */
        uint8_t *dst_y = d->scratch_yuv;
        uint8_t *dst_uv = d->scratch_yuv + y_bytes;
        for (int row = 0; row < out_h; ++row) {
            const uint8_t *src0 = src_data[0] + (size_t)(row * 2) * src_linesize[0];
            const uint8_t *src1 = src0 + src_linesize[0];
            uint8_t *dst = dst_y + (size_t)row * y_stride;
            int col = 0;
#if defined(__aarch64__) || defined(__ARM_NEON)
            for (; col + 16 <= out_w; col += 16) {
                uint8x16x2_t a = vld2q_u8(src0 + (size_t)col * 2u);
                uint8x16x2_t b = vld2q_u8(src1 + (size_t)col * 2u);
                uint8x16_t top = vrhaddq_u8(a.val[0], a.val[1]);
                uint8x16_t bottom = vrhaddq_u8(b.val[0], b.val[1]);
                vst1q_u8(dst + col, vrhaddq_u8(top, bottom));
            }
#endif
            for (; col < out_w; ++col) {
                unsigned sum = src0[col * 2] + src0[col * 2 + 1] +
                               src1[col * 2] + src1[col * 2 + 1];
                dst[col] = (uint8_t)((sum + 2u) >> 2);
            }
        }

        const int u_first = source_format == AV_PIX_FMT_NV12 ? 0 : 1;
        const int v_first = 1 - u_first;
        for (int row = 0; row < uv_height; ++row) {
            const uint8_t *src0 = src_data[1] + (size_t)(row * 2) * src_linesize[1];
            const uint8_t *src1 = src0 + src_linesize[1];
            uint8_t *dst = dst_uv + (size_t)row * uv_stride;
            int col = 0;
#if defined(__aarch64__) || defined(__ARM_NEON)
            for (; col + 16 <= out_w / 2; col += 16) {
                uint8x16x4_t a = vld4q_u8(src0 + (size_t)col * 4u);
                uint8x16x4_t b = vld4q_u8(src1 + (size_t)col * 4u);
                uint8x16_t u0 = vrhaddq_u8(a.val[u_first], a.val[u_first + 2]);
                uint8x16_t u1 = vrhaddq_u8(b.val[u_first], b.val[u_first + 2]);
                uint8x16_t v0 = vrhaddq_u8(a.val[v_first], a.val[v_first + 2]);
                uint8x16_t v1 = vrhaddq_u8(b.val[v_first], b.val[v_first + 2]);
                uint8x16x2_t uv;
                uv.val[0] = vrhaddq_u8(u0, u1);
                uv.val[1] = vrhaddq_u8(v0, v1);
                vst2q_u8(dst + (size_t)col * 2u, uv);
            }
#endif
            for (; col < out_w / 2; ++col) {
                size_t at = (size_t)col * 4u;
                unsigned u = src0[at + (size_t)u_first] +
                             src0[at + 2u + (size_t)u_first] +
                             src1[at + (size_t)u_first] +
                             src1[at + 2u + (size_t)u_first];
                unsigned v = src0[at + (size_t)v_first] +
                             src0[at + 2u + (size_t)v_first] +
                             src1[at + (size_t)v_first] +
                             src1[at + 2u + (size_t)v_first];
                dst[col * 2] = (uint8_t)((u + 2u) >> 2);
                dst[col * 2 + 1] = (uint8_t)((v + 2u) >> 2);
            }
        }
        rows = out_h;
    } else {
        /* FFmpeg fallback also emits NV12 so the renderer has one common format. */
        d->sws = sws_getCachedContext(d->sws, source_width, source_height, source_format,
                                      out_w, out_h, AV_PIX_FMT_NV12, SWS_FAST_BILINEAR,
                                      NULL, NULL, NULL);
        if (!d->sws) { record_decode_error(d); return; }
        uint8_t *dst_data[4] = { d->scratch_yuv, d->scratch_yuv + y_bytes, NULL, NULL };
        int dst_linesize[4] = { y_stride, uv_stride, 0, 0 };
        rows = sws_scale(d->sws, src_data, src_linesize, 0, source_height,
                         dst_data, dst_linesize);
    }
    if (rows <= 0) { record_decode_error(d); return; }

    /* The frame lock pins the published buffer only during the SDL upload.
       Packet enqueue uses the separate decoder lock and never waits on SDL. */
    pthread_mutex_lock(&d->frame_lock);
    if (need > d->yuv_capacity) {
        uint8_t *replacement = (uint8_t *)realloc(d->yuv, need);
        if (!replacement) {
            pthread_mutex_unlock(&d->frame_lock);
            record_decode_error(d);
            return;
        }
        d->yuv = replacement;
        d->yuv_capacity = need;
    }
    /* Publish packed NV12 by swapping producer/consumer buffers (no frame memcpy). */
    uint8_t *published = d->yuv;
    d->yuv = d->scratch_yuv;
    d->scratch_yuv = published;
    size_t published_capacity = d->yuv_capacity;
    d->yuv_capacity = d->scratch_capacity;
    d->scratch_capacity = published_capacity;
    d->yuv_width = out_w;
    d->yuv_height = out_h;
    d->y_stride = y_stride;
    d->c_stride = uv_stride;
    d->frame_serial++;
    d->yuv_published_us = monotonic_us();
    pthread_mutex_unlock(&d->frame_lock);

    pthread_mutex_lock(&d->lock);
    d->frames_decoded++;
    uint64_t now = monotonic_us();
    if (!d->fps_start_us) d->fps_start_us = now;
    d->fps_frames++;
    uint64_t publish_elapsed_us = now - publish_started_us;
    d->publish_time_us_total += publish_elapsed_us;
    if (publish_elapsed_us > d->publish_time_us_max) d->publish_time_us_max = publish_elapsed_us;
    d->publish_samples++;
    if (now - d->fps_start_us >= 1000000u) {
        d->fps_window = (uint32_t)(((uint64_t)d->fps_frames * 1000000u) /
                                   (now - d->fps_start_us));
        d->fps_frames = 0;
        d->fps_start_us = now;
    }
    pthread_mutex_unlock(&d->lock);
}
#ifdef ORBITA_HAVE_MPP
static int mpp_device_ready(void) {
    static const char *const nodes[] = {
        "/dev/mpp_service", "/dev/mpp-service",
        "/dev/vpu_service", "/dev/vpu-service"
    };
    int found = 0;
    for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); ++i) {
        if (access(nodes[i], F_OK) != 0) continue;
        found = 1;
        if (access(nodes[i], R_OK | W_OK) == 0) {
            fprintf(stderr, "[ORBITA-ARKOS][MPP] device node acessível: %s\n", nodes[i]);
            return 0;
        }
        fprintf(stderr,
                "[ORBITA-ARKOS][MPP] %s existe, mas o usuário do ORBITA não tem leitura/escrita: %s\n",
                nodes[i], strerror(errno));
    }
    if (!found)
        fprintf(stderr, "[ORBITA-ARKOS][MPP] nenhum nó de serviço MPP/VPU encontrado\n");
    return -1;
}

static int mpp_prepare_info_change(orbita_h264_decoder_t *d, MppFrame frame) {
    size_t buffer_size = mpp_frame_get_buf_size(frame);
    if (buffer_size == 0) {
        fprintf(stderr, "[ORBITA-ARKOS][MPP] INFO_CHANGE sem tamanho de buffer válido\n");
        return -1;
    }

    if (!d->mpp_group) {
        MPP_RET group_ret = MPP_NOK;
        if (access("/dev/dri/renderD128", R_OK | W_OK) == 0 ||
            access("/dev/dri/card0", R_OK | W_OK) == 0) {
            fprintf(stderr, "[ORBITA-ARKOS][MPP] usando alocador DRM (IOMMU/render node)\n");
            group_ret = mpp_buffer_group_get_internal(&d->mpp_group, MPP_BUFFER_TYPE_DRM);
        } else if (access("/dev/ion", R_OK | W_OK) == 0) {
            fprintf(stderr, "[ORBITA-ARKOS][MPP] usando alocador ION\n");
            group_ret = mpp_buffer_group_get_internal(&d->mpp_group, MPP_BUFFER_TYPE_ION);
        } else {
            fprintf(stderr, "[ORBITA-ARKOS][MPP] sem acesso a /dev/dri/renderD128, /dev/dri/card0 ou /dev/ion\n");
            return -1;
        }
        if (group_ret != MPP_OK) {
            fprintf(stderr, "[ORBITA-ARKOS][MPP] falha ao criar buffer group (allocator ret=%d)\n",
                    group_ret);
            return -1;
        }
    } else {
        (void)mpp_buffer_group_clear(d->mpp_group);
    }

    if (mpp_buffer_group_limit_config(d->mpp_group, buffer_size, 24) != MPP_OK ||
        d->mpp_api->control(d->mpp_ctx, MPP_DEC_SET_EXT_BUF_GROUP,
                            d->mpp_group) != MPP_OK ||
        d->mpp_api->control(d->mpp_ctx, MPP_DEC_SET_INFO_CHANGE_READY,
                            NULL) != MPP_OK) {
        fprintf(stderr, "[ORBITA-ARKOS][MPP] falha na configuração INFO_CHANGE/EXT_BUF_GROUP\n");
        return -1;
    }
    fprintf(stderr, "[ORBITA-ARKOS][MPP] buffers externos configurados: %zu bytes, 24 frames\n",
            buffer_size);
    return 0;
}

static int open_mpp(orbita_h264_decoder_t *d) {
    if (mpp_device_ready() != 0) return -1;
    if (mpp_check_support_format(MPP_CTX_DEC, MPP_VIDEO_CodingAVC) != MPP_OK) {
        fprintf(stderr, "[ORBITA-ARKOS][MPP] driver não declara suporte H.264\n");
        return -1;
    }
    if (mpp_create(&d->mpp_ctx, &d->mpp_api) != MPP_OK) {
        fprintf(stderr, "[ORBITA-ARKOS][MPP] mpp_create falhou\n");
        return -1;
    }
    if (mpp_init(d->mpp_ctx, MPP_CTX_DEC, MPP_VIDEO_CodingAVC) != MPP_OK) {
        fprintf(stderr, "[ORBITA-ARKOS][MPP] mpp_init H.264 falhou\n");
        mpp_destroy(d->mpp_ctx);
        d->mpp_ctx = NULL;
        d->mpp_api = NULL;
        return -1;
    }
    MppFrameFormat output = MPP_FMT_YUV420SP;
    MPP_RET format_result = d->mpp_api->control(d->mpp_ctx, MPP_DEC_SET_OUTPUT_FORMAT,
                                                &output);
    if (format_result != MPP_OK) {
        fprintf(stderr, "[ORBITA-ARKOS][MPP] aviso: não foi possível fixar NV12 (%d)\n",
                format_result);
    }
    d->mpp_active = 1;
    d->mpp_frame_verified = 0;
    d->mpp_consecutive_errors = 0;
    d->mpp_no_output_access_units = 0;
    d->backend = ORBITA_H264_BACKEND_NONE;
    fprintf(stderr, "[ORBITA-ARKOS][MPP] contexto H.264 aberto; hardware ainda não validado\n");
    return 0;
}

/* Drain output with a short bounded wait on the first frame and non-blocking
   reads for the rest. MPP is asynchronous; immediate decode_get_frame() alone
   can leave the output queue full and stall packet submission. */
static int mpp_drain(orbita_h264_decoder_t *d) {
    int produced = 0;
    for (int count = 0; count < 32; ++count) {
        MPP_RET polled = d->mpp_api->poll(
            d->mpp_ctx, MPP_PORT_OUTPUT,
            count == 0 ? (MppPollType)5 : MPP_POLL_NON_BLOCK);
        if (polled != MPP_OK) break;

        MppFrame frame = NULL;
        MPP_RET ret = d->mpp_api->decode_get_frame(d->mpp_ctx, &frame);
        if (ret != MPP_OK || !frame) {
            if (ret != MPP_ERR_TIMEOUT && ret != MPP_OK)
                fprintf(stderr, "[ORBITA-ARKOS][MPP] decode_get_frame: %d\n", ret);
            break;
        }

        if (mpp_frame_get_info_change(frame)) {
            int configured = mpp_prepare_info_change(d, frame);
            mpp_frame_deinit(&frame);
            if (configured != 0) return -1;
            continue;
        }
        if (mpp_frame_get_errinfo(frame) || mpp_frame_get_discard(frame)) {
            mpp_frame_deinit(&frame);
            continue;
        }

        MppBuffer buffer = mpp_frame_get_buffer(frame);
        if (!buffer || mpp_buffer_sync_ro_begin(buffer) != MPP_OK) {
            fprintf(stderr, "[ORBITA-ARKOS][MPP] não foi possível sincronizar buffer de saída\n");
            mpp_frame_deinit(&frame);
            return -1;
        }

        uint8_t *base = (uint8_t *)mpp_buffer_get_ptr(buffer);
        int w = (int)mpp_frame_get_width(frame);
        int h = (int)mpp_frame_get_height(frame);
        int hs = (int)mpp_frame_get_hor_stride(frame);
        int vs = (int)mpp_frame_get_ver_stride(frame);
        int ox = (int)mpp_frame_get_offset_x(frame);
        int oy = (int)mpp_frame_get_offset_y(frame);
        MppFrameFormat fmt = mpp_frame_get_fmt(frame);
        size_t buffer_size = mpp_buffer_get_size(buffer);
        int valid = base && w > 0 && h > 0 && hs >= w + ox && vs >= h + oy;
        size_t y_plane_size = (size_t)hs * (size_t)vs;
        size_t uv_end = y_plane_size +
                        (size_t)(oy / 2 + (h + 1) / 2) * (size_t)hs;
        if (uv_end > buffer_size) valid = 0;

        if (valid && (fmt == MPP_FMT_YUV420SP || fmt == MPP_FMT_YUV420SP_VU)) {
            const uint8_t *src[4] = {
                base + (size_t)oy * (size_t)hs + (size_t)ox,
                base + y_plane_size + (size_t)(oy / 2) * (size_t)hs + (size_t)ox,
                NULL, NULL
            };
            int lines[4] = { hs, hs, 0, 0 };
            enum AVPixelFormat avfmt = fmt == MPP_FMT_YUV420SP
                ? AV_PIX_FMT_NV12 : AV_PIX_FMT_NV21;
            pthread_mutex_lock(&d->frame_lock);
            uint64_t prior_serial = d->frame_serial;
            pthread_mutex_unlock(&d->frame_lock);
            store_yuv_frame(d, src, lines, avfmt, w, h);
            pthread_mutex_lock(&d->frame_lock);
            int published = d->frame_serial != prior_serial;
            pthread_mutex_unlock(&d->frame_lock);
            pthread_mutex_lock(&d->lock);
            int first_hardware_frame = published && !d->mpp_frame_verified;
            if (published) {
                d->mpp_frame_verified = 1;
                d->backend = ORBITA_H264_BACKEND_ROCKCHIP_MPP;
            }
            pthread_mutex_unlock(&d->lock);
            if (!published) {
                (void)mpp_buffer_sync_ro_end(buffer);
                mpp_frame_deinit(&frame);
                return -1;
            }
            ++produced;
            if (first_hardware_frame) {
                fprintf(stderr, "[ORBITA-ARKOS][MPP] HARDWARE VALIDADO: primeiro frame H.264 real (%dx%d, stride %dx%d)\n",
                        w, h, hs, vs);
            }
        } else {
            fprintf(stderr, "[ORBITA-ARKOS][MPP] frame inválido/formato não suportado fmt=%d %dx%d stride=%dx%d size=%zu\n",
                    (int)fmt, w, h, hs, vs, buffer_size);
            (void)mpp_buffer_sync_ro_end(buffer);
            mpp_frame_deinit(&frame);
            return -1;
        }

        (void)mpp_buffer_sync_ro_end(buffer);
        mpp_frame_deinit(&frame);
    }
    return produced;
}

static int decode_mpp(orbita_h264_decoder_t *d, const uint8_t *data, size_t size) {
    MppPacket source = NULL;
    MppPacket packet = NULL;
    if (mpp_packet_init(&source, (void *)data, size) != MPP_OK) return -1;
    MPP_RET copy_result = mpp_packet_copy_init(&packet, source);
    mpp_packet_deinit(&source);
    if (copy_result != MPP_OK) return -1;
    mpp_packet_set_pos(packet, mpp_packet_get_data(packet));
    mpp_packet_set_length(packet, size);

    MPP_RET ret = MPP_NOK;
    for (int attempt = 0; attempt < 8; ++attempt) {
        ret = d->mpp_api->decode_put_packet(d->mpp_ctx, packet);
        if (ret == MPP_OK) break;
        if (ret != MPP_ERR_BUFFER_FULL && ret != MPP_ERR_TIMEOUT) break;
        int drained = mpp_drain(d);
        if (drained < 0) break;
        struct timespec pause = {0, 1000000L};
        nanosleep(&pause, NULL);
    }
    mpp_packet_deinit(&packet);
    if (ret != MPP_OK) return -1;
    return mpp_drain(d);
}
#endif /* ORBITA_HAVE_MPP */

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
            }
            if (d->mpp_group) {
                mpp_buffer_group_put(d->mpp_group);
                d->mpp_group = NULL;
            }
            d->mpp_active = 0;
            d->mpp_frame_verified = 0;
            d->mpp_consecutive_errors = 0;
            d->mpp_no_output_access_units = 0;
            if (open_mpp(d) != 0) {
                d->backend = ORBITA_H264_BACKEND_FFMPEG;
                fprintf(stderr, "[ORBITA-ARKOS][video] reset MPP falhou; mantendo fallback FFmpeg\\n");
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
        uint64_t queue_wait_us = monotonic_us() - item.queued_us;
        d->queue_wait_us_total += queue_wait_us;
        if (queue_wait_us > d->queue_wait_us_max) d->queue_wait_us_max = queue_wait_us;
        d->queue_samples++;
        int wait_for_idr = d->need_keyframe && !item.idr;
        if (wait_for_idr) d->packets_dropped++;
        pthread_mutex_unlock(&d->lock);

        if (wait_for_idr) {
            free(item.data);
            continue;
        }

        uint64_t decode_started_us = monotonic_us();
        int ret = -1;
#ifdef ORBITA_HAVE_MPP
        if (d->mpp_active) {
            int mpp_result = decode_mpp(d, item.data, item.size);
            int switch_to_software = 0;
            pthread_mutex_lock(&d->lock);
            if (mpp_result < 0) {
                d->decode_errors++;
                d->mpp_consecutive_errors++;
            } else {
                d->mpp_consecutive_errors = 0;
                if (mpp_result > 0) d->mpp_no_output_access_units = 0;
                else d->mpp_no_output_access_units++;
            }
            if (d->mpp_consecutive_errors >= 5 ||
                d->mpp_no_output_access_units >= 45) {
                d->mpp_active = 0;
                d->mpp_frame_verified = 0;
                switch_to_software = d->avctx != NULL;
                d->backend = switch_to_software
                    ? ORBITA_H264_BACKEND_FFMPEG : ORBITA_H264_BACKEND_NONE;
                d->need_keyframe = 1;
                fprintf(stderr,
                    "[ORBITA-ARKOS][MPP] hardware sem saída estável (%u erros, %u AUs sem frame); fallback FFmpeg%s\n",
                    d->mpp_consecutive_errors, d->mpp_no_output_access_units,
                    switch_to_software ? " preparado" : " indisponível");
            }
            pthread_mutex_unlock(&d->lock);

            if (switch_to_software) {
                /* No other thread uses the MPP context after mpp_active is cleared. */
                if (d->mpp_ctx) {
                    mpp_destroy(d->mpp_ctx);
                    d->mpp_ctx = NULL;
                    d->mpp_api = NULL;
                }
                if (d->mpp_group) {
                    mpp_buffer_group_put(d->mpp_group);
                    d->mpp_group = NULL;
                }
                /* Start software recovery only at a complete IDR access unit. */
                ret = item.idr ? decode_ffmpeg(d, item.data, item.size) : -1;
            } else {
                /* Keep MPP after an isolated miss; do not claim a frame was output. */
                ret = mpp_result < 0 ? -1 : 0;
            }
        } else
#endif
        {
            ret = d->avctx ? decode_ffmpeg(d, item.data, item.size) : -1;
        }
        pthread_mutex_lock(&d->lock);
        uint64_t decode_elapsed_us = monotonic_us() - decode_started_us;
        d->decode_time_us_total += decode_elapsed_us;
        if (decode_elapsed_us > d->decode_time_us_max) d->decode_time_us_max = decode_elapsed_us;
        d->decode_samples++;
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
    pthread_mutex_init(&d->frame_lock, NULL);
    pthread_cond_init(&d->ready, NULL);
    d->preferred_width = preferred_width > 0 ? preferred_width : ORBITA_OUTPUT_WIDTH;
    d->preferred_height = preferred_height > 0 ? preferred_height : ORBITA_OUTPUT_HEIGHT;
    if (d->preferred_width > ORBITA_OUTPUT_WIDTH) d->preferred_width = ORBITA_OUTPUT_WIDTH;
    if (d->preferred_height > ORBITA_OUTPUT_HEIGHT) d->preferred_height = ORBITA_OUTPUT_HEIGHT;

#ifdef ORBITA_HAVE_MPP
    if (open_mpp(d) != 0)
        fprintf(stderr, "[ORBITA-ARKOS][video] Rockchip MPP not ready; probing FFmpeg\\n");
#endif
    if (d->mpp_active) {
        /* Prepare the software fallback in advance. */
        if (init_ffmpeg_context(d) != 0)
            fprintf(stderr, "[ORBITA-ARKOS][video] FFmpeg fallback unavailable; staying on MPP\\n");
    } else if (open_ffmpeg(d) != 0) {
#ifdef ORBITA_HAVE_MPP
        if (d->mpp_ctx) { mpp_destroy(d->mpp_ctx); }
        if (d->mpp_group) { mpp_buffer_group_put(d->mpp_group); }
#endif
        pthread_cond_destroy(&d->ready);
        pthread_mutex_destroy(&d->frame_lock);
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
        pthread_mutex_destroy(&d->frame_lock);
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
    slot->queued_us = monotonic_us();
    d->q_head = (d->q_head + 1u) % ORBITA_H264_QUEUE;
    d->q_count++;
    d->packets_submitted++;
    pthread_cond_signal(&d->ready);
    pthread_mutex_unlock(&d->lock);
    return 0;
}

int orbita_h264_acquire_latest_nv12(orbita_h264_decoder_t *d,
                                     const uint8_t **frame_data,
                                     int *width, int *height,
                                     int *y_stride, int *uv_stride,
                                     uint64_t *last_serial,
                                     uint64_t *published_at_us) {
    if (!d || !frame_data || !last_serial) return -1;
    *frame_data = NULL;
    pthread_mutex_lock(&d->frame_lock);
    int w = d->yuv_width, h = d->yuv_height;
    int ys = d->y_stride, uvs = d->c_stride;
    if (!d->frame_serial || !d->yuv || w <= 0 || h <= 0 ||
        *last_serial == d->frame_serial) {
        pthread_mutex_unlock(&d->frame_lock);
        return 0;
    }
    *frame_data = d->yuv;
    if (width) *width = w;
    if (height) *height = h;
    if (y_stride) *y_stride = ys;
    if (uv_stride) *uv_stride = uvs;
    *last_serial = d->frame_serial;
    if (published_at_us) *published_at_us = d->yuv_published_us;
    /* Keep the frame lock until release so the producer cannot recycle
       this buffer while SDL synchronously uploads the two NV12 planes. */
    return 1;
}

void orbita_h264_release_latest_nv12(orbita_h264_decoder_t *d) {
    if (d) pthread_mutex_unlock(&d->frame_lock);
}

int orbita_h264_copy_latest_nv12(orbita_h264_decoder_t *d,
                                  uint8_t *dst, size_t capacity,
                                  int *width, int *height,
                                  int *y_stride, int *uv_stride,
                                  uint64_t *last_serial) {
    if (!d || !dst) return -1;
    pthread_mutex_lock(&d->frame_lock);
    int w = d->yuv_width, h = d->yuv_height;
    int ys = d->y_stride, uvs = d->c_stride;
    size_t required = (size_t)ys * (size_t)h +
                      (size_t)uvs * (size_t)(h / 2);
    if (!d->frame_serial || !required ||
        (last_serial && *last_serial == d->frame_serial)) {
        pthread_mutex_unlock(&d->frame_lock);
        return 0;
    }
    if (capacity < required) {
        pthread_mutex_unlock(&d->frame_lock);
        return -1;
    }
    memcpy(dst, d->yuv, required);
    if (width) *width = w;
    if (height) *height = h;
    if (y_stride) *y_stride = ys;
    if (uv_stride) *uv_stride = uvs;
    if (last_serial) *last_serial = d->frame_serial;
    pthread_mutex_unlock(&d->frame_lock);
    return 1;
}

/* Compatibility API for older IYUV consumers. The main renderer uses NV12. */
int orbita_h264_copy_latest_yuv420p(orbita_h264_decoder_t *d,
                                    uint8_t *dst, size_t capacity,
                                    int *width, int *height,
                                    int *y_stride, int *c_stride,
                                    uint64_t *last_serial) {
    if (!d || !dst) return -1;
    pthread_mutex_lock(&d->frame_lock);
    int w = d->yuv_width, h = d->yuv_height;
    int ys = d->y_stride, uvs = d->c_stride;
    int cs = w / 2;
    size_t y_bytes = (size_t)ys * (size_t)h;
    size_t c_bytes = (size_t)cs * (size_t)(h / 2);
    size_t required = y_bytes + 2u * c_bytes;
    if (!d->frame_serial || !required ||
        (last_serial && *last_serial == d->frame_serial)) {
        pthread_mutex_unlock(&d->frame_lock);
        return 0;
    }
    if (capacity < required) {
        pthread_mutex_unlock(&d->frame_lock);
        return -1;
    }
    memcpy(dst, d->yuv, y_bytes);
    const uint8_t *src_uv = d->yuv + y_bytes;
    uint8_t *dst_u = dst + y_bytes;
    uint8_t *dst_v = dst_u + c_bytes;
    for (int row = 0; row < h / 2; ++row) {
        const uint8_t *src = src_uv + (size_t)row * uvs;
        uint8_t *u = dst_u + (size_t)row * cs;
        uint8_t *v = dst_v + (size_t)row * cs;
        for (int col = 0; col < w / 2; ++col) {
            u[col] = src[col * 2];
            v[col] = src[col * 2 + 1];
        }
    }
    if (width) *width = w;
    if (height) *height = h;
    if (y_stride) *y_stride = ys;
    if (c_stride) *c_stride = cs;
    if (last_serial) *last_serial = d->frame_serial;
    pthread_mutex_unlock(&d->frame_lock);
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
    out->decode_time_us_avg = d->decode_samples ? d->decode_time_us_total / d->decode_samples : 0;
    out->decode_time_us_max = d->decode_time_us_max;
    out->queue_wait_us_avg = d->queue_samples ? d->queue_wait_us_total / d->queue_samples : 0;
    out->queue_wait_us_max = d->queue_wait_us_max;
    out->publish_time_us_avg = d->publish_samples ? d->publish_time_us_total / d->publish_samples : 0;
    out->publish_time_us_max = d->publish_time_us_max;
    out->queue_depth = d->q_count;
    out->fps_window = d->fps_window;
    out->backend = d->backend;
    out->hardware_verified = d->mpp_frame_verified;
    out->need_keyframe = d->need_keyframe;
    pthread_mutex_unlock(&d->lock);
    pthread_mutex_lock(&d->frame_lock);
    out->width = (uint32_t)d->yuv_width;
    out->height = (uint32_t)d->yuv_height;
    pthread_mutex_unlock(&d->frame_lock);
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
    if (d->mpp_group) {
        mpp_buffer_group_put(d->mpp_group);
    }
#endif
    free(d->yuv);
    free(d->scratch_yuv);
    pthread_cond_destroy(&d->ready);
    pthread_mutex_destroy(&d->frame_lock);
    pthread_mutex_destroy(&d->lock);
    free(d);
}
