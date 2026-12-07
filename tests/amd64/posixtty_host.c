/* Exercise the actual line discipline without a UART or scheduler. */
#include "../../sys/src/9/port/posixtty.c"

static Proc p;
static Mach mach;
Mach *p9_amd64_current_mach = &mach;

static Ttyevent last;
static int nsignal, necho;

void
ilock(Lock *l)
{
    USED(l);
}

void
iunlock(Lock *l)
{
    USED(l);
}

void
error(char *s)
{
    USED(s);
    __builtin_trap();
}

Proc*
wakeup(Rendez *r)
{
    USED(r);
    return nil;
}

void
consposixput(char *s, int n, int write, int translate)
{
    USED(s);
    USED(write);
    USED(translate);
    necho += n;
}

int
qproduce(Queue *q, void *buf, int n)
{
    USED(q);
    if(n != sizeof(last))
        __builtin_trap();
    memmove(&last, buf, n);
    nsignal++;
    return n;
}

#define CHECK(x) do { if(!(x)) return __LINE__; } while(0)

int
main(void)
{
    int raw = 0;
    P9Termios t;

    mach.externup = &p;
    p.posixpgid = 41;
    tty.events = (Queue*)1;
    CHECK(!posixttyactive());
    CHECK(!posixttyinput("x", 1));
    posixttyopen(&raw);
    CHECK(posixttyactive() && tty.foreground == 41);
    CHECK(supported(&tty.attr));

    CHECK(posixttyinput("ab", 2) && tty.count == 0 && tty.nline == 2);
    CHECK(posixttyinput("\177c\r", 3));
    CHECK(tty.count == 1 && tty.record[0].n == 3);
    CHECK(memcmp(tty.record[0].data, "ac\n", 3) == 0);
    CHECK(posixttyinput("\004", 1));
    CHECK(tty.count == 2 && tty.record[1].n == 0);

    CHECK(posixttyinput("abc\003", 4));
    CHECK(nsignal == 1 && last.sig == P9_SIGINT && last.group == 41);
    CHECK(tty.count == 0 && tty.nline == 0);
    CHECK(posixttyinput("\032", 1) && last.sig == P9_SIGTSTP);
    CHECK(posixttyinput("\034", 1) && last.sig == P9_SIGQUIT);

    t = tty.attr;
    t.lflag &= ~(P9_ICANON | P9_ECHO | P9_ISIG);
    t.iflag = 0;
    CHECK(supported(&t));
    tty.attr = t;
    necho = 0;
    CHECK(posixttyinput("\003\r", 2));
    CHECK(tty.count == 1 && tty.record[0].n == 2);
    CHECK(memcmp(tty.record[0].data, "\003\r", 2) == 0);
    CHECK(nsignal == 3 && necho == 0);
    t.cc[P9_VTIME] = 1;
    CHECK(!supported(&t));
    t.cc[P9_VTIME] = 0;
    t.cflag = 0;
    CHECK(!supported(&t));
    posixttyopen(&raw);
    posixttyclose();
    CHECK(posixttyactive());
    posixttyclose();
    CHECK(!posixttyactive() && tty.count == 0);
    return 0;
}
