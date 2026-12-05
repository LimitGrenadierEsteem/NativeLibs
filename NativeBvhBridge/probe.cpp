#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <fstream>
#include <vector>
#include <iterator>
#include <cmath>
using Microsoft::WRL::ComPtr;
extern "C" __declspec(dllimport) HRESULT WINAPI NativeCreateUpload(ID3D12Device*,UINT64,ID3D12Resource**,void**,void**) noexcept;
extern "C" __declspec(dllimport) void WINAPI NativeReleaseUpload(void*) noexcept;
extern "C" __declspec(dllimport) HRESULT WINAPI NativeBvhPrebuild(ID3D12Device5*,const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS*,D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO*) noexcept;
extern "C" __declspec(dllimport) HRESULT WINAPI NativeBvhBuildBatch(ID3D12GraphicsCommandList4*,UINT,const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC*,const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC*) noexcept;
extern "C" __declspec(dllimport) HRESULT WINAPI NativeBvhCopy(ID3D12GraphicsCommandList4*,UINT64,UINT64,D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE) noexcept;
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion=620;
__declspec(dllexport) const char* D3D12SDKPath=".\\D3D12\\";
}
static void check(HRESULT h,const char* s){if(FAILED(h)){printf("FAIL %s %08lx\n",s,h);throw std::runtime_error(s);}}
static void require(bool b,const char* s){if(!b){printf("FAIL %s\n",s);throw std::runtime_error(s);}}
static D3D12_RESOURCE_DESC buf(UINT64 n,D3D12_RESOURCE_FLAGS f=D3D12_RESOURCE_FLAG_NONE){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=n;d.Height=1;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;d.Flags=f;return d;}
static ComPtr<ID3D12Resource> alloc(ID3D12Device* d,const D3D12_RESOURCE_DESC& desc,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES st){D3D12_HEAP_PROPERTIES h{};h.Type=type;h.CreationNodeMask=1;h.VisibleNodeMask=1;ComPtr<ID3D12Resource> r;check(d->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&desc,st,nullptr,IID_PPV_ARGS(&r)),"resource");return r;}
struct Upload{
 void* owner=nullptr;void* data=nullptr;ComPtr<ID3D12Resource> resource;
 Upload(ID3D12Device* d,UINT64 n){check(NativeCreateUpload(d,n,&resource,&data,&owner),"native upload");}
 ~Upload(){resource.Reset();NativeReleaseUpload(owner);}
 Upload(const Upload&)=delete;Upload& operator=(const Upload&)=delete;
};
static void transition(ID3D12GraphicsCommandList* l,ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){D3D12_RESOURCE_BARRIER v{};v.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;v.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};l->ResourceBarrier(1,&v);}
static void uav(ID3D12GraphicsCommandList* l,ID3D12Resource* r){D3D12_RESOURCE_BARRIER v{};v.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;v.UAV.pResource=r;l->ResourceBarrier(1,&v);}
int main(){try{
 ComPtr<IDXGIFactory6> f;check(CreateDXGIFactory2(0,IID_PPV_ARGS(&f)),"factory");
 ComPtr<IDXGIAdapter1> a;ComPtr<ID3D12Device5> d;DXGI_ADAPTER_DESC1 ad{};
 for(UINT i=0;;i++){a.Reset();if(FAILED(f->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&a))))break;if(FAILED(a->GetDesc1(&ad))||(ad.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;if(SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&d))))break;}
 require(d.Get()!=nullptr,"hardware DXR device");
 D3D12_FEATURE_DATA_D3D12_OPTIONS5 o{};check(d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&o,sizeof(o)),"DXR support");require(o.RaytracingTier>=D3D12_RAYTRACING_TIER_1_1,"DXR inline ray query support");
 printf("GPU %ls; DXR tier %u\n",ad.Description,(unsigned)o.RaytracingTier);
 D3D12_COMMAND_QUEUE_DESC qd{};qd.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
 ComPtr<ID3D12CommandQueue> q;ComPtr<ID3D12CommandAllocator> ca;ComPtr<ID3D12GraphicsCommandList4> l;ComPtr<ID3D12Fence> fence;
 check(d->CreateCommandQueue(&qd,IID_PPV_ARGS(&q)),"queue");check(d->CreateCommandAllocator(qd.Type,IID_PPV_ARGS(&ca)),"command allocator");check(d->CreateCommandList(0,qd.Type,ca.Get(),nullptr,IID_PPV_ARGS(&l)),"list");check(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");
 D3D12_RESOURCE_DESC td{};td.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;td.Width=257;td.Height=129;td.DepthOrArraySize=1;td.MipLevels=3;td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;td.SampleDesc.Count=1;td.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
 D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp[3]{};UINT rows[3]{};UINT64 rowBytes[3]{},total=0;d->GetCopyableFootprints(&td,0,3,0,fp,rows,rowBytes,&total);
 require(total>0&&total!=UINT64_MAX,"texture footprint");
 Upload texup(d.Get(),total);
 auto pattern=[](unsigned mip,unsigned y,UINT64 x){return (unsigned char)(mip*37+y*13+x*3);};
 for(unsigned m=0;m<3;m++)for(unsigned y=0;y<rows[m];y++)for(UINT64 x=0;x<rowBytes[m];x++)((unsigned char*)texup.data)[fp[m].Offset+UINT64(y)*fp[m].Footprint.RowPitch+x]=pattern(m,y,x);
 auto tex=alloc(d.Get(),td,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
 auto texread=alloc(d.Get(),buf(total),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
 for(unsigned m=0;m<3;m++){D3D12_TEXTURE_COPY_LOCATION s{},t{};s.pResource=texup.resource.Get();s.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;s.PlacedFootprint=fp[m];t.pResource=tex.Get();t.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;t.SubresourceIndex=m;l->CopyTextureRegion(&t,0,0,0,&s,nullptr);}
 transition(l.Get(),tex.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
 for(unsigned m=0;m<3;m++){D3D12_TEXTURE_COPY_LOCATION s{},t{};s.pResource=tex.Get();s.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;s.SubresourceIndex=m;t.pResource=texread.Get();t.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;t.PlacedFootprint=fp[m];l->CopyTextureRegion(&t,0,0,0,&s,nullptr);}
 Upload vertices(d.Get(),256);const float v[]={0,0,0,1,0,0,0,1,0};memcpy(vertices.data,v,sizeof(v));
 D3D12_RAYTRACING_GEOMETRY_DESC g{};g.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;g.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;g.Triangles.VertexCount=3;g.Triangles.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;g.Triangles.VertexBuffer.StartAddress=vertices.resource->GetGPUVirtualAddress();g.Triangles.VertexBuffer.StrideInBytes=12;
 D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bd{};bd.Inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;bd.Inputs.DescsLayout=D3D12_ELEMENTS_LAYOUT_ARRAY;bd.Inputs.NumDescs=1;bd.Inputs.pGeometryDescs=&g;
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bi{};check(NativeBvhPrebuild(d.Get(),&bd.Inputs,&bi),"native BLAS prebuild");require(bi.ResultDataMaxSizeInBytes&&bi.ScratchDataSizeInBytes,"BLAS size");
 auto blas=alloc(d.Get(),buf(bi.ResultDataMaxSizeInBytes,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
 auto scratch=alloc(d.Get(),buf(bi.ScratchDataSizeInBytes,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
 auto post=alloc(d.Get(),buf(256,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
 auto postread=alloc(d.Get(),buf(256),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
 bd.DestAccelerationStructureData=blas->GetGPUVirtualAddress();bd.ScratchAccelerationStructureData=scratch->GetGPUVirtualAddress();
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC pd{};pd.DestBuffer=post->GetGPUVirtualAddress();pd.InfoType=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_CURRENT_SIZE;
 // BLAS and TLAS are recorded together below.
 Upload instance(d.Get(),256);D3D12_RAYTRACING_INSTANCE_DESC inst{};inst.Transform[0][0]=inst.Transform[1][1]=inst.Transform[2][2]=1;inst.InstanceMask=255;inst.AccelerationStructure=blas->GetGPUVirtualAddress();memcpy(instance.data,&inst,sizeof(inst));
 D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC top{};top.Inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;top.Inputs.DescsLayout=D3D12_ELEMENTS_LAYOUT_ARRAY;top.Inputs.NumDescs=1;top.Inputs.InstanceDescs=instance.resource->GetGPUVirtualAddress();
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO ti{};check(NativeBvhPrebuild(d.Get(),&top.Inputs,&ti),"native TLAS prebuild");require(ti.ResultDataMaxSizeInBytes&&ti.ScratchDataSizeInBytes,"TLAS size");
 auto tlas=alloc(d.Get(),buf(ti.ResultDataMaxSizeInBytes,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
 auto ts=alloc(d.Get(),buf(ti.ScratchDataSizeInBytes,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
 top.DestAccelerationStructureData=tlas->GetGPUVirtualAddress();top.ScratchAccelerationStructureData=ts->GetGPUVirtualAddress();
 D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC batch[]={bd,top};
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC posts[]={pd,pd};posts[1].DestBuffer+=8;
 auto bad=top;bad.ScratchAccelerationStructureData+=1;
 D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC invalid[]={bd,bad};
 require(NativeBvhBuildBatch(l.Get(),2,invalid,posts)==E_INVALIDARG,"reject invalid batch before recording");
 check(NativeBvhBuildBatch(l.Get(),2,batch,posts),"native BLAS/TLAS batch");
 auto cloned=alloc(d.Get(),buf(ti.ResultDataMaxSizeInBytes,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
 check(NativeBvhCopy(l.Get(),cloned->GetGPUVirtualAddress(),tlas->GetGPUVirtualAddress(),D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_CLONE),"native TLAS clone");
 std::ifstream shaderFile("rayquery.dxil",std::ios::binary);
 std::vector<char> shader((std::istreambuf_iterator<char>(shaderFile)),std::istreambuf_iterator<char>());
 require(!shader.empty(),"inline ray query DXIL");
 D3D12_ROOT_PARAMETER params[2]{};
 params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;params[0].Descriptor.ShaderRegister=0;params[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
 params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;params[1].Descriptor.ShaderRegister=0;params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
 D3D12_ROOT_SIGNATURE_DESC rootDesc{};rootDesc.NumParameters=2;rootDesc.pParameters=params;
 ComPtr<ID3DBlob> blob,error;check(D3D12SerializeRootSignature(&rootDesc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error),"ray root serialization");
 ComPtr<ID3D12RootSignature> root;check(d->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)),"ray root");
 D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};ps.pRootSignature=root.Get();ps.CS={shader.data(),shader.size()};
 ComPtr<ID3D12PipelineState> pipeline;check(d->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pipeline)),"ray query pipeline");
 auto hits=alloc(d.Get(),buf(256,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
 auto hitsRead=alloc(d.Get(),buf(256),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
 l->SetComputeRootSignature(root.Get());l->SetPipelineState(pipeline.Get());
 l->SetComputeRootShaderResourceView(0,cloned->GetGPUVirtualAddress());l->SetComputeRootUnorderedAccessView(1,hits->GetGPUVirtualAddress());
 l->Dispatch(1,1,1);uav(l.Get(),hits.Get());
 transition(l.Get(),hits.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);l->CopyBufferRegion(hitsRead.Get(),0,hits.Get(),0,16);
 transition(l.Get(),post.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);l->CopyBufferRegion(postread.Get(),0,post.Get(),0,16);
 check(l->Close(),"close");ID3D12CommandList* lists[]={l.Get()};q->ExecuteCommandLists(1,lists);check(q->Signal(fence.Get(),1),"signal");HANDLE e=CreateEventW(nullptr,FALSE,FALSE,nullptr);require(e!=nullptr,"event");check(fence->SetEventOnCompletion(1,e),"fence event");DWORD wait=WaitForSingleObject(e,10000);CloseHandle(e);require(wait==WAIT_OBJECT_0&&fence->GetCompletedValue()==1,"GPU completed");check(d->GetDeviceRemovedReason(),"device");
 void* p=nullptr;D3D12_RANGE rd{0,(SIZE_T)total};check(texread->Map(0,&rd,&p),"texture readback");
 bool same=true;for(unsigned m=0;m<3;m++)for(unsigned y=0;y<rows[m];y++)for(UINT64 x=0;x<rowBytes[m];x++)if(((unsigned char*)p)[fp[m].Offset+UINT64(y)*fp[m].Footprint.RowPitch+x]!=pattern(m,y,x))same=false;
 D3D12_RANGE none{0,0};texread->Unmap(0,&none);require(same,"texture bytes");puts("PASS native 3-mip texture upload/readback via D3D12MA upload");
 rd={0,16};check(postread->Map(0,&rd,&p),"DXR postbuild readback");UINT64 sizes[2];memcpy(sizes,p,16);postread->Unmap(0,&none);require(sizes[0]&&sizes[1]&&sizes[0]<=bi.ResultDataMaxSizeInBytes&&sizes[1]<=ti.ResultDataMaxSizeInBytes,"DXR postbuild sizes");
 printf("PASS native BLAS and TLAS batch, clone, current sizes %llu and %llu bytes\n",(unsigned long long)sizes[0],(unsigned long long)sizes[1]);
 rd={0,16};check(hitsRead->Map(0,&rd,&p),"inline ray result");
 UINT32 values[4];memcpy(values,p,sizeof values);hitsRead->Unmap(0,&none);
 float t=0;memcpy(&t,&values[1],sizeof t);
 printf("Inline RayQuery: hit=%u distance=%.6f miss=%u\n",values[0],t,values[2]);
 require(values[0]==1&&std::isfinite(t)&&std::fabs(t-1.0f)<0.001f&&values[2]==0&&values[3]==0,"native traversal result");
 puts("PASS native batched build, clone, inline hit and miss on GPU");
 return 0;
 }catch(const std::exception&){return 1;}}
