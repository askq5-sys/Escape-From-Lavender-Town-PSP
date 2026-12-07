#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../src/audio_mix.h"
#define N 1024
/* Slow reference from the previous release; preserve all integer rounding. */
static int ref_sample(int sample,int gain,int sid,unsigned age,unsigned remaining,int loop){
 int v=sample*gain/32767;if(sid==21)v/=2;unsigned ramp=MIX_RAMP;
 if(age<MIX_RAMP)ramp=age;
 if(!loop&&remaining<ramp)ramp=remaining;
 if(ramp<MIX_RAMP)v=v*(int)ramp/MIX_RAMP;
 return v;
}
static int ref_output(const int32_t *sum,int16_t *out,int n,int *state,int target){
 int gain=*state,peak=0;
 for(int j=0;j<n;j++){
  if(gain>target){int d=gain-target;gain-=d>256?256:d;}
  else if(gain<target){int d=target-gain;gain+=d>4?4:d;}
  int l=sum[j*2]/2,r=sum[j*2+1]/2,m=mix_abs(l)>mix_abs(r)?mix_abs(l):mix_abs(r),g=gain;
  if(m>MIX_LIMIT){int safe=MIX_LIMIT*MIX_UNITY/m;if(g>safe){g=safe;gain=safe;}}
  l=l*g/MIX_UNITY;r=r*g/MIX_UNITY;out[j*2]=(int16_t)l;out[j*2+1]=(int16_t)r;
  if(mix_abs(l)>peak)peak=mix_abs(l);
  if(mix_abs(r)>peak)peak=mix_abs(r);
 }
 *state=gain;return peak;
}
static uint32_t random_u32(uint32_t *r){*r=*r*1664525u+1013904223u;return *r;}
static void equivalence(void){
 uint32_t rng=0xaabb1234u;int32_t a[N*2],b[N*2];int16_t src[N*2],oa[N*2],ob[N*2];
 for(int block=0;block<2000;block++){
  int count=(int)(random_u32(&rng)% (N+1)),channels=1+(block&1),loop=(block>>1)&1;
  unsigned start=random_u32(&rng)%200000u,total=start+(unsigned)count+(random_u32(&rng)%256u);
  unsigned age=random_u32(&rng)%129u,ref_age=age;
  int sid=(block%3)?21:25,gain=(block%4)?32767:(int)(random_u32(&rng)%32768u);
  int al=37,ar=-38,bl=al,br=ar;
  for(int i=0;i<N*2;i++){src[i]=(int16_t)(random_u32(&rng)>>16);a[i]=b[i]=(int32_t)(random_u32(&rng)%600001u)-300000;}
  for(int j=0;j<count;j++){
   unsigned remain=loop?MIX_RAMP:total-start-(unsigned)j-1;
   al=ref_sample(src[j*channels],gain,sid,age,remain,loop);
   ar=ref_sample(src[j*channels+channels-1],gain,sid,age,remain,loop);
   if(age<MIX_RAMP)age++;
   a[j*2]+=al;a[j*2+1]+=ar;
  }
  mix_accumulate(b,src,count,channels,gain,sid,start,total,loop,&ref_age,&bl,&br);
  assert(age==ref_age&&al==bl&&ar==br&&!memcmp(a,b,sizeof a));
  if(block%3==0)for(int i=0;i<N*2;i++)a[i]/=16;
  int peak=mix_peak(a,N),target=mix_target(peak),g1=(int)(random_u32(&rng)%32769u),g2=g1;
  if(block%4==0)g1=g2=target;
  int p1=ref_output(a,oa,N,&g1,target),p2=mix_output(a,ob,N,&g2,target);
  assert(p1==p2&&g1==g2&&!memcmp(oa,ob,sizeof oa));
 }
 puts("PASS: optimized mixer bit-exact against reference, 2000 varied blocks");
}
int main(void){
 int32_t sum[N*2]={0};int16_t out[N*2];int gain=MIX_UNITY;
 assert(mix_voice_sample(32767,32767,19,0,1000,1)==0);
 assert(mix_voice_sample(32767,32767,19,128,1000,1)==32767);
 assert(mix_voice_sample(32767,32767,21,128,1000,0)==16383);
 assert(mix_voice_sample(-32768,32767,25,128,0,0)==0);
 mix_tail(sum,12000,-12000);assert(sum[0]==12000&&sum[1]==-12000);assert(sum[254]==93&&sum[255]==-93&&sum[256]==0);
 int peak=mix_peak(sum,N);assert(peak==6000);assert(mix_output(sum,out,N,&gain,mix_target(peak))==6000);
 assert(out[0]==6000&&out[1]==-6000&&out[256]==0);
 for(int i=0;i<N*2;i++)sum[i]=(i&1)?-393216:393204;
 peak=mix_peak(sum,N);assert(peak==196608);assert(mix_output(sum,out,N,&gain,mix_target(peak))<=MIX_LIMIT);
 for(int i=0;i<N;i++){assert(out[2*i]>=0&&out[2*i]<=MIX_LIMIT);assert(out[2*i+1]<=0&&out[2*i+1]>=-MIX_LIMIT);assert(mix_abs(out[2*i]+out[2*i+1])<=2);}
 int prev=gain;memset(sum,0,sizeof sum);mix_output(sum,out,N,&gain,MIX_UNITY);assert(gain>prev&&gain<MIX_UNITY);
 uint32_t rng=1;for(int b=0;b<500;b++){for(int i=0;i<N*2;i++){rng=rng*1664525u+1013904223u;sum[i]=(int32_t)(rng%786433u)-393216;}peak=mix_peak(sum,N);assert(mix_output(sum,out,N,&gain,mix_target(peak))<=MIX_LIMIT);assert(gain>=0&&gain<=MIX_UNITY);}
 puts("PASS: mixer ramps, retrigger tail, typing headroom, linked limiter, release and 500 randomized blocks");equivalence();return 0;
}
