#include <sys/types.h>
#include <sys/wait.h>
#include <errno.h>
#include <unistd.h>
#include "native_syscall.h"

/* RFORK flags from Plan 9 sys/include/libc.h. Do not import the
 * incompatible native libc public prototypes into the POSIX ABI. */
enum {
    P9_RFENVG = 1 << 1,
    P9_RFFDG = 1 << 2,
    P9_RFPROC = 1 << 4
};

/* w_fork.c owns the public fork symbol, atfork callbacks, and child TIB
 * update. This is its hidden single-threaded native backend. */
pid_t
HIDDEN(fork)(void)
{
    return (pid_t)__lib10c_sysresult(P9_CALL(RFORK,
        P9_RFPROC | P9_RFFDG | P9_RFENVG, 0, 0, 0, 0));
}

pid_t
waitpid(pid_t pid, int *status, int options)
{
    if (options & ~(WNOHANG | WUNTRACED)) {
        errno = EINVAL;
        return -1;
    }
    /* Native wait-any is sufficient for the initial ksh reaper.
     * No PID selection or group wait yet. WUNTRACED observes a
     * stopped child without consuming its native termination record. */
    if (pid != -1) {
        errno = ENOTSUP;
        return -1;
    }
    return (pid_t)__lib10c_sysresult(P9_CALL(P9WAITANY,
        status, options, 0, 0, 0));
}
DEF_STRONG(waitpid);

pid_t
getpgid(pid_t pid)
{
    return (pid_t)__lib10c_sysresult(P9_CALL(P9GETPGID, pid, 0, 0, 0, 0));
}
DEF_STRONG(getpgid);

pid_t
getpgrp(void)
{
    return getpgid(0);
}
DEF_STRONG(getpgrp);

int
setpgid(pid_t pid, pid_t pgid)
{
    return (int)__lib10c_sysresult(P9_CALL(P9SETPGID, pid, pgid, 0, 0, 0));
}
DEF_STRONG(setpgid);
