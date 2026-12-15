/*
 * POSIX session worker: Linux twin of the upstream libxenon xs_task backend.
 * The same xsm_thread_run state machine is used; only scheduling changes.
 */
#define _POSIX_C_SOURCE 200809L
#include "xs_task.h"
#include "xs_port.h"
#include "../login/https.h"
#include "../login/xc_port.h"

#include <pthread.h>
#include <string.h>
#include <stdatomic.h>

static xsm_t g_machine;
static int g_initialized;
static pthread_t g_thread;
static int g_have_thread;
static atomic_int g_running;

static void *task_main(void *unused) {
    (void)unused;
    xc_err_t error;
    memset(&error, 0, sizeof(error));
    (void)https_init(&error);
    xsm_thread_run(&g_machine);
    atomic_store_explicit(&g_running, 0, memory_order_release);
    return NULL;
}

static int spawn(void) {
    if (g_have_thread) {
        pthread_join(g_thread, NULL);
        g_have_thread = 0;
    }
    atomic_store_explicit(&g_running, 1, memory_order_release);
    if (pthread_create(&g_thread, NULL, task_main, NULL) != 0) {
        atomic_store_explicit(&g_running, 0, memory_order_release);
        return -1;
    }
    g_have_thread = 1;
    return 0;
}

int xst_start(const char *title_id, const char *name, int f2p,
              int active_policy, const char *refresh) {
    xsm_cfg_t cfg;
    xsm_cfg_defaults(&cfg, title_id, name);
    cfg.f2p = f2p;
    cfg.active_policy = active_policy;
    return xst_start_cfg(&cfg, refresh);
}

int xst_start_cfg(const xsm_cfg_t *cfg, const char *refresh) {
    if (atomic_load_explicit(&g_running, memory_order_acquire)) return -1;
    if (g_initialized && xsm_owner(&g_machine) != XSM_OWN_DONE) return -1;
    if (g_have_thread) {
        pthread_join(g_thread, NULL);
        g_have_thread = 0;
    }
    if (g_initialized) xsm_free(&g_machine);
    xsm_init(&g_machine, cfg, refresh);
    g_initialized = 1;
    if (spawn() != 0) {
        xsm_set_owner(&g_machine, XSM_OWN_DONE);
        return -1;
    }
    return 0;
}

int xst_resume(void) {
    if (!g_initialized || atomic_load_explicit(&g_running, memory_order_acquire)) return -1;
    if (xsm_owner(&g_machine) != XSM_OWN_WANT_THREAD) return -1;
    xsm_set_owner(&g_machine, XSM_OWN_THREAD);
    if (spawn() != 0) {
        xsm_set_owner(&g_machine, XSM_OWN_WANT_THREAD);
        return -1;
    }
    return 0;
}

int xst_running(void) {
    return atomic_load_explicit(&g_running, memory_order_acquire);
}

int xst_owner(void) {
    return g_initialized ? xsm_owner(&g_machine) : XSM_OWN_DONE;
}

void xst_stop(void) {
    if (g_initialized) xsm_request_stop(&g_machine);
}

unsigned xst_state_line(char *out, size_t cap) {
    if (!g_initialized) {
        if (out && cap) out[0] = 0;
        return 0;
    }
    return xsm_state_line(&g_machine, out, cap);
}

xsm_t *xst_machine(void) {
    return g_initialized ? &g_machine : NULL;
}
