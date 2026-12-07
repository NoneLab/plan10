#include <signal.h>
#include <errno.h>
#include <unistd.h>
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

/*
 * The kernel enters this function using the normal AMD64 calling ABI.
 * A returning handler restores the interrupted context by sigreturn.
 * A siglongjmp may abandon the frame; no kernel-side frame stack remains.
 */
static __attribute__((noreturn)) void
sigtrampoline(int sig, void (*handler)(int), void *frame)
{
    handler(sig);
    (void)P9_CALL(P9SIGRETURN, frame, 0, 0, 0, 0);
    _exit(127); /* a successful sigreturn never returns here */
}

__dso_hidden int
HIDDEN(sigaction)(int sig, const struct sigaction *act, struct sigaction *old)
{
    return (int)__lib10c_sysresult(P9_CALL(P9SIGACTION, sig, act, old, sigtrampoline, 0));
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

int
kill(pid_t pid, int sig)
{
    return (int)__lib10c_sysresult(P9_CALL(P9KILL, pid, sig, 0, 0, 0));
}
DEF_STRONG(kill);

int
killpg(pid_t pgid, int sig)
{
    return (int)__lib10c_sysresult(P9_CALL(P9KILLPG, pgid, sig, 0, 0, 0));
}
DEF_WEAK(killpg);

/* OpenBSD raise() uses thrkill(0, sig, NULL) for the calling thread.
 * The current runtime is single-threaded; other targets are unsupported. */
__dso_hidden int
HIDDEN(thrkill)(pid_t tid, int sig, void *tcb)
{
    if(tid != 0 || tcb != NULL){
        errno = ENOTSUP;
        return -1;
    }
    return kill(getpid(), sig);
}
DEF_STRONG(thrkill);

__dso_hidden int
HIDDEN(sigsuspend)(const sigset_t *set)
{
    return (int)__lib10c_sysresult(P9_CALL(P9SIGSUSPEND, set, 0, 0, 0, 0));
}

/* POSIX seconds; the native ALARM syscall still uses milliseconds. */
_Static_assert(SIGALRM == P9_SIGALRM, "SIGALRM number");

unsigned int
HIDDEN(alarm)(unsigned int seconds)
{
    return (unsigned int)__lib10c_sysresult(
        P9_CALL(P9ALARM, seconds, 0, 0, 0, 0));
}
DEF_WEAK(alarm);
