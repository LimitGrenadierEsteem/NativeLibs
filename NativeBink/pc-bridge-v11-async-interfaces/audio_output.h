// PC-only PCM output. No calls into the console audio ABI.
#pragma once
#include <mmsystem.h>
#include <list>
#include <cmath>
#include <algorithm>
struct PcMovieAudio {
 struct Block {WAVEHDR header{}; std::vector<int16_t> samples; unsigned frames=0;};
 HWAVEOUT device=nullptr;
 std::list<Block> queue;
 unsigned rate=0,channels=0;
 uint64_t queued=0,submitted=0,dropped=0,completed=0,played_before_reset=0;
 unsigned peak_pcm=0;
 bool started=false,paused=false,failed=false;
 ~PcMovieAudio(){close();}
 void reap(){
  while(!queue.empty()&&(queue.front().header.dwFlags&WHDR_DONE)){
   auto& b=queue.front();
   if(waveOutUnprepareHeader(device,&b.header,sizeof(WAVEHDR))!=MMSYSERR_NOERROR)break;
   queued-=b.frames;completed+=b.frames;queue.pop_front();
  }
 }
 void flush(){
  if(!device)return;
  played_before_reset=played();waveOutReset(device);reap();
  if(started&&!paused)waveOutRestart(device);else waveOutPause(device);
 }
 void close(){
  if(!device)return;
  played_before_reset=played();waveOutReset(device);reap();
  if(!queue.empty()) {
   // Reset synchronously returns all pending headers. Retain buffers
   // until unprepared; never free a buffer still owned by the driver.
   for(auto& b:queue)waveOutUnprepareHeader(device,&b.header,sizeof(WAVEHDR));
   queue.clear();queued=0;
  }
  waveOutClose(device);device=nullptr;
 }
 void start(){started=true;if(device&&!paused)waveOutRestart(device);}
 void pause(bool p){paused=p;if(device){if(p||!started)waveOutPause(device);else waveOutRestart(device);}}
 static int sink(void* ctx,const float* pcm,int frames,int ch,int hz) noexcept{
  auto& a=*static_cast<PcMovieAudio*>(ctx);
  try{a.submit(pcm,frames,ch,hz);}catch(...){a.failed=true;}
  // Audio endpoint failure must not stop video decoding.
  return 0;
 }
 void submit(const float* pcm,int frames,int ch,int hz){
  if(failed||!pcm||frames<1||frames>65536||ch<1||ch>2||hz<8000||hz>192000){if(frames>0)dropped+=frames;return;}
  if(device&&(rate!=unsigned(hz)||channels!=unsigned(ch)))close();
  if(!device){
   WAVEFORMATEX fmt{};fmt.wFormatTag=WAVE_FORMAT_PCM;fmt.nChannels=WORD(ch);fmt.nSamplesPerSec=hz;
   fmt.wBitsPerSample=16;fmt.nBlockAlign=WORD(ch*2);fmt.nAvgBytesPerSec=hz*fmt.nBlockAlign;
   auto rc=waveOutOpen(&device,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL);
   if(rc!=MMSYSERR_NOERROR){device=nullptr;failed=true;fprintf(stderr,"[native-bink-audio] output open failed mm=%u\n",unsigned(rc));return;}
   rate=hz;channels=ch;if(!started||paused)waveOutPause(device);
   fprintf(stderr,"[native-bink-audio] opened %u Hz %u channels\n",rate,channels);
  }
  reap();
  // Bounded queue: don't stall the renderer when movie frames are
  // decoded in a burst. Overflow is reported rather than hidden.
  if(queued+uint64_t(frames)>uint64_t(rate)*2||queue.size()>=128){dropped+=frames;return;}
  queue.emplace_back();auto& b=queue.back();
  try{b.samples.resize(size_t(frames)*ch);}catch(...){queue.pop_back();throw;}
  for(size_t i=0;i<b.samples.size();++i){
   float v=std::isfinite(pcm[i])?std::max(-1.f,std::min(1.f,pcm[i])):0.f;
   b.samples[i]=int16_t(std::lround(v*32767.f));
   peak_pcm=std::max(peak_pcm,unsigned(std::abs(int(b.samples[i]))));
  }
  b.frames=frames;b.header.lpData=reinterpret_cast<LPSTR>(b.samples.data());b.header.dwBufferLength=DWORD(b.samples.size()*sizeof(int16_t));
  auto rc=waveOutPrepareHeader(device,&b.header,sizeof(WAVEHDR));
  if(rc!=MMSYSERR_NOERROR){queue.pop_back();failed=true;return;}
  rc=waveOutWrite(device,&b.header,sizeof(WAVEHDR));
  if(rc!=MMSYSERR_NOERROR){waveOutUnprepareHeader(device,&b.header,sizeof(WAVEHDR));queue.pop_back();failed=true;return;}
  queued+=frames;submitted+=frames;
 }
 uint64_t played(){
  if(!device)return played_before_reset;
  MMTIME t{};t.wType=TIME_SAMPLES;
  return waveOutGetPosition(device,&t,sizeof(t))==MMSYSERR_NOERROR&&t.wType==TIME_SAMPLES?played_before_reset+t.u.sample:played_before_reset;
 }
};
