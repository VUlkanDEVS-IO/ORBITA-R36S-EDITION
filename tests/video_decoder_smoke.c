#include "h264_decoder.h"
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    orbita_h264_decoder *decoder=orbita_h264_decoder_create();
    if(!decoder){fprintf(stderr,"H264 decoder initialization failed\n");return 1;}
    orbita_h264_status status;
    orbita_h264_decoder_get_status(decoder,&status);
    if(!status.ready){fprintf(stderr,"H264 decoder did not become ready\n");orbita_h264_decoder_destroy(decoder);return 2;}
    printf("H264 decoder: hardware=%d detail=%s\n",status.hardware,status.detail);
    uint8_t *y=malloc(ORBITA_VIDEO_Y_SIZE),*u=malloc(ORBITA_VIDEO_C_SIZE),*v=malloc(ORBITA_VIDEO_C_SIZE);
    if(!y||!u||!v){free(y);free(u);free(v);orbita_h264_decoder_destroy(decoder);return 3;}
    uint64_t sequence=0;
    int rc=orbita_h264_decoder_copy_latest(decoder,y,ORBITA_VIDEO_Y_SIZE,
        u,ORBITA_VIDEO_C_SIZE,v,ORBITA_VIDEO_C_SIZE,&sequence);
    free(y);free(u);free(v);orbita_h264_decoder_destroy(decoder);
    return rc==0?0:4;
}
