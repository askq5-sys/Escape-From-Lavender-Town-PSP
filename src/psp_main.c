#include <pspkernel.h>
#include <pspsysmem.h>
#include <pspdisplay.h>
#include <pspge.h>
#ifdef LAV_DMA
#include <pspdmac.h>
#endif
#include <pspimpose.h>
#include <pspctrl.h>
#include <pspaudio.h>
#include <psputility.h>
#include <pspdebug.h>
#include <psppower.h>
#include <pspiofilemgr.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include "game.h"
#include "audio_data.h"
#include "mp3_stream.h"
#include "controls.h"
#include "audio_mix.h"
#define NFRAME 1024
PSP_MODULE_INFO("Escape From Lavender Town", PSP_MODULE_USER, 1, 1);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
/* Fixed heap: 7 MiB visual assets plus allocation margin on PSP-1000. */
PSP_HEAP_SIZE_KB(12288);
#define VOICES 12
#define COMMANDS 64
#define SCREEN_W 480
#define SCREEN_H 272
#define PITCH 512
#define FRAME_BYTES (PITCH*SCREEN_H*4u)
static volatile int running=1;
static volatile int audio_failed=0;
static uint32_t display_buffer[PITCH*SCREEN_H] __attribute__((aligned(64)));
static int16_t mixout[2][NFRAME*2] __attribute__((aligned(64)));
static int16_t readbuf[NFRAME*2] __attribute__((aligned(64)));
static int32_t sum[NFRAME*2];
static SceUID semaphore=-1,audio_thread=-1;
static int audio_channel=-1;
typedef struct{FILE *fp;LavMp3 *mp3;const int16_t *cached;int sid,loop;unsigned frames,age;int last_l,last_r;const int16_t *first;char buffer[32768];} Voice;
static int16_t short21[3728],short22[4224];
static int cache21_ok,cache22_ok;
static unsigned char *audio_cache[27];
/* Optional long-track buffers outside the fixed C heap. */
static SceUID long_cache_blocks[2]={-1,-1};
static const int long_cache_ids[2]={16,19};
/* These four tracks start once during the story. Open and decode their first
 * block before starting the real-time mixer, not at the scene boundary. */
