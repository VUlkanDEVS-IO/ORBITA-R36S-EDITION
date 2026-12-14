#ifndef ORBITA_XC_STORE_H
#define ORBITA_XC_STORE_H

#include <stddef.h>
#include "xc_store_syscalls.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    STORE_OK = 0,
    STORE_FAILED_BEFORE_COMMIT,
    STORE_COMMITTED_DURABILITY_UNCERTAIN,
    STORE_INVALID_DATA
} store_result_t;

/*
 * Persist data using a same-directory temporary file and atomic rename.
 * STORE_COMMITTED_DURABILITY_UNCERTAIN means rename succeeded, but syncing
 * the parent directory failed: the new file may already be visible.
 */
store_result_t xc_store_save(const char *name, const void *buf, size_t n);

/* Explicit dependency-injection entry point for deterministic unit tests. */
store_result_t xc_store_save_with_syscalls(
    const char *name,
    const void *buf,
    size_t n,
    const store_syscalls_t *syscalls);

#ifdef __cplusplus
}
#endif

#endif /* ORBITA_XC_STORE_H */
