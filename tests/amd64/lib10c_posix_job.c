#include <sys/wait.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-job: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); goto fail; \
} } while (0)

static pid_t
pollwait(int *status, int options)
{
    pid_t pid;

    for (int i = 0; i < 5; i++) {
        pid = waitpid(-1, status, options | WNOHANG);
        if (pid != 0)
            return pid;
        sleep(1);
    }
    errno = ETIMEDOUT;
    return -1;
}

int
main(void)
{
    pid_t child = -1, got;
    int status;
    sigset_t mask;

    for (int i = 0; i < 2; i++) {
        child = fork();
        CHECK(child >= 0);
        if (child == 0) {
            if (setpgid(0, 0) < 0)
                _exit(1);
            sigemptyset(&mask);
            sigaddset(&mask, SIGCONT);
            if (sigprocmask(SIG_BLOCK, &mask, NULL) < 0)
                _exit(2);
            if (raise(SIGSTOP) < 0)
                _exit(3);
            _exit(42);
        }
        CHECK(setpgid(child, child) == 0);
        got = pollwait(&status, WUNTRACED);
        CHECK(got == child && WIFSTOPPED(status) && WSTOPSIG(status) == SIGSTOP);
        CHECK(waitpid(-1, &status, WUNTRACED | WNOHANG) == 0);
        CHECK(waitpid(-1, &status, WNOHANG) == 0);
        CHECK(killpg(child, i == 0 ? SIGCONT : SIGKILL) == 0);
        got = pollwait(&status, 0);
        CHECK(got == child);
        child = -1;
        if (i == 0)
            CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 42);
        else
            CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
    }
    CHECK(waitpid(-1, &status, WNOHANG) == -1 && errno == ECHILD);
    puts("posix-job: PASS");
    return 0;
fail:
    if (child > 0)
        kill(child, SIGKILL);
    return 1;
}
