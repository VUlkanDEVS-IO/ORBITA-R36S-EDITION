#ifndef ORBITA_ARKOS_AUDIO_H
#define ORBITA_ARKOS_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t packets;
    uint32_t underruns;
    uint32_t decode_errors;
    uint32_t fec_recovered;
    int buffer_ms;
    int playing;
} orbita_audio_stats_t;

/* SDL2 output + original ORBITA Opus jitter/FEC/PLC/drift engine. */
int orbita_audio_init(int target_ms);
int orbita_audio_submit_opus(uint16_t sequence, uint32_t rtp_timestamp,
                             const uint8_t *payload, int length);
void orbita_audio_reset(void);
void orbita_audio_get_stats(orbita_audio_stats_t *stats_out);
void orbita_audio_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
