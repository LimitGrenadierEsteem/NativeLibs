# Native Entity Discovery — 2026-12-01

## Decision

Gameplay capabilities remain disabled. This pass examined the actual local
executable and existing diagnostics, not just the host implementation.
No confirmed entity identity, incarnation, native lifetime lock, simulation
safe point, or callable gameplay ABI was established. No real backend was
installed or activated. No unknown native functions were invoked.

## Reproducible read-only analysis

The repository-owned tool ../tools/native_entity_discovery.py inspects the
on-disk AMD64 PE32+ image in a read-only mapping, requires an expected SHA-256,
and rechecks the digest and file metadata before returning results. It emits
only aggregate metadata; no extracted title strings, code, addresses or
asset dumps are stored in the repository. The utility is not a runtime
capability authorization mechanism.

Run from NativePC/NativeScriptHook/tools:

    python -B native_entity_discovery.py "<game-dir>/game_scarlett_master.exe" --expected-sha256 <hash-from-game-adapter-readiness.json>
    python -B -m unittest -v test_native_entity_discovery

The current file matched the SHA-256 and 120181760-byte size in
game-adapter-readiness.json. It has 10 PE sections, 7 raw-backed readable
non-executable sections, and an exception directory declared as 3591084 bytes.
The latter is metadata size, not a count of named functions or proof of ABI.

### Static evidence

Heuristic: bounded MSVC class/struct decorated-type pattern; aligned candidate
type descriptor; signature-1 complete-object-locator candidate with matching
self RVA and in-range hierarchy/base-array fields; vtable prefix linked to
that locator by a preferred-image VA, with a following pointer into an
executable raw-backed section. These checks do not prove a full RTTI graph,
ownership, a valid live object, a function signature, or a call-safe context.
The matcher is intentionally limited to the supported decorated-name pattern.
Names can overlap categories and matching may miss classes without RTTI,
different names, longer names, or unsupported encoding.

| Category | Descriptor candidates | Locator types | Vtable-linked types |
| --- | ---: | ---: | ---: |
| Entity | 0 | 0 | 0 |
| Pool or allocator | 96 | 36 | 36 |
| Player | 11 | 3 | 3 |
| World or scene | 0 | 0 | 0 |
| Simulation or scheduler | 0 | 0 | 0 |

All matched descriptor-pattern candidates: 164. Unique keyword candidates:
96. Unique structurally linked types: 36. Of those, all 36 have standard
library/allocator markers; 34 have middleware markers; all three player
matches have Xbox multiplayer markers, zero have a pool token, zero a RAGE
namespace marker. A separate transient name review confirmed the three
player matches are standard-library allocation/refcount wrappers around
Xbox multiplayer service/manager/activity types. The original type labels
and bytes are intentionally not retained here. The categories are not counts
of actual gameplay entities or allocators.

This is evidence against treating the located names as an Entity Manager.
It is not proof that the title lacks an Entity Manager or that every class
was inspected.

## Symbol and runtime evidence

- Scoped recursive filename inventory of pack, backups, runtime, scripts,
  work, libraries and data returned zero PDB files and zero traversal
  errors. A matching private PDB is still unavailable in the searched
  locations. Other directories and archives were not exhaustively examined.
  A matching basename alone would not prove identity; verify the CodeView
  GUID/age against game-adapter-readiness.json before using symbols.
- Existing logs/cpu-stacks-2.txt and logs/cpu-stacks-3.txt begin with sampling
  phase/thread records and image-relative offsets. Those samples do not
  themselves identify gameplay lifetime or safe phases.
- Existing logs/diagnostic-report.md describes a short run that reached the
  world, then crashed on a null read after approximately 36 seconds. It
  reports an unresolved guest function and high pool memory usage, not
  object identity, incarnation or lifetime.
- docs/performance/hotpath/hotpath-memory-stage2-20261201.md reports two later light-scene
  retests: 1780 and 2105 presents, zero candidate world frames by its draw
  proxy, with the second ending in DEVICE_HUNG. No matched gameplay scene
  was established. Do not treat either trace as an entity lifecycle test.
- A connector lookup for symbol utilities was inconclusive; no claim that
  other debugger/symbol utilities are absent is made.

## Validation

The saved Python tool was run against the current executable, exit 0.
The six synthetic unittest cases passed: positive structural link does not
authorize ABI, name without matching locator, non-executable vtable target,
invalid hierarchy bounds, malformed PE, hash mismatch/read-only input.
The report and unit tests contain no native title data. The previous
protected-reader tests remain separate and synthetic; this pass does not
establish an equivalent real source protection mechanism.

## Live adapter prerequisites

1. Obtain build-matched developer symbols or independently validated native
   subsystem contracts, including the actual calling convention and layout.
2. Establish authoritative entity identity/incarnation and complete lifetime
   notifications (including pool slot reuse), not an allocation total.
3. Establish actual simulation safe point or native pin/lock held across
   validation and owned-value copy; ORIGIN and mapping locks do not suffice.
4. Only then bind an independently versioned read-only backend to the
   existing protected_entity_read.h contract. Keep raw pointers inside
   the verified native protection.
5. On a stable local offline gameplay run, record create, protected read,
   destroy, stale-handle rejection, reuse, new identity and world teardown.
   Compare object identity and snapshots against the verified native source.

No gameplay adapter or API changes, runtime rebuild, deployment, guest
patching or live game launch were performed in this pass.
