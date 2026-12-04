/* AMD64 non-local jumps for lib10c.
 *
 * The public buffer layout is in machine/setjmp.h.  The MXCSR slot is
 * eight bytes: its high half stores the x87 control word.
 */
#include <machine/setjmp.h>

#define JB(slot) (8 * slot)
/* OpenBSD signal ABI (sigset_t is a 32-bit unsigned int). */
#define P9_SIG_BLOCK 1
#define P9_SIG_SETMASK 3

    .text
    .globl _setjmp
    .type _setjmp,@function
_setjmp:
    xorl    %esi, %esi
    jmp     .Lsave
    .size _setjmp, .-_setjmp

    .globl setjmp
    .type setjmp,@function
setjmp:
    movl    $1, %esi
    jmp     .Lsave
    .size setjmp, .-setjmp

    .globl sigsetjmp
    .type sigsetjmp,@function
sigsetjmp:
.Lsave:
    movq    %rbx, JB(_JB_RBX)(%rdi)
    movq    %rbp, JB(_JB_RBP)(%rdi)
    movq    %r12, JB(_JB_R12)(%rdi)
    movq    %r13, JB(_JB_R13)(%rdi)
    movq    %r14, JB(_JB_R14)(%rdi)
    movq    %r15, JB(_JB_R15)(%rdi)
    leaq    8(%rsp), %rax
    movq    %rax, JB(_JB_RSP)(%rdi)
    movq    (%rsp), %rax
    movq    %rax, JB(_JB_PC)(%rdi)
    movq    $0, JB(_JB_SIGFLAG)(%rdi)
    movq    $0, JB(_JB_SIGMASK)(%rdi)
    movq    $0, JB(_JB_MXCSR)(%rdi)
    stmxcsr JB(_JB_MXCSR)(%rdi)
    fnstcw  JB(_JB_MXCSR)+4(%rdi)

    testl   %esi, %esi
    jz      .Linitial
    /* Keep the environment across the call; push also aligns the stack. */
    pushq   %rdi
    leaq    JB(_JB_SIGMASK)(%rdi), %rdx
    xorl    %esi, %esi
    movl    $P9_SIG_BLOCK, %edi
    call    sigprocmask
    testl   %eax, %eax
    jne     .Lmask_error
    popq    %rdi
    movq    $1, JB(_JB_SIGFLAG)(%rdi)
.Linitial:
    xorl    %eax, %eax
    ret
    .size sigsetjmp, .-sigsetjmp

    .globl _longjmp
    .type _longjmp,@function
_longjmp:
    jmp     .Lrestore
    .size _longjmp, .-_longjmp

    .globl longjmp
    .type longjmp,@function
longjmp:
    jmp     .Lrestore_mask
    .size longjmp, .-longjmp

    .globl siglongjmp
    .type siglongjmp,@function
siglongjmp:
.Lrestore_mask:
    cmpq    $0, JB(_JB_SIGFLAG)(%rdi)
    je      .Lrestore

    /* Preserve both arguments across sigprocmask. */
    subq    $24, %rsp
    movq    %rdi, 0(%rsp)
    movl    %esi, 8(%rsp)
    leaq    JB(_JB_SIGMASK)(%rdi), %rsi
    xorl    %edx, %edx
    movl    $P9_SIG_SETMASK, %edi
    call    sigprocmask
    testl   %eax, %eax
    jne     .Lmask_error
    movq    0(%rsp), %rdi
    movl    8(%rsp), %esi
    addq    $24, %rsp

.Lrestore:
    movl    %esi, %eax
    testl   %eax, %eax
    jne     .Lvalue
    movl    $1, %eax
.Lvalue:
    ldmxcsr JB(_JB_MXCSR)(%rdi)
    fldcw   JB(_JB_MXCSR)+4(%rdi)
    movq    JB(_JB_RBX)(%rdi), %rbx
    movq    JB(_JB_RBP)(%rdi), %rbp
    movq    JB(_JB_R12)(%rdi), %r12
    movq    JB(_JB_R13)(%rdi), %r13
    movq    JB(_JB_R14)(%rdi), %r14
    movq    JB(_JB_R15)(%rdi), %r15
    movq    JB(_JB_RSP)(%rdi), %rsp
    jmp     *JB(_JB_PC)(%rdi)
.Lmask_error:
    /* No error return exists for non-local jumps.  Do not claim that
     * a mask was saved/restored when the signal backend is unavailable.
     * ksh uses sigsetjmp(..., 0), so it does not take this path. */
    call    abort
    ud2
    .size siglongjmp, .-siglongjmp

    .section .note.GNU-stack,"",@progbits
