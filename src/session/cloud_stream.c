#define _POSIX_C_SOURCE 200809L
#include "cloud_stream.h"
#include "xs_machine.h"
#include "xc_port.h"
#include "https.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ORBITA_REFRESH_FILE "auth/refresh-token.dat"
#define ORBITA_REFRESH_MAX 16384

struct orbita_cloud_stream {
    orbita_audio_output *audio;
    int video_width, video_height, video_fps, video_kbps;
    char resolution_alias[8];
    orbita_webrtc_callbacks app_callbacks;
    orbita_stream_status status;

    xsm_t machine;
    int machine_initialized;
    pthread_t worker;
    int worker_started;
    int worker_joined;
    atomic_int worker_done;
    int stop_requested;

    orbita_webrtc_runtime *rtc;
    unsigned rtc_generation;
    int answer_applied;
    int video_seen;
    int rtc_failure_reported;
    int closing_rtc;
};

static void set_status(orbita_cloud_stream *s, orbita_stream_phase phase,
                       const char *message) {
    s->status.phase = phase;
    snprintf(s->status.message, sizeof(s->status.message), "%s",
             message ? message : "");
}

static void secure_zero(char *p, size_t n) {
    volatile char *v = (volatile char *)p;
    while (n--) *v++ = 0;
}

static void *session_worker(void *opaque) {
    orbita_cloud_stream *s = (orbita_cloud_stream *)opaque;
    (void)xsm_thread_run(&s->machine);
    atomic_store_explicit(&s->worker_done, 1, memory_order_release);
    return NULL;
}

static void close_peer(orbita_cloud_stream *s) {
    if (!s->rtc) return;
    s->closing_rtc = 1;
    orbita_webrtc_close(s->rtc);
    s->rtc = NULL;
    s->closing_rtc = 0;
    s->answer_applied = 0;
    s->video_seen = 0;
    s->rtc_failure_reported = 0;
}

static void stream_video(void *user, const uint8_t *au, size_t n,
                         const xcw_au_info_t *info) {
    orbita_cloud_stream *s = (orbita_cloud_stream *)user;
    if (!s || s->closing_rtc) return;
    s->video_seen = 1;
    if (s->machine_initialized)
        xsm_rtc_report(&s->machine, s->rtc_generation, XSM_RTC_VIDEO);
    if (s->app_callbacks.on_video_au)
        s->app_callbacks.on_video_au(s->app_callbacks.user, au, n, info);
}

static void stream_state(void *user, xcw_state_t state) {
    orbita_cloud_stream *s = (orbita_cloud_stream *)user;
    if (!s || s->closing_rtc) return;
    s->status.webrtc = state;

    if (s->machine_initialized && !s->stop_requested) {
        if (state == XCW_ICE_CONNECTED || state == XCW_DTLS_CONNECTED ||
            state == XCW_CHANNELS_OPEN || state == XCW_STREAMING) {
            xsm_rtc_report(&s->machine, s->rtc_generation, XSM_RTC_ICE_UP);
        }
        if (state == XCW_CHANNELS_OPEN || state == XCW_STREAMING)
            xsm_rtc_report(&s->machine, s->rtc_generation, XSM_RTC_MEDIA_UP);

        /* A remote CLOSED is terminal (for example, the player chose
           "Quit game" in the Xbox Guide). Do not resignal a session the user
           has intentionally left. Transport FAILED remains recoverable. */
        if (state == XCW_CLOSED) {
            s->stop_requested = 1;
            xsm_request_stop(&s->machine);
            set_status(s, ORBITA_STREAM_STOPPED,
                       "Jogo encerrado pelo overlay oficial do Xbox.");
        } else if (state == XCW_FAILED && !s->rtc_failure_reported) {
            s->rtc_failure_reported = 1;
            xsm_rtc_report(&s->machine, s->rtc_generation,
                           s->video_seen ? XSM_RTC_DROPPED : XSM_RTC_DEAD);
        }
    }

    if (s->app_callbacks.on_state)
        s->app_callbacks.on_state(s->app_callbacks.user, state);
}

