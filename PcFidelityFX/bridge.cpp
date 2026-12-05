#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <ffx_api.h>
#include <dx12/ffx_api_dx12.h>
#include <ffx_upscale.h>
#include <array>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <mutex>

namespace {
using Microsoft::WRL::ComPtr;
constexpr uint64_t installType = 0x5357464658010001ull;
constexpr uint64_t titleBackend = 0x01000002;
using Device = void* (WINAPI*)(void*);
using Emit = uint32_t (WINAPI*)(void*,void*,void* const*);
using Record = uint32_t (WINAPI*)(void*,size_t,void* const*,Emit,void*);
struct Install { ffxApiHeader header; Device device; Record record; };
std::atomic<Device> acquire{};
std::atomic<Record> record{};
std::mutex installMutex;
struct Sdk {
    PfnFfxConfigure configure{};
    PfnFfxCreateContext create{};
    PfnFfxDestroyContext destroy{};
    PfnFfxDispatch dispatch{};
    PfnFfxQuery query{};
    Sdk() {
        HMODULE self{};
        wchar_t path[32768]{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&installType), &self)) return;
        auto n = GetModuleFileNameW(self,path,32768);
        if (!n || n >= 32768) return;
        wchar_t* name = wcsrchr(path,L'\\');
        if (!name) return;
        auto load = [&](const wchar_t* file) -> HMODULE {
            if (wcscpy_s(name+1, 32768-(name+1-path),file)) return nullptr;
            return LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        };
        // Keep both modules resident while contexts, provider IDs or work can reference them.
        if (!load(L"amd_fidelityfx_upscaler_dx12.dll")) return;
        auto loader = load(L"amd_fidelityfx_loader_dx12.dll");
        if (!loader) return;
        configure = reinterpret_cast<PfnFfxConfigure>(GetProcAddress(loader,"ffxConfigure"));
        create = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(loader,"ffxCreateContext"));
        destroy = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(loader,"ffxDestroyContext"));
        dispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(loader,"ffxDispatch"));
        query = reinterpret_cast<PfnFfxQuery>(GetProcAddress(loader,"ffxQuery"));
    }
};
Sdk& sdk() { static Sdk s; return s; }
uint32_t trace(const char* label, uint64_t type, uint32_t result, std::atomic_uint& count) {
    static const bool enabled = GetEnvironmentVariableW(L"SCARLETT_FFX_TRACE",nullptr,0)>0;
    if (enabled) {
        auto n=++count;
        if (n<=12 || !(n & (n-1))) {
            char line[180];
            int len=snprintf(line,sizeof(line),"PC FidelityFX %s type=0x%llx rc=%u call=%u\n",label,
                static_cast<unsigned long long>(type),result,n);
            if (len>0) { DWORD written; WriteFile(GetStdHandle(STD_ERROR_HANDLE),line,len,&written,nullptr); }
        }
    }
    return result;
}
std::atomic_uint creates{}, queries{}, dispatches{};
uint32_t createTitle(ffxContext* ctx,ffxCreateContextDescHeader* h,const ffxAllocationCallbacks* alloc) {
    if (!ctx || !h) return 6;
    if (h->type != FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE) return 2;
    auto d=*reinterpret_cast<ffxCreateContextDescUpscale*>(h);
    ffxCreateBackendDX12Desc backend{};
    ffxCreateContextDescUpscaleVersion version{};
    ffxOverrideVersion overrideVersion{};
    auto tail=&d.header;
    tail->pNext=nullptr;
    ComPtr<ID3D12Device> device;
    for (auto next=h->pNext; next; next=next->pNext) {
        if (next->type==titleBackend && !device) {
            device.Attach(static_cast<ID3D12Device*>(acquire.load()(reinterpret_cast<ffxCreateBackendDX12Desc*>(next)->device)));
            if (!device) return 6;
            backend.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
            backend.device=device.Get();
            tail->pNext=&backend.header;
        } else if (next->type==FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION && !version.header.type) {
            version=*reinterpret_cast<ffxCreateContextDescUpscaleVersion*>(next);
            tail->pNext=&version.header;
        } else if (next->type==FFX_API_DESC_TYPE_OVERRIDE_VERSION && !overrideVersion.header.type) {
            overrideVersion=*reinterpret_cast<ffxOverrideVersion*>(next);
            tail->pNext=&overrideVersion.header;
        } else return 2;
        tail=tail->pNext;
        tail->pNext=nullptr;
    }
    return device ? sdk().create(ctx,&d.header,alloc) : 6;
}
struct Submission {
    ffxContext* ctx;
    ffxDispatchDescHeader* desc;
    void** list;
    std::array<FfxApiResource*,7> slots;
    size_t count;
};
uint32_t WINAPI emit(void* user,void* list, void* const* native) {
    auto& s=*static_cast<Submission*>(user);
    *s.list=list;
    for (size_t i=0;i<s.count;++i)
        *s.slots[i]=ffxApiGetResourceDX12(static_cast<ID3D12Resource*>(native[i]),
            i+1==s.count ? FFX_API_RESOURCE_STATE_UNORDERED_ACCESS : FFX_API_RESOURCE_STATE_COMPUTE_READ);
    return sdk().dispatch(s.ctx,s.desc);
}
uint32_t submit(Submission& s) {
    std::array<void*,7> raw{};
    for (size_t i=0;i<s.count;++i) raw[i]=s.slots[i]->resource;
    if (!raw[0] || !raw[1] || !raw[2] || !raw[s.count-1]) return 6;
    return record.load()(*s.list,s.count,raw.data(),emit,&s);
}
uint32_t dispatchTitle(ffxContext* c,const ffxDispatchDescHeader* h) {
    if (!c || !*c || !h) return 6;
    if (h->pNext) return 2;
    if (h->type==FFX_API_DISPATCH_DESC_TYPE_UPSCALE) {
        auto d=*reinterpret_cast<const ffxDispatchDescUpscale*>(h);
        Submission s{c,&d.header,&d.commandList,{&d.color,&d.depth,&d.motionVectors,&d.exposure,
            &d.reactive,&d.transparencyAndComposition,&d.output},7};
        return submit(s);
    }
    if (h->type==FFX_API_DISPATCH_DESC_TYPE_UPSCALE_GENERATEREACTIVEMASK) {
        auto d=*reinterpret_cast<const ffxDispatchDescUpscaleGenerateReactiveMask*>(h);
        Submission s{c,&d.header,&d.commandList,{&d.colorOpaqueOnly,&d.colorPreUpscale,&d.outReactive},3};
        return submit(s);
    }
    return 2;
}
}
extern "C" ffxReturnCode_t ffxConfigure(ffxContext* c,const ffxConfigureDescHeader* h) {
    if (!h) return 6;
    if (!c && h->type==installType) {
        auto& i=*reinterpret_cast<const Install*>(h);
        if (h->pNext || !i.device || !i.record) return 6;
        std::lock_guard lock(installMutex);
        if (acquire.load() && (acquire.load()!=i.device || record.load()!=i.record)) return 6;
        record.store(i.record);
        acquire.store(i.device);
        auto& s=sdk();
        return s.create && s.destroy && s.configure && s.query && s.dispatch ? 0 : 4;
    }
    if (acquire.load() && (h->pNext || (h->type!=FFX_API_CONFIGURE_DESC_TYPE_UPSCALE_KEYVALUE && h->type!=FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG))) return 2;
    return sdk().configure ? sdk().configure(c,h) : 4;
}
extern "C" ffxReturnCode_t ffxCreateContext(ffxContext* c,ffxCreateContextDescHeader* h,const ffxAllocationCallbacks* a) {
    uint32_t rc=sdk().create ? (acquire.load() ? createTitle(c,h,a) : sdk().create(c,h,a)) : 4;
    return trace("create",h?h->type:0,rc,creates);
}
extern "C" ffxReturnCode_t ffxDestroyContext(ffxContext* c,const ffxAllocationCallbacks* a) {
    return sdk().destroy ? sdk().destroy(c,a) : 4;
}
extern "C" ffxReturnCode_t ffxQuery(ffxContext* c,ffxQueryDescHeader* h) {
    if (!h || !sdk().query) return h ? 4 : 6;
    uint32_t rc=2;
    if (!acquire.load()) rc=sdk().query(c,h);
    else if (!h->pNext && h->type==FFX_API_QUERY_DESC_TYPE_GET_VERSIONS) {
        auto d=*reinterpret_cast<ffxQueryDescGetVersions*>(h);
        ComPtr<ID3D12Device> dev;
        dev.Attach(static_cast<ID3D12Device*>(acquire.load()(d.device)));
        d.device=dev.Get();
        rc=dev ? sdk().query(c,&d.header) : 6;
    } else if (!h->pNext && ((h->type>=0x10002 && h->type<=0x10005) || h->type==0x10008))
        rc=sdk().query(c && !*c ? nullptr : c,h);
    return trace("query",h->type,rc,queries);
}
extern "C" ffxReturnCode_t ffxDispatch(ffxContext* c,const ffxDispatchDescHeader* h) {
    uint32_t rc=sdk().dispatch ? (acquire.load()?dispatchTitle(c,h):sdk().dispatch(c,h)) : 4;
    return trace("dispatch",h?h->type:0,rc,dispatches);
}
