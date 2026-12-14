#include "orbita_webrtc.h"
#include <stdlib.h>
#include <string.h>

struct orbita_webrtc_runtime {
    xcw_t *peer;
    orbita_audio_output *audio;
    orbita_webrtc_callbacks callbacks;
};

static void media_video(void *user, const uint8_t *au, size_t n,
                        const xcw_au_info_t *info) {
    orbita_webrtc_runtime *r = user;
    if (r->callbacks.on_video_au)
        r->callbacks.on_video_au(r->callbacks.user, au, n, info);
}
static void media_audio(void *user, uint16_t seq, uint32_t ts,
                        const uint8_t *opus, size_t n) {
    (void)seq; (void)ts;
    orbita_webrtc_runtime *r = user;
    if (r->audio) (void)orbita_audio_push_opus(r->audio, opus, n);
}
static void media_state(void *user, xcw_state_t state) {
    orbita_webrtc_runtime *r = user;
    if (r->callbacks.on_state)
        r->callbacks.on_state(r->callbacks.user, state);
}
static void media_log(void *user, const char *line) {
    orbita_webrtc_runtime *r = user;
    if (r->callbacks.on_log)
        r->callbacks.on_log(r->callbacks.user, line);
}

orbita_webrtc_runtime *orbita_webrtc_open(orbita_audio_output *audio,
                                          const orbita_webrtc_callbacks *callbacks,
                                          int video_width, int video_height,
                                          int video_fps, int video_kbps,
                                          const char *resolution_alias) {
    orbita_webrtc_runtime *r = calloc(1, sizeof(*r));
    if (!r) return NULL;
    r->audio = audio;
    if(r->audio)orbita_audio_reset(r->audio);
    if (callbacks) r->callbacks = *callbacks;
    if (xcw_global_init() != 0) { free(r); return NULL; }

    xcw_cfg_t cfg;
    xcw_default_cfg(&cfg);
    cfg.video_kbps = video_kbps > 0 ? video_kbps : 2000;
    cfg.video_w = video_width > 0 ? video_width : 1280;
    cfg.video_h = video_height > 0 ? video_height : 720;
    cfg.video_fps = video_fps > 0 ? video_fps : 60;
    cfg.resolution_alias = (resolution_alias && resolution_alias[0])
        ? resolution_alias : (cfg.video_h <= 360 ? "360" : cfg.video_h <= 540 ? "540" : "720");
    cfg.stun_url = "stun:stun.l.google.com:19302";
    cfg.on_video_au = media_video;
    cfg.on_audio = media_audio;
    cfg.on_state = media_state;
    cfg.on_log = media_log;
    cfg.user = r;
    r->peer = xcw_create(&cfg);
    if (!r->peer) {
        xcw_global_deinit();
        free(r);
        return NULL;
    }
    return r;
}
const char *orbita_webrtc_create_offer(orbita_webrtc_runtime *r) {
    return r && r->peer ? xcw_create_offer(r->peer) : NULL;
}
const char *orbita_webrtc_local_ufrag(orbita_webrtc_runtime *r) {
    return r && r->peer ? xcw_local_ufrag(r->peer) : NULL;
}
int orbita_webrtc_local_candidate_count(orbita_webrtc_runtime *r) {
    return r && r->peer ? xcw_local_candidate_count(r->peer) : 0;
}
const char *orbita_webrtc_local_candidate(orbita_webrtc_runtime *r, int index) {
    return r && r->peer ? xcw_local_candidate(r->peer, index) : NULL;
}
int orbita_webrtc_add_remote_candidate(orbita_webrtc_runtime *r, const char *candidate) {
    return r && r->peer ? xcw_add_remote_candidate(r->peer, candidate) : -1;
}
int orbita_webrtc_set_answer(orbita_webrtc_runtime *r, const char *sdp) {
    return r && r->peer ? xcw_set_answer(r->peer, sdp) : -1;
}
void orbita_webrtc_poll(orbita_webrtc_runtime *r) {
    if (r && r->peer) xcw_poll(r->peer);
}
int orbita_webrtc_get_stats(orbita_webrtc_runtime *r, xcw_stats_t *out) {
    if (!r || !r->peer || !out) return -1;
    xcw_get_stats(r->peer, out);
    return 0;
}
void orbita_webrtc_request_keyframe(orbita_webrtc_runtime *r) {
    if (r && r->peer) xcw_request_keyframe(r->peer, 1);
}
void orbita_webrtc_set_gamepad(orbita_webrtc_runtime *r, const xcp_gamepad_t *pad) {
    if (r && r->peer && pad) xcw_set_gamepad(r->peer, pad);
}
void orbita_webrtc_close(orbita_webrtc_runtime *r) {
    if (!r) return;
    if (r->peer) xcw_destroy(r->peer);
    if (r->audio) orbita_audio_reset(r->audio);
    xcw_global_deinit();
    memset(r, 0, sizeof(*r));
    free(r);
}
