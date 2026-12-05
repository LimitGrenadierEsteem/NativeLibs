# Script Hook VI 0.4.4 — validation and installation

Validation date: **2026-12-05**.

## Scope and compatibility

- Source directory: `D:\GTAVI\GTA.6.Recomp-InsaneRamZes\Game\sunward\NativePC\NativeScriptHook`.
- C ABI remains **1**; `SunwardHookVersion()` reports **0x00040400**.
- Common SDK/CDK umbrella: `sunward/sdk/cdk.h`, safe Host wrapper, adjacent INI helpers and reversible visibility/animation controls.
- Additional status panel options: `ShowActivity=1` and
  `AnimationMode=unfold` or `fade`. Existing INI files are not overwritten.
- The panel displays version/ABI, active ASIs, Tick handlers, cumulative
  executed/queued task counts, service calls and optional error diagnostics.
  Counts are not FPS or instantaneous queue depth.

## Release build

Successfully built with **MSVC 19.44.35230**, Windows SDK
**10.0.26100.0**, CMake/Ninja, Release x64, using static MSVC CRT.
The separate staging directory is:
`D:\GTAVI\GTA.6.Recomp-InsaneRamZes\Game\sunward\work\hook044\build-msvc`.

Build Tools 2022 itself is marked incomplete/reboot-required by the VS
installer, but `cl.exe`, `link.exe`, `rc.exe` and the SDK headers/libraries
were available and the direct MSVC build succeeded.

The expected FidelityFX submodule header
`FidelityFX-2.4.0/FidelityFX-SDK/Kits/OpenSource/nlohmann/json.hpp`
is absent in this checkout. For this build, the official nlohmann/json
v3.11.3 single-header file was provided only through a staging include
path, not copied into the game or repository. Its SHA-256:
`9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6`.
Restore normal dependency provisioning for clean builds.

The two manifest test targets explicitly enable `/EHsc` so exceptions
raised while validating malformed sidecars unwind C++ stack objects and
close their file handles. After this correction **20/20 CTest tests passed**,
including native GDI+ pixel/rounded-corner tests,
`status_overlay_lifecycle`, `status_overlay_surface`, SDK contracts, ASI
loading and both manifest tests.

The DeveloperConsole test can be sensitive to which desktop window has
foreground focus; a repeat of that isolated test and the final full
20-test run were successful. Earlier MinGW-only GDI+ failures are not
present in the successful MSVC test run.

## Installed DLL

The compiled `ScriptHookVI.dll` was installed at:

`D:\GTAVI\GTA.6.Recomp-InsaneRamZes\Game\extra\ScriptHookVI.dll`.

- Installed SHA-256:
  `e9fce1a10219800ab89589415d2434c75069f2a64ba59356af8818c5ead10128`.
- Previous DLL SHA-256:
  `4e48ac304a41c8df35e9b7d241a25de55454e619bd55a2ab00e958e55a4e7049`.
- Backup:
  `D:\GTAVI\GTA.6.Recomp-InsaneRamZes\Game\backups\script-hook-0.4.4-20261205-082912Z-4e48ac30\ScriptHookVI.dll`.
- The deployed DLL imports only Windows system libraries
  `GDI32.DLL`, `GDIPLUS.DLL`, `KERNEL32.DLL` and `USER32.DLL`.
  There are no MinGW DLL dependencies.

No installed Monitor ASI, runtime executable or existing user INI
was replaced. An isolated copy of the installed DLL successfully returned
`Initialize=0` and `Shutdown=0`, retained ABI 1, and generated
`ScriptHookVI.ini` adjacent to the DLL with `ToggleKey=F3`,
`ShowActivity=1` and `AnimationMode=unfold`. The game's own INI is created
on the first successful in-game initialization if one does not exist.

## Remaining visual verification

The standard launcher process (`PlayGTAVI.exe`) started and opened a
`Sunward PC` window. The actual game process was not observed, so the
0.4.4 panel **has not been visually confirmed inside a running game**.
The MSVC tests do validate the actual Windows layered-window rendering
path in an isolated test host. Do not equate that with an in-game screenshot.

No Git commit/push was requested or performed during this installation.
