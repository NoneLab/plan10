#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <stdint.h>
#include <limits.h>
#include <errno.h>
#include "native_syscall.h"

#define NS_PER_SEC 1000000000LL

/* The native monotonic clock counts kernel ticks, not wall-clock time. */
int
HIDDEN(clock_gettime)(clockid_t id, struct timespec *ts)
{
    int64_t ns;
    int selector;
    if (ts == NULL) {
        errno = EFAULT;
        return -1;
    }
    if (id == CLOCK_REALTIME)
        selector = 0;
    else if (id == CLOCK_MONOTONIC)
        selector = 1;
    else {
        errno = ENOTSUP;
        return -1;
    }
    if (__lib10c_sysresult(P9_CALL(P9CLOCK, selector, &ns, 0, 0, 0)) < 0)
        return -1;
    ts->tv_sec = ns / NS_PER_SEC;
    ts->tv_nsec = ns % NS_PER_SEC;
    if (ts->tv_nsec < 0) {
        ts->tv_nsec += NS_PER_SEC;
        --ts->tv_sec;
    }
    return 0;
}
DEF_STRONG(clock_gettime);

int
WRAP(clock_gettime)(clockid_t id, struct timespec *ts)
{
    return HIDDEN(clock_gettime)(id, ts);
}

int
HIDDEN(gettimeofday)(struct timeval *tv, struct timezone *tz)
{
    struct timespec ts;
    if (tz != NULL) {
        errno = ENOTSUP;
        return -1;
    }
    if (tv == NULL)
        return 0;
    if (HIDDEN(clock_gettime)(CLOCK_REALTIME, &ts) < 0)
        return -1;
    tv->tv_sec = ts.tv_sec;
    tv->tv_usec = ts.tv_nsec / 1000;
    return 0;
}
DEF_STRONG(gettimeofday);

int
WRAP(gettimeofday)(struct timeval *tv, struct timezone *tz)
{
    return HIDDEN(gettimeofday)(tv, tz);
}

unsigned int
sleep(unsigned int seconds)
{
    struct timespec start, end;
    uint64_t remaining = seconds;
    if (seconds == 0)
        return 0;
    if (HIDDEN(clock_gettime)(CLOCK_MONOTONIC, &start) < 0)
        return seconds;
    while (remaining > 0) {
        unsigned int chunk = remaining > INT_MAX / 1000 ?
            INT_MAX / 1000 : (unsigned int)remaining;
        if (__lib10c_sysresult(P9_CALL(SLEEP, chunk * 1000, 0, 0, 0, 0)) < 0) {
            if (HIDDEN(clock_gettime)(CLOCK_MONOTONIC, &end) == 0 &&
                end.tv_sec >= start.tv_sec) {
                uint64_t elapsed = end.tv_sec - start.tv_sec;
                if (end.tv_nsec < start.tv_nsec && elapsed > 0)
                    --elapsed;
                return elapsed >= seconds ? 0 : seconds - elapsed;
            }
            return (unsigned int)remaining;
        }
        remaining -= chunk;
    }
    return 0;
}
