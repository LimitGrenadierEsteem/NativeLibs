#include "native_bink.h"
#include <cstdio>
#include <vector>
#include <cstdlib>
struct Playback;
#define API extern "C" __declspec(dllimport)
API int PcBinkOpenCallbacks(NBRead,NBSeek,void*,Playback**);
API int PcBinkGetFrame(Playback*,NativeBinkFrame*);
API int PcBinkCopyFrame(Playback*,uint8_t*,int);
API int PcBinkStatus(Playback*);
API void BinkClose(Playback*);
API int BinkDoFrame(Playback*);
API void BinkNextFrame(Playback*);
API void BinkGoto(Playback*,uint32_t,int);
API int BinkPause(Playback*,int);
API int BinkWait(Playback*);
static int rd(void* p,uint8_t* b,int n){return (int)fread(b,1,n,(FILE*)p);}
static int64_t sk(void* p,int64_t off,int whence){
 auto f=(FILE*)p;
 if(whence==0x10000){auto pos=_ftelli64(f);if(pos<0||_fseeki64(f,0,SEEK_END))return -1;auto size=_ftelli64(f);if(_fseeki64(f,pos,SEEK_SET))return -1;return size;}
 return _fseeki64(f,off,whence)?-1:_ftelli64(f);
}
static void check(bool ok,const char* msg){if(!ok){puts(msg);exit(1);}}
static uint64_t hash(Playback* p,uint64_t h=UINT64_C(14695981039346656037)){
 NativeBinkFrame f{};check(PcBinkGetFrame(p,&f)==0&&f.packed_bytes>0,"frame info");
 std::vector<uint8_t> b(f.packed_bytes);check(PcBinkCopyFrame(p,b.data(),f.packed_bytes)==f.packed_bytes,"copy");
 for(auto v:b){h^=v;h*=UINT64_C(1099511628211);}return h;
}
int main(int argc,char** argv){
 if(argc!=2)return 2;auto f=fopen(argv[1],"rb");if(!f)return 2;
 Playback* p=nullptr;check(PcBinkOpenCallbacks(rd,sk,f,&p)==0&&p,"open");
 uint64_t h=UINT64_C(14695981039346656037), hashes[490]{};
 for(int i=0;i<490;i++){
  check(BinkDoFrame(p)==1,"decode");hashes[i]=hash(p);h=hash(p,h);
  check(BinkDoFrame(p)==1&&hash(p)==hashes[i],"repeat");
  BinkNextFrame(p);NativeBinkFrame tmp{};check(PcBinkGetFrame(p,&tmp)<0,"stale");
 }
 check(h==UINT64_C(0x2688e90fb6231164),"checksum");check(BinkDoFrame(p)==0,"EOF");
 for(uint32_t i:{1u,246u,490u,18u}){BinkGoto(p,i,0);check(BinkDoFrame(p)==1&&hash(p)==hashes[i-1],"seek");}
 BinkGoto(p,0,0);check(PcBinkStatus(p)<0,"invalid seek");
 BinkGoto(p,1,0);check(BinkDoFrame(p)==1&&hash(p)==hashes[0],"recover");
 check(BinkPause(p,1)==0&&BinkWait(p)==1,"pause");check(BinkPause(p,0)==1,"resume");
 BinkClose(p);fclose(f);puts("PASS 490 frames, checksum, repeat, EOF, seek, pause/resume");return 0;
}
