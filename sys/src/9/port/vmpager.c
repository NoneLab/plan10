#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"

/*
 * The anonymous pager uses the existing physical allocator and swap image.
 * It does not call a filesystem server for a zero-fill fault.
 */
static int
anonpagein(Segment **sp, ulong va, Page **slot)
{
	Segment *s;
	Page *pg;

	s = *sp;
	if(*slot == nil){
		pg = newpage(1, sp, va);
		if(*sp == nil)
			return -1;
		*slot = pg;
	}else if(onswap(*slot))
		pio(s, va, va-s->base, slot);
	return 0;
}

const Vmpager vmanonpager = {
	"anonymous",
	anonpagein,
};

/*
 * Enter with the backing lock held. Success leaves a resident page and
 * the lock held. Retry drops the lock and clears *sp; the caller must
 * discard the slot and restart address lookup. Fatal I/O uses pio's
 * existing fault-error path. No userspace pager may be called here.
 */
int
vmobjectpagein(Segment **sp, ulong va, Page **slot)
{
	const Vmpager *pager;

	assert(*sp != nil && (*sp)->vmobject != nil);
	if(!pagedout(*slot))
		return 0;
	pager = (*sp)->vmobject->pager;
	assert(pager != nil && pager->pagein != nil);
	if(pager->pagein(sp, va, slot) < 0){
		assert(*sp == nil);
		return -1;
	}
	assert(*sp != nil && !pagedout(*slot));
	return 0;
}

/* The legacy swap writer understands anonymous backing only. Shared
 * aliases need an invalidation protocol before this can be relaxed. */
int
vmobjectcanpageout(Vmobject *o)
{
	return o->pager == &vmanonpager && !o->shared;
}
