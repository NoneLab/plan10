/* Identity presentation and fail-closed credential policy (Phase 4). */
#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "posix-identity: line %d: %s (errno=%d)\n", \
        __LINE__, #x, errno); return 1; \
} } while (0)

int
main(void)
{
    uid_t uid = getuid(), r, e, s;
    gid_t gid = getgid(), gr, ge, gs;
    char name[128], tiny[1];
    struct passwd *pw;

    CHECK(uid != 0 && gid != 0 && uid != (uid_t)-1 && gid != (gid_t)-1);
    CHECK(geteuid() == uid && getegid() == gid);
    CHECK(getlogin_r(name, sizeof(name)) == 0 && name[0] != 0);
    CHECK(getlogin() != NULL && strcmp(getlogin(), name) == 0);
    CHECK(getlogin_r(tiny, sizeof(tiny)) == ERANGE);
    CHECK((pw = getpwnam(name)) != NULL);
    CHECK(strcmp(pw->pw_name, name) == 0 && pw->pw_uid == uid && pw->pw_gid == gid);
    CHECK((pw = getpwnam(pw->pw_name)) != NULL && strcmp(pw->pw_name, name) == 0);
    CHECK((pw = getpwuid(uid)) != NULL && strcmp(pw->pw_name, name) == 0);
    errno = 0;
    CHECK(getpwnam("p9-identity-no-such-user-4") == NULL && errno == 0);
    CHECK(getresuid(&r, &e, &s) == 0 && r == uid && e == uid && s == uid);
    CHECK(getresgid(&gr, &ge, &gs) == 0 && gr == gid && ge == gid && gs == gid);
    CHECK(setresuid(uid, uid, uid) == 0);
    CHECK(setresgid(gid, gid, gid) == 0);
    CHECK(setresuid((uid_t)-1, (uid_t)-1, (uid_t)-1) == 0);
    CHECK(setresuid(0, 0, 0) == -1 && errno == EPERM);
    CHECK(setresgid(0, 0, 0) == -1 && errno == EPERM);
    CHECK(getgroups(0, NULL) == 0 && setgroups(0, NULL) == 0);
    CHECK(setgroups(1, &gid) == -1 && errno == ENOTSUP);
    CHECK(getuid() == uid && getgid() == gid);
    printf("posix-identity: %s uid=%lu gid=%lu\n", name,
        (unsigned long)uid, (unsigned long)gid);
    puts("posix-identity: PASS");
    return 0;
}
