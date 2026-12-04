# Native VM objects (Phase 3)

The existing sorted `Vmmap` owns Segment references. Native Segments are
mapping views: virtual range, per-page protection, and a page offset into a
Vmobject. Legacy Segments still own their original Pte map.

`Vmobject` owns the sparse Pte map and its Page/swap references. Its `nview`
counts distinct Segment instances, not processes. A Segment shared by RFMEM
holds one view even if several processes refer to it. `MAP_SHARED` uses
separate Segment views of the same object; their protection arrays and
unmap operations are independent. Private fork creates a new object and
shares physical pages through the existing COW path. ZERO inheritance omits
resident and swapped page references from the child.

## Lifetime and locking

- `Proc.seglock` protects publication and removal of map entries.
- `segpagelock(s)` returns the native object lock or legacy Segment lock.
- Acquire `Proc.seglock` before the object lock when both are needed.
- Each native mapping has exactly one object view. `viewlink` publishes the
  view in the object list while holding its lock (or before the object is
  exposed). `vmobjectput` removes it when the final Segment reference drops.
- Split prepares new views before publishing them. Dropping provisional
  views on allocation failure leaves the original backing intact. After
  commit, releasing the old view discards only slots no remaining view
  covers. Reusing an unmapped VA creates a new object.
- A slot has one backing reference per object, not per mapping. Private fork
  increments resident/swap references; shared fork does not.
- Pte tables remain allocated until the object dies. A swap-in that drops
  the lock may retain a slot pointer. Resident pages in uncovered slots
  are released immediately, independently of Pte table lifetime.
- `segmapoff` maps a VA into the object coordinate space. Protection indexing
  remains relative to the individual Segment's base.

## Scope and limitations

This is the anonymous object implementation, not a complete POSIX VM or
external pager. System call numbers are unchanged; the new native flag is
P9VM_SHARED. `lib10c` accepts MAP_ANON with exactly one of MAP_PRIVATE and
MAP_SHARED. File descriptors and nonzero offsets remain unsupported.

Native VM still requires UP and NX. Shared objects are excluded from swap-out
until alias-wide TLB invalidation and shared page-in/writeback are verified;
large shared allocations can therefore exhaust physical memory. The emergency
legacy mfreeseg path does not discard native object slots; they are reclaimed
on process exit or unmap. Private object swap integration is not yet verified
under real memory pressure. Native shared mappings do not support minherit
changes, and MAP_FIXED replacement, executable mappings, automatic merge,
remote native /proc/mem access, and file-backed objects are not implemented.
Fork still uses the legacy blocking metadata allocation model. The ordered
map and view list are not designed for unbounded adversarial fragmentation.

## Verification

Build `kernel-verify vmobject-check vmmap-check vm-object-build vm-map-build
vm-native-build vm-malloc-build`. The host object test uses the actual
object implementation with mock allocation, locks, pages and swap records.
It checks allocation failure, rollback, clipping, reference lifetimes, COW
references, ZERO inheritance, shared views and RFMEM reference semantics.
Guest `vm-object` verifies real page contents, partial unmap, remapping,
private fork, shared fork and repeated destruction. Run it alongside the
existing native, map and malloc tests under QEMU with a single CPU.

## Phase 3.5: page supply interface

`segpageslot(s, va, create)` is the common backing-slot lookup. It translates
VA with `segmapoff`, and optionally creates a Pte and extends its scan bounds.
The caller holds `segpagelock(s)` or owns unpublished backing. A returned
slot is borrowed, not an independent object or page reference.

`Vmobject.pager` points to an immutable kernel-owned `Vmpager` table. All
current objects use `vmanonpager`. `vmobjectpagein(&s, va, slot)` is called
from `fixfault` after access checks and slot lookup. Resident pages bypass
its callback. Contract:

- Entry: live native mapping, backing lock held, corresponding object slot.
- Return 0: mapping remains live, lock held, slot owns a resident Page
  reference. `fixfault` handles COW, protection and MMU installation.
- Return -1: lock released, `s` cleared. Discard the slot and restart lookup.
- Swap I/O errors retain the legacy `pio` fault-error behavior. No external
  wait/completion interface exists yet.

`vmobjectcanpageout` permits the existing swap writer only for private
anonymous objects. Call under the backing lock. Shared objects remain
unswappable; no new eviction or TLB protocol is introduced.

See `vmfs-handoff.md` for the Phase 4 integration boundary.
