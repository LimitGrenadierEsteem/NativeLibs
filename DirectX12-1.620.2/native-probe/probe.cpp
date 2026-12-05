#include <windows.h>
#include <directx/d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <filesystem>
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion = 620;
__declspec(dllexport) const char* D3D12SDKPath = ".\\D3D12\\";
}
using Microsoft::WRL::ComPtr;
int main() {
    ComPtr<IDXGIFactory6> f;
    if (FAILED(CreateDXGIFactory2(0,IID_PPV_ARGS(&f)))) return 1;
    ComPtr<IDXGIAdapter1> a;
    ComPtr<ID3D12Device> d;
    DXGI_ADAPTER_DESC1 desc{};
    for (UINT i=0;;++i) {
        a.Reset();
        HRESULT hr=f->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&a));
        if (hr==DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr)) return 2;
        if (FAILED(a->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
        if (SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&d)))) break;
    }
    if (!d) return 3;
    wprintf(L"GPU: %ls\nVRAM MiB: %llu\n",desc.Description,(unsigned long long)(desc.DedicatedVideoMemory>>20));
    wchar_t mod[MAX_PATH]{}, exe[MAX_PATH]{};
    HMODULE core=GetModuleHandleW(L"D3D12Core.dll");
    if (!core || !GetModuleFileNameW(core,mod,MAX_PATH) || !GetModuleFileNameW(nullptr,exe,MAX_PATH)) return 4;
    wprintf(L"Core: %ls\n",mod);
    std::error_code ec;
    if (!std::filesystem::equivalent(std::filesystem::path(mod),std::filesystem::path(exe).parent_path()/L"D3D12"/L"D3D12Core.dll",ec) || ec) return 5;
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 o5{};
    auto hr=d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&o5,sizeof(o5));
    wprintf(L"DXR tier: %u (HRESULT %08lx)\n",(unsigned)o5.RaytracingTier,hr);
    D3D12_FEATURE_DATA_D3D12_OPTIONS16 o16{};
    hr=d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16,&o16,sizeof(o16));
    wprintf(L"GPU upload heaps: %ls (HRESULT %08lx)\n",SUCCEEDED(hr)&&o16.GPUUploadHeapSupported?L"yes":L"no",hr);
    D3D12_COMMAND_QUEUE_DESC q{};
    q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    if (FAILED(d->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))) || FAILED(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))) || FAILED(queue->Signal(fence.Get(),1))) return 6;
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if (!event) return 7;
    hr=fence->SetEventOnCompletion(1,event);
    DWORD wait=SUCCEEDED(hr)?WaitForSingleObject(event,5000):WAIT_FAILED;
    CloseHandle(event);
    if (wait!=WAIT_OBJECT_0 || fence->GetCompletedValue()<1) return 8;
    wprintf(L"App-local runtime and native queue/fence: PASS\n");
    return 0;
}