static void stream_log(void *user, const char *line) {
    orbita_cloud_stream *s = (orbita_cloud_stream *)user;
    if (s && s->app_callbacks.on_log)
        s->app_callbacks.on_log(s->app_callbacks.user, line);
}

static int start_peer_for_generation(orbita_cloud_stream *s, unsigned generation) {
    orbita_webrtc_callbacks callbacks = {
        stream_video, stream_state, stream_log, s
    };
    close_peer(s);
    s->rtc = orbita_webrtc_open(s->audio, &callbacks, s->video_width,
                               s->video_height, s->video_fps, s->video_kbps,
                               s->resolution_alias);
    if (!s->rtc) {
        xsm_rtc_report(&s->machine, generation, XSM_RTC_DEAD);
        set_status(s, ORBITA_STREAM_FAILED,
                   "Não foi possível inicializar o WebRTC ARM64.");
        return -1;
    }

    s->rtc_generation = generation;
    s->answer_applied = 0;
    s->video_seen = 0;
    s->rtc_failure_reported = 0;
    const char *offer = orbita_webrtc_create_offer(s->rtc);
    if (!offer || !offer[0]) {
        xsm_rtc_report(&s->machine, generation, XSM_RTC_DEAD);
        set_status(s, ORBITA_STREAM_FAILED,
                   "O WebRTC não conseguiu criar a oferta SDP.");
        return -1;
    }

    xsm_rtc_set_offer(&s->machine, generation, offer);

    int count = orbita_webrtc_local_candidate_count(s->rtc);
    if (count > XSM_MAX_LOCAL) count = XSM_MAX_LOCAL;
    for (int i = 0; i < count; ++i) {
        const char *candidate = orbita_webrtc_local_candidate(s->rtc, i);
        if (candidate && candidate[0])
            xsm_rtc_add_local(&s->machine, generation, candidate);
    }
    return 0;
}

static void pump_machine_to_peer(orbita_cloud_stream *s) {
    if (!s->machine_initialized || s->stop_requested) return;

    unsigned generation = xsm_rtc_gen(&s->machine);
    int wants_offer = xsm_rtc_want_offer(&s->machine, NULL);

    if (s->rtc && generation != s->rtc_generation) close_peer(s);
    if (wants_offer && !s->rtc)
        (void)start_peer_for_generation(s, generation);

    if (!s->rtc) return;

    /* xsm publishes the answer only after the original pre-SRD ICE bridge.
       Take the initial remote candidates first, then apply the SDP answer. */
    if (!s->answer_applied) {
        char *answer = xsm_rtc_take_answer(&s->machine, s->rtc_generation);
        if (answer) {
            char remotes[XSM_MAX_REMOTE][XS_CAND_LEN];
            int n = xsm_rtc_take_remote(&s->machine, s->rtc_generation,
                                        remotes, XSM_MAX_REMOTE);
            int failed = 0;
            for (int i = 0; i < n; ++i) {
                if (orbita_webrtc_add_remote_candidate(s->rtc, remotes[i]) != 0) {
                    failed = 1;
                    break;
                }
            }
            if (!failed && orbita_webrtc_set_answer(s->rtc, answer) == 0) {
                s->answer_applied = 1;
            } else {
                xsm_rtc_report(&s->machine, s->rtc_generation, XSM_RTC_DEAD);
                set_status(s, ORBITA_STREAM_FAILED,
                           "Falha ao aplicar a resposta SDP/ICE do xCloud.");
            }
            free(answer);
        }
    } else {
        char remotes[XSM_MAX_REMOTE][XS_CAND_LEN];
        int n = xsm_rtc_take_remote(&s->machine, s->rtc_generation,
                                    remotes, XSM_MAX_REMOTE);
        for (int i = 0; i < n; ++i) {
            if (orbita_webrtc_add_remote_candidate(s->rtc, remotes[i]) != 0) {
                xsm_rtc_report(&s->machine, s->rtc_generation, XSM_RTC_DEAD);
                break;
            }
        }
    }

    orbita_webrtc_poll(s->rtc);
}

