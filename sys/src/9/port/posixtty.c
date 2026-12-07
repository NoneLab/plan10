#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"
#include "../../libc/9syscall/posixtty.h"

/*
 * One opt-in terminal for the pc64 physical console. Opening /dev/tty
 * holds a lease through the existing Chan reference count. Native
 * cons/consctl retain their original behaviour outside that lease.
 *
 * Clock-level input never takes a QLock or posts a signal directly.
 * A small kernel process delivers foreground-group signals in process
 * context. A bounded record ring preserves canonical line boundaries
 * and zero-length EOF records without allocating from interrupt code.
 */
enum {
    Ttylines = 16,
    Ttyline = 1024,
};

typedef struct Ttyrecord Ttyrecord;
typedef struct Ttyevent Ttyevent;
struct Ttyrecord {
    int raw;
    int n;
    uchar data[Ttyline];
};
struct Ttyevent {
    ulong group;
    ulong epoch;
    int sig;
};

static struct {
    Lock lock;
    QLock reader;
    Rendez ready;
    int opens;
    ulong foreground;
    ulong epoch;
    P9Termios attr;
    uchar line[Ttyline];
    int nline;
    Ttyrecord record[Ttylines];
    int head;
    int count;
    int offset;
    Queue *events;
} tty;

_Static_assert(sizeof(P9Termios) == 44, "POSIX terminal wire layout");

static void
defaults(P9Termios *t)
{
    memset(t, 0, sizeof(*t));
    t->iflag = P9_ICRNL;
    t->oflag = P9_OPOST | P9_ONLCR;
    t->cflag = P9_CS8 | P9_CREAD;
    t->lflag = P9_ECHO | P9_ECHOE | P9_ECHOK | P9_ICANON | P9_ISIG;
    memset(t->cc, P9_VDISABLE, sizeof(t->cc));
    t->cc[P9_VEOF] = 4;
    t->cc[P9_VERASE] = 127;
    t->cc[P9_VKILL] = 21;
    t->cc[P9_VINTR] = 3;
    t->cc[P9_VQUIT] = 28;
    t->cc[P9_VSUSP] = 26;
    t->cc[P9_VMIN] = 1;
    t->cc[P9_VTIME] = 0;
    t->ispeed = t->ospeed = P9_TTY_SPEED;
}

/* The current implementation is a serial console, not a general UART
 * configurator or PTY. Reject unsupported flags and timed reads. */
static int
supported(P9Termios *t)
{
    return !(t->iflag & ~(P9_INLCR | P9_IGNCR | P9_ICRNL)) &&
        !(t->oflag & ~(P9_OPOST | P9_ONLCR)) &&
        t->cflag == (P9_CS8 | P9_CREAD) &&
        !(t->lflag & ~(P9_ECHO | P9_ECHOE | P9_ECHOK | P9_ECHONL |
            P9_ICANON | P9_ISIG | P9_TOSTOP | P9_NOFLSH)) &&
        t->ispeed == P9_TTY_SPEED && t->ospeed == P9_TTY_SPEED &&
        ((t->lflag & P9_ICANON) ||
            (t->cc[P9_VMIN] == 1 && t->cc[P9_VTIME] == 0));
}

/* Caller holds tty.lock. */
static void
flushinput(void)
{
    tty.nline = tty.head = tty.count = tty.offset = 0;
}

static int
crnl(P9Termios *t)
{
    return (t->oflag & (P9_OPOST | P9_ONLCR)) == (P9_OPOST | P9_ONLCR);
}

int
posixttyactive(void)
{
    return __atomic_load_n(&tty.opens, __ATOMIC_ACQUIRE) != 0;
}

void
posixttyopen(int *raw)
{
    ilock(&tty.lock);
    if(*raw || up->kp || up->posixpgid == 0){
        iunlock(&tty.lock);
        error("POSIX terminal unavailable");
    }
    if(tty.opens == 0){
        defaults(&tty.attr);
        flushinput();
        tty.foreground = up->posixpgid;
        tty.epoch++;
    }
    tty.opens++;
    iunlock(&tty.lock);
}

void
posixttyclose(void)
{
    ilock(&tty.lock);
    if(--tty.opens == 0){
        tty.foreground = 0;
        tty.epoch++;
        flushinput();
    }
    iunlock(&tty.lock);
    wakeup(&tty.ready);
}

/* Serialize native rawon against acquisition of the POSIX lease. */
void
posixttyraw(int *raw, int on)
{
    ilock(&tty.lock);
    if(on && tty.opens){
        iunlock(&tty.lock);
        error(Einuse);
    }
    *raw = on;
    iunlock(&tty.lock);
}

/* Append a complete record, including an empty canonical EOF record. */
static void
record(uchar *buf, int n, int raw)
{
    Ttyrecord *r;

    if(tty.count == Ttylines)
        return;
    r = &tty.record[(tty.head + tty.count) % Ttylines];
    r->raw = raw;
    r->n = n;
    memmove(r->data, buf, n);
    tty.count++;
}

static int
matches(P9Termios *t, int index, uchar c)
{
    return t->cc[index] != P9_VDISABLE && t->cc[index] == c;
}

