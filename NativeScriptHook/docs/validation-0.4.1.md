# Sunward Script Hook 0.4.1 validation

Date: 2026-12-01 (Europe/Moscow). Windows x64, Release, ABI 1.
Reported hook version: `0x00040100`.

## Result and scope

The final Release build exited 0. The final CTest run exited 0 with **10/10 tests
passing in 0.99 seconds**. This verifies the host SDK and synthetic ASI
integration. It does not confirm gameplay ABI, real entity liveness, local-player
data, native world events, game FPS, or the ScarlettPort runtime's TLS teardown.

The changes are limited to NativePC/NativeScriptHook. No game-specific function
address, signature or layout was added. No test fixture was installed into the
real game's scripts directory. Rust workspace tests and an in-game session were
not run for this revision.

The bounded source investigation and the evidence required before enabling
Entity/Player/World are recorded in [game-abi-evidence.md](game-abi-evidence.md).

## Implemented contracts

- The original host prefix is preserved. The new `query_api` field starts at
  byte 88 on Windows x64. V1 statistics/module buffers remain 72/568 bytes.
  Compile-time layout checks and a V1 buffer canary cover these boundaries;
  this is not a test of every previously compiled third-party ASI.
- `sunward.services` is a copied host-dispatch table, interface major 1/minor 0.
  Its V2 service namespace requires exact service major and compatible minor.
  Different service majors coexist; legacy opaque integer versions are separate.
- Service entry requires the owning module's current host callback. Recursive
  calls are bounded at depth 16, lifecycle reentry is rejected, and incoming
  services/tasks are removed before Shutdown. Outgoing calls to still-active
  dependencies remain possible during Shutdown.
- A caught self-service exception during Init cannot reactivate a revoked
  module. If Init nevertheless returns OK, the host calls Shutdown once and
  rejects the module. Tick-active telemetry is compacted in the same frame
  when a service disables an already-visited provider.
- Sidecar schema 2 constrains dependencies by exact numeric major and minimum
  minor. Strict major.minor.patch components are uint32; patch is informational.
  Schema 1 labels and ID-only dependencies remain supported. Package version
  constraints do not establish that a specific service wire ABI exists.
- Internal entity handles contain a domain, slot and generation and copy only
  source identity/incarnation/kind. They reject stale, cross-domain and
  wrong-kind lookups and retire exhausted counters. This infrastructure is not
  exported as a live gameplay API. A future adapter must provide reliable
  lifetime signals and protected native reads.
- Entity/Player/World capabilities remain unset; their reserved queries return
  NOT_READY. No fabricated zero-filled gameplay snapshots or events are exposed.

## Native test results

| CTest name | Result | Main coverage |
| --- | --- | --- |
| lifecycle | PASS | Discovery, legacy sidecars, ordering and teardown |
| developer_console | PASS | Console parser, module/window lifecycle |
| tick_dispatch_benchmark | PASS | Two scenarios at 1/10/50/100 ASIs, counters, backpressure, progress and drain |
| game_thread_scheduler_services | PASS | Worker enqueue, capacity, initial priority order, legacy services and copied input |
| versioned_service_lifecycle | PASS | Cross-module V2 calls, same-major/minor selection, major coexistence, legacy isolation, query canary, recursion, reentry, exceptions, shutdown calls |
| service_failure_during_init | PASS | Revoked Init cannot become ACTIVE; one Shutdown; queued task cancellation |
| manifest_version_constraints | PASS | Schemas 1/2, invalid/coerced/overflow values, duplicate keys/IDs, missing dependencies and cycles |
| entity_handle_lifetime | PASS | Stale/reused/reset/cross-domain/type/capacity/exhaustion cases |
| sdk_diagnostics | PASS | Rejections, wrong-thread/invalid Tick, compaction and quarantine |
| concurrent_logger | PASS | Concurrent best-effort logging accounting; dropped log messages remain permitted |

The versioned-service test checks tick_active immediately after the faulting
frame, not only after the next Tick. The handle probe also passed a separate
portable C++17 compile with warnings treated as errors, but the Windows CTest
result above is the integration result.

## Final benchmark method

Each case loads synthetic copies into its own temporary directory, warms
100 frames, then measures 2,000 calls to SunwardHookTick using steady_clock.
Percentiles use nearest rank. Values below are **microseconds per entire Tick**,
not per module. Initialization and shutdown are outside the timed interval.
This is one local run on a shared development machine, not a controlled
multi-run comparison or a performance SLA.

