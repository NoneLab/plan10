#ifndef P9_NATIVE_VM_H
#define P9_NATIVE_VM_H

/* Plan10 native VM ABI.  These are not OpenBSD mmap flags. */
enum {
	P9VM_NONE = 0,
	P9VM_READ = 1,
	P9VM_WRITE = 2,
	P9VM_EXACT = 1,       /* exact address, never replaces a mapping */
	P9VM_SHARED = 4,      /* anonymous shared backing */
	P9VM_CONCEAL = 2,     /* deny /proc/pid/mem access to the mapping */
	P9VM_INHERIT_COPY = 1,
	P9VM_INHERIT_ZERO = 3,
};
#endif
