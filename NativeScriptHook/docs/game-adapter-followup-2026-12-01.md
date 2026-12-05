# Game Native API: verified-adapter follow-up

Date: 2026-12-01 (Europe/Moscow).

## Result

The exact on-disk executable has been identified and registered in the source
build catalogue. Entity, Player and World remain unavailable: no gameplay
identity, destruction, protected-read or event-source contract has been
established.

This follow-up extends [the initial source audit](game-abi-evidence.md).
The accompanying [evidence record](game-adapter-readiness.json) is a research
document. The runtime does not consume it, and it does not authorize a capability.

## Measured executable identity

The inspected input was `game_scarlett_master.exe` in the configured game
directory, with size **120181760 bytes**.

| Identity | Measured value |
| --- | --- |
| SHA-256 | `b8f1cf02f3e843fe391ac6e2dc894ed3726dba387100ed647c19aaa81fb45e23` |
| BLAKE3 | `0f74e44f2fef3890197f654815632aa8bdf41afb82bdee38ab4f1345c8e7d182` |
| CodeView PDB basename | `game_scarlett_master.pdb` |
| CodeView symbol key | `2A6912BAEB4F427F4C4C44205044422E1` |

SHA-256 was measured with PowerShell and independently in a streaming Python
read. The Python pass computed SHA-256 and BLAKE3 over the same bytes; size and
modification time were unchanged before and after the read. The existing
runtime's read-only `inspect` subcommand independently returned the same size
and BLAKE3, plus the CodeView identity. All three commands completed with exit
code 0. No matching PDB was validated.

The apparent disagreement between the existing profile-patch report and runtime
log is resolved:

- [pc-auto-profile.md](../../../docs/runtime/pc-auto-profile.md) records the current
  patched input with SHA-256.
- [prepare.rs](../../../engine/crates/scarlett-loader/src/prepare.rs) computes
  `original_hash` with BLAKE3; [run.rs](../../../engine/apps/scarlett/src/run.rs)
  uses that value for build identification.
- The previously recorded `runtime-stdout-4.log` reports the same BLAKE3 now
  measured directly. Its former `build unknown` message was consistent with
  the empty source catalogue at the initial audit.

These hashes identify the input file, including its existing external
PC auto-profile patch. They do not identify an unmodified retail image, certify
every loaded memory page or establish a gameplay ABI. The runtime's term
`original_hash` means the input before runtime preparation; external patches
already present on disk are included.

The source of the read-only inspector was reviewed in
[inspect.rs](../../../engine/apps/scarlett/src/inspect.rs) before running:

```powershell
.\runtime\ScarlettPort-Runtime.exe inspect .\game_scarlett_master.exe
```

The command was run from the configured game directory. No title execution was
requested by this command.

## What the available candidates actually establish

