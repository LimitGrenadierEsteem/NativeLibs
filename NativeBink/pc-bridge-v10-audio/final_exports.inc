API uint32_t BinkGetKeyFrame(Playback* p,uint32_t frame,int mode) noexcept {
 if(!p||!frame||mode<0||mode>2)return 0;
 drain(p);std::lock_guard<std::mutex> g(p->lock);
 int64_t index=-1;
 if(NativeBinkGetKeyFrame(p->decoder,frame-1,mode,&index)<0||index<0||index>=UINT32_MAX)return 0;
 return static_cast<uint32_t>(index+1);
}
// Development selector 0x50430001 returns only the explicitly sized PC info.
// Unknown retail selectors are rejected; never write into an unknown layout.
struct PcPlatformInfo {uint32_t size,processors;uint64_t timer_frequency;};
API int BinkGetPlatformInfo(int selector,PcPlatformInfo* out) noexcept {
 if(title_mode()&&selector>=0x400&&selector<=0x407){
  if(!out)return 0;auto& w=workers();std::lock_guard<std::mutex> g(w.lock);
  auto it=w.entries.find(selector-0x400);if(it==w.entries.end())return 0;
  uint64_t id=it->second->thread_id;
  return id&&safe_write(out,&id,sizeof(id))?1:0;
 }
 if(selector!=0x50430001||!out||out->size!=sizeof(PcPlatformInfo))return 0;
 LARGE_INTEGER frequency{};
 if(!QueryPerformanceFrequency(&frequency))return 0;
 out->processors=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
 out->timer_frequency=static_cast<uint64_t>(frequency.QuadPart);return 1;
}
// Hooks cover bridge handle allocations, not third-party codec internals.
API void BinkSetMemory(PcAlloc alloc,PcFree free) noexcept {
 std::lock_guard<std::mutex> g(config_lock);
 config.alloc=alloc&&free?alloc:nullptr;config.free=alloc&&free?free:nullptr;
}
API void BinkSetOSFileCallbacks(PcFileOpen open,NBRead read,NBSeek seek,PcFileClose close) noexcept {
 std::lock_guard<std::mutex> g(config_lock);
 bool valid=open&&read&&seek&&close;
 config.open=valid?open:nullptr;config.read=valid?read:nullptr;
 config.seek=valid?seek:nullptr;config.close=valid?close:nullptr;
}
// PC sink receives actual decoded interleaved float PCM, not a retail
// BINKSNDSYSOPEN callback. The caller owns the sink context and must not
// reenter a decoder from inside its callback.
API int BinkSetSoundSystem(NBAudioSink sink,void* context) noexcept {
 std::lock_guard<std::mutex> g(config_lock);
 config.sink=sink;config.sink_context=sink?context:nullptr;return 1;
}
API void BinkSetVolume(Playback* p,uint32_t track,int volume) noexcept {
 if(!p)return;drain(p);std::lock_guard<std::mutex> g(p->lock);
 if(track!=0||volume<0||volume>131072){p->status=-EINVAL;return;}
 int rc=NativeBinkSetAudioGain(p->decoder,static_cast<float>(volume)/32768.0f);
 if(rc<0)p->status=rc;
}
