# Plan10 vmfs: Phase 4 handoff

## Existing components

- `vm.c`: native mmap, unmap, protection, immutable, inheritance.
- `vmmap.c`: sorted process virtual ranges, separate from legacy seg[].
- `vmobject.c`: backing, views, offsets, COW, view lifetime.
- `vmpager.c`: kernel page supply boundary, anonymous zero-fill/legacy swap.
- `fault.c`: permission checks, page supply, COW and MMU installation.
- `vmabi.h` / `sys/src/libc/9syscall/vm.h`: native ABI; no new syscall here.

No public object handle, object registration, external pager IPC, file-backed
mmap or writeback exists yet. Opening a 9P file does not make it mappable.

## Phase 4: userspace control plane first

Suggested server: `sys/src/cmd/vmfs/` with `main.c`, `fs.c`, `object.c`,
`policy.c`, `vmfs.h`, `Plan9.mk`. Link lib9c/lib9p. Use an existing service
publishing/mount mechanism. Keep the server's memory and request buffers
independent of external paging; boot and anonymous mmap must not need vmfs.

Suggested namespace (proposal, not implemented ABI):

    /mnt/vm/clone              open creates a server-side object, returns id
    /mnt/vm/ctl                service controls
    /mnt/vm/stat               service statistics
    /mnt/vm/objects/<id>/ctl   configuration
    /mnt/vm/objects/<id>/stat  size, type, owner, state
    /mnt/vm/objects/<id>/data  optional backing bytes

IDs are opaque, not kernel pointers or physical addresses. Authenticate and
authorize access; retain references for open fids. Server-side reference
counts do not pin kernel objects. Initially test metadata, backing storage
and policy using ordinary 9P requests; no CPU fault servicing yet.

## Required kernel extensions before external paging

1. Handle table with ownership and independent references. `nview` counts
   Segment instances, not general references. Handles and in-flight requests
   need independent pins even when no mapping view remains.
2. Handle-to-mapping operation: check page alignment, range, permissions,
   protection ceiling and overflow. Use fd/capability authority, not a
   path or arbitrary kernel address. Define a versioned ABI.
3. Bounded request queue: opaque object id, object page index, generation or
   token, operation. Hold references while in flight; coalesce identical
   faults. Never retain an unpinned mapping or raw slot across external I/O.
4. Completion validates token, generation, backing range and request state.
   Reject stale or duplicate completions. Copy from validated buffers or
   controlled page grants, never arbitrary Pte/Page pointers.
5. Cancel/wake requests on disconnect, destruction and unmap. Define fault
   errors and timeouts. Reserve pager resources or keep critical working
   set resident. Never wait for external I/O under map/object/Page locks.
6. Alias-wide TLB invalidation and dirty tracking before shared eviction,
   file writeback or msync. Private file mappings need COW separate from file
   backing. Do not pass non-anonymous objects to the legacy swap writer.

## Locking and verification

Acquire Proc.seglock before the backing lock if both are required. A future
external pager must pin its backing before releasing locks, then revalidate
mapping identity, generation and permissions after wakeup. The existing
callback only supports synchronous in-kernel supply and allocator retry.

UP/NX restrictions, shared swap-out, actual private swap pressure, SMP TLB,
merge, executable/file mappings and remote native /proc/mem remain outstanding.

Test service publication and fid lifetime first; then handle close/dup,
fork/exec/exit, stale handles, disconnect, duplicate completion, cancellation,
queue exhaustion and nested memory pressure when kernel interfaces exist.
Keep vm-native, vm-map, vm-object and vm-malloc as regressions.
