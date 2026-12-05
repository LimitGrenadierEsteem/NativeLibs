# Independent native video / D3D12 integration probe

Build with the MSYS2 MinGW64 C++ compiler:

```
g++ -std=c++17 -O2 probe.cpp -L. -lNativeBink -ld3d12 -ldxgi -ld3dcompiler -luser32 -o video-gpu-probe.exe
```

Run from this folder:

```
video-gpu-probe.exe ../NativeBink/samples/ge_video_86l.bk2 1
video-gpu-probe.exe ../NativeBink/samples/ge_video_86l.bk2 10
```

The first run decodes 12 consecutive frames; the second uses 12 sampled seek positions. The probe tests native decoder callbacks, planar uploads, SRV/UAV descriptors, HLSL compute conversion, swap-chain presentation, fence completion and readback against a CPU implementation of the same full-range conversion. PPM files contain readback pixels. Audio PCM delivery is checked, not audible playback. The Windows D3D12 debug layer was unavailable. This does not exercise title-specific resource translation, proprietary callback layouts, or the game runtime. No game files are modified.

Results: probe.log (seek test), sequential.log (sequential test).
