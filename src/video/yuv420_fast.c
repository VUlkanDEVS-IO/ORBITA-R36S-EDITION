#include "yuv420_fast.h"
#include <string.h>
#if defined(__aarch64__) || defined(__ARM_NEON)
#include <arm_neon.h>
#endif

int orbita_yuv420_copy_640x360(uint8_t *dst, size_t dst_size,
                               const uint8_t *y, int y_stride,
                               const uint8_t *u_or_uv, int u_stride,
                               const uint8_t *v, int v_stride,
                               orbita_yuv420_layout layout) {
    const size_t required = (size_t)ORBITA_YUV420_FAST_Y_SIZE +
                            2u * (size_t)ORBITA_YUV420_FAST_C_SIZE;
    if (!dst || dst_size < required || !y || !u_or_uv ||
        y_stride < ORBITA_YUV420_FAST_WIDTH)
        return -1;
    if (layout == ORBITA_YUV420_PLANAR) {
        if (!v || u_stride < ORBITA_YUV420_FAST_WIDTH / 2 ||
            v_stride < ORBITA_YUV420_FAST_WIDTH / 2)
            return -1;
    } else if (layout == ORBITA_YUV420_NV12 || layout == ORBITA_YUV420_NV21) {
        if (u_stride < ORBITA_YUV420_FAST_WIDTH) return -1;
    } else {
        return 1; /* Unsupported layout: caller may use the generic scaler. */
    }

    uint8_t *dst_y = dst;
    uint8_t *dst_u = dst + ORBITA_YUV420_FAST_Y_SIZE;
    uint8_t *dst_v = dst_u + ORBITA_YUV420_FAST_C_SIZE;
    for (int row = 0; row < ORBITA_YUV420_FAST_HEIGHT; ++row)
        memcpy(dst_y + (size_t)row * ORBITA_YUV420_FAST_WIDTH,
               y + (size_t)row * (size_t)y_stride,
               ORBITA_YUV420_FAST_WIDTH);

    if (layout == ORBITA_YUV420_PLANAR) {
        for (int row = 0; row < ORBITA_YUV420_FAST_HEIGHT / 2; ++row) {
            memcpy(dst_u + (size_t)row * (ORBITA_YUV420_FAST_WIDTH / 2),
                   u_or_uv + (size_t)row * (size_t)u_stride,
                   ORBITA_YUV420_FAST_WIDTH / 2);
            memcpy(dst_v + (size_t)row * (ORBITA_YUV420_FAST_WIDTH / 2),
                   v + (size_t)row * (size_t)v_stride,
                   ORBITA_YUV420_FAST_WIDTH / 2);
        }
    } else {
        const int u_first = layout == ORBITA_YUV420_NV12 ? 0 : 1;
        const int v_first = 1 - u_first;
        for (int row = 0; row < ORBITA_YUV420_FAST_HEIGHT / 2; ++row) {
            const uint8_t *src = u_or_uv + (size_t)row * (size_t)u_stride;
            uint8_t *out_u = dst_u + (size_t)row * (ORBITA_YUV420_FAST_WIDTH / 2);
            uint8_t *out_v = dst_v + (size_t)row * (ORBITA_YUV420_FAST_WIDTH / 2);
            int col = 0;
#if defined(__aarch64__) || defined(__ARM_NEON)
            /* RK3326 is ARMv8: NEON de-interleaves 16 UV pairs per operation.
               This replaces 230,400 scalar byte gathers per frame while
               preserving the exact NV12/NV21 chroma values. */
            for (; col + 16 <= ORBITA_YUV420_FAST_WIDTH / 2; col += 16) {
                uint8x16x2_t uv = vld2q_u8(src + (size_t)col * 2u);
                if (u_first == 0) {
                    vst1q_u8(out_u + col, uv.val[0]);
                    vst1q_u8(out_v + col, uv.val[1]);
                } else {
                    vst1q_u8(out_u + col, uv.val[1]);
                    vst1q_u8(out_v + col, uv.val[0]);
                }
            }
#endif
            for (; col < ORBITA_YUV420_FAST_WIDTH / 2; ++col) {
                out_u[col] = src[(size_t)col * 2u + (size_t)u_first];
                out_v[col] = src[(size_t)col * 2u + (size_t)v_first];
            }
        }
    }
    return 0;
}
