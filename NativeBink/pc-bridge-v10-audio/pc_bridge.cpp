// Independent PC playback bridge. Not an assertion of the retail Bink ABI.
#include "native_bink.h"
#include <windows.h>
#include <chrono>
#include <mutex>
#include <memory>
#include <cstdint>
#include <cerrno>
#include <new>
#include <cstdio>
#include <condition_variable>
#include <thread>
#include <map>
#include <vector>
#include <cstring>
#include <limits>
#include <atomic>
#include "audio_output.h"
#define API extern "C" __declspec(dllexport)
using Clock=std::chrono::steady_clock;
struct PcPlane { uint8_t* data; int stride; int rows; uint64_t capacity; };
struct PcFrameBuffers { uint32_t size; uint32_t count; PcPlane planes[4]; };
struct PcOpenOptions { uint32_t size; NBRead read; NBSeek seek; void* context; };
using PcAlloc=void*(*)(size_t);
using PcFree=void(*)(void*);
using PcFileOpen=void*(*)(const char*);
using PcFileClose=void(*)(void*);
struct Config {
 PcAlloc alloc=nullptr;PcFree free=nullptr;
 PcFileOpen open=nullptr;NBRead read=nullptr;NBSeek seek=nullptr;PcFileClose close=nullptr;
 NBAudioSink sink=nullptr;void* sink_context=nullptr;
};
static std::mutex config_lock;
static Config config;
static Config snapshot_config(){std::lock_guard<std::mutex> g(config_lock);return config;}
// Observed Windows x64 title-facing prefix, separate from decoder state.
struct TitlePlane { uint8_t* data; uint32_t allocate,pitch; };
struct TitleFrameBuffers {
 uint32_t total,ywidth,yheight,cwidth,cheight,frame_num;
 TitlePlane frames[3][5];
};
static_assert(sizeof(TitlePlane)==16 && sizeof(TitleFrameBuffers)==264);
static bool title_mode(){static bool v=GetEnvironmentVariableA("ASTERIA_BINK_TITLE_ABI",nullptr,0)>0;return v;}
static void trace(const char* s,int rc=0){if(title_mode()){fprintf(stderr,"[native-bink-v9] %s rc=%d\n",s,rc);fflush(stderr);}}
struct Playback {
 // The title reads 16 float color coefficients at byte offset 0x60.
 uint32_t title_public[40]{};
 unsigned trace_decode=0,trace_next=0,trace_skip=0,trace_wait=0,trace_async=0;
 bool title_abi=false;
 TitleFrameBuffers title_buffers{};
 TitleFrameBuffers* title_registered=nullptr;
 uint32_t title_slot=0;
 int64_t title_copied=-1;
 std::mutex lock;
 PcMovieAudio audio;
 NativeBinkDecoder* decoder=nullptr;
 NativeBinkInfo info{};
 NativeBinkFrame frame{};
 int64_t wanted=0, decoded=-1;
 int status=0;
 bool paused=false, loop=false;
 FILE* owned_file=nullptr;
 void* external_file=nullptr;
 PcFileClose external_close=nullptr;
 PcFree release=nullptr;
 PcFrameBuffers buffers{};
 std::mutex pending_lock;
 std::condition_variable pending_cv;
 bool pending=false;
 int async_result=0;
 Clock::time_point due=Clock::now(), paused_at{};
 ~Playback(){if(audio.submitted||audio.failed)fprintf(stderr,"[native-bink-audio] close submitted=%llu played=%llu dropped=%llu failed=%d peak_pcm=%u\n",(unsigned long long)audio.submitted,(unsigned long long)audio.played(),(unsigned long long)audio.dropped,int(audio.failed),audio.peak_pcm);NativeBinkClose(decoder);if(owned_file)fclose(owned_file);if(external_file&&external_close)external_close(external_file);}
};
static void destroy(Playback* p) noexcept {
 if(!p)return;auto release=p->release;
 if(release){p->~Playback();release(p);}else delete p;
}
struct Destroy {void operator()(Playback* p)const noexcept{destroy(p);}};
static Clock::duration interval(const Playback& p){
 return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>((double)p.info.fps_den/p.info.fps_num));
}
API int PcBinkOpenCallbacks(NBRead read,NBSeek seek,void* context,Playback** out) noexcept {
 if(!out)return -EINVAL;*out=nullptr;
 try {
  Config cfg=snapshot_config();
  if(title_mode())cfg={}; // do not invoke incompatible console callback signatures
  std::unique_ptr<Playback,Destroy> p;
  if(cfg.alloc){
   void* mem=cfg.alloc(sizeof(Playback));if(!mem)return -ENOMEM;
   if(reinterpret_cast<uintptr_t>(mem)%alignof(Playback)){cfg.free(mem);return -EINVAL;}
   try{p.reset(new(mem) Playback);p->release=cfg.free;}catch(...){cfg.free(mem);return -ENOMEM;}
  }else p.reset(new Playback);
  int rc=NativeBinkOpen(read,seek,context,&p->decoder);
  if(rc<0)return rc;
  rc=NativeBinkGetInfo(p->decoder,&p->info);
  if(rc<0)return rc;
  if(!p->info.width||!p->info.height||p->info.fps_num<=0||p->info.fps_den<=0)return -EINVAL;
  if(cfg.sink&&NativeBinkAudioTrackCount(p->decoder)>0){
   rc=NativeBinkSetAudioSink(p->decoder,0,cfg.sink,cfg.sink_context);if(rc<0)return rc;
  }
  *out=p.release();return 0;
 } catch(...){return -ENOMEM;}
}
static void drain(Playback* p) {
 std::unique_lock<std::mutex> lock(p->pending_lock);
 p->pending_cv.wait(lock,[&]{return !p->pending;});
}
API void BinkClose(Playback* p) noexcept {if(p){drain(p);destroy(p);}}
API int PcBinkGetInfo(Playback* p,NativeBinkInfo* out) noexcept {
 if(!p||!out)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);*out=p->info;return 0;
}
// This development ABI returns 1 decoded, 0 end, or a negative error.
// Repeated DoFrame must not advance the requested frame.
static int copy_title_planes(Playback* p);
API int BinkDoFrame(Playback* p) noexcept {
 if(!p)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);
 if(p->title_abi&&p->trace_decode++<8)fprintf(stderr,"[native-bink-v9] decode handle=%p wanted=%lld decoded=%lld registered=%d\n",(void*)p,(long long)p->wanted,(long long)p->decoded,p->title_registered!=nullptr);
 if(p->decoded==p->wanted&&p->status==1){if(p->title_abi){p->title_public[4]=(uint32_t)(p->wanted+1);return copy_title_planes(p);}return 1;}
 if(p->info.frame_count>0&&p->wanted>=p->info.frame_count){p->decoded=-2;return p->status=0;}
 int rc=(p->decoded>=-1&&p->wanted==p->decoded+1&&p->status>=0)
  ?NativeBinkNextFrame(p->decoder,&p->frame)
  :NativeBinkSeekFrame(p->decoder,p->wanted,&p->frame);
 p->status=rc;p->decoded=rc==1?p->wanted:-2;
 if(p->title_abi){
  if(rc==1){p->title_public[4]=(uint32_t)(p->wanted+1);return copy_title_planes(p);}
  if(rc<0){p->title_public[7]=1;trace("decode",rc);}
  return rc;
 }
 if(rc==1 && p->buffers.count){
  for(unsigned i=0;i<p->buffers.count;++i){
   auto& b=p->buffers.planes[i];
   int bytes=0,rows=0;
   int result=NativeBinkGetPlaneInfo(p->decoder,i,&bytes,&rows);
   if(result<0||rows>b.rows||!b.data||b.stride<bytes||
      (uint64_t)(rows-1)*(uint64_t)b.stride+(uint64_t)bytes>b.capacity){
     p->status=-EINVAL;return p->status;
   }
  }
  for(unsigned i=0;i<p->buffers.count;++i){
   auto& b=p->buffers.planes[i];
   int result=NativeBinkCopyPlane(p->decoder,i,b.data,b.stride,b.capacity);
   if(result<0){p->status=result;return result;}
  }
 }
 return rc;
}
API void BinkNextFrame(Playback* p) noexcept {
 if(!p)return;drain(p);std::lock_guard<std::mutex> guard(p->lock);
 if(p->wanted<INT64_MAX){++p->wanted;p->due+=interval(*p);if(p->loop&&p->info.frame_count>0&&p->wanted>=p->info.frame_count){p->audio.flush();p->wanted=0;}}
 if(p->title_abi){p->title_public[3]=(uint32_t)(p->wanted+1);if(p->trace_next++<8)fprintf(stderr,"[native-bink-v9] next handle=%p wanted=%lld\n",(void*)p,(long long)p->wanted);}
}
// Bink's public frame numbering is one-based. Flags remain unimplemented;
// this PC bridge accepts zero only and reports rejection via PcBinkStatus.
API void BinkGoto(Playback* p,uint32_t frame,int flags) noexcept {
 if(!p)return;drain(p);std::lock_guard<std::mutex> guard(p->lock);
 if(!frame||flags||(p->info.frame_count>0&&frame>(uint64_t)p->info.frame_count)){p->status=-EINVAL;return;}
 p->audio.flush();p->wanted=(int64_t)frame-1;p->due=Clock::now();if(p->paused)p->paused_at=p->due;
 if(p->title_abi){p->title_public[3]=frame;p->title_copied=-1;}
}
API int BinkPause(Playback* p,int pause) noexcept {
 if(!p)return 0;std::lock_guard<std::mutex> guard(p->lock);int was=p->paused;
 if(pause&&!p->paused){p->paused=true;p->paused_at=Clock::now();}
 else if(!pause&&p->paused){p->due+=Clock::now()-p->paused_at;p->paused=false;}
 p->audio.pause(p->paused);
 return was;
}
API int BinkWait(Playback* p) noexcept {
 if(!p)return 0;std::lock_guard<std::mutex> guard(p->lock);int wait=p->paused||Clock::now()<p->due;if(p->title_abi&&p->trace_wait++<4)fprintf(stderr,"[native-bink-v9] wait handle=%p result=%d paused=%d\n",(void*)p,wait,p->paused);return wait;
}
API int PcBinkStatus(Playback* p) noexcept {
 if(!p)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);return p->status;
}
API int PcBinkCopyFrame(Playback* p,uint8_t* out,int capacity) noexcept {
 if(!p)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);
 if(p->status!=1||p->decoded!=p->wanted)return -EINVAL;
 return NativeBinkCopyFrame(p->decoder,out,capacity);
}
API int PcBinkGetFrame(Playback* p,NativeBinkFrame* out) noexcept {
 if(!p||!out)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);
 if(p->status!=1||p->decoded!=p->wanted)return -EINVAL;
 *out=p->frame;return 0;
}
API int PcBinkCopyPlane(Playback* p,int plane,uint8_t* out,int stride,uint64_t capacity) noexcept {
 if(!p)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);
 if(p->status!=1||p->decoded!=p->wanted)return -EINVAL;
 return NativeBinkCopyPlane(p->decoder,plane,out,stride,capacity);
}

