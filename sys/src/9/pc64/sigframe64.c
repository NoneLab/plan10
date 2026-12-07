/*
 * POSIX signal delivery on the existing AMD64 trap return path.
 * Native Note frames and notify/noted remain independent.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "ureg.h"
#include "fpcontext.h"
#include "../port/error.h"
#include "../../libc/9syscall/sys.h"

typedef struct Sigframe Sigframe;
struct Sigframe {
    Ureg regs;
    uint mask;
    uint magic;
    uchar fp[P9_FXSAVE_BYTES] __attribute__((aligned(16)));
    char errstr[ERRMAX];
    char syserrstr[ERRMAX];
};

enum {
    Sigmagic = 0x50395346,    /* P9SF; a format tag, not a security token */
    Redzone = 128,
    Mxcsr = 24,
    MxcsrMask = 28,
};

extern const uchar p9_initialfp[P9_FXSAVE_BYTES];

_Static_assert(sizeof(Ureg) == 184, "AMD64 trap frame ABI");
_Static_assert(__builtin_offsetof(Sigframe, fp) % 16 == 0, "FXSAVE alignment");

void*
p9fpcontext(Ureg *ur)
{
    return (void*)(((uintptr)ur & ~(uintptr)15) - P9_FXSAVE_BYTES);
}

void
p9fpreset(Ureg *ur)
{
    memmove(p9fpcontext(ur), (void*)p9_initialfp, P9_FXSAVE_BYTES);
}

static int
useraddr(ulong addr, ulong len, int write)
{
    return addr >= UTZERO && addr < USTKTOP && len <= USTKTOP-addr &&
        okaddr(addr, len, write);
}

static void
signalexit(int sig)
{
    char msg[ERRMAX];

    up->posixsig.termsig = sig;
    snprint(msg, sizeof(msg), "POSIX signal %d", sig);
    pexit(msg, 1);
}

void
p9sigdeliverwait(Ureg *ur, int restart)
{
    Sigframe frame;
    P9Sigaction a;
    ulong addr, sp, trampoline;
    uint old;
    int sig, s;

    if(!posixsigready(up))
        return;
    s = spllo();
    for(;;){
        sig = posixsigtake(up, &a, &old, &trampoline);
        if(sig == 0){
            splx(s);
            return;
        }
        if(a.handler != P9_SIG_DFL)
            break;
        if(!posixstopsig(sig))
            signalexit(sig);
        posixsigrestore(up, old);
        posixjobstop();
        if(restart){
            ur->ip -= 2;
            ur->ax = up->scallnr;
            restart = 0;
        }
        /* Native kill of a stopped Proc uses procctl, not SIGKILL. */
        if(up->procctl){
            int level = splhi();
            procctl(up);
            splx(level);
        }
    }

    /* Leave the interrupted red zone untouched.  The trampoline is
     * entered as a SysV function (RSP mod 16 == 8). */
    if(ur->sp < UTZERO + Redzone + sizeof(frame) + 32 ||
       ur->sp >= USTKTOP)
        pexit("POSIX signal: invalid stack", 1);
    addr = (ur->sp - Redzone - sizeof(frame)) & ~(ulong)15;
    sp = addr - BY2WD;
    if(!useraddr(sp, sizeof(frame)+BY2WD, 1) ||
       !useraddr(a.handler, 1, 0) || !useraddr(trampoline, 1, 0))
        pexit("POSIX signal: invalid frame", 1);

    memset(&frame, 0, sizeof(frame));
    frame.regs = *ur;
    /* Wait-any and terminal job-control gates restart only before
     * consuming data. Re-enter the native int $0x40 instruction
     * after the handler returns, not while kernel locks are held. */
    if(restart && (a.flags & P9_SA_RESTART)){
        frame.regs.ip -= 2;
        frame.regs.ax = up->scallnr;
    }
    frame.mask = old;
    frame.magic = Sigmagic;
    memmove(frame.fp, p9fpcontext(ur), sizeof(frame.fp));
    kstrcpy(frame.errstr, up->errstr, sizeof(frame.errstr));
    kstrcpy(frame.syserrstr, up->syserrstr, sizeof(frame.syserrstr));
    memmove((void*)addr, &frame, sizeof(frame));
    *(ulong*)sp = 0;

    ur->ip = trampoline;
    ur->sp = sp;
    ur->di = sig;
    ur->si = a.handler;
    ur->dx = addr;
    ur->flags &= ~(ulong)0x400;  /* SysV requires DF clear */
    splx(s);
}

/*
 * The frame is user-owned, just as a native Note frame is.  Never trust
 * privilege-bearing fields or a user-supplied MXCSR mask.  No kernel
 * frame chain is retained: siglongjmp may leave a handler directly.
 */
long
sysp9sigreturn(ulong *arg)
{
    Sigframe frame;
    Ureg *ur = up->dbgreg;
    Ureg *saved = &frame.regs;
    uint mask, mxcsr;
    uchar *fp = p9fpcontext(ur);

    if(up->notified || (arg[0] & 15) ||
       !useraddr(arg[0], sizeof(frame), 0))
        error(Ebadarg);
    memmove(&frame, (void*)arg[0], sizeof(frame));
    if(frame.magic != Sigmagic ||
       saved->cs != UESEL || saved->ss != UDSEL ||
       !useraddr(saved->ip, 1, 0) || !useraddr(saved->sp, 1, 0))
        error(Ebadarg);

    memmove(&mask, fp+MxcsrMask, sizeof(mask));
    if(mask == 0)
        mask = 0x0000ffbf;   /* architectural fallback */
    memmove(&mxcsr, frame.fp+Mxcsr, sizeof(mxcsr));
    if(mxcsr & ~mask)
        error(Ebadarg);
    memmove(frame.fp+MxcsrMask, &mask, sizeof(mask));

    /* Only user arithmetic flags and DF are restorable. */
    saved->flags = (ur->flags & ~(ulong)0xcd5) |
        (saved->flags & (ulong)0xcd5);
    saved->ds = ur->ds;
    saved->es = ur->es;
    saved->fs = ur->fs;
    saved->gs = ur->gs;
    saved->type = ur->type;
    saved->error = ur->error;

    posixsigrestore(up, frame.mask);
    frame.errstr[ERRMAX-1] = 0;
    frame.syserrstr[ERRMAX-1] = 0;
    memmove(up->errstr, frame.errstr, ERRMAX);
    memmove(up->syserrstr, frame.syserrstr, ERRMAX);
    memmove(fp, frame.fp, sizeof(frame.fp));
    *ur = *saved;
    return 0;
}

void
p9sigdeliver(Ureg *ur)
{
    p9sigdeliverwait(ur, 0);
}
