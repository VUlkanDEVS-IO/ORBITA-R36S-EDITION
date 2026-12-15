/*
 * Linux platform adapter for the original ORBITA catalogue worker.
 * The worker uses the same HTTPS keep-alive path as the session/login code.
 */
#define _POSIX_C_SOURCE 200809L
#include "xcc_port.h"
#include "../login/https.h"
#include "../login/xc_port.h"
#include "../login/login_task.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

int xcc_net_fetch(const char *host, const char *path, size_t max_body,
                  int *status, char **body, size_t *len) {
    if (!host || !path || !status || !body || !len) return -1;
    *status = 0;
    *body = NULL;
    *len = 0;

    static const int slots = 3;
    static https_conn_t *connections[3];
    (void)slots;

    int slot = -1;
    for (int i = 0; i < 3; ++i) {
        if (connections[i] && strcmp(https_conn_host(connections[i]), host) == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        for (int i = 0; i < 3; ++i)
            if (!connections[i]) { slot = i; break; }
        if (slot < 0) {
            https_conn_free(connections[0]);
            connections[0] = NULL;
            slot = 0;
        }
        connections[slot] = https_conn_new(host);
    }
    https_conn_t *connection = connections[slot];
    if (!connection) return -1;

    https_resp_t response;
    xc_err_t error;
    memset(&error, 0, sizeof(error));
    int rc = https_conn_request(connection, "catalogo", "GET", path,
                                "Accept: */*\r\n", NULL, 0, max_body,
                                &response, &error);
    if (rc != 0) {
        xc_log("[catalogo] %s: %s", host, error.msg);
        https_conn_free(connection);
        connections[slot] = NULL;
        return -1;
    }
    *status = response.status;
    *body = response.body;
    *len = response.len;
    return 0;
}

void xcc_net_close_all(void) {
    /* xcc worker is the sole owner of the HTTP connection cache. */
    /* Connections are cleaned when a request fails; no worker reuse after stop. */
}
