#define main original_probe_main
#include "native_bink_probe.c"
#undef main
#include <string.h>
static uint64_t hash_frame(NativeBinkDecoder*d,NativeBinkFrame*f) {
 uint8_t *buf=malloc(f->packed_bytes);if(!buf)return 0;
 if(NativeBinkCopyFrame(d,buf,f->packed_bytes)!=f->packed_bytes){free(buf);return 0;}
 uint64_t h=UINT64_C(14695981039346656037);
 for(int i=0;i<f->packed_bytes;i++){h^=buf[i];h*=UINT64_C(1099511628211);}
 free(buf);return h;
}
static int planes(NativeBinkDecoder*d,NativeBinkFrame*f) {
 uint8_t*packed=malloc(f->packed_bytes);if(!packed)return 0;
 if(NativeBinkCopyFrame(d,packed,f->packed_bytes)!=f->packed_bytes){free(packed);return 0;}
 size_t offset=0;int ok=1;
 for(int p=0;p<4;p++){
  int b=0,n=0;if(NativeBinkGetPlaneInfo(d,p,&b,&n)<0)break;
  int stride=b+13;size_t size=(size_t)stride*n;
  uint8_t*buf=malloc(size);if(!buf){ok=0;break;}memset(buf,0xa5,size);
  if(NativeBinkCopyPlane(d,p,buf,stride,size)<0||NativeBinkCopyPlane(d,p,buf,stride,0)>=0)ok=0;
  for(int y=0;y<n;y++){
   if(offset+b>(size_t)f->packed_bytes||memcmp(buf+(size_t)y*stride,packed+offset,b))ok=0;
   for(int x=b;x<stride;x++)if(buf[(size_t)y*stride+x]!=0xa5)ok=0;
   offset+=b;
  }
  free(buf);
 }
 free(packed);return ok&&offset==(size_t)f->packed_bytes;
}
int main(int argc,char**argv){
 if(argc!=2)return 2;
 FILE*f=fopen(argv[1],"rb");if(!f)return 2;
 NativeBinkDecoder*d=NULL;int rc=NativeBinkOpen(read_cb,seek_cb,f,&d);
 if(rc<0){fclose(f);return 3;}
 NativeBinkFrame frame;uint64_t hashes[490]={0};int n=0,ok=1;
 while((rc=NativeBinkNextFrame(d,&frame))==1&&n<490){hashes[n]=hash_frame(d,&frame);if(!hashes[n]){ok=0;break;}n++;}
 if(rc!=0||n!=490)ok=0;
 int indices[]={245,0,489,17};
 for(int i=0;i<4&&ok;i++){
  int idx=indices[i];
  rc=NativeBinkSeekFrame(d,idx,&frame);
  if(rc!=1||hash_frame(d,&frame)!=hashes[idx]||!planes(d,&frame)){ok=0;break;}
  printf("PASS seek frame %d and strided plane copy\n",idx);
  if(idx<489&&(NativeBinkNextFrame(d,&frame)!=1||hash_frame(d,&frame)!=hashes[idx+1]))ok=0;
 }
 if(NativeBinkSeekFrame(d,-1,&frame)>=0||NativeBinkSeekFrame(d,490,&frame)>=0)ok=0;
 NativeBinkClose(d);fclose(f);
 printf("sequential=%d result=%s\n",n,ok?"PASS":"FAIL");return ok?0:1;
}
