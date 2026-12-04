#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "error.h"
#include "vmabi.h"

/*
 * Native anonymous backing.  A Segment is a view of a page interval in
 * an object.  Object coordinates never change when a view is clipped.
 * The object lock protects its sparse Pte map, view list and view
 * protection metadata.  Lock order: Proc.seglock -> object lock.
 * Legacy segments retain their own lock and page map.
 */
QLock*
segpagelock(Segment *s)
{
	return s->vmobject != nil ? &s->vmobject->lk : &s->lk;
}

Pte**
segpagemap(Segment *s)
{
	return s->vmobject != nil ? s->vmobject->map : s->map;
}

ulong
segmapoff(Segment *s, ulong va)
{
	return va - s->base + s->vmoffset*BY2PG;
}

/* Caller holds segpagelock(s), or owns unpublished backing. The slot is valid only while its
 * backing remains alive; create also updates the Pte scan bounds. */
Page**
segpageslot(Segment *s, ulong va, int create)
{
	ulong off;
	Pte **table, *pte;
	Page **slot;

	assert(va >= s->base && va < s->top);
	off = segmapoff(s, va);
	table = &segpagemap(s)[off/PTEMAPMEM];
	pte = *table;
	if(pte == nil){
		if(!create)
			return nil;
		pte = ptealloc();
		*table = pte;
	}
	slot = &pte->pages[(off%PTEMAPMEM)/BY2PG];
	if(create){
		if(slot < pte->first)
			pte->first = slot;
		if(slot > pte->last)
			pte->last = slot;
	}
	return slot;
}

static void*
vmalloc(ulong size, int wait)
{
	return wait ? smalloc(size) : malloc(size);
}

static Segment*
viewnew(ulong base, ulong npages, int wait)
{
	Segment *s;

	s = vmalloc(sizeof(*s), wait);
	if(s == nil)
		return nil;
	s->vmprot = vmalloc(npages, wait);
	if(s->vmprot == nil){
		free(s);
		return nil;
	}
	s->ref = 1;
	s->type = SG_BSS | SG_CEXEC;
	s->base = base;
	s->top = base + npages*BY2PG;
	s->size = npages;
	s->vmowned = 1;
	s->sema.prev = s->sema.next = &s->sema;
	return s;
}

static Vmobject*
objectnew(ulong npages, int shared, int wait)
{
	Vmobject *o;

	o = vmalloc(sizeof(*o), wait);
	if(o == nil)
		return nil;
	o->pager = &vmanonpager;
	o->npages = npages;
	o->shared = shared;
	o->mapsize = (npages + PTEPERTAB-1)/PTEPERTAB;
	if(o->mapsize <= nelem(o->smallmap))
		o->map = o->smallmap;
	else{
		o->map = vmalloc(o->mapsize*sizeof(Pte*), wait);
		if(o->map == nil){
			free(o);
			return nil;
		}
	}
	return o;
}

/* Caller holds the object lock, or owns a not-yet-published object. */
static void
viewlink(Vmobject *o, Segment *s, ulong offset)
{
	assert(offset <= o->npages && s->size <= o->npages-offset);
	s->vmobject = o;
	s->vmoffset = offset;
	s->vmnext = o->views;
	o->views = s;
	o->nview++;
}

Segment*
newvmseg(ulong base, ulong len, int shared, int wait)
{
	Segment *s;
	Vmobject *o;

	s = viewnew(base, len/BY2PG, wait);
	if(s == nil)
		return nil;
	o = objectnew(s->size, shared, wait);
	if(o == nil){
		free(s->vmprot);
		free(s);
		return nil;
	}
	viewlink(o, s, 0);
	return s;
}

/* Caller holds the source object lock.  No Pte or Page is copied. */
static Segment*
viewclip(Segment *s, ulong base, ulong top, int wait)
{
	Segment *n;
	ulong first;

	assert(base >= s->base && top <= s->top && base < top);
	first = (base-s->base)/BY2PG;
	n = viewnew(base, (top-base)/BY2PG, wait);
	if(n == nil)
		return nil;
	n->vmconceal = s->vmconceal;
	n->flushme = s->flushme;
	memmove(n->vmprot, s->vmprot+first, n->size);
	viewlink(s->vmobject, n, s->vmoffset+first);
	return n;
}

