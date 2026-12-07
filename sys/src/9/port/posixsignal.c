#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"

/*
 * Dispositions and pending updates are serialized by Proc.debug, just
 * like the native Note queue.  Sleep cannot acquire a QLock, so its
 * readiness test uses atomic loads of the two masks.
 *
 * The existing pc64 port is uniprocessor.  No separate signal queue,
 * process table, or scheduler is introduced.
 */
static int
defaultignore(int sig)
{
    switch(sig){
    case P9_SIGCONT:
    case P9_SIGURG:
    case P9_SIGCHLD:
    case P9_SIGIO:
    case P9_SIGWINCH:
    case P9_SIGINFO:
        return 1;
    }
    return 0;
}

int
posixstopsig(int sig)
{
    return sig == P9_SIGSTOP || sig == P9_SIGTSTP ||
        sig == P9_SIGTTIN || sig == P9_SIGTTOU;
}

static int
ignored(P9Sigaction *a, int sig)
{
    return a->handler == P9_SIG_IGN ||
        (a->handler == P9_SIG_DFL && defaultignore(sig));
}

static uint
pending(Proc *p)
{
    uint bits, mask;

    bits = __atomic_load_n(&p->posixsig.pending, __ATOMIC_ACQUIRE);
    mask = __atomic_load_n(&p->posixsig.blocked, __ATOMIC_ACQUIRE);
    bits &= ~mask;
    /* Do not nest a POSIX handler inside a native Note handler.
     * SIGKILL is the exception: it does not invoke a handler. */
    if(p->notified)
        bits &= P9_SIGBIT(P9_SIGKILL);
    return bits;
}

int
posixsigready(Proc *p)
{
    return pending(p) != 0;
}

void
posixsiginit(Proc *p)
{
    memset(&p->posixsig, 0, sizeof(p->posixsig));
}

void
posixsigfork(Proc *child, Proc *parent)
{
    qlock(&parent->debug);
    child->posixsig = parent->posixsig;
    qunlock(&parent->debug);
    child->posixsig.pending = 0;
    child->posixsig.suspended = 0;
    child->posixsig.waitintr = 0;
    child->posixsig.jobrestart = 0;
    child->posixsig.termsig = 0;
}

/* Called under Proc.debug at the existing exec commit point. */
void
posixsigexec(Proc *p)
{
    P9Sigaction *a;
    int i;

    for(i = 0; i < P9_NSIG; i++){
        a = &p->posixsig.action[i];
        if(a->handler != P9_SIG_IGN)
            a->handler = P9_SIG_DFL;
        a->mask = 0;
        a->flags = 0;
        if(ignored(a, i+1))
            __atomic_fetch_and(&p->posixsig.pending,
                ~P9_SIGBIT(i+1), __ATOMIC_RELEASE);
    }
    p->posixsig.trampoline = 0;
    p->posixsig.suspended = 0;
    p->posixsig.waitintr = 0;
    p->posixsig.jobrestart = 0;
}

long
sysp9sigaction(ulong *arg)
{
    Posixsig *s = &up->posixsig;
    P9Sigaction act, old;
    ulong sig = arg[0];

    if(sig == 0 || sig > P9_NSIG || sig == P9_SIGTHR)
        error(Ebadarg);

    if(arg[1] != 0){
        if(sig == P9_SIGKILL || sig == P9_SIGSTOP)
            error(Ebadarg);
        validaddr(arg[1], sizeof(act), 0);
        memmove(&act, (void*)arg[1], sizeof(act));
        if((act.flags & ~P9_SA_ALL) || act.handler == ~0ULL)
            error(Ebadarg);
        act.mask &= ~P9_SIGUNMASKABLE;
        if(act.handler != P9_SIG_DFL && act.handler != P9_SIG_IGN){
            if(act.flags & (P9_SA_SIGINFO | P9_SA_ONSTACK))
                error("POSIX signal operation not supported");
            if(arg[3] == 0)
                error(Ebadarg);
            validaddr(arg[3], 1, 0);
        }
    }

    /* Validate/copy user memory outside Proc.debug.  Only this Proc
     * changes its dispositions; external writers can only post. */
    if(arg[2] != 0){
        validaddr(arg[2], sizeof(old), 1);
        qlock(&up->debug);
        old = s->action[sig-1];
        qunlock(&up->debug);
        memmove((void*)arg[2], &old, sizeof(old));
    }
    if(arg[1] != 0){
        qlock(&up->debug);
        s->action[sig-1] = act;
        if(act.handler != P9_SIG_DFL && act.handler != P9_SIG_IGN)
            s->trampoline = arg[3];
        if(ignored(&act, sig))
            __atomic_fetch_and(&s->pending, ~P9_SIGBIT(sig), __ATOMIC_RELEASE);
        qunlock(&up->debug);
    }
    return 0;
}