// A retained, bounded view into a caller-owned memory movie. Reads use
// ReadProcessMemory so a stale/unreadable source fails rather than faults.
struct MemoryMovie {
 const uint8_t* bytes; uint64_t size,pos=0;
};
static bool safe_read(const void* ptr,void* dst,size_t n) noexcept {
 SIZE_T got=0;
 return ptr&&dst&&n&&ReadProcessMemory(GetCurrentProcess(),ptr,dst,n,&got)&&got==n;
}
static int movie_read(void* context,uint8_t* dst,int count){
 auto& m=*static_cast<MemoryMovie*>(context);
 if(count<0||!dst||m.pos>m.size)return -EINVAL;
 auto n=(size_t)((uint64_t)count<m.size-m.pos?(uint64_t)count:m.size-m.pos);
 if(!n)return 0;
 if(!safe_read(m.bytes+m.pos,dst,n))return -EIO;
 m.pos+=n;return (int)n;
}
static int64_t movie_seek(void* context,int64_t offset,int whence){
 auto& m=*static_cast<MemoryMovie*>(context);
 if(whence==0x10000)return (int64_t)m.size;
 int64_t base=whence==SEEK_SET?0:whence==SEEK_CUR?(int64_t)m.pos:whence==SEEK_END?(int64_t)m.size:-1;
 if(base<0||offset< -base||offset>(int64_t)m.size-base)return -EINVAL;
 m.pos=(uint64_t)(base+offset);return (int64_t)m.pos;
}
static void movie_close(void* context){delete static_cast<MemoryMovie*>(context);}
static uint32_t le32(const uint8_t* b){return uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16)|(uint32_t(b[3])<<24);}
static bool movie_extent(const void* data,uint64_t supplied,uint64_t& extent) noexcept {
 uint8_t h[44]{};
 if(supplied<sizeof(h)||!safe_read(data,h,sizeof(h)))return false;
 // BIK/KB2 file-size field excludes the first eight bytes.
 if(memcmp(h,"KB2",3)&&memcmp(h,"BIK",3))return false;
 extent=(uint64_t)le32(h+4)+8;
 uint32_t frames=le32(h+8),width=le32(h+20),height=le32(h+24);
 if(extent<44||extent>supplied||extent>512ull*1024*1024||
    !frames||frames>1000000||!width||!height||width>7680||height>4320||
    !le32(h+28)||!le32(h+32))return false;
 return reinterpret_cast<uintptr_t>(data)<=UINTPTR_MAX-extent;
}
// Explicit PC API; the caller retains readable source bytes until close.
// This is NOT the final retail BINK public-object ABI.
API int PcBinkOpenMemory(const void* data,uint64_t supplied,Playback** out) noexcept {
 if(!out)return -EINVAL;*out=nullptr;
 uint64_t extent=0;
 if(!movie_extent(data,supplied,extent))return -EINVAL;
 try {
  auto m=std::make_unique<MemoryMovie>();m->bytes=(const uint8_t*)data;m->size=extent;
  Playback* p=nullptr;
  int rc=PcBinkOpenCallbacks(movie_read,movie_seek,m.get(),&p);
  if(rc<0)return rc;
  p->external_file=m.release();p->external_close=movie_close;*out=p;return 0;
 }catch(...){return -ENOMEM;}
}
// Capture-specific opening metadata: flag 26 selects memory input;
// flag 14 reads selected track count at +0x1c and track IDs at +0x20.
// Do not claim flags or audio behavior beyond the tested PC subset.
struct ScarlettMemoryInfo {uint64_t file_bytes;uint32_t flags,track_count,first_track_id;};
API int PcBinkInspectScarlettMemory(const void* data,uint64_t supplied,const void* options,
    uint32_t flags,ScarlettMemoryInfo* out) noexcept {
 if(!out)return -EINVAL;*out={};
 if(flags!=0x04104448u && flags!=0x04104440u)return -ENOTSUP;
 uint64_t extent=0;if(!movie_extent(data,supplied,extent))return -EINVAL;
 uint8_t opt[40]{};if(!safe_read(options,opt,sizeof(opt)))return -EINVAL;
 uint32_t count=le32(opt+28);if(count>256)return -EINVAL;
 uint64_t ids=0;memcpy(&ids,opt+32,8);
 uint32_t track=0;
 if(count&&(!ids||!safe_read((void*)(uintptr_t)ids,&track,sizeof(track))))return -EINVAL;
 *out={extent,flags,count,track};return 0;
}

