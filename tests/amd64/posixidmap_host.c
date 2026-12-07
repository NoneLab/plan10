/* Test the real userspace mapping parser; no authentication is simulated. */
#include "../../sys/src/lib10c/src/native_idmap.h"
#include <assert.h>
#include <stdio.h>

static int
parse(const char *input, const char *name, unsigned int uid, Idrecord *r)
{
    static char data[IDMAP_BYTES + 1];
    assert(strlen(input) < sizeof(data));
    strcpy(data, input);
    return idlookup(data, name, uid, r);
}

int
main(void)
{
    const char *valid = "# namespace-local IDs\n"
        "alice:1001:100:/usr/alice:/bin/rc\n"
        "bob:1002:100:/usr/bob:/bin/ksh\n";
    Idrecord r;

    assert(parse(valid, "alice", 0, &r) == 1);
    assert(r.uid == 1001 && r.gid == 100);
    assert(strcmp(r.home, "/usr/alice") == 0);
    assert(parse(valid, NULL, 1002, &r) == 1);
    assert(strcmp(r.name, "bob") == 0);
    assert(parse(valid, "unknown", 0, &r) == 0);
    assert(parse("", "alice", 0, &r) == 0);
    assert(parse("alice:1:1::", "alice", 0, &r) == 1);
    assert(parse("a:1:1::\na:2:1::\n", "a", 0, &r) == -1);
    assert(parse("a:1:1::\nb:1:2::\n", "a", 0, &r) == -1);
    assert(parse("a:0:1::\n", "a", 0, &r) == -1);
    assert(parse("a:1:0::\n", "a", 0, &r) == -1);
    assert(parse("a:65534:1::\n", "a", 0, &r) == -1);
    assert(parse("a:4294967295:1::\n", "a", 0, &r) == -1);
    assert(parse("a:4294967296:1::\n", "a", 0, &r) == -1);
    assert(parse("a:-1:1::\n", "a", 0, &r) == -1);
    assert(parse("a:1:1:relative:/bin/rc\n", "a", 0, &r) == -1);
    assert(parse("../a:1:1::\n", "a", 0, &r) == -1);
    assert(parse("a:1:1::\nmalformed\n", "a", 0, &r) == -1);
    puts("POSIX identity mapping host test: PASS");
    return 0;
}
