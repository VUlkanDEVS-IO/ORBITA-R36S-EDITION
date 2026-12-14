#define _POSIX_C_SOURCE 200809L
#include "h264_decoder.h"
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
#include <errno.h>
#include <pthread.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AU_QUEUE_MAX 2
#define AU_MAX_BYTES (1024u * 1024u)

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
    d->head=d->tail=NULL;d->queued=0;
}
static AVCodecContext *open_codec(orbita_h264_decoder *d, AVBufferRef **device) {
    const AVCodec *codec=avcodec_find_decoder(AV_CODEC_ID_H264);
    if(!codec){snprintf(d->status.detail,sizeof(d->status.detail),"FFmpeg H.264 decoder unavailable");return NULL;}
    for(int i=0;i<8;i++){
        char path[32];snprintf(path,sizeof(path),"/dev/media%d",i);
        AVBufferRef *hw=NULL;
        int rc=av_hwdevice_ctx_create(&hw,AV_HWDEVICE_TYPE_V4L2REQUEST,path,NULL,0);
        if(rc<0)continue;
        AVCodecContext *ctx=avcodec_alloc_context3(codec);
        if(!ctx){av_buffer_unref(&hw);return NULL;}
        ctx->flags|=AV_CODEC_FLAG_LOW_DELAY;
        ctx->flags2|=AV_CODEC_FLAG2_FAST;
        ctx->thread_count=1;
        ctx->thread_type=FF_THREAD_SLICE;
        ctx->get_format=choose_hw_format;
        ctx->hw_device_ctx=av_buffer_ref(hw);
        rc=avcodec_open2(ctx,codec,NULL);
        if(rc>=0){
            *device=hw;d->status.hardware=1;
            snprintf(d->status.detail,sizeof(d->status.detail),"V4L2 Request API H.264 (%s)",path);
            return ctx;
        }
        avcodec_free_context(&ctx);av_buffer_unref(&hw);
    }
    AVCodecContext *ctx=avcodec_alloc_context3(codec);
    if(!ctx)return NULL;
    ctx->flags|=AV_CODEC_FLAG_LOW_DELAY;
    ctx->flags2|=AV_CODEC_FLAG2_FAST;
    ctx->thread_count=2;
    ctx->thread_type=FF_THREAD_SLICE;
    if(avcodec_open2(ctx,codec,NULL)<0){avcodec_free_context(&ctx);return NULL;}
    d->status.hardware=0;
    snprintf(d->status.detail,sizeof(d->status.detail),"V4L2 Request API indisponivel; FFmpeg software fallback");
    return ctx;
}
static int publish_frame(orbita_h264_decoder *d, AVFrame *decoded,
                         struct SwsContext **sws) {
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
    AVFrame *out=av_frame_alloc();
    if(!out){av_frame_free(&transfer);return -1;}
    out->format=AV_PIX_FMT_YUV420P;out->width=ORBITA_VIDEO_WIDTH;out->height=ORBITA_VIDEO_HEIGHT;
    if(av_frame_get_buffer(out,32)<0){av_frame_free(&out);av_frame_free(&transfer);return -1;}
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
    av_frame_free(&out);av_frame_free(&transfer);return 0;
}
static void *decoder_thread(void *arg) {
    orbita_h264_decoder *d=arg;
    AVBufferRef *device=NULL;
    AVCodecContext *ctx=open_codec(d,&device);
    pthread_mutex_lock(&d->lock);
    d->init_result=ctx?0:-1;d->initialized=1;
    if(!ctx)snprintf(d->status.detail,sizeof(d->status.detail),"Falha ao abrir decoder H.264");
    pthread_cond_broadcast(&d->wake);
    pthread_mutex_unlock(&d->lock);
    if(!ctx){av_buffer_unref(&device);return NULL;}
    AVPacket *pkt=av_packet_alloc();AVFrame *frame=av_frame_alloc();
    struct SwsContext *sws=NULL;
    while(pkt&&frame){
        pthread_mutex_lock(&d->lock);
        while(!d->stopping&&!d->head)pthread_cond_wait(&d->wake,&d->lock);
        if(d->stopping){pthread_mutex_unlock(&d->lock);break;}
        au_node *n=d->head;d->head=n->next;if(!d->head)d->tail=NULL;d->queued--;
        pthread_mutex_unlock(&d->lock);
        av_packet_unref(pkt);
        if(n->size<=INT_MAX && av_new_packet(pkt,(int)n->size)==0){
            memcpy(pkt->data,n->data,n->size);
            int rc=avcodec_send_packet(ctx,pkt);
            if(rc==AVERROR(EAGAIN)){
                while(avcodec_receive_frame(ctx,frame)>=0){
                    if(publish_frame(d,frame,&sws)!=0){
                        pthread_mutex_lock(&d->lock);d->status.frames_dropped++;pthread_mutex_unlock(&d->lock);
                    }
                    av_frame_unref(frame);
                }
                rc=avcodec_send_packet(ctx,pkt);
            }
            if(rc>=0){
                while(avcodec_receive_frame(ctx,frame)>=0){
                    if(publish_frame(d,frame,&sws)!=0){
                        pthread_mutex_lock(&d->lock);d->status.frames_dropped++;pthread_mutex_unlock(&d->lock);
                    }
                    av_frame_unref(frame);
                }
            }else{
                pthread_mutex_lock(&d->lock);d->status.frames_dropped++;pthread_mutex_unlock(&d->lock);
            }
        }
        free(n->data);free(n);
    }
    sws_freeContext(sws);av_frame_free(&frame);av_packet_free(&pkt);
    avcodec_free_context(&ctx);av_buffer_unref(&device);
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
    if(d->queued>=AU_QUEUE_MAX){
        free_queue(d);d->waiting_idr=1;d->status.frames_dropped++;
        if(!idr){pthread_mutex_unlock(&d->lock);free(n->data);free(n);return 0;}
        d->waiting_idr=0;
    }
    if(d->tail)d->tail->next=n;else d->head=n;
    d->tail=n;d->queued++;pthread_cond_signal(&d->wake);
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
    if(!d||!out)return;pthread_mutex_lock(&d->lock);*out=d->status;pthread_mutex_unlock(&d->lock);
}
void orbita_h264_decoder_destroy(orbita_h264_decoder *d) {
    if(!d)return;
    pthread_mutex_lock(&d->lock);d->stopping=1;pthread_cond_broadcast(&d->wake);pthread_mutex_unlock(&d->lock);
    if(d->thread_started)pthread_join(d->thread,NULL);
    free_queue(d);free(d->latest);
    pthread_cond_destroy(&d->wake);pthread_mutex_destroy(&d->lock);free(d);
}