static bool safe_write(void* ptr,const void* src,size_t n) noexcept {
 SIZE_T got=0;return ptr&&src&&n&&WriteProcessMemory(GetCurrentProcess(),ptr,src,n,&got)&&got==n;
}
static bool writable_span(const void* ptr,size_t count){
 uintptr_t pos=(uintptr_t)ptr;if(!pos||!count||count>UINTPTR_MAX-pos)return false;
 uintptr_t end=pos+count;
 while(pos<end){MEMORY_BASIC_INFORMATION m{};if(!VirtualQuery((void*)pos,&m,sizeof(m))||m.State!=MEM_COMMIT||(m.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return false;
 DWORD prot=m.Protect&0xff;if(prot!=PAGE_READWRITE&&prot!=PAGE_WRITECOPY&&prot!=PAGE_EXECUTE_READWRITE&&prot!=PAGE_EXECUTE_WRITECOPY)return false;
 uintptr_t next=(uintptr_t)m.BaseAddress+m.RegionSize;if(next<=pos)return false;pos=next;
 }return true;
}
static constexpr int plane_map[5]={0,2,1,3,-1};
static int copy_title_planes(Playback* p){
 if(!p->title_registered||p->title_copied==p->decoded)return 1;
 auto& t=p->title_buffers;auto slot=p->title_slot;
 for(unsigned i=0;i<5;i++){auto& b=t.frames[slot][i];if(!b.allocate)continue;
  int row=0,rows=0;if(plane_map[i]<0||NativeBinkGetPlaneInfo(p->decoder,plane_map[i],&row,&rows)<0||row<=0||rows<=0||b.pitch<(uint32_t)row)return -EINVAL;
  uint64_t span=(uint64_t)(rows-1)*b.pitch+row;if(span>SIZE_MAX||!writable_span(b.data,(size_t)span)){trace("invalid registered plane",-EINVAL);return -EINVAL;}
 }
 for(unsigned i=0;i<5;i++){auto& b=t.frames[slot][i];if(!b.allocate)continue;
  int row=0,rows=0;NativeBinkGetPlaneInfo(p->decoder,plane_map[i],&row,&rows);
  int rc=NativeBinkCopyPlane(p->decoder,plane_map[i],b.data,b.pitch,(uint64_t)(rows-1)*b.pitch+row);if(rc<0)return rc;
  if(p->decoded<2){unsigned lo=255,hi=0;uint64_t sum=0,n=0;
   for(int y=0;y<rows;y+=16)for(int x=0;x<row;x+=16){unsigned v=b.data[(uint64_t)y*b.pitch+x];if(v<lo)lo=v;if(v>hi)hi=v;sum+=v;++n;}
   fprintf(stderr,"[native-bink-v9] plane handle=%p slot=%u index=%u map=%d dst=%p pitch=%u extent=%dx%d min=%u max=%u mean=%llu\n",(void*)p,slot,i,plane_map[i],b.data,b.pitch,row,rows,lo,hi,(unsigned long long)(sum/n));}
 }
 if(!safe_write((uint8_t*)p->title_registered+offsetof(TitleFrameBuffers,frame_num),&slot,sizeof(slot)))return -EIO;
 p->title_copied=p->decoded;p->title_slot=(slot+1)%t.total;
 if(p->decoded<2)trace("copied decoded frame",(int)p->decoded+1);
 return 1;
}
static uint32_t round_up(uint32_t n,uint32_t a){return (n+a-1)&~(a-1);}
static bool padded_dimensions(TitleFrameBuffers& t,uint32_t w,uint32_t h,uint32_t signature,uint32_t frames,uint32_t flags){
 if(!w||!h||w>7680||h>4320||!frames)return false;
 bool wide=(signature&0xffffff)==0x32424b &&
    strchr("fghijklmn",char(signature>>24))!=nullptr && (signature>>24)!=0 &&
    (signature>>24)!='l';
 t.ywidth=round_up(w,wide?32:8);t.yheight=round_up(h,wide?16:8);
 t.cwidth=wide?t.ywidth/2:round_up((w+1)/2,8);
 t.cheight=wide?t.yheight/2:round_up((h+1)/2,8);
 t.total=frames==1?1:((flags&8)?3:2);return true;
}
// Native YCbCr conversion constants in the observed title-facing order:
// Cr coefficients, Cb coefficients, bias, then luma multiplier.
static bool title_color_matrix(const void* movie,uint64_t size,uint32_t flags,float (&m)[16]){
 uint8_t h[44]{};if(size<44||!safe_read(movie,h,sizeof(h)))return false;
 const uint32_t f=le32(h+36),sig=le32(h);
 if(f&4){ // HDR metadata is not supported by the 8-bit decoder path.
  return false;
 }
 if(f&0x10000){
  int16_t q[12]{};if(size<68||!safe_read((const uint8_t*)movie+44,q,sizeof(q)))return false;
  for(unsigned i=0;i<4;++i)for(unsigned j=0;j<3;++j)m[i*4+j]=q[i*3+j]/4096.0f;
  return true;
 }
 const bool full=((flags|f)&0x10)!=0;
 const float cr=full?1.402f:1.595794677734375f;
 const float cg=full?-0.71414f:-0.8134765625f;
 const float bg=full?-0.34414f:-0.391448974609375f;
 const float cb=full?1.772f:2.017822265625f;
 const float y=full?1.0f:1.16412353515625f;
 const float c=128.0f/255.0f,black=full?0.0f:16.0f/255.0f;
 m[0]=cr;m[1]=cg;m[5]=bg;m[6]=cb;
 m[8]=-cr*c-y*black;m[9]=-(cg+bg)*c-y*black;m[10]=-cb*c-y*black;m[11]=1;
 m[12]=m[13]=m[14]=y;
 if(sig==0x664b4942u||sig==0x674b4942u){for(unsigned i=0;i<3;++i){float v=m[i];m[i]=m[4+i];m[4+i]=v;}}
 return true;
}
static bool initialize_title(Playback* p,uint32_t flags,uint32_t signature,const void* movie,uint64_t size,uint32_t tracks){
 if(!p||p->info.frame_count<=0||p->info.frame_count>UINT32_MAX)return false;
 p->title_abi=true;auto& h=p->title_public;
 h[0]=p->info.width;h[1]=p->info.height;h[2]=(uint32_t)p->info.frame_count;
 h[3]=1;h[4]=0;h[5]=p->info.fps_num;h[6]=p->info.fps_den;h[8]=flags;
 h[14]=0; // unknown title audio state: PC sink is separate
 if(tracks&&NativeBinkAudioTrackCount(p->decoder)>0){
  int rc=NativeBinkSetAudioSink(p->decoder,0,PcMovieAudio::sink,&p->audio);
  fprintf(stderr,"[native-bink-audio] decoder sink rc=%d\n",rc);
 }
 float color[16]{};
 if(!title_color_matrix(movie,size,flags,color)){trace("unsupported color metadata",-ENOTSUP);return false;}
 memcpy(h+24,color,sizeof(color));
 uint8_t header[44]{};safe_read(movie,header,sizeof(header));
 fprintf(stderr,"[native-bink-v9] color signature=%08x movie_flags=%08x matrix=%f,%f,%f,%f\n",signature,le32(header+36),color[0],color[1],color[12],color[13]);
 // Decode a frame to obtain actual plane sizes; no GPU buffers registered yet.
 if(BinkDoFrame(p)!=1)return false;
 auto& t=p->title_buffers;
 if(!padded_dimensions(t,p->info.width,p->info.height,signature,h[2],flags))return false;
 for(int i=0;i<5;i++){int row=0,rows=0;
  if(plane_map[i]<0||NativeBinkGetPlaneInfo(p->decoder,plane_map[i],&row,&rows)<0||row<=0||rows<=0)continue;
  const uint32_t maxw=(i==1||i==2)?t.cwidth:t.ywidth,maxh=(i==1||i==2)?t.cheight:t.yheight;
  if((uint32_t)row>maxw||(uint32_t)rows>maxh)return false;
  for(unsigned j=0;j<t.total;j++)t.frames[j][i].allocate=1;
 }
 if(title_mode())fprintf(stderr,"[native-bink-v9] metadata %u x %u padded Y=%u x %u C=%u x %u buffers=%u\n",h[0],h[1],t.ywidth,t.yheight,t.cwidth,t.cheight,t.total);
 h[4]=0;return t.frames[0][0].allocate&&t.frames[0][1].allocate&&t.frames[0][2].allocate;
}
API int PcBinkTitlePlaneDimensions(uint32_t w,uint32_t h,uint32_t signature,uint32_t frames,uint32_t flags,uint32_t* out) noexcept {
 if(!out)return -EINVAL;
 TitleFrameBuffers t{};if(!padded_dimensions(t,w,h,signature,frames,flags))return -EINVAL;
 uint32_t v[]={t.total,t.ywidth,t.yheight,t.cwidth,t.cheight};
 return safe_write(out,v,sizeof(v))?0:-EIO;
}
#include "extensions.inc"

#include "final_exports.inc"

API int PcBinkAudioStats(Playback* p,uint64_t* out) noexcept {
 if(!p||!out)return -EINVAL;
 drain(p);std::lock_guard<std::mutex> g(p->lock);
 p->audio.reap();
 uint64_t values[]={p->audio.submitted,p->audio.played(),p->audio.dropped,p->audio.failed?1ull:0ull};
 return safe_write(out,values,sizeof(values))?0:-EIO;
}
