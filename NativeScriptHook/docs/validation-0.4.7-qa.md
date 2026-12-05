# Script Hook VI 0.4.7 — gameplay API and console QA

Date: 2026-12-05

## Current guest image evidence

The read-only inventory verified both the outer executable SHA-256 and the inner guest payload SHA-256, with a second full-file digest check. It emitted aggregate metadata only. The inner image has 164 descriptor-pattern candidates, 99 unique keyword candidates and 37 structurally linked types. The bounded heuristic produced the following counts (categories overlap):

| Category | Descriptor candidates | Vtable-linked types |
| --- | ---: | ---: |
| Entity | 0 | 0 |
| Player | 11 | 3 |
| World | 0 | 0 |
| Simulation/scheduler | 0 | 0 |
| Script VM | 0 | 0 |
| Game events | 6 | 2 |
| Pool/allocator | 96 | 36 |

The results do not authorize any gameplay ABI, native invocation, object layout or lifetime contract. A matching private PDB remains unverified. The host now explicitly reserves sunward.script_vm and sunward.game_events in addition to the existing entity, player and world extension names. All five return NOT_READY and their capabilities remain unset until verified native contracts are available. The logger distinguishes the unavailable interfaces from the actual import-binding report.

## Validation

MSVC x64 Release build succeeded. CTest exit code 0: 22 passed, 0 failed, 1 skipped (23 registered tests). The deterministic Developer Console test retains parser, history, completion, native GDI rendering, resource lifetime and reload checks. Real keyboard input is a separate developer_console_keyboard test. If the OS does not grant initial foreground ownership to its fixture window, CTest reports SKIPPED (77); this is not a keyboard pass. Once interactive testing has started, loss of foreground fails the test and prevents further input.

The manifest Schema 4 assertion identifies the consumer by its declared ID, rather than assuming a topological position. Seven read-only discovery-tool unit tests passed.

The isolated actual-report verification was rerun on the new DLL, using prior measured binding-only data for the exact SHA-256-matched game image: 587 main imports and 151 dependency imports, zero unresolved. The snapshot round trip and diagnostic logging passed. Guest code was not executed in this test, so frame callback, adapter activation, gameplay and panel appearance remain unverified.

## Deployment

At the last check, cargo/rustc were active in a parallel build, and the installed Runtime and engine/target/release/scarlett.exe were still the previous binary without the integration export name. No runtime or installed plugin was replaced in this QA pass. The new ScriptHook candidate is in work/hook047/build-msvc. A coordinated installation and actual game-session acceptance test are still required. No guessed guest addresses or unverified native methods were added.
