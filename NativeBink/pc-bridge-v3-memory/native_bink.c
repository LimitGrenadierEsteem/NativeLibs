#define NATIVE_BINK_BUILD
#include "native_bink.h"
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
#include <limits.h>
#include <libavutil/mem.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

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
    AVCodecContext *audio;
    AVFrame *audio_frame;
    int audio_stream, audio_suppress;
    NBAudioSink audio_sink;
    void* audio_context;
    float audio_gain;
    float* pcm;
    size_t pcm_capacity;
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
    av_frame_free(&d->audio_frame);
    avcodec_free_context(&d->audio);
    av_free(d->pcm);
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
    d->read=read;d->seek=seek;d->context=context;d->audio_stream=-1;d->audio_gain=1.0f;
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
    *out=(NativeBinkInfo){d->codec->width,d->codec->height,rate.num,rate.den,s->nb_frames?s->nb_frames:s->duration};
    return 0;
}
int NativeBinkAudioTrackCount(NativeBinkDecoder* d){
    if(!d)return AVERROR(EINVAL);
    int count=0;for(unsigned i=0;i<d->format->nb_streams;++i)count+=d->format->streams[i]->codecpar->codec_type==AVMEDIA_TYPE_AUDIO;
    return count;
}
int NativeBinkSetAudioSink(NativeBinkDecoder* d, uint32_t track, NBAudioSink sink, void* context) {
    if(!d)return AVERROR(EINVAL);
    if(!sink){avcodec_free_context(&d->audio);av_frame_free(&d->audio_frame);d->audio_stream=-1;d->audio_sink=NULL;return 0;}
    if(d->have_frame||d->flushed)return AVERROR(EINVAL);
    int index=-1;
    for(unsigned i=0;i<d->format->nb_streams;++i){
        if(d->format->streams[i]->codecpar->codec_type==AVMEDIA_TYPE_AUDIO){
            if(!track--){index=(int)i;break;}
        }
    }
    if(index<0)return AVERROR_STREAM_NOT_FOUND;
    AVCodecParameters* par=d->format->streams[index]->codecpar;
    const AVCodec* codec=avcodec_find_decoder(par->codec_id);
    if(!codec)return AVERROR_DECODER_NOT_FOUND;
    AVCodecContext* ctx=avcodec_alloc_context3(codec);
    AVFrame* frame=av_frame_alloc();
    if(!ctx||!frame){avcodec_free_context(&ctx);av_frame_free(&frame);return AVERROR(ENOMEM);}
    int rc=avcodec_parameters_to_context(ctx,par);
    if(rc>=0)rc=avcodec_open2(ctx,codec,NULL);
    if(rc<0){avcodec_free_context(&ctx);av_frame_free(&frame);return rc;}
    avcodec_free_context(&d->audio);av_frame_free(&d->audio_frame);
    d->audio=ctx;d->audio_frame=frame;d->audio_stream=index;d->audio_sink=sink;d->audio_context=context;return 0;
}
int NativeBinkSetAudioGain(NativeBinkDecoder* d,float gain){
    if(!d||!isfinite(gain)||gain<0.0f||gain>4.0f)return AVERROR(EINVAL);
    d->audio_gain=gain;return 0;
}
static int audio_packet(NativeBinkDecoder* d,const AVPacket* p){
    int rc=avcodec_send_packet(d->audio,p);if(rc<0)return rc;
    for(;;){
        rc=avcodec_receive_frame(d->audio,d->audio_frame);
        if(rc==AVERROR(EAGAIN)||rc==AVERROR_EOF)return 0;
        if(rc<0)return rc;
        AVFrame* f=d->audio_frame;
        const int ch=f->ch_layout.nb_channels,n=f->nb_samples;
        if(ch<1||ch>8||n<1||n>65536||(f->format!=AV_SAMPLE_FMT_FLT&&f->format!=AV_SAMPLE_FMT_FLTP)){av_frame_unref(f);return AVERROR_INVALIDDATA;}
        if(!d->audio_suppress&&d->audio_sink){
            size_t count=(size_t)ch*n;
            if(count>d->pcm_capacity){
                float* next=av_realloc_array(d->pcm,count,sizeof(float));if(!next){av_frame_unref(f);return AVERROR(ENOMEM);}
                d->pcm=next;d->pcm_capacity=count;
            }
            for(int s=0;s<n;++s)for(int c=0;c<ch;++c){
                const float* plane=(const float*)f->extended_data[f->format==AV_SAMPLE_FMT_FLTP?c:0];
                float v=plane[f->format==AV_SAMPLE_FMT_FLTP?s:s*ch+c]*d->audio_gain;
                d->pcm[(size_t)s*ch+c]=!isfinite(v)?0.0f:v>1.0f?1.0f:v< -1.0f?-1.0f:v;
            }
            rc=d->audio_sink(d->audio_context,d->pcm,n,ch,f->sample_rate);
            if(rc<0){av_frame_unref(f);return rc;}
        }
        av_frame_unref(f);
    }
}
int NativeBinkGetKeyFrame(NativeBinkDecoder* d,int64_t index,int mode,int64_t* out){
    if(!d||!out||index<0||mode<0||mode>2)return AVERROR(EINVAL);
    AVStream* s=d->format->streams[d->stream];int n=avformat_index_get_entries_count(s);
    if(index>=n)return AVERROR(EINVAL);
    int64_t prev=-1,next=-1;
    for(int i=0;i<n;++i){
        const AVIndexEntry* entry=avformat_index_get_entry(s,i);
        if(!entry||!(entry->flags&AVINDEX_KEYFRAME))continue;
        if(entry->timestamp<=index)prev=entry->timestamp;
        if(entry->timestamp>=index){next=entry->timestamp;break;}
    }
    int64_t found=mode==0?prev:mode==1?next:prev<0?next:next<0?prev:index-prev<=next-index?prev:next;
    if(found<0)return AVERROR(ENOENT);*out=found;return 0;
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
            if(d->audio&&d->packet->stream_index==d->audio_stream){
                rc=audio_packet(d,d->packet);if(rc<0){av_packet_unref(d->packet);return rc;}
            }
            av_packet_unref(d->packet);
        }while(1);
        if(rc==AVERROR_EOF){
            d->flushed=1;if(d->audio){rc=audio_packet(d,NULL);if(rc<0)return rc;}
            rc=avcodec_send_packet(d->codec,NULL);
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


// Bink demuxer read_seek resets to frame zero. Reinitialize the codec,
// decode forwards, and return exactly the requested frame, never guessing
// that an arbitrary inter-frame packet is a keyframe.
int NativeBinkSeekFrame(NativeBinkDecoder *d,int64_t index,NativeBinkFrame *out) {
    if(!d||!out||index<0||!d->seek)return AVERROR(EINVAL);
    AVStream *stream=d->format->streams[d->stream];
    int64_t count=stream->nb_frames?stream->nb_frames:stream->duration;
    if(count>0&&index>=count)return AVERROR(EINVAL);
    const AVCodec *decoder=d->codec->codec;
    AVCodecContext *fresh=avcodec_alloc_context3(decoder);
    if(!fresh)return AVERROR(ENOMEM);
    int rc=avcodec_parameters_to_context(fresh,stream->codecpar);
    if(rc>=0){fresh->max_pixels=7680LL*4320;fresh->thread_count=1;rc=avcodec_open2(fresh,decoder,NULL);}
    if(rc<0){avcodec_free_context(&fresh);return rc;}
    rc=av_seek_frame(d->format,d->stream,0,AVSEEK_FLAG_BACKWARD);
    if(rc<0){avcodec_free_context(&fresh);return rc;}
    avcodec_free_context(&d->codec);d->codec=fresh;
    av_packet_unref(d->packet);av_frame_unref(d->frame);d->flushed=0;d->have_frame=0;
    if(d->audio)avcodec_flush_buffers(d->audio);
    d->audio_suppress=1;
    for(int64_t n=0;n<=index;n++){
        rc=NativeBinkNextFrame(d,out);
        if(rc!=1){d->have_frame=0;d->audio_suppress=0;return rc<0?rc:AVERROR_EOF;}
    }
    d->audio_suppress=0;
    return 1;
}

int NativeBinkGetPlaneInfo(NativeBinkDecoder *d,int plane,int *row_bytes,int *rows) {
    if(!d||!d->have_frame||!row_bytes||!rows||plane<0||plane>=4)return AVERROR(EINVAL);
    AVFrame *f=d->frame;
    int lines[4]={0};ptrdiff_t strides[4]={0};size_t sizes[4]={0};
    int rc=av_image_fill_linesizes(lines,f->format,f->width);
    if(rc<0)return rc;
    for(int i=0;i<4;i++)strides[i]=lines[i];
    rc=av_image_fill_plane_sizes(sizes,f->format,f->height,strides);
    if(rc<0)return rc;
    if(lines[plane]<=0||!sizes[plane]||!f->data[plane]||sizes[plane]%(size_t)lines[plane]||
        sizes[plane]/(size_t)lines[plane]>INT_MAX)return AVERROR(EINVAL);
    *row_bytes=lines[plane];*rows=(int)(sizes[plane]/(size_t)lines[plane]);
    return 0;
}
int NativeBinkCopyPlane(NativeBinkDecoder *d,int plane,uint8_t *out,int stride,uint64_t capacity) {
    int bytes=0,rows=0;
    if(!out)return AVERROR(EINVAL);
    int rc=NativeBinkGetPlaneInfo(d,plane,&bytes,&rows);
    if(rc<0)return rc;
    if(stride<bytes||(uint64_t)(rows-1)*(uint64_t)stride+(uint64_t)bytes>capacity)return AVERROR(EINVAL);
    int src=d->frame->linesize[plane];
    if(src>-bytes&&src<bytes)return AVERROR_INVALIDDATA;
    for(int y=0;y<rows;y++)memcpy(out+(size_t)y*stride,d->frame->data[plane]+(ptrdiff_t)y*src,bytes);
    return 0;
}
