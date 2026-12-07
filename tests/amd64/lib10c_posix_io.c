/*
 * Guest regression for Phase 2.3. Run with a writable directory argument.
 * Uses a unique O_EXCL file and never truncates a pre-existing file.
 */
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-io: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); \
    goto fail; \
} } while (0)

int
main(int argc, char **argv)
{
    char name[80], path[512], buf[8] = {0};
    const char *dirpath = argc > 1 ? argv[1] : ".";
    int fd = -1, alias = -1, high = -1, created = 0, seen = 0;
    int status, n;
    mode_t saved = umask(077);
    struct stat st;
    struct timespec t1, t2;
    struct dirent *entry;
    DIR *dir = NULL;
    pid_t child;

    snprintf(name, sizeof(name), "p9-posix-io-%ld", (long)getpid());
    n = snprintf(path, sizeof(path), "%s/%s", dirpath, name);
    CHECK(n > 0 && (size_t)n < sizeof(path));
    fd = open(path, O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0666);
    CHECK(fd >= 0);
    created = 1;
    CHECK(fstat(fd, &st) == 0 && (st.st_mode & 077) == 0);
    CHECK(write(fd, "hello", 5) == 5);
    CHECK(fcntl(fd, F_GETFD) == FD_CLOEXEC);
    alias = dup(fd);
    CHECK(alias >= 0 && fcntl(alias, F_GETFD) == 0);
    high = fcntl(alias, F_DUPFD_CLOEXEC, 100);
    CHECK(high >= 100 && fcntl(high, F_GETFD) == FD_CLOEXEC);
    CHECK(fcntl(high, F_SETFD, 0) == 0);
    CHECK(fcntl(fd, F_GETFD) == FD_CLOEXEC);
    CHECK(fcntl(alias, F_GETFL) == O_RDWR);
    CHECK(dup2(fd, fd) == fd && fcntl(fd, F_GETFD) == FD_CLOEXEC);
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        int ok = (umask(022) == 077 &&
            fcntl(fd, F_GETFD) == FD_CLOEXEC &&
            fcntl(alias, F_GETFD) == 0 &&
            fcntl(high, F_GETFD) == 0);
        _exit(ok ? 0 : 1);
    }
    CHECK(waitpid(-1, &status, 0) == child &&
        WIFEXITED(status) && WEXITSTATUS(status) == 0);
    CHECK(umask(077) == 077);
    CHECK(close(high) == 0);
    high = -1;
    CHECK(close(alias) == 0);
    alias = -1;
    CHECK(close(fd) == 0);
    fd = -1;

    fd = open(path, O_CREAT | O_RDWR, 0666);
    CHECK(fd >= 0 && read(fd, buf, 5) == 5 &&
        memcmp(buf, "hello", 5) == 0);
    CHECK(close(fd) == 0);
    fd = -1;
    CHECK(open(path, O_CREAT | O_EXCL | O_WRONLY, 0600) == -1 &&
        errno == EEXIST);
    CHECK(open(path, O_RDONLY | O_DIRECTORY) == -1 &&
        errno == ENOTDIR);
    CHECK(readlink(path, buf, sizeof(buf)) == -1 && errno == EINVAL);

    dir = opendir(dirpath);
    CHECK(dir != NULL);
    for (;;) {
        errno = 0;
        entry = readdir(dir);
        if (!entry)
            break;
        if (strcmp(entry->d_name, name) == 0)
            seen = 1;
    }
    CHECK(errno == 0 && seen);
    n = closedir(dir);
    dir = NULL;
    CHECK(n == 0);

    CHECK(clock_gettime(CLOCK_REALTIME, &t1) == 0);
    CHECK(t1.tv_nsec >= 0 && t1.tv_nsec < 1000000000);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &t1) == 0);
    CHECK(sleep(1) == 0);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &t2) == 0);
    CHECK(t2.tv_sec > t1.tv_sec ||
        (t2.tv_sec == t1.tv_sec && t2.tv_nsec >= t1.tv_nsec));
    CHECK(unlink(path) == 0);
    created = 0;
    umask(saved);
    puts("posix-io: PASS");
    return 0;

fail:
    if (dir)
        closedir(dir);
    if (high >= 0)
        close(high);
    if (alias >= 0)
        close(alias);
    if (fd >= 0)
        close(fd);
    if (created)
        unlink(path);
    umask(saved);
    return 1;
}
