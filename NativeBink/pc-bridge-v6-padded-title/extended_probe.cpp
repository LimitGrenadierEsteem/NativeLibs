#define main base_probe_main
#include "probe.cpp"
#undef main
#include <chrono>
#include <thread>
struct PcPlane {uint8_t* data;int stride;int rows;uint64_t capacity;};
struct PcFrameBuffers {uint32_t size,count;PcPlane planes[4];};
API Playback* BinkOpenWithOptions(const char*,const void*,uint32_t);
API void BinkSetWillLoop(Playback*,int);
API int BinkShouldSkip(Playback*);
API int BinkGetFrameBuffersInfo(Playback*,PcFrameBuffers*);
API int BinkRegisterFrameBuffers(Playback*,const PcFrameBuffers*);
API int BinkStartAsyncThread(int,const void*);
API int BinkDoFrameAsyncMulti(Playback*,const uint32_t*,int);
API int BinkDoFrameAsyncWait(Playback*,int);
API int BinkRequestStopAsyncThreadsMulti(const uint32_t*,int);
API int BinkWaitStopAsyncThreadsMulti(const uint32_t*,int);
API void BinkFreeGlobals();
#ifndef EXTENDED_ENTRY
#define EXTENDED_ENTRY main
#endif
int EXTENDED_ENTRY(int argc,char** argv){
 check(base_probe_main(argc,argv)==0,"baseline");
 check(!BinkOpenWithOptions(argv[1],nullptr,1),"reject unsupported open flags");
 auto p=BinkOpenWithOptions(argv[1],nullptr,0);check(p!=nullptr,"open file");
 uint32_t ids[]={0,1};
 check(BinkStartAsyncThread(0,nullptr)==1&&BinkStartAsyncThread(1,nullptr)==1,"workers");
 check(BinkStartAsyncThread(0,nullptr)==0,"duplicate id");
 check(BinkDoFrameAsyncMulti(p,ids,2)==1&&BinkDoFrameAsyncWait(p,-1)==1,"async first");
 auto first=hash(p);
 PcFrameBuffers b{};b.size=sizeof(b);
 check(BinkGetFrameBuffersInfo(p,&b)==0&&b.count>=3&&b.count<=4,"plane info");
 std::vector<uint8_t> storage[4];
 for(unsigned i=0;i<b.count;++i){auto& v=b.planes[i];v.stride+=8;v.capacity=(uint64_t)v.stride*v.rows;storage[i].resize(v.capacity,0xa5);v.data=storage[i].data();}
 auto bad=b;bad.planes[0].capacity=1;
 check(BinkRegisterFrameBuffers(p,&bad)<0,"short plane rejected");
 check(BinkRegisterFrameBuffers(p,&b)==0,"register planes");
 auto verify=[&]{NativeBinkFrame f{};check(PcBinkGetFrame(p,&f)==0,"frame");std::vector<uint8_t> packed(f.packed_bytes);check(PcBinkCopyFrame(p,packed.data(),f.packed_bytes)==f.packed_bytes,"copy");size_t off=0;
 for(unsigned i=0;i<b.count;++i){auto& v=b.planes[i];int row=v.stride-8;for(int y=0;y<v.rows;++y){
 for(int x=0;x<row;++x){check(off<packed.size()&&v.data[(size_t)y*v.stride+x]==packed[off++],"plane data");}
 for(int x=row;x<v.stride;++x)check(v.data[(size_t)y*v.stride+x]==0xa5,"padding");
 }}check(off==packed.size(),"packed size");};
 verify();BinkNextFrame(p);check(BinkDoFrameAsyncMulti(p,ids,2)==1&&BinkDoFrameAsyncWait(p,-1)==1,"async next");verify();
 BinkGoto(p,490,0);check(BinkDoFrame(p)==1,"last");BinkSetWillLoop(p,1);BinkNextFrame(p);check(BinkDoFrame(p)==1&&hash(p)==first,"loop");verify();
 BinkPause(p,1);check(BinkShouldSkip(p)==0,"paused skip");BinkPause(p,0);
 check(BinkRequestStopAsyncThreadsMulti(ids,2)==1,"request stop");check(BinkDoFrameAsyncMulti(p,ids,2)==0,"stopped reject");
 check(BinkWaitStopAsyncThreadsMulti(ids,2)==1,"join");check(BinkStartAsyncThread(0,nullptr)==1,"restart");
 BinkNextFrame(p);check(BinkDoFrameAsyncMulti(p,ids,1)==1,"pending close");BinkClose(p);BinkFreeGlobals();BinkFreeGlobals();
 puts("PASS native file open, async queue and completion, worker restart/shutdown, registered planes and padding, looping, close drains");return 0;
}
