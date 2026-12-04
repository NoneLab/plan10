/* Run in the Plan10 guest, using lib10c (not the host libc). */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static void
require(int ok, const char *what)
{
    if (!ok) {
        fprintf(stderr, "lib10c-wait: FAIL: %s (errno=%d)\n", what, errno);
        exit(1);
    }
}

int
main(void)
{
    pid_t parent = getpid(), child;
    int fd[2], status = -123;
    char token = 'x';

    require(parent > 0, "getpid");
    require(getthrid() == parent, "single-thread getthrid");
    require(pipe(fd) == 0, "pipe");
    child = fork();
    require(child >= 0, "fork");
    if (child == 0) {
        close(fd[1]);
        if (getppid() != parent || getthrid() != getpid())
            _exit(91);
        if (read(fd[0], &token, 1) != 1)
            _exit(92);
        close(fd[0]);
        _exit(37);
    }

    close(fd[0]);
    require(waitpid(-1, &status, WNOHANG | WUNTRACED) == 0,
        "nonblocking wait while child waits on pipe");
    require(status == -123, "pending child leaves status unchanged");
    require(write(fd[1], &token, 1) == 1, "release child");
    close(fd[1]);
    require(waitpid(-1, &status, 0) == child, "blocking wait");
    require(WIFEXITED(status) && WEXITSTATUS(status) == 37,
        "exit status");
    errno = 0;
    require(waitpid(-1, &status, WNOHANG) == -1 && errno == ECHILD,
        "empty wait queue");
    errno = 0;
    require(waitpid(0, &status, 0) == -1 && errno == ENOTSUP,
        "group wait is not supported yet");
    puts("lib10c-wait: PASS");
    return 0;
}
