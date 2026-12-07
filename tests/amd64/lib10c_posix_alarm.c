/* One-shot alarm, native independence and lifecycle (Phase 3.4). */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "../../sys/src/libc/9syscall/sys.h"
#include "../../sys/src/libc/amd64/syscall.h"

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-alarm: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); return 1; \
} } while (0)

static volatile sig_atomic_t signals, notes, badnote;

static void
onalarm(int sig)
{
    if (sig == SIGALRM)
        ++signals;
}

/* Exercise the unchanged Native Note ABI using the raw native calls,
 * without linking the incompatible legacy libc prototypes. */
static void
onnote(void *regs, char *msg)
{
    (void)regs;
    if (msg[0] != 'a' || msg[1] != 'l' || msg[2] != 'a' ||
        msg[3] != 'r' || msg[4] != 'm' || msg[5] != 0)
        badnote = 1;
    ++notes;
    (void)p9_syscall5(NOTED, 0, 0, 0, 0, 0); /* NCONT */
    _exit(127);
}

static int
action(void (*handler)(int))
{
    struct sigaction a = {0};
    a.sa_handler = handler;
    return sigaction(SIGALRM, &a, NULL);
}

static int
waitcount(volatile sig_atomic_t *count, int expected)
{
    struct timespec start, now;
    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0)
        return -1;
    while (*count < expected) {
        if (clock_gettime(CLOCK_MONOTONIC, &now) < 0 ||
            now.tv_sec - start.tv_sec >= 5)
            return -1;
    }
    return 0;
}

int
main(int argc, char **argv)
{
    sigset_t block = sigmask(SIGALRM), empty = 0, pending, saved;
    pid_t child;
    int status;
    unsigned int left;

    if (argc > 1 && strcmp(argv[1], "exec") == 0) {
        /* The parent armed a long alarm before exec. */
        left = alarm(0);
        CHECK(left > 0 && left <= 30);
        CHECK(action(onalarm) == 0);
        CHECK(alarm(1) == 0);
        CHECK(sigsuspend(&empty) == -1 && errno == EINTR);
        CHECK(signals == 1);
        puts("posix-alarm: exec state PASS");
        return 0;
    }

    CHECK(sigprocmask(SIG_SETMASK, &empty, &saved) == 0);
    CHECK(action(onalarm) == 0);
    CHECK(alarm(0) == 0);
    CHECK(alarm(4) == 0);
    left = alarm(2);
    CHECK(left > 0 && left <= 4);
    left = alarm(0);
    CHECK(left > 0 && left <= 2 && alarm(0) == 0);
    CHECK(alarm(0xffffffffU) == 0);
    CHECK(alarm(0) > 0);

    /* A blocked expiration remains pending even after timer cancellation. */
    CHECK(sigprocmask(SIG_BLOCK, &block, NULL) == 0);
    CHECK(alarm(1) == 0);
    CHECK(sleep(2) == 0 && signals == 0);
    CHECK(sigpending(&pending) == 0 && (pending & block));
    CHECK(alarm(0) == 0);
    CHECK(sigsuspend(&empty) == -1 && errno == EINTR && signals == 1);
    CHECK(sigprocmask(SIG_SETMASK, NULL, &pending) == 0 && pending == block);
    CHECK(sigprocmask(SIG_SETMASK, &empty, NULL) == 0);

    /* Both timer types must coexist and go to distinct handlers. */
    CHECK(p9_syscall5(NOTIFY, (unsigned long)onnote, 0, 0, 0, 0) == 0);
    CHECK(alarm(1) == 0);
    CHECK(p9_syscall5(ALARM, 200, 0, 0, 0, 0) == 0);
    CHECK(waitcount(&notes, 1) == 0 && !badnote);
    CHECK(waitcount(&signals, 2) == 0 && notes == 1);
    CHECK(p9_syscall5(NOTIFY, 0, 0, 0, 0, 0) == 0);
    CHECK(alarm(0) == 0);

    /* An armed timer is not inherited, even though the mask/action are. */
    CHECK(alarm(30) == 0);
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        if (alarm(0) != 0)
            _exit(1);
        alarm(30); /* exit must remove this reservation */
        _exit(0);
    }
    CHECK(waitpid(-1, &status, 0) == child && WIFEXITED(status) &&
        WEXITSTATUS(status) == 0);
    CHECK(alarm(0) > 0);

    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        char *next[] = { "posix-alarm", "exec", NULL };
        char *env[] = { NULL };
        if (sigprocmask(SIG_BLOCK, &block, NULL) != 0)
            _exit(1);
        alarm(30);
        execve("/bin/posix-alarm", next, env);
        _exit(1);
    }
    CHECK(waitpid(-1, &status, 0) == child && WIFEXITED(status) &&
        WEXITSTATUS(status) == 0);

    /* Default action is reported as real signal termination. */
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        if (action(SIG_DFL) != 0)
            _exit(1);
        alarm(1);
        sigsuspend(&empty);
        _exit(1);
    }
    CHECK(waitpid(-1, &status, 0) == child && WIFSIGNALED(status) &&
        WTERMSIG(status) == SIGALRM);

    CHECK(action(SIG_IGN) == 0);
    CHECK(alarm(1) == 0);
    CHECK(sleep(2) == 0 && signals == 2);
    CHECK(alarm(0) == 0);
    CHECK(sigprocmask(SIG_SETMASK, &saved, NULL) == 0);
    puts("posix-alarm: PASS");
    return 0;
}
