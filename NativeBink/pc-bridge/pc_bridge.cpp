// Independent PC playback bridge. Not an assertion of the retail Bink ABI.
#include "native_bink.h"
#include <windows.h>
#include <chrono>
#include <mutex>
#include <memory>
#include <cstdint>
#include <cerrno>
#include <new>
#define API extern "C" __declspec(dllexport)
using Clock=std::chrono::steady_clock;
struct Playback {
 std::mutex lock;
 NativeBinkDecoder* decoder=nullptr;
 NativeBinkInfo info{};
 NativeBinkFrame frame{};
 int64_t wanted=0, decoded=-1;
 int status=0;
 bool paused=false;
 Clock::time_point due=Clock::now(), paused_at{};
 ~Playback(){NativeBinkClose(decoder);}
};
static Clock::duration interval(const Playback& p){
 return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>((double)p.info.fps_den/p.info.fps_num));
}
API int PcBinkOpenCallbacks(NBRead read,NBSeek seek,void* context,Playback** out) noexcept {
 if(!out)return -EINVAL;*out=nullptr;
 try {
  auto p=std::make_unique<Playback>();
  int rc=NativeBinkOpen(read,seek,context,&p->decoder);
  if(rc<0)return rc;
  rc=NativeBinkGetInfo(p->decoder,&p->info);
  if(rc<0)return rc;
  if(!p->info.width||!p->info.height||p->info.fps_num<=0||p->info.fps_den<=0)return -EINVAL;
  *out=p.release();return 0;
 } catch(...){return -ENOMEM;}
}
API void BinkClose(Playback* p) noexcept {delete p;}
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
 p->status=rc;p->decoded=rc==1?p->wanted:-2;return rc;
}
API void BinkNextFrame(Playback* p) noexcept {
 if(!p)return;std::lock_guard<std::mutex> guard(p->lock);
 if(p->wanted<INT64_MAX){++p->wanted;p->due+=interval(*p);}
}
// Bink's public frame numbering is one-based. Flags remain unimplemented;
// this PC bridge accepts zero only and reports rejection via PcBinkStatus.
API void BinkGoto(Playback* p,uint32_t frame,int flags) noexcept {
 if(!p)return;std::lock_guard<std::mutex> guard(p->lock);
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
