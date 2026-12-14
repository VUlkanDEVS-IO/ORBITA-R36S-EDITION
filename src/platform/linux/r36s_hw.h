#ifndef ORBITA_R36S_HW_H
#define ORBITA_R36S_HW_H

typedef struct {
    int arm64;
    int rk3326;
    int mali_g31;
    int drm_render_node;
    int panfrost_driver;
    int v4l2_decoder_candidate;
    unsigned long mem_total_kb;
    char machine[64];
    char compatible[256];
    char video_device[96];
} orbita_r36s_hw_info;

void orbita_r36s_hw_probe(orbita_r36s_hw_info *out);

#endif
