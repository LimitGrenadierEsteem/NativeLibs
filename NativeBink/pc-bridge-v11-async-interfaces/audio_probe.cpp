
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "native_bink.h"
#define API extern "C" __declspec(dllimport)
struct Playback;
struct Plane {uint8_t* data;uint32_t allocate,pitch;};
struct Buffers {uint32_t total,ywidth,yheight,cwidth,cheight,frame_num;Plane frames[3][5];};
static_assert(sizeof(Buffers)==264);
API Playback* BinkOpenWithOptions(const char*,const void*,uint32_t);
API int BinkGetFrameBuffersInfo(Playback*,void*);
API int BinkRegisterFrameBuffers(Playback*,const void*);
API int BinkDoFrame(Playback*);
API void BinkNextFrame(Playback*);
API void BinkGoto(Playback*,uint32_t,int);
API void BinkClose(Playback*);
API int PcBinkOpenMemory(const void*,uint64_t,Playback**);
API int PcBinkCopyPlane(Playback*,int,uint8_t*,int,uint64_t);
API int BinkStartAsyncThread(int,const void*);
API int BinkDoFrameAsyncMulti(Playback*,const uint32_t*,int);
API int BinkDoFrameAsyncWait(Playback*,int);
API void BinkFreeGlobals();
API int BinkDoFrameAsync(Playback*,uint32_t,uint32_t);
API int BinkRequestStopAsyncThread(uint32_t);
API int BinkWaitStopAsyncThread(uint32_t);
API int PcBinkAudioStats(Playback*,uint64_t*);
API int BinkPause(Playback*,int);
static void check(bool b,const char* s){if(!b){fprintf(stderr,"FAIL %s\n",s);exit(1);}}
int main(int argc,char**argv){
 check(argc==2||argc==3,"sample");const bool double_buffer=argc==3;SetEnvironmentVariableA("ASTERIA_BINK_TITLE_ABI","1");
 FILE* f=fopen(argv[1],"rb");check(f,"file");fseek(f,0,SEEK_END);auto n=ftell(f);rewind(f);
 std::vector<uint8_t> data(n);check(fread(data.data(),1,data.size(),f)==data.size(),"read");fclose(f);
 uint8_t opts[40]{};uint32_t count=1,track=0;uintptr_t ids=(uintptr_t)&track;memcpy(opts+28,&count,4);memcpy(opts+32,&ids,8);
 auto p=BinkOpenWithOptions((const char*)data.data(),opts,double_buffer?0x04104440:0x04104448);check(p,"open");
 float color[16]{};memcpy(color,(const uint8_t*)p+0x60,sizeof(color));
 uint32_t movie_flags=0;memcpy(&movie_flags,data.data()+36,4);
 check(!(movie_flags&0x10004),"sample standard SDR");
 check(color[0]>1.39f&&color[0]<1.61f&&color[1]<-.7f&&color[6]>1.7f&&color[11]==1.0f&&color[12]>=1.0f&&color[12]<1.17f,"public color matrix");
 float before[16];memcpy(before,color,sizeof(color));
 auto h=(uint32_t*)p;check(h[0]&&h[1]&&h[2]==490&&h[3]==1&&h[4]==0&&h[5]&&h[6],"public fields");
 struct Guard{Buffers b;uint64_t sentinel=0xdeadbeef12345678ull;} g{};
 check(BinkGetFrameBuffersInfo(p,&g.b)==0&&g.sentinel==0xdeadbeef12345678ull,"buffer metadata");
 auto& b=g.b;check(b.total==(double_buffer?2:3)&&b.ywidth&&b.yheight&&b.cwidth&&b.cheight,"dimensions");
 std::vector<uint8_t> storage[3][5];
 for(unsigned j=0;j<b.total;j++)for(unsigned i=0;i<5;i++)if(b.frames[j][i].allocate){
 auto& v=b.frames[j][i];v.pitch=(i==1||i==2?b.cwidth:b.ywidth)+16;
 storage[j][i].resize((size_t)v.pitch*(i==1||i==2?b.cheight:b.yheight),0xab);v.data=storage[j][i].data();}
 check(BinkRegisterFrameBuffers(p,&b)==0,"register");
 Playback* ref=nullptr;check(PcBinkOpenMemory(data.data(),data.size(),&ref)==0,"reference");
 uint32_t ids2[]={0};check(BinkStartAsyncThread(0,nullptr)==1,"worker");
 check(BinkStartAsyncThread(1,nullptr)==1,"second worker");
 const int map[]={0,2,1,3,-1};
 for(unsigned k=0;k<48;k++){
 int queued=k%3==0?BinkDoFrameAsync(p,0,0):k%3==1?BinkDoFrameAsync(p,0,1):BinkDoFrameAsyncMulti(p,ids2,1);
 check(queued==1&&BinkDoFrameAsyncWait(p,-1)==1,"async decode via legacy and multi interfaces");
 check(BinkDoFrame(ref)==1,"reference decode");check(b.frame_num==k%b.total&&h[4]==k+1,"frame rotation");
 for(unsigned i=0;i<5;i++)if(b.frames[b.frame_num][i].allocate){
 auto& v=b.frames[b.frame_num][i];auto& a=storage[b.frame_num][i];std::vector<uint8_t> expected(a.size(),0xab);
 check(PcBinkCopyPlane(ref,map[i],expected.data(),v.pitch,expected.size())>=0,"reference plane");
 check(a==expected,"decoded frame planes and padding");}
 BinkNextFrame(p);BinkNextFrame(ref);Sleep(42);
 }
 uint64_t stats[4]{};check(PcBinkAudioStats(p,stats)==0,"audio stats");printf("audio submitted=%llu played=%llu dropped=%llu failed=%llu\n",(unsigned long long)stats[0],(unsigned long long)stats[1],(unsigned long long)stats[2],(unsigned long long)stats[3]);check(stats[0]>0&&stats[1]>0&&stats[3]==0,"native audio endpoint consumes decoded PCM");
 BinkPause(p,1);Sleep(100);BinkPause(p,0);
 BinkGoto(p,246,0);BinkGoto(ref,246,0);check(BinkDoFrame(p)==1&&BinkDoFrame(ref)==1&&h[4]==246,"seek");
 check(!memcmp(before,(const uint8_t*)p+0x60,sizeof(before)),"color ABI survives playback and seek");
 check(BinkRequestStopAsyncThread(0)==1,"single worker stop");
 check(BinkWaitStopAsyncThread(0)==1,"single worker join");
 check(BinkWaitStopAsyncThread(0)==0,"already joined");
 check(BinkRequestStopAsyncThread(63)==0,"unknown worker");
 check(BinkStartAsyncThread(0,nullptr)==1,"restart worker");
 check(BinkRequestStopAsyncThread(0)==1&&BinkWaitStopAsyncThread(0)==1,"restart stop and join");
 check(BinkRequestStopAsyncThread(1)==1&&BinkWaitStopAsyncThread(1)==1,"second worker stop");
 BinkClose(p);BinkClose(ref);BinkFreeGlobals();puts("PASS title handle, triple buffers, async decoding, frame rotation, plane equality, pitch padding, seek");
}
