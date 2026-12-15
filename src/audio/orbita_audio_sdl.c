#define _POSIX_C_SOURCE 200809L
#include "orbita_audio.h"
#include "aud_core.h"

#include <SDL.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef struct {
    SDL_AudioDeviceID device;
    SDL_AudioSpec obtained;
    aud_ring_t ring;
    aud_engine_t *engine;
    pthread_t worker;
    pthread_mutex_t lifecycle_lock;
    pthread_mutex_t stats_lock;
    atomic_int running;
    atomic_int reset_requested;
    int audio_subsystem_owned;
} audio_state_t;

static audio_state_t g_audio = {
    .device = 0,
    .lifecycle_lock = PTHREAD_MUTEX_INITIALIZER,
    .stats_lock = PTHREAD_MUTEX_INITIALIZER
};

static uint64_t audio_now_us(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static int audio_queued_frames(void *user) {
    audio_state_t *a = (audio_state_t *)user;
    return (int)(SDL_GetQueuedAudioSize(a->device) / (sizeof(int16_t) * AUD_CH));
}

static void audio_submit_pcm(void *user, const int16_t *pcm, int frames) {
    audio_state_t *a = (audio_state_t *)user;
    if (!a->device || !pcm || frames <= 0) return;
    (void)SDL_QueueAudio(a->device, pcm, (Uint32)(frames * AUD_CH * (int)sizeof(int16_t)));
}

static void *audio_worker(void *arg) {
    audio_state_t *a = (audio_state_t *)arg;
    struct timespec pause = {0, 1000000L}; /* 1 ms service cadence */
    while (atomic_load_explicit(&a->running, memory_order_acquire)) {
        if (atomic_exchange_explicit(&a->reset_requested, 0, memory_order_acq_rel)) {
            pthread_mutex_lock(&a->stats_lock);
            aud_reset(a->engine, &a->ring);
            pthread_mutex_unlock(&a->stats_lock);
            SDL_ClearQueuedAudio(a->device);
        }
        pthread_mutex_lock(&a->stats_lock);
        (void)aud_service(a->engine, &a->ring);
        pthread_mutex_unlock(&a->stats_lock);
        nanosleep(&pause, NULL);
    }
    pthread_mutex_lock(&a->stats_lock);
    aud_stop(a->engine);
    pthread_mutex_unlock(&a->stats_lock);
    return NULL;
}

int orbita_audio_init(int target_ms) {
    pthread_mutex_lock(&g_audio.lifecycle_lock);
    if (atomic_load_explicit(&g_audio.running, memory_order_acquire)) {
        pthread_mutex_unlock(&g_audio.lifecycle_lock);
        return 0;
    }

    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO)) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            fprintf(stderr, "[ORBITA-ARKOS][audio] SDL audio init: %s\n", SDL_GetError());
            pthread_mutex_unlock(&g_audio.lifecycle_lock);
            return -1;
        }
        g_audio.audio_subsystem_owned = 1;
    }

    SDL_AudioSpec wanted;
    SDL_zero(wanted);
    wanted.freq = AUD_RATE;
    wanted.format = AUDIO_S16SYS;
    wanted.channels = AUD_CH;
    wanted.samples = AUD_BLOCK;
    wanted.callback = NULL; /* queue mode: SDL owns the playback thread */

    g_audio.device = SDL_OpenAudioDevice(NULL, 0, &wanted, &g_audio.obtained, 0);
    if (!g_audio.device) {
        fprintf(stderr, "[ORBITA-ARKOS][audio] SDL_OpenAudioDevice: %s\n", SDL_GetError());
        if (g_audio.audio_subsystem_owned) SDL_QuitSubSystem(SDL_INIT_AUDIO);
        g_audio.audio_subsystem_owned = 0;
        pthread_mutex_unlock(&g_audio.lifecycle_lock);
        return -1;
    }
    if (g_audio.obtained.freq != AUD_RATE || g_audio.obtained.format != AUDIO_S16SYS ||
        g_audio.obtained.channels != AUD_CH) {
        fprintf(stderr, "[ORBITA-ARKOS][audio] device format mismatch (%d Hz, %u ch, %u fmt)\n",
                g_audio.obtained.freq, g_audio.obtained.channels, g_audio.obtained.format);
        SDL_CloseAudioDevice(g_audio.device);
        g_audio.device = 0;
        if (g_audio.audio_subsystem_owned) SDL_QuitSubSystem(SDL_INIT_AUDIO);
        g_audio.audio_subsystem_owned = 0;
        pthread_mutex_unlock(&g_audio.lifecycle_lock);
        return -1;
    }

    aud_ring_init(&g_audio.ring);
    aud_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.target_ms = target_ms > 0 ? target_ms : 60;
    cfg.hw_low = AUD_HW_LOW_DEFAULT;
    cfg.hw_crit = AUD_HW_CRIT_DEFAULT;
    aud_out_t out = { audio_queued_frames, audio_submit_pcm, &g_audio };
    g_audio.engine = aud_create(&cfg, &out, audio_now_us);
    if (!g_audio.engine) {
        SDL_CloseAudioDevice(g_audio.device);
        g_audio.device = 0;
        if (g_audio.audio_subsystem_owned) SDL_QuitSubSystem(SDL_INIT_AUDIO);
        g_audio.audio_subsystem_owned = 0;
        pthread_mutex_unlock(&g_audio.lifecycle_lock);
        return -1;
    }

    atomic_store_explicit(&g_audio.reset_requested, 0, memory_order_release);
    atomic_store_explicit(&g_audio.running, 1, memory_order_release);
    if (pthread_create(&g_audio.worker, NULL, audio_worker, &g_audio) != 0) {
        atomic_store_explicit(&g_audio.running, 0, memory_order_release);
        SDL_CloseAudioDevice(g_audio.device);
        g_audio.device = 0;
        g_audio.engine = NULL; /* engine is process-lifetime in the upstream API */
        if (g_audio.audio_subsystem_owned) SDL_QuitSubSystem(SDL_INIT_AUDIO);
        g_audio.audio_subsystem_owned = 0;
        pthread_mutex_unlock(&g_audio.lifecycle_lock);
        return -1;
    }
    SDL_PauseAudioDevice(g_audio.device, 0);
    pthread_mutex_unlock(&g_audio.lifecycle_lock);
    return 0;
}

