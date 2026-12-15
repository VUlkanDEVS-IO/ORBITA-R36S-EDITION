#ifndef ORBITA_ARKOS_AUDIO_H
#define ORBITA_ARKOS_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* SDL2 output + original ORBITA Opus jitter/FEC/PLC/drift engine. */
int orbita_audio_init(int target_ms);
int orbita_audio_submit_opus(uint16_t sequence, uint32_t rtp_timestamp,
                             const uint8_t *payload, int length);
void orbita_audio_reset(void);
void orbita_audio_get_stats(void *stats_out);
void orbita_audio_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
