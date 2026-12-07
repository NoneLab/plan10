/* CPU accounting, wait consumption and scheduler priority (Phase 4). */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-resource: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); return 1; \
} } while (0)

static long long
cpu(const struct rusage *u)
{
    return ((long long)u->ru_utime.tv_sec + u->ru_stime.tv_sec)*1000000 +
        u->ru_utime.tv_usec + u->ru_stime.tv_usec;
}

static long long
wall(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) < 0)
        return -1;
    return (long long)t.tv_sec*1000000 + t.tv_nsec/1000;
}

static void
childsignal(int sig)
{
    (void)sig;
}

int
main(int argc, char **argv)
{
    struct rusage before, after, self;
    struct sigaction a = {0};
    sigset_t mask = sigmask(SIGCHLD), old, pending;
    pid_t child;
    int status, base, value, expected;
    long long start, now;
    char nbuf[16];

    errno = 0;
    base = nice(0);
    CHECK(base >= -20 && base <= 19 && errno == 0);
    if (argc == 3 && strcmp(argv[1], "exec") == 0) {
        CHECK(base == atoi(argv[2]));
        start = wall();
        CHECK(start >= 0);
        do {
            now = wall();
            CHECK(now >= start);
        } while (now - start < 250000);
        CHECK(getrusage(RUSAGE_SELF, &self) == 0 && cpu(&self) > 0);
        puts("posix-resource: exec nice PASS");
        return 0;
    }
    CHECK(getrusage(RUSAGE_SELF, &self) == 0);
    CHECK(getrusage(RUSAGE_THREAD, &after) == 0 && cpu(&after) >= cpu(&self));
    CHECK(getrusage(-2, &after) == -1 && errno == EINVAL);
    CHECK(getrusage(RUSAGE_CHILDREN, &before) == 0);
    a.sa_handler = childsignal;
    CHECK(sigaction(SIGCHLD, &a, NULL) == 0);
    CHECK(sigprocmask(SIG_BLOCK, &mask, &old) == 0);
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        char *args[] = {"posix-resource", "exec", nbuf, NULL};
        extern char **environ;
        expected = base < 19 ? base+1 : 19;
        errno = 0;
        value = nice(1);
        CHECK(value == expected && errno == 0);
        CHECK(nice(0) == value);
        snprintf(nbuf, sizeof(nbuf), "%d", value);
        execve("/bin/posix-resource", args, environ);
        _exit(127);
    }
    /* Observe exit while SIGCHLD is blocked, before consuming the record. */
    start = wall();
    CHECK(start >= 0);
    do {
        CHECK(sigpending(&pending) == 0);
        now = wall();
        CHECK(now >= start && now - start < 10000000);
    } while (!sigismember(&pending, SIGCHLD));
    CHECK(getrusage(RUSAGE_CHILDREN, &after) == 0 && cpu(&after) == cpu(&before));
    CHECK(waitpid(-1, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(getrusage(RUSAGE_CHILDREN, &after) == 0 && cpu(&after) > cpu(&before));
    CHECK(sigprocmask(SIG_SETMASK, &old, NULL) == 0);
    errno = 0;
    CHECK(nice(0) == base && errno == 0);
    puts("posix-resource: PASS");
    return 0;
}
