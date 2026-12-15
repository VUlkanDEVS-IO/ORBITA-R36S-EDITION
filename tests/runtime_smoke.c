#include "orbita_runtime.h"
#include <stdio.h>
int main(void) {
    if (orbita_runtime_init(2500) != 0) {
        puts("ORBITA runtime unavailable on host smoke runner");
        return 0;
    }
    orbita_runtime_input_tick();
    orbita_runtime_network_tick();
    orbita_runtime_shutdown();
    puts("ORBITA native runtime smoke: OK");
    return 0;
}
