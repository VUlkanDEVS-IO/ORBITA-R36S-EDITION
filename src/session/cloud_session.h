#ifndef ORBITA_CLOUD_SESSION_H
#define ORBITA_CLOUD_SESSION_H
#include <stddef.h>
#include "xc_webrtc.h"

typedef struct orbita_cloud_session orbita_cloud_session;
typedef enum {
    ORBITA_CLOUD_UNKNOWN=0, ORBITA_CLOUD_NEW, ORBITA_CLOUD_PROVISIONING,
    ORBITA_CLOUD_WAITING, ORBITA_CLOUD_READY, ORBITA_CLOUD_PROVISIONED,
    ORBITA_CLOUD_FAILED
} orbita_cloud_state;

typedef struct {
    orbita_cloud_state state;
    char raw[32];
    int queue_position;
    int wait_seconds;
    char error[160];
} orbita_cloud_status;

orbita_cloud_session *orbita_cloud_session_open(void);
int orbita_cloud_session_play(orbita_cloud_session *session, const char *title_id);
int orbita_cloud_session_state(orbita_cloud_session *session, orbita_cloud_status *status);
int orbita_cloud_session_connect(orbita_cloud_session *session);
int orbita_cloud_session_send_offer(orbita_cloud_session *session, const char *sdp);
int orbita_cloud_session_poll_answer(orbita_cloud_session *session, char **answer_sdp);
int orbita_cloud_session_send_ice(orbita_cloud_session *session,
                                  const char *const *candidates, int count,
                                  const char *ufrag);
int orbita_cloud_session_poll_ice(orbita_cloud_session *session,
                                  char candidates[][256], int capacity);
int orbita_cloud_session_keepalive(orbita_cloud_session *session);
void orbita_cloud_session_stop(orbita_cloud_session *session);
void orbita_cloud_session_close(orbita_cloud_session *session);

#endif
