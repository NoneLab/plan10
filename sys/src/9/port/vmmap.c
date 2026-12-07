#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "error.h"

/* The native VM map is an ordered, dynamically sized array.  The
 * process seglock serializes mutations and pager iteration.  Read-only
 * lookup of one's own map needs no seglock (the pc64 VM is UP-only).
 * Entries own one Segment reference.  Legacy seg[] is not part of it. */
int
vmmapcount(Proc *p)
{
	return p->vmmap.n;
}

Segment*
segat(Proc *p, int i)
{
	if(i < NSEG)
		return p->seg[i];
	i -= NSEG;
	if(i >= p->vmmap.n)
		return nil;
	return p->vmmap.entry[i];
}

/* First entry with top > va; also the insertion point for a gap. */
int
vmmaplower(Proc *p, ulong va)
{
	int lo, hi, mid;

	lo = 0;
	hi = p->vmmap.n;
	while(lo < hi){
		mid = lo + (hi-lo)/2;
		if(p->vmmap.entry[mid]->top <= va)
			lo = mid+1;
		else
			hi = mid;
	}
	return lo;
}

Segment*
vmmaplookup(Proc *p, ulong va)
{
	int i;
	Segment *s;

	i = vmmaplower(p, va);
	if(i == p->vmmap.n)
		return nil;
	s = p->vmmap.entry[i];
	return s->base <= va ? s : nil;
}

Segment*
vmmapoverlap(Proc *p, ulong va, ulong end)
{
	int i;

	i = vmmaplower(p, va);
	if(i < p->vmmap.n && p->vmmap.entry[i]->base < end)
		return p->vmmap.entry[i];
	return nil;
}

int
vmmaphas(Proc *p, Segment *s)
{
	int i;

	for(i = 0; i < NSEG; i++)
		if(p->seg[i] == s)
			return 1;
	return vmmaplookup(p, s->base) == s;
}

/* Allocation happens before publication.  Failure leaves the map intact. */
int
vmmapreserve(Proc *p, int n)
{
	Vmmap *v;
	Segment **a, **old;
	int cap;

	v = &p->vmmap;
	if(n <= v->cap)
		return 0;
	cap = v->cap ? v->cap : 16;
	while(cap < n){
		if(cap > 0x3fffffff)
			return -1;
		cap *= 2;
	}
	a = malloc((ulong)cap * sizeof(*a));
	if(a == nil)
		return -1;
	if(v->n != 0)
		memmove(a, v->entry, v->n * sizeof(*a));
	old = v->entry;
	v->entry = a;
	v->cap = cap;
	free(old);
	return 0;
}

/* Replace [i,i+remove) by up to two ordered fragments.  Caller holds
 * seglock, has reserved capacity, and owns the removed references. */
void
vmmapsplice(Proc *p, int i, int remove, Segment *left, Segment *right)
{
	Vmmap *v;
	int add, tail, n;

	v = &p->vmmap;
	add = (left != nil) + (right != nil);
	tail = v->n-i-remove;
	n = v->n-remove+add;
	assert(i >= 0 && remove >= 0 && tail >= 0 && n <= v->cap);
	if(tail != 0)
		memmove(v->entry+i+add, v->entry+i+remove, tail*sizeof(*v->entry));
	if(left != nil)
		v->entry[i++] = left;
	if(right != nil)
		v->entry[i] = right;
	v->n = n;
}

void
vmmapclear(Proc *p)
{
	Segment **a;
	int i, n;

	a = p->vmmap.entry;
	n = p->vmmap.n;
	p->vmmap.n = 0;
	p->vmmap.entry = nil;
	p->vmmap.cap = 0;
	for(i = 0; i < n; i++)
		putseg(a[i]);
	free(a);
}

/* Fork already serializes child construction using its seglock.  Like
 * legacy dupseg, private copies share physical pages through COW. */
void
vmmapfork(Proc *dst, Proc *src, int share)
{
	int i, n;
	Segment *s;

	n = src->vmmap.n;
	if(n == 0)
		return;
	dst->vmmap.entry = smalloc((ulong)n*sizeof(Segment*));
	dst->vmmap.cap = n;
	for(i = 0; i < n; i++){
		s = src->vmmap.entry[i];
		dst->vmmap.entry[i] = dupseg(s, SEG1, share);
		dst->vmmap.n++;
	}
}
