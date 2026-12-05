// PC-development contracts. These are not the retail Scarlett struct layouts.
static int file_read(void* p,uint8_t* b,int n){
 auto f=static_cast<FILE*>(p);size_t got=fread(b,1,n,f);return !got&&ferror(f)?-EIO:(int)got;
}
static int64_t file_seek(void* p,int64_t off,int whence){
 auto f=static_cast<FILE*>(p);
 if(whence==0x10000){auto pos=_ftelli64(f);if(pos<0||_fseeki64(f,0,SEEK_END))return -EIO;
 auto n=_ftelli64(f);return _fseeki64(f,pos,SEEK_SET)?-EIO:n;}
 if(whence!=SEEK_SET&&whence!=SEEK_CUR&&whence!=SEEK_END)return -EINVAL;
 return _fseeki64(f,off,whence)?-EIO:_ftelli64(f);
}
API Playback* BinkOpenWithOptions(const char* path,const PcOpenOptions* opt,uint32_t flags) noexcept {
 // Candidate: observed memory input only; public retail handle ABI is not yet validated.
 if(flags==0x04104448u || flags==0x04104440u){
  uint8_t h[44]{};
  if(!safe_read(path,h,sizeof(h)))return nullptr;
  uint64_t supplied=(uint64_t)le32(h+4)+8;
  ScarlettMemoryInfo info{};
  int inspected=PcBinkInspectScarlettMemory(path,supplied,opt,flags,&info);
  if(inspected<0 || info.track_count>1 || (info.track_count==1 && info.first_track_id!=0)){trace("memory options rejected",inspected<0?inspected:-ENOTSUP);return nullptr;}
  Playback* memory=nullptr;
  int rc=PcBinkOpenMemory(path,info.file_bytes,&memory);trace("memory open",rc);
  if(rc<0)return nullptr;
  if(title_mode()&&!initialize_title(memory,flags,le32(h),path,info.file_bytes,info.track_count)){BinkClose(memory);trace("title handle initialization",-EINVAL);return nullptr;}
  return memory;
 }
 if(flags){trace("unsupported open flags",(int)flags);return nullptr;}Playback* p=nullptr;
 if(opt){
  if(opt->size!=sizeof(PcOpenOptions)||!opt->read)return nullptr;
  return PcBinkOpenCallbacks(opt->read,opt->seek,opt->context,&p)==0?p:nullptr;
 }
 if(!path)return nullptr;
 Config cfg=snapshot_config();
 if(cfg.open){
  void* f=cfg.open(path);if(!f)return nullptr;
  if(PcBinkOpenCallbacks(cfg.read,cfg.seek,f,&p)!=0){cfg.close(f);return nullptr;}
  p->external_file=f;p->external_close=cfg.close;return p;
 }
 FILE* f=fopen(path,"rb");if(!f)return nullptr;
 if(PcBinkOpenCallbacks(file_read,file_seek,f,&p)!=0){fclose(f);return nullptr;}
 p->owned_file=f;return p;
}
API void BinkSetWillLoop(Playback* p,int loop) noexcept {
 if(!p)return;drain(p);std::lock_guard<std::mutex> guard(p->lock);p->loop=loop!=0;
}
API int BinkShouldSkip(Playback* p) noexcept {
 if(!p)return 0;std::lock_guard<std::mutex> guard(p->lock);
 int skip=!p->paused&&Clock::now()>=p->due+interval(*p);if(p->title_abi&&p->trace_skip++<4)fprintf(stderr,"[native-bink-v9] skip handle=%p result=%d\n",(void*)p,skip);return skip;
}
// Requires one decoded frame to establish actual codec plane dimensions.
API int BinkGetFrameBuffersInfo(Playback* p,PcFrameBuffers* out) noexcept {
 if(p&&p->title_abi){if(!out)return -EINVAL;drain(p);std::lock_guard<std::mutex> g(p->lock);
  bool ok=safe_write(out,&p->title_buffers,sizeof(p->title_buffers));trace("get title buffers",ok?0:-EIO);return ok?0:-EIO;}
 if(!p||!out||out->size!=sizeof(PcFrameBuffers))return -EINVAL;
 drain(p);std::lock_guard<std::mutex> guard(p->lock);
 if(p->status!=1||p->decoded!=p->wanted)return -EINVAL;
 PcFrameBuffers value{};value.size=sizeof(value);
 for(int i=0;i<4;++i){
  int stride=0,rows=0;if(NativeBinkGetPlaneInfo(p->decoder,i,&stride,&rows)<0)break;
  if(stride<=0||rows<=0)return -EINVAL;
  value.planes[i]={nullptr,stride,rows,(uint64_t)stride*rows};++value.count;
 }
 if(!value.count)return -EINVAL;*out=value;return 0;
}
API int BinkRegisterFrameBuffers(Playback* p,const PcFrameBuffers* in) noexcept {
 if(p&&p->title_abi){
  trace("register title buffers entered");
  if(!in)return -EINVAL;drain(p);std::lock_guard<std::mutex> g(p->lock);
  TitleFrameBuffers t{};if(!safe_read(in,&t,sizeof(t))||t.total!=p->title_buffers.total||t.ywidth!=p->title_buffers.ywidth||t.yheight!=p->title_buffers.yheight||t.cwidth!=p->title_buffers.cwidth||t.cheight!=p->title_buffers.cheight)return -EINVAL;
  for(unsigned j=0;j<t.total;j++)for(unsigned i=0;i<5;i++){
   if(t.frames[j][i].allocate!=p->title_buffers.frames[j][i].allocate)return -EINVAL;
   if(t.frames[j][i].allocate&&(!t.frames[j][i].data||!t.frames[j][i].pitch))return -EINVAL;
  }
  p->title_buffers=t;p->title_registered=(TitleFrameBuffers*)in;p->title_slot=0;p->title_copied=-1;
  p->due=Clock::now();if(p->paused)p->paused_at=p->due;
  int rc=p->decoded>=0?copy_title_planes(p):1;trace("register title buffers",rc);if(rc>=0)p->audio.start();return rc<0?rc:0;
 }
 if(!p||!in||in->size!=sizeof(PcFrameBuffers)||in->count>4)return -EINVAL;
 drain(p);std::lock_guard<std::mutex> guard(p->lock);
 if(!in->count){p->buffers={};return 0;}
 if(p->status!=1||p->decoded!=p->wanted)return -EINVAL;
 unsigned expected=0;
 for(int i=0;i<4;++i){int row=0,rows=0;if(NativeBinkGetPlaneInfo(p->decoder,i,&row,&rows)<0)break;++expected;}
 if(in->count!=expected)return -EINVAL;
 for(unsigned i=0;i<in->count;++i){
  int row=0,rows=0;const auto& b=in->planes[i];
  if(NativeBinkGetPlaneInfo(p->decoder,i,&row,&rows)<0||!b.data||b.stride<row||b.rows<rows||
      (uint64_t)(rows-1)*(uint64_t)b.stride+(uint64_t)row>b.capacity)return -EINVAL;
 }
 for(unsigned i=0;i<in->count;++i){
  const auto& b=in->planes[i];int rc=NativeBinkCopyPlane(p->decoder,i,b.data,b.stride,b.capacity);if(rc<0)return rc;
 }
 p->buffers=*in;return 0;
}
struct Worker {
 std::mutex lock,join_lock;
 std::condition_variable cv;
 bool stopping=false,busy=false;
 DWORD thread_id=0;
 Playback* job=nullptr;
 std::thread thread;
 void run(){
  {std::lock_guard<std::mutex> g(lock);thread_id=GetCurrentThreadId();cv.notify_all();}
  for(;;){
   Playback* p=nullptr;
   {std::unique_lock<std::mutex> g(lock);cv.wait(g,[&]{return stopping||job;});
    if(!job&&stopping)return;p=job;job=nullptr;}
   int rc=BinkDoFrame(p);
   {std::lock_guard<std::mutex> g(lock);busy=false;}
   {std::lock_guard<std::mutex> g(p->pending_lock);p->async_result=rc;p->pending=false;p->pending_cv.notify_all();}
  }
 }
 void stop(){std::lock_guard<std::mutex> g(lock);stopping=true;cv.notify_all();}
 void join(){std::lock_guard<std::mutex> g(join_lock);if(thread.joinable())thread.join();}
 ~Worker(){stop();join();}
};
// Explicit cleanup via BinkFreeGlobals outside DllMain. Do not run blocking
// static destructors under the Windows loader lock.
struct Workers {std::mutex lock;std::map<uint32_t,std::shared_ptr<Worker>> entries;};
static Workers& workers(){static auto* w=new Workers;return *w;}
API int BinkStartAsyncThread(int id,const void* options) noexcept {
 if(id<0||id>=64||options)return 0;
 try{
  auto& w=workers();std::lock_guard<std::mutex> g(w.lock);
  if(w.entries.count(id))return 0;
  auto p=std::make_shared<Worker>();p->thread=std::thread([ptr=p.get()]{ptr->run();});
  {std::unique_lock<std::mutex> g(p->lock);p->cv.wait(g,[&]{return p->thread_id!=0;});}
  w.entries.emplace(id,p);if(title_mode())fprintf(stderr,"[native-bink-v9] worker id=%d tid=%lu\n",id,(unsigned long)p->thread_id);return 1;
 }catch(...){return 0;}
}
API int BinkDoFrameAsyncMulti(Playback* p,const uint32_t* ids,int count) noexcept {
 if(!p||count<0||count>64||(!ids&&count))return 0;
 // Title can run with no available worker. Execute real synchronous decode
 // in that case, and expose its completion to the matching wait call.
 if(p->title_abi&&p->trace_async++<8)fprintf(stderr,"[native-bink-v9] async handle=%p workers=%d first=%u\n",(void*)p,count,count?ids[0]:0);
 auto& w=workers();std::unique_lock<std::mutex> list(w.lock);
 std::unique_lock<std::mutex> pending(p->pending_lock);
 if(p->pending)return 0;
 for(int i=0;i<count;++i){
  auto it=w.entries.find(ids[i]);if(it==w.entries.end())continue;
  auto& worker=*it->second;std::lock_guard<std::mutex> g(worker.lock);
  if(worker.stopping||worker.busy)continue;
  p->pending=true;worker.busy=true;worker.job=p;worker.cv.notify_one();return 1;
 }
 if(!p->title_abi)return 0;
 p->pending=true;pending.unlock();list.unlock();
 int rc=BinkDoFrame(p);
 pending.lock();p->async_result=rc;p->pending=false;p->pending_cv.notify_all();
 return rc==1;
}
// Development interface: timeout in milliseconds; negative waits indefinitely.
// Result 1 means a completed decode, 0 a timeout/no decoded frame, negative error.
API int BinkDoFrameAsyncWait(Playback* p,int timeout) noexcept {
 if(!p)return -EINVAL;
 std::unique_lock<std::mutex> g(p->pending_lock);
 if(timeout<0)p->pending_cv.wait(g,[&]{return !p->pending;});
 else if(!p->pending_cv.wait_for(g,std::chrono::milliseconds(timeout),[&]{return !p->pending;}))return 0;
 return p->async_result;
}
API int BinkRequestStopAsyncThreadsMulti(const uint32_t* ids,int count) noexcept {
 if(!ids||count<1||count>64)return 0;
 auto& w=workers();std::lock_guard<std::mutex> g(w.lock);int any=0;
 for(int i=0;i<count;++i){auto it=w.entries.find(ids[i]);if(it!=w.entries.end()){it->second->stop();any=1;}}
 return any;
}
API int BinkWaitStopAsyncThreadsMulti(const uint32_t* ids,int count) noexcept {
 if(!ids||count<1||count>64)return 0;
 int any=0;auto& w=workers();
 for(int i=0;i<count;++i){
  std::shared_ptr<Worker> worker;
  {std::lock_guard<std::mutex> g(w.lock);auto it=w.entries.find(ids[i]);if(it==w.entries.end())continue;worker=it->second;worker->stop();}
  worker->join();
  {std::lock_guard<std::mutex> g(w.lock);auto it=w.entries.find(ids[i]);if(it!=w.entries.end()&&it->second==worker)w.entries.erase(it);}
  any=1;
 }
 return any;
}
// Single/two-worker exports use the same native queue as the multi-worker
// API. Equal IDs submit one worker, distinct IDs submit two candidates.
API int BinkDoFrameAsync(Playback* p,uint32_t first,uint32_t second) noexcept {
 const uint32_t ids[]={first,second};
 return BinkDoFrameAsyncMulti(p,ids,first==second?1:2);
}
API int BinkRequestStopAsyncThread(uint32_t id) noexcept {
 return BinkRequestStopAsyncThreadsMulti(&id,1);
}
API int BinkWaitStopAsyncThread(uint32_t id) noexcept {
 return BinkWaitStopAsyncThreadsMulti(&id,1);
}
API void BinkFreeGlobals() noexcept {
 auto& w=workers();
 std::map<uint32_t,std::shared_ptr<Worker>> retired;
 {std::lock_guard<std::mutex> g(w.lock);retired.swap(w.entries);for(auto& kv:retired)kv.second->stop();}
 for(auto& kv:retired)kv.second->join();
 std::lock_guard<std::mutex> g(config_lock);config={};
}
