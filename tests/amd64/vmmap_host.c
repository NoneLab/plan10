/* Host test of the real vmmap.c (mock Segment lifetime only). */
#include "u.h"
#include "../../sys/src/9/port/lib.h"
#include "../../sys/src/9/pc64/mem.h"
#include "../../sys/src/9/pc64/dat.h"
#include "../../sys/src/9/pc64/fns.h"

#define COUNT 1024
static Proc p, child;
static Segment slots[COUNT], legacy, left, right;
static int refs;

void _assert(char *s) { USED(s); __builtin_trap(); }
void *smalloc(ulong n) {
    void *a=malloc(n);
    if(a==nil) __builtin_trap();
    memset(a,0,n);
    return a;
}
Segment *dupseg(Segment *s,int i,int share) {
    USED(i);
    USED(share);
    s->ref++;
    refs++;
    return s;
}
void putseg(Segment *s) {
    if(s==nil || s->ref<=0) __builtin_trap();
    s->ref--;
    refs--;
}
#define CHECK(x) do { if(!(x)) return __LINE__; } while(0)
int main(void)
{
    int i,j,k;
    ulong b;
    Segment *s;
    p.seg[BSEG]=&legacy;
    CHECK(vmmapcount(&p)==0);
    /* Insert in a permutation, verify exact lookups and the gaps. */
    for(i=0;i<COUNT;i++) {
        j=(i*613)%COUNT;
        s=&slots[j]; b=0x100000+3*BY2PG*(ulong)j;
        s->base=b; s->top=b+2*BY2PG; s->ref=1; refs++;
        CHECK(vmmapreserve(&p,vmmapcount(&p)+1)==0);
        k=vmmaplower(&p,b);
        vmmapsplice(&p,k,0,s,nil);
        CHECK(vmmaplookup(&p,b)==s);
        CHECK(vmmapoverlap(&p,b+BY2PG,b+2*BY2PG)==s);
    }
    CHECK(vmmapcount(&p)==COUNT);
    CHECK(segat(&p,BSEG)==&legacy);
    CHECK(vmmaphas(&p,&legacy));
    for(i=0;i<COUNT;i++) {
        s=&slots[i];
        CHECK(segat(&p,NSEG+i)==s);
        CHECK(vmmaplookup(&p,s->top-1)==s);
        CHECK(vmmaplookup(&p,s->top)==nil);
        CHECK(vmmapoverlap(&p,s->top,s->top+BY2PG)==nil);
        CHECK(vmmaphas(&p,s));
    }
    /* Remove alternate entries; reinsert the same range. */
    for(i=COUNT-1;i>=0;i-=2) {
        vmmapsplice(&p,i,1,nil,nil);
        CHECK(vmmaplookup(&p,slots[i].base)==nil);
        CHECK(!vmmaphas(&p,&slots[i]));
        putseg(&slots[i]);
    }
    for(i=1;i<COUNT;i+=2) {
        slots[i].ref=1; refs++;
        vmmapsplice(&p,vmmaplower(&p,slots[i].base),0,&slots[i],nil);
    }
    /* Replace one entry with two fragments. */
    s=&slots[COUNT/2];
    left.base=s->base; left.top=s->base+BY2PG; left.ref=1;
    right.base=left.top; right.top=s->top; right.ref=1;
    CHECK(vmmapreserve(&p,COUNT+1)==0);
    vmmapsplice(&p,COUNT/2,1,&left,&right); refs+=2; putseg(s);
    CHECK(vmmapcount(&p)==COUNT+1);
    CHECK(vmmaplookup(&p,left.base)==&left);
    CHECK(vmmaplookup(&p,right.base)==&right);
    vmmapfork(&child,&p,1);
    CHECK(vmmapcount(&child)==COUNT+1);
    CHECK(vmmaplookup(&child,right.base)==&right && right.ref==2);
    vmmapclear(&p);
    CHECK(vmmapcount(&p)==0 && p.vmmap.entry==nil);
    CHECK(right.ref==1 && vmmaplookup(&child,right.base)==&right);
    vmmapclear(&child);
    CHECK(refs==0 && vmmapcount(&child)==0);
    return 0;
}
