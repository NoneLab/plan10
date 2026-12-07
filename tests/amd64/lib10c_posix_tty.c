#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <termios.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-tty: line %d: %s (errno=%d)\n", \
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
    struct termios original, raw, got;
    struct sigaction ignore = {0}, saved;
    int fd = -1, p[2], status, haveattr = 0, havesig = 0;
    pid_t fg = -1, child = -1;

    fd = open("/dev/tty", O_RDWR | O_CLOEXEC);
    CHECK(fd >= 0 && isatty(fd));
    CHECK(tcgetattr(fd, &original) == 0);
    haveattr = 1;
    fg = tcgetpgrp(fd);
    CHECK(fg > 0 && fg == getpgrp());
    CHECK(pipe(p) == 0);
    CHECK(tcgetattr(p[0], &got) == -1 && errno == ENOTTY);
    close(p[0]);
    close(p[1]);
    CHECK(tcgetattr(-1, &got) == -1 && errno == EBADF);

    raw = original;
    raw.c_lflag &= ~(ICANON | ECHO | ISIG);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    CHECK(tcsetattr(fd, TCSANOW, &raw) == 0);
    CHECK(tcgetattr(fd, &got) == 0 && got.c_lflag == raw.c_lflag);
    raw.c_cc[VTIME] = 1;
    CHECK(tcsetattr(fd, TCSANOW, &raw) == -1 && errno == ENOTSUP);
    CHECK(tcsetattr(fd, TCSAFLUSH, &original) == 0);

    ignore.sa_handler = SIG_IGN;
    CHECK(sigaction(SIGTTOU, &ignore, &saved) == 0);
    havesig = 1;
    child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        struct sigaction dfl = {0};
        sigset_t mask;
        char byte;

        if (setpgid(0, 0) < 0)
            _exit(1);
        /* Blocked TTIN must fail, rather than stealing foreground input. */
        sigemptyset(&mask);
        sigaddset(&mask, SIGTTIN);
        if (sigprocmask(SIG_BLOCK, &mask, NULL) < 0)
            _exit(2);
        if (read(fd, &byte, 1) != -1 || errno != EIO)
            _exit(3);
        dfl.sa_handler = SIG_DFL;
        if (sigaction(SIGTTOU, &dfl, NULL) < 0)
            _exit(4);
        sigemptyset(&mask);
        sigaddset(&mask, SIGTTOU);
        if (sigprocmask(SIG_UNBLOCK, &mask, NULL) < 0)
            _exit(5);
        /* This syscall stops the background child, then retries on fg. */
        if (tcsetpgrp(fd, getpgrp()) < 0)
            _exit(6);
        _exit(tcgetpgrp(fd) == getpgrp() ? 0 : 7);
    }
    CHECK(setpgid(child, child) == 0);
    CHECK(pollwait(&status, WUNTRACED) == child &&
        WIFSTOPPED(status) && WSTOPSIG(status) == SIGTTOU);
    CHECK(tcsetpgrp(fd, child) == 0 && tcgetpgrp(fd) == child);
    CHECK(killpg(child, SIGCONT) == 0);
    CHECK(pollwait(&status, 0) == child &&
        WIFEXITED(status) && WEXITSTATUS(status) == 0);
    child = -1;
    CHECK(tcsetpgrp(fd, fg) == 0);
    CHECK(sigaction(SIGTTOU, &saved, NULL) == 0);
    havesig = 0;
    CHECK(close(fd) == 0);
    puts("posix-tty: PASS");
    return 0;
fail:
    if (child > 0)
        kill(child, SIGKILL);
    if (fd >= 0) {
        if (fg > 0)
            tcsetpgrp(fd, fg);
        if (haveattr)
            tcsetattr(fd, TCSANOW, &original);
        close(fd);
    }
    if (havesig)
        sigaction(SIGTTOU, &saved, NULL);
    return 1;
}
