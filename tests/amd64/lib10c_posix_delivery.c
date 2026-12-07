/* Phase 3.2: real delivery, nesting and interruption in the guest. */
#include <sys/wait.h>
#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../../sys/src/libc/9syscall/sys.h"

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-delivery: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); return 1; \
} } while (0)

static volatile sig_atomic_t calls, seen, nested, failed;
static sigjmp_buf jumpbuf;

static void
handler(int sig)
{
    sigset_t mask;

    calls++;
    seen = sig;
    if (sigprocmask(SIG_SETMASK, NULL, &mask) < 0 ||
        !sigismember(&mask, SIGUSR1) || !sigismember(&mask, SIGUSR2))
        failed = 1;
    /* Signal return must restore the interrupted SIMD state. */
    __asm__ volatile("pxor %%xmm0, %%xmm0" ::: "xmm0");
}

static void
nesthandler(int sig)
{
    sigset_t mask;

    calls++;
    if (sigprocmask(SIG_SETMASK, NULL, &mask) < 0 ||
        sigismember(&mask, sig))
        failed = 1;
    if (!nested) {
        nested = 1;
        if (raise(sig) < 0)
            failed = 1;
        nested = 2;
    }
}

static void
jumphandler(int sig)
{
    (void)sig;
    siglongjmp(jumpbuf, 1);
}

static int
sethandler(void (*fn)(int), int flags, sigset_t mask)
{
    struct sigaction a = {0};
    a.sa_handler = fn;
    a.sa_mask = mask;
    a.sa_flags = flags;
    return sigaction(SIGUSR1, &a, NULL);
}

/* Raw syscall sequence: no intervening C call may clobber XMM0. */
static int
checkfp(pid_t pid)
{
    uint64_t before[2] = {UINT64_C(0x1122334455667788),
        UINT64_C(0x99aabbccddeeff00)};
    uint64_t after[2];
    unsigned long target = (unsigned long)pid;
    long result;

    __asm__ volatile(
        "movdqu %[before], %%xmm0\n\t"
        "subq $48, %%rsp\n\t"
        "movq %[pid], 8(%%rsp)\n\t"
        "movq %[sig], 16(%%rsp)\n\t"
        "movq $0, 24(%%rsp)\n\t"
        "movq $0, 32(%%rsp)\n\t"
        "movq $0, 40(%%rsp)\n\t"
        "movq %[nr], %%rax\n\t"
        "int $0x40\n\t"
        "addq $48, %%rsp\n\t"
        "movdqu %%xmm0, %[after]"
        : "=&a"(result), [after] "=m"(after)
        : [before] "m"(before), [pid] "r"(target),
          [sig] "i"(SIGUSR1), [nr] "i"(P9KILL)
        : "xmm0", "cc", "memory");
    return result == 0 && memcmp(before, after, sizeof(before)) == 0;
}

