/* The real resource syscall implementation with a controlled Proc and HZ. */
#include "../../sys/src/9/port/posixresource.c"

static Proc proc;
static Mach mach;
Mach *p9_amd64_current_mach = &mach;
char Ebadarg[] = "bad arg in system call";
static int privileged, locked;
static void *errjmp[5];
static char *errmsg;

int lock(Lock *l) { USED(l); locked++; return 0; }
void unlock(Lock *l) { USED(l); locked--; }
void qlock(QLock *q) { USED(q); locked++; }
void qunlock(QLock *q) { USED(q); locked--; }
int splhi(void) { return 0; }
void splx(int s) { USED(s); }
void validaddr(ulong a, ulong n, int w) { USED(a); USED(n); USED(w); }
void validalign(uintptr p, unsigned n) { USED(p); USED(n); }
int iseve(void) { return privileged; }
void error(char *s) { errmsg = s; __builtin_longjmp(errjmp, 1); }
void procpriority(Proc *p, int pri, int fixed)
{
    p->posixnicebase = -1;
    p->basepri = p->priority = pri;
    p->fixedpri = fixed;
}

#define CHECK(x) do { if(!(x)) return __LINE__; } while(0)

static long
change(int incr, int *value)
{
    ulong arg[5] = { (ulong)(long)incr, (ulong)value };
    return sysp9nice(arg);
}

static long
usage(int who, P9Usage *u)
{
    ulong arg[5] = { (ulong)(long)who, (ulong)u };
    return sysp9getrusage(arg);
}

int
main(void)
{
    P9Usage u;
    int value;

    mach.externup = &proc;
    proc.basepri = proc.posixnicebase = PriNormal;
    proc.time[TUser] = HZ+HZ/2;
    proc.time[TSys] = HZ/4;
    proc.time[TCUser] = HZ*100; /* native exit totals are not waited totals */
    proc.posixchildtime[0] = 3*HZ+HZ/2;
    proc.posixchildtime[1] = HZ/2;
    CHECK(usage(P9_RUSAGE_SELF, &u) == 0);
    CHECK(u.usersec == 1 && u.userusec == 500000);
    CHECK(u.syssec == 0 && u.sysusec == 250000);
    CHECK(usage(P9_RUSAGE_THREAD, &u) == 0 && u.usersec == 1);
    CHECK(usage(P9_RUSAGE_CHILDREN, &u) == 0);
    CHECK(u.usersec == 3 && u.userusec == 500000 && u.sysusec == 500000);
    CHECK(change(0, &value) == 0 && value == 0);
    CHECK(change(1, &value) == 0 && value == 1 && proc.basepri == PriNormal-1);
    CHECK(change(1, &value) == 0 && value == 2);
    if(!__builtin_setjmp(errjmp)) {
        change(-1, &value);
        return __LINE__;
    }
    CHECK(strcmp(errmsg, "POSIX priority permission denied") == 0 && locked == 0);
    CHECK(change(2147483647, &value) == 0 && value == 19 && proc.basepri == 0);
    privileged = 1;
    CHECK(change(-2147483647, &value) == 0 && value == -20 && proc.basepri == Npriq-1);
    CHECK(change(0, &value) == 0 && value == -20);
    procpriority(&proc, PriNormal, 1);
    CHECK(change(0, &value) == 0 && value == 0);
    if(!__builtin_setjmp(errjmp)) {
        change(1, &value);
        return __LINE__;
    }
    CHECK(strcmp(errmsg, "POSIX priority operation not supported") == 0 && locked == 0);
    if(!__builtin_setjmp(errjmp)) {
        usage(-2, &u);
        return __LINE__;
    }
    CHECK(errmsg == Ebadarg && locked == 0);
    return 0;
}
