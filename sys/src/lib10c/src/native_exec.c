#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "native_syscall.h"
#include "../../libc/9syscall/posixenv.h"

extern char **environ;

/* Called by CRT before constructors. The initial strings remain owned by
 * libc for the lifetime of this image, even if setenv replaces environ. */
int
__lib10c_init_environment(void)
{
    char *data, *s, *end;
    char **vec;
    long len;
    size_t count = 0, i;
    int saved;

    data = malloc(P9_ENV_BYTES_MAX);
    if (data == NULL)
        return -1;
    len = __lib10c_sysresult(P9_CALL(P9ENVREAD, data, P9_ENV_BYTES_MAX,
        0, 0, 0));
    if (len < 0)
        goto fail;
    if (len > P9_ENV_BYTES_MAX) {
        errno = EIO;
        goto fail;
    }
    end = data + len;
    for (s = data; s < end;) {
        char *nul = memchr(s, 0, end - s);
        if (nul == NULL || memchr(s, '=', nul - s) == NULL ||
            ++count > P9_ENV_COUNT_MAX) {
            errno = EIO;
            goto fail;
        }
        s = nul + 1;
    }
    if (count == 0) {
        free(data);
        return 0;
    }
    vec = calloc(count + 1, sizeof(*vec));
    if (vec == NULL)
        goto fail;
    for (s = data, i = 0; i < count; ++i) {
        vec[i] = s;
        s += strlen(s) + 1;
    }
    environ = vec;
    return 0;

fail:
    saved = errno;
    free(data);
    errno = saved;
    return -1;
}

int
execve(const char *path, char *const argv[], char *const envp[])
{
    char *data = NULL;
    size_t i, used = 0, len;
    int saved, ret;

    if (path == NULL || argv == NULL || envp == NULL) {
        errno = EFAULT;
        return -1;
    }
    /* Single-thread bootstrap: stage a bounded copy of envp. */
    if (envp[0] != NULL) {
        data = malloc(P9_ENV_BYTES_MAX);
        if (data == NULL)
            return -1;
        for (i = 0; envp[i] != NULL; ++i) {
            if (i == P9_ENV_COUNT_MAX || used == P9_ENV_BYTES_MAX) {
                errno = E2BIG;
                goto fail;
            }
            len = strnlen(envp[i], P9_ENV_BYTES_MAX - used);
            if (len == P9_ENV_BYTES_MAX - used) {
                errno = E2BIG;
                goto fail;
            }
            memcpy(data + used, envp[i], len + 1);
            used += len + 1;
        }
    }
    ret = (int)__lib10c_sysresult(P9_CALL(P9EXECVE, path, argv,
        data, used, 0));
    saved = errno;
    free(data);
    errno = saved;
    return ret;

fail:
    saved = errno;
    free(data);
    errno = saved;
    return -1;
}
DEF_STRONG(execve);