int
main(void)
{
    sigset_t mask, pending, saved;
    struct sigaction a;
    pid_t pid = getpid(), child;
    int fds[2], status;
    char byte = 'x';

    CHECK(sigprocmask(SIG_SETMASK, NULL, &saved) == 0);
    CHECK(sigprocmask(SIG_SETMASK, &(sigset_t){0}, NULL) == 0);
    CHECK(kill(pid, 0) == 0);
    CHECK(kill(0x7fffffff, 0) == -1 && errno == ESRCH);
    CHECK(kill(pid, -1) == -1 && errno == EINVAL);
    CHECK(kill(pid, SIGSTOP) == -1 && errno == ENOTSUP);
    CHECK(sethandler(handler, SA_SIGINFO, 0) == -1 && errno == ENOTSUP);
    CHECK(sethandler(handler, 0, sigmask(SIGUSR2)) == 0);

    CHECK(raise(SIGUSR1) == 0 && calls == 1 && seen == SIGUSR1 && !failed);
    CHECK(checkfp(pid) && calls == 2 && !failed);
    CHECK(sigprocmask(SIG_SETMASK, NULL, &mask) == 0 && mask == 0);

    mask = sigmask(SIGUSR1);
    CHECK(sigprocmask(SIG_BLOCK, &mask, NULL) == 0);
    CHECK(raise(SIGUSR1) == 0 && raise(SIGUSR1) == 0 && calls == 2);
    CHECK(sigpending(&pending) == 0 && pending == mask);
    CHECK(sigprocmask(SIG_UNBLOCK, &mask, NULL) == 0 && calls == 3);
    CHECK(sigpending(&pending) == 0 && pending == 0 && !failed);

    CHECK(sethandler(handler, SA_RESETHAND, sigmask(SIGUSR2)) == 0);
    CHECK(raise(SIGUSR1) == 0 && calls == 4);
    CHECK(sigaction(SIGUSR1, NULL, &a) == 0 && a.sa_handler == SIG_DFL);
    CHECK(sethandler(nesthandler, SA_NODEFER, 0) == 0);
    CHECK(raise(SIGUSR1) == 0 && calls == 6 && nested == 2 && !failed);
    CHECK(sigprocmask(SIG_SETMASK, NULL, &mask) == 0 && mask == 0);

    CHECK(sethandler(jumphandler, 0, 0) == 0);
    if (sigsetjmp(jumpbuf, 1) == 0) {
        CHECK(raise(SIGUSR1) == 0);
        CHECK(0); /* handler must jump out */
    }
    CHECK(sigprocmask(SIG_SETMASK, NULL, &mask) == 0 && mask == 0);
    CHECK(sethandler(handler, 0, sigmask(SIGUSR2)) == 0);
    CHECK(raise(SIGUSR1) == 0 && calls == 7 && !failed);

    /* Cross-process pending signal; blocked signals must not interrupt
     * a pipe read. Child observes it after a handshake and unblocks. */
    CHECK(sigprocmask(SIG_BLOCK, &(sigset_t){sigmask(SIGUSR1)}, NULL) == 0);
    CHECK(pipe(fds) == 0);
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        CHECK(close(fds[1]) == 0);
        CHECK(read(fds[0], &byte, 1) == 1);
        CHECK(sigpending(&pending) == 0 && pending == sigmask(SIGUSR1));
        CHECK(calls == 7);
        CHECK(sigprocmask(SIG_UNBLOCK, &(sigset_t){sigmask(SIGUSR1)}, NULL) == 0);
        CHECK(calls == 8 && !failed);
        _exit(0);
    }
    CHECK(close(fds[0]) == 0);
    CHECK(kill(child, SIGUSR1) == 0);
    CHECK(write(fds[1], &byte, 1) == 1);
    CHECK(close(fds[1]) == 0);
    CHECK(waitpid(-1, &status, 0) == child && WIFEXITED(status) &&
        WEXITSTATUS(status) == 0);
    CHECK(sigprocmask(SIG_UNBLOCK, &(sigset_t){sigmask(SIGUSR1)}, NULL) == 0);
    CHECK(calls == 7);

    /* Wake a process blocked in native pipe read. The later byte is a
     * bounded fallback, so a missed wakeup cannot hang this test. */
    CHECK(pipe(fds) == 0);
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        close(fds[0]);
        sleep(1);
        CHECK(kill(pid, SIGUSR1) == 0);
        sleep(1);
        CHECK(write(fds[1], &byte, 1) == 1);
        _exit(0);
    }
    CHECK(close(fds[1]) == 0);
    CHECK(read(fds[0], &byte, 1) == -1 && errno == EINTR);
    CHECK(calls == 8 && !failed);
    CHECK(waitpid(-1, &status, 0) == child && WIFEXITED(status) &&
        WEXITSTATUS(status) == 0);
    CHECK(close(fds[0]) == 0);

    /* Default termination now carries an integer signal status. */
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        sleep(3);
        _exit(0);
    }
    CHECK(kill(child, SIGKILL) == 0);
    CHECK(waitpid(-1, &status, 0) == child && WIFSIGNALED(status) &&
        WTERMSIG(status) == SIGKILL);

    CHECK(sethandler(SIG_IGN, 0, 0) == 0);
    CHECK(raise(SIGUSR1) == 0 && calls == 8);
    CHECK(sethandler(SIG_DFL, 0, 0) == 0);
    CHECK(sigprocmask(SIG_SETMASK, &saved, NULL) == 0);
    puts("posix-delivery: PASS");
    return 0;
}
