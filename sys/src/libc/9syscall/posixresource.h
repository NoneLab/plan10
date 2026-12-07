#ifndef P9_POSIXRESOURCE_H
#define P9_POSIXRESOURCE_H

/* Independent of either libc's struct rusage / timeval layout. */
enum {
    P9_RUSAGE_SELF = 0,
    P9_RUSAGE_CHILDREN = -1,
    P9_RUSAGE_THREAD = 1,
    P9_NICE_MIN = -20,
    P9_NICE_MAX = 19,
};

typedef struct P9Usage P9Usage;
struct P9Usage {
    unsigned long long usersec, userusec;
    unsigned long long syssec, sysusec;
};

#endif
