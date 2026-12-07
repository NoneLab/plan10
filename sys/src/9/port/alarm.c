#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"../port/error.h"

static Alarms	alarms;
static Rendez	alarmr;

/*
 * Native alarm notes and POSIX SIGALRM have independent reservations,
 * but use the same clock, ordered queue and alarm worker.
 * Queue operations hold alarms' QLock. The clock interrupt only
 * observes the head and wakes the worker; entries live in Proc.
 */
static int
due(Alarm *a, ulong now)
{
	return a != nil && (long)(now - a->when) >= 0;
}

void
alarminit(Proc *p)
{
	memset(&p->alarm, 0, sizeof(p->alarm));
	memset(&p->posixalarm, 0, sizeof(p->posixalarm));
}

/* Called with the queue locked. Never leave a cancelled Proc queued. */
static void
unlinkalarm(Alarm *a)
{
	Alarm **l;

	if(a->owner == nil)
		return;
	for(l = &alarms.head; *l != nil; l = &(*l)->next){
		if(*l == a){
			*l = a->next;
			a->next = nil;
			a->owner = nil;
			return;
		}
	}
	panic("alarm: armed entry not queued");
}

void
alarmcancel(Proc *p)
{
	/* Exit calls this before acquiring Proc.debug or releasing resources. */
	qlock(P9_QLPTR(&alarms));
	unlinkalarm(&p->alarm);
	unlinkalarm(&p->posixalarm);
	qunlock(P9_QLPTR(&alarms));
}

/* Return the old reservation in ticks, rounded by the API caller. */
static ulong
alarmset(Proc *p, Alarm *a, ulong ticks, int sig)
{
	Alarm **l;
	ulong now, old;

	qlock(P9_QLPTR(&alarms));
	now = MACHP(0)->ticks;
	old = 0;
	if(a->owner != nil && !due(a, now))
		old = a->when - now;
	unlinkalarm(a);

	if(ticks != 0){
		a->owner = p;
		a->when = now + ticks;
		a->sig = sig;
		for(l = &alarms.head; *l != nil; l = &(*l)->next)
			if((long)((*l)->when - a->when) >= 0)
				break;
		a->next = *l;
		*l = a;
	}
	qunlock(P9_QLPTR(&alarms));
	return old;
}

#ifdef __clang__
__attribute__((noinline))
#endif
static void
alarmfire(Proc *p, int sig)
{
	if(!waserror()){
		if(sig != 0)
			posixsigpost(p, sig);
		else
			postnote(p, 0, "alarm", NUser);
		poperror();
	}
}

/* Run only in process context. The nonblocking debug lock preserves
 * the original alarm worker's lock ordering and retry-on-next-tick. */
static void
alarmrun(ulong now)
{
	Alarm *a;
	Proc *p;
	int sig;

	qlock(P9_QLPTR(&alarms));
	while(due(a = alarms.head, now)){
		p = a->owner;
		if(!canqlock(&p->debug))
			break;
		sig = a->sig;
		unlinkalarm(a);	/* one-shot, even if the signal is ignored */
		alarmfire(p, sig);
		qunlock(&p->debug);
	}
	qunlock(P9_QLPTR(&alarms));
}

void
alarmkproc(void *arg)
{
	USED(arg);
	for(;;){
		alarmrun(MACHP(0)->ticks);
		sleep(&alarmr, return0, 0);
	}
}

/* Called from the existing HZ clock interrupt, never takes a QLock. */
void
checkalarms(void)
{
	if(due(alarms.head, MACHP(0)->ticks))
		wakeup(&alarmr);
}

ulong
procalarm(ulong time)
{
	ulong ticks;

	ticks = ms2tk(time);
	if(time != 0 && ticks == 0)
		ticks = 1;
	/* Signed modular deadline comparisons require a half-range bound. */
	if(ticks > (~0UL >> 1))
		ticks = ~0UL >> 1;
	return tk2ms(alarmset(up, &up->alarm, ticks, 0));
}

long
sysp9alarm(ulong *arg)
{
	ulong seconds, ticks, old;

	seconds = arg[0];
	if(seconds > 0xffffffffUL || seconds > ((~0UL >> 1)-1)/HZ)
		error(Ebadarg);

	/* Add a tick to avoid firing before the requested seconds have
	 * elapsed when a reservation falls between two HZ ticks. */
	ticks = seconds == 0 ? 0 : seconds*HZ + 1;
	old = alarmset(up, &up->posixalarm, ticks, P9_SIGALRM);
	/* POSIX reports remaining seconds rounded up. The extra guard
	 * tick is not part of the user-visible requested interval. */
	if(old == 0)
		return 0;
	old--;
	return MAX(1, old/HZ + (old%HZ != 0));
}