int orbita_audio_submit_opus(uint16_t sequence, uint32_t rtp_timestamp,
                             const uint8_t *payload, int length) {
    if (!atomic_load_explicit(&g_audio.running, memory_order_acquire)) return -1;
    if (!payload || length <= 0 || length > AUD_MAX_PAYLOAD) return -1;
    return aud_ring_push(&g_audio.ring, sequence, rtp_timestamp, payload, length);
}

void orbita_audio_reset(void) {
    if (atomic_load_explicit(&g_audio.running, memory_order_acquire))
        atomic_store_explicit(&g_audio.reset_requested, 1, memory_order_release);
}

void orbita_audio_get_stats(orbita_audio_stats_t *out) {
    if (!out || !g_audio.engine) return;
    aud_stats_t stats;
    pthread_mutex_lock(&g_audio.stats_lock);
    aud_get_stats(g_audio.engine, &stats);
    pthread_mutex_unlock(&g_audio.stats_lock);
    memset(out, 0, sizeof(*out));
    out->packets = stats.pkts;
    out->underruns = stats.under;
    out->decode_errors = stats.dec_err;
    out->fec_recovered = stats.fec;
    out->buffer_ms = stats.buf_ms;
    out->playing = stats.playing;
}

void orbita_audio_shutdown(void) {
    pthread_mutex_lock(&g_audio.lifecycle_lock);
    if (atomic_load_explicit(&g_audio.running, memory_order_acquire)) {
        atomic_store_explicit(&g_audio.running, 0, memory_order_release);
        pthread_join(g_audio.worker, NULL);
    }
    if (g_audio.device) {
        SDL_ClearQueuedAudio(g_audio.device);
        SDL_CloseAudioDevice(g_audio.device);
        g_audio.device = 0;
    }
    if (g_audio.audio_subsystem_owned) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        g_audio.audio_subsystem_owned = 0;
    }
    g_audio.engine = NULL;
    pthread_mutex_unlock(&g_audio.lifecycle_lock);
}
