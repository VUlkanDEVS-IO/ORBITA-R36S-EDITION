/*
 * Linux platform adapter for the original ORBITA catalogue worker.
 * The worker uses the same HTTPS keep-alive path as the session/login code.
 */
#define _POSIX_C_SOURCE 200809L
#include "xcc_port.h"
#include "../login/login_task.h"

#include <pthread.h>
#include <stdatomic.h>

static pthread_mutex_t g_catalog_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_spawn_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int g_worker_busy;

void xccp_lock(void) { (void)pthread_mutex_lock(&g_catalog_lock); }
void xccp_unlock(void) { (void)pthread_mutex_unlock(&g_catalog_lock); }
void xccp_sync(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

int xccp_slot_busy(void) {
    return lt_login_running() ||
           atomic_load_explicit(&g_worker_busy, memory_order_acquire);
}

static void *catalog_worker(void *arg) {
    void (*fn)(void) = (void (*)(void))arg;
    fn();
    atomic_store_explicit(&g_worker_busy, 0, memory_order_release);
    return NULL;
}

int xccp_spawn(void (*fn)(void)) {
    if (!fn) return -1;
    pthread_mutex_lock(&g_spawn_lock);
    if (lt_login_running() ||
        atomic_load_explicit(&g_worker_busy, memory_order_acquire)) {
        pthread_mutex_unlock(&g_spawn_lock);
        return -1;
    }
    atomic_store_explicit(&g_worker_busy, 1, memory_order_release);
    pthread_t thread;
    int rc = pthread_create(&thread, NULL, catalog_worker, (void *)fn);
    if (rc == 0) (void)pthread_detach(thread);
    else atomic_store_explicit(&g_worker_busy, 0, memory_order_release);
    pthread_mutex_unlock(&g_spawn_lock);
    return rc == 0 ? 0 : -1;
}
