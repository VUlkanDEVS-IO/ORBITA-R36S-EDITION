#ifndef ORBITA_AUDIO_OUTPUT_H
#define ORBITA_AUDIO_OUTPUT_H
#include <stddef.h>
#include <stdint.h>

typedef struct orbita_audio_output orbita_audio_output;

/* SDL device + Opus decoder. Call push_opus from the WebRTC media thread. */
orbita_audio_output *orbita_audio_open(void);
int orbita_audio_push_opus(orbita_audio_output *audio, const uint8_t *packet,
                           size_t packet_size);
void orbita_audio_reset(orbita_audio_output *audio);
void orbita_audio_close(orbita_audio_output *audio);
/* Short UI tones are mixed in the existing Opus callback (no second device). */
void orbita_audio_set_menu_sounds(orbita_audio_output *audio, int enabled);
void orbita_audio_menu_sfx(orbita_audio_output *audio, int event);
void orbita_audio_get_stats(orbita_audio_output *audio, unsigned *underruns,
                            unsigned *dropped_frames);

#endif
