/* Run /bin/posix-exec (with a writable current directory). */
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern char **environ;
static const char self[] = "/bin/posix-exec";
#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-exec: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); return 1; \
} } while (0)

static int
native_value(const char *path, const char *expected)
{
    char buf[64];
    int fd = open(path, O_RDONLY);
    ssize_t n;
    if (fd < 0)
        return 0;
    n = read(fd, buf, sizeof(buf));
    close(fd);
    return n == (ssize_t)strlen(expected) &&
        memcmp(buf, expected, n) == 0;
}

static int
child_image(int argc, char **argv)
{
    char *replace[] = { "P9_EXEC_TOKEN=wrong", NULL };
    char *badenv[] = { "invalid", NULL };
    char *empty[] = { NULL };
    char *next[] = { "posix-exec", "empty", NULL };
    char *missing[] = { "missing", NULL };
    int closed, kept, fd;
    char value[32];

    CHECK(argc == 4);
    closed = atoi(argv[2]);
    kept = atoi(argv[3]);
    CHECK(getenv("P9_EXEC_TOKEN") != NULL &&
        strcmp(getenv("P9_EXEC_TOKEN"), "new=value") == 0);
    CHECK(getenv("P9_EXEC_OLD") == NULL);
    CHECK(getenv("P9_EXEC_EMPTY") != NULL &&
        strcmp(getenv("P9_EXEC_EMPTY"), "") == 0);
    CHECK(native_value("#e/P9_EXEC_TOKEN", "new=value"));
    CHECK(fcntl(closed, F_GETFD) == -1 && errno == EBADF);
    CHECK(fcntl(kept, F_GETFD) == 0);
    CHECK(read(kept, value, sizeof(value)) > 0);
    CHECK(close(kept) == 0);

    CHECK(execve(self, next, badenv) == -1 && errno == EINVAL);
    CHECK(native_value("#e/P9_EXEC_TOKEN", "new=value"));
    CHECK(execve("/p9-exec-no-such-program-2-5", missing, replace) == -1 &&
        errno == ENOENT);
    CHECK(native_value("#e/P9_EXEC_TOKEN", "new=value"));
    CHECK(strcmp(getenv("P9_EXEC_TOKEN"), "new=value") == 0);
    /* Verify a failed exec does not close a CLOEXEC descriptor. */
    fd = open("#c/pid", O_RDONLY | O_CLOEXEC);
    CHECK(fd >= 0);
    CHECK(execve(self, next, badenv) == -1 && errno == EINVAL);
    CHECK(fcntl(fd, F_GETFD) == FD_CLOEXEC);
    CHECK(close(fd) == 0);

    execve(self, next, empty);
    perror("posix-exec: empty exec");
    return 1;
}

int
main(int argc, char **argv)
{
    char *replacement[] = {
        "P9_EXEC_TOKEN=new=value", "P9_EXEC_EMPTY=", NULL
    };
    char fdbuf[32], keepbuf[32], filename[80];
    char *next[] = { "posix-exec", "child", fdbuf, keepbuf, NULL };
    pid_t child;
    int fd, kept, status;

    if (argc > 1 && strcmp(argv[1], "empty") == 0) {
        CHECK(environ != NULL && environ[0] == NULL);
        CHECK(getenv("P9_EXEC_TOKEN") == NULL);
        puts("posix-exec: empty environment PASS");
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "child") == 0)
        return child_image(argc, argv);
    if (argc > 1 && strcmp(argv[1], "native") == 0) {
        CHECK(getenv("P9_EXEC_NATIVE") != NULL &&
            strcmp(getenv("P9_EXEC_NATIVE"), "from-rc") == 0);
    }

    CHECK(setenv("P9_EXEC_OLD", "parent", 1) == 0);
    /* A real executable lookup succeeds, but header parsing must fail. */
    snprintf(filename, sizeof(filename), "./p9-bad-exec-%ld", (long)getpid());
    fd = open(filename, O_CREAT | O_EXCL | O_WRONLY, 0700);
    CHECK(fd >= 0);
    CHECK(write(fd, "not an executable", 17) == 17);
    CHECK(close(fd) == 0);
    errno = 0;
    status = execve(filename, next, replacement);
    {
        int saved = errno;
        unlink(filename);
        errno = saved;
    }
    CHECK(status == -1 && errno == ENOEXEC);
    CHECK(strcmp(getenv("P9_EXEC_OLD"), "parent") == 0);

    fd = open("#c/pid", O_RDONLY | O_CLOEXEC);
    CHECK(fd >= 0);
    kept = dup(fd);
    CHECK(kept >= 0);
    snprintf(fdbuf, sizeof(fdbuf), "%d", fd);
    snprintf(keepbuf, sizeof(keepbuf), "%d", kept);
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        execve(self, next, replacement);
        perror("posix-exec: child exec");
        _exit(1);
    }
    CHECK(waitpid(-1, &status, 0) == child &&
        WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(strcmp(getenv("P9_EXEC_OLD"), "parent") == 0);
    CHECK(fcntl(fd, F_GETFD) == FD_CLOEXEC);
    CHECK(fcntl(kept, F_GETFD) == 0);
    CHECK(close(kept) == 0 && close(fd) == 0);
    puts("posix-exec: PASS");
    return 0;
}
