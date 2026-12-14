#define _POSIX_C_SOURCE 200809L
#include "h264_decoder.h"
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
#include "rk_mpi.h"
#include "mpp_frame.h"
#include "mpp_packet.h"
#include "mpp_buffer.h"
#include <errno.h>
#include <pthread.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#define AU_QUEUE_MAX 6
#define AU_MAX_BYTES (2u * 1024u * 1024u)
#define AU_QUEUE_MAX_BYTES (4u * 1024u * 1024u)

typedef struct au_node {
    uint8_t *data;
    size_t size;
    int idr;
    struct au_node *next;
} au_node;

struct orbita_h264_decoder {
    pthread_mutex_t lock;
    pthread_cond_t wake;
    pthread_t thread;
    int thread_started, stopping, initialized;
    int init_result;
    au_node *head, *tail;
    int queued, waiting_idr;
    size_t queue_bytes;
    uint8_t *latest;
    uint64_t sequence;
    orbita_h264_status status;
};

static enum AVPixelFormat choose_hw_format(AVCodecContext *ctx,
                                            const enum AVPixelFormat *formats) {
    (void)ctx;
    for (const enum AVPixelFormat *p=formats; *p!=AV_PIX_FMT_NONE; ++p)
        if (*p==AV_PIX_FMT_DRM_PRIME) return *p;
    for (const enum AVPixelFormat *p=formats; *p!=AV_PIX_FMT_NONE; ++p)
        if (*p==AV_PIX_FMT_NV12 || *p==AV_PIX_FMT_YUV420P) return *p;
    return formats[0];
}
static void free_queue(orbita_h264_decoder *d) {
    au_node *n=d->head;
    while(n){au_node *next=n->next;free(n->data);free(n);n=next;}
    d->head=d->tail=NULL;d->queued=0;d->queue_bytes=0;
    d->status.queue_depth=0;d->status.queue_bytes=0;
}
typedef struct {
    MppCtx ctx;
    MppApi *mpi;
    MppBufferGroup group;
} mpp_h264_decoder;

