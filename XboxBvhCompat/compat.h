#pragma once
#include "native_dxr.h"
#include <cstddef>

// Private desktop integration contract. A provider registers this interface on its
// D3D12 device with SetPrivateDataInterface, and owns the address map, fences,
// reference geometry and preconverted BLAS cache. No public DLL export is added.
struct __declspec(uuid("C78E414D-A725-4EAD-865F-A435678548D5")) IBvhNativeAssets : IUnknown {
    // Resolve only exact, preconverted assets with verified identity and geometry.
    // On success return AddRef'd upload and destination resources. Source is a
    // valid same-driver, pointer-free serialized PC BLAS, immutable through the fence.
    virtual HRESULT STDMETHODCALLTYPE Resolve(
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC* desc,
        UINT64 header, ID3D12Resource** dest, UINT64* dest_offset,
        ID3D12Resource** upload, UINT64* upload_offset) = 0;
    // The host schedules postbuild readback and checks the result after its fence.
    virtual HRESULT STDMETHODCALLTYPE ValidateResult(ID3D12GraphicsCommandList4* list,
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC* desc) = 0;
};
struct D3D12XBOX_XDXR_STREAM_DESC { UINT64 words[2]; };
struct D3D12XBOX_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_BATCHED_DESC2 {
    NativeDxrBuild build;
    D3D12XBOX_XDXR_STREAM_DESC stream;
};
static_assert(sizeof(D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC) == 0x30);
static_assert(offsetof(NativeDxrBuild,post_count) == 0x30 && offsetof(NativeDxrBuild,post) == 0x38);
static_assert(offsetof(D3D12XBOX_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_BATCHED_DESC2,stream) == 0x40);
static_assert(sizeof(D3D12XBOX_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_BATCHED_DESC2) == 0x50);
// The caller owns storage. These are the only three machine words touched.
struct BvhState { ID3D12Device* device; void* reserved[2]; };
static_assert(sizeof(BvhState)==24);
