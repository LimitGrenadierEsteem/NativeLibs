# Protected entity read: adapter contract and synthetic validation

Date: 2026-12-01.

## Status

The on-disk executable identity established in
[game-adapter-followup-2026-12-01.md](game-adapter-followup-2026-12-01.md)
remains a build identity, not a verified native ABI. This follow-up independently
rechecked the current file's SHA-256 and size (120181760 bytes) against the
existing evidence JSON; both matched. A scoped recursive filename
search for game_scarlett_master.pdb in the game directory's work, libraries,
and data directories returned zero matches and zero traversal errors.
A separate top-level inventory also found no matching PDB. This is not a
search of every possible symbol location. Additional source searches encountered
connector errors; failed searches are not evidence of absence.
No native entity read, native destruction trace, private PDB validation, or
live-game execution was performed.

## Internal reader

[src/protected_entity_read.h](../src/protected_entity_read.h) supplies the
internal C++17 read_protected template, exercised only by a synthetic backend.
The operation enters an owning source lifetime scope before resolving the host
handle. The scope validates the full native identity (source_id, incarnation,
kind) and copies owned values while protection remains held. The caller's
snapshot is updated only on success. A successful snapshot is historical data,
not a retained native reference or a guarantee of current liveness.

The backend contract requires verified protection against native mutation,
destruction, reuse, and world teardown. Matching host lifecycle updates must
use the same source protection before taking the handle-table mutex.
Do not invoke ASI callbacks or allow borrowed game pointers to escape.
A future backend must independently establish its actual native phase,
ABI, identity, lifetime mechanism, and fault behavior. The template does not
validate a backend's truthfulness, prevent hardware access violations, or
prove that trivially copyable payload fields contain no nested pointers.

## Test coverage

[tests/protected_entity_read_probe.cpp](../tests/protected_entity_read_probe.cpp)
uses a single synthetic source slot and a mutex shared by source mutation and
host lifecycle operations. It verifies:

- correct identity and owned scalar copy;
- invalid kind and type mismatch;
- unavailable scope and failure after partial copy leave output unchanged;
- contention with a writer causes a fail-closed read;
- delayed host invalidation: a destroyed source and its replacement are
  rejected even when the host still resolves the old copied identity;
- after invalidation and re-registration, the same host slot receives a new
  generation and the new incarnation resolves;
- deterministic two-thread interleaving: the reader pauses inside the protected
  copy; the writer's try-lock fails before the reader is released; the writer
  then destroys and recreates the source, invalidates the old handle, and
  registers the replacement. The old owned snapshot stays unchanged;
- 2,000 successive destruction/reuse cycles reject each previous handle;
- resetting the host domain invalidates old handles even when the source ID
  and incarnation are reused in a new world.

The synthetic backend's lock is evidence of this test contract only. It
does not establish an equivalent game lock or gameplay-safe phase.

## Measured validation

From NativePC/NativeScriptHook, using the existing Windows x64 Release build:

    cmake --build build --config Release --target protected_entity_read_probe --parallel 2 -- /nodeReuse:false
    ctest --test-dir build -C Release -R "^protected_entity_read$" -V --output-on-failure
    cmake --build build --config Release --parallel 4 -- /nodeReuse:false
    ctest --test-dir build -C Release --output-on-failure
    ctest --test-dir build -C Release -R "^protected_entity_read$" --repeat until-fail:100 --output-on-failure

All commands completed with exit code 0. The focused test passed, full CTest
reported 11/11 passing (1.47 seconds total), and the new probe passed the
100-repeat run. The existing versioned-service test checks all three reserved
gameplay queries return SUNWARD_NOT_READY and their capability bits are unset.
The existing Tick benchmark also passed; no new comparative FPS or game
performance claims are made.

No production gameplay API or native offset was added. The new reader is not
called by the runtime or exported DLL; it is a candidate reusable internal
boundary for a future verified adapter. ABI 1 and version 0.4.1 are unchanged,
and the installed game/runtime files were not replaced.
