#ifndef ORBITA_YUV420_FAST_H
#define ORBITA_YUV420_FAST_H
#include <stddef.h>
#include <stdint.h>

#define ORBITA_YUV420_FAST_WIDTH 640
#define ORBITA_YUV420_FAST_HEIGHT 360
#define ORBITA_YUV420_FAST_Y_SIZE (ORBITA_YUV420_FAST_WIDTH * ORBITA_YUV420_FAST_HEIGHT)
#define ORBITA_YUV420_FAST_C_SIZE ((ORBITA_YUV420_FAST_WIDTH / 2) * (ORBITA_YUV420_FAST_HEIGHT / 2))

typedef enum {
    ORBITA_YUV420_PLANAR = 0,
    ORBITA_YUV420_NV12 = 1,
    ORBITA_YUV420_NV21 = 2
} orbita_yuv420_layout;

/* Copies a native 640x360 YUV420 frame into contiguous Y/U/V planes.
   NV12 and NV21 chroma is only de-interleaved; pixel values are not rescaled. */
int orbita_yuv420_copy_640x360(uint8_t *dst, size_t dst_size,
                               const uint8_t *y, int y_stride,
                               const uint8_t *u_or_uv, int u_stride,
                               const uint8_t *v, int v_stride,
                               orbita_yuv420_layout layout);
#endif
