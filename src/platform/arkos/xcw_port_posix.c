/*
 * ORBITA-ARKOS — POSIX/Linux implementation of the upstream xcw_port.h API.
 *
 * The socket/clock/IPv4 adapter is based on the POSIX host adapter distributed
 * with Ruanzinh/orbita (GPL-3.0), rewritten for the ArkOS runtime:
 *   upstream: app/h264play/hosttest/webrtc/xc_udp_posix.c
 *
 * This version removes test-only packet-loss injection and uses getrandom(2)
 * with /dev/urandom fallback. UDP operations are non-blocking. The WebRTC
 * engine owns these handles from its network thread; a mutex also protects
 * close/open against accidental cross-thread descriptor reuse.
 */
#define _GNU_SOURCE
#include "xcw_port.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#define ORBITA_UDP_SLOTS 8

static pthread_mutex_t g_udp_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_udp_fds[ORBITA_UDP_SLOTS];
static pthread_once_t g_udp_once = PTHREAD_ONCE_INIT;

static void init_udp_slots(void) {
    for (int i = 0; i < ORBITA_UDP_SLOTS; ++i) g_udp_fds[i] = -1;
}

static int valid_handle(int h) {
    return h >= 1 && h <= ORBITA_UDP_SLOTS;
}

int xcw_udp_open(uint16_t port, uint16_t *bound_port) {
    if (!bound_port) return -1;
    pthread_once(&g_udp_once, init_udp_slots);

    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;

    int rcvbuf = 2 * 1024 * 1024;
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        close(fd);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }

    socklen_t addr_len = sizeof(addr);
    if (getsockname(fd, (struct sockaddr *)&addr, &addr_len) < 0) {
        close(fd);
        return -1;
    }

    int handle = -1;
    pthread_mutex_lock(&g_udp_lock);
    for (int i = 0; i < ORBITA_UDP_SLOTS; ++i) {
        if (g_udp_fds[i] < 0) {
            g_udp_fds[i] = fd;
            handle = i + 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_udp_lock);

    if (handle < 0) {
        close(fd);
        return -1;
    }

    *bound_port = ntohs(addr.sin_port);
    return handle;
}

void xcw_udp_close(int h) {
    if (!valid_handle(h)) return;
    pthread_once(&g_udp_once, init_udp_slots);
    pthread_mutex_lock(&g_udp_lock);
    int fd = g_udp_fds[h - 1];
    g_udp_fds[h - 1] = -1;
    if (fd >= 0) close(fd);
    pthread_mutex_unlock(&g_udp_lock);
}

int xcw_udp_send(int h, uint32_t ip, uint16_t port, const void *buf, int len) {
    if (!valid_handle(h) || !buf || len < 0) return -1;
    pthread_once(&g_udp_once, init_udp_slots);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(ip);

    pthread_mutex_lock(&g_udp_lock);
    int fd = g_udp_fds[h - 1];
    ssize_t sent = fd < 0 ? -1 :
        sendto(fd, buf, (size_t)len, MSG_DONTWAIT,
               (struct sockaddr *)&addr, sizeof(addr));
    pthread_mutex_unlock(&g_udp_lock);

    if (sent < 0 || sent != len) return -1;
    return (int)sent;
}

int xcw_udp_recv(int h, uint32_t *ip, uint16_t *port, void *buf, int cap) {
    if (!valid_handle(h) || !ip || !port || !buf || cap <= 0) return -1;
    pthread_once(&g_udp_once, init_udp_slots);

    struct sockaddr_in addr;
    struct iovec iov = { .iov_base = buf, .iov_len = (size_t)cap };
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_name = &addr;
    msg.msg_namelen = sizeof(addr);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    pthread_mutex_lock(&g_udp_lock);
    int fd = g_udp_fds[h - 1];
    ssize_t received = fd < 0 ? -1 : recvmsg(fd, &msg, MSG_DONTWAIT | MSG_TRUNC);
    int saved_errno = errno;
    pthread_mutex_unlock(&g_udp_lock);

    if (received < 0) {
        return (saved_errno == EAGAIN || saved_errno == EWOULDBLOCK) ? 0 : -1;
    }
    if ((msg.msg_flags & MSG_TRUNC) || received > cap) return -1;

    *ip = ntohl(addr.sin_addr.s_addr);
    *port = ntohs(addr.sin_port);
    return (int)received;
}