static AVCodecContext *open_v4l2_codec(orbita_h264_decoder *d, AVBufferRef **device) {
    const AVCodec *codec=avcodec_find_decoder(AV_CODEC_ID_H264);
    if(!codec)return NULL;
    for(int i=0;i<8;i++){
        char path[32];snprintf(path,sizeof(path),"/dev/media%d",i);
        AVBufferRef *hw=NULL;
        if(av_hwdevice_ctx_create(&hw,AV_HWDEVICE_TYPE_V4L2REQUEST,path,NULL,0)<0)continue;
        AVCodecContext *ctx=avcodec_alloc_context3(codec);
        if(!ctx){av_buffer_unref(&hw);return NULL;}
        ctx->flags|=AV_CODEC_FLAG_LOW_DELAY;ctx->flags2|=AV_CODEC_FLAG2_FAST;
        ctx->thread_count=1;ctx->thread_type=FF_THREAD_SLICE;
        ctx->get_format=choose_hw_format;ctx->hw_device_ctx=av_buffer_ref(hw);
        if(avcodec_open2(ctx,codec,NULL)>=0){
            *device=hw;d->status.hardware=0;
            snprintf(d->status.detail,sizeof(d->status.detail),
                     "V4L2 Request API inicializado; aguardando primeiro quadro (%s)",path);
            return ctx;
        }
        avcodec_free_context(&ctx);av_buffer_unref(&hw);
    }
    return NULL;
}
static int open_mpp_decoder(mpp_h264_decoder *m) {
    memset(m,0,sizeof(*m));
    if(access("/dev/mpp_service",R_OK|W_OK)!=0)return -1;
    if(mpp_check_support_format(MPP_CTX_DEC,MPP_VIDEO_CodingAVC)!=MPP_OK)return -1;
    if(mpp_create(&m->ctx,&m->mpi)!=MPP_OK)return -1;
    if(mpp_init(m->ctx,MPP_CTX_DEC,MPP_VIDEO_CodingAVC)!=MPP_OK){
        mpp_destroy(m->ctx);memset(m,0,sizeof(*m));return -1;
    }
    return 0;
}
static void close_mpp_decoder(mpp_h264_decoder *m) {
    if(!m)return;
    if(m->ctx)mpp_destroy(m->ctx);
    if(m->group)mpp_buffer_group_put(m->group);
    memset(m,0,sizeof(*m));
}
static AVCodecContext *open_software_codec(orbita_h264_decoder *d) {
    const AVCodec *codec=avcodec_find_decoder(AV_CODEC_ID_H264);
    if(!codec)return NULL;
    AVCodecContext *ctx=avcodec_alloc_context3(codec);
    if(!ctx)return NULL;
    ctx->flags|=AV_CODEC_FLAG_LOW_DELAY;ctx->flags2|=AV_CODEC_FLAG2_FAST;
    ctx->thread_count=2;ctx->thread_type=FF_THREAD_SLICE;
    if(avcodec_open2(ctx,codec,NULL)<0){avcodec_free_context(&ctx);return NULL;}
    pthread_mutex_lock(&d->lock);
    d->status.hardware=0;
    snprintf(d->status.detail,sizeof(d->status.detail),"FFmpeg software H.264 fallback (2 threads)");
    pthread_mutex_unlock(&d->lock);
    return ctx;
}
static void sleep_one_ms(void) {
    struct timespec ts={0,1000000};nanosleep(&ts,NULL);
}
static int mpp_prepare_info_change(mpp_h264_decoder *m,MppFrame frame) {
    size_t buf_size=mpp_frame_get_buf_size(frame);
    if(!m->group){
        if(mpp_buffer_group_get_internal(&m->group,MPP_BUFFER_TYPE_ION)!=MPP_OK)return -1;
    }else{
        mpp_buffer_group_clear(m->group);
    }
    if(mpp_buffer_group_limit_config(m->group,buf_size,24)!=MPP_OK)return -1;
    if(m->mpi->control(m->ctx,MPP_DEC_SET_EXT_BUF_GROUP,m->group)!=MPP_OK)return -1;
    if(m->mpi->control(m->ctx,MPP_DEC_SET_INFO_CHANGE_READY,NULL)!=MPP_OK)return -1;
    return 0;
}
static int publish_frame(orbita_h264_decoder *d, AVFrame *decoded, struct SwsContext **sws, AVFrame **out_frame);
static int mpp_publish_frame(orbita_h264_decoder *d,MppFrame frame,
                             struct SwsContext **sws, AVFrame **out_frame) {
    if(mpp_frame_get_errinfo(frame)||mpp_frame_get_discard(frame))return 1;
    MppBuffer buffer=mpp_frame_get_buffer(frame);
    uint8_t *base=buffer?(uint8_t*)mpp_buffer_get_ptr(buffer):NULL;
    if(!base)return -1;
    int w=(int)mpp_frame_get_width(frame),h=(int)mpp_frame_get_height(frame);
    int hs=(int)mpp_frame_get_hor_stride(frame),vs=(int)mpp_frame_get_ver_stride(frame);
    if(w<=0||h<=0||hs<w||vs<h)return -1;
    size_t ysize=(size_t)hs*vs,need=ysize+ysize/2;
    if(mpp_buffer_get_size(buffer)<need)return -1;
    AVFrame src;memset(&src,0,sizeof(src));src.width=w;src.height=h;
    MppFrameFormat fmt=mpp_frame_get_fmt(frame);
    if(fmt==MPP_FMT_YUV420SP){
        src.format=AV_PIX_FMT_NV12;src.data[0]=base;src.data[1]=base+ysize;
        src.linesize[0]=hs;src.linesize[1]=hs;
    }else if(fmt==MPP_FMT_YUV420SP_VU){
        src.format=AV_PIX_FMT_NV21;src.data[0]=base;src.data[1]=base+ysize;
        src.linesize[0]=hs;src.linesize[1]=hs;
    }else if(fmt==MPP_FMT_YUV420P){
        size_t csize=(size_t)(hs/2)*(vs/2);
        if(mpp_buffer_get_size(buffer)<ysize+2*csize)return -1;
        src.format=AV_PIX_FMT_YUV420P;src.data[0]=base;src.data[1]=base+ysize;src.data[2]=base+ysize+csize;
        src.linesize[0]=hs;src.linesize[1]=hs/2;src.linesize[2]=hs/2;
    }else return -1;
    return publish_frame(d,&src,sws,out_frame);
}
static int mpp_decode_access_unit(orbita_h264_decoder *d,mpp_h264_decoder *m,
                                  const uint8_t *data,size_t size,struct SwsContext **sws,
                                  AVFrame **out_frame) {
    MppPacket source=NULL,packet=NULL;
    if(mpp_packet_init(&source,(void*)data,size)!=MPP_OK)return -1;
    MPP_RET copy_ret=mpp_packet_copy_init(&packet,source);
    mpp_packet_deinit(&source);
    if(copy_ret!=MPP_OK)return -1;
    mpp_packet_set_pts(packet,0);
    MPP_RET ret=MPP_NOK;
    for(int attempt=0;attempt<4;attempt++){
        ret=m->mpi->decode_put_packet(m->ctx,packet);
        if(ret==MPP_OK)break;
        MppFrame pending=NULL;
        if(m->mpi->decode_get_frame(m->ctx,&pending)==MPP_OK&&pending){
            if(mpp_frame_get_info_change(pending))mpp_prepare_info_change(m,pending);
            else mpp_publish_frame(d,pending,sws,out_frame);
            mpp_frame_deinit(&pending);
        }
        sleep_one_ms();
    }
    if(ret!=MPP_OK){mpp_packet_deinit(&packet);return -1;}
    int produced=0;
    /* MPP is asynchronous on RK3326. Drain only immediately available frames:
       the old 30 x 1ms loop could block the decoder worker for a frame interval
       on every AU and accumulate video latency. */
    for(int i=0;i<8;i++){
        MppFrame frame=NULL;ret=m->mpi->decode_get_frame(m->ctx,&frame);
        if(ret==MPP_ERR_TIMEOUT)break;
        if(ret!=MPP_OK||!frame)break;
        if(mpp_frame_get_info_change(frame)){
            if(mpp_prepare_info_change(m,frame)!=0){mpp_frame_deinit(&frame);mpp_packet_deinit(&packet);return -1;}
        }else{
            if(mpp_publish_frame(d,frame,sws,out_frame)==0)produced++;
            else {pthread_mutex_lock(&d->lock);d->status.frames_dropped++;pthread_mutex_unlock(&d->lock);}
        }
        mpp_frame_deinit(&frame);
    }
    mpp_packet_deinit(&packet);
    return produced;
}
static int publish_frame(orbita_h264_decoder *d, AVFrame *decoded,
                         struct SwsContext **sws, AVFrame **out_frame) {
    AVFrame *source=decoded,*transfer=NULL;
    if(decoded->format==AV_PIX_FMT_DRM_PRIME){
        transfer=av_frame_alloc();
        if(!transfer)return -1;
        if(av_hwframe_transfer_data(transfer,decoded,0)<0){av_frame_free(&transfer);return -1;}
        source=transfer;
    }
    struct SwsContext *sc=sws_getCachedContext(*sws,source->width,source->height,
        (enum AVPixelFormat)source->format,ORBITA_VIDEO_WIDTH,ORBITA_VIDEO_HEIGHT,
        AV_PIX_FMT_YUV420P,SWS_FAST_BILINEAR,NULL,NULL,NULL);
    if(!sc){av_frame_free(&transfer);return -1;}
    *sws=sc;
    AVFrame *out=*out_frame;
    if(!out) {
        out=av_frame_alloc();
        if(!out){av_frame_free(&transfer);return -1;}
        out->format=AV_PIX_FMT_YUV420P;
        out->width=ORBITA_VIDEO_WIDTH;
        out->height=ORBITA_VIDEO_HEIGHT;
        if(av_frame_get_buffer(out,32)<0) {
            av_frame_free(&out);
            av_frame_free(&transfer);
            return -1;
        }
        *out_frame=out;
    }
    if(av_frame_make_writable(out)<0){av_frame_free(&transfer);return -1;}
    sws_scale(sc,(const uint8_t * const*)source->data,source->linesize,0,source->height,out->data,out->linesize);
    pthread_mutex_lock(&d->lock);
    for(int row=0;row<ORBITA_VIDEO_HEIGHT;row++)
        memcpy(d->latest+(size_t)row*ORBITA_VIDEO_WIDTH,out->data[0]+(size_t)row*out->linesize[0],ORBITA_VIDEO_WIDTH);
    for(int row=0;row<ORBITA_VIDEO_HEIGHT/2;row++){
        memcpy(d->latest+ORBITA_VIDEO_Y_SIZE+(size_t)row*(ORBITA_VIDEO_WIDTH/2),
               out->data[1]+(size_t)row*out->linesize[1],ORBITA_VIDEO_WIDTH/2);
        memcpy(d->latest+ORBITA_VIDEO_Y_SIZE+ORBITA_VIDEO_C_SIZE+(size_t)row*(ORBITA_VIDEO_WIDTH/2),
               out->data[2]+(size_t)row*out->linesize[2],ORBITA_VIDEO_WIDTH/2);
    }
    d->sequence++;d->status.frames_out++;
    pthread_mutex_unlock(&d->lock);
    av_frame_free(&transfer);return 0;
}
static uint64_t monotonic_us(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static int decode_software_access_unit(orbita_h264_decoder *d,
                                       AVCodecContext *ctx,
                                       AVPacket *pkt, AVFrame *frame,
                                       const uint8_t *data, size_t size,
                                       struct SwsContext **sws,
                                       AVFrame **out_frame) {
    if (!ctx || !pkt || !frame || !data || size == 0 || size > INT_MAX)
        return -1;
    av_packet_unref(pkt);
    if (av_new_packet(pkt, (int)size) < 0) return -1;
    memcpy(pkt->data, data, size);
    int rc = avcodec_send_packet(ctx, pkt);
    if (rc == AVERROR(EAGAIN)) {
        while (avcodec_receive_frame(ctx, frame) >= 0) {
            if (publish_frame(d, frame, sws, out_frame) != 0) {
                pthread_mutex_lock(&d->lock);
                d->status.frames_dropped++;
                pthread_mutex_unlock(&d->lock);
            }
            av_frame_unref(frame);
        }
        rc = avcodec_send_packet(ctx, pkt);
    }
    if (rc < 0) {
        pthread_mutex_lock(&d->lock);
        d->status.frames_dropped++;
        pthread_mutex_unlock(&d->lock);
        avcodec_flush_buffers(ctx);
        return -1;
    }
    int produced = 0;
    while (avcodec_receive_frame(ctx, frame) >= 0) {
        if (publish_frame(d, frame, sws, out_frame) == 0) produced++;
        else {
            pthread_mutex_lock(&d->lock);
            d->status.frames_dropped++;
            pthread_mutex_unlock(&d->lock);
        }
        av_frame_unref(frame);
    }
    return produced;
}

static void *decoder_thread(void *arg) {
    orbita_h264_decoder *d=arg;
    AVBufferRef *device=NULL;
    AVCodecContext *ctx=open_v4l2_codec(d,&device);
    mpp_h264_decoder mpp={0};
    int backend=1; /* 1=V4L2 Request, 2=Rockchip MPP, 3=software, 4=unavailable */
    int mpp_no_output_aus=0;
    int v4l2_no_output_aus=0;
    if(!ctx){
        if(open_mpp_decoder(&mpp)==0){
            backend=2;
            d->status.hardware=0; /* MPP init is not proof of a decoded frame. */
            snprintf(d->status.detail,sizeof(d->status.detail),
                     "Rockchip MPP inicializado; aguardando primeiro quadro H.264");
        }else{
            backend=3;ctx=open_software_codec(d);
        }
    }
    pthread_mutex_lock(&d->lock);
    d->init_result=(ctx||backend==2)?0:-1;d->initialized=1;
    if(d->init_result!=0)snprintf(d->status.detail,sizeof(d->status.detail),"Falha ao abrir decoder H.264");
    pthread_cond_broadcast(&d->wake);
    pthread_mutex_unlock(&d->lock);
    if(!ctx&&backend!=2){av_buffer_unref(&device);return NULL;}
    AVPacket *pkt=ctx?av_packet_alloc():NULL;
    AVFrame *frame=ctx?av_frame_alloc():NULL;
    struct SwsContext *sws=NULL;
    AVFrame *out_frame=NULL;
    while(backend==2||(pkt&&frame)){
        pthread_mutex_lock(&d->lock);
        while(!d->stopping&&!d->head)pthread_cond_wait(&d->wake,&d->lock);
        if(d->stopping){pthread_mutex_unlock(&d->lock);break;}
        au_node *n=d->head;d->head=n->next;if(!d->head)d->tail=NULL;d->queued--;
        if(d->queue_bytes>=n->size)d->queue_bytes-=n->size;else d->queue_bytes=0;
        d->status.queue_depth=(uint32_t)d->queued;
        d->status.queue_bytes=(uint64_t)d->queue_bytes;
        pthread_mutex_unlock(&d->lock);

        uint64_t decode_started=monotonic_us();
        if(backend==2){
            int produced=mpp_decode_access_unit(d,&mpp,n->data,n->size,&sws,&out_frame);
            if(produced>0){
                mpp_no_output_aus=0;
                pthread_mutex_lock(&d->lock);
                d->status.hardware=1; /* Only now has MPP produced a real frame. */
                snprintf(d->status.detail,sizeof(d->status.detail),
                         "Rockchip MPP H.264 validado: primeiro quadro decodificado");
                pthread_mutex_unlock(&d->lock);
            }else if(produced==0){
                mpp_no_output_aus++;
            }

            /* An initialized but non-producing MPP backend used to remain
               selected forever. Fall back after a hard error or 45 AUs with
               no frame; ask xCloud for an IDR so software restarts cleanly. */
            if(produced<0 || mpp_no_output_aus>=45){
                AVCodecContext *fallback=open_software_codec(d);
                AVPacket *fallback_pkt=fallback?av_packet_alloc():NULL;
                AVFrame *fallback_frame=fallback?av_frame_alloc():NULL;
                if(fallback && fallback_pkt && fallback_frame){
                    ctx=fallback;pkt=fallback_pkt;frame=fallback_frame;backend=3;
                    close_mpp_decoder(&mpp);
                    pthread_mutex_lock(&d->lock);
                    d->status.hardware=0;
                    snprintf(d->status.detail,sizeof(d->status.detail),
                             "MPP sem decodificacao sustentada; fallback FFmpeg ARM64 (2 threads)");
                    d->status.request_keyframe=1;
                    if(!n->idr){d->waiting_idr=1;free_queue(d);}
                    pthread_mutex_unlock(&d->lock);
                    if(n->idr)
                        (void)decode_software_access_unit(d,ctx,pkt,frame,n->data,n->size,&sws,&out_frame);
                }else{
                    if(fallback)avcodec_free_context(&fallback);
                    av_packet_free(&fallback_pkt);av_frame_free(&fallback_frame);
                    pthread_mutex_lock(&d->lock);
                    d->status.frames_dropped++;
                    d->status.request_keyframe=1;
                    d->status.hardware=0;
                    snprintf(d->status.detail,sizeof(d->status.detail),
                             "MPP nao produziu video e fallback FFmpeg indisponivel");
                    pthread_mutex_unlock(&d->lock);
                    backend=4;
                }
            }
        }else if(backend==1||backend==3){
            int sw_frames=decode_software_access_unit(d,ctx,pkt,frame,n->data,n->size,&sws,&out_frame);
            if(backend==1 && sw_frames>0){
                v4l2_no_output_aus=0;
                pthread_mutex_lock(&d->lock);
                d->status.hardware=1;
                snprintf(d->status.detail,sizeof(d->status.detail),
                         "V4L2 Request API H.264 validado: quadro decodificado");
                pthread_mutex_unlock(&d->lock);
            }else if(backend==1 && sw_frames==0){
                v4l2_no_output_aus++;
            }
            if(sw_frames<0){
                pthread_mutex_lock(&d->lock);
                d->status.frames_dropped++;d->waiting_idr=1;
                d->status.request_keyframe=1;
                pthread_mutex_unlock(&d->lock);
            }

            /* V4L2 device creation can succeed without producing frames on
               some ArkOS kernels. Do not leave the stream frozen forever:
               after 45 AUs without output (or a decode error), try RK MPP,
               then software FFmpeg as the final fallback. */
            if(backend==1 && (sw_frames<0 || v4l2_no_output_aus>=45)){
                avcodec_free_context(&ctx);
                av_packet_free(&pkt);
                av_frame_free(&frame);
                av_buffer_unref(&device);
                int mpp_ok=open_mpp_decoder(&mpp)==0;
                pthread_mutex_lock(&d->lock);
                d->status.hardware=0;
                d->status.request_keyframe=1;
                pthread_mutex_unlock(&d->lock);
                if(mpp_ok){
                    backend=2;
                    mpp_no_output_aus=0;
                    pthread_mutex_lock(&d->lock);
                    snprintf(d->status.detail,sizeof(d->status.detail),
                             "V4L2 sem quadros; alternando para Rockchip MPP H.264");
                    if(!n->idr){d->waiting_idr=1;free_queue(d);}
                    pthread_mutex_unlock(&d->lock);
                    if(n->idr){
                        int mpp_frames=mpp_decode_access_unit(d,&mpp,n->data,n->size,&sws,&out_frame);
                        if(mpp_frames>0){
                            pthread_mutex_lock(&d->lock);
                            d->status.hardware=1;
                            snprintf(d->status.detail,sizeof(d->status.detail),
                                     "Rockchip MPP H.264 validado apos fallback V4L2");
                            pthread_mutex_unlock(&d->lock);
                        }else if(mpp_frames==0)mpp_no_output_aus=1;
                    }
                }else{
                    ctx=open_software_codec(d);
                    pkt=ctx?av_packet_alloc():NULL;
                    frame=ctx?av_frame_alloc():NULL;
                    if(ctx && pkt && frame){
                        backend=3;
                        pthread_mutex_lock(&d->lock);
                        snprintf(d->status.detail,sizeof(d->status.detail),
                                 "V4L2/MPP sem saida; fallback FFmpeg ARM64 (2 threads)");
                        if(!n->idr){d->waiting_idr=1;free_queue(d);}
                        pthread_mutex_unlock(&d->lock);
                        if(n->idr)
                            (void)decode_software_access_unit(d,ctx,pkt,frame,n->data,n->size,&sws,&out_frame);
                    }else{
                        if(ctx)avcodec_free_context(&ctx);
                        av_packet_free(&pkt);av_frame_free(&frame);
                        pthread_mutex_lock(&d->lock);
                        d->status.frames_dropped++;
                        snprintf(d->status.detail,sizeof(d->status.detail),
                                 "V4L2/MPP sem saida e fallback FFmpeg indisponivel");
                        pthread_mutex_unlock(&d->lock);
                        backend=4;
                    }
                }
            }
        }
        uint64_t decode_ended=monotonic_us();
        pthread_mutex_lock(&d->lock);
        if(decode_ended>=decode_started){
            d->status.decode_last_us=decode_ended-decode_started;
            if(d->status.decode_last_us>d->status.decode_max_us)
                d->status.decode_max_us=d->status.decode_last_us;
        }
        pthread_mutex_unlock(&d->lock);
        free(n->data);free(n);
        if(backend==4)break;
    }
    sws_freeContext(sws);av_frame_free(&out_frame);av_frame_free(&frame);av_packet_free(&pkt);
    avcodec_free_context(&ctx);av_buffer_unref(&device);
    if(backend==2||backend==4)close_mpp_decoder(&mpp);
    return NULL;
}
orbita_h264_decoder *orbita_h264_decoder_create(void) {
    orbita_h264_decoder *d=calloc(1,sizeof(*d));if(!d)return NULL;
    pthread_mutex_init(&d->lock,NULL);pthread_cond_init(&d->wake,NULL);
    d->latest=malloc(ORBITA_VIDEO_Y_SIZE+2*ORBITA_VIDEO_C_SIZE);
    if(!d->latest){pthread_cond_destroy(&d->wake);pthread_mutex_destroy(&d->lock);free(d);return NULL;}
    memset(d->latest,0,ORBITA_VIDEO_Y_SIZE+2*ORBITA_VIDEO_C_SIZE);
    d->waiting_idr=1;
    if(pthread_create(&d->thread,NULL,decoder_thread,d)!=0){
        free(d->latest);pthread_cond_destroy(&d->wake);pthread_mutex_destroy(&d->lock);free(d);return NULL;
    }
    d->thread_started=1;
    pthread_mutex_lock(&d->lock);
    while(!d->initialized)pthread_cond_wait(&d->wake,&d->lock);
    int ok=d->init_result==0;
    d->status.ready=ok;
    pthread_mutex_unlock(&d->lock);
    if(!ok){orbita_h264_decoder_destroy(d);return NULL;}
    return d;
}
int orbita_h264_decoder_push(orbita_h264_decoder *d,const uint8_t *data,size_t size,int idr) {
    if(!d||!data||!size||size>AU_MAX_BYTES)return -1;
    au_node *n=calloc(1,sizeof(*n));if(!n)return -1;
    n->data=malloc(size);if(!n->data){free(n);return -1;}
    memcpy(n->data,data,size);n->size=size;n->idr=idr;
    pthread_mutex_lock(&d->lock);
    d->status.frames_in++;
    if(d->waiting_idr&&!idr){d->status.frames_dropped++;pthread_mutex_unlock(&d->lock);free(n->data);free(n);return 0;}
    if(idr)d->waiting_idr=0;
    if(d->queued>=AU_QUEUE_MAX || d->queue_bytes+size>AU_QUEUE_MAX_BYTES){
        free_queue(d);d->waiting_idr=1;d->status.frames_dropped++;
        d->status.queue_overflows++;
        if(!idr){pthread_mutex_unlock(&d->lock);free(n->data);free(n);return 0;}
        d->waiting_idr=0;
    }
    if(d->tail)d->tail->next=n;else d->head=n;
    d->tail=n;d->queued++;d->queue_bytes+=size;
    d->status.queue_depth=(uint32_t)d->queued;
    d->status.queue_bytes=(uint64_t)d->queue_bytes;
    if((uint32_t)d->queued>d->status.queue_high_water)
        d->status.queue_high_water=(uint32_t)d->queued;
    pthread_cond_signal(&d->wake);
    pthread_mutex_unlock(&d->lock);return 0;
}
int orbita_h264_decoder_copy_latest(orbita_h264_decoder *d,uint8_t *y,size_t yc,
                                    uint8_t *u,size_t uc,uint8_t *v,size_t vc,uint64_t *seq) {
    if(!d||!y||!u||!v||yc<ORBITA_VIDEO_Y_SIZE||uc<ORBITA_VIDEO_C_SIZE||vc<ORBITA_VIDEO_C_SIZE)return -1;
    pthread_mutex_lock(&d->lock);
    if(d->sequence==0||(seq&&*seq==d->sequence)){pthread_mutex_unlock(&d->lock);return 0;}
    memcpy(y,d->latest,ORBITA_VIDEO_Y_SIZE);
    memcpy(u,d->latest+ORBITA_VIDEO_Y_SIZE,ORBITA_VIDEO_C_SIZE);
    memcpy(v,d->latest+ORBITA_VIDEO_Y_SIZE+ORBITA_VIDEO_C_SIZE,ORBITA_VIDEO_C_SIZE);
    if(seq)*seq=d->sequence;
    pthread_mutex_unlock(&d->lock);return 1;
}
void orbita_h264_decoder_get_status(orbita_h264_decoder *d,orbita_h264_status *out) {
    if(!d||!out)return;
    pthread_mutex_lock(&d->lock);
    *out=d->status;
    pthread_mutex_unlock(&d->lock);
}
int orbita_h264_decoder_take_keyframe_request(orbita_h264_decoder *d) {
    if (!d) return 0;
    pthread_mutex_lock(&d->lock);
    int requested = d->status.request_keyframe;
    d->status.request_keyframe = 0;
    pthread_mutex_unlock(&d->lock);
    return requested;
}
void orbita_h264_decoder_destroy(orbita_h264_decoder *d) {
    if(!d)return;
    pthread_mutex_lock(&d->lock);d->stopping=1;pthread_cond_broadcast(&d->wake);pthread_mutex_unlock(&d->lock);
    if(d->thread_started)pthread_join(d->thread,NULL);
    free_queue(d);free(d->latest);
    pthread_cond_destroy(&d->wake);pthread_mutex_destroy(&d->lock);free(d);
}
