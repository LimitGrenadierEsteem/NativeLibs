#pragma once
#include "compat.h"
class __declspec(dllimport) XboxBvhBuilder {
    BvhState storage_;
public:
    XboxBvhBuilder(ID3D12Device11*,bool);
    XboxBvhBuilder(const XboxBvhBuilder&)=delete;
    XboxBvhBuilder& operator=(const XboxBvhBuilder&)=delete;
    ~XboxBvhBuilder();
    void BuildRaytracingAccelerationStructure(ID3D12GraphicsCommandList4*,const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC*,UINT,const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC*);
    void BuildRaytracingAccelerationStructureBatched2X(ID3D12GraphicsCommandList6*,UINT,const D3D12XBOX_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_BATCHED_DESC2*);
    void CopyRaytracingAccelerationStructure(ID3D12GraphicsCommandList4*,UINT64,UINT64,D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE);
    void CpuValidateResultX(ID3D12GraphicsCommandList4*,const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC*);
    void GetRaytracingAccelerationStructurePrebuildInfo(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS*,const D3D12XBOX_XDXR_STREAM_DESC*,D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO*);
    HRESULT RehydrateRaytracingAccelerationStructureBatched2X(ID3D12GraphicsCommandList8*,UINT,const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC*,const UINT64*);
    HRESULT RehydrateRaytracingAccelerationStructureBatchedX(ID3D12GraphicsCommandList8*,UINT,const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC*);
    HRESULT RehydrateRaytracingAccelerationStructureX(ID3D12Device11*,const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC*);
    void Set64BitMortonCodes(bool);
    HRESULT ValidateRehydrateAccelerationStructureBuildDesc(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC*);
};
static_assert(sizeof(XboxBvhBuilder)==24);
