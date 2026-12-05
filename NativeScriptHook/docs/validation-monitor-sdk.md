# Monitor 0.2.0 and unified SDK — validation

## Confirmed source state

All **39 originally prepared SDK/Monitor source files** were applied to the
Windows working directory and freshly verified: **39/39 SHA-256 values matched**
in job `99c071d3-2c4c-4232-850c-76c9e20a6454`. This includes the unified SDK,
rounded monitor implementation, documentation, and standalone test harness.
The rounded UI apply job `93c3cb38-ed61-4b67-91ef-4b8ae7d5bbf8` exited with code 0.

A subsequent CMake correction aligned the MSVC runtime library for
`status_overlay_probe` and `status_overlay_model_probe`. That correction is
confirmed applied; the resulting `NativePC/NativeScriptHook/CMakeLists.txt` SHA-256
is `6eeeb61c53566fe964e610809ac7255dbfb28bba694bcdee265be090c80c2052`.
The original 39-file verification predates this small follow-up correction.

Windows Release build, **19/19 native CTests**, official Hook/Monitor/SDK staging,
and **32/32 standalone presentation/surface tests** have succeeded. The external
consumer also built successfully against the installed SDK package in the
verified supplemental run `sdk-consumer-validation-20261202c`. The full runtime
with the rounded monitor has built and staged successfully. Final binary
deployment and a live-game visual check remain unconfirmed.

## Scope

Script Hook VI remains version **0.4.3**, ABI **1**. The optional performance
monitor ASI is version **0.2.0**. Its configuration is created alongside the ASI
only after successful initialization:

```ini
[Monitor]
detailLevel=detailed
dockSide=right
```

`basic`, `standard`, and `detailed` select progressively more diagnostic rows.
`left` and `right` select both the dock edge and the direction of the 200 ms
show/hide animation. Every F1 toggle uses the same transition state; a toggle
while moving reverses from the current position.

## Monitor presentation

The selected detail card is fitted as a whole, including its diagnostic rows,
bottom edge, and footer. At the fully shown endpoint it fits inside the game's
**client area with 8 px reserved on all four sides**. Uniform scaling preserves
the card's proportions; the card shrinks when needed and is never enlarged
beyond its original size. A client too small to leave positive space inside
those margins has no visible card.

Client bounds are obtained from `GetClientRect` and checked `ClientToScreen`
conversions. This excludes the window frame and title bar and also supports
negative desktop coordinates. During each slide, only the part crossing the
client edge is clipped; the fitted card retains all selected content when the
animation reaches its shown endpoint.

The renderer uses a layered window and premultiplied BGRA pixels for
the rounded contour. Pixels outside the contour are transparent, corner edges
are antialiased, and the card interior keeps opacity 255. The corner radius is
10.5 px at the original size and scales with the card. The same fitted bitmap
is retained while the animation viewport changes. This work does not change
the runtime D3D12 rendering path.

## Shared implementation

`Sunward::SDK` is the single CMake target for reusable C++ facilities. Both Hook
and Monitor use `sunward::sdk::configuration` for bounded INI reads, module
location, and atomic create-if-missing publication. Monitor also uses
`sunward::sdk::Host` for optional API lookup and logging. Existing configuration
bytes and comments are preserved. No configuration I/O runs in Tick.

The existing C entrypoints, ABI-1 host layout, and `monitor_control(0/1)` contract
are unchanged. The monitor display API is an optional named extension. An older
host/runtime can still enable the monitor through the original bool callback.

## Confirmed baseline checks

- The **pre-SDK, pre-rounding** monitor implementation built on Windows in Release without
  warnings. All 17 CTests passed: 16 in the first run, and the console fixture
  in an isolated temporary directory after an existing PID-named directory
  prevented its first setup.
- The **earlier presentation model**, before the final fit/rounded revision,
  passed all **19** tests on Windows.
  These cover repeat show/hide, reversal, timing boundaries, both docks,
  diagnostic heights, clipping, narrow clients, and extreme coordinates.
- The SDK Host probe passed **123** portable assertions.
- Monitor protocol/parser checks passed **117** portable assertions after the
  transition to the common SDK Host wrapper.
