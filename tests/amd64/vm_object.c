/* Native guest regression: object offsets, COW and independent shared views. */
#include "../../sys/src/libc/9syscall/sys.h"
#include "../../sys/src/libc/9syscall/vm.h"
#include "../../sys/src/libc/amd64/syscall.h"

#define CALL(n,a,b,c,d) p9_syscall5(n,(unsigned long)(a),(unsigned long)(b), \
    (unsigned long)(c),(unsigned long)(d),0)
#define PG 4096UL
#define RW (P9VM_READ | P9VM_WRITE)
#define RFPROC_FLAG (1<<4)
#define PTE_PAGES 512UL

static void
say(const char *s)
{
    unsigned long n = 0;
    while(s[n])
        n++;
    CALL(PWRITE,1,s,n,-1L);
}

static void finish(const char *s) __attribute__((noreturn));
static void
finish(const char *s)
{
    if(s)
        say(s);
    CALL(EXITS,s,0,0,0);
    __builtin_trap();
}

#define CHECK(x) do { if(!(x)) finish("vm-object: FAIL: " #x "\n"); } while(0)

static int
contains(const char *s, const char *needle)
{
    for(; *s; s++) {
        unsigned long i = 0;
        while(needle[i] && s[i] == needle[i])
            i++;
        if(!needle[i])
            return 1;
    }
    return 0;
}

static void
childwait(const char *expected)
{
    char msg[256];
    long n = CALL(AWAIT,msg,sizeof(msg)-1,0,0);
    CHECK(n > 0 && n < (long)sizeof(msg));
    msg[n] = 0;
    CHECK(contains(msg,expected));
}

static volatile unsigned char*
map(unsigned long len, unsigned long flags)
{
    long r = CALL(P9VMMAP,0,len,RW,flags);
    CHECK(r > 0);
    return (volatile unsigned char *)(unsigned long)r;
}

static void
private_test(void)
{
    unsigned long n = PTE_PAGES;
    unsigned long pages = 17*n+3; /* > inline object Pte table capacity */
    volatile unsigned char *p = map(pages*PG,0);
    long child;

    p[0] = 0x11;
    p[(n-1)*PG] = 0x22;
    p[n*PG] = 0x33;
    p[(n+1)*PG] = 0x44;
    p[(pages-1)*PG] = 0x55;
    CHECK(CALL(P9VMUNMAP,p+(n-1)*PG,2*PG,0,0) == 0);
    CHECK(p[0] == 0x11 && p[(n+1)*PG] == 0x44 && p[(pages-1)*PG] == 0x55);
    CHECK(CALL(P9VMMAP,p+(n-1)*PG,2*PG,RW,P9VM_EXACT) == (long)(p+(n-1)*PG));
    CHECK(p[(n-1)*PG] == 0 && p[n*PG] == 0);
    CHECK(CALL(P9VMINHERIT,p+(pages-1)*PG,PG,P9VM_INHERIT_ZERO,0) == 0);

    child = CALL(RFORK,RFPROC_FLAG,0,0,0);
    CHECK(child >= 0);
    if(!child) {
        CHECK(p[0] == 0x11 && p[(n+1)*PG] == 0x44);
        CHECK(p[(pages-1)*PG] == 0);
        p[(n+1)*PG] = 0xaa;
        CHECK(CALL(P9VMUNMAP,p+(n+1)*PG,PG,0,0) == 0);
        CHECK(p[(pages-1)*PG] == 0);
        finish("private-child-ok\n");
    }
    childwait("private-child-ok");
    CHECK(p[(n+1)*PG] == 0x44 && p[(pages-1)*PG] == 0x55);
    CHECK(CALL(P9VMUNMAP,p,pages*PG,0,0) == 0);
}

static void
shared_test(void)
{
    volatile unsigned char *p = map(3*PG,P9VM_SHARED);
    long child;

    p[0] = 0x11;
    p[PG] = 0x22;
    p[2*PG] = 0x33;
    child = CALL(RFORK,RFPROC_FLAG,0,0,0);
    CHECK(child >= 0);
    if(!child) {
        CHECK(p[0] == 0x11 && p[PG] == 0x22 && p[2*PG] == 0x33);
        CHECK(CALL(P9VMPROTECT,p,PG,P9VM_READ,0) == 0);
        p[2*PG] = 0x77;
        CHECK(CALL(P9VMUNMAP,p+PG,PG,0,0) == 0);
        CHECK(CALL(P9VMMAP,p+PG,PG,RW,P9VM_EXACT) == (long)(p+PG));
        CHECK(p[PG] == 0);
        p[PG] = 0x99;
        CHECK(p[0] == 0x11 && p[2*PG] == 0x77);
        CHECK(CALL(P9VMUNMAP,p,3*PG,0,0) == 0);
        finish("shared-child-ok\n");
    }
    childwait("shared-child-ok");
    CHECK(p[0] == 0x11 && p[PG] == 0x22 && p[2*PG] == 0x77);
    p[0] = 0x88; /* child's read-only protection must not affect parent */
    CHECK(CALL(P9VMUNMAP,p,3*PG,0,0) == 0);
}

int
main(void)
{
    say("vm-object: sparse split / private COW\n");
    private_test();
    say("vm-object: shared backing / independent protection and unmap\n");
    shared_test();
    say("vm-object: repeated view destruction\n");
    for(int i = 0; i < 128; i++) {
        volatile unsigned char *p = map(3*PG,i%2 ? P9VM_SHARED : 0);
        p[PG] = 0x55;
        CHECK(CALL(P9VMUNMAP,p+PG,PG,0,0) == 0);
        CHECK(CALL(P9VMUNMAP,p,PG,0,0) == 0);
        CHECK(CALL(P9VMUNMAP,p+2*PG,PG,0,0) == 0);
    }
    say("vm-object: PASS\n");
    finish(0);
}

void exits(const char *s) { finish(s); }
