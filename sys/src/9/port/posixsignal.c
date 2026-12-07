#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"

/*
 * Phase 3.1: disposition and mask only.
 *
 * Only the current process accesses this state, except when preparing
 * an unpublished child.  Phase 3.2 must serialize external posting
 * and delivery before introducing asynchronous writers.
 *
 * Native notify/noted, note groups and Note queues are unchanged.
 */
void
posixsiginit(Proc *p)
{
    memset(&p->posixsig, 0, sizeof(p->posixsig));
}

void
posixsigfork(Proc *child, Proc *parent)
{
    child->posixsig = parent->posixsig;
    child->posixsig.pending = 0;
}

void
posixsigexec(Proc *p)
{
    P9Sigaction *a;
    int i;

    /* Caught handlers refer to the old image.  Ignore survives exec.
     * Mask and pending signals survive, as required by POSIX. */
    for(i = 0; i < P9_NSIG; i++){
        a = &p->posixsig.action[i];
        if(a->handler != P9_SIG_IGN)
            a->handler = P9_SIG_DFL;
        a->mask = 0;
        a->flags = 0;
    }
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
    }

    /* Copy out before committing, including when the buffers alias. */
    if(arg[2] != 0){
        validaddr(arg[2], sizeof(old), 1);
        old = s->action[sig-1];
        memmove((void*)arg[2], &old, sizeof(old));
    }

    if(arg[1] != 0){
        s->action[sig-1] = act;
        if(act.handler == P9_SIG_IGN)
            s->pending &= ~P9_SIGBIT(sig);
    }
    return 0;
}

long
sysp9sigmask(ulong *arg)
{
    Posixsig *s = &up->posixsig;
    uint mask, old = s->blocked;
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

    /* A NULL set is a query; how is then irrelevant. */
    if(arg[2] != 0){
        validaddr(arg[2], sizeof(old), 1);
        memmove((void*)arg[2], &old, sizeof(old));
    }
    s->blocked = next;
    return 0;
}

long
sysp9sigpending(ulong *arg)
{
    Posixsig *s = &up->posixsig;
    uint mask;

    if(arg[0] == 0)
        error(Ebadarg);
    validaddr(arg[0], sizeof(mask), 1);
    mask = s->pending & s->blocked;
    memmove((void*)arg[0], &mask, sizeof(mask));
    return 0;
}