typedef struct { FILE *fp; LavMp3 *mp3; int16_t first[NFRAME*2]; } PreparedTrack;
static PreparedTrack prepared[4];
static const int prepared_ids[4]={19,16,18,26};
static void free_prepared(void){
 for(int i=0;i<4;i++){PreparedTrack *p=&prepared[i];lav_mp3_close(p->mp3);p->mp3=NULL;if(p->fp)fclose(p->fp);p->fp=NULL;}
}
static void prepare_tracks(void){
 for(int i=0;i<4;i++){
  int id=prepared_ids[i],er=0;const AudioInfo *a=&audio_info[id];PreparedTrack *p=&prepared[i];
  if(audio_cache[id])p->mp3=lav_mp3_open_memory(audio_cache[id],a->bytes,a->channels,(unsigned)a->frames,&er);
  else {char path[64];snprintf(path,sizeof path,"data/a%02d.mp3",id);p->fp=fopen(path,"rb");if(p->fp)p->mp3=lav_mp3_open(p->fp,a->channels,(unsigned)a->frames,&er);}
  if(p->mp3&&lav_mp3_read(p->mp3,p->first,NFRAME)==NFRAME){continue;}
  lav_mp3_close(p->mp3);p->mp3=NULL;if(p->fp)fclose(p->fp);p->fp=NULL;
 }
}
static int voice_active(const Voice *v){return v->fp||v->mp3||v->cached;}
/* Preload small assets; optionally cache both long tracks in free user RAM. */
static void preload_audio(void){
 for(int id=16;id<=26;id++){
  const AudioInfo *a=&audio_info[id];if(id==16||id==19||id==21||id==22)continue;
  unsigned char *buf=malloc(a->bytes);if(!buf)continue;
  char path[64];snprintf(path,sizeof path,"data/a%02d.%s",id,a->mp3?"mp3":"pcm");
  FILE *f=fopen(path,"rb");if(!f){free(buf);continue;}
  size_t got=fread(buf,1,a->bytes,f);fclose(f);
  if(got!=a->bytes){free(buf);continue;}audio_cache[id]=buf;
 }
 /* Allocate long compressed tracks only if user partition memory has room.
  * A temporary 2 MiB guard leaves space for threads/system allocations.
  * The 12 MiB C heap is unchanged; failure simply retains streaming. */
 SceUID reserve=sceKernelAllocPartitionMemory(2,"lav_cache_guard",PSP_SMEM_Low,2u*1024u*1024u,NULL);
 if(reserve>=0){
  for(int i=0;i<2;i++){
   int id=long_cache_ids[i];const AudioInfo *a=&audio_info[id];
   SceUID block=sceKernelAllocPartitionMemory(2,"lav_mp3_cache",PSP_SMEM_Low,a->bytes,NULL);
   if(block<0)continue;
   unsigned char *buf=sceKernelGetBlockHeadAddr(block);
   char path[64];snprintf(path,sizeof path,"data/a%02d.mp3",id);
   FILE *f=buf?fopen(path,"rb"):NULL;size_t got=f?fread(buf,1,a->bytes,f):0;if(f)fclose(f);
   if(got==a->bytes){audio_cache[id]=buf;long_cache_blocks[i]=block;}
   else sceKernelFreePartitionMemory(block);
  }
  sceKernelFreePartitionMemory(reserve);
 }
}
static void free_audio_cache(void){
 for(int i=0;i<2;i++)if(long_cache_blocks[i]>=0){sceKernelFreePartitionMemory(long_cache_blocks[i]);audio_cache[long_cache_ids[i]]=NULL;long_cache_blocks[i]=-1;}
 for(int id=16;id<=26;id++){free(audio_cache[id]);audio_cache[id]=NULL;}
}
static int cache_sound(int id,int16_t *buf,unsigned n){char path[64];snprintf(path,sizeof path,"data/a%02d.pcm",id);FILE *f=fopen(path,"rb");if(!f)return 0;size_t got=fread(buf,sizeof *buf,n,f);fclose(f);return got==n;}
typedef struct{SoundCommand cmd;int sid;} Cmd;
static Voice voices[VOICES];
static Cmd commands[COMMANDS];
static unsigned readq,writeq;
static void close_voice(Voice *v){lav_mp3_close(v->mp3);v->mp3=NULL;if(v->fp)fclose(v->fp);v->fp=NULL;v->cached=NULL;v->first=NULL;}
static void retire_voice(Voice *v){if(voice_active(v))mix_tail(sum,v->last_l,v->last_r);close_voice(v);v->last_l=v->last_r=0;v->age=0;}
static void sound_command(SoundCommand command,int id){
 if(semaphore<0||audio_failed)return;
 if(sceKernelWaitSema(semaphore,1,NULL)<0)return;
 unsigned n=(writeq+1)%COMMANDS;
 if(n!=readq){commands[writeq]=(Cmd){command,id};writeq=n;}
 sceKernelSignalSema(semaphore,1);
}
static void apply(Cmd c){if(c.cmd==SOUND_STOP_ALL){for(int i=0;i<VOICES;i++)retire_voice(&voices[i]);return;}
 if(c.sid<0||c.sid>=27||!audio_info[c.sid].frames)return;
 int slot=-1;for(int i=0;i<VOICES;i++)if(voice_active(&voices[i])&&voices[i].sid==c.sid){slot=i;break;}if(slot<0)for(int i=0;i<VOICES;i++)if(!voice_active(&voices[i])){slot=i;break;}if(slot<0)for(int i=0;i<VOICES;i++)if(!voices[i].loop){slot=i;break;}
 if(slot<0)return;
 Voice *v=&voices[slot];retire_voice(v);v->sid=c.sid;v->loop=c.cmd==SOUND_LOOP;v->frames=0;
 if(c.sid==21&&cache21_ok)v->cached=short21;else if(c.sid==22&&cache22_ok)v->cached=short22;
 if(v->cached)return;
 for(int i=0;i<4;i++)if(prepared_ids[i]==c.sid&&prepared[i].mp3){
  PreparedTrack *p=&prepared[i];v->mp3=p->mp3;v->fp=p->fp;v->first=p->first;p->mp3=NULL;p->fp=NULL;return;
 }
 if(audio_cache[c.sid]){
  const AudioInfo *a=&audio_info[c.sid];
  if(!a->mp3){v->cached=(const int16_t *)audio_cache[c.sid];return;}
  int er=0;v->mp3=lav_mp3_open_memory(audio_cache[c.sid],a->bytes,a->channels,(unsigned)a->frames,&er);
  if(v->mp3)return;
 }
 char path[64];snprintf(path,sizeof path,"data/a%02d.%s",c.sid,audio_info[c.sid].mp3?"mp3":"pcm");
 v->fp=fopen(path,"rb");
 if(v->fp){setvbuf(v->fp,v->buffer,_IOFBF,sizeof v->buffer);if(audio_info[c.sid].mp3){int er=0;v->mp3=lav_mp3_open(v->fp,audio_info[c.sid].channels,(unsigned)audio_info[c.sid].frames,&er);if(!v->mp3)close_voice(v);}}
}
static void drain_commands(void){Cmd local[COMMANDS];int n=0;if(sceKernelWaitSema(semaphore,1,NULL)<0)return;while(readq!=writeq){local[n++]=commands[readq];readq=(readq+1)%COMMANDS;}sceKernelSignalSema(semaphore,1);for(int i=0;i<n;i++){
 apply(local[i]);
 }}
