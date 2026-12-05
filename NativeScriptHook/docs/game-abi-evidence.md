# Game Native API: evidence and adapter boundary

Date: 2026-12-01. This is a bounded source audit, not a confirmed gameplay ABI.
Entity, Player and World capabilities must remain unavailable until a verified
adapter supplies their data and lifetime contract. No game function address,
layout, signature or gameplay field is introduced by this work.

The [verified-adapter follow-up](game-adapter-followup-2026-12-01.md) records
subsequent executable identity measurements and candidate checks. Its
[machine-readable evidence record](game-adapter-readiness.json) is documentation,
not a runtime capability manifest.

## Sources inspected

| Source | Observation | Consequence |
| --- | --- | --- |
| [ABI contract manifest](../../../docs/abi-contracts/manifest.json) | Twelve platform/middleware DLL export contracts, with original DLL hashes and export slots: AcpHal, Bink2Scarlett, XCRDAPI, XboxBvhBuilder, FidelityFX loader/upscaler, chad, d3d12_xs, libHttpClient, xapu, xg_xs and xmem. | This manifest does not describe entity identity, destruction or player/world data. Export lists alone also do not establish C++ object lifetime. |
| [Title crate](../../../engine/crates/scarlett-game/src/lib.rs) | The initial audit found an empty KNOWN_BUILDS table. The [follow-up](game-adapter-followup-2026-12-01.md) registered the measured PC auto-profile BLAKE3 identity. | Recognition identifies the on-disk input only. No gameplay adapter ABI or capability is established. |
| [Native input bridge](../../../engine/crates/scarlett-hle/src/modules/gameinput/native_input.rs) | Describes a version-guarded keyboard/mouse bridge for Xbox v1.0.2.1, with probe/on modes and explicit limits on unverified units. | Input interoperability is not evidence for a gameplay entity interface. The existing game's addresses are neither extended nor reused here. |
| [Frontend bridge](../../../engine/crates/scarlett-hle/src/modules/gameinput/native_frontend_bridge.rs) | configure() validates focus/geometry contracts. process() requires borrowed pointers to belong to the current native map-dispatch call stack, prevents reentrant processing, and forbids holding Rust locks across guest callbacks. | This is a call-scoped UI borrowing contract. It does not authorize caching entity pointers across frames. |
| [Frontend focus](../../../engine/crates/scarlett-hle/src/modules/gameinput/native_frontend_focus.rs) | The documented preconditions restrict use to a current native map invocation. Its documented postcondition forbids object reads after Accept returns. | Existing UI object identity and ownership checks cannot be promoted to Entity Handles without a separate lifetime proof. |
| [Asset policy](../../../engine/docs/asset-policy.md) | Allows original interoperability code, build identities, per-build offsets, short locating signatures, constants and synthetic fixtures. Forbids game dumps/decompiled output/extracted tables in the repository. | Keep evidence here as conclusions and provenance; keep any future derived binary research outside the repository. |

The native input/frontend source was inspected for its stated scope and
preconditions. Its underlying game ABI was not independently revalidated in this
audit.

## Search coverage and limits

Successful bounded text searches reported no EntityManager matches in:

- engine/apps/scarlett/src: 13 files, 216482 bytes.
- engine/crates/scarlett-game/src: 4 files, 66069 bytes.
- engine/crates/scarlett-hle/src: 66 files, 1507815 bytes.
- engine/crates/scarlett-hle/src/modules/gameinput: 22 files, 609643 bytes.
- engine/docs: 7 files, 68780 bytes.

Separate successful searches found no CPed or CEntity matches in the reported
HLE source scan, and no CPed matches in the reported gameinput scan.
These are literal-name searches over the tool-reported scope, not a proof that
equivalent unnamed interfaces do not exist. Several broader calls failed with
connector errors and are not counted as evidence.

No executable disassembly, symbol-to-callsite validation, entity creation/reuse
trace or in-game thread/lifetime test was completed. No gameplay Entity Manager,
local-player source or world-event source is confirmed by this audit.

## Host handle foundation

[entity_handles.h](../src/entity_handles.h) is internal host infrastructure. It
owns copied identity values only: source_id, incarnation and adapter-defined
kind. It contains no game pointer and performs no game memory read. It is not
exported in the ASI ABI and does not enable a gameplay capability.

A handle contains a host domain, a slot and a generation. Every table and reset
receives a fresh host domain. Erasure advances a slot generation; an exhausted
generation retires its slot. Exhausted domain IDs leave the table unavailable.
Counter values never wrap into previously issued identities.

Unknown incarnation/kind values are rejected. A live source cannot silently
change incarnation or kind. A verified adapter must first erase the previous
identity, or reset the domain for a world/session transition. Validation and
identity copying happen under one mutex; failed resolution leaves the output
untouched. Expected-kind checks reject type confusion.

A successful lookup proves only that the copied host identity is registered.
It does not prove that the corresponding game object is still alive. The future
adapter must observe destruction/reuse reliably and protect the entire native
validation-and-copy operation with the confirmed game lifetime mechanism.
Memory readability or a recycled pointer address is insufficient.

The synthetic probe covers invalid handles, duplicate/conflicting identities,
capacity, slot reuse, old handles after reset, cross-domain misuse, kind
mismatch and generation/domain exhaustion. These checks validate host behavior,
not the game's ABI. Record the actual build/test outcome separately.

## Gates before enabling gameplay APIs

1. Bind the adapter to an exact executable/build identity and independently
   confirm every required calling convention and layout.
2. Establish the source's identity namespace, incarnation/reuse behavior and
   reliable destruction/reset observation.
3. Establish the permitted native execution context. A frame-wait callback
   alone is not evidence that it owns entity simulation or destruction.
4. Copy native state while lifetime protection remains valid; publish owned
   snapshots and invalidations together. Never export borrowed game pointers.
5. Confirm local-player selection and possession/respawn transitions before
   deriving Player API from entity identities.
6. Confirm world/session boundaries and actual event sources. Define ordering,
   overflow reporting and stale handles at delivery before enabling World API.

Future interfaces should be independently versioned and discovered through a
host extension/service boundary. Gameplay-specific bindings belong in the
adapter; scheduling, ownership, negotiation and telemetry belong in the host.
Failure to match a build or prove a lifetime contract leaves the capability
unavailable with an explicit reason.
