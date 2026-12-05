#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <ffx_api.h>
#include <dx12/ffx_api_dx12.h>
#include <ffx_upscale.h>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <cstdint>
#include <initializer_list>
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion=620;
__declspec(dllexport) const char* D3D12SDKPath=".\\D3D12\\";
}
using Microsoft::WRL::ComPtr;
static void check(HRESULT hr,const char* name) {
 if(FAILED(hr)){printf("%s: %08lx\n",name,(unsigned long)hr);throw std::runtime_error(name);}
}
static D3D12_RESOURCE_DESC desc(UINT64 w,UINT h,DXGI_FORMAT fmt,D3D12_RESOURCE_FLAGS flags=D3D12_RESOURCE_FLAG_NONE) {
 D3D12_RESOURCE_DESC d{};d.Dimension=fmt==DXGI_FORMAT_UNKNOWN?D3D12_RESOURCE_DIMENSION_BUFFER:D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;d.DepthOrArraySize=1;d.MipLevels=1;d.Format=fmt;d.SampleDesc.Count=1;d.Layout=fmt==DXGI_FORMAT_UNKNOWN?D3D12_TEXTURE_LAYOUT_ROW_MAJOR:D3D12_TEXTURE_LAYOUT_UNKNOWN;d.Flags=flags;return d;
}
static ComPtr<ID3D12Resource> alloc(ID3D12Device* d,D3D12_RESOURCE_DESC td,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state) {
 D3D12_HEAP_PROPERTIES hp{};hp.Type=type;hp.CreationNodeMask=hp.VisibleNodeMask=1;
 ComPtr<ID3D12Resource> r;check(d->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&td,state,nullptr,IID_PPV_ARGS(&r)),"resource");return r;
}
static void trans(ID3D12GraphicsCommandList* l,ID3D12Resource* r,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after) {
 D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};l->ResourceBarrier(1,&b);
}
static ComPtr<ID3D12Resource> fill(ID3D12Device* d,ID3D12GraphicsCommandList* l,ID3D12Resource* tex,const void* pixel,UINT bytes) {
 auto td=tex->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT rows=0;UINT64 rb=0,total=0;d->GetCopyableFootprints(&td,0,1,0,&fp,&rows,&rb,&total);
 if(rb!=td.Width*bytes||rows!=td.Height)throw std::runtime_error("footprints");
 auto up=alloc(d,desc(total,1,DXGI_FORMAT_UNKNOWN),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
 void* mapped=nullptr;D3D12_RANGE none{};check(up->Map(0,&none,&mapped),"map upload");
 auto* p=static_cast<unsigned char*>(mapped);memset(p,0,(size_t)total);
 for(UINT y=0;y<rows;++y)for(UINT x=0;x<td.Width;++x)memcpy(p+fp.Offset+y*fp.Footprint.RowPitch+x*bytes,pixel,bytes);
 up->Unmap(0,nullptr);
 D3D12_TEXTURE_COPY_LOCATION src{};src.pResource=up.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint=fp;
 D3D12_TEXTURE_COPY_LOCATION dst{};dst.pResource=tex;dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
 l->CopyTextureRegion(&dst,0,0,0,&src,nullptr);trans(l,tex,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);return up;
}
int main() {
 try {
 ComPtr<IDXGIFactory6> f;check(CreateDXGIFactory2(0,IID_PPV_ARGS(&f)),"factory");
 ComPtr<ID3D12Device> d;DXGI_ADAPTER_DESC1 ad{};
 for(UINT i=0;;++i){ComPtr<IDXGIAdapter1>a;if(FAILED(f->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&a))))break;if(FAILED(a->GetDesc1(&ad))||(ad.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;if(SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&d))))break;}
 if(!d)return 1;printf("GPU: %ls\n",ad.Description);
 HMODULE lib=LoadLibraryExW(L"amd_fidelityfx_loader_dx12.dll",nullptr,LOAD_LIBRARY_SEARCH_APPLICATION_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);if(!lib)return 2;
 auto create=reinterpret_cast<decltype(&ffxCreateContext)>(GetProcAddress(lib,"ffxCreateContext"));
 auto dispatch=reinterpret_cast<decltype(&ffxDispatch)>(GetProcAddress(lib,"ffxDispatch"));
 auto destroy=reinterpret_cast<decltype(&ffxDestroyContext)>(GetProcAddress(lib,"ffxDestroyContext"));
 if(!create||!dispatch||!destroy)return 3;
 constexpr UINT rw=640,rh=360,ow=1280,oh=720;
 ffxCreateBackendDX12Desc backend{};backend.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;backend.device=d.Get();
 ffxCreateContextDescUpscale cfg{};cfg.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;cfg.header.pNext=&backend.header;cfg.maxRenderSize={rw,rh};cfg.maxUpscaleSize={ow,oh};cfg.flags=FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
 ffxContext ctx=nullptr;auto rc=create(&ctx,&cfg.header,nullptr);printf("create=%u\n",rc);if(rc||!ctx)return 4;
 D3D12_COMMAND_QUEUE_DESC qd{};qd.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
 ComPtr<ID3D12CommandQueue> q;ComPtr<ID3D12CommandAllocator> a;ComPtr<ID3D12GraphicsCommandList> l;
 check(d->CreateCommandQueue(&qd,IID_PPV_ARGS(&q)),"queue");check(d->CreateCommandAllocator(qd.Type,IID_PPV_ARGS(&a)),"allocator");check(d->CreateCommandList(0,qd.Type,a.Get(),nullptr,IID_PPV_ARGS(&l)),"list");
 auto color=alloc(d.Get(),desc(rw,rh,DXGI_FORMAT_R16G16B16A16_FLOAT),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
 auto depth=alloc(d.Get(),desc(rw,rh,DXGI_FORMAT_R32_FLOAT),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
 auto motion=alloc(d.Get(),desc(rw,rh,DXGI_FORMAT_R16G16_FLOAT),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
 auto out=alloc(d.Get(),desc(ow,oh,DXGI_FORMAT_R16G16B16A16_FLOAT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
 const uint16_t rgb[4]={0x3400,0x3800,0x3a00,0x3c00};const float z=.5f;const uint16_t mv[2]={0,0};
 auto cu=fill(d.Get(),l.Get(),color.Get(),rgb,sizeof rgb);auto du=fill(d.Get(),l.Get(),depth.Get(),&z,sizeof z);auto mu=fill(d.Get(),l.Get(),motion.Get(),mv,sizeof mv);
 D3D12_QUERY_HEAP_DESC qh{};qh.Type=D3D12_QUERY_HEAP_TYPE_TIMESTAMP;qh.Count=2;ComPtr<ID3D12QueryHeap> timestamps;check(d->CreateQueryHeap(&qh,IID_PPV_ARGS(&timestamps)),"timestamp heap");
 auto timing=alloc(d.Get(),desc(16,1,DXGI_FORMAT_UNKNOWN),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
 ffxDispatchDescUpscale p{};p.header.type=FFX_API_DISPATCH_DESC_TYPE_UPSCALE;p.commandList=l.Get();
 p.color=ffxApiGetResourceDX12(color.Get());p.depth=ffxApiGetResourceDX12(depth.Get());p.motionVectors=ffxApiGetResourceDX12(motion.Get());p.output=ffxApiGetResourceDX12(out.Get(),FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
 p.renderSize={rw,rh};p.upscaleSize={ow,oh};p.motionVectorScale={1.f,1.f};p.frameTimeDelta=16.667f;p.preExposure=1.f;p.reset=true;p.cameraNear=.1f;p.cameraFar=1000.f;p.cameraFovAngleVertical=1.f;p.viewSpaceToMetersFactor=1.f;
 l->EndQuery(timestamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);rc=dispatch(&ctx,&p.header);printf("dispatch=%u\n",rc);if(rc)return 5;
 l->EndQuery(timestamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);l->ResolveQueryData(timestamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,timing.Get(),0);
 trans(l.Get(),out.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
 auto td=out->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT rows=0;UINT64 rb=0,total=0;d->GetCopyableFootprints(&td,0,1,0,&fp,&rows,&rb,&total);
 auto readback=alloc(d.Get(),desc(total,1,DXGI_FORMAT_UNKNOWN),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
 D3D12_TEXTURE_COPY_LOCATION src{};src.pResource=out.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
 D3D12_TEXTURE_COPY_LOCATION dst{};dst.pResource=readback.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=fp;l->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
 check(l->Close(),"close");ID3D12CommandList* lists[]={l.Get()};q->ExecuteCommandLists(1,lists);
 ComPtr<ID3D12Fence> fence;check(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");check(q->Signal(fence.Get(),1),"signal");HANDLE e=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!e)return 6;check(fence->SetEventOnCompletion(1,e),"event");auto wait=WaitForSingleObject(e,30000);CloseHandle(e);if(wait!=WAIT_OBJECT_0){puts("GPU wait failed");return 7;}check(d->GetDeviceRemovedReason(),"device status");
 void* mapped=nullptr;D3D12_RANGE range{0,(SIZE_T)total},none{};check(readback->Map(0,&range,&mapped),"readback");
 int good=0;for(UINT y:{oh/4,oh/2,oh*3/4})for(UINT x:{ow/4,ow/2,ow*3/4}){
 const auto* px=reinterpret_cast<const uint16_t*>(static_cast<unsigned char*>(mapped)+fp.Offset+y*fp.Footprint.RowPitch+x*8);
 if(px[0]>0x1000&&px[0]<px[1]&&px[1]<px[2]&&px[2]<0x7c00)++good;
 if(x==ow/2&&y==oh/2)printf("center RGB half bits: %04x %04x %04x\n",px[0],px[1],px[2]);
 }readback->Unmap(0,&none);
 UINT64 freq=0;check(q->GetTimestampFrequency(&freq),"frequency");D3D12_RANGE tr{0,16};check(timing->Map(0,&tr,&mapped),"timing");UINT64 ts[2]{};memcpy(ts,mapped,16);timing->Unmap(0,&none);if(freq&&ts[1]>=ts[0])printf("Synthetic first dispatch GPU duration: %.3f ms\n",(double)(ts[1]-ts[0])*1000.0/(double)freq);
 rc=destroy(&ctx,nullptr);printf("destroy=%u\n",rc);if(rc||good!=9){printf("valid output samples %d/9\n",good);return 8;}
 puts("PASS native FidelityFX 640x360 -> 1280x720 compute dispatch, fence and nine output samples");return 0;
 }catch(const std::exception& ex){printf("probe error: %s\n",ex.what());return 9;}
}

