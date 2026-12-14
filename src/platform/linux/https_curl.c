#define _POSIX_C_SOURCE 200809L
#include "https.h"
#include "xc_port.h"

#include <curl/curl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/random.h>

typedef struct {
    char *data;
    size_t size;
    size_t capacity;
    size_t limit;
    int too_big;
} curl_sink_t;

static pthread_once_t g_curl_once = PTHREAD_ONCE_INIT;
static CURLcode g_curl_init = CURLE_FAILED_INIT;

static void curl_global_once(void) {
    g_curl_init = curl_global_init(CURL_GLOBAL_DEFAULT);
}

static void set_error(xc_err_t *e, int code, const char *message) {
    if (!e) return;
    e->code = code;
    e->tls = 0;
    snprintf(e->msg, sizeof(e->msg), "%s", message ? message : "HTTPS error");
}

static size_t receive_body(char *ptr, size_t size, size_t nmemb, void *userdata) {
    curl_sink_t *sink = (curl_sink_t *)userdata;
    if (size && nmemb > SIZE_MAX / size) return 0;
    size_t n = size * nmemb;
    if (n > sink->limit - sink->size) {
        sink->too_big = 1;
        return 0;
    }
    if (sink->size + n + 1 > sink->capacity) {
        size_t next = sink->capacity ? sink->capacity : 4096;
        while (next < sink->size + n + 1) {
            if (next > SIZE_MAX / 2) return 0;
            next *= 2;
        }
        char *p = (char *)realloc(sink->data, next);
        if (!p) return 0;
        sink->data = p;
        sink->capacity = next;
    }
    memcpy(sink->data + sink->size, ptr, n);
    sink->size += n;
    sink->data[sink->size] = '\0';
    return n;
}

static struct curl_slist *build_headers(const char *raw) {
    struct curl_slist *headers = NULL;
    int has_connection = 0;
    const char *p = raw;
    while (p && *p) {
        const char *end = strstr(p, "\r\n");
        size_t n = end ? (size_t)(end - p) : strlen(p);
        if (!n) break;
        char *line = (char *)malloc(n + 1);
        if (!line) {
            curl_slist_free_all(headers);
            return NULL;
        }
        memcpy(line, p, n);
        line[n] = '\0';
        if (!strncasecmp(line, "Connection:", 11)) has_connection = 1;
        struct curl_slist *next = curl_slist_append(headers, line);
        free(line);
        if (!next) {
            curl_slist_free_all(headers);
            return NULL;
        }
        headers = next;
        if (!end) break;
        p = end + 2;
    }
    if (!has_connection) {
        struct curl_slist *next = curl_slist_append(headers, "Connection: close");
        if (!next) {
            curl_slist_free_all(headers);
            return NULL;
        }
        headers = next;
    }
    return headers;
}

int https_init(xc_err_t *e) {
    pthread_once(&g_curl_once, curl_global_once);
    if (g_curl_init != CURLE_OK) {
        set_error(e, HTTPS_EINIT, "libcurl initialization failed");
        return HTTPS_EINIT;
    }
    if (e) {
        e->code = HTTPS_OK;
        e->tls = 0;
        e->msg[0] = '\0';
    }
    return HTTPS_OK;
}

int https_request(const char *step, const char *method, const char *host,
                  const char *path, const char *headers, const char *body,
                  size_t body_len, size_t max_body, https_resp_t *response,
                  xc_err_t *e) {
    (void)step;
    if (!method || !host || !*host || !path || !response || !max_body) {
        set_error(e, HTTPS_EPROTO, "invalid HTTPS request");
        return HTTPS_EPROTO;
    }
    memset(response, 0, sizeof(*response));
    int init_rc = https_init(e);
    if (init_rc != HTTPS_OK) return init_rc;

    char url[768];
    int url_len = snprintf(url, sizeof(url), "https://%s%s", host, path);
    if (url_len < 0 || (size_t)url_len >= sizeof(url)) {
        set_error(e, HTTPS_EPROTO, "HTTPS URL too long");
        return HTTPS_EPROTO;
    }

    CURL *curl = curl_easy_init();
    if (!curl) {
        set_error(e, HTTPS_EINIT, "cannot create curl handle");
        return HTTPS_EINIT;
    }
    struct curl_slist *list = build_headers(headers);
    if (headers && *headers && !list) {
        curl_easy_cleanup(curl);
        set_error(e, HTTPS_EINIT, "cannot allocate HTTP headers");
        return HTTPS_EINIT;
    }

    curl_sink_t sink = {0};
    sink.limit = max_body;
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive_body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 40L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
#endif
    if (body || body_len) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body ? body : "");
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)body_len);
    }

    CURLcode rc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(list);
    curl_easy_cleanup(curl);

    if (sink.too_big) {
        free(sink.data);
        set_error(e, HTTPS_ETOOBIG, "HTTPS response exceeded configured limit");
        return HTTPS_ETOOBIG;
    }
    if (rc != CURLE_OK) {
        free(sink.data);
        if (rc == CURLE_OPERATION_TIMEDOUT) {
            set_error(e, HTTPS_ETIMEOUT, "HTTPS request timed out");
            return HTTPS_ETIMEOUT;
        }
        if (rc == CURLE_PEER_FAILED_VERIFICATION || rc == CURLE_SSL_CACERT ||
            rc == CURLE_SSL_CONNECT_ERROR) {
            set_error(e, HTTPS_ECERT, curl_easy_strerror(rc));
            return HTTPS_ECERT;
        }
        set_error(e, HTTPS_ETCP, curl_easy_strerror(rc));
        return HTTPS_ETCP;
    }
    if (!sink.data) {
        sink.data = (char *)calloc(1, 1);
        if (!sink.data) {
            set_error(e, HTTPS_EINIT, "cannot allocate empty response");
            return HTTPS_EINIT;
        }
    }
    response->status = (int)status;
    response->body = sink.data;
    response->len = sink.size;
    if (e) {
        e->code = HTTPS_OK;
        e->tls = 0;
        e->msg[0] = '\0';
    }
    return HTTPS_OK;
}

