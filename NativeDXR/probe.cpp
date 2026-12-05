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
 // Procedural geometry uses an array of CPU pointers. A prebuild query
 // may omit GPU addresses, but recording must have real aligned addresses.
 D3D12_RAYTRACING_AABB bounds{0,0,0,1,1,1};
 auto bounds_buffer=buffer(d.Get(),256,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
 write(bounds_buffer.Get(),&bounds,sizeof(bounds));
 D3D12_RAYTRACING_GEOMETRY_DESC box{};
 box.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_PROCEDURAL_PRIMITIVE_AABBS;
 box.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
 box.AABBs.AABBCount=1;
 box.AABBs.AABBs.StrideInBytes=sizeof(bounds);
 const D3D12_RAYTRACING_GEOMETRY_DESC* geometries[]={&box};
 NativeDxrBuild procedural=b;
 procedural.desc.Inputs.DescsLayout=D3D12_ELEMENTS_LAYOUT_ARRAY_OF_POINTERS;
 procedural.desc.Inputs.ppGeometryDescs=geometries;
 procedural.post_count=0;procedural.post=nullptr;
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO pi{};
 check(NativeDxrPrebuild(d.Get(),&procedural.desc.Inputs,&pi),"AABB size without GPU address");
 auto proc_as=make_as(pi.ResultDataMaxSizeInBytes),proc_scratch=make_scratch(pi.ScratchDataSizeInBytes);
 procedural.desc.DestAccelerationStructureData=proc_as->GetGPUVirtualAddress();
 procedural.desc.ScratchAccelerationStructureData=proc_scratch->GetGPUVirtualAddress();
 require(NativeDxrBuildBatch(l.Get(),1,&procedural)==E_INVALIDARG,"reject missing AABB GPU address");
 box.AABBs.AABBs.StartAddress=bounds_buffer->GetGPUVirtualAddress();
 geometries[0]=nullptr;
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO rejected{};
 require(NativeDxrPrebuild(d.Get(),&procedural.desc.Inputs,&rejected)==E_INVALIDARG&&!rejected.ResultDataMaxSizeInBytes,"reject null geometry pointer");
 geometries[0]=&box;
 box.AABBs.AABBs.StrideInBytes=12;
 require(NativeDxrBuildBatch(l.Get(),1,&procedural)==E_INVALIDARG,"reject short AABB stride");
 box.AABBs.AABBs.StrideInBytes=sizeof(bounds);
 const D3D12_RAYTRACING_GEOMETRY_DESC* mixed[]={&g,&box};
 auto mixed_input=procedural.desc.Inputs;mixed_input.NumDescs=2;mixed_input.ppGeometryDescs=mixed;
 require(NativeDxrPrebuild(d.Get(),&mixed_input,&rejected)==E_INVALIDARG,"reject mixed BLAS geometry");
 auto proc_post=bp;proc_post.DestBuffer+=64;
 procedural.post_count=1;procedural.post=&proc_post;
 check(NativeDxrBuildBatch(l.Get(),1,&procedural),"procedural pointer-array BLAS");barrier(l.Get());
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
 extra=bp;extra.DestBuffer+=48;extra.InfoType=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_SERIALIZATION;
 check(NativeDxrPostbuild(l.Get(),&extra,1,&originalAddr),"serialization size");barrier(l.Get());
 D3D12_RESOURCE_BARRIER tr{};tr.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;tr.Transition={post.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};l->ResourceBarrier(1,&tr);l->CopyBufferRegion(read.Get(),0,post.Get(),0,72);
 check(l->Close(),"close");ID3D12CommandList* lists[]={l.Get()};q->ExecuteCommandLists(1,lists);check(q->Signal(fence.Get(),1),"signal");
 HANDLE e=CreateEventW(nullptr,FALSE,FALSE,nullptr);require(e!=nullptr,"event");check(fence->SetEventOnCompletion(1,e),"fence event");auto wait=WaitForSingleObject(e,10000);CloseHandle(e);require(wait==WAIT_OBJECT_0&&fence->GetCompletedValue()==1,"GPU fence");check(d->GetDeviceRemovedReason(),"device status");
 void* ptr=nullptr;D3D12_RANGE range{0,72},none{};check(read->Map(0,&range,&ptr),"readback");UINT64 sizes[9]{};memcpy(sizes,ptr,72);read->Unmap(0,&none);
 require(sizes[0]&&sizes[1]&&sizes[2]&&sizes[0]<=bi.ResultDataMaxSizeInBytes&&sizes[1]<=ti.ResultDataMaxSizeInBytes&&sizes[2]<=bi.ResultDataMaxSizeInBytes,"postbuild sizes");
 require(sizes[8]>0&&sizes[8]<=pi.ResultDataMaxSizeInBytes,"procedural BLAS GPU postbuild");
 printf("PASS native procedural AABB pointer-array BLAS: %llu bytes; invalid descriptor cases rejected\n",(unsigned long long)sizes[8]);
 printf("PASS native batch BLAS/TLAS and clone; GPU sizes %llu %llu %llu\n",(unsigned long long)sizes[0],(unsigned long long)sizes[1],(unsigned long long)sizes[2]);
 require(sizes[3]>0&&sizes[3]<=ui.ResultDataMaxSizeInBytes&&sizes[4]>0&&sizes[4]<=bi.ResultDataMaxSizeInBytes&&sizes[5]>0&&sizes[5]<=bi.ResultDataMaxSizeInBytes,"update/compact sizes");
 printf("PASS native update and compact; GPU sizes %llu %llu; compacted requirement %llu\n",(unsigned long long)sizes[3],(unsigned long long)sizes[4],(unsigned long long)sizes[5]);
 require(sizes[6]>=sizeof(D3D12_SERIALIZED_RAYTRACING_ACCELERATION_STRUCTURE_HEADER)&&sizes[6]<=16*1024*1024&&sizes[7]==0,"native BLAS serialization extent");
 const UINT64 serialized_bytes=sizes[6];
 auto serialized=make_scratch(serialized_bytes),blob_read=buffer(d.Get(),serialized_bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
 auto upload=buffer(d.Get(),serialized_bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
 auto submit=[&](UINT64 value){
  check(l->Close(),"close phase");ID3D12CommandList* arr[]={l.Get()};q->ExecuteCommandLists(1,arr);
  check(q->Signal(fence.Get(),value),"signal phase");HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);require(event!=nullptr,"phase event");
  check(fence->SetEventOnCompletion(value,event),"phase fence");auto result=WaitForSingleObject(event,10000);CloseHandle(event);
  require(result==WAIT_OBJECT_0&&fence->GetCompletedValue()==value,"phase completion");check(d->GetDeviceRemovedReason(),"phase device");
 };
 check(a->Reset(),"reset allocator");check(l->Reset(a.Get(),nullptr),"reset list");
 require(NativeDxrSerializeBlas(l.Get(),serialized.Get(),0,originalAddr,serialized_bytes+1)==E_INVALIDARG,"reject small serialization destination");
 check(NativeDxrSerializeBlas(l.Get(),serialized.Get(),0,originalAddr,serialized_bytes),"serialize native BLAS");barrier(l.Get());
 D3D12_RESOURCE_BARRIER st{};st.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;st.Transition={serialized.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};
 l->ResourceBarrier(1,&st);l->CopyBufferRegion(blob_read.Get(),0,serialized.Get(),0,serialized_bytes);submit(2);
 D3D12_RANGE sr{0,(SIZE_T)serialized_bytes};void* blob=nullptr;check(blob_read->Map(0,&sr,&blob),"serialized map");
 D3D12_SERIALIZED_RAYTRACING_ACCELERATION_STRUCTURE_HEADER header{};memcpy(&header,blob,sizeof(header));
 require(header.SerializedSizeInBytesIncludingHeader<=serialized_bytes&&header.DeserializedSizeInBytes>0&&header.NumBottomLevelAccelerationStructurePointersAfterHeader==0,"serialized header");
 write(upload.Get(),blob,(size_t)serialized_bytes);blob_read->Unmap(0,&none);
 auto restored=make_as(header.DeserializedSizeInBytes);
 check(a->Reset(),"reset restore allocator");check(l->Reset(a.Get(),nullptr),"reset restore list");
 auto bad_header=header;bad_header.NumBottomLevelAccelerationStructurePointersAfterHeader=1;
 write(upload.Get(),&bad_header,sizeof(bad_header));
 require(NativeDxrRestoreBlas(l.Get(),restored.Get(),0,upload.Get(),0)==E_NOTIMPL,"reject native TLAS pointers");
 bad_header=header;bad_header.SerializedSizeInBytesIncludingHeader=serialized_bytes+1;write(upload.Get(),&bad_header,sizeof(bad_header));
 require(NativeDxrRestoreBlas(l.Get(),restored.Get(),0,upload.Get(),0)==E_INVALIDARG,"reject truncated serialized input");
 bad_header=header;memset(&bad_header.DriverMatchingIdentifier,0,sizeof(bad_header.DriverMatchingIdentifier));write(upload.Get(),&bad_header,sizeof(bad_header));
 require(NativeDxrRestoreBlas(l.Get(),restored.Get(),0,upload.Get(),0)==E_NOTIMPL,"reject incompatible driver");
 write(upload.Get(),&header,sizeof(header));
 check(NativeDxrRestoreBlas(l.Get(),restored.Get(),0,upload.Get(),0),"restore native BLAS");barrier(l.Get());
 auto restore_post=make_scratch(256),restore_read=buffer(d.Get(),256,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
 auto restore_addr=restored->GetGPUVirtualAddress();auto rp=bp;rp.DestBuffer=restore_post->GetGPUVirtualAddress();
 check(NativeDxrPostbuild(l.Get(),&rp,1,&restore_addr),"restored size");barrier(l.Get());
 st.Transition.pResource=restore_post.Get();l->ResourceBarrier(1,&st);l->CopyBufferRegion(restore_read.Get(),0,restore_post.Get(),0,8);submit(3);
 void* restored_size_ptr=nullptr;D3D12_RANGE rr{0,8};check(restore_read->Map(0,&rr,&restored_size_ptr),"restore readback");
 UINT64 restored_size=0;memcpy(&restored_size,restored_size_ptr,8);restore_read->Unmap(0,&none);
 require(restored_size>0&&restored_size<=header.DeserializedSizeInBytes,"restored native size");
 printf("PASS native BLAS serialization and same-driver rehydration; blob %llu bytes, restored %llu bytes\n",(unsigned long long)serialized_bytes,(unsigned long long)restored_size);
 puts("PASS rejected incompatible driver, truncated blob and TLAS pointer list");
 puts("PASS invalid batch and unsupported deserialize rejected");return 0;
 }catch(const std::exception&){return 1;}}
