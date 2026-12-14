#include "xs_port.h"
#include <pthread.h>

static pthread_mutex_t g_xs_mutex = PTHREAD_MUTEX_INITIALIZER;

void xs_lock(void) {
    (void)pthread_mutex_lock(&g_xs_mutex);
}

void xs_unlock(void) {
    (void)pthread_mutex_unlock(&g_xs_mutex);
}
