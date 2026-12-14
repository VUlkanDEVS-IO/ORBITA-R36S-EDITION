#ifndef ORBITA_XC_STORE_SYSCALLS_H
#define ORBITA_XC_STORE_SYSCALLS_H

#include <stddef.h>
#include <sys/types.h>
#include <sys/stat.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Narrow POSIX syscall seam for xc_store_save().
 * open_fn has a fixed mode argument so test doubles do not need varargs.
 * For calls without a creation mode, pass mode=0.
 */
typedef struct store_syscalls {
    int     (*open_fn)(const char *path, int flags, mode_t mode);
    ssize_t (*write_fn)(int fd, const void *buf, size_t count);
    ssize_t (*read_fn)(int fd, void *buf, size_t count);
    int     (*fstat_fn)(int fd, struct stat *st);
    int     (*fsync_fn)(int fd);
    int     (*close_fn)(int fd);
    int     (*rename_fn)(const char *old_path, const char *new_path);
    int     (*unlink_fn)(const char *path);
} store_syscalls_t;

/* Immutable production implementation backed by POSIX calls. */
const store_syscalls_t *xc_store_syscalls_default(void);

/* Returns nonzero only when every operation required by the store is set. */
int xc_store_syscalls_valid(const store_syscalls_t *syscalls);

#ifdef __cplusplus
}
#endif

#endif /* ORBITA_XC_STORE_SYSCALLS_H */
