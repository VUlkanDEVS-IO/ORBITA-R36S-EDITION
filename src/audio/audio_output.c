#define _POSIX_C_SOURCE 200809L
#include "audio_output.h"
#include <SDL.h>
#include <opus/opus.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define ORBITA_AUDIO_RATE 48000
#define ORBITA_AUDIO_CHANNELS 2
#define ORBITA_AUDIO_MAX_FRAME 5760
#define ORBITA_AUDIO_RING_FRAMES 32768

struct orbita_audio_output {
    SDL_AudioDeviceID device;
    OpusDecoder *decoder;
    int16_t *pcm;
    _Atomic unsigned head;
    _Atomic unsigned tail;
    _Atomic unsigned underruns;
    _Atomic unsigned dropped;
    _Atomic int menu_sounds_enabled;
    _Atomic unsigned sfx_remaining;
    _Atomic uint32_t sfx_phase;
    _Atomic uint32_t sfx_step;
    _Atomic int sfx_amplitude;
};

static void audio_callback(void *userdata, Uint8 *stream, int len) {
    orbita_audio_output *a = (orbita_audio_output *)userdata;
    const unsigned requested = (unsigned)(len / (int)(sizeof(int16_t) * 2));
    int16_t *dst = (int16_t *)stream;
    unsigned tail = atomic_load_explicit(&a->tail, memory_order_relaxed);
    unsigned head = atomic_load_explicit(&a->head, memory_order_acquire);
    unsigned available = head - tail;
    unsigned take = available < requested ? available : requested;
    unsigned sfx_left = atomic_load_explicit(&a->sfx_remaining, memory_order_relaxed);
    uint32_t sfx_phase = atomic_load_explicit(&a->sfx_phase, memory_order_relaxed);
    const uint32_t sfx_step = atomic_load_explicit(&a->sfx_step, memory_order_relaxed);
    const int sfx_amp = atomic_load_explicit(&a->sfx_amplitude, memory_order_relaxed);
    const int sfx_on = atomic_load_explicit(&a->menu_sounds_enabled, memory_order_relaxed);
    for (unsigned i = 0; i < requested; ++i) {
        int left = 0, right = 0;
        if (i < take) {
            unsigned src = ((tail + i) & (ORBITA_AUDIO_RING_FRAMES - 1)) * 2;
            left = a->pcm[src]; right = a->pcm[src + 1];
        }
        if (sfx_on && sfx_left) {
            /* Tiny triangle tone, ~35 ms. It is mixed at low amplitude into
               the same output callback so the game audio device is untouched. */
            int32_t tri = (int32_t)(sfx_phase >> 16) - 32768;
            if (tri < 0) tri = -tri;
            int tone = (int)(((tri * 2 - 32768) * sfx_amp) / 32768);
            left += tone; right += tone;
            sfx_phase += sfx_step;
            --sfx_left;
        }
        if (left > 32767) left = 32767; if (left < -32768) left = -32768;
        if (right > 32767) right = 32767; if (right < -32768) right = -32768;
        dst[i * 2] = (int16_t)left;
        dst[i * 2 + 1] = (int16_t)right;
    }
    atomic_store_explicit(&a->sfx_phase, sfx_phase, memory_order_relaxed);
    atomic_store_explicit(&a->sfx_remaining, sfx_left, memory_order_relaxed);
    if (take < requested) {
        memset(dst + take * 2, 0, (requested - take) * 2 * sizeof(int16_t));
        atomic_fetch_add_explicit(&a->underruns, 1, memory_order_relaxed);
    }
    atomic_store_explicit(&a->tail, tail + take, memory_order_release);
    const int used = (int)(requested * sizeof(int16_t) * 2);
    if (len > used) memset(stream + used, 0, (size_t)(len - used));
}

