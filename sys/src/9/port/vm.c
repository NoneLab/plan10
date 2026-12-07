#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "error.h"
#include "vmabi.h"

#ifdef PTE_NOEXEC
extern int p9vmnx;

/* Native anonymous mappings; dynamic address map and object
 * backing.  The address-space mutation contract remains UP-only. */
static ulong
vmround(ulong len)
{
	if(len == 0 || len > SEGMAXSIZE)
		error(Ebadarg);
	return PGROUND(len);
}

static void
vmcheck(void)
{
	if(!p9vmnx || conf.nmach != 1)
		error("vm requires uniprocessor NX support");
}

static int
vmprotvalid(ulong prot)
{
	return prot == P9VM_NONE || prot == P9VM_READ ||
		prot == (P9VM_READ | P9VM_WRITE);
}

static int
vmrange(ulong va, ulong len)
{
	return va >= UTZERO && va < USTKTOP &&
		(va & (BY2PG-1)) == 0 && len <= USTKTOP-va;
}

/* Reserve both the actual stack and exec's temporary stack window. */
static int
vmmaprange(ulong va, ulong len)
{
	ulong top = TSTKTOP-USTKSIZE;
	return va >= UTZERO && va < top && (va & (BY2PG-1)) == 0 && len <= top-va;
}

/* args: hint, length, protection, native flags (EXACT, CONCEAL, SHARED). */
long
sysp9vmmap(ulong *arg)
{
	ulong va, len, prot, flags, ceiling;
	int slot;
	Segment *s, *over;

	vmcheck();
	va = arg[0];
	len = vmround(arg[1]);
	prot = arg[2];
	flags = arg[3];
	if(!vmprotvalid(prot) || (flags & ~(P9VM_EXACT | P9VM_CONCEAL | P9VM_SHARED)))
		error(Ebadarg);
	if((flags & P9VM_EXACT) && !vmmaprange(va, len))
		error(Ebadarg);

	qlock(&up->seglock);
	if(waserror()){
		qunlock(&up->seglock);
		nexterror();
	}
	if(!vmmaprange(va, len) || isoverlap(up, va, len) != nil){
		if(flags & P9VM_EXACT)
			error(Esoverlap);
		ceiling = TSTKTOP-USTKSIZE;
		for(;;){
			if(ceiling <= UTZERO || len > ceiling-UTZERO)
				error(Enovmem);
			va = ceiling-len;
			over = isoverlap(up, va, len);
			if(over == nil)
				break;
			ceiling = over->base;
		}
	}
	if(vmmapreserve(up, vmmapcount(up)+1) < 0)
		error(Enovmem);
	s = newvmseg(va, len, (flags & P9VM_SHARED) != 0, 0);
	if(s == nil)
		error(Enovmem);
	s->vmconceal = (flags & P9VM_CONCEAL) != 0;
	memset(s->vmprot, P9VM_PRESENT | prot, s->size);
	slot = vmmaplower(up, va);
	vmmapsplice(up, slot, 0, s, nil);
	poperror();
	qunlock(&up->seglock);
	return va;
}

/* Lock the mapping backing and validate the range before mutation.
 * RFMEM shares the mapping itself, so it remains non-mutable.
 * MAP_SHARED has independent mappings; inheritance changes are deferred. */
enum { Vmprotect, Vmunmap, Vmimmutable, Vminherit };

/* RFMEM mappings cannot be changed independently. Legacy data/BSS
 * accept protection changes but are not owned by the native VM API. */
static int
vmopallowed(Segment *s, int op)
{
	if(s->ref != 1)
		return 0;
	if(!s->vmowned){
		if(op == Vmunmap || op == Vminherit)
			return 0;
		return s == up->seg[DSEG] || s == up->seg[BSEG];
	}
	if(op == Vminherit && s->vmobject != nil && s->vmobject->shared)
		return 0;
	return 1;
}

static Segment*
vmlock(ulong va, ulong len, int op)
{
	Segment *s;
	ulong i, end;

	if(!vmrange(va, len))
		error(Ebadarg);
	s = seg(up, va, 1);
	if(s == nil)
		error(Ebadarg);
	if(len > s->top-va || !vmopallowed(s, op)){
		qunlock(segpagelock(s));
		error(Ebadarg);
	}
	/* Legacy data/BSS may contain page-aligned libc metadata.  Preserve
	 * existing RWX semantics outside the explicit protected range.
	 * Legacy BSS growth preserves these attributes; immutable pages
	 * may not be truncated or detached. */
	if(s->vmprot == nil){
		s->vmprot = malloc(s->size);
		if(s->vmprot == nil){
			qunlock(segpagelock(s));
			error(Enovmem);
		}
		memset(s->vmprot, P9VM_PRESENT | P9VM_READ | P9VM_WRITE | P9VM_EXEC, s->size);
	}
	end = (va-s->base+len)/BY2PG;
	for(i = (va-s->base)/BY2PG; i < end; i++)
		if(!(s->vmprot[i] & P9VM_PRESENT)){
			qunlock(segpagelock(s));
			error(Ebadarg);
		} else if(op != Vmimmutable && (s->vmprot[i] & P9VM_IMMUTABLE)){
			qunlock(segpagelock(s));
			error(Eperm);
		}
	return s;
}