- The **earlier runtime baseline** built successfully through official
  `cargo install` with the diagnostics feature. Its source fingerprint stayed
  unchanged throughout that build, and the staged executable was verified as
  AMD64 PE32+ with the required Agility data exports. That older
  `runtime-install-2` artifact predates the final rounded/fit changes and does
  not validate or contain them.

## Current Windows validation

| Check | Current evidence |
|---|---|
| Unified SDK Windows Release build and complete native CTest run | Passed in `sdk-validation-20261202b`: configure/build exited 0 and **19/19 CTests passed**, including `sdk_host_contract` and `sdk_configuration_contract`. The CTest step took 14.061 seconds. |
| Geometry and rounded-surface tests | Passed on Windows: **23 presentation tests + 9 surface tests = 32**, with 0 failed/ignored/measured/filtered out and exit code 0. Rust reported 0.03 seconds; process wall time was 0.1329 seconds. |
| Official staging install of rebuilt Hook, Monitor, and SDK package | `install-hook`, `install-monitor`, and `install-sdk` each exited 0 in run b. Verified staged file hashes are recorded below. This is staging, not deployment into the game. |
| External consumer built against the installed SDK package | Passed in `sdk-consumer-validation-20261202c`: configure and Release build exited 0 with **Visual Studio 17 2022**, x64. The supplemental receipt confirms `verified: true`, `consumer_built: true`, and `complete_native_validation: true`. |
| Runtime containing the final rounded/fit source changes | Passed in `runtime-install-4`: official Cargo install exited 0 after **114.041 seconds**, with unchanged source fingerprints and a verified AMD64 PE32+ artifact. |
| Final binary deployment and installed-Monitor Init/Shutdown smoke | Not yet confirmed. |

The run-b receipt is
`<staging>/sdk-validation-20261202b/validation-result.json`.
It records successful native build, all 19 CTests, and the three official install
steps. Its overall state is **failed**, with `verified: false`, because
`configure-consumer` exited 1: the default Ninja generator rejected `-A x64`.
The separate successful run-c receipt below completes the external-consumer
validation without changing that historical run-b result.

The following ordinary staging artifacts were recorded by that receipt under
`<staging>`:

| Staged artifact | Bytes | SHA-256 |
|---|---:|---|
| `extra/ScriptHookVI.dll` | 495616 | `bc7949438abd93a15cd99596940d153f81741c36f1ace98ec9ea3c691add01de` |
| `scripts/SunwardPerformanceMonitor.asi` | 150016 | `703c20edc562f90c307da56c00f12220e1e8a498b515d132974c9bf5ba8e0feb` |
| `sdk-install/lib/SunwardSDK.lib` | 222078 | `5bf1c0ecb33948f7ab0fc780955985f52f2c26e882c250990b4f39c118b3bacb` |

The standalone Windows test execution is job
`a8714b80-a71c-4cab-8a6e-8e8608eaf2d1`. Its full stdout, empty stderr, input hashes,
and AMD64 PE32+ executable checks are recorded in
`C:/Games/GTA6.Xbox.v1.0.2.1/work/monitor-020/monitor-rounding-test-result-20261202a-3d738442.json`.
The initial compile job reached its supervisor timeout after emitting 20
`dead_code` warnings, but had already produced a fresh executable. That executable
then passed all 32 tests; the warnings were not compiler errors and no repeat
compilation was needed for this execution.

The native SDK configuration contract passed within the 19-test run. Its cases
include bounded reads, exact-fit and overflow handling, invalid arguments,
preserved existing/read-only files, and concurrent create-if-missing publication.

### External consumer and documentation checkpoint

The consumer must use `find_package(SunwardSDK 0.4.3 CONFIG REQUIRED)` and link
only `Sunward::SDK`. Select `-G "Visual Studio 17 2022"` explicitly when using
`-A x64`, and use a fresh consumer build directory instead of reusing a Ninja
cache. The source SDK guide now states that generator explicitly.

The completed supplemental receipt is
`<staging>/sdk-consumer-validation-20261202c/supplemental-result.json`
(SHA-256 `b8b99307449ab2ec91af2ed5cc98f9b7e65d81e4528ee9ae381baffddb2278b3`).
It records `validated_and_staged`, with `verified`, `consumer_built`, and
`complete_native_validation` all true. Configure took 1.003 seconds and the
Release build took 2.008 seconds; both exited 0. The run used Visual Studio 17
2022 for x64, MSBuild 17.14.60, and Windows SDK 10.0.26100.0, with
`MSBUILDDISABLENODEREUSE=1`.

