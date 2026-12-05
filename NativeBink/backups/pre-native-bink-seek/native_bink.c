#define NATIVE_BINK_BUILD
#include "native_bink.h"
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

struct NativeBinkDecoder {
    NBRead read;
    NBSeek seek;
    void *context;
    AVIOContext *io;
    AVFormatContext *format;
    AVCodecContext *codec;
    AVPacket *packet;
    AVFrame *frame;
    int stream,flushed,have_frame;
};
static int read_packet(void *opaque,uint8_t *buf,int size) {
    NativeBinkDecoder *d=opaque;
    int n=d->read(d->context,buf,size);
    if(n>size)return AVERROR_INVALIDDATA;
    return n==0?AVERROR_EOF:n;
}
static int64_t seek_packet(void *opaque,int64_t offset,int whence) {
    NativeBinkDecoder *d=opaque;
    return d->seek?d->seek(d->context,offset,whence&~AVSEEK_FORCE):AVERROR(ENOSYS);
}
void NativeBinkClose(NativeBinkDecoder *d) {
    if(!d)return;
    av_frame_free(&d->frame);
    av_packet_free(&d->packet);
    avcodec_free_context(&d->codec);
    avformat_close_input(&d->format);
    if(d->io){av_freep(&d->io->buffer);avio_context_free(&d->io);}
    free(d);
}
int NativeBinkOpen(NBRead read,NBSeek seek,void *context,NativeBinkDecoder **out) {
    if(!out)return AVERROR(EINVAL);
    *out=NULL;
    if(!read)return AVERROR(EINVAL);
    NativeBinkDecoder *d=calloc(1,sizeof(*d));
    if(!d)return AVERROR(ENOMEM);
    int rc=AVERROR(ENOMEM);
    d->read=read;d->seek=seek;d->context=context;
    uint8_t *buffer=av_malloc(65536);
    if(!buffer)goto fail;
    d->io=avio_alloc_context(buffer,65536,0,d,read_packet,NULL,seek?seek_packet:NULL);
    if(!d->io){av_free(buffer);goto fail;}
    d->format=avformat_alloc_context();
    if(!d->format)goto fail;
    d->format->pb=d->io;d->format->flags|=AVFMT_FLAG_CUSTOM_IO;
    const AVInputFormat *input=av_find_input_format("bink");
    if(!input){rc=AVERROR_DEMUXER_NOT_FOUND;goto fail;}
    rc=avformat_open_input(&d->format,NULL,input,NULL);if(rc<0)goto fail;
    rc=avformat_find_stream_info(d->format,NULL);if(rc<0)goto fail;
    const AVCodec *codec=NULL;
    rc=av_find_best_stream(d->format,AVMEDIA_TYPE_VIDEO,-1,-1,&codec,0);
    if(rc<0)goto fail;
    d->stream=rc;
    if(!codec||(strcmp(codec->name,"binkvideo")&&strcmp(codec->name,"binkvideo2"))){rc=AVERROR_INVALIDDATA;goto fail;}
    d->codec=avcodec_alloc_context3(codec);d->packet=av_packet_alloc();d->frame=av_frame_alloc();
    if(!d->codec||!d->packet||!d->frame){rc=AVERROR(ENOMEM);goto fail;}
    rc=avcodec_parameters_to_context(d->codec,d->format->streams[d->stream]->codecpar);if(rc<0)goto fail;
    d->codec->max_pixels=7680LL*4320;
    d->codec->thread_count=1;
    rc=avcodec_open2(d->codec,codec,NULL);if(rc<0)goto fail;
    *out=d;return 0;
fail:
    NativeBinkClose(d);return rc;
}
int NativeBinkGetInfo(NativeBinkDecoder *d,NativeBinkInfo *out) {
    if(!d||!out)return AVERROR(EINVAL);
    AVStream *s=d->format->streams[d->stream];
    AVRational rate=av_guess_frame_rate(d->format,s,NULL);
    *out=(NativeBinkInfo){d->codec->width,d->codec->height,rate.num,rate.den,s->nb_frames};
    return 0;
}
int NativeBinkNextFrame(NativeBinkDecoder *d,NativeBinkFrame *out) {
    if(!d||!out)return AVERROR(EINVAL);
    d->have_frame=0;av_frame_unref(d->frame);
    for(;;) {
        int rc=avcodec_receive_frame(d->codec,d->frame);
        if(rc>=0) {
            AVFrame *f=d->frame;
            int n=av_image_get_buffer_size(f->format,f->width,f->height,1);
            if(n<=0)return AVERROR_INVALIDDATA;
            *out=(NativeBinkFrame){f->width,f->height,f->format,f->best_effort_timestamp,n};
            d->have_frame=1;return 1;
        }
        if(rc==AVERROR_EOF)return 0;
        if(rc!=AVERROR(EAGAIN))return rc;
        if(d->flushed)return AVERROR_INVALIDDATA;
        do {
            rc=av_read_frame(d->format,d->packet);
            if(rc<0)break;
            if(d->packet->stream_index==d->stream)break;
            av_packet_unref(d->packet);
        }while(1);
        if(rc==AVERROR_EOF){
            d->flushed=1;rc=avcodec_send_packet(d->codec,NULL);
        }else if(rc>=0){
            rc=avcodec_send_packet(d->codec,d->packet);
            av_packet_unref(d->packet);
        }
        if(rc<0)return rc;
    }
}
int NativeBinkCopyFrame(NativeBinkDecoder *d,uint8_t *out,int capacity) {
    if(!d||!out||!d->have_frame||capacity<=0)return AVERROR(EINVAL);
    AVFrame *f=d->frame;
    return av_image_copy_to_buffer(out,capacity,(const uint8_t *const*)f->data,f->linesize,f->format,f->width,f->height,1);
}
