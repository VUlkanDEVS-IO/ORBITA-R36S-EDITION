#include "orbita_audio.h"
#include <stdio.h>

int main(void) {
    if (orbita_audio_init(60) != 0) {
        puts("Audio device unavailable under this test runner");
        return 0; /* audio hardware is not required for compilation CI */
    }
    orbita_audio_reset();
    orbita_audio_shutdown();
    puts("ORBITA Opus/SDL audio smoke: OK");
    return 0;
}