long
sysp9sigmask(ulong *arg)
{
    Posixsig *s = &up->posixsig;
    uint mask, old = __atomic_load_n(&s->blocked, __ATOMIC_ACQUIRE);
    uint next = old;

    if(arg[1] != 0){
        validaddr(arg[1], sizeof(mask), 0);
        memmove(&mask, (void*)arg[1], sizeof(mask));
        switch(arg[0]){
        case P9_SIG_BLOCK:
            next |= mask;
            break;
        case P9_SIG_UNBLOCK:
            next &= ~mask;
            break;
        case P9_SIG_SETMASK:
            next = mask;
            break;
        default:
            error(Ebadarg);
        }
        next &= ~P9_SIGUNMASKABLE;
    }
    if(arg[2] != 0){
        validaddr(arg[2], sizeof(old), 1);
        memmove((void*)arg[2], &old, sizeof(old));
    }
    posixsigrestore(up, next);
    return 0;
}

void
posixsigrestore(Proc *p, uint mask)
{
    qlock(&p->debug);
    __atomic_store_n(&p->posixsig.blocked, mask & ~P9_SIGUNMASKABLE,
        __ATOMIC_RELEASE);
    qunlock(&p->debug);
}

long
sysp9sigpending(ulong *arg)
{
    Posixsig *s = &up->posixsig;
    uint mask;

    if(arg[0] == 0)
        error(Ebadarg);
    validaddr(arg[0], sizeof(mask), 1);
    qlock(&up->debug);
    mask = s->pending & s->blocked;
    qunlock(&up->debug);
    memmove((void*)arg[0], &mask, sizeof(mask));
    return 0;
}

/*
 * The caller holds Proc.debug and pins the target.  Shared by kill,
 * child exit and (later) timer producers; never enters the Note queue.
 */
void
posixsigpost(Proc *p, int sig)
{
    uint stopmask = P9_SIGBIT(P9_SIGSTOP) | P9_SIGBIT(P9_SIGTSTP) |
        P9_SIGBIT(P9_SIGTTIN) | P9_SIGBIT(P9_SIGTTOU);

    if(sig == P9_SIGCONT)
        __atomic_fetch_and(&p->posixsig.pending, ~stopmask, __ATOMIC_RELEASE);
    else if(posixstopsig(sig))
        __atomic_fetch_and(&p->posixsig.pending, ~P9_SIGBIT(P9_SIGCONT),
            __ATOMIC_RELEASE);

    /* Resume only a POSIX job stop, never a debugger stop.
     * CONT resumes even when blocked or ignored; KILL must also wake it. */
    if((sig == P9_SIGCONT || sig == P9_SIGKILL) && p->posixstopped){
        p->posixstopped = 0;
        if(p->state == Stopped)
            ready(p);
    }
    if(ignored(&p->posixsig.action[sig-1], sig))
        return;
    __atomic_fetch_or(&p->posixsig.pending, P9_SIGBIT(sig), __ATOMIC_RELEASE);
    if(posixsigready(p))
        procinterrupt(p);
}

/* Called with the parent's debug lock held, at child exit.  Default
 * SIGCHLD disposition still retains the native wait record. */
int
posixsigautoreap(Proc *p)
{
    P9Sigaction *a = &p->posixsig.action[P9_SIGCHLD-1];

    return a->handler == P9_SIG_IGN || (a->flags & P9_SA_NOCLDWAIT) != 0;
}

static int
suspendready(void *arg)
{
    return posixsigready(arg);
}

