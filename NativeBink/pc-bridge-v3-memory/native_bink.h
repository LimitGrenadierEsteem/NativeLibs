#ifndef NATIVE_BINK_H
#define NATIVE_BINK_H
#include <stdint.h>
#ifdef _WIN32
#ifdef NATIVE_BINK_BUILD
#define NB_API __declspec(dllexport)
#else
#define NB_API __declspec(dllimport)
#endif
#else
#define NB_API
#endif
#ifdef __cplusplus
extern "C" {
#endif
// Separate PC decoder ABI, not RAD's proprietary Bink handle layout.
// Callbacks return bytes read or a negative error; 0 means EOF.
// Seek supports SEEK_SET/CUR/END and optionally 0x10000 (file size).
// The caller retains the file and context for the decoder's lifetime.
typedef int (*NBRead)(void*,uint8_t*,int);
typedef int64_t (*NBSeek)(void*,int64_t,int);
typedef struct NativeBinkDecoder NativeBinkDecoder;
typedef struct {
    uint32_t width,height;
    int32_t fps_num,fps_den;
    int64_t frame_count;
} NativeBinkInfo;
typedef struct {
    uint32_t width,height;
    int32_t pixel_format; // AVPixelFormat from the supplied SDK headers.
    int64_t timestamp;
    int32_t packed_bytes;
} NativeBinkFrame;
NB_API int NativeBinkOpen(NBRead read,NBSeek seek,void* context,NativeBinkDecoder** out);
NB_API int NativeBinkGetInfo(NativeBinkDecoder* decoder,NativeBinkInfo* out);
// 1: frame; 0: EOF; negative: error. Frame data valid until next call/close.
NB_API int NativeBinkNextFrame(NativeBinkDecoder* decoder,NativeBinkFrame* out);
// Pack the current video frame (no alignment padding) into a caller buffer.
NB_API int NativeBinkCopyFrame(NativeBinkDecoder* decoder,uint8_t* out,int capacity);
// Seek to a zero-based frame and return it as the current decoded frame.
NB_API int NativeBinkSeekFrame(NativeBinkDecoder* decoder,int64_t index,NativeBinkFrame* out);
// Describe/copy one tightly packed decoded plane into a caller-owned strided buffer.
NB_API int NativeBinkGetPlaneInfo(NativeBinkDecoder* decoder,int plane,int* row_bytes,int* rows);
NB_API int NativeBinkCopyPlane(NativeBinkDecoder* decoder,int plane,uint8_t* out,int stride,uint64_t capacity);
// PC extension: interleaved float PCM, callback consumes it before returning.
typedef int (*NBAudioSink)(void*, const float*, int samples, int channels, int sample_rate);
NB_API int NativeBinkAudioTrackCount(NativeBinkDecoder*);
NB_API int NativeBinkSetAudioSink(NativeBinkDecoder*,uint32_t track,NBAudioSink,void*);
NB_API int NativeBinkSetAudioGain(NativeBinkDecoder*,float gain);
NB_API int NativeBinkGetKeyFrame(NativeBinkDecoder*,int64_t index,int mode,int64_t* out);
NB_API void NativeBinkClose(NativeBinkDecoder* decoder);
#ifdef __cplusplus
}
#endif
#endif
