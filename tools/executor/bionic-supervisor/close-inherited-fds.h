#ifndef CODEX_CLOSE_INHERITED_FDS_H
#define CODEX_CLOSE_INHERITED_FDS_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <unistd.h>

struct codex_fd_entry {
    uint64_t inode;
    int64_t offset;
    unsigned short size;
    unsigned char type;
    char name[];
};

/* Use in a standalone owner or a fork child with a private descriptor table.
 * Raw directory reads avoid libc allocation/locks between fork and exec.
 * Listing actual FDs also finds descriptors above a lowered RLIMIT_NOFILE. */
static int close_inherited_fds(const int *keep, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (keep[i] < 3) { errno = EINVAL; return -1; }
        for (size_t j = 0; j < i; ++j)
            if (keep[i] == keep[j]) { errno = EINVAL; return -1; }
    }
    int directory = open("/proc/self/fd", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory < 0) return -1;

    _Alignas(struct codex_fd_entry) unsigned char entries[4096];
    const size_t name_offset = offsetof(struct codex_fd_entry, name);
    int error = 0;
    for (;;) {
        long bytes = syscall(SYS_getdents64, directory, entries, sizeof(entries));
        if (!bytes) break;
        if (bytes < 0) {
            if (errno == EINTR) continue;
            error = errno;
            break;
        }
        for (size_t pos = 0; pos < (size_t)bytes;) {
            const struct codex_fd_entry *entry = (const void *)(entries + pos);
            if ((size_t)bytes - pos <= name_offset || entry->size <= name_offset ||
                    entry->size > (size_t)bytes - pos || entry->size % _Alignof(struct codex_fd_entry)) {
                error = EIO;
                goto done;
            }
            pos += entry->size;
            if (entry->name[0] == '.') continue;
            int fd = 0;
            size_t i = 0, capacity = entry->size - name_offset;
            for (; i < capacity && entry->name[i]; ++i) {
                int digit = entry->name[i] - '0';
                if (digit < 0 || digit > 9 || fd > (INT_MAX - digit) / 10) {
                    error = EIO;
                    goto done;
                }
                fd = fd * 10 + digit;
            }
            if (!i || i == capacity) { error = EIO; goto done; }
            if (fd < 3 || fd == directory) continue;
            size_t preserved = 0;
            while (preserved < count && keep[preserved] != fd) ++preserved;
            if (preserved == count && close(fd) < 0 && errno != EINTR) {
                error = errno;
                goto done;
            }
        }
    }
done:
    if (close(directory) < 0 && errno != EINTR && !error) error = errno;
    if (error) { errno = error; return -1; }
    return 0;
}
#endif
