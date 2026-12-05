# NativePC dependencies

Sunward pins third-party dependencies to the upstream revisions used in the local development tree. The seven Git submodules are references to the original publishers' repositories, not relicensed or mirrored copies. This repository pins each commit; do not use `git submodule update --remote` for a reproducible checkout.

This standalone repository contains the NativePC libraries and probes. Some integration examples and historical validation documents refer to the parent Sunward engine checkout; those engine sources are not included here.

## Checkout

From a fresh checkout:

```powershell
git clone --recurse-submodules https://github.com/LimitGrenadierEsteem/NativeLibs.git
cd NativeLibs
```

For an existing checkout, run `git submodule update --init --recursive` from the repository root. Nested dependencies can be large. The ZIP download on GitHub does not include submodule contents.

## Dependency inventory

| Dependency | Upstream revision | License information |
|---|---|---|
| DirectStorage source/samples | 9352da00f98764ac9f2768e424dacc2cac7cd66d | MIT, see LICENSE and NOTICES.txt |
| DirectX-Headers | v1.620.2 (61c7718954ec73dbdd43c723240fe1a0452a3724) | MIT |
| DirectXTex | a8e5dbf42909aeeb9fcf9c2ae399ae3c06737379 | MIT |
| FidelityFX SDK | v2.4.0 (7539ae8b6568ad29ed78a753404351daf3b5cca7) | Mixed terms; see docs/license.md and 3rdpartynotice.md. Some files permit binary-only redistribution. |
| libHttpClient | c5007fd9cbdc785518ea6dccc5751b125d451cc1 | MIT, see LICENSE.md and NOTICE.txt |
| Librempeg | 551f26ce8ef69f58306529a64e9489243c21f2e7 | GPL-3.0-or-later in combination; individual files have other terms. See LICENSE.md and COPYING.*. |
| D3D12 Memory Allocator | v3.2.1 (1753823e86d274ae1a2a55e6b9f9d206c3c30945) | MIT and third-party notices |

The upstream license files remain authoritative. A Git reference does not grant rights to redistribute a restricted SDK, and the parent project's GPL license does not replace third-party terms. For Librempeg binary releases, verify the applicable configuration, corresponding source and redistribution obligations separately.

## Microsoft SDK packages

The native DirectStorage and Agility SDK implementations are not fully open-source. Their development headers and redistributable runtime packages are available from the vendor, subject to their own terms:

- [Microsoft.Direct3D.DirectStorage 1.3.0](https://www.nuget.org/packages/Microsoft.Direct3D.DirectStorage/1.3.0)
- [Microsoft.Direct3D.D3D12 1.620.2](https://www.nuget.org/packages/Microsoft.Direct3D.D3D12/1.620.2)

After reviewing the license terms on those pages, restore the pinned packages with Python 3.11+:

```powershell
python tools/restore-native-sdks.py --accept-sdk-licenses
```

The script restores submodules and downloads the two exact NuGet versions, verifies SHA-256 against the local development packages, and extracts them into the paths expected by NativePC CMake probes. Existing extractions are not overwritten. A hash mismatch stops the operation.

To check top-level submodule revisions and cached package archive hashes without downloading:

```powershell
python tools/restore-native-sdks.py --verify-only
```

This does not validate nested submodule checkouts, existing extracted files, compiler availability, or all native build configurations.

The DirectX-Headers probe expects installed headers. With CMake and an appropriate Windows C++ toolchain, configure, build and install them into the local prefix:

```powershell
cmake -S DirectX12-1.620.2/DirectX-Headers -B DirectX12-1.620.2/build-msvc -DCMAKE_INSTALL_PREFIX="$PWD/DirectX12-1.620.2/install"
cmake --build DirectX12-1.620.2/build-msvc --config Release
cmake --install DirectX12-1.620.2/build-msvc --config Release
```

This dependency restore is not a full native build or distribution recipe. Proprietary vendor implementation source, downloaded game data, console SDKs, compiled libraries and local diagnostic/build artifacts are not included. Other generated files and build prerequisites may still be needed for individual native bridges.