Before that build, the official SDK component install refreshed the package
documentation and exited 0. The staged SDK guide now matches the updated source:
SHA-256 `7b9daf73d1e1c62f2b8bb2adcee6212b3b9423488bdce7a3de35c72fa6e9414c`.
All 12 other staged artifact hashes and sizes remained unchanged. The source
comparison confirmed all 66 non-documentation inputs still matched the passing
native run; the SDK guide was the only reviewed change. The before/after source
fingerprints for this supplemental run match:
`cf2b5c8b74a470a039d6b65f1dcb107f7868258adb88db4bf3c8565cc8f789d9`.
The existing 19-test result was reused without repeating tests for a
documentation-only change. Updating this validation report does not change the
tested code or the installed SDK guide.

### Runtime build checkpoint

`runtime-install-3` exited with cargo code **101** after **124.126 seconds**;
its source fingerprint was unchanged during the build. The actual compiler log
contains **11 E0255 duplicate-name errors** in the separate
`engine/crates/scarlett-hle/src/modules/pc_memory.rs` work. They are identity
imports/reexports of already defined names, rather than diagnostics from the
monitor geometry or rounded-surface modules.

A later inspection confirmed that a concurrent edit removed those exact identity
imports. The fresh `pc_memory.rs` SHA-256 is
`337dd8d5844e6d17c77ced4f378d01c98bb29236d0c8221ae96376ca894de700`.
The subsequent **runtime-install-4** build completed successfully: Cargo exited
**0** after **114.041 seconds**, and the official install produced
`runtime-install-4/bin/scarlett.exe`. Its before/after source fingerprints are
identical, with zero changed source files:

`fb3bde1e1faa29c9fae9c25e3041aefb2e19e87372873f70e1a3d5cf19254786`.

The staged executable is **19,751,936 bytes**, AMD64 PE32+, SHA-256
`a2c7a92a5d57c2ee50bedb092e1e7d8544545719f8a2d4b940a8d2e7d09d43b3`.
Both `D3D12SDKPath` and `D3D12SDKVersion` data exports were verified. The MCP
response timed out, but the actual completed build receipt and Cargo install log
were recovered and establish the successful result. This confirms staging;
installation into the game and a live-game visual check remain separate steps.

The standalone geometry/surface harness uses no game, GPU device, or global F1
injection. The installed-ASI smoke supplies a fake host and calls only
Abi/Init/Shutdown; it preserves existing INI bytes and lets the actual ASI create
its own missing configuration.

## Reproducible commands

The guarded validation runner performs this sequence: configure, build,
discover the exact 19-test set, run CTest with a private temporary directory,
install to staging, and build the external installed-SDK consumer. Its source
fingerprint checks bracket validation. Resolve any existing runner lock before
launching it again.

The underlying native commands, run from `NativePC/NativeScriptHook`, are:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release --parallel 2 -- /nodeReuse:false
ctest --test-dir build -C Release --output-on-failure --parallel 1 --no-tests=error
cmake --install build --config Release --component ScriptHookSDK --prefix C:/SDK/Sunward
```

For standalone manual CTest runs, use a fresh private `TEMP`/`TMP` directory as
the runner does. The earlier console fixture setup failure was resolved this way.

To reproduce the confirmed standalone test run, compile the combined harness
from the repository root. Choose an existing ordinary staging
directory for the executable; this example uses `C:/staging`:

```powershell
rustc --edition 2024 --test engine/crates/scarlett-gpu/tests/monitor_rounding.rs -o C:/staging/monitor_rounding_tests.exe
C:/staging/monitor_rounding_tests.exe --test-threads=1
```

The harness includes `tests/support/monitor_rounding_fixture.rs` to preserve
the production module depth of the surface renderer. Keep both files together.
The confirmed Windows execution above passed all **32** tests. Record a fresh
result when validating a later code revision.

See [the SDK guide](sdk.md) for a complete ASI example, configuration lifecycle,
status handling, and build setup.
