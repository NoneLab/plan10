#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <unistd.h>
#include "native_syscall.h"

/* Native modes are not the OpenBSD O_* constants. */
enum {
    P9_OTRUNC = 16,
    P9_FD_CLOEXEC = 1,
    P9_FD_DIRECTORY = 2
};

mode_t
umask(mode_t mask)
{
    return (mode_t)__lib10c_sysresult(P9_CALL(P9UMASK, mask & 0777,
        0, 0, 0, 0));
}
DEF_STRONG(umask);

/* Public open is still supplied by OpenBSD w_open.c.
 * Never use ordinary Plan 9 CREATE for POSIX O_CREAT on an existing file:
 * native CREATE unconditionally truncates existing files. */
int
HIDDEN(open)(const char *path, int flags, ...)
{
    const int supported = O_ACCMODE | O_CREAT | O_EXCL | O_TRUNC |
        O_CLOEXEC | O_NOFOLLOW | O_NOCTTY | O_DIRECTORY;
    int mode = flags & O_ACCMODE;
    int fd, i, fdflags = 0;
    mode_t perm = 0;

    if (mode == O_ACCMODE) {
        errno = EINVAL;
        return -1;
    }
    if (flags & ~supported) {
        /* O_APPEND needs atomic append semantics; do not fake it. */
        errno = ENOTSUP;
        return -1;
    }
    if ((flags & O_DIRECTORY) &&
        ((flags & (O_CREAT | O_TRUNC)) || mode != O_RDONLY)) {
        errno = EINVAL;
        return -1;
    }
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        perm = (mode_t)va_arg(ap, int);
        va_end(ap);
        perm &= 0777; /* kernel applies the current process umask */
    }
    if (flags & O_TRUNC)
        mode |= P9_OTRUNC;
    if (flags & O_CLOEXEC)
        fdflags |= P9_FD_CLOEXEC;
    if (flags & O_DIRECTORY)
        fdflags |= P9_FD_DIRECTORY;

    if ((flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL))
        return (int)__lib10c_sysresult(P9_CALL(P9OPEN, path,
            mode, 1, perm, fdflags));

    /* A competing create may win between OPEN and CREATE. Retry OPEN,
     * never a nonexclusive native CREATE, so data cannot be truncated
     * unless O_TRUNC was explicitly requested. */
    for (i = 0; ; ++i) {
        fd = (int)__lib10c_sysresult(P9_CALL(P9OPEN, path, mode, 0, 0, fdflags));
        if (fd >= 0)
            break;
        if (!(flags & O_CREAT) || errno != ENOENT)
            return -1;
        fd = (int)__lib10c_sysresult(P9_CALL(P9OPEN, path,
            mode, 1, perm, fdflags));
        if (fd >= 0)
            break;
        if (errno != EEXIST || i == 7)
            return -1;
    }

    return fd;
}

int
unlink(const char *path)
{
    return (int)__lib10c_sysresult(P9_CALL(P9UNLINK, path, 0, 0, 0, 0));
}
DEF_STRONG(unlink);

ssize_t
readlink(const char *path, char *buf, size_t len)
{
    struct stat st;
    (void)buf;
    (void)len;
    /* Native namespace has no symlink object type. */
    if (stat(path, &st) == -1)
        return -1;
    errno = EINVAL;
    return -1;
}
DEF_STRONG(readlink);

/* The native system name is published by devcons, independent of mounts. */
int
gethostname(char *name, size_t len)
{
    int fd, saved;
    size_t n = 0;
    if (!name || len == 0) {
        errno = EINVAL;
        return -1;
    }
    fd = (int)__lib10c_sysresult(P9_CALL(OPEN, "#c/sysname", 0, 0, 0, 0));
    if (fd < 0)
        return -1;
    while (n < len - 1) {
        ssize_t got = read(fd, name + n, len - 1 - n);
        if (got < 0)
            goto fail;
        if (got == 0)
            break;
        n += got;
    }
    if (n == len - 1) {
        char extra;
        ssize_t got = read(fd, &extra, 1);
        if (got < 0)
            goto fail;
        if (got > 0) {
            errno = ENAMETOOLONG;
            goto fail;
        }
    }
    name[n] = '\0';
    return close(fd);
fail:
    saved = errno;
    name[n] = '\0';
    (void)close(fd);
    errno = saved;
    return -1;
}
DEF_STRONG(gethostname);
