#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"
#include "../../libc/9syscall/posixresource.h"

/* POSIX accounting uses the existing clock ticks. Native child totals
 * are intentionally separate: they accrue at exit, not at wait. */
long
sysp9getrusage(ulong *arg)
{
    P9Usage usage;
    uvlong user, sys;
    int s;

    if(arg[0] == (ulong)P9_RUSAGE_CHILDREN){
        lock(&up->exl);
        user = up->posixchildtime[0];
        sys = up->posixchildtime[1];
        unlock(&up->exl);
    }else if(arg[0] == P9_RUSAGE_SELF || arg[0] == P9_RUSAGE_THREAD){
        s = splhi();
        user = up->time[TUser];
        sys = up->time[TSys];
        splx(s);
    }else
        error(Ebadarg);

    usage.usersec = user / HZ;
    usage.userusec = (user % HZ) * 1000000ULL / HZ;
    usage.syssec = sys / HZ;
    usage.sysusec = (sys % HZ) * 1000000ULL / HZ;
    if(arg[1] == 0)
        error(Ebadarg);
    validaddr(arg[1], sizeof(usage), 1);
    memmove((void*)arg[1], &usage, sizeof(usage));
    return 0;
}

/* Map 40 nice values onto the existing 20 normal priority levels.
 * No scheduler or EDF policy is changed. Native /proc priority changes
 * take precedence and invalidate the cached POSIX value if necessary. */
static int
nicepriority(int n)
{
    int pri = PriNormal - (n >= 0 ? (n+1)/2 : n/2);

    if(pri < 0)
        return 0;
    if(pri >= Npriq)
        return Npriq-1;
    return pri;
}

static int
currentnice(Proc *p)
{
    int n;

    if(p->basepri == (ulong)p->posixnicebase)
        return p->posixnice;
    n = 2*(PriNormal-(int)p->basepri);
    if(n < P9_NICE_MIN)
        return P9_NICE_MIN;
    if(n > P9_NICE_MAX)
        return P9_NICE_MAX;
    return n;
}

long
sysp9nice(ulong *arg)
{
    long incr = (long)arg[0], next;
    int old, value;

    if(arg[1] == 0 || incr < -2147483648L || incr > 2147483647L)
        error(Ebadarg);
    validaddr(arg[1], sizeof(value), 1);
    validalign(arg[1], sizeof(value));

    qlock(&up->debug);
    old = currentnice(up);
    next = old + incr;
    if(next < P9_NICE_MIN)
        next = P9_NICE_MIN;
    if(next > P9_NICE_MAX)
        next = P9_NICE_MAX;
    if(next < old && !iseve()){
        qunlock(&up->debug);
        error("POSIX priority permission denied");
    }
    if(next != old && (up->fixedpri || up->edf != nil)){
        qunlock(&up->debug);
        error("POSIX priority operation not supported");
    }
    value = next;
    if(next != old){
        procpriority(up, nicepriority(value), 0);
        up->posixnice = value;
        up->posixnicebase = up->basepri;
    }
    qunlock(&up->debug);
    memmove((void*)arg[1], &value, sizeof(value));
    return 0;
}
