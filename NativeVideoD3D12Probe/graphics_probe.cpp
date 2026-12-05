#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <vector>
#include <array>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <cstdint>
#include <cstring>
#include "native_bink.h"
using Microsoft::WRL::ComPtr;
void ok(HRESULT h,const char* s){if(FAILED(h)){fprintf(stderr,"%s: %08lx\n",s,(unsigned long)h);throw std::runtime_error(s);}}
void require(bool v,const char* s){if(!v)throw std::runtime_error(s);}
D3D12_RESOURCE_DESC desc(UINT64 w,UINT h,DXGI_FORMAT fmt,D3D12_RESOURCE_FLAGS flags=D3D12_RESOURCE_FLAG_NONE){
 D3D12_RESOURCE_DESC x{};x.Dimension=fmt==DXGI_FORMAT_UNKNOWN?D3D12_RESOURCE_DIMENSION_BUFFER:D3D12_RESOURCE_DIMENSION_TEXTURE2D;x.Width=w;x.Height=h;x.DepthOrArraySize=1;x.MipLevels=1;x.Format=fmt;x.SampleDesc.Count=1;x.Layout=fmt==DXGI_FORMAT_UNKNOWN?D3D12_TEXTURE_LAYOUT_ROW_MAJOR:D3D12_TEXTURE_LAYOUT_UNKNOWN;x.Flags=flags;return x;
}
ComPtr<ID3D12Resource> alloc(ID3D12Device* d,D3D12_RESOURCE_DESC x,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state){
 D3D12_HEAP_PROPERTIES hp{};hp.Type=type;hp.CreationNodeMask=hp.VisibleNodeMask=1;ComPtr<ID3D12Resource> r;ok(d->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&x,state,nullptr,IID_PPV_ARGS(&r)),"resource");return r;
}
void trans(ID3D12GraphicsCommandList* l,ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){D3D12_RESOURCE_BARRIER x{};x.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;x.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};l->ResourceBarrier(1,&x);}
struct Plane {UINT w,h;std::vector<uint8_t> data;ComPtr<ID3D12Resource> tex,upload;D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 bytes=0;};
void setup(ID3D12Device* d,Plane& p){auto x=desc(p.w,p.h,DXGI_FORMAT_R8_UNORM);p.tex=alloc(d,x,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);d->GetCopyableFootprints(&x,0,1,0,&p.fp,nullptr,nullptr,&p.bytes);p.upload=alloc(d,desc(p.bytes,1,DXGI_FORMAT_UNKNOWN),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);p.data.resize((size_t)p.w*p.h);}
void upload(ID3D12GraphicsCommandList* l,Plane& p,bool first){if(!first)trans(l,p.tex.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);void* m;D3D12_RANGE none{};ok(p.upload->Map(0,&none,&m),"upload map");for(UINT y=0;y<p.h;y++)memcpy((uint8_t*)m+p.fp.Offset+y*p.fp.Footprint.RowPitch,p.data.data()+(size_t)y*p.w,p.w);p.upload->Unmap(0,nullptr);D3D12_TEXTURE_COPY_LOCATION a{},b{};a.pResource=p.upload.Get();a.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;a.PlacedFootprint=p.fp;b.pResource=p.tex.Get();b.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;l->CopyTextureRegion(&b,0,0,0,&a,nullptr);trans(l,p.tex.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);}
static int read_file(void* c,uint8_t* p,int n){return (int)fread(p,1,n,(FILE*)c);}
static int64_t seek_file(void* c,int64_t off,int wh){auto f=(FILE*)c;if(wh==0x10000){auto pos=_ftelli64(f);if(_fseeki64(f,0,SEEK_END))return -1;auto len=_ftelli64(f);_fseeki64(f,pos,SEEK_SET);return len;}return _fseeki64(f,off,wh)?-1:_ftelli64(f);}
struct Audio {uint64_t samples=0;int channels=0,rate=0;bool finite=true;};
static int audio(void* ctx,const float* pcm,int n,int c,int rate){auto& a=*(Audio*)ctx;if(!pcm||n<0||c<=0||rate<=0)return -1;a.samples+=(uint64_t)n*c;a.channels=c;a.rate=rate;for(int i=0;i<n*c;i++)if(!std::isfinite(pcm[i]))a.finite=false;return 0;}
static const char* hlsl=R"(
Texture2D<float> Y:register(t0); Texture2D<float> U:register(t1); Texture2D<float> V:register(t2);
struct Vout{float4 pos:SV_Position;};
Vout vs(uint id:SV_VertexID){Vout o;float2 uv=float2((id<<1)&2,id&2);o.pos=float4(uv*float2(2,-2)+float2(-1,1),0,1);return o;}
float4 ps(Vout i):SV_Target {
 uint w,h,cw,ch; Y.GetDimensions(w,h); U.GetDimensions(cw,ch); 
 // Target dimensions supplied by chroma extent for this 4:2:0 test.
 w=cw*2;h=ch*2;uint2 xy=uint2(i.pos.xy);
 uint2 c=uint2(xy.x*cw/w,xy.y*ch/h);float y=Y.Load(int3(xy,0));float u=U.Load(int3(c,0))-.5;float v=V.Load(int3(c,0))-.5;
 return float4(saturate(float3(y+1.402*v,y-.344136*u-.714136*v,y+1.772*u)),1);
})";
int main(int argc,char** argv){try{
 require(argc==2||argc==3,"usage: video_gpu_probe <sample> [frame-step]");unsigned frame_step=argc==3?(unsigned)atoi(argv[2]):10;require(frame_step>=1&&frame_step<=20,"frame step");FILE* f=fopen(argv[1],"rb");require(f,"sample open");NativeBinkDecoder* dec=nullptr;require(NativeBinkOpen(read_file,seek_file,f,&dec)==0,"decoder open");NativeBinkInfo info{};require(NativeBinkGetInfo(dec,&info)==0,"metadata");Audio snd;int tracks=NativeBinkAudioTrackCount(dec);if(tracks>0)require(NativeBinkSetAudioSink(dec,0,audio,&snd)==0,"audio sink");
 NativeBinkFrame frame{};require(NativeBinkNextFrame(dec,&frame)==1,"first decode");UINT w=info.width,h=info.height;printf("video %ux%u, frames %lld, audio tracks %d, pixel format %d\n",w,h,(long long)info.frame_count,tracks,frame.pixel_format);
 ComPtr<ID3D12Debug> debug;bool debug_on=SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));if(debug_on)debug->EnableDebugLayer();printf("D3D12 debug layer: %s\n",debug_on?"enabled":"unavailable");
 ComPtr<IDXGIFactory4> fac;ok(CreateDXGIFactory1(IID_PPV_ARGS(&fac)),"factory");ComPtr<ID3D12Device> d;DXGI_ADAPTER_DESC1 ad{};for(UINT i=0;;i++){ComPtr<IDXGIAdapter1>a;if(fac->EnumAdapters1(i,&a)==DXGI_ERROR_NOT_FOUND)break;a->GetDesc1(&ad);if(!(ad.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)&&SUCCEEDED(D3D12CreateDevice(a.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&d))))break;}require(!!d,"hardware D3D12 device");printf("GPU: %ls\n",ad.Description);
 D3D12_COMMAND_QUEUE_DESC qd{};ComPtr<ID3D12CommandQueue> q;ComPtr<ID3D12CommandAllocator> a;ComPtr<ID3D12GraphicsCommandList> l;ok(d->CreateCommandQueue(&qd,IID_PPV_ARGS(&q)),"queue");ok(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&a)),"allocator");ok(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,a.Get(),nullptr,IID_PPV_ARGS(&l)),"list");
 std::array<std::array<Plane,3>,3> banks;for(auto& bank:banks){for(int i=0;i<3;i++){int row=0,rows=0;require(NativeBinkGetPlaneInfo(dec,i,&row,&rows)==0&&row>0&&rows>0,"plane metadata");bank[i].w=row;bank[i].h=rows;setup(d.Get(),bank[i]);}require(bank[0].w==w&&bank[0].h==h&&bank[1].w==bank[2].w&&bank[1].h==bank[2].h,"8-bit planar YUV");}
 auto od=desc(w,h,DXGI_FORMAT_R8G8B8A8_UNORM,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);auto out=alloc(d.Get(),od,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RENDER_TARGET);
 D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;hd.NumDescriptors=64;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;ComPtr<ID3D12DescriptorHeap> heap;ok(d->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)),"descriptor heap");auto cpu=heap->GetCPUDescriptorHandleForHeapStart();UINT step=d->GetDescriptorHandleIncrementSize(hd.Type);
 D3D12_DESCRIPTOR_HEAP_DESC staging_desc=hd;staging_desc.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_NONE;staging_desc.NumDescriptors=4;ComPtr<ID3D12DescriptorHeap> staging;ok(d->CreateDescriptorHeap(&staging_desc,IID_PPV_ARGS(&staging)),"CPU staging heap");
 auto sh=staging->GetCPUDescriptorHandleForHeapStart();
 auto write_table=[&](std::array<Plane,3>& planes,UINT base,bool null_y){
  D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=DXGI_FORMAT_R8_UNORM;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;
  const UINT offsets[]={2,5,9};
  for(UINT i=0;i<3;i++){D3D12_CPU_DESCRIPTOR_HANDLE src{sh.ptr+i*step},dst{cpu.ptr+(base+offsets[i])*step};d->CreateShaderResourceView(null_y&&i==0?nullptr:planes[i].tex.Get(),&v,src);d->CopyDescriptorsSimple(1,dst,src,hd.Type);}
 };
 D3D12_DESCRIPTOR_RANGE ranges[3]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,2},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,1,0,5},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,2,0,9}};D3D12_ROOT_PARAMETER param{};param.ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;param.DescriptorTable={3,ranges};param.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;D3D12_ROOT_SIGNATURE_DESC rs{};rs.NumParameters=1;rs.pParameters=&param;rs.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;ComPtr<ID3DBlob> blob,err,cs;ok(D3D12SerializeRootSignature(&rs,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&err),"root serialize");ComPtr<ID3D12RootSignature> root;ok(d->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)),"root");ComPtr<ID3DBlob> vs,psb;auto compile=[&](const char* entry,const char* target,ComPtr<ID3DBlob>& dst){err.Reset();HRESULT cr=D3DCompile(hlsl,strlen(hlsl),"video",nullptr,nullptr,entry,target,D3DCOMPILE_ENABLE_STRICTNESS,0,&dst,&err);if(FAILED(cr)&&err)fprintf(stderr,"%s\\n",(char*)err->GetBufferPointer());ok(cr,"shader compile");};compile("vs","vs_5_0",vs);compile("ps","ps_5_0",psb);
 D3D12_GRAPHICS_PIPELINE_STATE_DESC ps{};ps.pRootSignature=root.Get();ps.VS={vs->GetBufferPointer(),vs->GetBufferSize()};ps.PS={psb->GetBufferPointer(),psb->GetBufferSize()};ps.SampleMask=UINT_MAX;ps.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;ps.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;ps.RasterizerState.DepthClipEnable=TRUE;auto& blend=ps.BlendState.RenderTarget[0];blend.SrcBlend=D3D12_BLEND_ONE;blend.DestBlend=D3D12_BLEND_ZERO;blend.BlendOp=D3D12_BLEND_OP_ADD;blend.SrcBlendAlpha=D3D12_BLEND_ONE;blend.DestBlendAlpha=D3D12_BLEND_ZERO;blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;blend.LogicOp=D3D12_LOGIC_OP_NOOP;blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;ps.DepthStencilState.DepthEnable=FALSE;ps.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;ps.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_ALWAYS;ps.DepthStencilState.StencilEnable=FALSE;ps.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;ps.NumRenderTargets=1;ps.RTVFormats[0]=od.Format;ps.SampleDesc.Count=1;ComPtr<ID3D12PipelineState> pipeline;ok(d->CreateGraphicsPipelineState(&ps,IID_PPV_ARGS(&pipeline)),"graphics pipeline");
 D3D12_DESCRIPTOR_HEAP_DESC rd{};rd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;rd.NumDescriptors=1;ComPtr<ID3D12DescriptorHeap> rtvheap;ok(d->CreateDescriptorHeap(&rd,IID_PPV_ARGS(&rtvheap)),"rtv heap");auto rtv=rtvheap->GetCPUDescriptorHandleForHeapStart();d->CreateRenderTargetView(out.Get(),nullptr,rtv);
  WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"IndependentVideoProbe";RegisterClassW(&wc);HWND win=CreateWindowW(wc.lpszClassName,L"Native D3D12 video integration probe",WS_OVERLAPPEDWINDOW,100,100,800,480,nullptr,nullptr,wc.hInstance,nullptr);require(win,"window");ShowWindow(win,SW_SHOW);
 DXGI_SWAP_CHAIN_DESC1 sd{};sd.Width=w;sd.Height=h;sd.Format=od.Format;sd.SampleDesc.Count=1;sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.BufferCount=2;sd.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;ComPtr<IDXGISwapChain1> sc1;ok(fac->CreateSwapChainForHwnd(q.Get(),win,&sd,nullptr,nullptr,&sc1),"swapchain");ComPtr<IDXGISwapChain3> sc;ok(sc1.As(&sc),"swapchain3");
 D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 total=0;d->GetCopyableFootprints(&od,0,1,0,&fp,nullptr,nullptr,&total);auto rb=alloc(d.Get(),desc(total,1,DXGI_FORMAT_UNKNOWN),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);ComPtr<ID3D12Fence> fence;ok(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);require(event,"event");
 uint64_t compared=0,different=0,prev=0;unsigned changed=0,maxerr=0;uint64_t nonblack=0;
 for(unsigned k=0;k<12;k++){if(k){require((frame_step==1?NativeBinkNextFrame(dec,&frame):NativeBinkSeekFrame(dec,k*frame_step,&frame))==1,"next/seek decode");ok(a->Reset(),"reset allocator");ok(l->Reset(a.Get(),nullptr),"reset list");trans(l.Get(),out.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);}
 auto& planes=banks[k%3];UINT table_base=4+16*(k%3);
 // One intentional null binding, then rebind real textures. Fence completes before all descriptor reuse.
 bool null_y=k==0;for(int i=0;i<3;i++){auto& p=planes[i];require(NativeBinkCopyPlane(dec,i,p.data.data(),p.w,p.data.size())>=0,"copy decoded plane");upload(l.Get(),p,k<3);}write_table(planes,table_base,null_y);
 ID3D12DescriptorHeap* heaps[]={heap.Get()};l->SetDescriptorHeaps(1,heaps);l->SetGraphicsRootSignature(root.Get());l->SetPipelineState(pipeline.Get());auto gpu=heap->GetGPUDescriptorHandleForHeapStart();gpu.ptr+=(UINT64)table_base*step;l->SetGraphicsRootDescriptorTable(0,gpu);D3D12_VIEWPORT vp{0,0,(float)w,(float)h,0,1};D3D12_RECT rect{0,0,(LONG)w,(LONG)h};l->RSSetViewports(1,&vp);l->RSSetScissorRects(1,&rect);l->OMSetRenderTargets(1,&rtv,FALSE,nullptr);l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);const float clear[4]={0,0,0,1};l->ClearRenderTargetView(rtv,clear,0,nullptr);l->DrawInstanced(3,1,0,0);
 trans(l.Get(),out.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);ComPtr<ID3D12Resource> back;ok(sc->GetBuffer(sc->GetCurrentBackBufferIndex(),IID_PPV_ARGS(&back)),"backbuffer");trans(l.Get(),back.Get(),D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_DEST);l->CopyResource(back.Get(),out.Get());trans(l.Get(),back.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
 D3D12_TEXTURE_COPY_LOCATION from{},to{};from.pResource=back.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;to.pResource=rb.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;to.PlacedFootprint=fp;l->CopyTextureRegion(&to,0,0,0,&from,nullptr);trans(l.Get(),back.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_PRESENT);
 ok(l->Close(),"close");ID3D12CommandList* lists[]={l.Get()};q->ExecuteCommandLists(1,lists);ok(sc->Present(0,0),"present");ok(q->Signal(fence.Get(),k+1),"signal");ok(fence->SetEventOnCompletion(k+1,event),"fence event");require(WaitForSingleObject(event,10000)==WAIT_OBJECT_0,"GPU wait");ok(d->GetDeviceRemovedReason(),"device status");
 void* m=nullptr;D3D12_RANGE range{0,(SIZE_T)total},none{};ok(rb->Map(0,&range,&m),"readback");uint64_t hash=1469598103934665603ull,lit=0;FILE* ppm=nullptr;if(k==0||k==5||k==11){char name[64];sprintf(name,"graphics-frame-%03u.ppm",k*frame_step);ppm=fopen(name,"wb");require(ppm,"frame output");fprintf(ppm,"P6\n%u %u\n255\n",w,h);}
 for(UINT y=0;y<h;y++)for(UINT x=0;x<w;x++){auto px=(uint8_t*)m+fp.Offset+y*fp.Footprint.RowPitch+x*4;auto& c=planes[1];size_t ci=(size_t)(y*c.h/h)*c.w+x*c.w/w;double yy=null_y?0.0:planes[0].data[(size_t)y*w+x]/255.0,uu=c.data[ci]/255.0-.5,vv=planes[2].data[ci]/255.0-.5;double ref[]={yy+1.402*vv,yy-.344136*uu-.714136*vv,yy+1.772*uu};for(int j=0;j<3;j++){unsigned e=(unsigned)abs((int)px[j]-(int)lround(std::clamp(ref[j],0.0,1.0)*255));maxerr=std::max(maxerr,e);different+=e>1;compared++;hash=(hash^px[j])*1099511628211ull;}require(px[3]==255,"alpha");lit+=(px[0]||px[1]||px[2]);if(ppm)fwrite(px,1,3,ppm);}
 if(ppm)fclose(ppm);rb->Unmap(0,&none);nonblack+=lit;if(k&&hash!=prev)changed++;prev=hash;printf("frame %u bank=%u table_base=%u null_y=%u nonblack=%llu hash=%016llx\n",k*frame_step,k%3,table_base,(unsigned)null_y,(unsigned long long)lit,(unsigned long long)hash);fflush(stdout);
 MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}Sleep(80);
 }
 printf("pixels channels=%llu differences>1=%llu max_error=%u changed=%u nonblack=%llu audio_samples=%llu audio_rate=%d channels=%d\n",(unsigned long long)compared,(unsigned long long)different,maxerr,changed,(unsigned long long)nonblack,(unsigned long long)snd.samples,snd.rate,snd.channels);
 require(different==0&&nonblack>0&&changed>0&&snd.finite,"pixel comparison and frame changes");if(tracks>0)require(snd.samples>0,"audio callback");
 ComPtr<ID3D12InfoQueue> iq;if(SUCCEEDED(d.As(&iq))){unsigned errors=0;for(UINT64 i=0;i<iq->GetNumStoredMessages();i++){SIZE_T len=0;if(FAILED(iq->GetMessage(i,nullptr,&len)))continue;std::vector<uint8_t> buf(len);auto m=(D3D12_MESSAGE*)buf.data();if(SUCCEEDED(iq->GetMessage(i,m,&len))&&(m->Severity==D3D12_MESSAGE_SEVERITY_ERROR||m->Severity==D3D12_MESSAGE_SEVERITY_CORRUPTION)){errors++;fprintf(stderr,"D3D12: %s\n",m->pDescription);}}printf("D3D12 debug errors: %u\n",errors);require(!errors,"debug errors");}else puts("D3D12 debug message queue unavailable");
 CloseHandle(event);DestroyWindow(win);NativeBinkClose(dec);fclose(f);puts("PASS fullscreen triangle draw, sparse pixel shader SRV table, null SRV and rebind, rotating textures, fence completion, and backbuffer pixel comparison");return 0;
 }catch(const std::exception& e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
