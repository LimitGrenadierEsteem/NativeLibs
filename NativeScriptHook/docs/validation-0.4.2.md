# Script Hook VI 0.4.2 verification

## Current status

The source update was prepared on 2026-12-01 against the existing working
copy of NativePC/NativeScriptHook. Existing uncommitted anchor changes were
preserved. The version is 0.4.2 (packed 0x00040200), and ABI 1 is unchanged.

Windows x64 Release compilation and all 15 native CTest checks passed. The
canonical DLL was installed through the dedicated CMake component, and its
exported version and installed SHA-256 were verified before launching the
game. The user subsequently confirmed that the game starts successfully after
the update. No automated capture of a live game frame is recorded.

## Build environment and result

| Item | Observed value |
|---|---|
| Platform/configuration | Windows x64, Release, MSVC/Visual Studio build environment |
| Reported build-engine version | `17.14.60+43b635718` |
| Windows SDK | `10.0.26100.0` |
| CMake | `4.4.3` |
| Build command | `cmake --build build --config Release` |
| Build result | Exit code 0 |
| Test command | `cmake --build build --config Release --target RUN_TESTS` (CTest) |
| Test result | 15/15 passed, 100%, 0 failures |
| Reported total test time | 6.80 seconds |

The compiled sources include the Windows SDK compatibility fixes: `<objidl.h>`
is included before GDI+ in the surface implementation and probe, and the
layered-window presentation helper passes the SDK-compatible `POINT*`
position argument. The CMake `ScriptHookVI` installation component installs
only the Hook runtime DLL to the selected game's `libraries` directory.

## Executed CTest results

| Test | Result | Seconds |
|---|---|---:|
| lifecycle | Passed | 0.09 |
| developer_console | Passed | 0.21 |
| tick_dispatch_benchmark | Passed | 0.91 |
| game_thread_scheduler_services | Passed | 0.02 |
| versioned_service_lifecycle | Passed | 0.03 |
| service_failure_during_init | Passed | 0.02 |
| manifest_version_constraints | Passed | 0.02 |
| entity_handle_lifetime | Passed | 0.01 |
| protected_entity_read | Passed | 0.01 |
| sdk_diagnostics | Passed | 0.02 |
| concurrent_logger | Passed | 0.01 |
| status_overlay_lifecycle | Passed | 5.34 |
| manifest_diagnostics | Passed | 0.02 |
| status_overlay_model | Passed | 0.01 |
| status_overlay_surface | Passed | 0.07 |

Individual durations are CTest's rounded per-test output; the 6.80-second
total is the separately reported total execution time.

## Coverage of the updated checks

| Check | Coverage |
|---|---|
| status_overlay_surface | Transparent corner pixels, antialiased edge alpha, premultiplied BGRA, compact/detailed sizes, 100/125/150/200% DPI, clamping, opacity, warning color, GDI resource lifetime |
| status_overlay_model | Absolute-path INI, defaults, bounds, malformed and oversized input, Unicode paths, host status, error counters, version display |
| status_overlay_lifecycle | Confirmed game-window anchor, console focus independence, negative coordinates, scaled geometry, zero margin, click-through/no-activation flags, layered upload mode, 16 start/stop cycles, 4 actual worker-window recovery cycles, reader lifetime after stop |
| manifest_diagnostics | Specific filename and cause, JSON byte offsets, bounded UTF-8 messages, no source JSON payload in errors, dependency versions and cycles, rejection before ASI initialization, successful retry |
| game_thread_scheduler_services | Existing scheduler/services checks plus future-sized input publisher to V1 buffer, guard bytes, rejection preserving the last valid snapshot |

## Installed binary and registry

The successful CMake installation used the `ScriptHookVI` component and
the game directory as its prefix:

```powershell
cmake --install build --config Release --component ScriptHookVI --prefix "C:/Games/GTA6.Xbox.v1.0.2.1"
```

| Item | Verified value |
|---|---|
| Installed DLL | `C:\Games\GTA6.Xbox.v1.0.2.1\libraries\ScriptHookVI.dll` |
| Exported `SunwardHookVersion()` | `0x00040200` (0.4.2) |
| SHA-256 | `4e48ac304a41c8df35e9b7d241a25de55454e619bd55a2ab00e958e55a4e7049` |
| Native-library registry | Release version and DLL hash verified before game launch |

Test-only ASI fixtures are not installation outputs of this component.

## Game startup and visual evidence

The surface probe supports `--preview output.png` to save a real rendered
transparent card for visual inspection. It is not a screenshot of the game.

The user confirmed successful game startup on 2026-12-01 after installation
and requested publication of the repository. This is a user-reported startup
result, not an automated screenshot or a complete in-game visual checklist.

A separate controlled launcher invocation exited with code 1 before the test
harness observed a game or Hook window. That attempt is not counted as a
successful automated in-game check. It does not replace the user's later
confirmation of normal startup.

The transparent corners, antialiased contour, premultiplied pixels, geometry,
focus handling and worker lifetime were verified by the native probes listed
above. No independent live-game screenshot, game resize/console checklist or
game-specific shutdown trace is included in this report.

## Limits of this evidence

The native probes are synthetic host and window tests. Their success does not
establish game FPS, GPU performance, compatibility with arbitrary third-party
ASI ABIs, or safe TLS/loader-lock teardown in the running title. In particular,
the `tick_dispatch_benchmark` duration above is its CTest wall time, not an FPS
measurement or a frame-time benchmark result.

No FPS improvement is asserted. Status polling and drawing run on the overlay
worker, statistics refresh at most once per second, and healthy-worker checks
are cached. No in-game performance measurement is included.
