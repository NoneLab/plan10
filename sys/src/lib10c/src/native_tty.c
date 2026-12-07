#include <sys/types.h>
#include <errno.h>
#include <termios.h>
#include <unistd.h>
#include "native_syscall.h"
#include "../../libc/9syscall/posixtty.h"

_Static_assert(sizeof(struct termios) == sizeof(P9Termios), "termios ABI");
_Static_assert(__builtin_offsetof(struct termios, c_cc) ==
    __builtin_offsetof(P9Termios, cc), "termios cc ABI");
_Static_assert(__builtin_offsetof(struct termios, c_ispeed) ==
    __builtin_offsetof(P9Termios, ispeed), "termios speed ABI");

int
tcgetattr(int fd, struct termios *t)
{
    if(t == NULL){
        errno = EFAULT;
        return -1;
    }
    return (int)__lib10c_sysresult(P9_CALL(P9TTYCTL, fd,
        P9_TTY_GETATTR, t, 0, 0));
}
DEF_STRONG(tcgetattr);

int
tcsetattr(int fd, int action, const struct termios *t)
{
    if(t == NULL){
        errno = EFAULT;
        return -1;
    }
    return (int)__lib10c_sysresult(P9_CALL(P9TTYCTL, fd,
        P9_TTY_SETATTR, t, action, 0));
}
DEF_STRONG(tcsetattr);

pid_t
tcgetpgrp(int fd)
{
    return (pid_t)__lib10c_sysresult(P9_CALL(P9TTYCTL, fd,
        P9_TTY_GETPGRP, 0, 0, 0));
}
DEF_WEAK(tcgetpgrp);

int
tcsetpgrp(int fd, pid_t pgid)
{
    return (int)__lib10c_sysresult(P9_CALL(P9TTYCTL, fd,
        P9_TTY_SETPGRP, pgid, 0, 0));
}
DEF_WEAK(tcsetpgrp);
