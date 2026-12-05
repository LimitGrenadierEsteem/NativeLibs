#define NATIVE_DXR_BUILD
#include "native_dxr.h"
#include <wrl/client.h>
#include <cstring>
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
// Desktop CPU descriptors only. The caller must supply readable arrays
// of NumDescs elements; never dereference console or GPU pointers here.
static bool geometry_valid(const D3D12_RAYTRACING_GEOMETRY_DESC& g, bool recording) noexcept {
    constexpr UINT flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE |
        D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION;
    if (static_cast<UINT>(g.Flags) & ~flags) return false;
    if (g.Type == D3D12_RAYTRACING_GEOMETRY_TYPE_PROCEDURAL_PRIMITIVE_AABBS) {
        const auto& x=g.AABBs;
        if (x.AABBCount && (x.AABBs.StrideInBytes < sizeof(D3D12_RAYTRACING_AABB) ||
            x.AABBs.StrideInBytes % D3D12_RAYTRACING_AABB_BYTE_ALIGNMENT ||
            (recording && !aligned(x.AABBs.StartAddress,D3D12_RAYTRACING_AABB_BYTE_ALIGNMENT)))) return false;
        return true;
    }
    if (g.Type != D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES) return false;
    const auto& t=g.Triangles;
    if (t.IndexCount) {
        if (t.IndexCount % 3 || (t.IndexFormat != DXGI_FORMAT_R16_UINT && t.IndexFormat != DXGI_FORMAT_R32_UINT)) return false;
        if (recording && !aligned(t.IndexBuffer,t.IndexFormat==DXGI_FORMAT_R16_UINT?2:4)) return false;
    } else if (t.IndexFormat!=DXGI_FORMAT_UNKNOWN || t.IndexBuffer || t.VertexCount%3) return false;
    if (t.VertexCount && (!t.VertexBuffer.StrideInBytes || t.VertexFormat==DXGI_FORMAT_UNKNOWN ||
        (recording && !t.VertexBuffer.StartAddress))) return false;
    // Prebuild may only test the presence of the optional transform GPU address.
    if (recording && t.Transform3x4 && t.Transform3x4 % D3D12_RAYTRACING_TRANSFORM3X4_BYTE_ALIGNMENT) return false;
    return true;
}
static bool inputs_valid(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& i, bool recording) noexcept {
    if (!flags_valid(i.Flags)) return false;
    if (i.Type == D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL)
        return i.DescsLayout == D3D12_ELEMENTS_LAYOUT_ARRAY &&
            (!i.NumDescs || !recording ||
             aligned(i.InstanceDescs,D3D12_RAYTRACING_INSTANCE_DESCS_BYTE_ALIGNMENT));
    if (i.Type != D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL || !i.NumDescs)
        return false;
    // Reject invalid layout, null entries and mixed triangle/AABB BLAS
    // before the driver receives a prebuild query or any batch commands.
    if (i.NumDescs > 65536) return false;
    if (i.DescsLayout == D3D12_ELEMENTS_LAYOUT_ARRAY) {
        if (!i.pGeometryDescs) return false;
    } else if (i.DescsLayout == D3D12_ELEMENTS_LAYOUT_ARRAY_OF_POINTERS) {
        if (!i.ppGeometryDescs) return false;
    } else return false;
    D3D12_RAYTRACING_GEOMETRY_TYPE type{};
    for (UINT k=0;k<i.NumDescs;++k) {
        const auto* g=i.DescsLayout==D3D12_ELEMENTS_LAYOUT_ARRAY?&i.pGeometryDescs[k]:i.ppGeometryDescs[k];
        if (!g || !geometry_valid(*g,recording)) return false;
        if (!k) type=g->Type;
        else if (type!=g->Type) return false;
    }
    return true;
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
    if (!inputs_valid(*in,false)) return E_INVALIDARG;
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
        if (!inputs_valid(d.Inputs,true) || !aligned(d.DestAccelerationStructureData,a) ||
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

static bool buffer_extent(ID3D12Resource* r, UINT64 offset, UINT64 bytes, bool uav) noexcept {
    if (!r || !bytes) return false;
    const auto desc=r->GetDesc();
    return desc.Dimension==D3D12_RESOURCE_DIMENSION_BUFFER && offset<=desc.Width &&
        bytes<=desc.Width-offset && (!uav || (desc.Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
}
static bool same_device(ID3D12Device* device, ID3D12Resource* resource) noexcept {
    ComPtr<ID3D12Device> rdev;
    ComPtr<IUnknown> a,b;
    return device && resource && SUCCEEDED(resource->GetDevice(IID_PPV_ARGS(&rdev))) &&
        SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&a))) && SUCCEEDED(rdev.As(&b)) && a.Get()==b.Get();
}
NDXR HRESULT WINAPI NativeDxrSerializeBlas(ID3D12GraphicsCommandList* list, ID3D12Resource* dst, UINT64 offset,
    D3D12_GPU_VIRTUAL_ADDRESS src, UINT64 bytes) noexcept {
    constexpr auto a=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
    if(!list||!dst) return E_POINTER;
    if(!aligned(src,a)||!buffer_extent(dst,offset,bytes,true)||offset%a||
       !aligned(dst->GetGPUVirtualAddress()+offset,a)||bytes<sizeof(D3D12_SERIALIZED_RAYTRACING_ACCELERATION_STRUCTURE_HEADER))
        return E_INVALIDARG;
    ComPtr<ID3D12GraphicsCommandList4> l;auto hr=list->QueryInterface(IID_PPV_ARGS(&l));
    if(FAILED(hr))return hr;
    ComPtr<ID3D12Device> device;hr=list->GetDevice(IID_PPV_ARGS(&device));
    if (FAILED(hr)) return hr;
    if (!same_device(device.Get(),dst)) return E_INVALIDARG;
    l->CopyRaytracingAccelerationStructure(dst->GetGPUVirtualAddress()+offset,src,
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_SERIALIZE);
    return S_OK;
}
NDXR HRESULT WINAPI NativeDxrRestoreBlas(ID3D12GraphicsCommandList* list, ID3D12Resource* dst, UINT64 dst_offset,
    ID3D12Resource* source, UINT64 source_offset) noexcept {
    constexpr auto a=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
    using Header=D3D12_SERIALIZED_RAYTRACING_ACCELERATION_STRUCTURE_HEADER;
    if(!list||!dst||!source) return E_POINTER;
    if(dst==source||dst_offset%a||source_offset%a||
       !buffer_extent(source,source_offset,sizeof(Header),false)||
       !aligned(source->GetGPUVirtualAddress()+source_offset,a))return E_INVALIDARG;
    D3D12_HEAP_PROPERTIES props{};D3D12_HEAP_FLAGS flags{};
    auto hr=source->GetHeapProperties(&props,&flags);
    if(FAILED(hr)||props.Type!=D3D12_HEAP_TYPE_UPLOAD)return E_INVALIDARG;
    void* data=nullptr;
    D3D12_RANGE read{static_cast<SIZE_T>(source_offset),static_cast<SIZE_T>(source_offset+sizeof(Header))};
    hr=source->Map(0,&read,&data);if(FAILED(hr))return hr;
    Header h{};memcpy(&h,static_cast<const BYTE*>(data)+source_offset,sizeof(h));
    D3D12_RANGE no{};source->Unmap(0,&no);
    // TLAS pointers require remapping; console and unknown serialized formats
    // must never reach the driver. Header checks are not proof of provenance:
    // callers may only supply blobs produced by the native serializer.
    if(h.NumBottomLevelAccelerationStructurePointersAfterHeader!=0)return E_NOTIMPL;
    if(h.SerializedSizeInBytesIncludingHeader<sizeof(Header)||
       !buffer_extent(source,source_offset,h.SerializedSizeInBytesIncludingHeader,false)||
       !buffer_extent(dst,dst_offset,h.DeserializedSizeInBytes,true)||
       !aligned(dst->GetGPUVirtualAddress()+dst_offset,a))return E_INVALIDARG;
    ComPtr<ID3D12Device5> device;hr=list->GetDevice(IID_PPV_ARGS(&device));if(FAILED(hr))return hr;
    ComPtr<ID3D12Device> src_device,dst_device;
    if(FAILED(source->GetDevice(IID_PPV_ARGS(&src_device)))||FAILED(dst->GetDevice(IID_PPV_ARGS(&dst_device))))return E_INVALIDARG;
    ComPtr<IUnknown> a_id,b_id,c_id;
    if(FAILED(device.As(&a_id))||FAILED(src_device.As(&b_id))||FAILED(dst_device.As(&c_id))||
       a_id.Get()!=b_id.Get()||a_id.Get()!=c_id.Get())return E_INVALIDARG;
    if(device->CheckDriverMatchingIdentifier(D3D12_SERIALIZED_DATA_RAYTRACING_ACCELERATION_STRUCTURE,
       &h.DriverMatchingIdentifier)!=D3D12_DRIVER_MATCHING_IDENTIFIER_COMPATIBLE_WITH_DEVICE)return E_NOTIMPL;
    ComPtr<ID3D12GraphicsCommandList4> l;hr=list->QueryInterface(IID_PPV_ARGS(&l));if(FAILED(hr))return hr;
    l->CopyRaytracingAccelerationStructure(dst->GetGPUVirtualAddress()+dst_offset,
        source->GetGPUVirtualAddress()+source_offset,D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_DESERIALIZE);
    return S_OK;
}
