#define _POSIX_C_SOURCE 200809L
#include "v4l2_h264.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#ifndef V4L2_PIX_FMT_H264_SLICE
#define V4L2_PIX_FMT_H264_SLICE v4l2_fourcc('S', '2', '6', '4')
#endif

static int xioctl(int fd, unsigned long request, void *arg) {
    int r;
    do { r = ioctl(fd, request, arg); } while (r < 0 && errno == EINTR);
    return r;
}
static int has_format(int fd, enum v4l2_buf_type type, uint32_t pixfmt) {
    struct v4l2_fmtdesc d;
    memset(&d, 0, sizeof(d));
    d.type = type;
    for (d.index = 0; xioctl(fd, VIDIOC_ENUM_FMT, &d) == 0; ++d.index)
        if (d.pixelformat == pixfmt) return 1;
    return 0;
}
static int is_decoder(const struct v4l2_capability *c) {
    unsigned caps = c->device_caps ? c->device_caps : c->capabilities;
    return (caps & V4L2_CAP_STREAMING) &&
           ((caps & V4L2_CAP_VIDEO_M2M) ||
            (caps & V4L2_CAP_VIDEO_M2M_MPLANE) ||
            (caps & V4L2_CAP_VIDEO_OUTPUT) ||
            (caps & V4L2_CAP_VIDEO_OUTPUT_MPLANE));
}
int orbita_v4l2_h264_probe(orbita_v4l2_h264_info *out) {
    if (!out) return -EINVAL;
    memset(out, 0, sizeof(*out));
    for (int i = 0; i < 16; ++i) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/video%d", i);
        int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        struct v4l2_capability cap;
        memset(&cap, 0, sizeof(cap));
        if (xioctl(fd, VIDIOC_QUERYCAP, &cap) < 0 || !is_decoder(&cap)) {
            close(fd); continue;
        }
        unsigned out_h264 = has_format(fd, V4L2_BUF_TYPE_VIDEO_OUTPUT, V4L2_PIX_FMT_H264) ||
                            has_format(fd, V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_PIX_FMT_H264);
        unsigned out_slice = has_format(fd, V4L2_BUF_TYPE_VIDEO_OUTPUT, V4L2_PIX_FMT_H264_SLICE) ||
                             has_format(fd, V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_PIX_FMT_H264_SLICE);
        unsigned cap_nv12 = has_format(fd, V4L2_BUF_TYPE_VIDEO_CAPTURE, V4L2_PIX_FMT_NV12) ||
                            has_format(fd, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, V4L2_PIX_FMT_NV12);
#ifdef V4L2_PIX_FMT_NV12M
        cap_nv12 |= has_format(fd, V4L2_BUF_TYPE_VIDEO_CAPTURE, V4L2_PIX_FMT_NV12M) ||
                    has_format(fd, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, V4L2_PIX_FMT_NV12M);
#endif
        if (!out_h264 && !out_slice) { close(fd); continue; }

        snprintf(out->device, sizeof(out->device), "%s", path);
        out->capabilities = cap.device_caps ? cap.device_caps : cap.capabilities;
        out->output_formats = (out_h264 ? 1u : 0u) | (out_slice ? 2u : 0u);
        out->capture_formats = cap_nv12 ? 1u : 0u;

        if (out_h264 && cap_nv12) {
            struct v4l2_format fmt;
            memset(&fmt, 0, sizeof(fmt));
            fmt.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
            fmt.fmt.pix.width = 1280;
            fmt.fmt.pix.height = 720;
            fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_H264;
            fmt.fmt.pix.field = V4L2_FIELD_NONE;
            int tried = xioctl(fd, VIDIOC_TRY_FMT, &fmt) == 0 &&
                        fmt.fmt.pix.pixelformat == V4L2_PIX_FMT_H264;
            if (!tried) {
                memset(&fmt, 0, sizeof(fmt));
                fmt.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
                fmt.fmt.pix_mp.width = 1280;
                fmt.fmt.pix_mp.height = 720;
                fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_H264;
                fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
                tried = xioctl(fd, VIDIOC_TRY_FMT, &fmt) == 0 &&
                        fmt.fmt.pix_mp.pixelformat == V4L2_PIX_FMT_H264;
                if (tried) {
                    out->width_max = fmt.fmt.pix_mp.width;
                    out->height_max = fmt.fmt.pix_mp.height;
                }
            } else {
                out->width_max = fmt.fmt.pix.width;
                out->height_max = fmt.fmt.pix.height;
            }
            if (tried) {
                out->mode = ORBITA_V4L2_H264_STATEFUL;
                snprintf(out->detail, sizeof(out->detail),
                         "stateful H.264 + NV12 advertised; 720p TRY_FMT accepted");
            }
        }
        if (out->mode == ORBITA_V4L2_NONE && out_slice) {
            out->mode = ORBITA_V4L2_H264_STATELESS_SLICE;
            snprintf(out->detail, sizeof(out->detail),
                     "H.264 stateless slices detected; request controls/reference-frame API required");
        }
        if (out->mode == ORBITA_V4L2_NONE) {
            snprintf(out->detail, sizeof(out->detail),
                     "H.264 found but compatible NV12 capture format unavailable");
        }
        close(fd);
        return out->mode == ORBITA_V4L2_NONE ? -ENOTSUP : 0;
    }
    snprintf(out->detail, sizeof(out->detail), "no V4L2 H.264 decoder node found");
    return -ENODEV;
}
