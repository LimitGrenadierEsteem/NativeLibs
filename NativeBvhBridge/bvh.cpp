#include <windows.h>
#include <d3d12.h>
// PC-only typed interface. The caller must supply valid native resource
// addresses and keep all resources alive through GPU completion.
static bool aligned(UINT64 p,UINT64 n) noexcept {return p && p%n==0;}
static bool inputs_ok(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& i) noexcept {
 if(i.Type==D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL)
    return i.DescsLayout==D3D12_ELEMENTS_LAYOUT_ARRAY && (!i.NumDescs || aligned(i.InstanceDescs,D3D12_RAYTRACING_INSTANCE_DESCS_BYTE_ALIGNMENT));
 if(i.Type!=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL)return false;
 if(i.DescsLayout==D3D12_ELEMENTS_LAYOUT_ARRAY)return !i.NumDescs||i.pGeometryDescs;
 if(i.DescsLayout==D3D12_ELEMENTS_LAYOUT_ARRAY_OF_POINTERS)return !i.NumDescs||i.ppGeometryDescs;
 return false;
}
static void barrier(ID3D12GraphicsCommandList4* l) noexcept {
 D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
 // Conservative ordering for dependent builds and scratch reuse. Native
 // independent batches can later choose proven narrower barriers.
 l->ResourceBarrier(1,&b);
}
extern "C" __declspec(dllexport) HRESULT WINAPI NativeBvhPrebuild(
 ID3D12Device5* d,const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS* i,
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO* o) noexcept {
 if(!o)return E_POINTER;*o={};
 if(!d||!i||!inputs_ok(*i))return E_INVALIDARG;
 d->GetRaytracingAccelerationStructurePrebuildInfo(i,o);
 return o->ResultDataMaxSizeInBytes?S_OK:E_FAIL;
}
extern "C" __declspec(dllexport) HRESULT WINAPI NativeBvhBuildBatch(
 ID3D12GraphicsCommandList4* l,UINT n,
 const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC* items,
 const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC* post) noexcept {
 if(!l||(!items&&n))return E_INVALIDARG;
 constexpr UINT64 a=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
 for(UINT j=0;j<n;++j){
    const auto& b=items[j];
    if(!inputs_ok(b.Inputs)||!aligned(b.DestAccelerationStructureData,a)||!aligned(b.ScratchAccelerationStructureData,a))return E_INVALIDARG;
    if((b.Inputs.Flags&D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE)&&!aligned(b.SourceAccelerationStructureData,a))return E_INVALIDARG;
    if(post&&!aligned(post[j].DestBuffer,8))return E_INVALIDARG;
 }
 for(UINT j=0;j<n;++j){l->BuildRaytracingAccelerationStructure(&items[j],post?1:0,post?&post[j]:nullptr);barrier(l);}
 return S_OK;
}
extern "C" __declspec(dllexport) HRESULT WINAPI NativeBvhCopy(
 ID3D12GraphicsCommandList4* l,UINT64 dst,UINT64 src,
 D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE mode) noexcept {
 constexpr UINT64 a=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
 if(!l||!aligned(dst,a)||!aligned(src,a)||src==dst)return E_INVALIDARG;
 if(mode!=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_CLONE&&mode!=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT)return E_INVALIDARG;
 l->CopyRaytracingAccelerationStructure(dst,src,mode);barrier(l);return S_OK;
}