static void refresh_display_status(orbita_cloud_stream *s) {
    char code[16] = {0}, message[160] = {0};
    (void)xsm_snapshot(&s->machine, code, sizeof(code),
                       message, sizeof(message));
    if (s->stop_requested) {
        if (atomic_load_explicit(&s->worker_done, memory_order_acquire))
            set_status(s, ORBITA_STREAM_STOPPED,
                       message[0] ? message : "Sessão encerrada.");
        else
            set_status(s, ORBITA_STREAM_STOPPED, "Encerrando sessão xCloud...");
        return;
    }
    if (!strcmp(code, "ERROR")) set_status(s, ORBITA_STREAM_FAILED, message);
    else if (!strcmp(code, "QUEUE")) set_status(s, ORBITA_STREAM_QUEUE, message);
    else if (!strcmp(code, "STREAMING")) set_status(s, ORBITA_STREAMING, message);
    else if (!strcmp(code, "IDLE")) set_status(s, ORBITA_STREAM_STOPPED, message);
    else if (!strcmp(code, "RECONNECTING"))
        set_status(s, ORBITA_STREAM_CONNECTING, message);
    else if (s->status.webrtc >= XCW_CHECKING &&
             s->status.webrtc < XCW_FAILED)
        set_status(s, ORBITA_STREAM_CONNECTING, message);
    else
        set_status(s, ORBITA_STREAM_STARTING, message);
}

orbita_cloud_stream *orbita_cloud_stream_create(
    orbita_audio_output *audio, const orbita_webrtc_callbacks *callbacks) {
    orbita_cloud_stream *s = (orbita_cloud_stream *)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->audio = audio;
    /* Safe R36S default: the caller may override this from xc_store before
       start, but a forgotten settings load must never fall back to 720p60. */
    s->video_width = 640;
    s->video_height = 360;
    s->video_fps = 30;
    s->video_kbps = 900;
    snprintf(s->resolution_alias, sizeof(s->resolution_alias), "360");
    if (callbacks) s->app_callbacks = *callbacks;
    s->status.phase = ORBITA_STREAM_IDLE;
    s->status.webrtc = XCW_NEW;
    s->status.cloud.queue_position = -1;
    s->status.cloud.wait_seconds = -1;

    xc_err_t error;
    memset(&error, 0, sizeof(error));
    if (https_init(&error) != HTTPS_OK) {
        free(s);
        return NULL;
    }
    return s;
}

int orbita_cloud_stream_set_video_profile(orbita_cloud_stream *s,
                                               int width, int height, int fps,
                                               int bitrate_kbps,
                                               const char *resolution_alias) {
    if (!s || (s->worker_started &&
        !atomic_load_explicit(&s->worker_done,memory_order_acquire)) ||
        !resolution_alias || !resolution_alias[0])
        return -1;
    if (width < 320 || width > 1920 || height < 180 || height > 1080 ||
        fps < 15 || fps > 60 || bitrate_kbps < 400 || bitrate_kbps > 8000)
        return -1;
    if (strlen(resolution_alias) >= sizeof(s->resolution_alias)) return -1;
    s->video_width = width;
    s->video_height = height;
    s->video_fps = fps;
    s->video_kbps = bitrate_kbps;
    snprintf(s->resolution_alias, sizeof(s->resolution_alias), "%s", resolution_alias);
    return 0;
}

