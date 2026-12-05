#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include "D3D12MemAlloc.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <filesystem>
#include <stdexcept>
#include <cstdint>
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion = 620;
__declspec(dllexport) const char* D3D12SDKPath = ".\\D3D12\\";
}
using Microsoft::WRL::ComPtr;
static void require(bool ok,const char* msg) {
    if(!ok) { printf("FAIL %s (Win32 %lu)\n",msg,GetLastError()); throw std::runtime_error(msg); }
}
static void check(HRESULT hr,const char* msg) {
    if(FAILED(hr)) { printf("FAIL %s (HRESULT %08lx)\n",msg,hr); throw std::runtime_error(msg); }
}
static void cpu_test() {
    constexpr SIZE_T n=65536;
    auto p=(unsigned char*)VirtualAlloc2(GetCurrentProcess(),nullptr,n,MEM_RESERVE|MEM_COMMIT|MEM_WRITE_WATCH,PAGE_READWRITE,nullptr,0);
    require(p!=nullptr,"VirtualAlloc2");
    MEMORY_BASIC_INFORMATION mi{};
    require(VirtualQuery(p,&mi,sizeof(mi))==sizeof(mi)&&mi.State==MEM_COMMIT,"VirtualQuery");
    p[0]=31; p[8192]=77;
    void* pages[64]{}; ULONG_PTR count=64; DWORD gran=0;
    require(GetWriteWatch(WRITE_WATCH_FLAG_RESET,p,n,pages,&count,&gran)==0 && count==2,"GetWriteWatch touched pages");
    count=64;
    require(GetWriteWatch(0,p,n,pages,&count,&gran)==0 && count==0,"write-watch reset");
    require(VirtualFree(p,0,MEM_RELEASE)!=0,"VirtualFree");
    printf("PASS reserve/commit/query/write-watch/release (granularity %lu)\n",gran);

    HANDLE h=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,(DWORD)n,nullptr);
    require(h!=nullptr,"CreateFileMappingW");
    void* a=VirtualAlloc2(GetCurrentProcess(),nullptr,n,MEM_RESERVE|MEM_RESERVE_PLACEHOLDER,PAGE_NOACCESS,nullptr,0);
    void* b=VirtualAlloc2(GetCurrentProcess(),nullptr,n,MEM_RESERVE|MEM_RESERVE_PLACEHOLDER,PAGE_NOACCESS,nullptr,0);
    require(a&&b&&a!=b,"separate placeholders");
    auto va=(unsigned char*)MapViewOfFile3(h,GetCurrentProcess(),a,0,n,MEM_REPLACE_PLACEHOLDER,PAGE_READWRITE,nullptr,0);
    auto vb=(unsigned char*)MapViewOfFile3(h,GetCurrentProcess(),b,0,n,MEM_REPLACE_PLACEHOLDER,PAGE_READWRITE,nullptr,0);
    require(va==a&&vb==b,"map same backing section twice");
    va[123]=0x75; require(vb[123]==0x75,"alias coherence A to B");
    vb[321]=0x83; require(va[321]==0x83,"alias coherence B to A");
    require(UnmapViewOfFile2(GetCurrentProcess(),a,MEM_PRESERVE_PLACEHOLDER)!=0,"unmap A preserve");
    va=(unsigned char*)MapViewOfFile3(h,GetCurrentProcess(),a,0,n,MEM_REPLACE_PLACEHOLDER,PAGE_READWRITE,nullptr,0);
    require(va==a&&va[321]==0x83,"remap A at same address");
    require(UnmapViewOfFile2(GetCurrentProcess(),a,MEM_PRESERVE_PLACEHOLDER)!=0,"unmap A");
    require(UnmapViewOfFile2(GetCurrentProcess(),b,MEM_PRESERVE_PLACEHOLDER)!=0,"unmap B");
    require(VirtualFree(a,0,MEM_RELEASE)&&VirtualFree(b,0,MEM_RELEASE),"release placeholders");
    CloseHandle(h);
    printf("PASS shared 64 KiB page aliasing, unmap and remap\n");
}
static void gpu_test() {
    ComPtr<IDXGIFactory6> f;
    check(CreateDXGIFactory2(0,IID_PPV_ARGS(&f)),"DXGI");
    ComPtr<IDXGIAdapter1> a;
    ComPtr<ID3D12Device> d;
    DXGI_ADAPTER_DESC1 desc{};
    for(UINT i=0;;++i) {
        a.Reset();
        HRESULT hr=f->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&a));
        if(hr==DXGI_ERROR_NOT_FOUND) break;
        check(hr,"enumerate GPU");
        if(FAILED(a->GetDesc1(&desc))||(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
        if(SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&d)))) break;
    }
    require(d.Get()!=nullptr,"hardware device");
    wchar_t mod[MAX_PATH]{},exe[MAX_PATH]{};
    auto core=GetModuleHandleW(L"D3D12Core.dll");
    require(core&&GetModuleFileNameW(core,mod,MAX_PATH)&&GetModuleFileNameW(nullptr,exe,MAX_PATH),"core module");
    std::error_code ec;
    require(std::filesystem::equivalent(std::filesystem::path(mod),std::filesystem::path(exe).parent_path()/L"D3D12"/L"D3D12Core.dll",ec)&&!ec,"app-local Agility");
    printf("GPU: %ls (%llu MiB)\n",desc.Description,(unsigned long long)(desc.DedicatedVideoMemory>>20));
    D3D12MA::ALLOCATOR_DESC ad{};
    ad.pDevice=d.Get(); ad.pAdapter=a.Get(); ad.PreferredBlockSize=16ull<<20;
    ComPtr<D3D12MA::Allocator> ma;
    check(D3D12MA::CreateAllocator(&ad,&ma),"CreateAllocator");
    D3D12MA::Budget local{},nonlocal{};
    ma->GetBudget(&local,&nonlocal);
    printf("Local budget: %llu MiB; GPU upload heaps: %s\n",(unsigned long long)(local.BudgetBytes>>20),ma->IsGPUUploadHeapSupported()?"yes":"no");
    constexpr UINT64 n=1ull<<20;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width=n;rd.Height=1;rd.DepthOrArraySize=1;rd.MipLevels=1;rd.SampleDesc.Count=1;rd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12MA::POOL_DESC pd{};
    pd.HeapProperties.Type=D3D12_HEAP_TYPE_DEFAULT;
    pd.HeapFlags=D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    pd.BlockSize=16ull<<20;pd.MinBlockCount=1;pd.MaxBlockCount=1;
    ComPtr<D3D12MA::Pool> pool;
    check(ma->CreatePool(&pd,&pool),"CreatePool");
    auto create=[&](D3D12_HEAP_TYPE ht,D3D12_RESOURCE_STATES st,ComPtr<D3D12MA::Allocation>& al,ComPtr<ID3D12Resource>& res,bool pooled) {
        D3D12MA::ALLOCATION_DESC alloc{};alloc.HeapType=ht;
        if(pooled) alloc.CustomPool=pool.Get();
        check(ma->CreateResource(&alloc,&rd,st,nullptr,&al,IID_PPV_ARGS(&res)),"CreateResource");
    };
    ComPtr<D3D12MA::Allocation> ga,gb,ua,ra;
    ComPtr<ID3D12Resource> gpu,gpu2,upload,readback;
    create(D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST,ga,gpu,true);
    create(D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST,gb,gpu2,true);
    require(ga->GetHeap()&&ga->GetHeap()==gb->GetHeap(),"same VRAM heap");
    require(ga->GetOffset()+ga->GetSize()<=gb->GetOffset()||gb->GetOffset()+gb->GetSize()<=ga->GetOffset(),"nonoverlapping pool allocations");
    printf("PASS VRAM heap suballocation (two 1 MiB buffers in a 16 MiB pool)\n");
    create(D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ,ua,upload,false);
    create(D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST,ra,readback,false);
    void* ptr=nullptr;D3D12_RANGE none{0,0};
    check(upload->Map(0,&none,&ptr),"upload map");
    for(UINT64 i=0;i<n;++i) ((unsigned char*)ptr)[i]=(unsigned char)(i*31+17);
    D3D12_RANGE written{0,(SIZE_T)n};upload->Unmap(0,&written);
    D3D12_COMMAND_QUEUE_DESC q{};q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;ComPtr<ID3D12CommandAllocator> ca;ComPtr<ID3D12GraphicsCommandList> cl;ComPtr<ID3D12Fence> fence;
    check(d->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"queue");
    check(d->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&ca)),"command allocator");
    check(d->CreateCommandList(0,q.Type,ca.Get(),nullptr,IID_PPV_ARGS(&cl)),"command list");
    cl->CopyBufferRegion(gpu.Get(),0,upload.Get(),0,n);
    D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition.pResource=gpu.Get();b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;b.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;b.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
    cl->ResourceBarrier(1,&b);cl->CopyBufferRegion(readback.Get(),0,gpu.Get(),0,n);
    check(cl->Close(),"close");ID3D12CommandList* lists[]={cl.Get()};queue->ExecuteCommandLists(1,lists);
    check(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");check(queue->Signal(fence.Get(),1),"signal");
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);require(event!=nullptr,"event");
    check(fence->SetEventOnCompletion(1,event),"fence event");DWORD wait=WaitForSingleObject(event,10000);CloseHandle(event);
    require(wait==WAIT_OBJECT_0&&fence->GetCompletedValue()>=1,"GPU completion");
    check(readback->Map(0,&written,&ptr),"readback map");
    bool equal=true;for(UINT64 i=0;i<n;++i) if(((unsigned char*)ptr)[i]!=(unsigned char)(i*31+17)){equal=false;break;}
    readback->Unmap(0,&none);require(equal,"GPU roundtrip byte comparison");
    printf("PASS 1 MiB CPU -> VRAM -> CPU round trip\n");
    ma->GetBudget(&local,&nonlocal);
    printf("Allocator local blocks: %u, allocation count: %u\n",local.Stats.BlockCount,local.Stats.AllocationCount);
}
int main() {
    try {cpu_test();gpu_test();puts("ALL NATIVE MEMORY PROBES PASSED");return 0;}
    catch(const std::exception&) {return 1;}
}
