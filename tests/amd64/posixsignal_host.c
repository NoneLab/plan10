/* Host test of actual signal state/posting/selection. No machine frame or scheduler emulation. */
#include "u.h"
#include "../../sys/src/9/port/lib.h"
#include "../../sys/src/9/pc64/mem.h"
#include "../../sys/src/9/pc64/dat.h"
#include "../../sys/src/9/pc64/fns.h"
#include <ureg.h>
#include "../../sys/src/9/pc64/fpcontext.h"
#include "../../sys/src/libc/9syscall/sys.h"

static Proc p, child;
static Mach mach;
Conf conf;
Mach *p9_amd64_current_mach = &mach;
char Ebadarg[] = "bad arg in system call";
char Eintr[] = "interrupted";
static int wakes;
static int privileged;
const uchar p9_initialfp[P9_FXSAVE_BYTES] = {0x7f, 3, [24] = 0x80, [25] = 0x1f};

int
spllo(void)
{
    return 0;
}

void
splx(int s)
{
    USED(s);
}

int
okaddr(ulong addr, ulong len, int write)
{
    USED(write);
    return addr >= UTZERO && addr < USTKTOP && len <= USTKTOP-addr;
}

void
kstrcpy(char *dst, char *src, int n)
{
    int i;
    for(i = 0; i < n-1 && src[i]; i++)
        dst[i] = src[i];
    dst[i] = 0;
}

int
snprint(char *buf, int n, char *fmt, ...)
{
    USED(buf);
    USED(n);
    USED(fmt);
    __builtin_trap(); /* unexpected fatal disposition */
}

void
pexit(char *msg, int freemem)
{
    USED(msg);
    USED(freemem);
    __builtin_trap();
}

void
qlock(QLock *q)
{
    USED(q);
}

void
qunlock(QLock *q)
{
    USED(q);
}

int
iseve(void)
{
    return privileged;
}

int
procindex(ulong pid)
{
    if(pid == p.pid)
        return 0;
    if(pid == child.pid)
        return 1;
    return -1;
}

Proc*
proctab(int i)
{
    return i == 0 ? &p : &child;
}

void
posixttygroupchanged(void)
{
}

void
ready(Proc *target)
{
    target->state = Ready;
}

int
splhi(void)
{
    return 0;
}

void
procctl(Proc *target)
{
    USED(target);
    __builtin_trap();
}

void
posixjobstop(void)
{
    __builtin_trap(); /* scheduling is covered only in the guest test */
}

void
procinterrupt(Proc *target)
{
    USED(target);
    wakes++;
}

static void *errorlabel[5];
static int expecterror;
static char *expected = Ebadarg;

void
error(char *s)
{
    if(!expecterror || strcmp(s, expected) != 0)
        __builtin_trap();
    __builtin_longjmp(errorlabel, 1);
}

void
validaddr(ulong addr, ulong n, int write)
{
    USED(n);
    USED(write);
    if(addr == 0)
        __builtin_trap();
}

extern long sysp9sigaction(ulong*);
extern long sysp9sigmask(ulong*);
extern long sysp9sigpending(ulong*);
extern long sysp9kill(ulong*);
extern long sysp9getpgid(ulong*);
extern long sysp9setpgid(ulong*);
extern long sysp9sigreturn(ulong*);
extern long sysp9sigsuspend(ulong*);

/* Exercise the already-pending path through the actual suspend syscall. */
void
sleep(Rendez *r, int (*ready)(void*), void *arg)
{
    USED(r);
    if(!ready(arg))
        __builtin_trap();
    error(Eintr);
}

#define CHECK(x) do { if(!(x)) return __LINE__; } while(0)

static int
rejected(long (*fn)(ulong*), ulong *arg)
{
    expecterror = 1;
    if(__builtin_setjmp(errorlabel) == 0){
        fn(arg);
        expecterror = 0;
        return 0;
    }
    expecterror = 0;
    return 1;
}

