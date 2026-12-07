#ifndef LAV_AUDIO_MIX_H
#define LAV_AUDIO_MIX_H
#include <stdint.h>
/* A short 2.9-ms ramp suppresses discontinuities on sound replacement. */
#define MIX_RAMP 128
#define MIX_LIMIT 28000
#define MIX_UNITY 32768
static inline int mix_abs(int v){return v<0?-v:v;}
static inline int mix_voice_sample(int sample,int gain,int sid,unsigned age,unsigned remaining,int loop){
 int v=gain==32767?sample:sample*gain/32767;
 /* Typing clicks are frequent; reserve additional space for the music. */
 if(sid==21)v/=2;
 unsigned ramp=MIX_RAMP;
 if(age<MIX_RAMP)ramp=age;
 if(!loop&&remaining<ramp)ramp=remaining;
 if(ramp<MIX_RAMP)v=v*(int)ramp/MIX_RAMP;
 return v;
}
static inline void mix_tail(int32_t *sum,int l,int r){
 for(int j=0;j<MIX_RAMP;j++){
  int k=MIX_RAMP-j;
  sum[2*j]+=l*k/MIX_RAMP;sum[2*j+1]+=r*k/MIX_RAMP;
 }
}
/* Half-scale master gives 6 dB of headroom. Linked stereo limiter uses a
 * block peak for lookahead, a ramp on gain changes and a per-frame safety
 * ceiling. A slow release avoids pumping on repeated loud transients. */
static inline int mix_peak(const int32_t *sum,int n){
 int peak=0;for(int i=0;i<n*2;i++){int a=mix_abs(sum[i]/2);if(a>peak)peak=a;}return peak;
}
static inline int mix_target(int peak){return peak>MIX_LIMIT?MIX_LIMIT*MIX_UNITY/peak:MIX_UNITY;}
/* Split the common sustained section from the short fade boundaries.
 * Mono input is processed once, then added to both channels. */
static inline void mix_accumulate(int32_t *sum,const int16_t *src,int frames,int channels,int gain,int sid,unsigned start,unsigned total,int loop,unsigned *age,int *last_l,int *last_r){
 unsigned n=(unsigned)frames;int j=0;
 for(;j<frames&&*age<MIX_RAMP;j++){
  unsigned remain=loop?MIX_RAMP:(total>start+(unsigned)j?total-start-(unsigned)j-1:0);
  int l=mix_voice_sample(src[j*channels],gain,sid,*age,remain,loop);
  int r=channels==1?l:mix_voice_sample(src[j*2+1],gain,sid,*age,remain,loop);
  sum[j*2]+=l;sum[j*2+1]+=r;*last_l=l;*last_r=r;(*age)++;
 }
 if(!loop){unsigned left=total>start?total-start:0;n=left>MIX_RAMP?left-MIX_RAMP:0;if(n>(unsigned)frames)n=(unsigned)frames;}
 /* Full gain without a ramp: no per-sample state or division for most assets. */
 if(channels==1){
  for(;(unsigned)j<n;j++){int l=gain==32767?src[j]:src[j]*gain/32767;if(sid==21)l/=2;sum[j*2]+=l;sum[j*2+1]+=l;*last_l=*last_r=l;}
 }else{
  for(;(unsigned)j<n;j++){int l=src[j*2],r=src[j*2+1];if(gain!=32767){l=l*gain/32767;r=r*gain/32767;}if(sid==21){l/=2;r/=2;}sum[j*2]+=l;sum[j*2+1]+=r;*last_l=l;*last_r=r;}
 }
 for(;j<frames;j++){
  unsigned remain=loop?MIX_RAMP:(total>start+(unsigned)j?total-start-(unsigned)j-1:0);
  int l=mix_voice_sample(src[j*channels],gain,sid,*age,remain,loop);
  int r=channels==1?l:mix_voice_sample(src[j*2+1],gain,sid,*age,remain,loop);
  sum[j*2]+=l;sum[j*2+1]+=r;*last_l=l;*last_r=r;
 }
}
static inline int mix_output(const int32_t *sum,int16_t *out,int n,int *state,int target){
 int gain=*state,peak=0,j=0;
 /* Once gain reaches the block-wide safe target, no per-frame division or
  * limiter branch is needed. This is identical to the original limiter. */
 for(;j<n&&gain!=target;j++){
  if(gain>target){int d=gain-target;gain-=d>256?256:d;}
  else {int d=target-gain;gain+=d>4?4:d;}
  int l=sum[j*2]/2,r=sum[j*2+1]/2;
  if(gain>target){int m=mix_abs(l)>mix_abs(r)?mix_abs(l):mix_abs(r);if(m>MIX_LIMIT){int safe=MIX_LIMIT*MIX_UNITY/m;if(gain>safe)gain=safe;}}
  l=l*gain/MIX_UNITY;r=r*gain/MIX_UNITY;
  out[j*2]=(int16_t)l;out[j*2+1]=(int16_t)r;
  if(mix_abs(l)>peak)peak=mix_abs(l);
  if(mix_abs(r)>peak)peak=mix_abs(r);
 }
 if(gain==MIX_UNITY){for(int i=j*2;i<n*2;i++){int v=sum[i]/2;out[i]=(int16_t)v;if(mix_abs(v)>peak)peak=mix_abs(v);}}
 else {for(int i=j*2;i<n*2;i++){int v=(sum[i]/2)*gain/MIX_UNITY;out[i]=(int16_t)v;if(mix_abs(v)>peak)peak=mix_abs(v);}}
 *state=gain;return peak;
}
#endif