static int route_interface(char *name, size_t cap) {
    FILE *f = fopen("/proc/net/route", "r");
    if (!f) return -1;

    char line[512];
    (void)fgets(line, sizeof(line), f); /* header */
    int found = -1;
    while (fgets(line, sizeof(line), f)) {
        char iface[64], destination[32];
        unsigned long gateway = 0, flags = 0;
        if (sscanf(line, "%63s %31s %lx %lx", iface, destination, &gateway, &flags) != 4)
            continue;
        if (strcmp(destination, "00000000") == 0 && (flags & 1ul)) {
            snprintf(name, cap, "%s", iface);
            found = 0;
            break;
        }
    }
    fclose(f);
    return found;
}

int xcw_local_ipv4(uint32_t *ip) {
    if (!ip) return -1;

    char preferred[64] = {0};
    (void)route_interface(preferred, sizeof(preferred));

    struct ifaddrs *ifas = NULL;
    if (getifaddrs(&ifas) != 0) return -1;

    int have_fallback = 0;
    uint32_t fallback = 0;
    int rc = -1;
    for (struct ifaddrs *ifa = ifas; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
        if (!(ifa->ifa_flags & IFF_UP) || (ifa->ifa_flags & IFF_LOOPBACK)) continue;

        uint32_t candidate = ntohl(((struct sockaddr_in *)ifa->ifa_addr)->sin_addr.s_addr);
        if (!have_fallback) {
            fallback = candidate;
            have_fallback = 1;
        }
        if (preferred[0] && strcmp(preferred, ifa->ifa_name) != 0) continue;
        *ip = candidate;
        rc = 0;
        break;
    }

    if (rc != 0 && have_fallback) {
        *ip = fallback;
        rc = 0;
    }
    freeifaddrs(ifas);
    return rc;
}

int xcw_resolve(const char *host, uint32_t *ip) {
    if (!host || !*host || !ip) return -1;

    struct in_addr literal;
    if (inet_aton(host, &literal)) {
        *ip = ntohl(literal.s_addr);
        return 0;
    }

    struct addrinfo hints;
    struct addrinfo *result = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, NULL, &hints, &result) != 0 || !result) return -1;

    *ip = ntohl(((struct sockaddr_in *)result->ai_addr)->sin_addr.s_addr);
    freeaddrinfo(result);
    return 0;
}

uint64_t xcw_now_us(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

uint64_t xcw_now_ms(void) { return xcw_now_us() / 1000u; }

void xcw_idle(int ms) {
    if (ms <= 0) return;
    struct timespec req = { ms / 1000, (long)(ms % 1000) * 1000000L };
    while (nanosleep(&req, &req) < 0 && errno == EINTR) {}
}

void xcw_random(void *buf, size_t n) {
    if (!buf && n) abort();
    unsigned char *out = (unsigned char *)buf;
    size_t done = 0;

    while (done < n) {
        ssize_t r = getrandom(out + done, n - done, 0);
        if (r > 0) { done += (size_t)r; continue; }
        if (r < 0 && errno == EINTR) continue;
        break;
    }
    if (done == n) return;

    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) abort();
    while (done < n) {
        ssize_t r = read(fd, out + done, n - done);
        if (r > 0) { done += (size_t)r; continue; }
        if (r < 0 && errno == EINTR) continue;
        close(fd);
        abort(); /* fail closed: never fall back to a predictable PRNG */
    }
    close(fd);
}

void xcw_log(const char *line) {
    fprintf(stderr, "[ORBITA-ARKOS][webrtc] %s\n", line ? line : "");
}


/* mbedTLS hardware entropy hook enabled by the pinned green-nx patch.
 * Fill the entire request from the Linux kernel CSPRNG or fail closed. */
int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len, size_t *olen) {
    (void)data;
    if (!output || !olen) return -1;
    size_t done = 0;
    while (done < len) {
        ssize_t r = getrandom(output + done, len - done, 0);
        if (r > 0) {
            done += (size_t)r;
            continue;
        }
        if (r < 0 && errno == EINTR) continue;
        *olen = done;
        return -1;
    }
    *olen = done;
    return 0;
}
