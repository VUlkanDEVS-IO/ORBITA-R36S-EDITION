#include "xc_perf.h"
#include <stdio.h>
#include <string.h>

xpf_t xpf = { .cpu_c10 = -1, .gpu_c10 = -1, .cpu_pct = -1, .gpu_pct = -1,
              .fps10 = -1, .audio_ms10 = 0, .pad_ms100 = 0, .net_pct = -1,
              .dec_ms10 = -1, .in_game = 0 };
int xpf_overlay = 0;
volatile int xpf_rtt_ms10 = -1;

void xpf_temps_poll(uint64_t now_us) { (void)now_us; }

void xpf_game_sample(double fps, double dec_ms, unsigned gpu_busy_us, uint64_t dt_us) {
    (void)gpu_busy_us;
    if (fps >= 0.0) xpf.fps10 = (int)(fps * 10.0 + 0.5);
    if (dec_ms >= 0.0) xpf.dec_ms10 = (int)(dec_ms * 10.0 + 0.5);
    if (dt_us) xpf.in_game = 1;
}

void xpf_game_end(void) { xpf.in_game = 0; }

void xpf_overlay_text(char *out, size_t cap) {
    if (!out || !cap) return;
    snprintf(out, cap, "FPS --  DEC --  CPU/GPU N/A");
}
