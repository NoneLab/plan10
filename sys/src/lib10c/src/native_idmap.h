#ifndef LIB10C_NATIVE_IDMAP_H
#define LIB10C_NATIVE_IDMAP_H

#include <errno.h>
#include <limits.h>
#include <string.h>

/* Numeric IDs are a namespace-local view, never a kernel credential. */
#define IDMAP_PATH "/adm/posixusers"
#define IDMAP_UNMAPPED 65534U
#define IDMAP_BYTES 16384
#define IDMAP_RECORDS 256
#define IDMAP_NAME 128
#define IDMAP_PATHLEN 256

typedef struct Idrecord {
    char *name;
    unsigned int uid, gid;
    char *home, *shell;
} Idrecord;

static int
idname(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;

    if (*p == 0 || strlen(s) >= IDMAP_NAME ||
        strcmp(s, ".") == 0 || strcmp(s, "..") == 0)
        return 0;
    for (; *p; ++p)
        if (*p <= 32 || *p == 127 || *p == '/' || *p == ':')
            return 0;
    return 1;
}

static int
idnumber(const char *s, unsigned int *out)
{
    unsigned int value = 0, digit;

    if (*s == 0)
        return 0;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9')
            return 0;
        digit = (unsigned int)(*s - '0');
        if (value > (UINT_MAX - digit) / 10)
            return 0;
        value = value * 10 + digit;
    }
    /* Do not equate a native host owner with UNIX root. */
    if (value == 0 || value == IDMAP_UNMAPPED || value == UINT_MAX)
        return 0;
    *out = value;
    return 1;
}

static int
idpath(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;

    if ((*p != 0 && *p != '/') || strlen(s) >= IDMAP_PATHLEN)
        return 0;
    for (; *p; ++p)
        if (*p < 32 || *p == 127)
            return 0;
    return 1;
}

/* Parse the complete snapshot, not just the first matching record.
 * Reject ambiguous UID/name mappings; shared primary GIDs are allowed.
 * Return 1 for a match, 0 for absence, -1 for a malformed database.
 * Record strings borrow the caller's writable buffer. */
static int
idlookup(char *data, const char *name, unsigned int uid, Idrecord *result)
{
    const char *names[IDMAP_RECORDS];
    unsigned int uids[IDMAP_RECORDS];
    unsigned int count = 0, i;
    char *line, *next, *f[5], *p;
    Idrecord r;
    int found = 0;

    for (line = data; line != NULL; line = next) {
        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = 0;
        if (*line == 0 || *line == '#')
            continue;
        f[0] = line;
        for (i = 1; i < 5; ++i) {
            p = strchr(f[i - 1], ':');
            if (p == NULL)
                goto invalid;
            *p++ = 0;
            f[i] = p;
        }
        if (strchr(f[4], ':') || !idname(f[0]) ||
            !idnumber(f[1], &r.uid) || !idnumber(f[2], &r.gid) ||
            !idpath(f[3]) || !idpath(f[4]) || count == IDMAP_RECORDS)
            goto invalid;
        r.name = f[0];
        r.home = f[3];
        r.shell = f[4];
        for (i = 0; i < count; ++i)
            if (uids[i] == r.uid || strcmp(names[i], r.name) == 0)
                goto invalid;
        names[count] = r.name;
        uids[count++] = r.uid;
        if (name != NULL ? strcmp(name, r.name) == 0 : uid == r.uid) {
            *result = r;
            found = 1;
        }
    }
    return found;
invalid:
    errno = EINVAL;
    return -1;
}

#endif
