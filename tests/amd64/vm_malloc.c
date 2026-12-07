/* Native guest regression: link only the actual OpenBSD-based lib10c. */
#include <sys/mman.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void
say(const char *s)
{
    size_t n = strlen(s);
    while (n != 0) {
        ssize_t r = write(1, s, n);
        if (r <= 0)
            _exit(2);
        s += r;
        n -= (size_t)r;
    }
}

static void
fail(const char *s)
{
    say("vm-malloc: FAIL: ");
    say(s);
    say("\n");
    _exit(1);
}
#define CHECK(x) do { if (!(x)) fail(#x); } while (0)

static void
fill(unsigned char *p, size_t n, unsigned int seed)
{
    size_t i;
    for (i = 0; i < n; ++i)
        p[i] = (unsigned char)(i * 13U + seed);
}

static void
verify(const unsigned char *p, size_t n, unsigned int seed)
{
    size_t i;
    for (i = 0; i < n; ++i)
        CHECK(p[i] == (unsigned char)(i * 13U + seed));
}

int
main(void)
{
    unsigned char seed[32], *p, *q, *live[16];
    size_t i, j, n;
    static const size_t sizes[] = {1, 16, 63, 256, 1023, 4095,
        4096, 4097, 16384, 262144, 1048576};
    volatile size_t huge = (size_t)-1;

    say("vm-malloc: entropy\n");
    if (getentropy(seed, sizeof(seed)) != 0) {
        if (errno == ENOSYS)
            say("vm-malloc: BLOCKED: RDSEED not exposed by CPU\n");
        else
            say("vm-malloc: BLOCKED: getentropy failed\n");
        _exit(77);
    }
    explicit_bzero(seed, sizeof(seed));

    say("vm-malloc: public VM wrappers\n");
    n = (size_t)getpagesize();
    CHECK(n == 4096);
    p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    CHECK(p != MAP_FAILED);
    CHECK(p[0] == 0 && p[n - 1] == 0);
    p[n - 1] = 0x5a;
    CHECK(mprotect(p, n, PROT_READ) == 0);
    CHECK(p[n - 1] == 0x5a);
    CHECK(mprotect(p, n, PROT_READ | PROT_WRITE) == 0);
    CHECK(munmap(p, n) == 0);
    errno = 0;
    CHECK(mprotect(p, n, PROT_READ) == -1 && errno == EINVAL);

    say("vm-malloc: public MAP_SHARED wrapper\n");
    p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED, -1, 0);
    CHECK(p != MAP_FAILED && p[0] == 0);
    p[0] = 0xa5;
    CHECK(mprotect(p, n, PROT_READ) == 0 && p[0] == 0xa5);
    CHECK(munmap(p, n) == 0);
    errno = 0;
    CHECK(mmap(NULL, n, PROT_READ, MAP_ANON | MAP_SHARED | MAP_PRIVATE,
        -1, 0) == MAP_FAILED && errno == ENOTSUP);

    say("vm-malloc: malloc/init and size classes\n");
    for (i = 0; i < sizeof(sizes)/sizeof(sizes[0]); ++i) {
        n = sizes[i];
        p = malloc(n);
        CHECK(p != NULL);
        fill(p, n, 17);
        verify(p, n, 17);
        free(p);
    }

    say("vm-malloc: calloc\n");
    p = calloc(257, 19);
    CHECK(p != NULL);
    for (i = 0; i < 257 * 19; ++i)
        CHECK(p[i] == 0);
    free(p);
    errno = 0;
    CHECK(calloc(huge, 2) == NULL && errno == ENOMEM);

    say("vm-malloc: realloc grow/shrink\n");
    p = malloc(4097);
    CHECK(p != NULL);
    fill(p, 4097, 23);
    q = realloc(p, 65537);
    CHECK(q != NULL);
    p = q;
    verify(p, 4097, 23);
    fill(p, 65537, 42);
    q = realloc(p, 512);
    CHECK(q != NULL);
    p = q;
    verify(p, 512, 42);
    free(p);
    free(NULL);

    say("vm-malloc: bounded allocation reuse\n");
    for (j = 0; j < 24; ++j) {
        for (i = 0; i < 16; ++i) {
            n = 32 + i * 29;
            live[i] = malloc(n);
            CHECK(live[i] != NULL);
            fill(live[i], n, (unsigned int)(i + j));
        }
        for (i = 16; i != 0; --i) {
            n = 32 + (i - 1) * 29;
            verify(live[i - 1], n, (unsigned int)(i - 1 + j));
            free(live[i - 1]);
        }
    }
    say("vm-malloc: PASS\n");
    return 0;
}
