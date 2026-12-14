#define _POSIX_C_SOURCE 200809L
#include "r36s_hw.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/utsname.h>

static int read_text(const char *path, char *out, size_t cap) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t n = fread(out, 1, cap - 1, f);
    fclose(f);
    out[n] = '\0';
    for (size_t i = 0; i < n; ++i) if (out[i] == '\0') out[i] = ' ';
    return n != 0;
}

static void read_meminfo(unsigned long *kb) {
    char line[128];
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "MemTotal: %lu kB", kb) == 1) break;
    }
    fclose(f);
}

void orbita_r36s_hw_probe(orbita_r36s_hw_info *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    struct utsname u;
    if (uname(&u) == 0) {
        snprintf(out->machine, sizeof(out->machine), "%s", u.machine);
        out->arm64 = strcmp(u.machine, "aarch64") == 0;
    }
    read_text("/proc/device-tree/compatible", out->compatible, sizeof(out->compatible));
    out->rk3326 = strstr(out->compatible, "rk3326") != NULL;
    out->mali_g31 = out->rk3326;
    out->drm_render_node = access("/dev/dri/renderD128", R_OK | W_OK) == 0 ||
                           access("/dev/dri/card0", R_OK | W_OK) == 0;
    out->panfrost_driver = access("/sys/bus/platform/drivers/panfrost", F_OK) == 0;
    for (int i = 0; i < 16; ++i) {
        char path[96], name[96];
        snprintf(path, sizeof(path), "/sys/class/video4linux/video%d/name", i);
        name[0] = '\0';
        if (!read_text(path, name, sizeof(name))) continue;
        if (strstr(name, "hantro") || strstr(name, "Hantro") ||
            strstr(name, "vpu") || strstr(name, "VPU") ||
            strstr(name, "decoder") || strstr(name, "Decoder")) {
            out->v4l2_decoder_candidate = 1;
            snprintf(out->video_device, sizeof(out->video_device), "/dev/video%d (%s)", i, name);
            break;
        }
    }
    read_meminfo(&out->mem_total_kb);
}