static int audio_worker(SceSize args,void *arg){(void)args;(void)arg;int index=0,errors=0,limiter_gain=MIX_UNITY;
 while(running&&!audio_failed){
  memset(sum,0,sizeof sum);drain_commands();
  for(int i=0;i<VOICES;i++){Voice *v=&voices[i];if(!voice_active(v))continue;const AudioInfo *a=&audio_info[v->sid];unsigned start=v->frames;int frames=0;const int16_t *samples=readbuf;
   /* Cached PCM can be mixed directly when the requested block is contiguous.
    * The rare looping block that crosses EOF still uses the old copy path. */
   if(v->cached&&(!v->loop||(unsigned)a->frames-v->frames>=NFRAME)){
    unsigned left=(unsigned)a->frames-v->frames;frames=(int)(left<NFRAME?left:NFRAME);
    samples=v->cached+v->frames*a->channels;v->frames+=(unsigned)frames;
    if(v->frames==(unsigned)a->frames){if(v->loop)v->frames=0;else close_voice(v);}
   }
   else if(v->cached){while(frames<NFRAME){unsigned left=(unsigned)a->frames-v->frames;unsigned n=left<(unsigned)(NFRAME-frames)?left:(unsigned)(NFRAME-frames);memcpy(readbuf+frames*a->channels,v->cached+v->frames*a->channels,n*a->channels*sizeof(int16_t));frames+=(int)n;v->frames+=n;if(v->frames==(unsigned)a->frames){if(v->loop)v->frames=0;else{close_voice(v);break;}}}}
   else if(v->mp3){if(v->first){memcpy(readbuf,v->first,NFRAME*a->channels*sizeof(int16_t));v->first=NULL;v->frames+=NFRAME;frames=NFRAME;}
   while(frames<NFRAME){unsigned left=(unsigned)a->frames-v->frames;int want=(int)left<NFRAME-frames?(int)left:NFRAME-frames;
    if(want){int n=lav_mp3_read(v->mp3,readbuf+frames*a->channels,want);if(n<0){close_voice(v);break;}frames+=n;v->frames+=(unsigned)n;if(n!=want){close_voice(v);break;}}
    if(v->frames==(unsigned)a->frames){if(!v->loop){close_voice(v);break;}int rr=lav_mp3_rewind(v->mp3);if(rr){close_voice(v);break;}v->frames=0;}
   }}
   else {while(frames<NFRAME){int n=(int)fread(readbuf+frames*a->channels,a->channels*2,NFRAME-frames,v->fp);frames+=n;if(frames==NFRAME)break;
    if(ferror(v->fp)){close_voice(v);break;}
    if(v->loop){if(fseek(v->fp,0,SEEK_SET)!=0){close_voice(v);break;}if(!n){int probe=(int)fread(readbuf+frames*a->channels,a->channels*2,1,v->fp);if(!probe){close_voice(v);break;}frames++;}}
    else{v->frames+=frames;close_voice(v);break;}}
   if(v->fp)v->frames+=frames;}mix_accumulate(sum,samples,frames,a->channels,a->gain,v->sid,start,(unsigned)a->frames,v->loop,&v->age,&v->last_l,&v->last_r);
   if(!voice_active(v))v->last_l=v->last_r=0;
  }
  int maxpeak=mix_peak(sum,NFRAME),target=mix_target(maxpeak);
  (void)mix_output(sum,mixout[index],NFRAME,&limiter_gain,target);
  sceKernelDcacheWritebackRange(mixout[index],sizeof mixout[index]);
  int rc=sceAudioOutputPannedBlocking(audio_channel,PSP_AUDIO_VOLUME_MAX,PSP_AUDIO_VOLUME_MAX,mixout[index]);index^=1;
  if(rc<0){if(++errors>=8){audio_failed=1;break;}sceKernelDelayThread(12000);}else errors=0;
 }
 for(int i=0;i<VOICES;i++)close_voice(&voices[i]);
 return 0;}
