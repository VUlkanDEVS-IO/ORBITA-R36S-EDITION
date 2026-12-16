#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "xc_port.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int (*g_cancel_hook)(void);
static long long g_time_offset;
static int g_time_known = -1;
static unsigned g_log_writes, g_log_fails, g_log_worst_us;

uint64_t xcn_now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}
uint64_t xcn_now_ms(void) { return xcn_now_us() / 1000u; }
void xcn_sleep_ms(int ms) {
    if (ms <= 0) return;
    struct timespec req = { ms / 1000, (long)(ms % 1000) * 1000000L };
    while (nanosleep(&req, &req) && errno == EINTR) {}
}
void xcn_set_cancel_hook(int (*fn)(void)) { g_cancel_hook = fn; }
int xcn_cancelled(void) { return g_cancel_hook ? g_cancel_hook() : 0; }

void xc_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("[ORBITA] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

static int wait_fd(int fd, short events, int timeout_ms) {
    struct pollfd p = { fd, events, 0 };
    for (;;) {
        int r = poll(&p, 1, timeout_ms);
        if (r < 0 && errno == EINTR) continue;
        if (r == 0) return XCN_ETIMEOUT;
        if (r < 0) return XCN_EIO;
        if (p.revents & (POLLERR | POLLNVAL)) return XCN_EIO;
        if (p.revents & (events | POLLHUP)) return 0;
    }
}
int xcn_resolve(const char *host, uint32_t *ip, int timeout_ms) {
    (void)timeout_ms; /* getaddrinfo uses the configured ArkOS resolver. */
    if (!host || !ip || xcn_cancelled()) return XCN_EDNS;
    struct in_addr a;
    if (inet_aton(host, &a)) { *ip = ntohl(a.s_addr); return 0; }
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) return XCN_EDNS;
    *ip = ntohl(((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr);
    freeaddrinfo(res);
    return 0;
}
int xcn_connect_start(uint32_t ip, int port, int *h) {
    if (!h || port < 1 || port > 65535 || xcn_cancelled()) return XCN_ECONN;
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return XCN_ECONN;
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) { close(fd); return XCN_ECONN; }
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    sa.sin_addr.s_addr = htonl(ip);
    int r = connect(fd, (struct sockaddr *)&sa, sizeof(sa));
    if (r < 0 && errno != EINPROGRESS) { close(fd); return XCN_ECONN; }
    *h = fd;
    return 0;
}
int xcn_connect_poll(int h) {
    struct pollfd p = { h, POLLOUT, 0 };
    int r;
    do { r = poll(&p, 1, 0); } while (r < 0 && errno == EINTR);
    if (r == 0) return XCN_EAGAIN;
    if (r < 0 || (p.revents & (POLLERR | POLLHUP | POLLNVAL))) return XCN_ECONN;
    int err = 0; socklen_t n = sizeof(err);
    if (getsockopt(h, SOL_SOCKET, SO_ERROR, &err, &n) || err) return XCN_ECONN;
    return 0;
}
int xcn_connect(uint32_t ip, int port, int timeout_ms, int *h) {
    int r = xcn_connect_start(ip, port, h);
    if (r) return r;
    r = wait_fd(*h, POLLOUT, timeout_ms);
    if (r == 0) r = xcn_connect_poll(*h);
    if (r) { close(*h); *h = -1; }
    return r;
}
int xcn_send(int h, const uint8_t *b, size_t n, int timeout_ms) {
    size_t off = 0;
    uint64_t deadline = xcn_now_ms() + (uint64_t)(timeout_ms > 0 ? timeout_ms : 0);
    while (off < n) {
        if (xcn_cancelled()) return XCN_ECANCEL;
        int left = timeout_ms < 0 ? -1 : (xcn_now_ms() >= deadline ? 0 : (int)(deadline - xcn_now_ms()));
        int r = wait_fd(h, POLLOUT, left);
        if (r) return r;
        ssize_t w = send(h, b + off, n - off, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) continue;
        if (w <= 0) return XCN_EIO;
        off += (size_t)w;
    }
    return (int)off;
}
int xcn_recv(int h, uint8_t *b, size_t n, int timeout_ms) {
    if (xcn_cancelled()) return XCN_ECANCEL;
    int r = wait_fd(h, POLLIN, timeout_ms);
    if (r) return r;
    ssize_t got = recv(h, b, n, MSG_DONTWAIT);
    if (got == 0) return 0;
    if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return XCN_ETIMEOUT;
    return got < 0 ? XCN_EIO : (int)got;
}
void xcn_close(int h) { if (h >= 0) close(h); }
int xcn_try_send(int h, const uint8_t *b, size_t n) {
    ssize_t r = send(h, b, n, MSG_NOSIGNAL | MSG_DONTWAIT);
    if (r < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : XCN_EIO;
    return (int)r;
}
int xcn_try_recv(int h, uint8_t *b, size_t n) {
    ssize_t r = recv(h, b, n, MSG_DONTWAIT);
    if (r < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? XCN_EAGAIN : XCN_EIO;
    return (int)r;
}
void xcn_close_nb(int h) { xcn_close(h); }

long long xc_time_floor(void) {
#ifdef ORBITA_BUILD_EPOCH
    return ORBITA_BUILD_EPOCH;
#else
    return 1767225600LL;
#endif
}
long long xc_time_now(void) {
    if (g_time_known < 0) g_time_known = getenv("ORBITA_TIME_UNKNOWN") ? 0 : 1;
    return g_time_known ? (long long)time(NULL) + g_time_offset : -1;
}
void xc_time_set(long long unix_now, const char *source) {
    g_time_offset = unix_now - (long long)time(NULL);
    g_time_known = 1;
    xc_log("clock synchronized from %s", source ? source : "authenticated server date");
}

static const char *data_root(void) {
    const char *p = getenv("ORBITA_DATA_DIR");
    if (p && *p) return p;
    const char *home = getenv("HOME");
    return home && *home ? NULL : "/tmp/orbita-data";
}
static int mkdir_tree(const char *path) {
    char tmp[1024];
    size_t n = strlen(path);
    if (!n || n >= sizeof(tmp)) return -1;
    memcpy(tmp, path, n + 1);
    for (char *p = tmp + 1; *p; p++) if (*p == '/') {
        *p = 0; if (mkdir(tmp, 0700) && errno != EEXIST) return -1; *p = '/';
    }
    return mkdir(tmp, 0700) && errno != EEXIST ? -1 : 0;
}
static int make_path(char *out, size_t cap, const char *name, int parent) {
    /* Keep the existing ORBITA refresh token as the single source of truth.
       The original Xbox login API calls it TOKEN.TXT; ArkOS stores the same
       token at ~/.config/orbita/auth/refresh-token.dat. */
    if (name && strcmp(name, "TOKEN.TXT") == 0)
        name = "auth/refresh-token.dat";
    if (!name || !*name || name[0] == '/' || strstr(name, "..")) return -1;
    const char *root = data_root();
    char fallback[512];
    if (!root) {
        snprintf(fallback, sizeof(fallback), "%s/.config/orbita", getenv("HOME"));
        root = fallback;
    }
    if (mkdir_tree(root)) return -1;
    int n = snprintf(out, cap, "%s/%s", root, name);
    if (n < 0 || (size_t)n >= cap) return -1;
    if (parent) {
        char *slash = strrchr(out, '/');
        if (slash) { *slash = 0; int r = mkdir_tree(out); *slash = '/'; if (r) return -1; }
    }
    return 0;
}
int xc_store_load(const char *name, void *buf, size_t cap) {
    char path[1024]; if (make_path(path, sizeof(path), name, 0)) return -1;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return -1;
    ssize_t n = read(fd, buf, cap); close(fd);
    return n < 0 ? -1 : (int)n;
}
int xc_store_save(const char *name, const void *buf, size_t n) {
    char path[1024], tmp[1100];
    if (make_path(path, sizeof(path), name, 1)) return -1;
    snprintf(tmp, sizeof(tmp), "%s.tmp.%ld", path, (long)getpid());
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    const uint8_t *p = buf; size_t off = 0;
    while (off < n) {
        ssize_t w = write(fd, p + off, n - off);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { close(fd); unlink(tmp); return -1; }
        off += (size_t)w;
    }
    int sync_ok = fsync(fd) == 0;
    int close_ok = close(fd) == 0;
    int ok = sync_ok && close_ok && rename(tmp, path) == 0;
    if (!ok) { unlink(tmp); return -1; }
    return 0;
}
int xc_store_remove(const char *name) {
    char path[1024]; if (make_path(path, sizeof(path), name, 0)) return -1;
    return unlink(path);
}
int xc_store_append(const char *name, const char *old_name, const void *buf, size_t n, size_t cap) {
    char path[1024]; if (make_path(path, sizeof(path), name, 1)) return -1;
    struct stat st;
    if (!stat(path, &st) && (size_t)st.st_size + n > cap) {
        if (old_name) { char old[1024]; if (!make_path(old, sizeof(old), old_name, 1)) rename(path, old); }
        else unlink(path);
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    const uint8_t *p = buf; size_t off = 0;
    while (off < n) { ssize_t w = write(fd, p + off, n - off); if (w < 0 && errno == EINTR) continue; if (w <= 0) { close(fd); return -1; } off += (size_t)w; }
    close(fd); return 0;
}
int xc_store_writable(void) {
    static const char probe[] = "ok";
    if (xc_store_save(".write-test", probe, sizeof(probe)) != 0) return 0;
    xc_store_remove(".write-test");
    return 1;
}

size_t xc_seed_material(uint8_t *out, size_t cap) {
    size_t off = 0;
    while (off < cap) {
        ssize_t n = getrandom(out + off, cap - off, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) break;
        off += (size_t)n;
    }
    if (off < cap) {
        int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd >= 0) { while (off < cap) { ssize_t n = read(fd, out + off, cap - off); if (n <= 0) break; off += (size_t)n; } close(fd); }
    }
    return off;
}
int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len, size_t *olen) {
    (void)data; size_t n = xc_seed_material(output, len); *olen = n; return n == len ? 0 : -1;
}
int xc_netlog_prepare(const char *version) {
    char line[160]; int n = snprintf(line, sizeof(line), "\n--- ORBITA %s ---\n", version ? version : "unknown");
    return xc_store_append("NETLOG.TXT", "NETLOG.OLD", line, (size_t)n, 256 * 1024);
}
int xc_netlog_ready(void) { return xc_store_writable(); }
int xc_netlog_write(const char *text, size_t n) {
    uint64_t t = xcn_now_us(); int r = xc_store_append("NETLOG.TXT", "NETLOG.OLD", text, n, 256 * 1024);
    unsigned us = (unsigned)(xcn_now_us() - t); if (us > g_log_worst_us) g_log_worst_us = us;
    if (r) g_log_fails++; else g_log_writes++; return r;
}
void xc_netlog_stats(unsigned *writes, unsigned *fails, unsigned *worst_us) {
    if (writes) *writes = g_log_writes; if (fails) *fails = g_log_fails; if (worst_us) *worst_us = g_log_worst_us;
}
void xc_log_uart_drain(void) {}
