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
struct Playback {
 std::mutex lock;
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
 ~Playback(){NativeBinkClose(decoder);if(owned_file)fclose(owned_file);if(external_file&&external_close)external_close(external_file);}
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
API int BinkDoFrame(Playback* p) noexcept {
 if(!p)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);
 if(p->decoded==p->wanted&&p->status==1)return 1;
 if(p->info.frame_count>0&&p->wanted>=p->info.frame_count){p->decoded=-2;return p->status=0;}
 int rc=(p->decoded>=-1&&p->wanted==p->decoded+1&&p->status>=0)
  ?NativeBinkNextFrame(p->decoder,&p->frame)
  :NativeBinkSeekFrame(p->decoder,p->wanted,&p->frame);
 p->status=rc;p->decoded=rc==1?p->wanted:-2;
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
 if(p->wanted<INT64_MAX){++p->wanted;p->due+=interval(*p);if(p->loop&&p->info.frame_count>0&&p->wanted>=p->info.frame_count)p->wanted=0;}
}
// Bink's public frame numbering is one-based. Flags remain unimplemented;
// this PC bridge accepts zero only and reports rejection via PcBinkStatus.
API void BinkGoto(Playback* p,uint32_t frame,int flags) noexcept {
 if(!p)return;drain(p);std::lock_guard<std::mutex> guard(p->lock);
 if(!frame||flags||(p->info.frame_count>0&&frame>(uint64_t)p->info.frame_count)){p->status=-EINVAL;return;}
 p->wanted=(int64_t)frame-1;p->due=Clock::now();if(p->paused)p->paused_at=p->due;
}
API int BinkPause(Playback* p,int pause) noexcept {
 if(!p)return 0;std::lock_guard<std::mutex> guard(p->lock);int was=p->paused;
 if(pause&&!p->paused){p->paused=true;p->paused_at=Clock::now();}
 else if(!pause&&p->paused){p->due+=Clock::now()-p->paused_at;p->paused=false;}
 return was;
}
API int BinkWait(Playback* p) noexcept {
 if(!p)return 0;std::lock_guard<std::mutex> guard(p->lock);return p->paused||Clock::now()<p->due;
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
 if(flags!=0x04104448u)return -ENOTSUP;
 uint64_t extent=0;if(!movie_extent(data,supplied,extent))return -EINVAL;
 uint8_t opt[40]{};if(!safe_read(options,opt,sizeof(opt)))return -EINVAL;
 uint32_t count=le32(opt+28);if(count>256)return -EINVAL;
 uint64_t ids=0;memcpy(&ids,opt+32,8);
 uint32_t track=0;
 if(count&&(!ids||!safe_read((void*)(uintptr_t)ids,&track,sizeof(track))))return -EINVAL;
 *out={extent,flags,count,track};return 0;
}

#include "extensions.inc"

#include "final_exports.inc"