| Candidate | Verified observation in the available evidence | Remaining gap |
| --- | --- | --- |
| `initialized_player()` / `CURRENT_PLAYER` | [native_input_subscription.rs](../../../engine/crates/scarlett-hle/src/modules/gameinput/native_input_subscription.rs) checks input-device and subscription readiness. Its successful result is the retained keyboard's device-table index. | No controlled-character identity, entity incarnation or destruction contract. |
| Startup local-user/profile readiness | [pc-auto-profile.md](../../../docs/runtime/pc-auto-profile.md) describes the hash-bound startup patch and observations of the existing local-user/profile flow. | A ready local account/profile does not establish which gameplay entity it controls. The report expressly does not prove that the world loaded. |
| `fastboot::world_at()` / `in_world()` | [fastboot.rs](../../../engine/crates/scarlett-gpu/src/fastboot.rs) ends its fastboot interval on a render-target heuristic or a time/frame fallback. The timestamp also feeds synthetic input scheduling. | It is not a native world-created/world-loaded event, world identity or teardown signal. |
| `__XMemAllocationHooks__` | The existing [xmem.rs](../../../engine/crates/scarlett-hle/src/modules/xmem.rs) resolves the named allocation/free interface. A bounded PE/COFF symbol extraction returned this single named record, marked as an export. | Allocation ranges are not entity identities. Pool slots can be destroyed and reused without returning the whole allocation. The extraction did not validate private PDB symbols or gameplay call sites. |
| `title_memory_reading()` | [mapping.rs](../../../engine/crates/scarlett-gpu/src/watch/mapping.rs) exposes a guard against participating runtime mapping changes. | It does not prevent arbitrary object writes, destruction or every free path, and therefore does not pin an entity. |
| ORIGIN frame notification | [frame.rs](../../../engine/crates/scarlett-gpu/src/frame.rs) advances synthetic cadence on the calling thread, including a token-on-timeout path. | No simulation ownership, entity lock or destruction-safe phase is established. |
| Native input code guards and `GuestLock` | [native_input.rs](../../../engine/crates/scarlett-hle/src/modules/gameinput/native_input.rs) validates its input code spans; [native_input_subscription.rs](../../../engine/crates/scarlett-hle/src/modules/gameinput/native_input_subscription.rs) documents subsystem-specific callback/lock ownership. | These are input contracts. They do not authorize a gameplay function call or an entity read. |
| Cinematic/scene candidates | [NATIVE_CINEMATIC_BENCHMARK.md](../../../docs/testing/NATIVE_CINEMATIC_BENCHMARK.md) reports candidate discovery without a verified native scene entry or scheduler ABI. | Names and nearby code candidates do not provide World API event provenance. |

The symbol extractor supports PE exports and COFF symbols. Its search-path option
does not establish that it opened a matching PDB. A returned name and RVA alone
would also leave the calling convention, object layout and lifecycle unresolved.

Existing native input and frontend code provides useful examples of build guards
and scoped borrowing. Its underlying native contracts were inspected for their
stated scope, not independently revalidated as gameplay interfaces.

## Why thread ownership and mapping guards are insufficient

The loader's [windows.rs](../../../engine/crates/scarlett-loader/src/windows.rs)
starts a native thread named `title-main`, runs the relevant title attachment
work and enters the title. Separately, the Hook selects an ORIGIN caller as its
owner. This source relationship alone does not establish that the ORIGIN caller
is the simulation thread or is executing at a safe entity-access phase.

[threads.rs](../../../engine/crates/scarlett-loader/src/threads.rs) forwards
title TLS and DLL notifications to process threads, including runtime/host
threads. Having title TLS therefore does not prove gameplay ownership.
Even observing the same thread ID would not rule out concurrent entity work
on other threads.

The frame-notification path does not acquire an entity lifetime lock, finish
gameplay jobs or create a validated snapshot interval. The input subscription
code also permits later serialized updates on different guest workers; its
recursive input lock is a subsystem-specific guarantee.

The mapping guard protects participating changes to mappings. In the reviewed
XMem implementation, ordinary heap release and the virtual-free path do not
constitute a universal entity pin under that guard. GPU range invalidation is
not proof that every entity destructor or pool-slot reuse was observed.

A future read must validate the identity and copy the requested fields while a
confirmed lifetime mechanism remains effective. Validating a host handle,
releasing protection and then dereferencing a game pointer would leave a race.
A readable address, an allocation record or a matching thread ID cannot close it.

## Admission requirements for the first gameplay adapter

The following are acceptance criteria, not claims that the title implements
particular fields or functions.

