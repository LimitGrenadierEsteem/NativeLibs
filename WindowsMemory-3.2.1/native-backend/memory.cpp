#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include "D3D12MemAlloc.h"
#include <mutex>
#include <new>
using Microsoft::WRL::ComPtr;
struct Backend { std::mutex lock; ComPtr<ID3D12Device> device; ComPtr<D3D12MA::Allocator> allocator; };
// Same lifetime as the process-wide host D3D12 device. Avoid DLL detach
// destruction while the host's static GPU pools still own allocations.
static Backend* backend(){ static Backend* b=new(std::nothrow) Backend; return b; }
extern "C" __declspec(dllexport) HRESULT WINAPI NativeCreateUpload(
    ID3D12Device* device, UINT64 bytes, ID3D12Resource** resource,
    void** data, void** owner) noexcept {
    if(!device||!bytes||!resource||!data||!owner)return E_INVALIDARG;
    *resource=nullptr;*data=nullptr;*owner=nullptr;
    try {
        auto b=backend();if(!b)return E_OUTOFMEMORY;
        std::lock_guard<std::mutex> lock(b->lock);
        if(!b->allocator){
            ComPtr<IDXGIFactory4> f;ComPtr<IDXGIAdapter> a;
            HRESULT hr=CreateDXGIFactory1(IID_PPV_ARGS(&f));if(FAILED(hr))return hr;
            hr=f->EnumAdapterByLuid(device->GetAdapterLuid(),IID_PPV_ARGS(&a));if(FAILED(hr))return hr;
            D3D12MA::ALLOCATOR_DESC ad{};ad.pDevice=device;ad.pAdapter=a.Get();ad.PreferredBlockSize=64ull<<20;
            hr=D3D12MA::CreateAllocator(&ad,&b->allocator);if(FAILED(hr))return hr;
            b->device=device;
        }
        if(b->device.Get()!=device)return E_INVALIDARG;
        D3D12MA::ALLOCATION_DESC alloc{};alloc.HeapType=D3D12_HEAP_TYPE_UPLOAD;
        // Dedicated committed allocation initially: the existing runtime
        // suballocates 512-byte-aligned staging slices within this block.
        // No placed-heap aliasing assumptions are introduced.
        alloc.Flags=D3D12MA::ALLOCATION_FLAG_COMMITTED;
        D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=bytes;desc.Height=1;desc.DepthOrArraySize=1;desc.MipLevels=1;
        desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<D3D12MA::Allocation> allocation;ComPtr<ID3D12Resource> buffer;
        HRESULT hr=b->allocator->CreateResource(&alloc,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,&allocation,IID_PPV_ARGS(&buffer));
        if(FAILED(hr))return hr;
        D3D12_RANGE none{0,0};void* mapped=nullptr;
        hr=buffer->Map(0,&none,&mapped);if(FAILED(hr)||!mapped)return FAILED(hr)?hr:E_FAIL;
        *data=mapped;*resource=buffer.Detach();*owner=allocation.Detach();return S_OK;
    } catch(...) {return E_FAIL;}
}
extern "C" __declspec(dllexport) void WINAPI NativeReleaseUpload(void* owner) noexcept {
    if(owner)static_cast<D3D12MA::Allocation*>(owner)->Release();
}
