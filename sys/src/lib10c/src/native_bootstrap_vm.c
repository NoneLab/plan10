#include <sys/mman.h>
#include <errno.h>
#include "native_syscall.h"
#include "../../libc/9syscall/vm.h"

/* Native Plan10, not BSD syscall numbers.  Reject unsupported semantics
 * instead of silently turning them into an anonymous writable segment. */
__dso_hidden void *
HIDDEN(mmap)(void *addr, size_t len, int prot, int flags, int fd, off_t off)
{
    unsigned long native = 0;
    long result;
    const int supported = MAP_ANON | MAP_PRIVATE | MAP_SHARED | MAP_FIXED |
        __MAP_NOREPLACE | MAP_CONCEAL;

    if (!(flags & MAP_ANON) ||
        ((flags & (MAP_PRIVATE | MAP_SHARED)) != MAP_PRIVATE &&
         (flags & (MAP_PRIVATE | MAP_SHARED)) != MAP_SHARED) ||
        (flags & ~supported) || fd != -1 || off != 0 ||
        ((flags & MAP_FIXED) != 0) != ((flags & __MAP_NOREPLACE) != 0)) {
        errno = ENOTSUP;
        return MAP_FAILED;
    }
    if (flags & MAP_FIXED)
        native |= P9VM_EXACT;
    if (flags & MAP_SHARED)
        native |= P9VM_SHARED;
    if (flags & MAP_CONCEAL)
        native |= P9VM_CONCEAL;
    result = __lib10c_sysresult(P9_CALL(P9VMMAP, addr, len, prot, native, 0));
    return result < 0 ? MAP_FAILED : (void *)(unsigned long)result;
}
DEF_STRONG(mmap);

__dso_hidden int
HIDDEN(munmap)(void *addr, size_t len)
{
    return (int)__lib10c_sysresult(P9_CALL(P9VMUNMAP, addr, len, 0, 0, 0));
}
DEF_STRONG(munmap);

__dso_hidden int
HIDDEN(mprotect)(void *addr, size_t len, int prot)
{
    return (int)__lib10c_sysresult(P9_CALL(P9VMPROTECT, addr, len, prot, 0, 0));
}
DEF_STRONG(mprotect);

__dso_hidden int
HIDDEN(mimmutable)(void *addr, size_t len)
{
    return (int)__lib10c_sysresult(P9_CALL(P9VMIMMUTABLE, addr, len, 0, 0, 0));
}
DEF_STRONG(mimmutable);

__dso_hidden int
HIDDEN(minherit)(void *addr, size_t len, int inherit)
{
    int mode;
    switch (inherit) {
    
    case MAP_INHERIT_COPY: mode = P9VM_INHERIT_COPY; break;
    case MAP_INHERIT_ZERO: mode = P9VM_INHERIT_ZERO; break;
    
    default: errno = ENOTSUP; return -1;
    }

    return (int)__lib10c_sysresult(P9_CALL(P9VMINHERIT, addr, len, mode, 0, 0));
}
DEF_STRONG(minherit);
