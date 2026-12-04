/* Run as a real Plan 9 guest executable, not a host executable. */
#include "../../sys/src/libc/9syscall/sys.h"
#include "../../sys/src/libc/9syscall/vm.h"
#include "../../sys/src/libc/amd64/syscall.h"
#define CALL(n,a,b,c,d) p9_syscall5(n,(unsigned long)(a),(unsigned long)(b), \
    (unsigned long)(c),(unsigned long)(d),0)
#define PG 4096UL
#define RW (P9VM_READ | P9VM_WRITE)
/* Force a distinct initialized RW PT_LOAD and exercise static data protection. */
static volatile unsigned char data[PG] __attribute__((aligned(PG))) = { 1 };
static void finish(const char *s) __attribute__((noreturn));
static void finish(const char *s)
{
    if (s) {
        unsigned long n = 0;
        while (s[n]) ++n;
        CALL(PWRITE, 2, s, n, -1L);
    }
    CALL(EXITS, s, 0, 0, 0);
    __builtin_trap();
}
#define CHECK(x) do { if (!(x)) finish("vm-native: " #x "\n"); } while (0)
/* Check the native await status string for the requested child result. */
static int contains(const char *s, const char *needle)
{
    for (; *s; ++s) {
        unsigned long i = 0;
        while (needle[i] && s[i] == needle[i]) ++i;
        if (!needle[i]) return 1;
    }
    return 0;
}
static void childwait(const char *expected)
{
    char msg[256];
    long n = CALL(AWAIT, msg, sizeof(msg)-1, 0, 0);
    CHECK(n > 0 && n < (long)sizeof(msg));
    msg[n] = 0;
    CHECK(contains(msg, expected));
}
int main(void)
{
    long r, child;
    volatile unsigned char *p;
    r = CALL(P9VMMAP, 0, 3*PG, P9VM_NONE, 0);
    CHECK(r > 0 && !(r & (PG-1)));
    p = (volatile unsigned char *)(unsigned long)r;
    CHECK(CALL(P9VMMAP, p, PG, RW, P9VM_EXACT) == -1);
    CHECK(CALL(P9VMPROTECT, p+PG, PG, RW, 0) == 0);
    CHECK(p[PG] == 0);
    p[PG] = 0x6a;
    CHECK(CALL(P9VMPROTECT, p+PG, PG, P9VM_READ, 0) == 0);
    CHECK(p[PG] == 0x6a);
    child = CALL(RFORK, 1<<4, 0, 0, 0);
    CHECK(child >= 0);
    if (!child) { p[PG] = 1; finish("unexpected-write"); }
    childwait("fault write");
    CHECK(CALL(P9VMPROTECT, p+PG, PG, RW, 0) == 0);
    CHECK(CALL(P9VMINHERIT, p+PG, PG, P9VM_INHERIT_ZERO, 0) == 0);
    child = CALL(RFORK, 1<<4, 0, 0, 0);
    CHECK(child >= 0);
    if (!child) { CHECK(p[PG] == 0); p[PG] = 0x11; finish("zero-child-ok"); }
    childwait("zero-child-ok");
    CHECK(p[PG] == 0x6a);
    CHECK(CALL(P9VMUNMAP, p, PG, 0, 0) == 0);
    CHECK(CALL(P9VMPROTECT, p, PG, RW, 0) == -1);
    CHECK(CALL(P9VMUNMAP, p+PG, 2*PG, 0, 0) == 0);
    CHECK(CALL(P9VMMAP, p, 3*PG, RW, P9VM_EXACT) == r);
    CHECK(CALL(P9VMIMMUTABLE, p, PG, 0, 0) == 0);
    CHECK(CALL(P9VMUNMAP, p, PG, 0, 0) == -1);
    CHECK(CALL(P9VMPROTECT, p, PG, P9VM_NONE, 0) == -1);
    CHECK(CALL(P9VMPROTECT, data, PG, P9VM_READ, 0) == 0);
    CHECK(CALL(P9VMIMMUTABLE, data, PG, 0, 0) == 0);
    CHECK(data[0] == 1);
    CHECK(CALL(P9VMPROTECT, data, PG, RW, 0) == -1);
    CALL(PWRITE, 1, "vm-native: PASS\n", 16, -1L);
    finish((const char *)0);
}
/* The legacy AMD64 crt0 calls exits after main. No libc dependency. */
void exits(const char *s) { finish(s); }
