# GTA6.exe guest API and Script Hook integration audit — 2026-12-05

## Exact image identity

The installed Game/GTA6.exe is a 121,467,936-byte guarded wrapper. Its
outer PE VERSIONINFO is 9.9.27.0 / 9.9.27.0. The inner guest PE is 120,181,760
bytes, AMD64 PE32+, preferred base 0x140000000, image size 0x0B06D000,
entry RVA 0x056A1EC8, with two TLS callbacks. The inner guest has no Windows
VERSIONINFO resource; therefore 9.9.27.0 is a wrapper/container version,
not the guest build identity.

Runtime inspect reports the inner guest BLAKE3:
95c24bede05a86a50481df15412d59dc117a6b949bc190ceff1084e4fb3a22f9.
CodeView identifies game_scarlett_master.pdb with key
2A6912BAEB4F427F4C4C44205044422E1. The PDB file itself was not found or
validated. The guest exports one named symbol: __PcAllocationHooks__,
which is a memory ABI, not a gameplay API.

## Import and binding evidence

A binding-only run of the installed runtime/ScarlettPort-Runtime.exe
mapped the guest image and resolved its imports without calling the guest
entry point:

- Main guest image: 587/587 imports; 93 HLE, 456 host, 38 title DLL, 0 missing.
- libHttpClient.dll: 151/151 imports; 18 HLE, 133 host, 0 title, 0 missing.
- Native providers loaded: PcFidelityFX.dll, PcBvhBuilder.dll,
  BinkPcBridge.dll, and pctex.dll.
- Runtime selected Windows PC and native PcMemoryStatisticsV5.

The guest imports PC compatibility modules pcvm, pcgfx, pcds, pcio, pcop,
pcau, pctex, PcBvhBuilder, PcFidelityFX, BinkPcBridge, libHttpClient, and
GameInput. Binding success proves that import slots were resolved for this
run; it does not prove all dynamic factory calls, virtual methods, rendering
paths or gameplay semantics.

## Script Hook integration boundary

extra_libraries.rs confines and statically verifies extra/ScriptHookVI.dll.
On --execute, the runtime loads it with LoadLibraryExW into the Runtime
process and defers Hook initialization to the first guest ORIGIN frame
callback. The Hook is therefore in-process with the host runtime; it is not
injected into a separate native GTA6.exe process. It receives input snapshots,
task scheduling, services, extension queries, module diagnostics, selected
executable identity and, in 0.4.7, a verified guest image/API integration
snapshot.

The 0.4.7 snapshot distinguishes:
- outer executable PE FileVersion/ProductVersion;
- inner guest BLAKE3 and CodeView identity;
- main-image and title-DLL import counts by HLE/host/title/missing provenance;
- PC memory, graphics, audio, storage, texture, BVH, FidelityFX, video,
  HTTP and GameInput modules whose imports/providers were actually present
  and resolved;
- Scaleform, native input, prompts and native frontend hooks only when their
  guarded installation routines returned success.

Entity, Player and World APIs are not advertised. The single exported
__PcAllocationHooks__ symbol and the imported PC compatibility modules do
not establish safe gameplay object APIs. Direct guest calls require verified
calling conventions, object layouts, ownership, thread affinity and build
guards; no guessed addresses or synthetic zero-valued interfaces are exposed.

## Compatibility manifest policy

Schema 3 game_file_versions checks the selected outer executable's PE
FileVersion only. It must not be interpreted as a guest-build identity.
Schema 4 game_builds checks exact guest BLAKE3 identities and rejects a
version-dependent ASI when the runtime did not provide a verified guest
identity or the hash is not in the allowlist. Schema 1/2 and unmanifested
legacy plugins retain their prior behavior and are reported as undeclared.

## Validation scope

Static PE inspection, runtime inspect, and binding-only import resolution
were completed. The guest entry point was not executed in the binding-only
run. The Hook 0.4.7 Release build, runtime bridge build, native tests,
deployment and real gameplay/panel validation are tracked separately in the
0.4.7 validation record.
