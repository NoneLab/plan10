#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"

/*
 * Job groups are numeric identities in the existing Proc table. They
 * never change a namespace Pgrp, a rendezvous group or a native noteid.
 * All userspace processes currently belong to the boot session.
 *
 * Serialize membership changes with group scans. Lock order is
 * groups, then Proc.debug; no caller holds debug when entering here.
 */
static QLock groups;

void
posixgroupinit(Proc *p)
{
    p->posixpgid = p->pid;
}

void
posixgroupfork(Proc *p, Proc *parent)
{
    qlock(&groups);
    p->posixpgid = parent->posixpgid;
    qunlock(&groups);
}

void
posixgroupexit(Proc *p)
{
    qlock(&groups);
    p->posixpgid = 0;
    qunlock(&groups);
}

/* Caller holds groups. A group survives the exit of its leader. */
static int
groupalive(ulong pgid)
{
    int i;

    if(pgid == 0)
        return 0;
    for(i = 0; i < conf.nproc; i++)
        if(proctab(i)->posixpgid == pgid)
            return 1;
    return 0;
}

int
posixgroupalive(ulong pgid)
{
    int found;

    qlock(&groups);
    found = groupalive(pgid);
    qunlock(&groups);
    return found;
}

long
sysp9getpgid(ulong *arg)
{
    ulong pid = arg[0], pgid = 0;
    int slot;
    Proc *p;

    if((long)pid < 0 || pid > 0x7fffffffUL)
        error(Ebadarg);
    if(pid == 0)
        pid = up->pid;
    qlock(&groups);
    slot = procindex(pid);
    if(slot >= 0){
        p = proctab(slot);
        if(p->pid == pid)
            pgid = p->posixpgid;
    }
    qunlock(&groups);
    if(pgid == 0)
        error("POSIX no such process");
    return pgid;
}

long
sysp9setpgid(ulong *arg)
{
    ulong pid = arg[0], pgid = arg[1];
    Proc *p;
    int slot;
    char *err = nil;

    if(pid > 0x7fffffffUL || pgid > 0x7fffffffUL)
        error(Ebadarg);
    if(pid == 0)
        pid = up->pid;
    if(pgid == 0)
        pgid = pid;

    qlock(&groups);
    slot = procindex(pid);
    if(slot < 0){
        qunlock(&groups);
        error("POSIX no such process");
    }
    p = proctab(slot);
    qlock(&p->debug);
    if(p->pid != pid || p->posixpgid == 0 ||
       (p != up && p->parentpid != up->pid))
        err = "POSIX no such process";
    else if(p != up && p->posixexeced)
        err = "POSIX child already execed";
    else if(p != up && strcmp(p->user, up->user) != 0 && !iseve())
        err = "POSIX signal permission denied";
    else if(pgid != pid && !groupalive(pgid))
        err = "POSIX signal permission denied";
    else
        p->posixpgid = pgid;
    qunlock(&p->debug);
    qunlock(&groups);
    if(err != nil)
        error(err);
    posixttygroupchanged();
    return 0;
}

/* POSIX group delivery succeeds if at least one eligible member accepts
 * the signal. Signal zero performs the same permission/existence check. */
long
posixgroupkill(ulong pgid, int sig)
{
    Proc *p;
    char *err, *failure = "POSIX no such process";
    int i, sent = 0;

    qlock(&groups);
    if(pgid == 0)
        pgid = up->posixpgid;
    for(i = 0; pgid != 0 && i < conf.nproc; i++){
        p = proctab(i);
        if(p->posixpgid != pgid)
            continue;
        qlock(&p->debug);
        err = posixkillproc(p, p->pid, sig);
        qunlock(&p->debug);
        if(err == nil)
            sent = 1;
        else if(strcmp(err, "POSIX no such process") != 0)
            failure = err;
    }
    qunlock(&groups);
    if(!sent)
        error(failure);
    return 0;
}