static int audio_start(void){cache21_ok=cache_sound(21,short21,3728);cache22_ok=cache_sound(22,short22,4224);audio_channel=sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL,NFRAME,PSP_AUDIO_FORMAT_STEREO);if(audio_channel<0)return 0;
 preload_audio();prepare_tracks();
 semaphore=sceKernelCreateSema("lavender_audio",0,1,1,NULL);if(semaphore<0)goto fail;
 audio_thread=sceKernelCreateThread("lavender_audio_thread",audio_worker,0x18,0x10000,PSP_THREAD_ATTR_USER,NULL);if(audio_thread<0)goto fail;int r=sceKernelStartThread(audio_thread,0,NULL);if(r<0)goto fail;return 1;
 fail:if(audio_thread>=0)sceKernelDeleteThread(audio_thread);if(semaphore>=0)sceKernelDeleteSema(semaphore);sceAudioChRelease(audio_channel);audio_thread=semaphore=audio_channel=-1;free_prepared();free_audio_cache();return 0;}
static void audio_stop(void){running=0;if(audio_thread>=0){SceUInt timeout=2000000;if(sceKernelWaitThreadEnd(audio_thread,&timeout)<0)return;sceKernelDeleteThread(audio_thread);}if(semaphore>=0)sceKernelDeleteSema(semaphore);if(audio_channel>=0)sceAudioChRelease(audio_channel);free_prepared();free_audio_cache();}
static int exit_callback(int a,int b,void *p){(void)a;(void)b;(void)p;running=0;return 0;}
static int cb_thread(SceSize a,void *b){(void)a;(void)b;SceUID cb=sceKernelCreateCallback("exit",exit_callback,NULL);if(cb>=0){sceKernelRegisterExitCallback(cb);sceKernelSleepThreadCB();}return 0;}
static void setup_exit(void){SceUID id=sceKernelCreateThread("callback",cb_thread,0x11,0x2000,PSP_THREAD_ATTR_USER,NULL);if(id>=0)sceKernelStartThread(id,0,NULL);}
static Controls controls;
static uint32_t raw_buttons, filtered_buttons;
static int home_disabled=0,home_attempted=0;
static int menu_open=0,menu_row=0,menu_capture=0,menu_ready=0,menu_gate=0;
static uint32_t menu_old=0;
static uint64_t menu_pulse_start=0;
static unsigned menu_pulse_step=0;
static const char *menu_message="Up/Down: Move   Left/Right: Change";
static void labels_update(void){game_set_control_labels(button_name(controls.bind[ACT_START]),button_name(controls.bind[ACT_MENU]));}
static void controls_load(void){controls=controls_default();if(!controls_read("controls.cfg",&controls))controls_read("controls.bak",&controls);labels_update();}
static void controls_commit(void){labels_update();int ok=controls_save(&controls);menu_message=ok?"Settings saved":"Save failed: check Memory Stick";}
/* Only suppress the system popup when HOME is a game action or during binding.
 * Restore system behavior outside these states, even on error/exit. */