int orbita_cloud_stream_start(orbita_cloud_stream *s, const char *title_id) {
    if (!s || !title_id || !title_id[0]) return -1;

    if (s->worker_started) {
        if (!atomic_load_explicit(&s->worker_done, memory_order_acquire)) {
            set_status(s, ORBITA_STREAM_FAILED,
                       "A sessão anterior ainda está encerrando.");
            return -1;
        }
        if (!s->worker_joined) {
            (void)pthread_join(s->worker, NULL);
            s->worker_joined = 1;
        }
        close_peer(s);
        if (s->machine_initialized) {
            xsm_free(&s->machine);
            s->machine_initialized = 0;
        }
        s->worker_started = 0;
    }

    char refresh[ORBITA_REFRESH_MAX];
    memset(refresh, 0, sizeof(refresh));
    int stored = xc_store_load(ORBITA_REFRESH_FILE, refresh, sizeof(refresh) - 1);
    if (stored <= 0 || stored >= (int)sizeof(refresh) - 1) {
        secure_zero(refresh, sizeof(refresh));
        set_status(s, ORBITA_STREAM_FAILED,
                   "Entre na conta Microsoft antes de iniciar um jogo.");
        return -1;
    }
    refresh[stored] = '\0';
    while (stored > 0 &&
           (refresh[stored - 1] == '\r' || refresh[stored - 1] == '\n' ||
            refresh[stored - 1] == ' ')) {
        refresh[--stored] = '\0';
    }
    if (stored < 20) {
        secure_zero(refresh, sizeof(refresh));
        set_status(s, ORBITA_STREAM_FAILED,
                   "Credencial Microsoft salva está inválida.");
        return -1;
    }

    xsm_cfg_t config;
    xsm_cfg_defaults(&config, title_id, title_id);
    config.active_policy = XSM_ACTIVE_CANCEL;
    config.waittime = 1;
    config.net_live = 0; /* HTTP bloqueante na thread dedicada da sessão */
    xsm_init(&s->machine, &config, refresh);
    secure_zero(refresh, sizeof(refresh));
    s->machine_initialized = 1;
    s->stop_requested = 0;
    s->status.webrtc = XCW_NEW;
    s->status.cloud.queue_position = -1;
    s->status.cloud.wait_seconds = -1;
    set_status(s, ORBITA_STREAM_STARTING, "Iniciando ORBITA xCloud...");
    atomic_store_explicit(&s->worker_done, 0, memory_order_release);

    if (pthread_create(&s->worker, NULL, session_worker, s) != 0) {
        xsm_free(&s->machine);
        s->machine_initialized = 0;
        set_status(s, ORBITA_STREAM_FAILED,
                   "Não foi possível iniciar a thread da sessão xCloud.");
        return -1;
    }
    s->worker_started = 1;
    s->worker_joined = 0;
    return 0;
}

void orbita_cloud_stream_step(orbita_cloud_stream *s) {
    if (!s || !s->machine_initialized) return;
    if (!s->stop_requested) pump_machine_to_peer(s);
    refresh_display_status(s);

    if (atomic_load_explicit(&s->worker_done, memory_order_acquire) &&
        s->worker_started && !s->worker_joined) {
        (void)pthread_join(s->worker, NULL);
        s->worker_joined = 1;
        close_peer(s);
        refresh_display_status(s);
    }
}

void orbita_cloud_stream_set_gamepad(orbita_cloud_stream *s,
                                     const xcp_gamepad_t *pad) {
    if (s && s->rtc && pad && !s->stop_requested)
        orbita_webrtc_set_gamepad(s->rtc, pad);
}

void orbita_cloud_stream_get_status(orbita_cloud_stream *s,
                                    orbita_stream_status *out) {
    if (!s || !out) return;
    *out = s->status;
    memset(&out->media, 0, sizeof(out->media));
    if (s->rtc) (void)orbita_webrtc_get_stats(s->rtc, &out->media);
}
void orbita_cloud_stream_request_keyframe(orbita_cloud_stream *s) {
    if (s && s->rtc && !s->stop_requested)
        orbita_webrtc_request_keyframe(s->rtc);
}

void orbita_cloud_stream_stop(orbita_cloud_stream *s) {
    if (!s) return;
    if (s->machine_initialized && s->worker_started &&
        !atomic_load_explicit(&s->worker_done, memory_order_acquire)) {
        s->stop_requested = 1;
        xsm_request_stop(&s->machine);
        close_peer(s);
        set_status(s, ORBITA_STREAM_STOPPED, "Encerrando sessão xCloud...");
        return;
    }
    close_peer(s);
    if (s->machine_initialized && s->worker_started && !s->worker_joined) {
        (void)pthread_join(s->worker, NULL);
        s->worker_joined = 1;
    }
    set_status(s, ORBITA_STREAM_STOPPED, "Sessão encerrada.");
}

void orbita_cloud_stream_destroy(orbita_cloud_stream *s) {
    if (!s) return;
    orbita_cloud_stream_stop(s);
    if (s->worker_started && !s->worker_joined) {
        (void)pthread_join(s->worker, NULL);
        s->worker_joined = 1;
    }
    close_peer(s);
    if (s->machine_initialized) xsm_free(&s->machine);
    free(s);
}
