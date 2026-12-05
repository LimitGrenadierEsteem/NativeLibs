#pragma once
#include <windows.h>
#include <d3d12.h>

#ifdef NATIVE_DXR_BUILD
#define NDXR extern "C" __declspec(dllexport)
#else
#define NDXR extern "C" __declspec(dllimport)
#endif

// Native desktop ABI only. Callers own resource lifetimes, states, capacity,
// GPU address translation and cross-queue synchronization. Never pass Xbox
// serialized acceleration structures, stream descriptors or guest pointers.
struct NativeDxrBuild {
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc;
    UINT post_count;
    const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC* post;
};

NDXR HRESULT WINAPI NativeDxrGetTier(ID3D12Device*, D3D12_RAYTRACING_TIER*) noexcept;
NDXR HRESULT WINAPI NativeDxrPrebuild(ID3D12Device*, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS*, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO*) noexcept;
NDXR HRESULT WINAPI NativeDxrBuildBatch(ID3D12GraphicsCommandList*, UINT, const NativeDxrBuild*) noexcept;
NDXR HRESULT WINAPI NativeDxrCopy(ID3D12GraphicsCommandList*, D3D12_GPU_VIRTUAL_ADDRESS, D3D12_GPU_VIRTUAL_ADDRESS, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE) noexcept;
NDXR HRESULT WINAPI NativeDxrPostbuild(ID3D12GraphicsCommandList*, const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC*, UINT, const D3D12_GPU_VIRTUAL_ADDRESS*) noexcept;
