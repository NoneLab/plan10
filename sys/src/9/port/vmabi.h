#ifndef P9_VMABI_H
#define P9_VMABI_H
#include "../../libc/9syscall/vm.h"

/* Internal per-page metadata, not user-settable protection bits. */
enum {
	P9VM_EXEC = 0x04, /* legacy data only; new mmap is NX */
	P9VM_ZERO = 0x20, /* zero-filled in a private rfork child */
	P9VM_IMMUTABLE = 0x40,
	P9VM_PRESENT = 0x80,
};
#endif
