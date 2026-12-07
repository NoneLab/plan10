#include <sys/wait.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-group: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); return 1; \
} } while (0)

int
main(void)
{
    pid_t group, child, member, got;
    int fds[2], status, seen = 0;
    char byte;

    group = getpgrp();
    CHECK(group > 0 && getpgid(0) == group);
    CHECK(setpgid(0, -1) == -1 && errno == EINVAL);
    CHECK(kill(0, 0) == 0);
    CHECK(killpg(group, 0) == 0);
    CHECK(pipe(fds) == 0);
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        close(fds[1]);
        CHECK(read(fds[0], &byte, 1) == 0);
        _exit(1);
    }
    CHECK(setpgid(child, child) == 0);
    CHECK(getpgid(child) == child);
    member = fork();
    CHECK(member >= 0);
    if (member == 0) {
        close(fds[1]);
        CHECK(read(fds[0], &byte, 1) == 0);
        _exit(1);
    }
    CHECK(setpgid(member, child) == 0);
    CHECK(getpgid(member) == child);
    CHECK(killpg(child, SIGTERM) == 0);
    close(fds[0]);
    close(fds[1]);
    for (int i = 0; i < 2; i++) {
        got = waitpid(-1, &status, 0);
        CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM);
        if (got == child)
            seen |= 1;
        else if (got == member)
            seen |= 2;
        else
            CHECK(0);
    }
    CHECK(seen == 3);
    CHECK(killpg(child, 0) == -1 && errno == ESRCH);
    CHECK(getpgrp() == group);
    puts("posix-group: PASS");
    return 0;
}
