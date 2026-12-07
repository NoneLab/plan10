/* Exercise the actual VM object implementation without hardware paging. */
#include "u.h"
#include "../../sys/src/9/port/lib.h"
#include "../../sys/src/9/pc64/mem.h"
#include "../../sys/src/9/pc64/dat.h"
#include "../../sys/src/9/pc64/fns.h"
#include "../../sys/src/9/port/vmabi.h"

#undef malloc
#undef free
extern void *calloc(ulong, ulong);
extern void free(void*);
static int allocations, fail_after = -1;
static int swaprefs;
static Page a, b, c, resident;
static int retryalloc, pageins, swapins;

void _assert(char *s) { USED(s); __builtin_trap(); }
void *testmalloc(ulong n)
{
	void *p;
	if(fail_after == 0)
		return nil;
	if(fail_after > 0)
		fail_after--;
	p = calloc(1, n);
	if(p != nil)
		allocations++;
	return p;
}
void testfree(void *p)
{
	if(p != nil){
		allocations--;
		free(p);
	}
}
void *smalloc(ulong n) { void *p = testmalloc(n); assert(p != nil); return p; }
void qlock(QLock *q) { assert(!q->locked); q->locked = 1; }
void qunlock(QLock *q) { assert(q->locked); q->locked = 0; }
int lock(Lock *l) { USED(l); return 0; }
void unlock(Lock *l) { USED(l); }
long incref(Ref *r) { return ++r->ref; }
void procflushseg(Segment *s) { USED(s); }
void dupswap(Page *p) { assert(onswap(p)); swaprefs++; }
void putpage(Page *p)
{
	if(onswap(p)){
		assert(swaprefs > 0);
		swaprefs--;
	}else{
		assert(p->ref > 0);
		p->ref--;
	}
}
/* Model the allocator's actual lock-drop/retry contract. */
Page *newpage(int clear, Segment **sp, ulong va)
{
	USED(va);
	assert(clear && (*sp)->vmobject->lk.locked);
	pageins++;
	if(retryalloc){
		qunlock(segpagelock(*sp));
		*sp = nil;
		return nil;
	}
	assert(resident.ref == 0);
	resident.ref = 1;
	return &resident;
}
void pio(Segment *s, ulong va, ulong off, Page **p)
{
	assert(s->vmobject->lk.locked && off == va-s->base);
	assert(onswap(*p) && swaprefs > 0 && resident.ref == 0);
	swaprefs--;
	swapins++;
	resident.ref = 1;
	*p = &resident;
}
Pte *ptealloc(void)
{
	Pte *p = smalloc(sizeof(*p));
	p->first = p->pages+PTEPERTAB;
	p->last = p->pages;
	return p;
}
void freepte(Segment *s, Pte *p)
{
	int i;
	USED(s);
	for(i = 0; i < PTEPERTAB; i++)
		if(p->pages[i] != nil)
			putpage(p->pages[i]);
	testfree(p);
}
static void drop(Segment *s)
{
	if(--s->ref != 0)
		return;
	vmobjectput(s);
	testfree(s->vmprot);
	testfree(s);
}
static Page **slot(Segment *s, ulong index)
{
	Page **p;

	qlock(segpagelock(s));
	p = segpageslot(s, s->base+index*BY2PG, 1);
	qunlock(segpagelock(s));
	return p;
}
#define CHECK(x) do { if(!(x)) return __LINE__; } while(0)
int main(void)
{
	Segment *s, *left, *right, *child, *faultseg;
	Page **faultslot;
	Vmobject *o;
	ulong base = 0x40000000, pg = BY2PG, n = PTEPERTAB;

	/* Failure at each allocation must leave no object or view behind. */
	for(int i = 0; i < 4; i++){
		fail_after = i;
		CHECK(newvmseg(base, (SSEGMAPSIZE+1)*n*pg, 0, 0) == nil);
		CHECK(allocations == 0);
	}
	fail_after = -1;
	s = newvmseg(base, (n+3)*pg, 0, 0);
	CHECK(s != nil);
	o = s->vmobject;
	qlock(segpagelock(s));
	CHECK(segpageslot(s, base, 0) == nil);
	CHECK(o->map[0] == nil);
	qunlock(segpagelock(s));
	a.ref = b.ref = c.ref = 1;
	*slot(s, 0) = &a;
	*slot(s, n-1) = &b;
	*slot(s, n) = (Page*)(pg|PG_ONSWAP);
	swaprefs = 1;
	*slot(s, n+1) = &c;
	child = vmobjectfork(s, 0);
	CHECK(swaprefs == 2 && *slot(child, n) == *slot(s, n));
	drop(child);
	CHECK(swaprefs == 1 && a.ref == 1 && b.ref == 1 && c.ref == 1);
	/* Both provisional clip failure and rollback keep all source pages. */
	fail_after = 1;
	CHECK(vmobjectclip(s, base, base+pg) == nil && o->nview == 1);
	fail_after = -1;
	left = vmobjectclip(s, base, base+(n-1)*pg);
	CHECK(left != nil);
	drop(left);
	CHECK(a.ref == 1 && b.ref == 1 && c.ref == 1 && swaprefs == 1);
	left = vmobjectclip(s, base, base+(n-1)*pg);
	right = vmobjectclip(s, base+(n+1)*pg, s->top);
	CHECK(left->vmobject == o && right->vmobject == o && o->nview == 3);
	CHECK(segmapoff(right, right->base) == (n+1)*pg);
	drop(s);
	CHECK(o->nview == 2 && b.ref == 0 && swaprefs == 0);
	CHECK(*slot(left, 0) == &a && *slot(right, 0) == &c);
	child = vmobjectfork(right, 0);
	CHECK(child->vmobject != o && child->vmoffset == 0 && c.ref == 2);
	CHECK(*slot(child, 0) == &c);
	drop(child);
	right->vmprot[0] = P9VM_ZERO;
	child = vmobjectfork(right, 0);
	CHECK(*slot(child, 0) == nil && c.ref == 1);
	drop(child);
	drop(left);
	drop(right);
	CHECK(allocations == 0 && a.ref == 0 && c.ref == 0);

	/* Shared fork: distinct protection arrays, overlapping object views. */
	s = newvmseg(base, 3*pg, 1, 0);
	o = s->vmobject;
	b.ref = 1;
	*slot(s, 1) = &b;
	child = vmobjectfork(s, 0);
	CHECK(child != s && child->vmobject == o && o->nview == 2);
	CHECK(segpagelock(child) == segpagelock(s));
	child->vmprot[1] = P9VM_READ;
	CHECK(s->vmprot[1] == 0 && *slot(child, 1) == &b && b.ref == 1);
	left = vmobjectclip(s, base, base+pg);
	right = vmobjectclip(s, base+2*pg, s->top);
	drop(s);
	CHECK(b.ref == 1 && *slot(child, 1) == &b);
	drop(child);
	CHECK(b.ref == 0);
	child = vmobjectfork(left, 1);
	CHECK(child == left && left->ref == 2);
	drop(left);
	drop(child);
	drop(right);
	CHECK(allocations == 0);

	/* Pager: clipped coordinates, retry, resident fast path and swap-in. */
	s = newvmseg(base, 3*pg, 0, 0);
	right = vmobjectclip(s, base+pg, s->top);
	CHECK(right != nil && right->vmoffset == 1);
	drop(s);
	qlock(segpagelock(right));
	CHECK(vmobjectcanpageout(right->vmobject));
	faultseg = right;
	faultslot = segpageslot(right, right->base, 1);
	retryalloc = 1;
	CHECK(vmobjectpagein(&faultseg, right->base, faultslot) == -1);
	CHECK(faultseg == nil && !right->vmobject->lk.locked && pageins == 1);
	retryalloc = 0;
	qlock(segpagelock(right));
	faultseg = right;
	faultslot = segpageslot(right, right->base, 1);
	CHECK(vmobjectpagein(&faultseg, right->base, faultslot) == 0);
	CHECK(*faultslot == &resident && pageins == 2 && right->vmobject->lk.locked);
	CHECK(vmobjectpagein(&faultseg, right->base, faultslot) == 0 && pageins == 2);
	putpage(*faultslot);
	*faultslot = (Page*)(pg|PG_ONSWAP);
	swaprefs = 1;
	CHECK(vmobjectpagein(&faultseg, right->base, faultslot) == 0);
	CHECK(swapins == 1 && swaprefs == 0 && *faultslot == &resident);
	qunlock(segpagelock(right));
	drop(right);
	CHECK(resident.ref == 0 && allocations == 0);
	s = newvmseg(base, pg, 1, 0);
	qlock(segpagelock(s));
	CHECK(!vmobjectcanpageout(s->vmobject));
	qunlock(segpagelock(s));
	drop(s);
	CHECK(allocations == 0);
	return 0;
}
