#include <signal.h>
#include <errno.h>
#include "native_syscall.h"
#include "../../libc/9syscall/posixsignal.h"

/*
 * Keep OpenBSD's public wrappers.  Only the hidden syscall backends
 * change; the wire layout is checked rather than assumed.
 */
_Static_assert(sizeof(struct sigaction) == sizeof(P9Sigaction), "sigaction ABI");
_Static_assert(sizeof(sigset_t) == sizeof(unsigned int), "sigset ABI");
_Static_assert(__builtin_offsetof(struct sigaction, sa_handler) ==
    __builtin_offsetof(P9Sigaction, handler), "handler ABI");
_Static_assert(__builtin_offsetof(struct sigaction, sa_mask) ==
    __builtin_offsetof(P9Sigaction, mask), "mask ABI");
_Static_assert(__builtin_offsetof(struct sigaction, sa_flags) ==
    __builtin_offsetof(P9Sigaction, flags), "flags ABI");
_Static_assert(_NSIG == P9_NSIG + 1 && SIGKILL == P9_SIGKILL &&
    SIGSTOP == P9_SIGSTOP && SIGTHR == P9_SIGTHR, "signal numbers");
_Static_assert(SIG_BLOCK == P9_SIG_BLOCK && SIG_UNBLOCK == P9_SIG_UNBLOCK &&
    SIG_SETMASK == P9_SIG_SETMASK, "mask operations");
_Static_assert(SA_ONSTACK == P9_SA_ONSTACK && SA_RESTART == P9_SA_RESTART &&
    SA_RESETHAND == P9_SA_RESETHAND && SA_NOCLDSTOP == P9_SA_NOCLDSTOP &&
    SA_NODEFER == P9_SA_NODEFER && SA_NOCLDWAIT == P9_SA_NOCLDWAIT &&
    SA_SIGINFO == P9_SA_SIGINFO, "action flags");

__dso_hidden int
HIDDEN(sigaction)(int sig, const struct sigaction *act, struct sigaction *old)
{
    return (int)__lib10c_sysresult(P9_CALL(P9SIGACTION, sig, act, old, 0, 0));
}

__dso_hidden int
HIDDEN(sigprocmask)(int how, const sigset_t *set, sigset_t *old)
{
    return (int)__lib10c_sysresult(P9_CALL(P9SIGMASK, how, set, old, 0, 0));
}

int
sigpending(sigset_t *set)
{
    if (set == NULL) {
        errno = EFAULT;
        return -1;
    }
    return (int)__lib10c_sysresult(P9_CALL(P9SIGPENDING, set, 0, 0, 0, 0));
}
DEF_STRONG(sigpending);

/* Thread-directed delivery is outside Phase 3.1. */
__dso_hidden int
HIDDEN(thrkill)(pid_t tid, int sig, void *tcb)
{
    (void)tid; (void)sig; (void)tcb;
    errno = ENOSYS;
    return -1;
}
DEF_STRONG(thrkill);
