
#define EXTENDED_ENTRY extended_probe_main
#include "extended_probe.cpp"
#undef EXTENDED_ENTRY
#include <cstring>
#include <vector>
struct ScarlettMemoryInfo {uint64_t file_bytes;uint32_t flags,track_count,first_track_id;};
API int PcBinkGetInfo(Playback*,NativeBinkInfo*);
API int PcBinkOpenMemory(const void*,uint64_t,Playback**);
API int PcBinkInspectScarlettMemory(const void*,uint64_t,const void*,uint32_t,ScarlettMemoryInfo*);
int main(int argc,char** argv){
 check(argc==2,"sample path");FILE* f=fopen(argv[1],"rb");check(f,"open sample");
 fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);check(n>44,"size");
 std::vector<uint8_t> bytes(n);check(fread(bytes.data(),1,bytes.size(),f)==bytes.size(),"read");fclose(f);
 Playback* p=nullptr;
 int rc=PcBinkOpenMemory(bytes.data(),bytes.size(),&p);printf("memory open rc=%d\n",rc);check(rc==0&&p,"memory open");
 NativeBinkInfo info{};check(PcBinkGetInfo(p,&info)==0&&info.frame_count==490,"info");
 auto file=BinkOpenWithOptions(argv[1],nullptr,0);check(file,"file reference");
 std::vector<uint8_t> a(info.width*info.height*4),b(a.size());
 for(int i=0;i<490;++i){
  check(BinkDoFrame(p)==1&&BinkDoFrame(file)==1,"frame decode");
  int x=PcBinkCopyFrame(p,a.data(),(int)a.size()),y=PcBinkCopyFrame(file,b.data(),(int)b.size());
  check(x>0&&x==y&&!memcmp(a.data(),b.data(),x),"byte-exact memory vs file");
  BinkNextFrame(p);BinkNextFrame(file);
 }
 check(BinkDoFrame(p)==0,"EOF");BinkGoto(p,246,0);BinkGoto(file,246,0);
 check(BinkDoFrame(p)==1&&BinkDoFrame(file)==1,"seek");
 int x=PcBinkCopyFrame(p,a.data(),(int)a.size()),y=PcBinkCopyFrame(file,b.data(),(int)b.size());
 check(x>0&&x==y&&!memcmp(a.data(),b.data(),x),"seek equality");
 BinkClose(p);BinkClose(file);
 p=nullptr;check(PcBinkOpenMemory(bytes.data(),bytes.size()-1,&p)<0&&!p,"truncated rejected");
 check(PcBinkOpenMemory((void*)1,bytes.size(),&p)<0&&!p,"invalid pointer rejected");
 uint8_t options[40]{};uint32_t tracks=1,track=0;uintptr_t ptr=(uintptr_t)&track;
 memcpy(options+28,&tracks,4);memcpy(options+32,&ptr,8);
 ScarlettMemoryInfo parsed{};
 check(PcBinkInspectScarlettMemory(bytes.data(),bytes.size(),options,0x04104448,&parsed)==0,"observed flag metadata");
 check(parsed.file_bytes==bytes.size()&&parsed.track_count==1&&parsed.first_track_id==0,"option fields");
 check(PcBinkInspectScarlettMemory(bytes.data(),bytes.size(),options,0,&parsed)<0,"other flags rejected");
 check(PcBinkInspectScarlettMemory(bytes.data(),bytes.size(),(void*)1,0x04104448,&parsed)<0,"invalid options rejected");
 auto candidate=BinkOpenWithOptions(reinterpret_cast<const char*>(bytes.data()),options,0x04104448u);
 check(candidate!=nullptr,"observed flag opens native memory decoder");
 check(BinkDoFrame(candidate)==1,"observed flag decodes first frame");
 auto ref=BinkOpenWithOptions(argv[1],nullptr,0);check(ref&&BinkDoFrame(ref)==1,"reference first frame");
 x=PcBinkCopyFrame(candidate,a.data(),(int)a.size());y=PcBinkCopyFrame(ref,b.data(),(int)b.size());
 check(x>0&&x==y&&!memcmp(a.data(),b.data(),x),"observed open frame equality");
 BinkClose(candidate);BinkClose(ref);
 check(!BinkOpenWithOptions(reinterpret_cast<const char*>(bytes.data()),(void*)1,0x04104448u),"bad option rejected");
 check(!BinkOpenWithOptions((const char*)1,options,0x04104448u),"bad memory rejected");
 puts("PASS observed flag native open and first frame");
 puts("PASS 490 byte-exact frames, EOF, seek, observed memory flag/track metadata and invalid input rejection");
 return 0;
}