/* Called from the native console clock hook. */
int
posixttyinput(char *buf, int n)
{
    P9Termios *t = &tty.attr;
    Ttyevent event;
    Ttyrecord *r;
    uchar c;
    char echo[4];
    int i, len, sig, translate;

    if(!posixttyactive())
        return 0;
    for(i = 0; i < n; i++){
        c = (uchar)buf[i];
        len = sig = 0;
        ilock(&tty.lock);
        translate = crnl(t);
        if(c == '\r'){
            if(t->iflag & P9_IGNCR){
                iunlock(&tty.lock);
                continue;
            }
            if(t->iflag & P9_ICRNL)
                c = '\n';
        }else if(c == '\n' && (t->iflag & P9_INLCR))
            c = '\r';

        if(t->lflag & P9_ISIG){
            if(matches(t, P9_VINTR, c))
                sig = P9_SIGINT;
            else if(matches(t, P9_VQUIT, c))
                sig = P9_SIGQUIT;
            else if(matches(t, P9_VSUSP, c))
                sig = P9_SIGTSTP;
        }
        if(sig){
            if(!(t->lflag & P9_NOFLSH))
                flushinput();
            event.group = tty.foreground;
            event.epoch = tty.epoch;
            event.sig = sig;
            if(t->lflag & P9_ECHO){
                if(c < 32){
                    echo[len++] = '^';
                    echo[len++] = c + '@';
                }else
                    echo[len++] = c;
                echo[len++] = '\n';
            }
            if(event.group != 0 && tty.events != nil)
                qproduce(tty.events, &event, sizeof(event));
        }else if(t->lflag & P9_ICANON){
            if(matches(t, P9_VERASE, c)){
                if(tty.nline > 0){
                    tty.nline--;
                    if(t->lflag & P9_ECHO){
                        if(t->lflag & P9_ECHOE){
                            echo[len++] = '\b';
                            echo[len++] = ' ';
                            echo[len++] = '\b';
                        }else
                            echo[len++] = c;
                    }
                }
            }else if(matches(t, P9_VKILL, c)){
                tty.nline = 0;
                if(t->lflag & P9_ECHO)
                    echo[len++] = (t->lflag & P9_ECHOK) ? '\n' : c;
            }else if(matches(t, P9_VEOF, c)){
                record(tty.line, tty.nline, 0);
                tty.nline = 0;
            }else{
                if(tty.nline < Ttyline)
                    tty.line[tty.nline++] = c;
                if(c == '\n' || matches(t, P9_VEOL, c) ||
                   tty.nline == Ttyline){
                    record(tty.line, tty.nline, 0);
                    tty.nline = 0;
                }
                if((t->lflag & P9_ECHO) ||
                   (c == '\n' && (t->lflag & P9_ECHONL)))
                    echo[len++] = c;
            }
        }else{
            /* Noncanonical VMIN=1, VTIME=0; coalesce available bytes. */
            r = tty.count ? &tty.record[(tty.head + tty.count-1) % Ttylines] : nil;
            if(r != nil && r->raw && r->n < Ttyline)
                r->data[r->n++] = c;
            else
                record(&c, 1, 1);
            if(t->lflag & P9_ECHO)
                echo[len++] = c;
        }
        iunlock(&tty.lock);
        if(len)
            consposixput(echo, len, 0, translate);
    }
    wakeup(&tty.ready);
    return 1;
}

/* Terminal-generated signals are posted only in process context. */
static void
ttyworker(void *arg)
{
    Ttyevent event;
    int deliver;

    USED(arg);

    for(;;){
        if(waserror())
            continue;
        if(qread(tty.events, &event, sizeof(event)) == sizeof(event)){
            ilock(&tty.lock);
            deliver = tty.opens && event.epoch == tty.epoch;
            iunlock(&tty.lock);
            if(deliver)
                posixgroupkill(event.group, event.sig);
        }
        poperror();
    }
}

void
posixttyinit(void)
{
    tty.events = qopen(4096, Qmsg, nil, nil);
    if(tty.events == nil)
        panic("POSIX terminal signal queue");
    kproc("tty", ttyworker, nil);
}

/* Never hold the terminal lock across a group scan, a faultable user
 * copy, or a sleep. SIGTTOU blocked/ignored permits a control change;
 * SIGTTIN blocked/ignored makes a background read fail with EIO. */
static void
background(int sig, int output)
{
    ulong group;
    int bg, suppressed;

    ilock(&tty.lock);
    group = up->posixpgid;
    bg = tty.opens && !up->kp && group != tty.foreground &&
        (!output || (tty.attr.lflag & P9_TOSTOP));
    iunlock(&tty.lock);
    if(!bg)
        return;
    qlock(&up->debug);
    suppressed = (up->posixsig.blocked & P9_SIGBIT(sig)) ||
        up->posixsig.action[sig-1].handler == P9_SIG_IGN;
    qunlock(&up->debug);
    if(suppressed){
        if(sig == P9_SIGTTIN)
            error("POSIX background terminal read");
        return;
    }
    posixgroupkill(group, sig);
    up->posixsig.jobrestart = 1;
    error(Eintr);
}

