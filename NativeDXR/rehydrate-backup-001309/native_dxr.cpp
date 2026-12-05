#define NATIVE_DXR_BUILD
#include "native_dxr.h"
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

static bool aligned(UINT64 va, UINT64 alignment) noexcept {
    return va && va % alignment == 0;
}
static bool flags_valid(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS f) noexcept {
    constexpr UINT known = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE |
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION |
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE |
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD |
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_MINIMIZE_MEMORY |
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
    const UINT v=static_cast<UINT>(f);
    return !(v & ~known) && !((v & 4u) && (v & 8u)) &&
        (!(v & D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE) ||
          (v & D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE));
}
static bool post_valid(const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC& p) noexcept {
    if (!aligned(p.DestBuffer,8)) return false;
    switch(p.InfoType) {
    case D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE:
    case D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_TOOLS_VISUALIZATION:
    case D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_SERIALIZATION:
    case D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_CURRENT_SIZE:
        return true;
    default: return false;
    }
}
static bool inputs_valid(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& i) noexcept {
    if (!flags_valid(i.Flags)) return false;
    if (i.Type == D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL)
        return i.DescsLayout == D3D12_ELEMENTS_LAYOUT_ARRAY &&
            (!i.NumDescs || aligned(i.InstanceDescs,D3D12_RAYTRACING_INSTANCE_DESCS_BYTE_ALIGNMENT));
    if (i.Type != D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL || !i.NumDescs)
        return false;
    if (i.DescsLayout == D3D12_ELEMENTS_LAYOUT_ARRAY) return i.pGeometryDescs != nullptr;
    if (i.DescsLayout == D3D12_ELEMENTS_LAYOUT_ARRAY_OF_POINTERS) return i.ppGeometryDescs != nullptr;
    return false;
}
NDXR HRESULT WINAPI NativeDxrGetTier(ID3D12Device* device,D3D12_RAYTRACING_TIER* tier) noexcept {
    if (!tier) return E_POINTER;
    *tier=D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
    if (!device) return E_POINTER;
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 opts{};
    auto hr=device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&opts,sizeof(opts));
    if (SUCCEEDED(hr)) *tier=opts.RaytracingTier;
    return hr;
}
NDXR HRESULT WINAPI NativeDxrPrebuild(ID3D12Device* device,const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS* in,D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO* out) noexcept {
    if (!out) return E_POINTER;
    *out={};
    if (!device || !in) return E_POINTER;
    if (!inputs_valid(*in)) return E_INVALIDARG;
    ComPtr<ID3D12Device5> d;auto hr=device->QueryInterface(IID_PPV_ARGS(&d));
    if (FAILED(hr)) return hr;
    d->GetRaytracingAccelerationStructurePrebuildInfo(in,out);
    return out->ResultDataMaxSizeInBytes ? S_OK : E_FAIL;
}
NDXR HRESULT WINAPI NativeDxrBuildBatch(ID3D12GraphicsCommandList* list,UINT count,const NativeDxrBuild* items) noexcept {
    if (!list || (count && !items)) return E_POINTER;
    if (!count) return S_OK;
    if (count>65536) return E_INVALIDARG;
    constexpr auto a=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
    // Validate the entire batch before recording any work.
    for (UINT i=0;i<count;++i) {
        const auto& b=items[i];const auto& d=b.desc;
        if (!inputs_valid(d.Inputs) || !aligned(d.DestAccelerationStructureData,a) ||
            !aligned(d.ScratchAccelerationStructureData,a) || (b.post_count && !b.post) ||
            b.post_count>64) return E_INVALIDARG;
        const bool update=(d.Inputs.Flags&D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE)!=0;
        if (d.DestAccelerationStructureData == d.ScratchAccelerationStructureData ||
            d.SourceAccelerationStructureData == d.ScratchAccelerationStructureData ||
            (update ? !aligned(d.SourceAccelerationStructureData,a) : d.SourceAccelerationStructureData!=0))
            return E_INVALIDARG;
        for (UINT j=0;j<b.post_count;++j) if (!post_valid(b.post[j])) return E_INVALIDARG;
    }
    ComPtr<ID3D12GraphicsCommandList4> l;auto hr=list->QueryInterface(IID_PPV_ARGS(&l));
    if (FAILED(hr)) return hr;
    D3D12_RESOURCE_BARRIER barrier{};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
    for (UINT i=0;i<count;++i) {
        if (i) l->ResourceBarrier(1,&barrier);
        const auto& b=items[i];l->BuildRaytracingAccelerationStructure(&b.desc,b.post_count,b.post);
    }
    return S_OK;
}
NDXR HRESULT WINAPI NativeDxrCopy(ID3D12GraphicsCommandList* list,D3D12_GPU_VIRTUAL_ADDRESS dst,D3D12_GPU_VIRTUAL_ADDRESS src,D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE mode) noexcept {
    if (!list) return E_POINTER;
    constexpr auto a=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
    if (!aligned(src,a)||!aligned(dst,a)||src==dst) return E_INVALIDARG;
    // No cross-vendor serialization or undocumented console formats.
    if (mode!=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_CLONE &&
        mode!=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT) return E_NOTIMPL;
    ComPtr<ID3D12GraphicsCommandList4> l;auto hr=list->QueryInterface(IID_PPV_ARGS(&l));
    if (FAILED(hr)) return hr;
    l->CopyRaytracingAccelerationStructure(dst,src,mode);return S_OK;
}
NDXR HRESULT WINAPI NativeDxrPostbuild(ID3D12GraphicsCommandList* list,const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC* desc,UINT count,const D3D12_GPU_VIRTUAL_ADDRESS* sources) noexcept {
    if (!list||!desc||(count&&!sources)) return E_POINTER;
    if (!count||count>65536||!post_valid(*desc)) return E_INVALIDARG;
    for (UINT i=0;i<count;++i) if (!aligned(sources[i],D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT)) return E_INVALIDARG;
    ComPtr<ID3D12GraphicsCommandList4> l;auto hr=list->QueryInterface(IID_PPV_ARGS(&l));
    if (FAILED(hr)) return hr;
    l->EmitRaytracingAccelerationStructurePostbuildInfo(desc,count,sources);return S_OK;
}