| Requirement | Current status | Evidence needed to close it |
| --- | --- | --- |
| Exact input build | Verified for the measured patched file | Retain exact identity matching and bind each future native contract to this identity or another separately verified build. |
| Native function and layout ABI | Unverified | Establish each required call site's calling convention, parameter/return semantics, layout, ownership, failure behavior and permitted context. |
| Entity identity and incarnation | Unverified | A stable source identity with a trustworthy generation/incarnation, or a complete slot lifecycle contract. Demonstrate that reuse cannot preserve a stale identity. |
| Destruction and reuse | Unverified | Observe the relevant create/destroy/reuse paths, including reuse inside an allocated pool and reset at world/session teardown. |
| Protected native reads | Unverified | A pin, lock or confirmed serialized phase that covers identity validation through field copying. Define reentrancy and failure behavior. |
| Gameplay execution context | Unverified | Establish the required native phase/thread and its relationship to competing gameplay work. ORIGIN cadence alone is insufficient. |
| Local player selection | Unverified | Confirm the local-user-to-controlled-entity relationship, including absence, replacement, respawn and possession changes. |
| World state and event provenance | Unverified | Confirm real world/session transitions, event sources, ordering, teardown and behavior when events are lost or delivery is delayed. |

A matching PDB with the CodeView key above could help identify candidates, but
symbols alone would not prove lifetime or thread semantics. Validated call-site
analysis and controlled traces may also provide evidence; a PDB is not a
substitute for those checks.

The first useful adapter experiment, after its native contract is established,
should copy a minimal entity identity/state snapshot in the protected phase and
reject stale identities after destruction and reuse. Extend the snapshot to
Player only after the control relationship is proven. Enable World events only
after their actual source and ordering have been established.

Host handles continue to represent copied identities. The adapter must supply
trustworthy source incarnation and invalidation data: a host generation counter
cannot discover an unobserved native pool-slot reuse. Snapshot publication and
invalidations must have a defined ordering.

Keep gameplay bindings in an independently versioned adapter behind the existing
extension boundary. Scheduler policy, module ownership, version negotiation and
telemetry remain host responsibilities. This lets a new verified game feature
add an interface without rewriting the host core.

## Changes and validation in this follow-up

1. [scarlett-game/src/lib.rs](../../../engine/crates/scarlett-game/src/lib.rs)
   now registers the measured BLAKE3 under:
   `Scarlett 1.0.2.1 / PC auto-profile (gameplay ABI unverified)`.
   Its comments define recognition as an on-disk identity lookup. No native
   address, gameplay field, calling signature or capability was added.
2. The initial evidence document now links to this follow-up and records the
   catalogue's changed status.
3. [game-adapter-readiness.json](game-adapter-readiness.json) records the
   measured identities, candidate limitations and missing contracts. It is not
   a runtime adapter manifest.

Validation of the code change:

```text
cargo check --locked -p scarlett-game
exit code: 0
```

The check completed without warnings. The installed runtime was used only for
read-only inspection; it was not rebuilt or deployed with the new catalogue.
This check validates the crate change, not the game's ABI.

The Hook's reserved Entity, Player and World queries retain their existing
unavailable behavior for valid calls. No gameplay capability is enabled.
The earlier host build, tests and synthetic 1/10/50/100-module workload results
remain documented separately in [validation-0.4.1.md](validation-0.4.1.md);
they are not live-game adapter validation and were not repeated for this
identity-only crate change.

## Scope and reproducibility limits

This work reviewed the current source, existing profile/cinematic reports and
selected diagnostic records, measured the on-disk executable and used bounded
PE metadata/symbol inspection. It did not perform game-object reads, new native
invocations, debugger-assisted entity tracing, private PDB validation, a full
runtime rebuild or gameplay load testing.

The selected runtime log confirms an earlier observation of the same BLAKE3.
Its accompanying diagnostic report describes a bounded run with an unresolved
fault; it is not evidence of stable world operation or a confirmed entity
lifecycle. Sampled unsymbolized stacks do not identify entity ownership.

Source searches were bounded and some connector calls failed. Failed binary
string scans and failed reads were not counted as negative results. No claim
is made that an Entity Manager cannot exist under another name or elsewhere in
the executable.

In accordance with [asset-policy.md](../../../engine/docs/asset-policy.md),
this report contains original interoperability conclusions, build identities
and source references. It does not include game dumps, proprietary symbol
tables, extracted strings or disassembly.
