#include <errno.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
#include "native_syscall.h"
#include "../../libc/9syscall/posixresource.h"

_Static_assert(RUSAGE_SELF == P9_RUSAGE_SELF &&
    RUSAGE_CHILDREN == P9_RUSAGE_CHILDREN &&
    RUSAGE_THREAD == P9_RUSAGE_THREAD, "rusage selector ABI");

int
getrusage(int who, struct rusage *usage)
{
    P9Usage native;

    if (usage == NULL) {
        errno = EFAULT;
        return -1;
    }
    if (__lib10c_sysresult(P9_CALL(P9GETRUSAGE, who, &native, 0, 0, 0)) < 0)
        return -1;
    /* Only CPU accounting is available; other counters are untracked. */
    memset(usage, 0, sizeof(*usage));
    usage->ru_utime.tv_sec = native.usersec;
    usage->ru_utime.tv_usec = native.userusec;
    usage->ru_stime.tv_sec = native.syssec;
    usage->ru_stime.tv_usec = native.sysusec;
    return 0;
}
DEF_STRONG(getrusage);

int
HIDDEN(nice)(int incr)
{
    int value;

    /* A negative nice value is not a failed native syscall. */
    if (__lib10c_sysresult(P9_CALL(P9NICE, incr, &value, 0, 0, 0)) < 0)
        return -1;
    return value;
}
DEF_WEAK(nice);
