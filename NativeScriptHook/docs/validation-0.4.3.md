# Script Hook VI 0.4.3 verification

Verified on Windows on 2026-12-02. Version 0.4.3 uses packed version `0x00040300`; public ABI 1 and existing exports
remain compatible. Installation remains optional at `<game>/extra/ScriptHookVI.dll`.

## Overlay information and input

The card reports the actual Hook version, ABI, loaded ASI count and independent
active Tick-handler count. Warning details use the real rejected, quarantined
and callback/task error counters. Missing statistics have an explicit unavailable
state instead of fabricated zero values. The footer shows the configured key,
by default `F3  HIDE / SHOW`.

The configured shortcut toggles only on a fresh key press while the actual game window has focus.
Holding it, changing focus with it held, or pressing it in another application
does not repeatedly toggle the card. A hidden panel keeps checking the key.
The user's visibility choice survives worker recovery; a new Hook session uses
`StartVisible`. `Enabled=0` disables the overlay worker entirely.

## Configuration beside the DLL

After successful host initialization, a missing `ScriptHookVI.ini` is created
beside the loaded DLL, normally `<game>/extra/ScriptHookVI.ini`. A complete
commented file is published through a unique temporary file and an atomic
rename without replacement. Existing files, comments and custom sections are
preserved. Supported effective values in a legacy `<game>/ScriptHookVI.ini`
seed the adjacent file when it is first created.

```ini
[Overlay]
Enabled=1
Detailed=0
ToggleKey=F3
StartVisible=1
Margin=12
Opacity=224
AnimationDurationMs=200
```

Key names are case-insensitive; F1-F24, letters, digits and documented
navigation/control keys are supported. Invalid values fall back independently.
The duration accepts 0-2000 ms; zero switches instantly. Settings are read on
initialization, so edits take effect after restarting the game. Creation/read
failures do not prevent the host from loading. ABI/version queries and
`DllMain` do not create configuration files.

## Animated presentation

The full card remains 340 x 98 DIP, or 340 x 116 DIP with diagnostic counters.
It reveals upward from the same lower-left anchor over a configurable full-span
transition, 200 ms by default. Smoothstep easing and a global alpha transition
soften the movement.
Reversing the target mid-transition preserves the current reveal position.
Foreground loss, minimization and an unsuitable client area hide it immediately.

Text is rasterized into a cached full surface. Intermediate frames reuse a DIB,
crop the bottom part of that surface and apply an antialiased rounded mask to
the new top corners. Pixel data remains premultiplied; fully revealed pixels
match the original full card. Frames outside transitions do not cause repeated
animation uploads. Statistics remain limited to once per second; active
animation steps use approximately 16 ms, idle input polling 25 ms and placement
checks 150 ms. No rendering work is added to the game Tick path.

## Validation results

- Pure status, visibility, animation and configured-key hint logic: **390 assertions passed** with
  `g++ -std=c++17 -Wall -Wextra -Werror -pedantic`.
- Windows Release build: **passed, exit 0**, with MSVC 14.44 / MSBuild 17.14.
  The final incremental build emitted no warnings or errors.
- Complete Windows CTest suite: **15 of 15 passed**, total 6.97 seconds.
- Native full-card and half-reveal preview probes: **passed**.
- Staged/installed DLL: **AMD64, ABI 1, version 0.4.3**, ten required exports
  verified; installed bytes matched the staged artifact.
- Installed-DLL initialization smoke in an isolated process with an empty
  scripts directory: **passed**. Initialize, statistics/loaded-count queries,
  Shutdown and FreeLibrary succeeded. All module, Tick and task counters stayed
  zero; the fixture was removed. The adjacent INI remained byte-for-byte intact
  across initialization and shutdown.
- The installed adjacent INI was observed with all seven documented default
  values and explanatory comments. Its 911-byte SHA256 was
  `77c0e85fbc10faa1cd62dc5a711760f9ee84649bd6fc1eb9d32979878b479263`.

The model probe covers status text, independent counts, warning/unavailable
states, F3 edges and focus changes, intermediate easing, reversal, endpoints,
duplicate/backwards timestamps and idle stability. The Windows surface probe
checks rendered rows, footer separation, long-text clipping, premultiplied alpha,
rounded corners, intermediate reveal frames, DPI and repeated surface reuse.
Windows INI cases cover generation/readback, preservation of existing bytes,
legacy migration, missing/unwritable paths, concurrent creators,
supported/invalid keys, initial visibility and instant/custom durations.
These checks use native probes and isolated processes; preview counters are
fixtures, not a live game session.

Validated installed DLL SHA256:

```text
62124632e25120092e084177a45575bd7709a4fa1fc196fc838eb701e9b2987e
```

The previous installed 0.4.2 DLL was backed up before atomic replacement.

```text
cmake --build build --config Release --parallel 2 -- /nodeReuse:false
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --component ScriptHookVI --prefix <staging>
```

`/nodeReuse:false` is the Visual Studio/MSBuild option used for this build; omit
it when using a different CMake generator.