orbita_audio_output *orbita_audio_open(void) {
    orbita_audio_output *a = calloc(1, sizeof(*a));
    if (!a) return NULL;
    a->pcm = calloc(ORBITA_AUDIO_RING_FRAMES * 2, sizeof(int16_t));
    if (!a->pcm) { free(a); return NULL; }
    int err = OPUS_OK;
    a->decoder = opus_decoder_create(ORBITA_AUDIO_RATE, ORBITA_AUDIO_CHANNELS, &err);
    if (!a->decoder || err != OPUS_OK) {
        if (a->decoder) opus_decoder_destroy(a->decoder);
        free(a->pcm); free(a); return NULL;
    }
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = ORBITA_AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = ORBITA_AUDIO_CHANNELS;
    want.samples = 960;
    want.callback = audio_callback;
    want.userdata = a;
    a->device = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!a->device || have.freq != ORBITA_AUDIO_RATE ||
        have.format != AUDIO_S16SYS || have.channels != ORBITA_AUDIO_CHANNELS) {
        if (a->device) SDL_CloseAudioDevice(a->device);
        opus_decoder_destroy(a->decoder); free(a->pcm); free(a); return NULL;
    }
    SDL_PauseAudioDevice(a->device, 0);
    return a;
}

int orbita_audio_push_opus(orbita_audio_output *a, const uint8_t *packet,
                           size_t packet_size) {
    if (!a || !packet || packet_size == 0 || packet_size > 4096) return -1;
    int16_t decoded[ORBITA_AUDIO_MAX_FRAME * ORBITA_AUDIO_CHANNELS];
    int frames = opus_decode(a->decoder, packet, (opus_int32)packet_size,
                             decoded, ORBITA_AUDIO_MAX_FRAME, 0);
    if (frames < 0) return -2;
    unsigned head = atomic_load_explicit(&a->head, memory_order_relaxed);
    unsigned tail = atomic_load_explicit(&a->tail, memory_order_acquire);
    if ((unsigned)frames > ORBITA_AUDIO_RING_FRAMES - (head - tail)) {
        atomic_fetch_add_explicit(&a->dropped, (unsigned)frames, memory_order_relaxed);
        return -3;
    }
    for (int i = 0; i < frames; ++i) {
        unsigned dst = ((head + (unsigned)i) & (ORBITA_AUDIO_RING_FRAMES - 1)) * 2;
        a->pcm[dst] = decoded[i * 2];
        a->pcm[dst + 1] = decoded[i * 2 + 1];
    }
    atomic_store_explicit(&a->head, head + (unsigned)frames, memory_order_release);
    return frames;
}

void orbita_audio_set_menu_sounds(orbita_audio_output *a, int enabled) {
    if (!a) return;
    atomic_store_explicit(&a->menu_sounds_enabled, enabled ? 1 : 0, memory_order_relaxed);
    if (!enabled) atomic_store_explicit(&a->sfx_remaining, 0, memory_order_relaxed);
}
void orbita_audio_menu_sfx(orbita_audio_output *a, int event) {
    if (!a || !atomic_load_explicit(&a->menu_sounds_enabled, memory_order_relaxed)) return;
    static const unsigned frequencies[] = { 620, 880, 440, 740 };
    unsigned hz = frequencies[event >= 0 && event < 4 ? event : 0];
    atomic_store_explicit(&a->sfx_phase, 0, memory_order_relaxed);
    atomic_store_explicit(&a->sfx_step, (uint32_t)(((uint64_t)hz << 32) / ORBITA_AUDIO_RATE), memory_order_relaxed);
    atomic_store_explicit(&a->sfx_amplitude, 850, memory_order_relaxed);
    atomic_store_explicit(&a->sfx_remaining, 1680, memory_order_release);
}
void orbita_audio_reset(orbita_audio_output *a) {
    if (!a) return;
    SDL_LockAudioDevice(a->device);
    atomic_store(&a->tail, atomic_load(&a->head));
    opus_decoder_ctl(a->decoder, OPUS_RESET_STATE);
    SDL_UnlockAudioDevice(a->device);
}
void orbita_audio_close(orbita_audio_output *a) {
    if (!a) return;
    if (a->device) { SDL_PauseAudioDevice(a->device, 1); SDL_CloseAudioDevice(a->device); }
    if (a->decoder) opus_decoder_destroy(a->decoder);
    free(a->pcm); free(a);
}
void orbita_audio_get_stats(orbita_audio_output *a, unsigned *underruns,
                            unsigned *dropped_frames) {
    if (!a) return;
    if (underruns) *underruns = atomic_load(&a->underruns);
    if (dropped_frames) *dropped_frames = atomic_load(&a->dropped);
}
