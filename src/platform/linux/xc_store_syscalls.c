#define _POSIX_C_SOURCE 200809L
#include "xc_store_syscalls.h"

#include <fcntl.h>
#include <unistd.h>

static int posix_open(const char *path, int flags, mode_t mode) {
    return open(path, flags, mode);
}

static ssize_t posix_write(int fd, const void *buf, size_t count) {
    return write(fd, buf, count);
}

static ssize_t posix_read(int fd, void *buf, size_t count) {
    return read(fd, buf, count);
}

static int posix_fstat(int fd, struct stat *st) {
    return fstat(fd, st);
}

static int posix_fsync(int fd) {
    return fsync(fd);
}

static int posix_close(int fd) {
    return close(fd);
}

static int posix_rename(const char *old_path, const char *new_path) {
    return rename(old_path, new_path);
}

static int posix_unlink(const char *path) {
    return unlink(path);
}

static const store_syscalls_t g_posix_store_syscalls = {
    posix_open,
    posix_write,
    posix_read,
    posix_fstat,
    posix_fsync,
    posix_close,
    posix_rename,
    posix_unlink
};

const store_syscalls_t *xc_store_syscalls_default(void) {
    return &g_posix_store_syscalls;
}

int xc_store_syscalls_valid(const store_syscalls_t *syscalls) {
    return syscalls &&
        syscalls->open_fn &&
        syscalls->write_fn &&
        syscalls->read_fn &&
        syscalls->fstat_fn &&
        syscalls->fsync_fn &&
        syscalls->close_fn &&
        syscalls->rename_fn &&
        syscalls->unlink_fn;
}