int
main(void)
{
    enum { User1 = 30, User2 = 31 };
    ulong arg[5] = {0};
    P9Sigaction act = {0x1234, P9_SIGBIT(User2) | P9_SIGUNMASKABLE,
        P9_SA_RESTART}, old;
    uint mask = P9_SIGBIT(User1) | P9_SIGUNMASKABLE, prev;

    mach.externup = &p;
    p.nnote = 2;
    p.noteid = 42;
    memset(&p.posixsig, 0xff, sizeof(p.posixsig));
    posixsiginit(&p);
    CHECK(p.nnote == 2 && p.noteid == 42);
    CHECK(p.posixsig.blocked == 0 && p.posixsig.pending == 0);

    arg[0] = User1;
    arg[1] = (ulong)&act;
    arg[2] = (ulong)&old;
    arg[3] = 0x5678;
    CHECK(sysp9sigaction(arg) == 0 && old.handler == P9_SIG_DFL);
    CHECK(p.posixsig.action[User1-1].handler == act.handler);
    CHECK(p.posixsig.action[User1-1].mask == P9_SIGBIT(User2));

    arg[0] = P9_SIGKILL;
    CHECK(rejected(sysp9sigaction, arg));
    arg[0] = P9_SIGSTOP;
    CHECK(rejected(sysp9sigaction, arg));
    arg[0] = P9_SIGTHR;
    CHECK(rejected(sysp9sigaction, arg));

    arg[0] = User2;
    act.handler = P9_SIG_IGN;
    act.flags = 0x8000;
    CHECK(rejected(sysp9sigaction, arg));
    act.flags = 0;
    p.posixsig.pending = P9_SIGBIT(User1) | P9_SIGBIT(User2);
    CHECK(sysp9sigaction(arg) == 0);
    CHECK(p.posixsig.pending == P9_SIGBIT(User1));

    arg[0] = P9_SIG_SETMASK;
    arg[1] = (ulong)&mask;
    arg[2] = (ulong)&prev;
    CHECK(sysp9sigmask(arg) == 0 && prev == 0);
    CHECK(p.posixsig.blocked == P9_SIGBIT(User1));
    arg[0] = 0;
    CHECK(rejected(sysp9sigmask, arg));
    CHECK(p.posixsig.blocked == P9_SIGBIT(User1));
    arg[1] = 0;
    CHECK(sysp9sigmask(arg) == 0 && prev == P9_SIGBIT(User1));

    arg[0] = (ulong)&mask;
    CHECK(sysp9sigpending(arg) == 0 && mask == P9_SIGBIT(User1));

    posixsigfork(&child, &p);
    CHECK(child.posixsig.pending == 0);
    CHECK(child.posixsig.blocked == p.posixsig.blocked);
    CHECK(child.posixsig.action[User1-1].handler == 0x1234);
    posixsigexec(&child);
    CHECK(child.posixsig.action[User1-1].handler == P9_SIG_DFL);
    CHECK(child.posixsig.action[User1-1].mask == 0);
    CHECK(child.posixsig.action[User1-1].flags == 0);
    CHECK(child.posixsig.action[User2-1].handler == P9_SIG_IGN);
    CHECK(child.posixsig.blocked == p.posixsig.blocked);
    CHECK(p.posixsig.action[User1-1].handler == 0x1234);

    posixsigexec(&p);
    CHECK(p.posixsig.pending == P9_SIGBIT(User1));
    CHECK(p.nnote == 2 && p.noteid == 42);

    /* Post to a live Proc using native identity checks. */
    p.pid = 10;
    p.user = "alice";
    p.state = Running;
    p.fgrp = (Fgrp*)1;
    p.rgrp = (Rgrp*)1;
    child.pid = 11;
    child.user = "bob";
    child.state = Ready;
    child.fgrp = (Fgrp*)1;
    child.rgrp = (Rgrp*)1;
    posixsiginit(&p);
    posixsiginit(&child);
    arg[0] = child.pid;
    arg[1] = User1;
    expected = "POSIX signal permission denied";
    CHECK(rejected(sysp9kill, arg));
    CHECK(child.posixsig.pending == 0 && wakes == 0);
    privileged = 1;
    arg[1] = 0;
    CHECK(sysp9kill(arg) == 0 && wakes == 0);
    arg[0] = 99;
    expected = "POSIX no such process";
    CHECK(rejected(sysp9kill, arg));

    child.posixsig.blocked = P9_SIGBIT(User1);
    child.posixsig.action[User1-1] = (P9Sigaction){
        0x1234, P9_SIGBIT(User2), P9_SA_RESETHAND
    };
    child.posixsig.trampoline = 0x5678;
    arg[0] = child.pid;
    arg[1] = User1;
    CHECK(sysp9kill(arg) == 0 && sysp9kill(arg) == 0);
    CHECK(child.posixsig.pending == P9_SIGBIT(User1));
    CHECK(!posixsigready(&child) && wakes == 0);
    posixsigrestore(&child, 0);
    CHECK(posixsigready(&child));
    {
        ulong trampoline;
        uint before;
        P9Sigaction selected;
        CHECK(posixsigtake(&child, &selected, &before, &trampoline) == User1);
        CHECK(selected.handler == 0x1234 && before == 0 && trampoline == 0x5678);
        CHECK(child.posixsig.action[User1-1].handler == P9_SIG_DFL);
        CHECK(child.posixsig.blocked == (P9_SIGBIT(User1)|P9_SIGBIT(User2)));
        CHECK(child.posixsig.pending == 0);
        posixsigrestore(&child, before);
    }
    arg[1] = P9_SIGCHLD;
    CHECK(sysp9kill(arg) == 0 && child.posixsig.pending == 0);
    arg[1] = P9_SIGSTOP;
    CHECK(sysp9kill(arg) == 0);
    {
        P9Sigaction selected;
        ulong trampoline;
        uint before;
        CHECK(posixsigtake(&child, &selected, &before, &trampoline) == P9_SIGSTOP);
        CHECK(child.posixstopped == P9_SIGSTOP);
        child.state = Stopped;
        child.posixsig.action[P9_SIGCONT-1].handler = P9_SIG_IGN;
        arg[1] = P9_SIGCONT;
        CHECK(sysp9kill(arg) == 0);
        CHECK(child.state == Ready && child.posixstopped == 0);
    }
    arg[1] = User2;
    CHECK(sysp9kill(arg) == 0 && wakes == 2);
    CHECK(posixsigready(&child));
    CHECK(p.nnote == 2 && p.noteid == 42);

    /* Group membership is independent of the native Note group. */
    conf.nproc = 2;
    child.parentpid = p.pid;
    posixgroupinit(&p);
    posixgroupfork(&child, &p);
    arg[0] = child.pid;
    CHECK(sysp9getpgid(arg) == p.pid);
    arg[1] = 0;
    CHECK(sysp9setpgid(arg) == 0);
    CHECK(sysp9getpgid(arg) == child.pid);
    CHECK(p.noteid == 42);
    arg[0] = -child.pid;
    arg[1] = User2;
    CHECK(sysp9kill(arg) == 0);
    CHECK(child.posixsig.pending & P9_SIGBIT(User2));
    child.posixexeced = 1;
    arg[0] = child.pid;
    arg[1] = p.pid;
    expected = "POSIX child already execed";
    CHECK(rejected(sysp9setpgid, arg));
    posixgroupexit(&child);
    CHECK(!posixgroupalive(child.pid));

    /* The default SIGCHLD disposition retains wait records. Explicit
     * ignore and NOCLDWAIT opt in to auto-reaping. */
    CHECK(!posixsigautoreap(&p));
    p.posixsig.action[P9_SIGCHLD-1].handler = P9_SIG_IGN;
    CHECK(posixsigautoreap(&p));
    p.posixsig.action[P9_SIGCHLD-1] = (P9Sigaction){0x1234, 0, P9_SA_NOCLDWAIT};
    CHECK(posixsigautoreap(&p));
    p.posixsig.action[P9_SIGCHLD-1].flags = 0;
    CHECK(!posixsigautoreap(&p));
    posixsigpost(&p, P9_SIGCHLD);
    CHECK(p.posixsig.pending & P9_SIGBIT(P9_SIGCHLD));

    /* Real machine-dependent delivery/return, with simulated user
     * stack and trap storage. No privileged instructions are executed. */
    {
        static uchar userstack[4096] __attribute__((aligned(16)));
        static uchar trapstorage[1024] __attribute__((aligned(16)));
        Ureg *ur = (Ureg*)(trapstorage+P9_FXSAVE_BYTES);
        Ureg saved;
        Ureg *frame;
        uchar *fp;
        uint *mxcsr;
        uint beforemask;
        posixsiginit(&p);
        p.errstr = p.errbuf0;
        p.syserrstr = p.errbuf1;
        strcpy(p.errstr, "previous");
        strcpy(p.syserrstr, "interrupted");
        memset(ur, 0, sizeof(*ur));
        ur->ip = 0x1234;
        ur->sp = (ulong)(userstack+sizeof(userstack)-16);
        ur->cs = UESEL;
        ur->ss = UDSEL;
        ur->flags = 0x602;
        ur->ax = 42;
        ur->r12 = 0xabc;
        saved = *ur;
        p.dbgreg = ur;
        p9fpreset(ur);
        fp = p9fpcontext(ur);
        fp[160] = 0xa5;
        p.posixsig.action[User1-1] = (P9Sigaction){0x2345, P9_SIGBIT(User2), 0};
        p.posixsig.trampoline = 0x3456;
        p.posixsig.pending = P9_SIGBIT(User1);
        p.posixsig.blocked = P9_SIGBIT(2);
        beforemask = p.posixsig.blocked;
        memset(userstack, 0x9a, sizeof(userstack));
        p9sigdeliver(ur);
        CHECK(ur->ip == 0x3456 && ur->di == User1 && ur->si == 0x2345);
        CHECK((ur->sp & 15) == 8 && (ur->flags & 0x400) == 0);
        CHECK(p.posixsig.blocked == (beforemask|P9_SIGBIT(User1)|P9_SIGBIT(User2)));
        CHECK(userstack[sizeof(userstack)-32] == 0x9a); /* red zone */
        frame = (Ureg*)ur->dx;
        CHECK(frame->ax == 42 && frame->r12 == 0xabc);
        arg[0] = (ulong)frame;
        expected = Ebadarg;
        frame->cs = KESEL;
        CHECK(rejected(sysp9sigreturn, arg));
        frame->cs = UESEL;
        mxcsr = (uint*)((uchar*)frame+ROUND(sizeof(Ureg)+8, 16)+24);
        *mxcsr = 0xffffffff;
        CHECK(rejected(sysp9sigreturn, arg));
        *mxcsr = 0x1f80;
        fp[160] = 0;
        strcpy(p.errstr, "handler error");
        strcpy(p.syserrstr, "handler syscall error");
        frame->flags |= 0x3000; /* cannot restore IOPL */
        CHECK(sysp9sigreturn(arg) == 0);
        CHECK(ur->ip == saved.ip && ur->sp == saved.sp &&
            ur->ax == saved.ax && ur->r12 == saved.r12);
        CHECK(ur->flags == saved.flags && fp[160] == 0xa5);
        CHECK(p.posixsig.blocked == beforemask);
        CHECK(strcmp(p.errstr, "previous") == 0 &&
            strcmp(p.syserrstr, "interrupted") == 0);

        /* sigsuspend must use its temporary mask inside the handler,
         * but restore the pre-suspend mask on sigreturn. */
        p.posixsig.blocked = P9_SIGBIT(User1);
        p.posixsig.pending = P9_SIGBIT(User1);
        mask = P9_SIGBIT(2);
        arg[0] = (ulong)&mask;
        expected = Eintr;
        CHECK(rejected(sysp9sigsuspend, arg));
        CHECK(p.posixsig.suspended && p.posixsig.blocked == mask);
        p9sigdeliver(ur);
        CHECK(!p.posixsig.suspended);
        CHECK(p.posixsig.blocked == (mask|P9_SIGBIT(User1)|P9_SIGBIT(User2)));
        arg[0] = ur->dx;
        CHECK(sysp9sigreturn(arg) == 0);
        CHECK(p.posixsig.blocked == P9_SIGBIT(User1));

        /* Native note interruption: restore even without a POSIX frame. */
        p.posixsig.suspended = 1;
        p.posixsig.suspendmask = P9_SIGBIT(User2);
        posixsigendsuspend(&p);
        CHECK(!p.posixsig.suspended && p.posixsig.blocked == P9_SIGBIT(User2));

        /* Restart only a wait whose selected handler requests it. */
        p.posixsig.action[User1-1].flags = P9_SA_RESTART;
        p.posixsig.pending = P9_SIGBIT(User1);
        ur->ax = (ulong)-1;
        p.scallnr = P9WAITANY;
        p9sigdeliverwait(ur, 1);
        arg[0] = ur->dx;
        CHECK(sysp9sigreturn(arg) == 0);
        CHECK(ur->ip == saved.ip-2 && ur->ax == P9WAITANY);
    }
    return 0;
}
