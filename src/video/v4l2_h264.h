#ifndef ORBITA_V4L2_H264_H
#define ORBITA_V4L2_H264_H
#include <stddef.h>
#include <stdint.h>

typedef enum {
    ORBITA_V4L2_NONE = 0,
    ORBITA_V4L2_H264_STATEFUL = 1,
    ORBITA_V4L2_H264_STATELESS_SLICE = 2
} orbita_v4l2_h264_mode;

typedef struct {
    char device[96];
    unsigned capabilities;
    unsigned width_min, width_max, height_min, height_max;
    unsigned output_formats;
    unsigned capture_formats;
    orbita_v4l2_h264_mode mode;
    char detail[192];
} orbita_v4l2_h264_info;

/* Enumerates decoder nodes and negotiates H.264 OUTPUT + NV12 CAPTURE formats.
 * Stateless Hantro is detected separately; it requires per-frame H.264
 * controls/request API and is never misreported as a ready stateful decoder.
 */
int orbita_v4l2_h264_probe(orbita_v4l2_h264_info *out);

#endif