/* Check every covered segment before modifying any.  Only native
 * mappings may span multiple entries; legacy static data stays unchanged. */
static void
vmvalidate(ulong va, ulong len, int op)
{
	Segment *s;
	ulong chunk;
	int native;

	if(!vmrange(va, len))
		error(Ebadarg);
	s = seg(up, va, 0);
	if(s == nil)
		error(Ebadarg);
	native = s->vmowned;
	if(!native && len > s->top-va)
		error(Ebadarg);
	while(len != 0){
		s = seg(up, va, 0);
		if(s == nil || s->vmowned != native)
			error(Ebadarg);
		chunk = s->top-va;
		if(chunk > len)
			chunk = len;
		s = vmlock(va, chunk, op);
		qunlock(segpagelock(s));
		va += chunk;
		len -= chunk;
	}
}

static long
vmmutate(ulong va, ulong len, int op, ulong value)
{
	Segment *s;
	ulong i, end, chunk;

	qlock(&up->seglock);
	if(waserror()){
		qunlock(&up->seglock);
		nexterror();
	}
	vmvalidate(va, len, op);
	/* With the map locked, the validated private Segments cannot be
	 * removed or shared by another process.  The pager skips this map. */
	while(len != 0){
		s = seg(up, va, 1);
		chunk = s->top-va;
		if(chunk > len)
			chunk = len;
		end = (va-s->base+chunk)/BY2PG;
		for(i = (va-s->base)/BY2PG; i < end; i++){
			switch(op){
			case Vmprotect:
				s->vmprot[i] = (s->vmprot[i] & P9VM_ZERO) | P9VM_PRESENT | value;
				break;
			case Vmimmutable:
				s->vmprot[i] |= P9VM_IMMUTABLE;
				break;
			case Vminherit:
				s->vmprot[i] &= ~P9VM_ZERO;
				if(value == P9VM_INHERIT_ZERO)
					s->vmprot[i] |= P9VM_ZERO;
				break;
			}
		}
		qunlock(segpagelock(s));
		va += chunk;
		len -= chunk;
	}
	if(op == Vmprotect)
		flushmmu();
	poperror();
	qunlock(&up->seglock);
	return 0;
}

long
sysp9vmprotect(ulong *arg)
{
	vmcheck();
	if(!vmprotvalid(arg[2]))
		error(Ebadarg);
	return vmmutate(arg[0], vmround(arg[1]), Vmprotect, arg[2]);
}

long
sysp9vmunmap(ulong *arg)
{
	Segment *s, *left, *right;
	ulong va, len, end;
	int first, last, n, i;

	vmcheck();
	va = arg[0];
	len = vmround(arg[1]);
	qlock(&up->seglock);
	if(waserror()){
		qunlock(&up->seglock);
		nexterror();
	}
	vmvalidate(va, len, Vmunmap);
	end = va+len;
	first = vmmaplower(up, va);
	last = vmmaplower(up, end-1);
	n = last-first+1;
	/* Allocate retained fragments before committing.  A whole-entry
	 * unmap allocates nothing, so it remains useful under heap pressure. */
	left = right = nil;
	s = up->vmmap.entry[first];
	if(va > s->base && (left = vmobjectclip(s, s->base, va)) == nil)
		goto nomem;
	s = up->vmmap.entry[last];
	if(end < s->top && (right = vmobjectclip(s, end, s->top)) == nil)
		goto nomem;
	if(vmmapreserve(up, vmmapcount(up)-n+(left != nil)+(right != nil)) < 0)
		goto nomem;

	/* Revoke hardware translations before dropping page references.  The
	 * owner is in this syscall, remote native memory access is disabled,
	 * and the pager cannot enter this map while seglock is held. */
	flushmmu();
	if(n == 1){
		s = up->vmmap.entry[first];
		vmmapsplice(up, first, 1, left, right);
		putseg(s);
	}else{
		for(i = last; i >= first; i--){
			s = up->vmmap.entry[i];
			vmmapsplice(up, i, 1, nil, nil);
			putseg(s);
		}
		vmmapsplice(up, first, 0, left, right);
	}
	poperror();
	qunlock(&up->seglock);
	return 0;

nomem:
	putseg(left);
	putseg(right);
	error(Enovmem);
	return -1;
}

long
sysp9vmimmutable(ulong *arg)
{
	vmcheck();
	return vmmutate(arg[0], vmround(arg[1]), Vmimmutable, 0);
}

long
sysp9vminherit(ulong *arg)
{
	vmcheck();
	if(arg[2] != P9VM_INHERIT_COPY && arg[2] != P9VM_INHERIT_ZERO)
		error(Ebadarg);
	return vmmutate(arg[0], vmround(arg[1]), Vminherit, arg[2]);
}
#endif
