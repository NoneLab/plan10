#ifndef P9_POSIXSIGNAL_H
#define P9_POSIXSIGNAL_H

/*
 * Native POSIX compatibility ABI.  Signal numbers and mask bits match
 * lib10c (OpenBSD); this is not the native Note ABI or an OpenBSD syscall.
 * Keep the wire layout independent of either libc's public headers.
 */
enum {
    P9_NSIG = 32,
    P9_SIGINT = 2,
    P9_SIGQUIT = 3,
    P9_SIGKILL = 9,
    P9_SIGALRM = 14,
    P9_SIGURG = 16,
    P9_SIGSTOP = 17,
    P9_SIGTSTP = 18,
    P9_SIGCONT = 19,
    P9_SIGCHLD = 20,
    P9_SIGTTIN = 21,
    P9_SIGTTOU = 22,
    P9_SIGIO = 23,
    P9_SIGWINCH = 28,
    P9_SIGINFO = 29,
    P9_SIGTHR = 32,       /* reserved for the thread runtime */

    P9_SIG_DFL = 0,
    P9_SIG_IGN = 1,

    P9_SIG_BLOCK = 1,
    P9_SIG_UNBLOCK = 2,
    P9_SIG_SETMASK = 3,

    P9_WNOHANG = 1,
    P9_WUNTRACED = 2,

    P9_SA_ONSTACK = 0x01,
    P9_SA_RESTART = 0x02,
    P9_SA_RESETHAND = 0x04,
    P9_SA_NOCLDSTOP = 0x08,
    P9_SA_NODEFER = 0x10,
    P9_SA_NOCLDWAIT = 0x20,
    P9_SA_SIGINFO = 0x40,
    P9_SA_ALL = 0x7f,
};

#define P9_SIGBIT(n) (1U << ((n)-1))
#define P9_SIGUNMASKABLE (P9_SIGBIT(P9_SIGKILL) | P9_SIGBIT(P9_SIGSTOP) | P9_SIGBIT(P9_SIGTHR))

typedef struct P9Sigaction P9Sigaction;
struct P9Sigaction {
    unsigned long long handler;
    unsigned int mask;
    unsigned int flags;
};

#endif
