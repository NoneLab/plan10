/* Standalone host test: use the actual Plan10 buffer layout and mock
 * only the OpenBSD signal-mask ABI.  No host jmp_buf ABI is involved. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <machine/setjmp.h>

typedef long P9Jump[_JBLEN + 1];
extern int p9_test_setjmp(P9Jump) __attribute__((returns_twice));
extern int p9_test__setjmp(P9Jump) __attribute__((returns_twice));
extern int p9_test_sigsetjmp(P9Jump, int) __attribute__((returns_twice));
extern void p9_test_longjmp(P9Jump, int) __attribute__((noreturn));
extern void p9_test__longjmp(P9Jump, int) __attribute__((noreturn));
extern void p9_test_siglongjmp(P9Jump, int) __attribute__((noreturn));

static unsigned mask;
static unsigned calls;

int
p9_test_sigprocmask(int how, const unsigned *set, unsigned *old)
{
    ++calls;
    if (old)
        *old = mask;
    if (how == 3 && set)
        mask = *set;
    return 0;
}

static unsigned
mxcsr(void)
{
    unsigned value;
    __asm__ volatile("stmxcsr %0" : "=m"(value));
    return value;
}

static void
set_mxcsr(unsigned value)
{
    __asm__ volatile("ldmxcsr %0" : : "m"(value));
}

static unsigned short
x87cw(void)
{
    unsigned short value;
    __asm__ volatile("fnstcw %0" : "=m"(value));
    return value;
}

static void
set_x87cw(unsigned short value)
{
    __asm__ volatile("fldcw %0" : : "m"(value));
}

static void
test_without_mask(void)
{
    P9Jump env;
    unsigned mx = mxcsr();
    unsigned short cw = x87cw();
    int ret = p9_test_sigsetjmp(env, 0);
    if (ret == 0) {
        set_mxcsr(mx ^ 0x2000);
        set_x87cw(cw ^ 0x0400);
        mask = 7;
        p9_test_siglongjmp(env, 0);
    }
    assert(ret == 1);
    assert(mxcsr() == mx && x87cw() == cw);
    assert(mask == 7 && calls == 0);
}

static void
test_with_mask(void)
{
    P9Jump env;
    mask = 0x1234;
    int ret = p9_test_sigsetjmp(env, 1);
    if (ret == 0) {
        mask = 0x5678;
        p9_test_siglongjmp(env, -17);
    }
    assert(ret == -17);
    assert(mask == 0x1234 && calls == 2);
}

static void
test_bsd_entries(void)
{
    P9Jump env;
    mask = 42;
    if (p9_test_setjmp(env) == 0) {
        mask = 12;
        p9_test_longjmp(env, 5);
    }
    assert(mask == 42 && calls == 4);
    if (p9_test__setjmp(env) == 0) {
        mask = 11;
        p9_test__longjmp(env, 9);
    }
    assert(mask == 11 && calls == 4);
}

int
main(void)
{
    test_without_mask();
    test_with_mask();
    test_bsd_entries();
    puts("Plan10 AMD64 context: PASS");
    return 0;
}
