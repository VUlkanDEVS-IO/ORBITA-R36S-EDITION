#ifndef ORBITA_WEBRTC_RUNTIME_H
#define ORBITA_WEBRTC_RUNTIME_H
#include "xc_webrtc.h"
#include "audio_output.h"

typedef struct orbita_webrtc_runtime orbita_webrtc_runtime;
typedef struct {
    void (*on_video_au)(void *user, const uint8_t *annexb, size_t size,
                        const xcw_au_info_t *info);
    void (*on_state)(void *user, xcw_state_t state);
    void (*on_log)(void *user, const char *line);
    void *user;
} orbita_webrtc_callbacks;

/* Creates the native WebRTC receiver. All signaling/poll calls must be made
 * from one network thread. Audio packets are decoded and queued automatically.
 */
orbita_webrtc_runtime *orbita_webrtc_open(orbita_audio_output *audio,
                                          const orbita_webrtc_callbacks *callbacks,
                                          int video_width, int video_height,
                                          int video_fps, int video_kbps,
                                          const char *resolution_alias);
const char *orbita_webrtc_create_offer(orbita_webrtc_runtime *runtime);
const char *orbita_webrtc_local_ufrag(orbita_webrtc_runtime *runtime);
int orbita_webrtc_local_candidate_count(orbita_webrtc_runtime *runtime);
const char *orbita_webrtc_local_candidate(orbita_webrtc_runtime *runtime, int index);
int orbita_webrtc_add_remote_candidate(orbita_webrtc_runtime *runtime, const char *candidate);
int orbita_webrtc_set_answer(orbita_webrtc_runtime *runtime, const char *sdp);
void orbita_webrtc_poll(orbita_webrtc_runtime *runtime);
/* Snapshot of RTP, jitter-buffer, loss and media counters. */
int orbita_webrtc_get_stats(orbita_webrtc_runtime *runtime, xcw_stats_t *out);
/* [any thread] Force an IDR request after decoder recovery. */
void orbita_webrtc_request_keyframe(orbita_webrtc_runtime *runtime);
void orbita_webrtc_set_gamepad(orbita_webrtc_runtime *runtime, const xcp_gamepad_t *pad);
void orbita_webrtc_close(orbita_webrtc_runtime *runtime);

#endif
