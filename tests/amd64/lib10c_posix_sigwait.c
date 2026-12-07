/* SIGCHLD, sigsuspend, wait status and wait restart (Phase 3.3). */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-sigwait: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); return 1; \
} } while (0)

static volatile sig_atomic_t childcalls, usercalls, badmask;
static sigset_t expectedmask;

static void
onchild(int sig)
{
    if (sig == SIGCHLD)
        ++childcalls;
}

static void
onuser(int sig)
{
    sigset_t mask;
    if (sig != SIGUSR1 || sigprocmask(SIG_SETMASK, NULL, &mask) < 0 ||
        (mask & expectedmask) != expectedmask)
        badmask = 1;
    ++usercalls;
}

static int
action(int sig, void (*handler)(int), int flags)
{
    struct sigaction a = {0};
    a.sa_handler = handler;
    a.sa_flags = flags;
    return sigaction(sig, &a, NULL);
}

int
main(void)
{
    sigset_t saved, mask, temporary = 0, pending;
    pid_t child, parent = getpid(), ret;
    int status;

    CHECK(sigprocmask(SIG_SETMASK, NULL, &saved) == 0);
    CHECK(sigprocmask(SIG_SETMASK, &temporary, NULL) == 0);

    /* An already-pending signal cannot be lost during mask exchange. */
    CHECK(action(SIGUSR1, onuser, SA_RESTART) == 0);
    mask = sigmask(SIGUSR1) | sigmask(SIGUSR2);
    CHECK(sigprocmask(SIG_SETMASK, &mask, NULL) == 0);
    expectedmask = sigmask(SIGUSR1);
    CHECK(raise(SIGUSR1) == 0 && usercalls == 0);
    CHECK(sigpending(&pending) == 0 && (pending & sigmask(SIGUSR1)));
    CHECK(sigsuspend(&temporary) == -1 && errno == EINTR);
    CHECK(usercalls == 1 && !badmask);
    CHECK(sigprocmask(SIG_SETMASK, NULL, &pending) == 0 && pending == mask);

    /* Child exit with SIGCHLD blocked; no race between a handler and wait. */
    CHECK(action(SIGCHLD, onchild, SA_NOCLDSTOP) == 0);
    mask = sigmask(SIGCHLD);
    CHECK(sigprocmask(SIG_SETMASK, &mask, NULL) == 0);
    child = fork();
    CHECK(child >= 0);
    if (child == 0)
        _exit(37);
    CHECK(sigsuspend(&temporary) == -1 && errno == EINTR);
    CHECK(childcalls == 1);
    CHECK(sigprocmask(SIG_SETMASK, NULL, &pending) == 0 && pending == mask);
    CHECK(waitpid(-1, &status, 0) == child &&
        WIFEXITED(status) && WEXITSTATUS(status) == 37);
    CHECK(action(SIGCHLD, SIG_DFL, 0) == 0);
    CHECK(sigprocmask(SIG_SETMASK, &temporary, NULL) == 0);

    /* Native wait text remains; POSIX wait recognizes actual termination. */
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        sleep(3);
        _exit(0);
    }
    CHECK(kill(child, SIGKILL) == 0);
    CHECK(waitpid(-1, &status, 0) == child &&
        WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);

    /* A nonrestartable wait is EINTR; a restartable wait consumes exactly
     * one record after the handler. Child exits as a bounded fallback. */
    for (int restart = 0; restart <= 1; ++restart) {
        CHECK(action(SIGUSR1, onuser, restart ? SA_RESTART : 0) == 0);
        usercalls = 0;
        child = fork();
        CHECK(child >= 0);
        if (child == 0) {
            sleep(1);
            if (kill(parent, SIGUSR1) < 0)
                _exit(99);
            sleep(1);
            _exit(23);
        }
        ret = waitpid(-1, &status, 0);
        if (!restart) {
            CHECK(ret == -1 && errno == EINTR);
            ret = waitpid(-1, &status, 0);
        }
        CHECK(ret == child && WIFEXITED(status) && WEXITSTATUS(status) == 23);
        CHECK(usercalls == 1 && !badmask);
    }

    /* Explicit ignore (not the default ignore disposition) auto-reaps. */
    CHECK(action(SIGCHLD, SIG_IGN, 0) == 0);
    child = fork();
    CHECK(child >= 0);
    if (child == 0)
        _exit(0);
    CHECK(waitpid(-1, &status, 0) == -1 && errno == ECHILD);

    /* NOCLDWAIT still permits a caught SIGCHLD, but retains no record. */
    CHECK(action(SIGCHLD, onchild, SA_NOCLDWAIT | SA_RESTART) == 0);
    childcalls = 0;
    child = fork();
    CHECK(child >= 0);
    if (child == 0)
        _exit(0);
    CHECK(waitpid(-1, &status, 0) == -1 && errno == ECHILD);
    CHECK(childcalls == 1);
    CHECK(action(SIGCHLD, SIG_DFL, 0) == 0);
    CHECK(action(SIGUSR1, SIG_DFL, 0) == 0);
    CHECK(sigprocmask(SIG_SETMASK, &saved, NULL) == 0);
    puts("posix-sigwait: PASS");
    return 0;
}
