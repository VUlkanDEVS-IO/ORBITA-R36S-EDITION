#ifndef ORBITA_CLOUD_STREAM_H
#define ORBITA_CLOUD_STREAM_H
#include "cloud_session.h"
#include "orbita_webrtc.h"

typedef struct orbita_cloud_stream orbita_cloud_stream;
typedef enum {
    ORBITA_STREAM_IDLE=0, ORBITA_STREAM_STARTING, ORBITA_STREAM_QUEUE,
    ORBITA_STREAM_SIGNALING, ORBITA_STREAM_CONNECTING, ORBITA_STREAMING,
    ORBITA_STREAM_FAILED, ORBITA_STREAM_STOPPED
} orbita_stream_phase;

typedef struct {
    orbita_stream_phase phase;
    char message[160];
    orbita_cloud_status cloud;
    xcw_state_t webrtc;
    xcw_stats_t media;
} orbita_stream_status;

orbita_cloud_stream *orbita_cloud_stream_create(orbita_audio_output *audio,
                                                const orbita_webrtc_callbacks *callbacks);
int orbita_cloud_stream_set_video_profile(orbita_cloud_stream *stream,
                                          int width, int height, int fps,
                                          int bitrate_kbps,
                                          const char *resolution_alias);
int orbita_cloud_stream_start(orbita_cloud_stream *stream,const char *title_id);
void orbita_cloud_stream_step(orbita_cloud_stream *stream);
void orbita_cloud_stream_set_gamepad(orbita_cloud_stream *stream,const xcp_gamepad_t *pad);
void orbita_cloud_stream_request_keyframe(orbita_cloud_stream *stream);
void orbita_cloud_stream_get_status(orbita_cloud_stream *stream,orbita_stream_status *out);
void orbita_cloud_stream_stop(orbita_cloud_stream *stream);
void orbita_cloud_stream_destroy(orbita_cloud_stream *stream);

#endif