static void home_mode(int want){if(want==home_attempted)return;home_attempted=want;int rc=sceImposeSetHomePopup(want?0:1);if(rc>=0)home_disabled=want;}
static void poll_buttons(void){
 SceCtrlData p={0};static uint32_t analog=0;
 if(sceCtrlPeekBufferPositive(&p,1)<=0){raw_buttons=filtered_buttons=0;return;}
 uint32_t b=p.Buttons&B_ALL;analog=analog_update(analog,p.Lx,p.Ly);b=(b&~B_ANALOG)|analog;raw_buttons=filtered_buttons=b;
}
static uint32_t get_keys(void){poll_buttons();return (raw_buttons&B_START)?K_START:0;}
static void menu_begin(void){menu_open=1;menu_row=0;menu_capture=0;menu_ready=0;menu_gate=1;menu_old=filtered_buttons;menu_message="Up/Down: Move   Left/Right: Change";}
static void menu_end(void){menu_open=0;menu_capture=0;menu_gate=1;}
static void menu_update(void){
 uint32_t b=filtered_buttons,press=b&~menu_old;menu_old=b;
 if(menu_gate){if(!raw_buttons&&!b)menu_gate=0;return;}
 if(menu_capture){if(raw_buttons&B_L){menu_capture=0;menu_gate=1;menu_message="Binding cancelled";return;}
  if(!menu_ready){if(!raw_buttons&&!b)menu_ready=1;return;}
  uint32_t candidate=press&~B_L;if(!candidate)return;
  if(candidate&(candidate-1)){menu_message="Press only one button";return;}
  if(controls_bind(&controls,menu_row-1,candidate)){menu_capture=0;menu_gate=1;controls_commit();}else menu_message="Unavailable or reserved button";return;}
 if(press&B_O){menu_end();return;}
 if(press&(B_UP|B_AUP))menu_row=(menu_row+6)%7;
 else if(press&(B_DOWN|B_ADOWN))menu_row=(menu_row+1)%7;
 if(menu_row==0&&(press&(B_LEFT|B_ALEFT|B_RIGHT|B_ARIGHT|B_X))){int direction=(press&(B_LEFT|B_ALEFT))?-1:1;controls_movement(&controls,(controls.movement+direction+3)%3);controls_commit();}
 else if(press&B_X){if(menu_row>=1&&menu_row<=4){menu_capture=1;menu_ready=0;menu_message="Press a button...";}
  else if(menu_row==5){controls=controls_default();controls_commit();menu_gate=1;}
  else if(menu_row==6)menu_end();}
}
static void menu_render(void){const char *labels[]={"Movement","Action","Start","Controls Menu","Cursed World","Reset to Defaults","Back"};const char *values[]={movement_name(controls.movement),button_name(controls.bind[0]),button_name(controls.bind[1]),button_name(controls.bind[2]),button_name(controls.bind[3]),NULL,NULL};game_render_controls(display_buffer,PITCH,SCREEN_W,SCREEN_H,labels,values,menu_row,menu_message,menu_capture,menu_pulse_step);}
static int set_cwd(int argc,char **argv){if(argc<1||!argv[0])return -1;char path[1024];int n=snprintf(path,sizeof path,"%s",argv[0]);if(n<0||n>=(int)sizeof path)return -1;char *p=strrchr(path,'/');if(p){*p=0;int r=chdir(path);if(r<0)return sceIoChdir(path);return 0;}return -1;}
static void error(const char *message){audio_failed=1;pspDebugScreenInit();pspDebugScreenPrintf("Escape From Lavender Town\n\n%s\n\nPress START to exit.\n",message);while(running&&!(get_keys()&K_START))sceDisplayWaitVblankStart();}
static int check_file(const char *path,unsigned expected){SceIoStat st;return sceIoGetstat(path,&st)>=0 && (unsigned long long)st.st_size==expected;}
/* IMMEDIATE is only valid after stride and format have been latched.
 * Queue a NEXTFRAME flip first, then wait for it to become active. */
static int present_frame(void *back){
 uintptr_t uncached=(uintptr_t)back|0x40000000u;
#ifdef LAV_DMA
 /* Flush the cached CPU source before handing it to the DMA engine. */
 sceKernelDcacheWritebackRange(display_buffer,FRAME_BYTES);
 if(sceDmacMemcpy((void *)uncached,display_buffer,FRAME_BYTES)!=0)memcpy((void *)uncached,display_buffer,FRAME_BYTES);
#else
 memcpy((void *)uncached,display_buffer,FRAME_BYTES);
#endif

 int rc=sceDisplaySetFrameBuf(back,PITCH,PSP_DISPLAY_PIXEL_FORMAT_8888,PSP_DISPLAY_SETBUF_NEXTFRAME);
 if(rc<0){return 0;}
 int vb=sceDisplayWaitVblankStart();
 if(vb<0){return 0;}
 void *actual=NULL;int stride=0,format=0;
 int gr=sceDisplayGetFrameBuf(&actual,&stride,&format,PSP_DISPLAY_SETBUF_IMMEDIATE);
 int match=gr>=0 && (((uintptr_t)actual&~(uintptr_t)0x40000000u)==((uintptr_t)back&~(uintptr_t)0x40000000u)) && stride==PITCH && format==PSP_DISPLAY_PIXEL_FORMAT_8888;
 if(!match){

  vb=sceDisplayWaitVblankStart();
  gr=sceDisplayGetFrameBuf(&actual,&stride,&format,PSP_DISPLAY_SETBUF_IMMEDIATE);
  match=vb>=0 && gr>=0 && (((uintptr_t)actual&~(uintptr_t)0x40000000u)==((uintptr_t)back&~(uintptr_t)0x40000000u)) && stride==PITCH && format==PSP_DISPLAY_PIXEL_FORMAT_8888;
 }

 return match;
}

