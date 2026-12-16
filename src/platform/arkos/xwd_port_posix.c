#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <time.h>

/* The original watchdog observes Xenon hardware-thread IDs. ArkOS uses
 * ordinary POSIX threads, so the upstream XWD_HOSTTEST path disables PIR
 * assembly while this adapter supplies monotonic time and safe logging. */
uint64_t xwd_now_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

void xwd_report(const char *line, int raw_ok) {
    (void)raw_ok;
    if (line) fprintf(stderr, "%s\n", line);
}

void xwd_trip_report(const char *line, int slot) {
    (void)slot;
    if (line) fprintf(stderr, "%s\n", line);
}
