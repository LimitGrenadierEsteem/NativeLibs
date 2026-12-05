# Script Hook VI 0.4.5 — native game attachment, SDK and logging

Validation date: 2026-12-05. This is a working-directory change, **not** a
claim that the game was started and its panel visually inspected.

## In-process loader and game identity

The launcher scans the game's top-level `extra` folder and passes optional
libraries via `--extra-library`. The Scarlett PC runtime statically verifies
`extra/ScriptHookVI.dll` and loads the Hook in-process on the game's frame
thread. There is no out-of-process injection or guest-memory patching.

The runtime source now calls the **optional, ABI-1 compatible**
`SunwardHookConfigureGameExecutable(absolute_title_exe_path)` before
`SunwardHookInitialize(game_directory)`. Hook validates that the EXE is an
ordinary, absolute executable and belongs to the same game root, then reads
the Windows PE VERSIONINFO resource using `GetFileVersionInfoW`.
Older runtimes remain supported via `<game>/GTA6.exe` fallback.

`<game>/ScriptHookVI.log` records:
- Script Hook version `0.4.5` and ABI `1`;
- the detected executable filename and in-process attachment;
- PE `FileVersion` and `ProductVersion`, with the source explicitly labeled
  `Windows PE VERSIONINFO`;
- `unavailable` on missing/invalid version metadata (never a guessed release);
- initialization and shutdown events, plus per-ASI diagnostic messages.

The actual `GTA6.exe` installed in this Game folder was read in an **isolated**
test process. The log confirmed `FileVersion: 9.9.25.0`,
`ProductVersion: 9.9.25.0`, `Hook: 0.4.5` and `ABI: 1`.
The 121 MB game EXE was represented by a temporary hard link, which was
deleted after the test; the game binary itself was not changed. This proves
file-version extraction and logging, not an actual playable-game session.

## Shared SDK/CDK changes

- `sunward::sdk::configuration::read_uint32` is a strict, bounded decimal INI
  reader; `equals_choice` handles case-insensitive ASCII values, avoiding
  per-plugin custom parsers.
- `sunward::sdk::Host::require_size` centralizes minimum-size checks.
- SunwardPerformanceMonitor uses these shared methods while keeping the legacy
  return semantics for insufficient callback tables.
- DeveloperConsole no longer retains an unnecessary raw host-table pointer
  beyond startup; it uses the checked SDK API to log.
- NoIntro preserves its early native exports, uses SDK configuration, creates
  an INI only after successful ASI initialization, and uses a mutex around
  its exact one-shot policy. It was built and tested, but was **not newly
  enabled** in a game install where the optional ASI was absent.
- ABI remains 1. Independent external plugins can continue to link
  `Sunward::SDK` using the supported CMake package.

## MSVC checks

Native Windows/MSVC 19.44 Release build: **successful** for ScriptHookVI,
SunwardPerformanceMonitor, NoIntro, DeveloperConsole, the SDK and tests.

`ctest --output-on-failure`: **22/22 passed**.

The new `game_version_logging` integration test uses a version-stamped
test-only EXE (3.6.1.42), covers exact path registration, wrong-root
rejection, missing version resource and missing file fallback, and asserts
the log contents. The existing `no_intro_sdk_policy` test covers one-shot
behavior, repeated initialization, INI ownership and concurrent calls.

Work-only build and test outputs:
`D:\GTAVI\GTA.6.Recomp-InsaneRamZes\Game\sunward\work\hook045`.

## Deployment

Verified MSVC Release binaries were installed:

- `Game/extra/ScriptHookVI.dll`: SHA-256
  `ae320ec0038244646080f36e5c0963a88c0a05ba380f37e1f5fe031d0a81c5fe`.
- `Game/scripts/SunwardPerformanceMonitor.asi`: SHA-256
  `44679d11566e04da6ac56ad73b3fbd0f7588a7ffe2fc4d352c0d2e550c959a09`.

Previous binaries were backed up under:
`D:\GTAVI\GTA.6.Recomp-InsaneRamZes\Game\backups\sunward-sdk-0.4.5-20261205-090354Z`.

Existing user INI bytes were preserved. The runtime EXE was **not**
replaced. The NoIntro module was built but not installed, because it was
not present in the game and is opt-in. The new Rust binding will take
effect after an independently verified runtime build/install; the
existing runtime will rely on the tested `GTA6.exe` fallback.

## Rust and external SDK package checks

The updated Rust in-process bridge passed
`cargo check -p scarlett --locked --offline --features diagnostics`
using Rust 1.98.1 MSVC: exit code 0, approximately 1m42s. This is a
successful compile/type check, not a Release build or installed runtime.

The standalone SDK package was installed in
`sunward/work/hook045/sdk-package`. An independent ASI sample linked
using `find_package(SunwardSDK 0.4.5 CONFIG REQUIRED)` and successfully
compiled with MSVC. Exports `SunwardScriptAbi` / `SunwardScriptInit` /
`SunwardScriptShutdown` were verified. This confirms downstream CDK use
outside the Script Hook source tree.

## Remaining verification

A real playable GTA VI frame, automatic Hook injection during that frame,
and the status panel's appearance were **not** verified in-game in this
task. The offline MSVC tests and isolated EXE log check do not replace
an actual play session. The Rust runtime source passed `cargo check`, recorded in
`work/hook045/rust-bridge-check.json`. A full Release runtime build,
installation and actual in-game validation remain open.

No Git commit or push was requested or performed.
