#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <syslog.h>
#include "native_syscall.h"

/* In Phase 1 the cancellation entry points forward to the same native
 * operations. No pthread cancellation is provided until TLS/thread bring-up.
 * hidden/unistd.h maps read/write/close to their _cancel entry points.
 */
ssize_t
HIDDEN(read)(int fd, void *buf, size_t count)
{
    if (count > (size_t)LONG_MAX) {
        errno = EINVAL;
        return -1;
    }
    return __lib10c_sysresult(P9_CALL(PREAD, fd, buf, count, -1L, 0));
}

ssize_t
read(int fd, void *buf, size_t count)
{
    return HIDDEN(read)(fd, buf, count);
}
DEF_CANCEL(read);

ssize_t
HIDDEN(write)(int fd, const void *buf, size_t count)
{
    if (count > (size_t)LONG_MAX) {
        errno = EINVAL;
        return -1;
    }
    return __lib10c_sysresult(P9_CALL(PWRITE, fd, buf, count, -1L, 0));
}

ssize_t
write(int fd, const void *buf, size_t count)
{
    return HIDDEN(write)(fd, buf, count);
}
DEF_CANCEL(write);

int
HIDDEN(close)(int fd)
{
    return (int)__lib10c_sysresult(P9_CALL(CLOSE, fd, 0, 0, 0, 0));
}

int
close(int fd)
{
    return HIDDEN(close)(fd);
}
DEF_CANCEL(close);

off_t
lseek(int fd, off_t offset, int whence)
{
    long long result;

    if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END) {
        errno = EINVAL;
        return (off_t)-1;
    }
    /* Plan 9 AMD64: result pointer, fd, full 64-bit offset, reserved, whence. */
    if (__lib10c_sysresult(P9_CALL(SEEK, &result, fd, offset, 0, whence)) < 0)
        return (off_t)-1;
    return (off_t)result;
}
DEF_STRONG(lseek);

int
sendsyslog(const char *buf, size_t len, int flags)
{
    /* There is no syslog daemon transport yet. LOG_CONS enables a best-effort
     * diagnostic fallback to stderr, not a full OpenBSD logging service.
     */
    if (!(flags & LOG_CONS)) {
        errno = ENOSYS;
        return -1;
    }
    while (len != 0) {
        size_t chunk = len > (size_t)LONG_MAX ? (size_t)LONG_MAX : len;
        ssize_t n = HIDDEN(write)(STDERR_FILENO, buf, chunk);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0) {
            errno = EIO;
            return -1;
        }
        buf += n;
        len -= (size_t)n;
    }
    return 0;
}
DEF_STRONG(sendsyslog);

/* Existing Plan 9 operations, exposed through the lib10c ABI. */
int
chdir(const char *path)
{
    return (int)__lib10c_sysresult(P9_CALL(CHDIR, path, 0, 0, 0, 0));
}
DEF_STRONG(chdir);

int
access(const char *path, int mode)
{
    if (mode & ~(R_OK | W_OK | X_OK)) {
        errno = EINVAL;
        return -1;
    }
    return (int)__lib10c_sysresult(P9_CALL(P9ACCESS, path, mode, 0, 0, 0));
}
DEF_STRONG(access);

int
dup(int fd)
{
    return (int)__lib10c_sysresult(P9_CALL(P9DUPFD, fd, 0, 0, 0, 0));
}
DEF_STRONG(dup);

int
dup2(int oldfd, int newfd)
{
    if (oldfd < 0 || newfd < 0) {
        errno = EBADF;
        return -1;
    }
    return (int)__lib10c_sysresult(P9_CALL(P9DUPFD, oldfd, newfd, 1, 0, 0));
}
DEF_STRONG(dup2);

int
pipe(int fd[2])
{
    /* Plan 9 pipes are bidirectional. The ordinary POSIX read/write pattern
     * works, but direction enforcement requires a separate FD layer. */
    return (int)__lib10c_sysresult(P9_CALL(PIPE, fd, 0, 0, 0, 0));
}
DEF_STRONG(pipe);

char *
getcwd(char *buf, size_t size)
{
    char *out = buf;
    size_t cap = size;
    long n;
    int saved;

    if (buf != NULL && size == 0) {
        errno = EINVAL;
        return NULL;
    }
    if (out == NULL) {
        if (cap == 0) {
            n = __lib10c_sysresult(P9_CALL(P9GETCWD, 0, 0, 0, 0, 0));
            if (n < 0)
                return NULL;
            cap = (size_t)n;
        }
        out = malloc(cap);
        if (out == NULL)
            return NULL;
    }
    n = __lib10c_sysresult(P9_CALL(P9GETCWD, out, cap, 0, 0, 0));
    if (n >= 0 && (size_t)n <= cap)
        return out;
    saved = n < 0 ? errno : ERANGE;
    if (buf == NULL)
        free(out);
    errno = saved;
    return NULL;
}
DEF_STRONG(getcwd);

size_t
confstr(int name, char *buf, size_t len)
{
    static const char path[] = "/bin";
    size_t n;

    if (name != _CS_PATH) {
        errno = EINVAL;
        return 0;
    }
    if (len != 0) {
        n = len - 1 < sizeof(path) - 1 ? len - 1 : sizeof(path) - 1;
        memcpy(buf, path, n);
        buf[n] = '\0';
    }
    return sizeof(path);
}