long
sysp9sigsuspend(ulong *arg)
{
    Posixsig *s = &up->posixsig;
    uint mask;

    if(arg[0] == 0)
        error(Ebadarg);
    validaddr(arg[0], sizeof(mask), 0);
    memmove(&mask, (void*)arg[0], sizeof(mask));

    qlock(&up->debug);
    s->suspendmask = s->blocked;
    s->suspended = 1;
    __atomic_store_n(&s->blocked, mask & ~P9_SIGUNMASKABLE,
        __ATOMIC_RELEASE);
    qunlock(&up->debug);

    /*
     * sleep checks posixsigready under the rendezvous lock, so a post
     * between mask replacement and sleep cannot be lost.  Its EINTR
     * unwinds to syscall return; the old mask is put in the signal frame.
     */
    for(;;)
        sleep(&up->sleep, suspendready, up);
}

/* A native note can interrupt sigsuspend without a POSIX handler.
 * Restore the old mask in that case before returning to userspace. */
void
posixsigendsuspend(Proc *p)
{
    Posixsig *s = &p->posixsig;

    if(!s->suspended)
        return;
    posixsigrestore(p, s->suspendmask);
    s->suspended = 0;
}

/* Caller holds Proc.debug, which pins the target against teardown. */
char*
posixkillproc(Proc *p, ulong pid, int sig)
{
    if(p->pid != pid || p->kp || p->fgrp == nil || p->rgrp == nil ||
       p->state == Dead || p->state == Moribund || p->state == Scheding ||
       p->state == Broken)
        return "POSIX no such process";
    if(p != up && !up->kp && strcmp(p->user, up->user) != 0 && !iseve())
        return "POSIX signal permission denied";
    if(sig != 0 && (p->pid == 1 || (p->state == Stopped && !p->posixstopped)))
        return "POSIX signal operation not supported";
    if(sig != 0)
        posixsigpost(p, sig);
    return nil;
}

long
sysp9kill(ulong *arg)
{
    Proc *p;
    long pid = (long)arg[0];
    ulong sig = arg[1];
    char *err;
    int slot;

    if(sig > P9_NSIG || sig == P9_SIGTHR)
        error(Ebadarg);

    if(pid == -1)
        error("POSIX signal operation not supported");
    if(pid < -0x7fffffffL || pid > 0x7fffffffL)
        error(Ebadarg);
    if(pid <= 0)
        return posixgroupkill(-pid, sig);
    slot = procindex(pid);
    if(slot < 0)
        error("POSIX no such process");

    p = proctab(slot);
    qlock(&p->debug);
    err = posixkillproc(p, pid, sig);
    qunlock(&p->debug);
    if(err != nil)
        error(err);
    return 0;
}

long
sysp9killpg(ulong *arg)
{
    if(arg[0] > 0x7fffffffUL || arg[1] > P9_NSIG ||
       arg[1] == P9_SIGTHR)
        error(Ebadarg);
    return posixgroupkill(arg[0], arg[1]);
}

/* Consume one deliverable signal and install the handler's temporary mask.
 * Return the old mask to the machine-dependent signal frame. */
int
posixsigtake(Proc *p, P9Sigaction *a, uint *old, ulong *trampoline)
{
    Posixsig *s = &p->posixsig;
    uint bits, next;
    int sig = 0;

    qlock(&p->debug);
    while((bits = pending(p)) != 0){
        if(bits & P9_SIGBIT(P9_SIGKILL))
            sig = P9_SIGKILL;
        else
            for(sig = 1; (bits & P9_SIGBIT(sig)) == 0; sig++)
                ;
        *a = s->action[sig-1];
        __atomic_fetch_and(&s->pending, ~P9_SIGBIT(sig), __ATOMIC_RELEASE);
        if(ignored(a, sig)){
            sig = 0;
            continue;
        }
        *old = s->suspended ? s->suspendmask : s->blocked;
        s->suspended = 0;
        *trampoline = s->trampoline;
        if(a->handler == P9_SIG_DFL && posixstopsig(sig))
            p->posixstopped = sig;
        if(a->handler != P9_SIG_DFL){
            next = s->blocked | a->mask;
            if(!(a->flags & P9_SA_NODEFER))
                next |= P9_SIGBIT(sig);
            __atomic_store_n(&s->blocked, next & ~P9_SIGUNMASKABLE,
                __ATOMIC_RELEASE);
            if(a->flags & P9_SA_RESETHAND)
                memset(&s->action[sig-1], 0, sizeof(*a));
        }
        break;
    }
    qunlock(&p->debug);
    return sig;
}
