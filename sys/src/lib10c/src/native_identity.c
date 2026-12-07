#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <string.h>
#include <unistd.h>
#include "native_syscall.h"
#include "native_idmap.h"

/* All authority remains with the native user string and file servers.
 * /adm/posixusers supplies presentation IDs, not authentication data.
 * An absent record has a reserved, nonprivileged compatibility ID. */
static int
readtext(const char *path, char *buf, size_t size)
{
    size_t used = 0;
    ssize_t n;
    int fd, saved;

    fd = HIDDEN(open)(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    while (used < size) {
        n = HIDDEN(read)(fd, buf + used, size - used);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            goto fail;
        }
        if (n == 0)
            break;
        used += (size_t)n;
    }
    if (used == size || memchr(buf, 0, used) != NULL) {
        errno = used == size ? EOVERFLOW : EINVAL;
        goto fail;
    }
    buf[used] = 0;
    return HIDDEN(close)(fd);
fail:
    saved = errno;
    (void)HIDDEN(close)(fd);
    errno = saved;
    return -1;
}

static int
nativeuser(char *name)
{
    if (readtext("#c/user", name, IDMAP_NAME) < 0)
        return -1;
    if (!idname(name)) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

static int
lookup(char *data, const char *name, uid_t uid, Idrecord *record)
{
    if (readtext(IDMAP_PATH, data, IDMAP_BYTES + 1) < 0)
        return errno == ENOENT ? 0 : -1;
    return idlookup(data, name, uid, record);
}

static void
currentids(uid_t *uid, gid_t *gid)
{
    char name[IDMAP_NAME], data[IDMAP_BYTES + 1];
    Idrecord r;
    int saved = errno;

    *uid = IDMAP_UNMAPPED;
    *gid = IDMAP_UNMAPPED;
    if (nativeuser(name) == 0 && lookup(data, name, 0, &r) == 1) {
        *uid = r.uid;
        *gid = r.gid;
    }
    /* getuid/getgid have no error return; never return a privileged ID. */
    errno = saved;
}

uid_t
getuid(void)
{
    uid_t uid;
    gid_t gid;

    currentids(&uid, &gid);
    return uid;
}
DEF_STRONG(getuid);

uid_t
geteuid(void)
{
    return getuid();
}
DEF_STRONG(geteuid);

gid_t
getgid(void)
{
    uid_t uid;
    gid_t gid;

    currentids(&uid, &gid);
    return gid;
}
DEF_STRONG(getgid);

gid_t
getegid(void)
{
    return getgid();
}
DEF_STRONG(getegid);

int
getlogin_r(char *name, size_t size)
{
    char user[IDMAP_NAME];
    int saved = errno, rc = 0;
    size_t len;

    if (nativeuser(user) < 0)
        rc = errno;
    else {
        len = strlen(user) + 1;
        if (size < len)
            rc = ERANGE;
        else
            memcpy(name, user, len);
    }
    errno = saved;
    return rc;
}
DEF_STRONG(getlogin_r);

char *
HIDDEN(getlogin)(void)
{
    static char name[IDMAP_NAME];
    int rc = getlogin_r(name, sizeof(name));

    if (rc != 0) {
        errno = rc;
        return NULL;
    }
    return name;
}
DEF_WEAK(getlogin);

/* A read-only passwd view. The database has no passwords, and the
 * bootstrap fallback covers only the actual current native user. */
static struct passwd *
passwdlookup(const char *name, uid_t uid)
{
    static struct passwd pw;
    static char data[IDMAP_BYTES + 1];
    static char user[IDMAP_NAME], home[IDMAP_PATHLEN];
    Idrecord r;
    int rc, saved = errno;
    size_t len;

    rc = lookup(data, name, uid, &r);
    if (rc < 0)
        return NULL;
    if (rc == 0) {
        if (nativeuser(user) < 0)
            return NULL;
        if (name != NULL ? strcmp(name, user) != 0 : uid != IDMAP_UNMAPPED) {
            errno = saved;
            return NULL;
        }
        /* A mapped current user must not also appear as unmapped by UID. */
        if (name == NULL) {
            rc = lookup(data, user, 0, &r);
            if (rc < 0)
                return NULL;
            if (rc == 1) {
                errno = saved;
                return NULL;
            }
        }
        len = strlen(user);
        memcpy(home, "/usr/", 5);
        memcpy(home + 5, user, len + 1);
        r.name = user;
        r.uid = r.gid = IDMAP_UNMAPPED;
        r.home = home;
        r.shell = "";
    }
    memset(&pw, 0, sizeof(pw));
    pw.pw_name = r.name;
    pw.pw_uid = r.uid;
    pw.pw_gid = r.gid;
    pw.pw_dir = r.home;
    pw.pw_shell = r.shell;
    pw.pw_passwd = "*";
    pw.pw_class = "";
    pw.pw_gecos = r.name;
    errno = saved;
    return &pw;
}

struct passwd *
HIDDEN(getpwnam)(const char *name)
{
    char copy[IDMAP_NAME];

    if (name == NULL || !idname(name)) {
        errno = EINVAL;
        return NULL;
    }
    /* A caller may pass pw_name from the preceding lookup. */
    memcpy(copy, name, strlen(name) + 1);
    return passwdlookup(copy, 0);
}
DEF_WEAK(getpwnam);

struct passwd *
HIDDEN(getpwuid)(uid_t uid)
{
    return passwdlookup(NULL, uid);
}
DEF_WEAK(getpwuid);

/* There are no separate real/effective/saved kernel numeric credentials.
 * Only a request that preserves the current view can succeed. Native
 * user transitions still require the existing #c/user or capability API. */
static int
unchanged(unsigned int current, unsigned int a, unsigned int b, unsigned int c)
{
    if ((a == current || a == UINT_MAX) &&
        (b == current || b == UINT_MAX) &&
        (c == current || c == UINT_MAX))
        return 0;
    errno = EPERM;
    return -1;
}

int
setresuid(uid_t r, uid_t e, uid_t s)
{
    return unchanged(getuid(), r, e, s);
}
DEF_STRONG(setresuid);

int
setresgid(gid_t r, gid_t e, gid_t s)
{
    return unchanged(getgid(), r, e, s);
}
DEF_STRONG(setresgid);

int
getresuid(uid_t *r, uid_t *e, uid_t *s)
{
    if (r == NULL || e == NULL || s == NULL) {
        errno = EFAULT;
        return -1;
    }
    *r = *e = *s = getuid();
    return 0;
}
DEF_STRONG(getresuid);

int
getresgid(gid_t *r, gid_t *e, gid_t *s)
{
    if (r == NULL || e == NULL || s == NULL) {
        errno = EFAULT;
        return -1;
    }
    *r = *e = *s = getgid();
    return 0;
}
DEF_STRONG(getresgid);

/* No POSIX supplementary group vector exists; this is not a view of
 * file-server group membership and cannot change native permissions. */
int
getgroups(int count, gid_t *groups)
{
    (void)groups;
    if (count < 0) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}
DEF_STRONG(getgroups);

int
setgroups(int count, const gid_t *groups)
{
    (void)groups;
    if (count == 0)
        return 0;
    errno = count < 0 ? EINVAL : ENOTSUP;
    return -1;
}
DEF_STRONG(setgroups);
