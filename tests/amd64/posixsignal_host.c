/* Host test of the real Phase 3.1 kernel implementation.
 * No delivery, scheduler or user-memory emulation. */
#include "u.h"
#include "../../sys/src/9/port/lib.h"
#include "../../sys/src/9/pc64/mem.h"
#include "../../sys/src/9/pc64/dat.h"
#include "../../sys/src/9/pc64/fns.h"

static Proc p, child;
static Mach mach;
Mach *p9_amd64_current_mach = &mach;
char Ebadarg[] = "bad arg in system call";

static void *errorlabel[5];
static int expecterror;

void
error(char *s)
{
    if(!expecterror || s != Ebadarg)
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
    return 0;
}
