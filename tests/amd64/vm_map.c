/* Real guest test; no allocator dependency. */
#include "../../sys/src/libc/9syscall/sys.h"
#include "../../sys/src/libc/9syscall/vm.h"
#include "../../sys/src/libc/amd64/syscall.h"
#define CALL(n,a,b,c,d) p9_syscall5(n,(unsigned long)(a),(unsigned long)(b), \
    (unsigned long)(c),(unsigned long)(d),0)
#define PG 4096UL
#define RW (P9VM_READ | P9VM_WRITE)
#define COUNT 1024
#define EXEC_VA 0x4000000000UL
static volatile unsigned char *maps[COUNT];
static volatile unsigned char data[PG] __attribute__((aligned(PG))) = {1};
static void say(const char *s)
{
    unsigned long n=0;
    while(s[n]) n++;
    CALL(PWRITE,1,s,n,-1L);
}
static void finish(const char *s) __attribute__((noreturn));
static void finish(const char *s)
{
    if(s) say(s);
    CALL(EXITS,s,0,0,0);
    __builtin_trap();
}
#define CHECK(x) do { if(!(x)) finish("vm-map: FAIL: " #x "\n"); } while(0)
static int contains(const char *s, const char *needle)
{
    for(; *s; s++) {
        unsigned long i=0;
        while(needle[i] && s[i]==needle[i]) i++;
        if(!needle[i]) return 1;
    }
    return 0;
}
static void childwait(const char *expected)
{
    char msg[256];
    long n=CALL(AWAIT,msg,sizeof(msg)-1,0,0);
    CHECK(n>0 && n<(long)sizeof(msg));
    msg[n]=0;
    CHECK(contains(msg,expected));
}
int main(int argc, char **argv)
{
    long r, child;
    unsigned long i;
    volatile unsigned char *p;
    /* A fresh exec must not retain the inherited native address map. */
    if(argc == 2 && contains(argv[1], "exec-child")) {
        r=CALL(P9VMMAP,EXEC_VA,PG,RW,P9VM_EXACT);
        CHECK(r==EXEC_VA);
        p=(volatile unsigned char *)(unsigned long)r;
        CHECK(p[0]==0);
        finish("map-exec-ok\n");
    }
    say("vm-map: 1024 live mappings\n");
    for(i=0;i<COUNT;i++) {
        r=CALL(P9VMMAP,0,PG,RW,0);
        CHECK(r>0);
        maps[i]=(volatile unsigned char *)(unsigned long)r;
        if(i%16==0) maps[i][0]=(unsigned char)(i/16+1);
    }
    for(i=0;i<COUNT;i++) {
        if(i%16==0) CHECK(maps[i][0]==(unsigned char)(i/16+1));
        CHECK(CALL(P9VMMAP,maps[i],PG,RW,P9VM_EXACT)==-1);
    }
    for(i=0;i<COUNT;i+=2) CHECK(CALL(P9VMUNMAP,maps[i],PG,0,0)==0);
    for(i=0;i<COUNT;i+=2) CHECK(CALL(P9VMMAP,maps[i],PG,RW,P9VM_EXACT)==(long)maps[i]);
    for(i=0;i<COUNT;i++) CHECK(CALL(P9VMUNMAP,maps[i],PG,0,0)==0);
    say("vm-map: middle split and re-map across Pte tables\n");
    r=CALL(P9VMMAP,0,1026*PG,RW,0);
    CHECK(r>0); p=(volatile unsigned char *)(unsigned long)r;
    p[0]=0x11; p[510*PG]=0x22; p[511*PG]=0x33;
    p[512*PG]=0x44; p[513*PG]=0x55; p[1025*PG]=0x66;
    CHECK(CALL(P9VMUNMAP,p+511*PG,2*PG,0,0)==0);
    CHECK(p[0]==0x11 && p[510*PG]==0x22 && p[513*PG]==0x55 && p[1025*PG]==0x66);
    CHECK(CALL(P9VMMAP,p+511*PG,2*PG,RW,P9VM_EXACT)==r+511*PG);
    CHECK(p[511*PG]==0 && p[512*PG]==0);
    CHECK(CALL(P9VMPROTECT,p+510*PG,4*PG,P9VM_READ,0)==0);
    CHECK(CALL(P9VMPROTECT,p+510*PG,4*PG,RW,0)==0);
    say("vm-map: fork/COW of split map\n");
    child=CALL(RFORK,1<<4,0,0,0);
    CHECK(child>=0);
    if(!child) {
        CHECK(p[513*PG]==0x55);
        p[513*PG]=0xaa;
        CHECK(CALL(P9VMUNMAP,p,1026*PG,0,0)==0);
        CHECK(CALL(P9VMMAP,p,1026*PG,RW,P9VM_EXACT)==r);
        CHECK(p[513*PG]==0);
        finish("map-child-ok\n");
    }
    childwait("map-child-ok");
    CHECK(p[513*PG]==0x55);
    CHECK(CALL(P9VMUNMAP,p,1026*PG,0,0)==0);
    say("vm-map: RFMEM lifetime and exec cleanup\n");
    r=CALL(P9VMMAP,EXEC_VA,PG,RW,P9VM_EXACT);
    CHECK(r==EXEC_VA); p=(volatile unsigned char *)(unsigned long)r;
    p[0]=0x42;
    CHECK(CALL(SEGATTACH,0,"memory",EXEC_VA,PG)==-1);
    child=CALL(RFORK,(1<<4)|(1<<5),0,0,0);
    CHECK(child>=0);
    if(!child) {
        CHECK(p[0]==0x42);
        CHECK(CALL(P9VMUNMAP,p,PG,0,0)==-1);
        p[0]=0x43;
        finish("map-shared-ok\n");
    }
    childwait("map-shared-ok");
    CHECK(p[0]==0x43);
    child=CALL(RFORK,1<<4,0,0,0);
    CHECK(child>=0);
    if(!child) {
        char *args[]={"vm-map", "exec-child", (char *)0};
        CALL(EXEC,"/bin/vm-map",args,0,0);
        finish("vm-map: exec failed\n");
    }
    childwait("map-exec-ok");
    CHECK(p[0]==0x43);
    CHECK(CALL(P9VMUNMAP,p,PG,0,0)==0);
    say("vm-map: immutable cross-entry preflight\n");
    r=CALL(P9VMMAP,0,3*PG,RW,0);
    CHECK(r>0); p=(volatile unsigned char *)(unsigned long)r;
    CHECK(CALL(P9VMUNMAP,p+PG,PG,0,0)==0);
    CHECK(CALL(P9VMMAP,p+PG,PG,RW,P9VM_EXACT)==r+PG);
    p[0]=0x77; p[PG]=0x88; p[2*PG]=0x99;
    CHECK(CALL(P9VMIMMUTABLE,p+PG,PG,0,0)==0);
    CHECK(CALL(P9VMUNMAP,p,3*PG,0,0)==-1);
    CHECK(p[0]==0x77 && p[PG]==0x88 && p[2*PG]==0x99);
    CHECK(CALL(P9VMPROTECT,p,3*PG,P9VM_NONE,0)==-1);
    CHECK(p[0]==0x77 && p[2*PG]==0x99);
    CHECK(data[0]==1);
    say("vm-map: PASS\n");
    finish(0);
}
void exits(const char *s) { finish(s); }
