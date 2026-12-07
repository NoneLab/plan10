#include <errno.h>
#include <string.h>
#include "native_syscall.h"

/* Plan 9's ERRSTR exchanges the user's string with the kernel error.
 * Do not use stdio, malloc, or another error-translating wrapper here.
 * Unknown device/server-specific errors are deliberately mapped to EIO.
 */
static int
same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

/* namec() wraps errors as a quoted pathname followed by the original
 * error text. Match that boundary, not arbitrary substrings of errors. */
static int
matcherror(const char *msg, const char *err)
{
    size_t mlen, elen;

    if (same(msg, err))
        return 1;
    if (msg[0] != '\'')
        return 0;
    mlen = strlen(msg);
    elen = strlen(err);
    if (mlen < elen + 3 || msg[mlen - elen - 1] != ' ' ||
        msg[mlen - elen - 2] != '\'')
        return 0;
    return same(msg + mlen - elen, err);
}

long
__lib10c_sysresult(long result)
{
    static const struct {
        const char *message;
        int code;
    } errors[] = {
        { "fd out of range or not open", EBADF },
        { "inappropriate use of fd", EBADF },
        { "bad arg in system call", EINVAL },
        { "negative i/o offset", EINVAL },
        { "seek on a stream", ESPIPE },
        { "seek in directory", ESPIPE },
        { "permission denied", EACCES },
        { "POSIX priority permission denied", EPERM },
        { "POSIX priority operation not supported", ENOTSUP },
        { "mounted directory forbids creation", EACCES },
        { "exec header invalid", ENOEXEC },
        { "POSIX environment too large", E2BIG },
        { "POSIX argument list too large", E2BIG },
        { "file does not exist", ENOENT },
        { "does not exist", ENOENT },
        { "file already exists", EEXIST },
        { "not a directory", ENOTDIR },
        { "file is a directory", EISDIR },
        { "interrupted", EINTR },
        { "no living children", ECHILD },
        { "POSIX no such process", ESRCH },
        { "POSIX child already execed", EACCES },
        { "POSIX signal permission denied", EPERM },
        { "POSIX signal operation not supported", ENOTSUP },
        { "POSIX not a terminal", ENOTTY },
        { "POSIX terminal unavailable", ENOTTY },
        { "POSIX terminal operation not supported", ENOTSUP },
        { "POSIX background terminal read", EIO },
        { "POSIX terminal drain timed out", ETIMEDOUT },
        { "no free file descriptors", EMFILE },
        { "virtual memory allocation failed", ENOMEM },
        { "segments overlap", EEXIST },
        { "vm requires uniprocessor NX support", ENOTSUP },
        { "kernel allocate failed", ENOMEM },
        { "i/o on hungup channel", EPIPE },
        { "connection timed out", ETIMEDOUT },
        { "connection refused", ECONNREFUSED },
        { "per-descriptor close-on-exec not supported", ENOTSUP },
        { "directory entry not found", ENOENT },
        { "access permission denied", EACCES },
        { "walk -- in a non-directory", ENOTDIR },
        { "create -- in a non-directory", ENOTDIR },
        { "create -- file exists", EEXIST },
        { "file system read only", EROFS },
        { "file system full", ENOSPC },
        { "remove -- directory not empty", ENOTEMPTY },
        { "name too long", ENAMETOOLONG },
        { "read/write -- offset negative", EINVAL },
    };
    char msg[256] = { 0 };
    unsigned int i;

    if (result >= 0)
        return result;
    errno = EIO;
    if (P9_CALL(ERRSTR, msg, sizeof(msg), 0, 0, 0) < 0)
        return -1;
    msg[sizeof(msg) - 1] = '\0';
    for (i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        if (matcherror(msg, errors[i].message)) {
            errno = errors[i].code;
            break;
        }
    }
    /* Restore the native error string after mapping it. ERRSTR swaps. */
    (void)P9_CALL(ERRSTR, msg, sizeof(msg), 0, 0, 0);
    return -1;
}