The dispatch case increments an atomic counter in each ASI. The mixed case
attempts one equal-priority task and calls one legacy echo service per ASI per
Tick. V2 compatibility and cross-module behavior are tested separately by
versioned_service_lifecycle.

### Dispatch only

| ASIs | p50 us | p95 us | p99 us | maximum us |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 0.2 | 0.2 | 0.2 | 1.1 |
| 10 | 0.6 | 0.6 | 0.6 | 0.7 |
| 50 | 2.3 | 2.4 | 2.4 | 8.0 |
| 100 | 4.5 | 4.6 | 4.6 | 20.6 |

### Tasks and services

| ASIs | p50 us | p95 us | p99 us | maximum us |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 0.4 | 0.4 | 0.4 | 2.2 |
| 10 | 2.8 | 3.1 | 3.2 | 16.1 |
| 50 | 21.9 | 22.6 | 23.0 | 108.2 |
| 100 | 44.0 | 44.7 | 44.9 | 66.9 |

### Work admitted and completed

Counts apply to the 2,000 measured frames. The queue contains warmup work at the
start and pending work at the end; the fixture additionally stops submissions
and verifies complete per-module draining over its whole lifetime.

| ASIs | Requested tasks | Accepted | BUSY | Executed | Service calls | Executed per module, min–max | Drain frames |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 2000 | 2000 | 0 | 2000 | 2000 | 2000–2000 | 1 |
| 10 | 20000 | 20000 | 0 | 20000 | 20000 | 2000–2000 | 1 |
| 50 | 100000 | 64000 | 36000 | 64000 | 100000 | 250–2000 | 8 |
| 100 | 200000 | 64000 | 136000 | 64000 | 200000 | 250–1750 | 8 |

No callback/task error occurred in these benchmark cases. At 50/100 ASIs, the
queue had 256 pending tasks both before and after the measured interval and
executed at most 32 per Tick. After submissions stopped, all accepted work
completed in eight additional frames. The lower-load cases drained in one.

## Defect found by load testing and corrected

The first run passed the old counter checks but showed zero measured task
completions for some modules at both 50 and 100 ASIs. Earlier Tick producers
kept taking every newly available queue slot.

Admission now reserves one slot for each loaded module without a pending task;
already-queued producers share the remaining capacity. Per-module and global
pending counters are updated under the existing task mutex during enqueue,
pop and cancellation. The hard capacity of 256 and per-frame limit of 32 did
not change, and Tick order did not change.

The regression now requires every module to make measured progress in each
mixed case. The final minimum rose from zero to 250 completions at both 50 and
100 ASIs. Distribution is still unequal: at 100 ASIs it ranged from 250 to
1,750. This is a progress guarantee in the tested workload, not equal shares,
a deadline guarantee or a proof for arbitrary priorities.

Idle/faulted loaded modules still reserve a slot. With 100 loaded modules and
one producer, this policy leaves that producer at most 157 pending slots.
BUSY can therefore mean reserved capacity as well as a completely full queue.
The current module is not included in loaded_count until successful Init, so
the steady-state regression does not establish fairness during startup.
More than 256 simultaneous producers and arbitrary priority mixes are not
covered. Priority aging remains capped; expensive callbacks cannot be
preempted and 32 callbacks do not imply a bounded execution time.

## Reproduction

From NativePC/NativeScriptHook, with the existing Windows x64 CMake configuration:

```powershell
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release --parallel 4 -- /nodeReuse:false
ctest --test-dir build -C Release --output-on-failure -V
```

MSBuild reported 17.14.60; configuration selected Windows SDK 10.0.26100.0.
The first build invocation without the final flag produced all targets but its
supervised job timed out after 180 seconds, so it was not counted as a
successful build. Builds with /nodeReuse:false completed with exit 0.
Microsoft documents that this switch terminates reusable build nodes:
[MSBuild command-line reference](https://learn.microsoft.com/en-us/visualstudio/msbuild/msbuild-command-line-reference).

No full runtime deployment or game-native ABI verification is implied by these
results. The next gameplay adapter requires confirmed build identity, entity
incarnation/destruction, native execution context, local-player selection and
world/event provenance, as listed in the evidence document.
