/* Phase 3.1: state and lifecycle only; no signal delivery yet. */
#include <sys/wait.h>
#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern char **environ;

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-signal: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); return 1; \
} } while (0)

static void
handler(int sig)
{
    (void)sig;
}

static int
checkmask(sigset_t expected)
{
    sigset_t current;

    return sigprocmask(SIG_SETMASK, NULL, &current) == 0 &&
        current == expected;
}

static int
checkaction(int sig, void (*fn)(int), sigset_t mask, int flags)
{
    struct sigaction a;

    return sigaction(sig, NULL, &a) == 0 && a.sa_handler == fn &&
        a.sa_mask == mask && a.sa_flags == flags;
}

static int
checkcontext(void)
{
    sigjmp_buf env;
    sigset_t mask = sigmask(SIGUSR1);

    if (sigsetjmp(env, 1) == 0) {
        if (sigprocmask(SIG_UNBLOCK, &mask, NULL) < 0)
            return 0;
        siglongjmp(env, 1);
    }
    return checkmask(mask);
}

int
main(int argc, char **argv)
{
    struct sigaction a = {0}, old;
    sigset_t mask, saved, pending, usr1 = sigmask(SIGUSR1);
    sigset_t usr2 = sigmask(SIGUSR2);
    char *next[] = { "posix-signal", "exec", NULL };
    pid_t child;
    int status;

    if (argc > 1 && strcmp(argv[1], "exec") == 0) {
        CHECK(checkmask(usr1));
        CHECK(checkaction(SIGUSR1, SIG_DFL, 0, 0));
        CHECK(checkaction(SIGUSR2, SIG_IGN, 0, 0));
        CHECK(sigpending(&pending) == 0 && pending == 0);
        puts("posix-signal: exec state PASS");
        return 0;
    }

    CHECK(sigprocmask(SIG_SETMASK, NULL, &saved) == 0);
    CHECK(checkaction(SIGUSR1, SIG_DFL, 0, 0));
    a.sa_handler = handler;
    a.sa_mask = usr2 | sigmask(SIGKILL) | sigmask(SIGSTOP);
    a.sa_flags = SA_RESTART | SA_NODEFER;
    CHECK(sigaction(SIGUSR1, &a, &old) == 0);
    CHECK(old.sa_handler == SIG_DFL);
    CHECK(checkaction(SIGUSR1, handler, usr2, a.sa_flags));
    a.sa_handler = SIG_IGN;
    a.sa_mask = 0;
    a.sa_flags = 0;
    CHECK(sigaction(SIGUSR2, &a, NULL) == 0);

    CHECK(sigaction(SIGKILL, &a, NULL) == -1 && errno == EINVAL);
    CHECK(sigaction(SIGSTOP, &a, NULL) == -1 && errno == EINVAL);
    CHECK(sigaction(0, &a, NULL) == -1 && errno == EINVAL);
    CHECK(sigaction(SIGTHR, &a, NULL) == -1 && errno == EINVAL);
    a.sa_flags = 0x40000000;
    CHECK(sigaction(SIGUSR2, &a, NULL) == -1 && errno == EINVAL);
    CHECK(checkaction(SIGUSR2, SIG_IGN, 0, 0));

    mask = usr1 | sigmask(SIGKILL) | sigmask(SIGSTOP) | sigmask(SIGTHR);
    CHECK(sigprocmask(SIG_SETMASK, &mask, NULL) == 0);
    CHECK(checkmask(usr1));
    CHECK(sigprocmask(-1, NULL, &mask) == 0 && mask == usr1);
    CHECK(sigprocmask(SIG_BLOCK, &usr2, &mask) == 0 && mask == usr1);
    CHECK(checkmask(usr1 | usr2));
    CHECK(sigprocmask(SIG_UNBLOCK, &usr2, NULL) == 0);
    CHECK(checkmask(usr1));
    CHECK(sigprocmask(-1, &usr2, NULL) == -1 && errno == EINVAL);
    CHECK(checkmask(usr1));
    CHECK(sigpending(&pending) == 0 && pending == 0);
    CHECK(checkcontext());

    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        CHECK(checkmask(usr1));
        CHECK(checkaction(SIGUSR1, handler, usr2, SA_RESTART | SA_NODEFER));
        CHECK(checkaction(SIGUSR2, SIG_IGN, 0, 0));
        CHECK(sigpending(&pending) == 0 && pending == 0);
        /* Failed exec must not reset state. */
        CHECK(execve("/p9-sig-no-exec-3-1", next, environ) == -1 &&
            errno == ENOENT);
        CHECK(checkmask(usr1));
        CHECK(checkaction(SIGUSR1, handler, usr2, SA_RESTART | SA_NODEFER));
        execve("/bin/posix-signal", next, environ);
        perror("posix-signal: exec");
        _exit(1);
    }

    CHECK(waitpid(-1, &status, 0) == child &&
        WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(checkaction(SIGUSR1, handler, usr2, SA_RESTART | SA_NODEFER));
    CHECK(checkmask(usr1));

    memset(&a, 0, sizeof(a));
    a.sa_handler = SIG_DFL;
    CHECK(sigaction(SIGUSR1, &a, NULL) == 0);
    CHECK(sigaction(SIGUSR2, &a, NULL) == 0);
    CHECK(sigprocmask(SIG_SETMASK, &saved, NULL) == 0);
    puts("posix-signal: PASS");
    return 0;
}
