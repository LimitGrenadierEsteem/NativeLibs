// Standalone public sample decode. No game image or network access.
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>
#include <stdint.h>
#include <stdio.h>
static int frames;
static uint64_t hash=UINT64_C(14695981039346656037);
static int drain(AVCodecContext *ctx,AVFrame *frame) {
    for (;;) {
        int r=avcodec_receive_frame(ctx,frame);
        if (r==AVERROR(EAGAIN)||r==AVERROR_EOF) return 0;
        if (r<0) return r;
        if(frame->width!=1024||frame->height!=576) return AVERROR_INVALIDDATA;
        int n=av_image_get_buffer_size(frame->format,frame->width,frame->height,1);
        if(n<=0||n>64*1024*1024) return AVERROR_INVALIDDATA;
        uint8_t *buf=av_malloc(n);
        if(!buf) return AVERROR(ENOMEM);
        int got=av_image_copy_to_buffer(buf,n,(const uint8_t * const *)frame->data,frame->linesize,frame->format,frame->width,frame->height,1);
        if(got==n) for(int i=0;i<n;i++){hash^=buf[i];hash*=UINT64_C(1099511628211);}
        av_free(buf);
        if(got!=n) return AVERROR_INVALIDDATA;
        ++frames;av_frame_unref(frame);
    }
}
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    const char *names[]={"binkvideo","binkvideo2","binkaudio_dct","binkaudio_rdft"};
    for(int i=0;i<4;i++) {
        if(!avcodec_find_decoder_by_name(names[i])) {fprintf(stderr,"missing codec %s\n",names[i]);return 3;}
        printf("registered decoder %s\n",names[i]);
    }
    AVFormatContext *fmt=NULL;AVCodecContext *ctx=NULL;AVPacket *pkt=NULL;AVFrame *frame=NULL;
    int rc=avformat_open_input(&fmt,argv[1],NULL,NULL);
    if(rc<0)goto done;
    rc=avformat_find_stream_info(fmt,NULL);if(rc<0)goto done;
    const AVCodec *codec=NULL;
    int stream=av_find_best_stream(fmt,AVMEDIA_TYPE_VIDEO,-1,-1,&codec,0);
    if(stream<0){rc=stream;goto done;}
    printf("selected decoder %s\n",codec->name);
    if(codec!=avcodec_find_decoder_by_name("binkvideo2")){rc=AVERROR_INVALIDDATA;goto done;}
    ctx=avcodec_alloc_context3(codec);pkt=av_packet_alloc();frame=av_frame_alloc();
    if(!ctx||!pkt||!frame){rc=AVERROR(ENOMEM);goto done;}
    rc=avcodec_parameters_to_context(ctx,fmt->streams[stream]->codecpar);if(rc<0)goto done;
    ctx->thread_count=1;
    rc=avcodec_open2(ctx,codec,NULL);if(rc<0)goto done;
    while((rc=av_read_frame(fmt,pkt))>=0){
        if(pkt->stream_index==stream){
            rc=avcodec_send_packet(ctx,pkt);if(rc>=0)rc=drain(ctx,frame);
        } else rc=0;
        av_packet_unref(pkt);if(rc<0)goto done;
    }
    if(rc!=AVERROR_EOF)goto done;
    rc=avcodec_send_packet(ctx,NULL);if(rc>=0)rc=drain(ctx,frame);
    if(rc>=0&&frames!=490)rc=AVERROR_INVALIDDATA;
done:
    printf("decoded frames=%d checksum=%016llx result=%d\n",frames,(unsigned long long)hash,rc);
    av_frame_free(&frame);av_packet_free(&pkt);avcodec_free_context(&ctx);avformat_close_input(&fmt);
    return rc<0?1:0;
}