Segment*
vmobjectclip(Segment *s, ulong base, ulong top)
{
	Segment *n;

	qlock(segpagelock(s));
	n = viewclip(s, base, top, 0);
	qunlock(segpagelock(s));
	return n;
}

/* A slot survives as long as any published or provisional view covers it. */
static int
covered(Vmobject *o, ulong index)
{
	Segment *s;

	for(s = o->views; s != nil; s = s->vmnext)
		if(index >= s->vmoffset && index-s->vmoffset < s->size)
			return 1;
	return 0;
}

/* Caller holds o->lk.  Remove the view before testing coverage. */
static void
viewunlink(Vmobject *o, Segment *s)
{
	Segment **link;

	for(link = &o->views; *link != s; link = &(*link)->vmnext)
		assert(*link != nil);
	*link = s->vmnext;
	assert(o->nview != 0);
	o->nview--;
}

/* Release slots no remaining view covers.  Keep Pte tables until
 * object destruction: a swap-in may retain a slot across unlock. */
static void
releaseviewpages(Vmobject *o, ulong start, ulong end)
{
	Pte *pte;
	Page *pg;
	ulong i, j, lo, hi;

	for(i = start/PTEPERTAB; i <= (end-1)/PTEPERTAB; i++){
		pte = o->map[i];
		if(pte == nil)
			continue;
		lo = i*PTEPERTAB;
		hi = lo+PTEPERTAB;
		if(lo < start)
			lo = start;
		if(hi > end)
			hi = end;
		for(j = lo; j < hi; j++){
			pg = pte->pages[j%PTEPERTAB];
			if(pg == nil || covered(o, j))
				continue;
			pte->pages[j%PTEPERTAB] = nil;
			putpage(pg);
		}
	}
}

static void
objectfree(Vmobject *o, Segment *s)
{
	ulong i;

	assert(o->nview == 0 && o->views == nil);
	for(i = 0; i < o->mapsize; i++)
		if(o->map[i] != nil)
			freepte(s, o->map[i]);
	if(o->map != o->smallmap)
		free(o->map);
	free(o);
}

void
vmobjectput(Segment *s)
{
	Vmobject *o;
	int last;

	o = s->vmobject;
	qlock(&o->lk);
	viewunlink(o, s);
	releaseviewpages(o, s->vmoffset, s->vmoffset+s->size);
	last = o->nview == 0;
	qunlock(&o->lk);
	if(last)
		objectfree(o, s);
}

/* Private fork copies backing references, not physical data.  Rebase the
 * child view to offset zero; a clipped parent may start mid-Pte table. */
static void
copybacking(Segment *dst, Segment *src)
{
	Pte *pte;
	Page *pg, **slot;
	ulong i, j;

	for(i = 0; i < src->size; i++){
		j = src->vmoffset+i;
		pte = src->vmobject->map[j/PTEPERTAB];
		if(pte == nil){
			i += PTEPERTAB-1-j%PTEPERTAB;
			continue;
		}
		pg = pte->pages[j%PTEPERTAB];
		if(pg == nil || (src->vmprot[i] & P9VM_ZERO))
			continue;
		slot = segpageslot(dst, dst->base+i*BY2PG, 1);
		if(onswap(pg))
			dupswap(pg);
		else{
			lock(P9_LOCKPTR(pg));
			pg->ref++;
			unlock(P9_LOCKPTR(pg));
		}
		*slot = pg;
	}
}

Segment*
vmobjectfork(Segment *s, int share)
{
	Segment *n;

	qlock(segpagelock(s));
	if(share){
		/* RFMEM retains the original Plan 9 mapping-sharing semantics. */
		incref(P9_REFPTR(s));
		n = s;
	}else if(s->vmobject->shared){
		/* MAP_SHARED: separate protections, same backing. */
		n = viewclip(s, s->base, s->top, 1);
	}else{
		n = newvmseg(s->base, s->top-s->base, 0, 1);
		n->vmconceal = s->vmconceal;
		n->flushme = s->flushme;
		memmove(n->vmprot, s->vmprot, s->size);
		copybacking(n, s);
		if(s->ref > 1)
			procflushseg(s);
	}
	qunlock(segpagelock(s));
	return n;
}
