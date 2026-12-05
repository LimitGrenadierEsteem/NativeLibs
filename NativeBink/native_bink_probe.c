#include "native_bink.h"
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
static int read_cb(void *p,uint8_t *buf,int n){
    FILE *f=p;size_t got=fread(buf,1,n,f);return !got&&ferror(f)?-EIO:(int)got;
}
static int64_t seek_cb(void *p,int64_t off,int whence){
    FILE *f=p;
    if(whence==0x10000){
        int64_t pos=_ftelli64(f);
        if(pos<0||_fseeki64(f,0,SEEK_END))return -EIO;
        int64_t size=_ftelli64(f);
        if(_fseeki64(f,pos,SEEK_SET))return -EIO;
        return size;
    }
    if(whence!=SEEK_SET&&whence!=SEEK_CUR&&whence!=SEEK_END)return -EINVAL;
    return _fseeki64(f,off,whence)?-EIO:_ftelli64(f);
}
int main(int argc,char **argv){
    if(argc!=2)return 2;
    FILE *f=fopen(argv[1],"rb");if(!f)return 2;
    NativeBinkDecoder *d=NULL;int rc=NativeBinkOpen(read_cb,seek_cb,f,&d);
    if(rc<0){printf("open=%d\n",rc);fclose(f);return 1;}
    NativeBinkInfo info={0};rc=NativeBinkGetInfo(d,&info);
    printf("dimensions=%ux%u fps=%d/%d\n",info.width,info.height,info.fps_num,info.fps_den);
    if(rc<0||info.width!=1024||info.height!=576)goto fail;
    uint8_t *buf=NULL;int cap=0,frames=0;uint64_t hash=UINT64_C(14695981039346656037);
    NativeBinkFrame frame;
    while((rc=NativeBinkNextFrame(d,&frame))==1){
        if(frame.packed_bytes<=0||frame.packed_bytes>64000000){rc=-EINVAL;break;}
        if(frame.packed_bytes>cap){uint8_t *next=realloc(buf,frame.packed_bytes);if(!next){rc=-ENOMEM;break;}buf=next;cap=frame.packed_bytes;}
        if(NativeBinkCopyFrame(d,buf,frame.packed_bytes)!=frame.packed_bytes){rc=-EIO;break;}
        for(int i=0;i<frame.packed_bytes;i++){hash^=buf[i];hash*=UINT64_C(1099511628211);}
        ++frames;
    }
    free(buf);
    printf("frames=%d checksum=%016llx result=%d\n",frames,(unsigned long long)hash,rc);
    if(rc!=0||frames!=490||hash!=UINT64_C(0x2688e90fb6231164))goto fail;
    NativeBinkClose(d);fclose(f);puts("PASS native file callbacks and decoded frame API");return 0;
fail:
    NativeBinkClose(d);fclose(f);return 1;
}