void
posixttygroupchanged(void)
{
    if(posixttyactive())
        wakeup(&tty.ready);
}

static int
readable(void *arg)
{
    ulong *epoch = arg;

    /* sleep invokes this with interrupts disabled on the UP pc64 port. */
    return tty.opens == 0 || tty.epoch != *epoch ||
        up->posixpgid != tty.foreground || tty.count != 0;
}

long
posixttyread(void *buf, long n)
{
    Ttyrecord *r;
    uchar data[Ttyline];
    ulong epoch;
    int len;

    ilock(&tty.lock);
    epoch = tty.epoch;
    iunlock(&tty.lock);
    background(P9_SIGTTIN, 0);
    qlock(&tty.reader);
    if(waserror()){
        qunlock(&tty.reader);
        nexterror();
    }
    for(;;){
        background(P9_SIGTTIN, 0);
        ilock(&tty.lock);
        if(tty.opens == 0 || tty.epoch != epoch){
            iunlock(&tty.lock);
            error(Eintr);
        }
        if(up->posixpgid != tty.foreground){
            iunlock(&tty.lock);
            continue;
        }
        if(tty.count){
            r = &tty.record[tty.head];
            len = r->n - tty.offset;
            if(len > n)
                len = n;
            memmove(data, r->data + tty.offset, len);
            tty.offset += len;
            if(tty.offset == r->n){
                tty.head = (tty.head + 1) % Ttylines;
                tty.count--;
                tty.offset = 0;
            }
            iunlock(&tty.lock);
            break;
        }
        iunlock(&tty.lock);
        sleep(&tty.ready, readable, &epoch);
    }
    qunlock(&tty.reader);
    poperror();
    memmove(buf, data, len);
    return len;
}

int
posixttyoutput(void)
{
    int translate;

    background(P9_SIGTTOU, 1);
    ilock(&tty.lock);
    translate = crnl(&tty.attr);
    iunlock(&tty.lock);
    return translate;
}

/* Caller holds tty.lock. A /dev/cons reference does not pin the lease. */
static void
checkepoch(ulong epoch)
{
    if(tty.opens == 0 || tty.epoch != epoch){
        iunlock(&tty.lock);
        error("POSIX not a terminal");
    }
}

long
sysp9ttyctl(ulong *arg)
{
    Chan *c;
    P9Termios t;
    ulong pgid, epoch;
    long result = 0;

    if(arg[0] > 0x7fffffffUL)
        error(Ebadfd);
    if(arg[1] > P9_TTY_SETPGRP)
        error(Ebadarg);

    c = fdtochan(arg[0], -1, 0, 1);
    if(waserror()){
        cclose(c);
        nexterror();
    }
    if(devtab[c->type]->dc != 'c' ||
       (c->qid.path != P9_CONS_QID && c->qid.path != P9_TTY_QID))
        error("POSIX not a terminal");
    ilock(&tty.lock);
    epoch = tty.epoch;
    checkepoch(epoch);
    iunlock(&tty.lock);

    switch(arg[1]){
    case P9_TTY_GETATTR:
        if(arg[2] == 0)
            error(Ebadarg);
        validaddr(arg[2], sizeof(t), 1);
        ilock(&tty.lock);
        checkepoch(epoch);
        t = tty.attr;
        iunlock(&tty.lock);
        memmove((void*)arg[2], &t, sizeof(t));
        break;
    case P9_TTY_SETATTR:
        if(arg[2] == 0 || arg[3] > P9_TCSAFLUSH)
            error(Ebadarg);
        validaddr(arg[2], sizeof(t), 0);
        memmove(&t, (void*)arg[2], sizeof(t));
        if(!supported(&t))
            error("POSIX terminal operation not supported");
        background(P9_SIGTTOU, 0);
        if(arg[3] != P9_TCSANOW && !consposixdrain())
            error("POSIX terminal drain timed out");
        ilock(&tty.lock);
        checkepoch(epoch);
        if(arg[3] == P9_TCSAFLUSH)
            flushinput();
        else if((tty.attr.lflag & P9_ICANON) && !(t.lflag & P9_ICANON)){
            if(tty.nline)
                record(tty.line, tty.nline, 1);
            tty.nline = 0;
        }
        tty.attr = t;
        iunlock(&tty.lock);
        wakeup(&tty.ready);
        break;
    case P9_TTY_GETPGRP:
        ilock(&tty.lock);
        checkepoch(epoch);
        result = tty.foreground;
        iunlock(&tty.lock);
        break;
    case P9_TTY_SETPGRP:
        pgid = arg[2];
        if(pgid == 0 || pgid > 0x7fffffffUL)
            error(Ebadarg);
        background(P9_SIGTTOU, 0);
        if(!posixgroupalive(pgid))
            error("POSIX signal permission denied");
        ilock(&tty.lock);
        checkepoch(epoch);
        tty.foreground = pgid;
        iunlock(&tty.lock);
        wakeup(&tty.ready);
        break;
    }
    poperror();
    cclose(c);
    return result;
}
