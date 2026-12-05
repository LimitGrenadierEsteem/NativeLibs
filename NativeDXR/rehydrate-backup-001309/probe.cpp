#include "native_dxr.h"
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <stdexcept>
using Microsoft::WRL::ComPtr;
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion=620;
__declspec(dllexport) const char* D3D12SDKPath=".\\D3D12\\";
}
static void check(HRESULT hr,const char* s){if(FAILED(hr)){printf("FAIL %s: %08lx\n",s,(unsigned long)hr);throw std::runtime_error(s);}}
static void require(bool b,const char* s){if(!b){printf("FAIL %s\n",s);throw std::runtime_error(s);}}
static ComPtr<ID3D12Resource> buffer(ID3D12Device* d,UINT64 bytes,D3D12_HEAP_TYPE heap,D3D12_RESOURCE_STATES state,bool uav=false) {
 D3D12_HEAP_PROPERTIES hp{};hp.Type=heap;hp.CreationNodeMask=hp.VisibleNodeMask=1;
 D3D12_RESOURCE_DESC r{};r.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;r.Width=bytes;r.Height=1;r.DepthOrArraySize=1;r.MipLevels=1;r.SampleDesc.Count=1;r.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;r.Flags=uav?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_NONE;
 ComPtr<ID3D12Resource> p;check(d->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&r,state,nullptr,IID_PPV_ARGS(&p)),"buffer");return p;
}
static void write(ID3D12Resource* r,const void* data,size_t n){void* p=nullptr;D3D12_RANGE no{};check(r->Map(0,&no,&p),"map");memcpy(p,data,n);D3D12_RANGE written{0,n};r->Unmap(0,&written);}
static void barrier(ID3D12GraphicsCommandList* l){D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;l->ResourceBarrier(1,&b);}
int main(){try{
 ComPtr<IDXGIFactory6> f;check(CreateDXGIFactory2(0,IID_PPV_ARGS(&f)),"factory");
 ComPtr<ID3D12Device> d;DXGI_ADAPTER_DESC1 ad{};
 for(UINT i=0;;++i){ComPtr<IDXGIAdapter1>a;if(FAILED(f->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&a))))break;if(FAILED(a->GetDesc1(&ad))||(ad.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;if(SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&d))))break;}
 require(d.Get()!=nullptr,"hardware device");D3D12_RAYTRACING_TIER tier{};check(NativeDxrGetTier(d.Get(),&tier),"tier");require(tier!=D3D12_RAYTRACING_TIER_NOT_SUPPORTED,"DXR support");printf("GPU %ls; DXR tier %u\n",ad.Description,(unsigned)tier);
 ComPtr<ID3D12CommandQueue> q;ComPtr<ID3D12CommandAllocator>a;ComPtr<ID3D12GraphicsCommandList> l;ComPtr<ID3D12Fence> fence;
 D3D12_COMMAND_QUEUE_DESC qd{};qd.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
 check(d->CreateCommandQueue(&qd,IID_PPV_ARGS(&q)),"queue");check(d->CreateCommandAllocator(qd.Type,IID_PPV_ARGS(&a)),"allocator");check(d->CreateCommandList(0,qd.Type,a.Get(),nullptr,IID_PPV_ARGS(&l)),"list");check(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");
 const float v[]={0,0,0,1,0,0,0,1,0};auto vertices=buffer(d.Get(),256,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);write(vertices.Get(),v,sizeof(v));
 D3D12_RAYTRACING_GEOMETRY_DESC g{};g.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;g.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;g.Triangles.VertexCount=3;g.Triangles.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;g.Triangles.VertexBuffer={vertices->GetGPUVirtualAddress(),12};
 NativeDxrBuild b{};b.desc.Inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;b.desc.Inputs.NumDescs=1;b.desc.Inputs.DescsLayout=D3D12_ELEMENTS_LAYOUT_ARRAY;b.desc.Inputs.pGeometryDescs=&g;
 b.desc.Inputs.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bi{};check(NativeDxrPrebuild(d.Get(),&b.desc.Inputs,&bi),"BLAS size");
 auto make_as=[&](UINT64 n){return buffer(d.Get(),n,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,true);};
 auto make_scratch=[&](UINT64 n){return buffer(d.Get(),n,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true);};
 auto blas=make_as(bi.ResultDataMaxSizeInBytes),clone=make_as(bi.ResultDataMaxSizeInBytes),bs=make_scratch(bi.ScratchDataSizeInBytes);
 // Separate update-enabled BLAS: update and compaction have different lifetimes.
 NativeDxrBuild u=b;u.desc.Inputs.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO ui{};check(NativeDxrPrebuild(d.Get(),&u.desc.Inputs,&ui),"update BLAS size");
 require(ui.UpdateScratchDataSizeInBytes>0,"update scratch requirement");
 auto updated=make_as(ui.ResultDataMaxSizeInBytes),us=make_scratch(ui.ScratchDataSizeInBytes>ui.UpdateScratchDataSizeInBytes?ui.ScratchDataSizeInBytes:ui.UpdateScratchDataSizeInBytes);
 u.desc.DestAccelerationStructureData=updated->GetGPUVirtualAddress();u.desc.ScratchAccelerationStructureData=us->GetGPUVirtualAddress();
 auto compact=make_as(bi.ResultDataMaxSizeInBytes);
 auto post=make_scratch(256);auto read=buffer(d.Get(),256,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC bp{};bp.InfoType=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_CURRENT_SIZE;bp.DestBuffer=post->GetGPUVirtualAddress();
 b.desc.DestAccelerationStructureData=blas->GetGPUVirtualAddress();b.desc.ScratchAccelerationStructureData=bs->GetGPUVirtualAddress();b.post_count=1;b.post=&bp;
 auto instance=buffer(d.Get(),256,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
 D3D12_RAYTRACING_INSTANCE_DESC inst{};inst.Transform[0][0]=inst.Transform[1][1]=inst.Transform[2][2]=1;inst.InstanceMask=255;inst.AccelerationStructure=blas->GetGPUVirtualAddress();write(instance.Get(),&inst,sizeof(inst));
 NativeDxrBuild t{};t.desc.Inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;t.desc.Inputs.NumDescs=1;t.desc.Inputs.DescsLayout=D3D12_ELEMENTS_LAYOUT_ARRAY;t.desc.Inputs.InstanceDescs=instance->GetGPUVirtualAddress();
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO ti{};check(NativeDxrPrebuild(d.Get(),&t.desc.Inputs,&ti),"TLAS size");
 auto tlas=make_as(ti.ResultDataMaxSizeInBytes),ts=make_scratch(ti.ScratchDataSizeInBytes);
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC tp=bp;tp.DestBuffer+=8;
 t.desc.DestAccelerationStructureData=tlas->GetGPUVirtualAddress();t.desc.ScratchAccelerationStructureData=ts->GetGPUVirtualAddress();t.post_count=1;t.post=&tp;
 NativeDxrBuild batch[]={b,t};
 NativeDxrBuild bad[]={b,t};bad[1].desc.DestAccelerationStructureData+=1;
 require(NativeDxrBuildBatch(l.Get(),2,bad)==E_INVALIDARG,"reject invalid whole batch");
 require(NativeDxrPrebuild(d.Get(),nullptr,&ti)==E_POINTER,"reject null inputs");
 check(NativeDxrPrebuild(d.Get(),&t.desc.Inputs,&ti),"TLAS size again");
 check(NativeDxrBuildBatch(l.Get(),2,batch),"build batch");barrier(l.Get());
 NativeDxrBuild invalid=u;invalid.desc.Inputs.Flags=static_cast<D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS>(0x80000000u);
 require(NativeDxrBuildBatch(l.Get(),1,&invalid)==E_INVALIDARG,"reject unknown flags");
 invalid=u;invalid.desc.ScratchAccelerationStructureData=invalid.desc.DestAccelerationStructureData;
 require(NativeDxrBuildBatch(l.Get(),1,&invalid)==E_INVALIDARG,"reject AS scratch alias");
 check(NativeDxrBuildBatch(l.Get(),1,&u),"initial updateable BLAS");barrier(l.Get());
 u.desc.Inputs.Flags=static_cast<D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS>(u.desc.Inputs.Flags|D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE);
 u.desc.SourceAccelerationStructureData=u.desc.DestAccelerationStructureData;
 check(NativeDxrBuildBatch(l.Get(),1,&u),"in-place BLAS update");barrier(l.Get());
 check(NativeDxrCopy(l.Get(),compact->GetGPUVirtualAddress(),blas->GetGPUVirtualAddress(),D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT),"compact BLAS");barrier(l.Get());
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC extra=bp;
 extra.DestBuffer+=24;auto updateAddr=updated->GetGPUVirtualAddress();
 check(NativeDxrPostbuild(l.Get(),&extra,1,&updateAddr),"updated size");
 extra.DestBuffer+=8;auto compactAddr=compact->GetGPUVirtualAddress();
 check(NativeDxrPostbuild(l.Get(),&extra,1,&compactAddr),"compact current size");
 extra.DestBuffer+=8;extra.InfoType=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE;auto originalAddr=blas->GetGPUVirtualAddress();
 check(NativeDxrPostbuild(l.Get(),&extra,1,&originalAddr),"compacted size");barrier(l.Get());
 extra.InfoType=static_cast<D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_TYPE>(999);
 require(NativeDxrPostbuild(l.Get(),&extra,1,&originalAddr)==E_INVALIDARG,"reject unknown postbuild type");
 require(NativeDxrCopy(l.Get(),clone->GetGPUVirtualAddress(),blas->GetGPUVirtualAddress(),D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_DESERIALIZE)==E_NOTIMPL,"reject serialized format");
 check(NativeDxrCopy(l.Get(),clone->GetGPUVirtualAddress(),blas->GetGPUVirtualAddress(),D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_CLONE),"clone BLAS");barrier(l.Get());
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC cp=bp;cp.DestBuffer+=16;auto addr=clone->GetGPUVirtualAddress();
 check(NativeDxrPostbuild(l.Get(),&cp,1,&addr),"clone postbuild");barrier(l.Get());
 D3D12_RESOURCE_BARRIER tr{};tr.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;tr.Transition={post.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};l->ResourceBarrier(1,&tr);l->CopyBufferRegion(read.Get(),0,post.Get(),0,48);
 check(l->Close(),"close");ID3D12CommandList* lists[]={l.Get()};q->ExecuteCommandLists(1,lists);check(q->Signal(fence.Get(),1),"signal");
 HANDLE e=CreateEventW(nullptr,FALSE,FALSE,nullptr);require(e!=nullptr,"event");check(fence->SetEventOnCompletion(1,e),"fence event");auto wait=WaitForSingleObject(e,10000);CloseHandle(e);require(wait==WAIT_OBJECT_0&&fence->GetCompletedValue()==1,"GPU fence");check(d->GetDeviceRemovedReason(),"device status");
 void* ptr=nullptr;D3D12_RANGE range{0,48},none{};check(read->Map(0,&range,&ptr),"readback");UINT64 sizes[6]{};memcpy(sizes,ptr,48);read->Unmap(0,&none);
 require(sizes[0]&&sizes[1]&&sizes[2]&&sizes[0]<=bi.ResultDataMaxSizeInBytes&&sizes[1]<=ti.ResultDataMaxSizeInBytes&&sizes[2]<=bi.ResultDataMaxSizeInBytes,"postbuild sizes");
 printf("PASS native batch BLAS/TLAS and clone; GPU sizes %llu %llu %llu\n",(unsigned long long)sizes[0],(unsigned long long)sizes[1],(unsigned long long)sizes[2]);
 require(sizes[3]>0&&sizes[3]<=ui.ResultDataMaxSizeInBytes&&sizes[4]>0&&sizes[4]<=bi.ResultDataMaxSizeInBytes&&sizes[5]>0&&sizes[5]<=bi.ResultDataMaxSizeInBytes,"update/compact sizes");
 printf("PASS native update and compact; GPU sizes %llu %llu; compacted requirement %llu\n",(unsigned long long)sizes[3],(unsigned long long)sizes[4],(unsigned long long)sizes[5]);
 puts("PASS invalid batch and unsupported deserialize rejected");return 0;
 }catch(const std::exception&){return 1;}}
