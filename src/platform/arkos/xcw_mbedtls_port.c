/*
 * ORBITA-ARKOS — mbedTLS platform callbacks for the upstream WebRTC stack.
 *
 * The original ORBITA Xenon/host port provides these MBEDTLS_TIMING_ALT
 * callbacks in deps/webrtc-xenon/port/ports_xc.c. The ArkOS port keeps the
 * same deadline semantics and uses xcw_now_ms(), backed by CLOCK_MONOTONIC.
 *
 * The weak gmtime_r adapter is intentionally overridable by the original
 * login/session implementation, which provides its strong platform hook.
 */
#include "xcw_port.h"

#include <time.h>

#include "mbedtls/entropy.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/timing.h"

unsigned long mbedtls_timing_get_timer(struct mbedtls_timing_hr_time *val,
                                       int reset) {
    const uint64_t now = xcw_now_ms();
    if (reset) {
        val->start_ms = now;
        return 0;
    }
    return (unsigned long)(now - val->start_ms);
}

void mbedtls_timing_set_delay(void *data, uint32_t int_ms, uint32_t fin_ms) {
    mbedtls_timing_delay_context *ctx = (mbedtls_timing_delay_context *)data;
    ctx->int_ms = int_ms;
    ctx->fin_ms = fin_ms;
    if (fin_ms != 0) {
        (void)mbedtls_timing_get_timer(&ctx->timer, 1);
    }
}

int mbedtls_timing_get_delay(void *data) {
    mbedtls_timing_delay_context *ctx = (mbedtls_timing_delay_context *)data;
    if (ctx->fin_ms == 0) {
        return -1;
    }

    const unsigned long elapsed = mbedtls_timing_get_timer(&ctx->timer, 0);
    if (elapsed >= ctx->fin_ms) return 2;
    if (elapsed >= ctx->int_ms) return 1;
    return 0;
}

uint32_t mbedtls_timing_get_final_delay(
    const mbedtls_timing_delay_context *data) {
    return data->fin_ms;
}

/*
 * The login/session target contains the upstream strong implementation.
 * Keep a weak fallback in the shared WebRTC platform archive so standalone
 * WebRTC link checks and any consumer without login/session still resolve it.
 */

/*
 * mbedTLS hardware entropy hook. It is kept in this final platform archive so
 * the static linker sees the provider after the mbedTLS archives that require
 * it. xcw_random uses getrandom(2) and /dev/urandom, and aborts closed if both
 * kernel CSPRNG paths fail; it never substitutes a predictable PRNG.
 */
int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len,
                          size_t *olen) {
    (void)data;
    if (output == NULL || olen == NULL) {
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    }
    xcw_random(output, len);
    *olen = len;
    return 0;
}

__attribute__((weak))
struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *tt,
                                     struct tm *tm_buf) {
    if (tt == NULL || tm_buf == NULL) return NULL;
    const time_t t = (time_t)*tt;
    return gmtime_r(&t, tm_buf);
}
