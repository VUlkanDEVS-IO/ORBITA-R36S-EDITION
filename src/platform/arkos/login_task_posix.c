/*
 * ORBITA-ARKOS POSIX login worker.
 * Runs the upstream login_flow unchanged on a Linux pthread; the session
 * state machine and HTTP/TLS implementation remain the GPL upstream code.
 */
#define _POSIX_C_SOURCE 200809L
#include "login_task.h"
#include "login_flow.h"
#include "xc_port.h"
#include "https.h"
#include "catalog/xcc_port.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static int g_thread_valid;
static atomic_int g_running;
static atomic_int g_cancel;
static lt_snap_t g_state;
static xa_title_t *g_games;
static int g_game_count;

static int login_cancelled(void) {
    return atomic_load_explicit(&g_cancel, memory_order_acquire);
}

static void ui_status(const char *status) {
    pthread_mutex_lock(&g_lock);
    snprintf(g_state.status, sizeof(g_state.status), "%s", status ? status : "");
    g_state.seq++;
    pthread_mutex_unlock(&g_lock);
}

static void ui_code(const char *uri, const char *code) {
    pthread_mutex_lock(&g_lock);
    if (uri) {
        const char *u = strstr(uri, "://");
        u = u ? u + 3 : uri;
        if (!strncmp(u, "www.", 4)) u += 4;
        snprintf(g_state.uri, sizeof(g_state.uri), "%s", u);
        snprintf(g_state.code, sizeof(g_state.code), "%s", code ? code : "");
    } else {
        g_state.uri[0] = 0;
        g_state.code[0] = 0;
    }
    g_state.seq++;
    pthread_mutex_unlock(&g_lock);
}

static void *login_worker(void *unused) {
    (void)unused;
    lf_ui_t ui = { ui_status, ui_code };
    xa_title_t *games = NULL;
    int count = 0;
    xc_err_t error;
    memset(&error, 0, sizeof(error));

    (void)https_init(&error);
    uint64_t started = xcn_now_ms();
    int rc = lf_run(&ui, &games, &count, &error);

    pthread_mutex_lock(&g_lock);
    g_state.uri[0] = 0;
    g_state.code[0] = 0;
    if (rc == 0) {
        free(g_games);
        g_games = games;
        g_game_count = count;
        g_state.ngames = count;
        g_state.phase = LT_DONE;
        snprintf(g_state.status, sizeof(g_state.status), "Catalogo Xbox pronto (%d jogos)", count);
        g_state.err[0] = 0;
    } else {
        free(games);
        g_state.phase = LT_FAILED;
        snprintf(g_state.err, sizeof(g_state.err), "%s",
                 error.msg[0] ? error.msg : "Falha no login Microsoft/Xbox");
    }
    g_state.runs++;
    g_state.seq++;
    pthread_mutex_unlock(&g_lock);

    if (rc == 0)
        xc_log("[login] pronto: %d jogos em %us", count,
               (unsigned)((xcn_now_ms() - started) / 1000));
    else
        xc_log("[login] falhou: %s", error.msg[0] ? error.msg : "erro sem detalhe");

    xcn_set_cancel_hook(NULL);
    atomic_store_explicit(&g_running, 0, memory_order_release);
    return NULL;
}

int lt_start(void) {
    if (atomic_load_explicit(&g_running, memory_order_acquire)) return 0;
    if (xccp_slot_busy()) return -1;

    if (g_thread_valid) {
        pthread_join(g_thread, NULL);
        g_thread_valid = 0;
    }

    atomic_store_explicit(&g_cancel, 0, memory_order_release);
    xcn_set_cancel_hook(login_cancelled);
    pthread_mutex_lock(&g_lock);
    g_state.phase = LT_RUNNING;
    g_state.err[0] = 0;
    g_state.uri[0] = 0;
    g_state.code[0] = 0;
    snprintf(g_state.status, sizeof(g_state.status), "Iniciando login Microsoft/Xbox...");
    g_state.seq++;
    pthread_mutex_unlock(&g_lock);

    atomic_store_explicit(&g_running, 1, memory_order_release);
    if (pthread_create(&g_thread, NULL, login_worker, NULL) != 0) {
        atomic_store_explicit(&g_running, 0, memory_order_release);
        xcn_set_cancel_hook(NULL);
        pthread_mutex_lock(&g_lock);
        g_state.phase = LT_FAILED;
        snprintf(g_state.err, sizeof(g_state.err), "Nao foi possivel iniciar a thread de login");
        g_state.runs++;
        g_state.seq++;
        pthread_mutex_unlock(&g_lock);
        return -1;
    }
    g_thread_valid = 1;
    return 0;
}

int lt_running(void) {
    return atomic_load_explicit(&g_running, memory_order_acquire) || xccp_slot_busy();
}

int lt_login_running(void) {
    return atomic_load_explicit(&g_running, memory_order_acquire);
}

void lt_cancel(void) {
    atomic_store_explicit(&g_cancel, 1, memory_order_release);
}

void lt_clear_cancel(void) {
    if (!lt_login_running())
        atomic_store_explicit(&g_cancel, 0, memory_order_release);
}

void lt_snapshot(lt_snap_t *out) {
    if (!out) return;
    pthread_mutex_lock(&g_lock);
    *out = g_state;
    pthread_mutex_unlock(&g_lock);
}

int lt_take_games(xa_title_t **games, int *count) {
    if (!games || !count) return 0;
    *games = NULL;
    *count = 0;
    pthread_mutex_lock(&g_lock);
    if (g_state.phase != LT_DONE || !g_games || g_game_count <= 0) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    xa_title_t *copy = (xa_title_t *)malloc((size_t)g_game_count * sizeof(*copy));
    if (!copy) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    memcpy(copy, g_games, (size_t)g_game_count * sizeof(*copy));
    *games = copy;
    *count = g_game_count;
    pthread_mutex_unlock(&g_lock);
    return 1;
}

int xc_usb_hold(int on) {
    (void)on;
    return 0; /* ArkOS owns its storage and networking through the kernel. */
}

void xc_time_log_rtc(void) {
    /* The Linux system clock is used; HTTPS Date may correct it as upstream expects. */
}
