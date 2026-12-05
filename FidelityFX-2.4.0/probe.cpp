#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <ffx_api.h>
#include <dx12/ffx_api_dx12.h>
#include <ffx_upscale.h>
#include <cstdio>
#include <vector>
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion = 620;
__declspec(dllexport) const char* D3D12SDKPath = ".\\D3D12\\";
}
using Microsoft::WRL::ComPtr;
int main(){
 ComPtr<IDXGIFactory6> factory;
 if(FAILED(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory))))return 1;
 ComPtr<IDXGIAdapter1> a;ComPtr<ID3D12Device> d;DXGI_ADAPTER_DESC1 ad{};
 for(UINT i=0;;i++){
   a.Reset();
   if(FAILED(factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&a))))break;
   if(FAILED(a->GetDesc1(&ad))||(ad.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;
   if(SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&d))))break;
 }
 if(!d)return 2;
 printf("GPU: %ls\n",ad.Description);
 D3D12_RESOURCE_DESC tex{};tex.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;tex.Width=257;tex.Height=129;tex.DepthOrArraySize=1;tex.MipLevels=3;tex.Format=DXGI_FORMAT_R8G8B8A8_UNORM;tex.SampleDesc.Count=1;tex.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
 D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp[3]{};UINT rows[3]{};UINT64 rowBytes[3]{},total=0;
 d->GetCopyableFootprints(&tex,0,3,0,fp,rows,rowBytes,&total);
 if(total==UINT64_MAX||rows[0]!=129||rowBytes[0]!=1028||fp[0].Footprint.RowPitch%256||fp[1].Offset%512||fp[2].Offset%512)return 3;
 printf("PASS native D3D12 texture footprints: row pitch %u, total %llu bytes\n",fp[0].Footprint.RowPitch,(unsigned long long)total);
 ComPtr<ID3D12Device5> d5;if(FAILED(d.As(&d5)))return 4;
 D3D12_RAYTRACING_GEOMETRY_DESC geom{};geom.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;geom.Triangles.VertexCount=3;geom.Triangles.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;geom.Triangles.VertexBuffer.StrideInBytes=12;
 D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;inputs.DescsLayout=D3D12_ELEMENTS_LAYOUT_ARRAY;inputs.NumDescs=1;inputs.pGeometryDescs=&geom;
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};d5->GetRaytracingAccelerationStructurePrebuildInfo(&inputs,&info);
 if(!info.ResultDataMaxSizeInBytes||!info.ScratchDataSizeInBytes)return 5;
 printf("PASS native DXR BLAS prebuild sizing: result %llu, scratch %llu\n",(unsigned long long)info.ResultDataMaxSizeInBytes,(unsigned long long)info.ScratchDataSizeInBytes);
 HMODULE lib=LoadLibraryExW(L"amd_fidelityfx_loader_dx12.dll",nullptr,LOAD_LIBRARY_SEARCH_APPLICATION_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
 if(!lib){printf("FFX loader error %lu\n",GetLastError());return 6;}
 auto query=reinterpret_cast<decltype(&ffxQuery)>(GetProcAddress(lib,"ffxQuery"));
 auto create=reinterpret_cast<decltype(&ffxCreateContext)>(GetProcAddress(lib,"ffxCreateContext"));
 auto destroy=reinterpret_cast<decltype(&ffxDestroyContext)>(GetProcAddress(lib,"ffxDestroyContext"));
 if(!query||!create||!destroy)return 7;
 uint64_t n=0;ffxQueryDescGetVersions versions{};versions.header.type=FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;versions.createDescType=FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;versions.device=d.Get();versions.outputCount=&n;
 auto rc=query(nullptr,&versions.header);printf("FFX query: %u, providers %llu\n",rc,(unsigned long long)n);
 if(rc||!n||n>128)return 8;
 std::vector<uint64_t> ids(n);std::vector<const char*> names(n);
 versions.versionIds=ids.data();versions.versionNames=names.data();
 if(query(nullptr,&versions.header))return 9;
 for(size_t i=0;i<n;i++)printf("Provider %s, id %llx\n",names[i]?names[i]:"?",(unsigned long long)ids[i]);
 ffxCreateBackendDX12Desc backend{};backend.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;backend.device=d.Get();
 ffxCreateContextDescUpscale cfg{};cfg.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;cfg.header.pNext=&backend.header;cfg.maxRenderSize={640,360};cfg.maxUpscaleSize={1280,720};cfg.flags=FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
 ffxContext ctx=nullptr;rc=create(&ctx,&cfg.header,nullptr);printf("FFX context create: %u\n",rc);if(rc||!ctx)return 10;
 rc=destroy(&ctx,nullptr);printf("FFX context destroy: %u\n",rc);if(rc)return 11;
 puts("PASS native FidelityFX provider and context lifecycle");
 return 0;
}
