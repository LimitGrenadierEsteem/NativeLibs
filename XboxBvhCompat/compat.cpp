#include "compat.h"
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <memory>
#include <new>
#include <cstdint>
using Microsoft::WRL::ComPtr;
using Desc = D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC;
using List = ID3D12GraphicsCommandList;
using Batch = D3D12XBOX_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_BATCHED_DESC2;
using Stream = D3D12XBOX_XDXR_STREAM_DESC;
using Post = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC;
using Info = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO;
using Inputs = D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS;
constexpr HRESULT unsupported = HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
constexpr UINT max_batch = 65536;
static std::atomic<bool> morton64{false};
static constexpr GUID native_device_key =
    {0x71fb0a36,0x6fda,0x44c6,{0x9b,0xaa,0x44,0x86,0x23,0x55,0x1d,0x9c}};

// Void methods have no error return. An isolated caller can catch the exact
// HRESULT; never turn a rejected command into an apparently successful build.
static void checked(HRESULT hr) {
    if (FAILED(hr)) RaiseException(static_cast<DWORD>(hr), EXCEPTION_NONCONTINUABLE, 0, nullptr);
}
static bool read_at(UINT64 base, size_t offset, void* dst, size_t size) {
    if (!base || base > UINT64_MAX - offset || base + offset > UINT64_MAX - size) return false;
    SIZE_T read = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(base + offset),
                             dst, size, &read) && read == size;
}
// Game runtime COM lookalikes must never reach the native backend. Its separate
// translation layer must hand in actual desktop D3D12 device and recording list.
static bool desktop_object(const void* object) {
    const void* table = nullptr;
    const void* query = nullptr;
    if (!read_at(reinterpret_cast<UINT64>(object), 0, &table, sizeof(table)) ||
        !read_at(reinterpret_cast<UINT64>(table), 0, &query, sizeof(query))) return false;
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(query), &owner)) return false;
    return owner == GetModuleHandleW(L"D3D12Core.dll") || owner == GetModuleHandleW(L"d3d12.dll") ||
           owner == GetModuleHandleW(L"d3d12SDKLayers.dll");
}
// Only the title device can return this runtime's private desktop-device key.
// Match the guest list's COM owner before applying the renderer's RT-off policy.
static HMODULE com_owner(const void* object) {
    const void* table = nullptr;
    const void* query = nullptr;
    HMODULE owner = nullptr;
    if (!read_at(reinterpret_cast<UINT64>(object), 0, &table, sizeof(table)) ||
        !read_at(reinterpret_cast<UINT64>(table), 0, &query, sizeof(query))) return nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(query), &owner)) return nullptr;
    return owner;
}
static bool rt_off_list(const BvhState* self, const List* list) {
    return self && self->reserved[0] && com_owner(list) == self->reserved[0];
}
static HRESULT list_for(BvhState* self, List* list) {
    if (!self || !self->device || !list) return E_POINTER;
    if (!desktop_object(list)) return unsupported;
    ComPtr<ID3D12Device> owner;
    HRESULT hr = list->GetDevice(IID_PPV_ARGS(&owner));
    if (FAILED(hr)) return hr;
    ComPtr<IUnknown> a,b;
    hr = self->device->QueryInterface(IID_PPV_ARGS(&a));
    if (FAILED(hr)) return hr;
    hr = owner.As(&b);
    if (FAILED(hr)) return hr;
    return a.Get() == b.Get() ? S_OK : E_INVALIDARG;
}
// Public operations can feed the next method or a shader immediately.
static void order_as_writes(List* list) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    list->ResourceBarrier(1,&barrier);
}
static bool extended(const Stream& stream) { return stream.words[0] || stream.words[1]; }
static HRESULT acquire_device(ID3D12Device11* device, ID3D12Device** out) {
    *out = nullptr;
    if (!device) return E_POINTER;
    if (desktop_object(device)) return device->QueryInterface(IID_PPV_ARGS(out));
    // The port device shares the COM prefix. Its metadata hands the caller
    // an owned reference to the same adapter the runtime uses for rendering.
    UINT bytes = sizeof(*out);
    HRESULT hr = device->GetPrivateData(native_device_key,&bytes,out);
    if (FAILED(hr) || bytes != sizeof(*out) || !*out) {
        *out = nullptr;
        return unsupported;
    }
    // Module handles are virtualized in a title DLL. The private key returns
    // an owned PC device; check its DXR COM interface before retaining it.
    ComPtr<ID3D12Device> owned;
    owned.Attach(*out);
    *out = nullptr;
    if (owned.Get() == device) return unsupported;
    ComPtr<ID3D12Device5> dxr;
    hr = owned.As(&dxr);
    if (FAILED(hr)) return hr;
    *out = owned.Detach();
    return S_OK;
}
// Match the runtime's explicit opt-in and its hardware eligibility policy.
static bool guest_rt_requested() {
    const wchar_t* names[] = {
        L"SCARLETT_RAY_TRACING", L"VICTORY_RAY_TRACING",
        L"SCARLETT_RAYTRACING", L"VICTORY_RAYTRACING",
        L"SCARLETT_BVH_BUILDER", L"VICTORY_BVH_BUILDER",
    };
    for (auto name : names) {
        wchar_t value[32]{};
        SetLastError(ERROR_SUCCESS);
        const auto n = GetEnvironmentVariableW(name, value, 32);
        if (!n && GetLastError() == ERROR_ENVVAR_NOT_FOUND) continue;
        if (n >= 32) return false;
        const wchar_t* begin=value;
        while (*begin==L' ' || *begin==L'\t' || *begin==L'\r' || *begin==L'\n') ++begin;
        const wchar_t* end=begin;
        if (*end++ != L'1') return false;
        while (*end==L' ' || *end==L'\t' || *end==L'\r' || *end==L'\n') ++end;
        return !*end;
    }
    return false;
}
static bool guest_hardware_rt(ID3D12Device* device) {
    if (!device || !guest_rt_requested()) return false;
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options{};
    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_5};
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&options,sizeof(options)))
        && options.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1
        && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,&sm,sizeof(sm)))
        && sm.HighestShaderModel >= D3D_SHADER_MODEL_6_5;
}
extern "C" BvhState* bvh_construct(BvhState* self, ID3D12Device11* device, bool cpu_only) {
    if (!self) checked(E_POINTER);
    *self = {};
    if (device || !cpu_only) checked(acquire_device(device,&self->device));
    if (device && self->device && !desktop_object(device)) {
        if (!guest_hardware_rt(self->device)) self->reserved[0] = com_owner(device);
    }
    return self;
}
extern "C" void bvh_destroy(BvhState* self) {
    if (self && self->device) self->device->Release();
    if (self) *self = {};
}
extern "C" void bvh_prebuild(BvhState* self, const Inputs* inputs, const Stream* stream, Info* out) {
    if (!out) checked(E_POINTER);
    *out = {};
    if (!self || !self->device) checked(E_POINTER);
    if (stream && extended(*stream)) checked(unsupported);
    checked(NativeDxrPrebuild(self->device, inputs, out));
}
extern "C" void bvh_build(BvhState* self, ID3D12GraphicsCommandList4* list,
                          const Desc* desc, UINT count, const Post* post) {
    if (rt_off_list(self,list)) return;
    checked(list_for(self,list));
    if (!desc) checked(E_POINTER);
    if (morton64.load(std::memory_order_relaxed)) checked(unsupported);
    NativeDxrBuild entry{*desc,count,post};
    checked(NativeDxrBuildBatch(list,1,&entry));
    order_as_writes(list);
}
static HRESULT batch_impl(List* list, UINT count, const Batch* batch) {
    if (!count) return S_OK;
    if (!batch) return E_POINTER;
    if (count > max_batch) return E_INVALIDARG;
    for (UINT i=0; i<count; ++i) if (extended(batch[i].stream)) return unsupported;
    if (count==1) return NativeDxrBuildBatch(list,1,&batch->build);
    std::array<NativeDxrBuild,16> stack;
    std::unique_ptr<NativeDxrBuild[]> heap;
    if (count > stack.size()) {
        heap.reset(new(std::nothrow) NativeDxrBuild[count]);
        if (!heap) return E_OUTOFMEMORY;
    }
    auto entries = heap ? heap.get() : stack.data();
    for (UINT i=0; i<count; ++i) entries[i] = batch[i].build;
    return NativeDxrBuildBatch(list,count,entries);
}
extern "C" void bvh_batch(BvhState* self, ID3D12GraphicsCommandList6* list, UINT count, const Batch* items) {
    if (rt_off_list(self,list)) return;
    checked(list_for(self,list));
    if (count && morton64.load(std::memory_order_relaxed)) checked(unsupported);
    checked(batch_impl(list,count,items));
    if (count) order_as_writes(list);
}
extern "C" void bvh_copy_as(BvhState* self, ID3D12GraphicsCommandList4* list,
                            UINT64 dest, UINT64 src, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE mode) {
    if (rt_off_list(self,list)) return;
    checked(list_for(self,list));
    checked(NativeDxrCopy(list,dest,src,mode));
    order_as_writes(list);
}
static UINT crc_word(UINT crc, UINT word) {
    for (int i=0; i<32; ++i) {
        const UINT low = (crc ^ word) & 1u;
        crc = (crc >> 1) ^ (low ? 0xedb88320u : 0u);
        word >>= 1;
    }
    return crc;
}
extern "C" HRESULT bvh_validate_desc(BvhState*, const Desc* desc) {
    if (!desc) return E_POINTER;
    UINT expected = 0;
    if (!read_at(desc->SourceAccelerationStructureData,8,&expected,sizeof(expected))) return E_INVALIDARG;
    const auto& in = desc->Inputs;
    if (in.Type != D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL ||
        in.NumDescs > D3D12_RAYTRACING_MAX_GEOMETRIES_PER_BOTTOM_LEVEL_ACCELERATION_STRUCTURE ||
        (in.DescsLayout != D3D12_ELEMENTS_LAYOUT_ARRAY && in.DescsLayout != D3D12_ELEMENTS_LAYOUT_ARRAY_OF_POINTERS))
        return E_INVALIDARG;
    UINT crc = crc_word(0,in.NumDescs);
    for (UINT i=0; i<in.NumDescs; ++i) {
        UINT64 base = reinterpret_cast<UINT64>(in.pGeometryDescs);
        size_t offset = size_t(i) * sizeof(D3D12_RAYTRACING_GEOMETRY_DESC);
        if (in.DescsLayout == D3D12_ELEMENTS_LAYOUT_ARRAY_OF_POINTERS) {
            if (!read_at(base,size_t(i)*sizeof(base),&base,sizeof(base))) return E_INVALIDARG;
            offset = 0;
        }
        D3D12_RAYTRACING_GEOMETRY_DESC geometry{};
        if (!read_at(base,offset,&geometry,sizeof(geometry))) return E_INVALIDARG;
        crc = crc_word(crc,geometry.Flags);
        if (geometry.Type == D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES) {
            crc = crc_word(crc,geometry.Triangles.IndexFormat);
            crc = crc_word(crc,geometry.Triangles.IndexCount);
            crc = crc_word(crc,geometry.Triangles.VertexCount);
        } else if (geometry.Type != D3D12_RAYTRACING_GEOMETRY_TYPE_PROCEDURAL_PRIMITIVE_AABBS) return E_INVALIDARG;
    }
    return crc == expected ? S_OK : E_INVALIDARG;
}
static HRESULT provider(BvhState* self, ComPtr<IBvhNativeAssets>& assets) {
    if (!self || !self->device) return unsupported;
    UINT size = sizeof(IUnknown*);
    ComPtr<IUnknown> registered;
    const HRESULT hr = self->device->GetPrivateData(__uuidof(IBvhNativeAssets),&size,registered.GetAddressOf());
    if (FAILED(hr) || size != sizeof(IUnknown*) || !registered) return unsupported;
    return registered.As(&assets);
}
extern "C" void bvh_validate_result(BvhState* self, ID3D12GraphicsCommandList4* list, const Desc* desc) {
    if (rt_off_list(self,list)) return;
    checked(list_for(self,list));
    if (!desc) checked(E_POINTER);
    ComPtr<IBvhNativeAssets> assets;
    HRESULT hr = provider(self,assets);
    if (SUCCEEDED(hr)) hr = assets->ValidateResult(list,desc);
    assets.Reset();
    checked(hr);
}
struct Restore {
    ComPtr<ID3D12Resource> dest, upload;
    UINT64 dest_offset = 0, upload_offset = 0;
    HRESULT record(List* list) const {
        return NativeDxrRestoreBlas(list,dest.Get(),dest_offset,upload.Get(),upload_offset);
    }
};
static HRESULT restore_batch(BvhState* self, List* list, UINT count, const Desc* desc, const UINT64* headers) {
    HRESULT hr = list_for(self,list);
    if (FAILED(hr) || !count) return hr;
    if (!desc) return E_POINTER;
    if (count > max_batch) return E_INVALIDARG;
    ComPtr<IBvhNativeAssets> assets;
    hr = provider(self,assets);
    if (FAILED(hr)) return hr;
    std::unique_ptr<Restore[]> items(new(std::nothrow) Restore[count]);
    if (!items) return E_OUTOFMEMORY;
    for (UINT i=0; i<count; ++i) {
        auto& item = items[i];
        const UINT64 header = headers ? headers[i] : desc[i].SourceAccelerationStructureData;
        if (!header || !desc[i].DestAccelerationStructureData ||
            desc[i].Inputs.Type != D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL) return E_INVALIDARG;
        hr = assets->Resolve(desc+i,header,&item.dest,&item.dest_offset,&item.upload,&item.upload_offset);
        if (FAILED(hr)) return hr;
        if (!item.dest || !item.upload) return E_INVALIDARG;
    }
    // Validate the entire immutable batch using the backend's own driver checks
    // on a list that is never submitted. A bad later entry cannot record a prefix.
    if (count > 1) {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<List> preflight;
        hr = self->device->CreateCommandAllocator(list->GetType(),IID_PPV_ARGS(&allocator));
        if (FAILED(hr)) return hr;
        hr = self->device->CreateCommandList(0,list->GetType(),allocator.Get(),nullptr,IID_PPV_ARGS(&preflight));
        if (FAILED(hr)) return hr;
        for (UINT i=0; i<count; ++i) if (FAILED(hr=items[i].record(preflight.Get()))) return hr;
        if (FAILED(hr=preflight->Close())) return hr;
    }
    for (UINT i=0; i<count; ++i) {
        if (FAILED(hr=items[i].record(list))) return hr;
        order_as_writes(list);
    }
    return S_OK;
}
extern "C" HRESULT bvh_rehydrate2(BvhState* self, ID3D12GraphicsCommandList8* list,
                                   UINT count, const Desc* desc, const UINT64* headers) {
    return restore_batch(self,list,count,desc,headers);
}
extern "C" HRESULT bvh_rehydrate_batch(BvhState* self, ID3D12GraphicsCommandList8* list, UINT count, const Desc* desc) {
    return restore_batch(self,list,count,desc,nullptr);
}
extern "C" HRESULT bvh_rehydrate(BvhState* self, ID3D12Device11* device, const Desc* desc) {
    if (!desc) return E_POINTER;
    if (!self || !self->device) return unsupported;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<List> list;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    if (device) {
        ComPtr<ID3D12Device> supplied;
        HRESULT same = acquire_device(device,&supplied);
        if (FAILED(same)) return same;
        ComPtr<IUnknown> a,b;
        if (FAILED(same=supplied.As(&a))) return same;
        if (FAILED(same=self->device->QueryInterface(IID_PPV_ARGS(&b)))) return same;
        if (a.Get() != b.Get()) return E_INVALIDARG;
    }
    D3D12_COMMAND_QUEUE_DESC q{};
    HRESULT hr = self->device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue));
    if (FAILED(hr)) return hr;
    hr = self->device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc));
    if (FAILED(hr)) return hr;
    hr = self->device->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&list));
    if (FAILED(hr)) return hr;
    hr = restore_batch(self,list.Get(),1,desc,nullptr);
    if (FAILED(hr)) return hr;
    if (FAILED(hr=list->Close())) return hr;
    if (FAILED(hr=self->device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))) return hr;
    ID3D12CommandList* submit[]={list.Get()};
    queue->ExecuteCommandLists(1,submit);
    if (FAILED(hr=queue->Signal(fence.Get(),1))) return hr;
    if (FAILED(hr=fence->SetEventOnCompletion(1,nullptr))) return hr;
    return self->device->GetDeviceRemovedReason();
}
extern "C" void bvh_morton(BvhState*, bool require_64_bit_layout) {
    // This is a process-wide build option in the public ABI. Reject a build
    // requiring that layout until a native encoder can produce it.
    morton64.store(require_64_bit_layout,std::memory_order_relaxed);
}