void https_free(https_resp_t *response) {
    if (!response) return;
    if (response->body) {
        volatile char *p = response->body;
        size_t n = response->len;
        while (n--) *p++ = 0;
        free(response->body);
    }
    memset(response, 0, sizeof(*response));
}

int https_random(unsigned char *out, size_t n) {
    if (!out && n) return -1;
    size_t off = 0;
    while (off < n) {
        ssize_t got = getrandom(out + off, n - off, 0);
        if (got < 0 && errno == EINTR) continue;
        if (got < 0) break;
        off += (size_t)got;
    }
    if (off < n) {
        int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd < 0) return -1;
        while (off < n) {
            ssize_t got = read(fd, out + off, n - off);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) {
                close(fd);
                return -1;
            }
            off += (size_t)got;
        }
        close(fd);
    }
    return 0;
}

int https_probe(const char *host, xc_err_t *e) {
    https_resp_t r;
    int rc = https_request("probe", "GET", host, "/", NULL, NULL, 0, 8192, &r, e);
    if (rc != HTTPS_OK) return rc;
    int good = r.status >= 200 && r.status < 500;
    https_free(&r);
    return good ? HTTPS_OK : HTTPS_EHTTP;
}

/* The R36S first port keeps the original blocking state machine. Persistent
 * and non-blocking sessions are intentionally disabled until the SDL/WebRTC
 * thread handoff is integrated. A NULL connection makes xc_session.c use
 * the same verified blocking HTTPS request path as the original engine. */
struct https_conn { char host[128]; };

https_conn_t *https_conn_new(const char *host) {
    (void)host;
    return NULL;
}
void https_conn_free(https_conn_t *c) { free(c); }
const char *https_conn_host(const https_conn_t *c) { return c ? c->host : NULL; }
int https_conn_is_open(const https_conn_t *c) { (void)c; return 0; }
int https_conn_busy(const https_conn_t *c) { (void)c; return 0; }
int https_conn_request(https_conn_t *c, const char *step, const char *method,
                       const char *path, const char *headers, const char *body,
                       size_t body_len, size_t max_body, https_resp_t *r, xc_err_t *e) {
    if (!c) return HTTPS_EINIT;
    return https_request(step, method, c->host, path, headers, body, body_len, max_body, r, e);
}
int https_conn_start(https_conn_t *c, const char *step, const char *method,
                     const char *path, const char *headers, const char *body,
                     size_t body_len, size_t max_body, xc_err_t *e) {
    (void)c; (void)step; (void)method; (void)path; (void)headers;
    (void)body; (void)body_len; (void)max_body;
    set_error(e, HTTPS_ENEEDCPU, "R36S port uses blocking HTTPS worker");
    return HTTPS_ENEEDCPU;
}
int https_conn_poll(https_conn_t *c, https_resp_t *r, xc_err_t *e) {
    (void)c; (void)r;
    set_error(e, HTTPS_ENEEDCPU, "R36S port uses blocking HTTPS worker");
    return HTTPS_ENEEDCPU;
}
void https_conn_abort(https_conn_t *c) { (void)c; }
void https_conn_get_stats(const https_conn_t *c, https_conn_stats_t *stats) {
    (void)c;
    if (stats) memset(stats, 0, sizeof(*stats));
}
