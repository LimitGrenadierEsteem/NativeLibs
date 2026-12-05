#define EXTENDED_ENTRY extended_probe_main
#include "extended_probe.cpp"
#undef EXTENDED_ENTRY
#include <cmath>
#include <cstring>
struct PcPlatformInfo {uint32_t size,processors;uint64_t timer_frequency;};
API uint32_t BinkGetKeyFrame(Playback*,uint32_t,int);
API int BinkGetPlatformInfo(int,PcPlatformInfo*);
API void BinkSetMemory(void*(*)(size_t),void(*)(void*));
API void BinkSetOSFileCallbacks(void*(*)(const char*),NBRead,NBSeek,void(*)(void*));
API int BinkSetSoundSystem(NBAudioSink,void*);
API void BinkSetVolume(Playback*,uint32_t,int);
static int allocations=0,releases=0,opens=0,closes=0;
static void* alloc(size_t n){++allocations;return malloc(n);}
static void release(void* p){++releases;free(p);}
static void* open_file(const char* path){auto f=fopen(path,"rb");if(f)++opens;return f;}
static void close_file(void* f){++closes;fclose((FILE*)f);}
struct Audio {uint64_t samples=0,blocks=0,nonzero=0;int rate=0,channels=0;bool mute=false,bad=false;};
static int pcm(void* ptr,const float* data,int n,int ch,int rate){
 auto& a=*static_cast<Audio*>(ptr);
 if(!data||n<1||ch<1||rate<1)return -1;
 if(a.rate&&a.rate!=rate||a.channels&&a.channels!=ch)a.bad=true;
 a.rate=rate;a.channels=ch;a.samples+=n;++a.blocks;
 for(int i=0;i<n*ch;++i){if(!std::isfinite(data[i])||fabs(data[i])>1.00001f)a.bad=true;
  if(data[i]!=0){++a.nonzero;if(a.mute)a.bad=true;}}
 return a.bad?-1:0;
}
int main(int argc,char** argv){
 check(extended_probe_main(argc,argv)==0,"extended");
 PcPlatformInfo info{sizeof(PcPlatformInfo),0,0};
 check(BinkGetPlatformInfo(0x50430001,&info)==1&&info.processors>0&&info.timer_frequency>0,"platform");
 auto copy=info;check(BinkGetPlatformInfo(0,&info)==0&&memcmp(&copy,&info,sizeof(info))==0,"unknown platform rejected");
 BinkSetMemory(alloc,release);BinkSetOSFileCallbacks(open_file,rd,sk,close_file);
 Audio a;
 check(BinkSetSoundSystem(pcm,&a)==1,"audio registration");
 auto p=BinkOpenWithOptions(argv[1],nullptr,0);check(p,"custom open");
 check(allocations==1&&opens==1,"allocator and file hook");
 check(BinkGetKeyFrame(p,1,0)==1,"first keyframe");
 uint32_t previous=BinkGetKeyFrame(p,246,0), next=BinkGetKeyFrame(p,246,1), closest=BinkGetKeyFrame(p,246,2);
 check(previous>0&&previous<=246&&(!next||next>=246)&&closest>0,"keyframe range");
 check(BinkGetKeyFrame(p,previous,0)==previous&&BinkGetKeyFrame(p,491,0)==0,"keyframe validation");
 for(int i=0;i<40;++i){check(BinkDoFrame(p)==1,"audio frame");BinkNextFrame(p);}
 check(a.samples&&a.nonzero&&!a.bad,"nonzero native PCM");
 uint64_t before=a.samples,nonzero=a.nonzero;
 a.mute=true;BinkSetVolume(p,0,0);
 for(int i=0;i<20;++i){check(BinkDoFrame(p)==1,"muted frame");BinkNextFrame(p);}
 check(a.samples>before&&a.nonzero==nonzero&&!a.bad,"mute applies");
 a.mute=false;BinkSetVolume(p,0,32768);before=a.samples;nonzero=a.nonzero;
 for(int i=0;i<20;++i){check(BinkDoFrame(p)==1,"restored frame");BinkNextFrame(p);}
 check(a.samples>before&&a.nonzero>nonzero&&!a.bad,"volume restored");
 before=a.samples;BinkGoto(p,245,0);check(BinkDoFrame(p)==1&&a.samples==before,"seek preroll suppressed");
 BinkNextFrame(p);check(BinkDoFrame(p)==1,"audio after seek");
 check(a.samples>before&&!a.bad,"audio resumes after seek");
 // Reset globals while the existing handle retains its own file and allocator.
 BinkSetSoundSystem(nullptr,nullptr);BinkSetMemory(nullptr,nullptr);BinkSetOSFileCallbacks(nullptr,nullptr,nullptr,nullptr);
 BinkClose(p);check(releases==1&&closes==1,"paired lifetime hooks");BinkFreeGlobals();
 printf("PASS keyframes prev=%u next=%u nearest=%u; PCM blocks=%llu samples/channel=%llu rate=%d channels=%d nonzero=%llu; mute, seek, callback ownership, platform query\n",previous,next,closest,(unsigned long long)a.blocks,(unsigned long long)a.samples,a.rate,a.channels,(unsigned long long)a.nonzero);
 return 0;
}
