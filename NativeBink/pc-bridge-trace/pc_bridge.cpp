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
#include <atomic>
#include <cstdlib>
#define TRACE_ENTRY() do { static std::atomic<unsigned> calls{0}; unsigned c=++calls; if(std::getenv("VICTORY_BINK_TRACE") && (c<=4 || (c&(c-1))==0)){fprintf(stderr,"[native-bink] %s call=%u\n",__func__,c);fflush(stderr);} } while(0)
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
API int PcBinkOpenCallbacks(NBRead read,NBSeek seek,void* context,Playback** out) noexcept { TRACE_ENTRY();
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
API void BinkClose(Playback* p) noexcept { TRACE_ENTRY();if(p){drain(p);destroy(p);}}
API int PcBinkGetInfo(Playback* p,NativeBinkInfo* out) noexcept { TRACE_ENTRY();
 if(!p||!out)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);*out=p->info;return 0;
}
// This development ABI returns 1 decoded, 0 end, or a negative error.
// Repeated DoFrame must not advance the requested frame.
API int BinkDoFrame(Playback* p) noexcept { TRACE_ENTRY();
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
API void BinkNextFrame(Playback* p) noexcept { TRACE_ENTRY();
 if(!p)return;drain(p);std::lock_guard<std::mutex> guard(p->lock);
 if(p->wanted<INT64_MAX){++p->wanted;p->due+=interval(*p);if(p->loop&&p->info.frame_count>0&&p->wanted>=p->info.frame_count)p->wanted=0;}
}
// Bink's public frame numbering is one-based. Flags remain unimplemented;
// this PC bridge accepts zero only and reports rejection via PcBinkStatus.
API void BinkGoto(Playback* p,uint32_t frame,int flags) noexcept { TRACE_ENTRY();
 if(!p)return;drain(p);std::lock_guard<std::mutex> guard(p->lock);
 if(!frame||flags||(p->info.frame_count>0&&frame>(uint64_t)p->info.frame_count)){p->status=-EINVAL;return;}
 p->wanted=(int64_t)frame-1;p->due=Clock::now();if(p->paused)p->paused_at=p->due;
}
API int BinkPause(Playback* p,int pause) noexcept { TRACE_ENTRY();
 if(!p)return 0;std::lock_guard<std::mutex> guard(p->lock);int was=p->paused;
 if(pause&&!p->paused){p->paused=true;p->paused_at=Clock::now();}
 else if(!pause&&p->paused){p->due+=Clock::now()-p->paused_at;p->paused=false;}
 return was;
}
API int BinkWait(Playback* p) noexcept { TRACE_ENTRY();
 if(!p)return 0;std::lock_guard<std::mutex> guard(p->lock);return p->paused||Clock::now()<p->due;
}
API int PcBinkStatus(Playback* p) noexcept { TRACE_ENTRY();
 if(!p)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);return p->status;
}
API int PcBinkCopyFrame(Playback* p,uint8_t* out,int capacity) noexcept { TRACE_ENTRY();
 if(!p)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);
 if(p->status!=1||p->decoded!=p->wanted)return -EINVAL;
 return NativeBinkCopyFrame(p->decoder,out,capacity);
}
API int PcBinkGetFrame(Playback* p,NativeBinkFrame* out) noexcept { TRACE_ENTRY();
 if(!p||!out)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);
 if(p->status!=1||p->decoded!=p->wanted)return -EINVAL;
 *out=p->frame;return 0;
}
API int PcBinkCopyPlane(Playback* p,int plane,uint8_t* out,int stride,uint64_t capacity) noexcept { TRACE_ENTRY();
 if(!p)return -EINVAL;std::lock_guard<std::mutex> guard(p->lock);
 if(p->status!=1||p->decoded!=p->wanted)return -EINVAL;
 return NativeBinkCopyPlane(p->decoder,plane,out,stride,capacity);
}

#include "extensions.inc"

#include "final_exports.inc"
