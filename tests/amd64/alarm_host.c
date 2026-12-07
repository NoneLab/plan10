/* Exercise the real ordered queue and worker with a controlled HZ clock.
 * The scheduler, Note queue and signal posting are test doubles. */
#include "../../sys/src/9/port/alarm.c"

static Proc a, b;
static Mach mach;
Mach *p9_amd64_current_mach = &mach;
Mach *machp[MAXMACH] = { &mach };
char Ebadarg[] = "bad arg in system call";
static int native, posix, wakes, busy;
static Proc *target;

void qlock(QLock *q) { USED(q); }
void qunlock(QLock *q) { USED(q); }
int canqlock(QLock *q) { USED(q); return !busy; }
int setlabel(Label *l) { USED(l); return 0; }
void panic(char *fmt, ...) { USED(fmt); __builtin_trap(); }
void error(char *msg) { USED(msg); __builtin_trap(); }
void sleep(Rendez *r, int (*f)(void*), void *arg)
{
	USED(r); USED(f); USED(arg);
	__builtin_trap();
}
int return0(void *arg) { USED(arg); return 0; }
Proc *wakeup(Rendez *r) { USED(r); wakes++; return nil; }
ulong ms2tk(ulong ms) { return (ms*HZ+500)/1000; }
ulong tk2ms(ulong ticks) { return ticks*1000/HZ; }
int
postnote(Proc *p, int dolock, char *msg, int flag)
{
	if(dolock || flag != NUser || strcmp(msg, "alarm") != 0)
		__builtin_trap();
	native++;
	target = p;
	return 1;
}
void
posixsigpost(Proc *p, int sig)
{
	if(sig != P9_SIGALRM)
		__builtin_trap();
	posix++;
	target = p;
}

#define CHECK(x) do { if(!(x)) return __LINE__; } while(0)

static long
set(ulong seconds)
{
	ulong arg[5] = { seconds };
	return sysp9alarm(arg);
}

int
main(void)
{
	mach.externup = &a;
	mach.ticks = 100;
	alarminit(&a);
	alarminit(&b);

	CHECK(set(2) == 0);
	CHECK(procalarm(500) == 0);
	CHECK(alarms.head == &a.alarm && a.alarm.next == &a.posixalarm);
	CHECK(set(3) == 2);
	CHECK(procalarm(0) == 500 && alarms.head == &a.posixalarm);

	mach.externup = &b;
	CHECK(procalarm(100) == 0);
	CHECK(set(1) == 0);
	CHECK(alarms.head == &b.alarm);
	mach.ticks = 110;
	checkalarms();
	CHECK(wakes == 1);
	busy = 1;
	alarmrun(mach.ticks);
	CHECK(native == 0 && alarms.head == &b.alarm);
	busy = 0;
	alarmrun(mach.ticks);
	CHECK(native == 1 && posix == 0 && target == &b);
	CHECK(b.alarm.owner == nil && alarms.head == &b.posixalarm);

	mach.ticks = 200;
	alarmrun(mach.ticks);
	CHECK(posix == 0);
	mach.ticks = 201;
	alarmrun(mach.ticks);
	CHECK(posix == 1 && target == &b);
	CHECK(b.posixalarm.owner == nil && set(0) == 0);
	CHECK(a.posixalarm.owner == &a);
	alarmcancel(&a);
	CHECK(alarms.head == nil && a.posixalarm.owner == nil);
	alarminit(&a);
	alarmrun(1000);
	CHECK(posix == 1);

	/* Both kinds can expire across tick wrap; zero is a valid deadline. */
	mach.ticks = ~0UL - HZ;
	mach.externup = &a;
	CHECK(set(1) == 0 && a.posixalarm.when == 0);
	CHECK(procalarm(100) == 0);
	alarmrun(~0UL);
	CHECK(native == 2 && posix == 1);
	mach.ticks = 0;
	alarmrun(mach.ticks);
	CHECK(posix == 2 && alarms.head == nil);
	CHECK(set(0xffffffffUL) == 0);
	CHECK(set(0) == 0xffffffffUL);
	CHECK(alarms.head == nil && a.nerrlab == 0);
	return 0;
}
