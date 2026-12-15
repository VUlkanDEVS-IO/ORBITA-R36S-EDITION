/*
 * ORBITA-ARKOS platform shim.
 * Replaces the Xbox-specific session lock with a POSIX mutex.
 * The public upstream xs_port.h remains the interface contract.
 */
#define _POSIX_C_SOURCE 200809L
#include "xs_port.h"

#include <pthread.h>

static pthread_mutex_t g_session_lock = PTHREAD_MUTEX_INITIALIZER;

void xs_lock(void) {
    (void)pthread_mutex_lock(&g_session_lock);
}

void xs_unlock(void) {
    (void)pthread_mutex_unlock(&g_session_lock);
}
