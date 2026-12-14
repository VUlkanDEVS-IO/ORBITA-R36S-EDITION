#include "yuv420_fast.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define Y_STRIDE 648
#define UV_STRIDE 648
#define C_STRIDE 328

static int check_layout(orbita_yuv420_layout layout) {
    uint8_t *y = calloc((size_t)Y_STRIDE, ORBITA_YUV420_FAST_HEIGHT);
    uint8_t *u = calloc((size_t)UV_STRIDE, ORBITA_YUV420_FAST_HEIGHT / 2);
    uint8_t *v = calloc((size_t)C_STRIDE, ORBITA_YUV420_FAST_HEIGHT / 2);
    const size_t out_size = (size_t)ORBITA_YUV420_FAST_Y_SIZE +
                            2u * (size_t)ORBITA_YUV420_FAST_C_SIZE;
    uint8_t *out = calloc(1, out_size);
    if (!y || !u || !v || !out) { free(y); free(u); free(v); free(out); return 1; }

    for (int row=0; row<ORBITA_YUV420_FAST_HEIGHT; ++row)
        for (int col=0; col<Y_STRIDE; ++col)
            y[(size_t)row*Y_STRIDE+col]=(uint8_t)((row+col)&255);
    if (layout == ORBITA_YUV420_PLANAR) {
        for (int row=0; row<ORBITA_YUV420_FAST_HEIGHT/2; ++row) {
            for (int col=0; col<C_STRIDE; ++col) {
                u[(size_t)row*UV_STRIDE+col]=(uint8_t)((col+3)&255);
                v[(size_t)row*C_STRIDE+col]=(uint8_t)((row+7)&255);
            }
        }
    } else {
        for (int row=0; row<ORBITA_YUV420_FAST_HEIGHT/2; ++row)
            for (int col=0; col<UV_STRIDE; col+=2) {
                u[(size_t)row*UV_STRIDE+col]=(uint8_t)((col+3)&255);     /* U */
                u[(size_t)row*UV_STRIDE+col+1]=(uint8_t)((row+7)&255); /* V */
            }
    }

    int rc=orbita_yuv420_copy_640x360(out,out_size,y,Y_STRIDE,u,
        layout==ORBITA_YUV420_PLANAR?C_STRIDE:UV_STRIDE,
        layout==ORBITA_YUV420_PLANAR?v:NULL,
        layout==ORBITA_YUV420_PLANAR?C_STRIDE:0,layout);
    int ok=rc==0;
    if(ok) {
        const uint8_t *out_y=out;
        const uint8_t *out_u=out+ORBITA_YUV420_FAST_Y_SIZE;
        const uint8_t *out_v=out_u+ORBITA_YUV420_FAST_C_SIZE;
        ok=out_y[17*640+29]==y[17*Y_STRIDE+29] &&
           out_y[359*640+639]==y[359*Y_STRIDE+639];
        for(int row=0;ok&&row<ORBITA_YUV420_FAST_HEIGHT/2;row++)
            for(int col=0;col<ORBITA_YUV420_FAST_WIDTH/2;col++) {
                uint8_t expected_u,expected_v;
                if(layout==ORBITA_YUV420_PLANAR) {
                    expected_u=u[(size_t)row*UV_STRIDE+col];
                    expected_v=v[(size_t)row*C_STRIDE+col];
                } else {
                    int u_first=layout==ORBITA_YUV420_NV12?0:1;
                    expected_u=u[(size_t)row*UV_STRIDE+col*2+u_first];
                    expected_v=u[(size_t)row*UV_STRIDE+col*2+(1-u_first)];
                }
                if(out_u[(size_t)row*320+col]!=expected_u ||
                   out_v[(size_t)row*320+col]!=expected_v) {ok=0;break;}
            }
    }
    free(y);free(u);free(v);free(out);
    return ok?0:2;
}

int main(void) {
    for(int layout=ORBITA_YUV420_PLANAR;layout<=ORBITA_YUV420_NV21;layout++)
        if(check_layout((orbita_yuv420_layout)layout)!=0) {
            fprintf(stderr,"YUV420 fast copy failed for layout %d\n",layout);
            return 1;
        }
    puts("YUV420 planar/NV12/NV21 copy: PASS");
    return 0;
}
