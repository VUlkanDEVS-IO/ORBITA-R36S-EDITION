#define _POSIX_C_SOURCE 200809L
#include "yuv420_fast.h"
#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define Y_STRIDE 656
#define UV_STRIDE 656
#define C_STRIDE 328
#define DEFAULT_FRAMES 600

static uint64_t now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
static int cmp_u64(const void *a, const void *b) {
    uint64_t x=*(const uint64_t*)a, y=*(const uint64_t*)b;
    return (x>y)-(x<y);
}
static void fill(uint8_t *p,size_t n,uint32_t seed) {
    uint32_t x=seed;
    for(size_t i=0;i<n;i++){x^=x<<13;x^=x>>17;x^=x<<5;p[i]=(uint8_t)x;}
}
int main(int argc,char **argv) {
    int frames=DEFAULT_FRAMES;
    orbita_yuv420_layout layout=ORBITA_YUV420_NV12;
    if(argc>1){char *end=NULL;long n=strtol(argv[1],&end,10);if(!end||*end||n<30||n>100000){fprintf(stderr,"Uso: %s [frames: 30..100000] [nv12|nv21|planar]\n",argv[0]);return 2;}frames=(int)n;}
    if(argc>2){
        if(!strcmp(argv[2],"nv12"))layout=ORBITA_YUV420_NV12;
        else if(!strcmp(argv[2],"nv21"))layout=ORBITA_YUV420_NV21;
        else if(!strcmp(argv[2],"planar"))layout=ORBITA_YUV420_PLANAR;
        else {fprintf(stderr,"Layout inválido: use nv12, nv21 ou planar\n");return 2;}
    }
    const size_t ybytes=(size_t)Y_STRIDE*ORBITA_YUV420_FAST_HEIGHT;
    const size_t uvbytes=(size_t)UV_STRIDE*(ORBITA_YUV420_FAST_HEIGHT/2);
    const size_t cbytes=(size_t)C_STRIDE*(ORBITA_YUV420_FAST_HEIGHT/2);
    const size_t outbytes=(size_t)ORBITA_YUV420_FAST_Y_SIZE+2u*ORBITA_YUV420_FAST_C_SIZE;
    uint8_t *y=malloc(ybytes),*uv=malloc(uvbytes),*v=malloc(cbytes),*out=malloc(outbytes);
    uint64_t *samples=calloc((size_t)frames,sizeof(*samples));
    if(!y||!uv||!v||!out||!samples){fprintf(stderr,"Sem memória para benchmark\n");free(y);free(uv);free(v);free(out);free(samples);return 3;}
    fill(y,ybytes,0x12345678u);fill(uv,uvbytes,0x87654321u);fill(v,cbytes,0x13579bdfu);
    const char *name=layout==ORBITA_YUV420_NV12?"NV12":layout==ORBITA_YUV420_NV21?"NV21":"YUV420P";
    uint64_t total_start=now_ns();
    for(int i=0;i<frames;i++){
        uint64_t start=now_ns();
        int rc=orbita_yuv420_copy_640x360(out,outbytes,y,Y_STRIDE,uv,
            layout==ORBITA_YUV420_PLANAR?C_STRIDE:UV_STRIDE,
            layout==ORBITA_YUV420_PLANAR?v:NULL,
            layout==ORBITA_YUV420_PLANAR?C_STRIDE:0,layout);
        uint64_t end=now_ns();
        if(rc!=0){fprintf(stderr,"Conversão falhou: %d\n",rc);free(y);free(uv);free(v);free(out);free(samples);return 4;}
        samples[i]=end-start;
    }
    uint64_t total_ns=now_ns()-total_start;
    qsort(samples,(size_t)frames,sizeof(*samples),cmp_u64);
    uint64_t p50=samples[(size_t)(frames-1)*50/100];
    uint64_t p95=samples[(size_t)(frames-1)*95/100];
    uint64_t p99=samples[(size_t)(frames-1)*99/100];
    double fps=(double)frames*1e9/(double)total_ns;
    double mbps=((double)outbytes*(double)frames*1e9/(double)total_ns)/(1024.0*1024.0);
    printf("ORBITA R36S video-copy benchmark\n");
    printf("mode=%s resolution=640x360 frames=%d stride_y=%d stride_uv=%d\n",name,frames,Y_STRIDE,UV_STRIDE);
    printf("throughput=%.2f frames/s output_bandwidth=%.2f MiB/s\n",fps,mbps);
    printf("copy_latency_us p50=%.2f p95=%.2f p99=%.2f\n",
        (double)p50/1000.0,(double)p95/1000.0,(double)p99/1000.0);
    printf("target_30fps_frame_budget=33333us p95_headroom=%.2f%%\n",
        p95<33333ull?100.0*(1.0-(double)p95/33333.0):0.0);
    /* Touch output after the loop so the compiler cannot discard the writes. */
    printf("checksum=%02x%02x%02x\n",out[0],out[outbytes/2],out[outbytes-1]);
    free(y);free(uv);free(v);free(out);free(samples);
    return 0;
}