int main(int argc,char **argv){set_cwd(argc,argv);
 controls_load();setup_exit();scePowerSetClockFrequency(222,222,111);sceCtrlSetSamplingCycle(0);sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
 int code=1;
 if(!check_file("data/visual.lz4",VISUAL_PACKED_SIZE)){error("Missing or wrong-sized data/visual.lz4.");goto done;}int audio_files=1;for(int i=16;i<=26;i++){char path[64];snprintf(path,sizeof path,"data/a%02d.%s",i,audio_info[i].mp3?"mp3":"pcm");if(!check_file(path,audio_info[i].bytes))audio_files=0;}
 if(!game_load_visual("data/visual.lz4")){error("Cannot load visual.lz4 (allocation, read or decode failed).");goto done;}
 void *base=sceGeEdramGetAddr();unsigned size=sceGeEdramGetSize();if(!base||size<2*FRAME_BYTES){error("Invalid VRAM address/size.");goto cleanup;}int rc=sceDisplaySetMode(0,SCREEN_W,SCREEN_H);if(rc<0){error("Display mode failed.");goto cleanup;}
 memset(display_buffer,0,sizeof display_buffer);
 if(!present_frame(base)){error("Initial display setup failed.");goto cleanup;}
 if(!audio_files||!audio_start())audio_failed=1;
 char nickname[64]={0};sceUtilityGetSystemParamString(PSP_SYSTEMPARAM_ID_STRING_NICKNAME,nickname,sizeof nickname);nickname[sizeof nickname-1]=0;Game g;game_init(&g,nickname,sound_command);
 Game last_drawn;int have_drawn=0;
 int index=1;uint64_t last=sceKernelGetSystemTimeWide(),acc=1000000;uint32_t pending=0,last_polled=0;
 while(running&&!g.quit){uint64_t now=sceKernelGetSystemTimeWide(),dt=now-last;last=now;
  if(dt>100000)dt=100000;
  acc+=dt*30;
  home_mode(g.room==10||(g.room==4&&controls.bind[ACT_CURSE]==B_HOME)||(menu_open&&menu_capture&&menu_row==4));
  poll_buttons();
  uint32_t keys=controls_keys(&controls,filtered_buttons,g.room,home_disabled);if(g.room==2&&(filtered_buttons&~B_HOME))keys|=K_CONFIRM;int steps=0,force_redraw=0;
  if(menu_open){int oldrow=menu_row,oldcapture=menu_capture;const char *oldmsg=menu_message;Controls oldcontrols=controls;menu_update();force_redraw=!menu_open||oldrow!=menu_row||oldcapture!=menu_capture||oldmsg!=menu_message||memcmp(&oldcontrols,&controls,sizeof controls)!=0;
   if(menu_capture){if(!oldcapture){menu_pulse_start=now;menu_pulse_step=0;}
    unsigned phase=(unsigned)(((now-menu_pulse_start)/33333u)%40u);
    if(phase!=menu_pulse_step){menu_pulse_step=phase;force_redraw=1;}}
   else menu_pulse_step=0;
   acc=0;pending=last_polled=0;g.previous=0;}
  else if(menu_gate){keys=0;pending=last_polled=0;g.previous=0;if(!raw_buttons&&!filtered_buttons)menu_gate=0;}
  else if(g.room==9&&(keys&K_MENU)&&!(last_polled&K_MENU)){menu_begin();force_redraw=1;acc=0;pending=last_polled=0;g.previous=0;}
  else {pending|=keys&~last_polled;last_polled=keys;}
  if(menu_open||force_redraw||menu_gate)keys=0;
  while(!menu_open&&!force_redraw&&acc>=1000000&&steps<3){uint32_t used=keys|pending;pending=0;
   game_step(&g,used);acc-=1000000;steps++;if(g.quit)break;}
  if(g.quit)break;
  if(force_redraw||(steps&&(!have_drawn||game_render_changed(&last_drawn,&g)))){
   if(menu_open){menu_render();have_drawn=0;}else{game_render(&g,display_buffer,PITCH,SCREEN_W,SCREEN_H);last_drawn=g;have_drawn=1;}
   void *back=(void *)((uintptr_t)base+index*FRAME_BYTES);
   if(!present_frame(back)){error("Display flip failed.");break;}index^=1;
  }else {sceDisplayWaitVblankStart();}}
 code=g.quit||!running?0:1;
 cleanup:home_mode(0);audio_stop();game_unload_visual();
 done:sceKernelExitGame();return code;
}
