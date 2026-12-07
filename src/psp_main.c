#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspge.h>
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
#include <stdarg.h>
#include <errno.h>
#include "game.h"
#include "audio_data.h"
#include "mp3_stream.h"
#include "shot_combo.h"
#include "controls.h"
PSP_MODULE_INFO("Escape From Lavender Town", PSP_MODULE_USER, 1, 9);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
/* Fixed heap: 7 MiB visual assets plus allocation margin on PSP-1000. */
PSP_HEAP_SIZE_KB(12288);
#define NFRAME 512
#define VOICES 12
#define COMMANDS 64
#define SCREEN_W 480
#define SCREEN_H 272
#define PITCH 512
#define FRAME_BYTES (PITCH*SCREEN_H*4u)
#define VISUAL_EXPECTED 7081960u
static volatile int running=1;
static volatile int audio_failed=0;
static SceUID logfd=-1,logsem=-1;
static uint64_t start_us;
static int raw_exit,verbose=0;
static uint32_t display_buffer[PITCH*SCREEN_H] __attribute__((aligned(64)));
static int16_t mixout[2][NFRAME*2] __attribute__((aligned(64)));
static int16_t readbuf[NFRAME*2] __attribute__((aligned(64)));
static int32_t sum[NFRAME*2];
static SceUID semaphore=-1,audio_thread=-1;
static int audio_channel=-1;
typedef struct{FILE *fp;LavMp3 *mp3;const int16_t *cached;int sid,loop;unsigned frames;char buffer[32768];} Voice;
static int16_t short21[3728],short22[4224];
static int cache21_ok,cache22_ok;
static unsigned short_commands;
static int voice_active(const Voice *v){return v->fp||v->cached;}
static int short_id(int id){return id==21||id==22;}
static int cache_sound(int id,int16_t *buf,unsigned n){char path[64];snprintf(path,sizeof path,"data/a%02d.pcm",id);FILE *f=fopen(path,"rb");if(!f)return 0;size_t got=fread(buf,sizeof *buf,n,f);fclose(f);return got==n;}
typedef struct{SoundCommand cmd;int sid;} Cmd;
static Voice voices[VOICES];
static Cmd commands[COMMANDS];
static unsigned readq,writeq;
static char logpath[1024];
static volatile int screenshot_request=0;
static unsigned screenshot_count=0;
static char screenshot_path[1024];
static void logmsg(const char *tag,const char *fmt,...){
 if(logfd<0||logsem<0)return;
 if(sceKernelWaitSema(logsem,1,NULL)<0)return;
 char line[768]; unsigned long long t=(unsigned long long)(sceKernelGetSystemTimeWide()-start_us);
 int n=snprintf(line,sizeof line,"%llu.%03llu [%s] ",t/1000000,t/1000%1000,tag);
 if(n>0 && n<(int)sizeof line-2){va_list ap;va_start(ap,fmt);int m=vsnprintf(line+n,sizeof line-n-1,fmt,ap);va_end(ap);if(m<0)m=0;if(m>(int)sizeof line-n-2)m=sizeof line-n-2;n+=m;line[n++]='\n';
  int off=0;while(off<n){int r=sceIoWrite(logfd,line+off,n-off);if(r<=0)break;off+=r;}}
 sceKernelSignalSema(logsem,1);
}
static int flag(const char *path){SceIoStat st;return sceIoGetstat(path,&st)>=0;}
static int log_open_at(const char *path){
 char prev[1024];int n=snprintf(prev,sizeof prev,"%s.prev",path);if(n<0||n>=(int)sizeof prev)return 0;
 sceIoRemove(prev);sceIoRename(path,prev);logfd=sceIoOpen(path,PSP_O_WRONLY|PSP_O_CREAT|PSP_O_TRUNC,0777);
 if(logfd<0)return 0;
 snprintf(logpath,sizeof logpath,"%s",path);return 1;
}
static void init_log(void){start_us=sceKernelGetSystemTimeWide();logsem=sceKernelCreateSema("lavender_log",0,1,1,NULL);if(logsem<0)return;
 if(!log_open_at("lavender.log")&&!log_open_at("ms0:/lavender.log"))log_open_at("ef0:/lavender.log");
}
static void result(const char *what,int rc){logmsg(rc<0?"ERROR":"INIT","%s rc=%d (0x%08x)",what,rc,(unsigned)rc);}
static void close_voice(Voice *v,const char *why){if(voice_active(v)&&(verbose||!short_id(v->sid)))logmsg("AUDIO","close id=%d frames=%u reason=%s",v->sid,v->frames,why);lav_mp3_close(v->mp3);v->mp3=NULL;if(v->fp)fclose(v->fp);v->fp=NULL;v->cached=NULL;}
static void sound_command(SoundCommand command,int id){
 if(semaphore<0||audio_failed){logmsg("AUDIO","ignored cmd=%d id=%d (disabled)",command,id);return;}
 int r=sceKernelWaitSema(semaphore,1,NULL);if(r<0){result("audio queue wait",r);return;}unsigned n=(writeq+1)%COMMANDS;int ok=n!=readq;
 if(ok){commands[writeq]=(Cmd){command,id};writeq=n;}sceKernelSignalSema(semaphore,1);if(verbose||!short_id(id)||!ok)logmsg(ok?"AUDIO":"ERROR","queue cmd=%d id=%d accepted=%d",command,id,ok);
}
static void apply(Cmd c){if(c.cmd==SOUND_STOP_ALL){for(int i=0;i<VOICES;i++)close_voice(&voices[i],"stop all");return;}
 if(c.sid<0||c.sid>=27||!audio_info[c.sid].frames){logmsg("ERROR","invalid sound id=%d",c.sid);return;}
 int slot=-1;for(int i=0;i<VOICES;i++)if(voice_active(&voices[i])&&voices[i].sid==c.sid){slot=i;break;}if(slot<0)for(int i=0;i<VOICES;i++)if(!voice_active(&voices[i])){slot=i;break;}if(slot<0)for(int i=0;i<VOICES;i++)if(!voices[i].loop){slot=i;break;}
 if(slot<0){logmsg("ERROR","no free voice id=%d",c.sid);return;}Voice *v=&voices[slot];close_voice(v,"replace");char path[64];snprintf(path,sizeof path,"data/a%02d.%s",c.sid,audio_info[c.sid].mp3?"mp3":"pcm");errno=0;v->sid=c.sid;v->loop=c.cmd==SOUND_LOOP;v->frames=0;
 if(c.sid==21&&cache21_ok)v->cached=short21;else if(c.sid==22&&cache22_ok)v->cached=short22;
 if(v->cached){short_commands++;if(verbose)logmsg("AUDIO","cached start id=%d slot=%d loop=%d",c.sid,slot,v->loop);return;}
 v->fp=fopen(path,"rb");
 if(v->fp){int rc=setvbuf(v->fp,v->buffer,_IOFBF,sizeof v->buffer);if(audio_info[c.sid].mp3){int er=0;v->mp3=lav_mp3_open(v->fp,audio_info[c.sid].channels,(unsigned)audio_info[c.sid].frames,&er);if(!v->mp3){logmsg("ERROR","MP3 open id=%d rc=%d",c.sid,er);close_voice(v,"MP3 open failed");return;}}logmsg("AUDIO","open id=%d slot=%d loop=%d channels=%d gain=%d buffer_rc=%d codec=%s",c.sid,slot,v->loop,audio_info[c.sid].channels,audio_info[c.sid].gain,rc,v->mp3?"MP3":"PCM");}else logmsg("ERROR","fopen %s errno=%d",path,errno);
}
static void drain_commands(void){Cmd local[COMMANDS];int n=0;int r=sceKernelWaitSema(semaphore,1,NULL);if(r<0){result("audio drain wait",r);return;}while(readq!=writeq){local[n++]=commands[readq];readq=(readq+1)%COMMANDS;}sceKernelSignalSema(semaphore,1);for(int i=0;i<n;i++)apply(local[i]);}
static int audio_worker(SceSize args,void *arg){(void)args;(void)arg;unsigned block=0,clips=0,limited=0,late=0;int index=0,errors=0,peak=0;logmsg("AUDIO","worker entered thread=%d",sceKernelGetThreadId());
 while(running&&!audio_failed){uint64_t t=sceKernelGetSystemTimeWide();drain_commands();memset(sum,0,sizeof sum);int active=0;
  for(int i=0;i<VOICES;i++){Voice *v=&voices[i];if(!voice_active(v))continue;active++;const AudioInfo *a=&audio_info[v->sid];int frames=0;
   if(v->cached){while(frames<NFRAME){unsigned left=(unsigned)a->frames-v->frames;unsigned n=left<(unsigned)(NFRAME-frames)?left:(unsigned)(NFRAME-frames);memcpy(readbuf+frames*a->channels,v->cached+v->frames*a->channels,n*a->channels*sizeof(int16_t));frames+=(int)n;v->frames+=n;if(v->frames==(unsigned)a->frames){if(v->loop)v->frames=0;else{close_voice(v,"cached EOF");break;}}}}
   else if(v->mp3){while(frames<NFRAME){unsigned left=(unsigned)a->frames-v->frames;int want=(int)left<NFRAME-frames?(int)left:NFRAME-frames;
    if(want){int n=lav_mp3_read(v->mp3,readbuf+frames*a->channels,want);if(n<0){logmsg("ERROR","MP3 decode id=%d frame=%u",v->sid,v->frames);close_voice(v,"decode error");break;}frames+=n;v->frames+=(unsigned)n;if(n!=want){logmsg("ERROR","MP3 short read id=%d wanted=%d got=%d frame=%u",v->sid,want,n,v->frames);close_voice(v,"short decode");break;}}
    if(v->frames==(unsigned)a->frames){if(!v->loop){close_voice(v,"EOF");break;}int rr=lav_mp3_rewind(v->mp3);if(rr){logmsg("ERROR","MP3 rewind id=%d rc=%d",v->sid,rr);close_voice(v,"rewind failed");break;}v->frames=0;logmsg("AUDIO","MP3 loop id=%d",v->sid);}
   }}
   else {while(frames<NFRAME){int n=(int)fread(readbuf+frames*a->channels,a->channels*2,NFRAME-frames,v->fp);frames+=n;if(frames==NFRAME)break;
    if(ferror(v->fp)){logmsg("ERROR","PCM read id=%d errno=%d",v->sid,errno);close_voice(v,"read error");break;}
    if(v->loop){if(fseek(v->fp,0,SEEK_SET)!=0){logmsg("ERROR","PCM rewind id=%d errno=%d",v->sid,errno);close_voice(v,"seek error");break;}if(!n){int probe=(int)fread(readbuf+frames*a->channels,a->channels*2,1,v->fp);if(!probe){close_voice(v,"empty loop");break;}frames++;}}
    else{v->frames+=frames;close_voice(v,"EOF");break;}}
   if(v->fp)v->frames+=frames;}for(int j=0;j<frames;j++){int l=readbuf[j*a->channels],r=a->channels==2?readbuf[j*2+1]:l;sum[j*2]+=l*a->gain/32767;sum[j*2+1]+=r*a->gain/32767;}}
  int maxpeak=0;for(int i=0;i<NFRAME*2;i++){int v=sum[i]*3/4;int m=v<0?-v:v;if(m>maxpeak)maxpeak=m;}
  /* Preserve ordinary volume; attenuate only blocks which would clip. */
  int gain=maxpeak>32767?(32767*32768)/maxpeak:32768;if(gain<32768)limited++;
  for(int i=0;i<NFRAME*2;i++){int32_t v=sum[i]*3/4;if(gain<32768)v=(v*gain/32768);if(v>32767||v<-32768)clips++;int mag=v<0?-v:v;if(mag>peak)peak=mag;mixout[index][i]=v>32767?32767:v<-32768?-32768:v;}
  sceKernelDcacheWritebackRange(mixout[index],sizeof mixout[index]);uint64_t before=sceKernelGetSystemTimeWide();int rc=sceAudioOutputPannedBlocking(audio_channel,PSP_AUDIO_VOLUME_MAX,PSP_AUDIO_VOLUME_MAX,mixout[index]);uint64_t after=sceKernelGetSystemTimeWide();index^=1;block++;
  if(before-t>11610)late++;
  if(block<=8||block%86==0||rc<0||(verbose&&before-t>20000)) {logmsg(rc<0?"ERROR":"MIX","block=%u voices=%d peak=%d clips=%u limited_blocks=%u cached_triggers=%u late_blocks=%u prep_us=%llu output_us=%llu rc=0x%08x",block,active,peak,clips,limited,short_commands,late,(unsigned long long)(before-t),(unsigned long long)(after-before),(unsigned)rc);peak=0;clips=0;limited=0;late=0;}
  if(rc<0){if(++errors>=8){audio_failed=1;logmsg("ERROR","audio disabled after repeated output errors");break;}sceKernelDelayThread(12000);}else errors=0;
 }
 for(int i=0;i<VOICES;i++)close_voice(&voices[i],"worker exit");
 logmsg("AUDIO","worker exit blocks=%u",block);return 0;}
static int audio_start(void){cache21_ok=cache_sound(21,short21,3728);cache22_ok=cache_sound(22,short22,4224);logmsg("AUDIO","short PCM cache 21=%d 22=%d bytes=%u",cache21_ok,cache22_ok,(unsigned)(sizeof short21+sizeof short22));audio_channel=sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL,NFRAME,PSP_AUDIO_FORMAT_STEREO);result("sceAudioChReserve",audio_channel);if(audio_channel<0)return 0;
 semaphore=sceKernelCreateSema("lavender_audio",0,1,1,NULL);result("audio semaphore",semaphore);if(semaphore<0)goto fail;
 audio_thread=sceKernelCreateThread("lavender_audio_thread",audio_worker,0x18,0x10000,PSP_THREAD_ATTR_USER,NULL);result("audio thread create",audio_thread);if(audio_thread<0)goto fail;int r=sceKernelStartThread(audio_thread,0,NULL);result("audio thread start",r);if(r<0)goto fail;return 1;
 fail:if(audio_thread>=0)sceKernelDeleteThread(audio_thread);if(semaphore>=0)sceKernelDeleteSema(semaphore);sceAudioChRelease(audio_channel);audio_thread=semaphore=audio_channel=-1;return 0;}
static void audio_stop(void){running=0;if(audio_thread>=0){SceUInt timeout=2000000;int r=sceKernelWaitThreadEnd(audio_thread,&timeout);result("audio wait end",r);if(r<0){logmsg("ERROR","audio thread did not finish; skipping cleanup and exiting");return;}result("audio thread delete",sceKernelDeleteThread(audio_thread));}if(semaphore>=0)result("audio semaphore delete",sceKernelDeleteSema(semaphore));if(audio_channel>=0)result("audio channel release",sceAudioChRelease(audio_channel));}
static int exit_callback(int a,int b,void *p){(void)a;(void)b;(void)p;running=0;return 0;}
static int cb_thread(SceSize a,void *b){(void)a;(void)b;SceUID cb=sceKernelCreateCallback("exit",exit_callback,NULL);result("exit callback create",cb);if(cb>=0){result("exit callback register",sceKernelRegisterExitCallback(cb));sceKernelSleepThreadCB();}return 0;}
static void setup_exit(void){SceUID id=sceKernelCreateThread("callback",cb_thread,0x11,0x2000,PSP_THREAD_ATTR_USER,NULL);result("callback thread create",id);if(id>=0)result("callback thread start",sceKernelStartThread(id,0,NULL));}
static Controls controls;
static uint32_t raw_buttons, filtered_buttons;
static int home_disabled=0,home_attempted=0;
static int menu_open=0,menu_row=0,menu_capture=0,menu_ready=0,menu_gate=0;
static uint32_t menu_old=0;
static uint64_t menu_pulse_start=0;
static unsigned menu_pulse_step=0;
static const char *menu_message="Up/Down: Move   Left/Right: Change";
static void labels_update(void){game_set_control_labels(button_name(controls.bind[ACT_START]),button_name(controls.bind[ACT_MENU]));}
static void controls_load(void){controls=controls_default();int loaded=controls_read("controls.cfg",&controls)||controls_read("controls.bak",&controls);labels_update();logmsg("CONTROLS","loaded=%d movement=%d action=%x start=%x menu=%x curse=%x",loaded,controls.movement,(unsigned)controls.bind[0],(unsigned)controls.bind[1],(unsigned)controls.bind[2],(unsigned)controls.bind[3]);}
static void controls_commit(void){labels_update();int ok=controls_save(&controls);logmsg(ok?"CONTROLS":"ERROR","saved=%d movement=%d action=%x start=%x menu=%x curse=%x",ok,controls.movement,(unsigned)controls.bind[0],(unsigned)controls.bind[1],(unsigned)controls.bind[2],(unsigned)controls.bind[3]);menu_message=ok?"Settings saved":"Save failed: check Memory Stick";}
/* Only suppress the system popup when HOME is a game action or during binding.
 * Restore system behavior outside these states, even on error/exit. */
static void home_mode(int want){if(want==home_attempted)return;home_attempted=want;int rc=sceImposeSetHomePopup(want?0:1);if(rc>=0)home_disabled=want;logmsg(rc<0?"ERROR":"HOME","popup=%d rc=0x%08x home_enabled=%d",!want,(unsigned)rc,home_disabled);}
static void poll_buttons(void){
 SceCtrlData p={0};static uint32_t old=0,analog=0;static ShotCombo chord={0};
 int r=sceCtrlPeekBufferPositive(&p,1);if(r<=0){logmsg("ERROR","controller read rc=%d",r);raw_buttons=filtered_buttons=0;return;}
 uint32_t b=p.Buttons&B_ALL;analog=analog_update(analog,p.Lx,p.Ly);b=(b&~B_ANALOG)|analog;raw_buttons=b;
 int shot=0;filtered_buttons=shot_combo_update(&chord,b,B_TRI|B_R,&shot);
 if(shot){screenshot_request=1;logmsg("SHOT","request combo=TRIANGLE+R raw=%08x",(unsigned)b);}
 if(b!=old||shot){logmsg("INPUT","raw=%08x changed=%08x filtered=%08x analog=%u,%u shot_lock=%d",(unsigned)b,(unsigned)(old^b),(unsigned)filtered_buttons,p.Lx,p.Ly,chord.consumed);old=b;}
}
static uint32_t get_keys(void){poll_buttons();return (raw_buttons&B_START)?K_START:0;}
static void menu_begin(void){menu_open=1;menu_row=0;menu_capture=0;menu_ready=0;menu_gate=1;menu_old=filtered_buttons;menu_message="Up/Down: Move   Left/Right: Change";logmsg("CONTROLS","menu open");}
static void menu_end(void){menu_open=0;menu_capture=0;menu_gate=1;logmsg("CONTROLS","menu close");}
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
static void menu_render(void){const char *labels[]={"Movement","Action","Start","Controls Menu","Cursed World","Reset to Defaults","Back"};const char *values[]={movement_name(controls.movement),button_name(controls.bind[0]),button_name(controls.bind[1]),button_name(controls.bind[2]),controls.bind[3]==B_HOME?"HOME / Square":button_name(controls.bind[3]),NULL,NULL};game_render_controls(display_buffer,PITCH,SCREEN_W,SCREEN_H,labels,values,menu_row,menu_message,menu_capture,menu_pulse_step);}
static int set_cwd(int argc,char **argv){if(argc<1||!argv[0])return -1;char path[1024];int n=snprintf(path,sizeof path,"%s",argv[0]);if(n<0||n>=(int)sizeof path)return -1;char *p=strrchr(path,'/');if(p){*p=0;int r=chdir(path);if(r<0)return sceIoChdir(path);return 0;}return -1;}
static void error(const char *message){logmsg("FATAL","%s",message);audio_failed=1;pspDebugScreenInit();pspDebugScreenPrintf("Escape From Lavender Town diagnostic\n\n%s\n\nPress START to exit.\n",message);while(running&&!(get_keys()&K_START))sceDisplayWaitVblankStart();}
static int check_file(const char *path,unsigned expected){SceIoStat st;int rc=sceIoGetstat(path,&st);if(rc<0){logmsg("ERROR","stat %s rc=0x%08x",path,(unsigned)rc);return 0;}unsigned long long n=(unsigned long long)st.st_size;logmsg(n==expected?"FILE":"ERROR","%s actual=%llu expected=%u",path,n,expected);return n==expected;}
static void state(const char *tag,const Game *g,uint32_t keys){logmsg(tag,"room=%d tick=%d keys=%03x pos=%d,%d dir=%d move=%d camera=%d,%d %dx%d warp=%d target=%d,%d dialog=%d obj=%d part=%d chars=%d/%d typed=%d flash=%d/%d fit=%d quit=%d reason=%s",g->room,g->tick,(unsigned)keys,g->px,g->py,g->dir,g->remaining,g->vx,g->vy,g->vw,g->vh,g->warp,g->wx,g->wy,g->dialog_active,g->dialog_obj,g->dialog_part,g->chars,g->dialog_len,g->typed,g->flash_visible,g->flash_frame,g->fit,g->quit,g->quit_reason?g->quit_reason:"-");}
static uint32_t checksum(const uint32_t *p,unsigned *lit){uint32_t h=2166136261u;*lit=0;for(unsigned y=0;y<SCREEN_H;y+=4)for(unsigned x=0;x<SCREEN_W;x+=4){uint32_t v=p[y*PITCH+x];h=(h^v)*16777619u;if(v&0xffffffu)(*lit)++;}return h;}
/* IMMEDIATE is only valid after stride and format have been latched.
 * Queue a NEXTFRAME flip first, then wait for it to become active. */
static int present_frame(void *back,unsigned frame_no,int trace){
 uintptr_t uncached=(uintptr_t)back|0x40000000u;
 memcpy((void *)uncached,display_buffer,FRAME_BYTES);
 if(trace)logmsg("VIDEO_QUEUE","frame=%u addr=%p write=%p stride=%d fmt=%d sync=NEXTFRAME",frame_no,back,(void *)uncached,PITCH,PSP_DISPLAY_PIXEL_FORMAT_8888);
 int rc=sceDisplaySetFrameBuf(back,PITCH,PSP_DISPLAY_PIXEL_FORMAT_8888,PSP_DISPLAY_SETBUF_NEXTFRAME);
 if(rc<0){logmsg("ERROR","frame=%u NEXTFRAME failed rc=0x%08x addr=%p",frame_no,(unsigned)rc,back);return 0;}
 int vb=sceDisplayWaitVblankStart();
 if(vb<0){logmsg("ERROR","frame=%u VBlank failed rc=0x%08x",frame_no,(unsigned)vb);return 0;}
 void *actual=NULL;int stride=0,format=0;
 int gr=sceDisplayGetFrameBuf(&actual,&stride,&format,PSP_DISPLAY_SETBUF_IMMEDIATE);
 int match=gr>=0 && (((uintptr_t)actual&~(uintptr_t)0x40000000u)==((uintptr_t)back&~(uintptr_t)0x40000000u)) && stride==PITCH && format==PSP_DISPLAY_PIXEL_FORMAT_8888;
 if(!match){
  logmsg("VIDEO_RETRY","frame=%u get=0x%08x actual=%p stride=%d fmt=%d expected=%p",frame_no,(unsigned)gr,actual,stride,format,back);
  vb=sceDisplayWaitVblankStart();
  gr=sceDisplayGetFrameBuf(&actual,&stride,&format,PSP_DISPLAY_SETBUF_IMMEDIATE);
  match=vb>=0 && gr>=0 && (((uintptr_t)actual&~(uintptr_t)0x40000000u)==((uintptr_t)back&~(uintptr_t)0x40000000u)) && stride==PITCH && format==PSP_DISPLAY_PIXEL_FORMAT_8888;
 }
 if(trace||!match)logmsg(match?"PRESENT":"ERROR","frame=%u set=0x%08x vblank=0x%08x get=0x%08x actual=%p stride=%d fmt=%d match=%d sync=NEXTFRAME",frame_no,(unsigned)rc,(unsigned)vb,(unsigned)gr,actual,stride,format,match);
 return match;
}

static void le16(unsigned char *p,unsigned v){p[0]=v&255;p[1]=(v>>8)&255;}
static void le32(unsigned char *p,unsigned v){p[0]=v&255;p[1]=(v>>8)&255;p[2]=(v>>16)&255;p[3]=(v>>24)&255;}
static int next_screenshot_path(char *out,size_t out_sz){
 sceIoMkdir("screenshots",0777);
 for(unsigned i=1;i<10000;i++){
  int n=snprintf(out,out_sz,"screenshots/shot_%04u.bmp",i);
  if(n<0||n>=(int)out_sz)return 0;
  SceIoStat st;
  if(sceIoGetstat(out,&st)<0){screenshot_count=i;return 1;}
 }
 return 0;
}
static int save_screenshot_bmp(const uint32_t *pixels,int pitch,int w,int h){
 char path[1024];
 if(!next_screenshot_path(path,sizeof path)){logmsg("ERROR","screenshot path allocation failed");return 0;}
 unsigned row=((unsigned)w*3u+3u)&~3u, image=row*(unsigned)h, total=54u+image;
 SceUID fd=sceIoOpen(path,PSP_O_WRONLY|PSP_O_CREAT|PSP_O_TRUNC,0777);
 if(fd<0){logmsg("ERROR","screenshot open failed path=%s rc=0x%08x",path,(unsigned)fd);return 0;}
 unsigned char hdr[54]; memset(hdr,0,sizeof hdr);
 hdr[0]='B'; hdr[1]='M'; le32(hdr+2,total); le32(hdr+10,54); le32(hdr+14,40); le32(hdr+18,(unsigned)w); le32(hdr+22,(unsigned)h); le16(hdr+26,1); le16(hdr+28,24); le32(hdr+34,image);
 int rc=sceIoWrite(fd,hdr,sizeof hdr); if(rc!=(int)sizeof hdr){logmsg("ERROR","screenshot header write failed path=%s rc=%d",path,rc); sceIoClose(fd); sceIoRemove(path); return 0;}
 unsigned char rowbuf[SCREEN_W*3+3];
 for(int y=h-1;y>=0;y--){
  for(int x=0;x<w;x++){
   uint32_t c=pixels[y*pitch+x];
   rowbuf[x*3+0]=(unsigned char)((c>>16)&255);
   rowbuf[x*3+1]=(unsigned char)((c>>8)&255);
   rowbuf[x*3+2]=(unsigned char)(c&255);
  }
  for(unsigned k=(unsigned)w*3u;k<row;k++)rowbuf[k]=0;
  rc=sceIoWrite(fd,rowbuf,row); if(rc!=(int)row){logmsg("ERROR","screenshot row write failed path=%s y=%d rc=%d",path,y,rc); sceIoClose(fd); sceIoRemove(path); return 0;}
 }
 sceIoClose(fd);
 snprintf(screenshot_path,sizeof screenshot_path,"%s",path);
 logmsg("SHOT","saved %s size=%ux%u",path,(unsigned)w,(unsigned)h);
 return 1;
}

int main(int argc,char **argv){int cwdrc=set_cwd(argc,argv);init_log();if(logfd<0){error("Cannot create lavender.log. Check storage and free space.");sceKernelExitGame();return 1;}char cwd[1024]={0};getcwd(cwd,sizeof cwd);logmsg("BOOT","v0.1.9-menu-pulse argc=%d cwd_rc=%d cwd=%s argv0=%s log=%s",argc,cwdrc,cwd,argc>0&&argv[0]?argv[0]:"-",logpath);
 raw_exit=flag("original_exit.flag");verbose=flag("full_trace.flag")&&!flag("quiet_trace.flag");int muted=flag("noaudio.flag"),test=flag("screen_test.flag");logmsg("BOOT","flags original_exit=%d verbose=%d noaudio=%d screen_test=%d",raw_exit,verbose,muted,test);
 controls_load();setup_exit();result("clock 333/333/166",scePowerSetClockFrequency(333,333,166));result("controller sampling cycle",sceCtrlSetSamplingCycle(0));result("controller sampling mode",sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG));
 logmsg("MEM","kernel_free=%u kernel_max_block=%u",(unsigned)sceKernelTotalFreeMemSize(),(unsigned)sceKernelMaxFreeMemSize());int code=1;
 if(!check_file("data/visual.lz4",VISUAL_PACKED_SIZE)){error("Missing or wrong-sized data/visual.lz4.");goto done;}int audio_files=1;for(int i=16;i<=26;i++){char path[64];snprintf(path,sizeof path,"data/a%02d.%s",i,audio_info[i].mp3?"mp3":"pcm");if(!check_file(path,audio_info[i].bytes))audio_files=0;}
 logmsg("LOAD","begin game_load_visual");if(!game_load_visual("data/visual.lz4")){error("Cannot load visual.lz4 (allocation, read or decode failed).");goto done;}logmsg("LOAD","visual OK kernel_free=%u kernel_max_block=%u",(unsigned)sceKernelTotalFreeMemSize(),(unsigned)sceKernelMaxFreeMemSize());
 void *base=sceGeEdramGetAddr();unsigned size=sceGeEdramGetSize();logmsg("VIDEO","VRAM base=%p size=%u need=%u",base,size,2*FRAME_BYTES);if(!base||size<2*FRAME_BYTES){error("Invalid VRAM address/size.");goto cleanup;}int rc=sceDisplaySetMode(0,SCREEN_W,SCREEN_H);result("sceDisplaySetMode",rc);if(rc<0){error("Display mode failed.");goto cleanup;}
 logmsg("VIDEO","establishing initial framebuffer before audio startup");memset(display_buffer,0,sizeof display_buffer);
 if(!present_frame(base,0,1)){error("Initial display setup failed. See lavender.log.");goto cleanup;}
 if(!muted&&audio_files){if(!audio_start()){audio_failed=1;logmsg("ERROR","audio init failed; continuing without sound");}}else{audio_failed=1;logmsg("AUDIO","disabled by flag or missing data");}
 char nickname[64]={0};rc=sceUtilityGetSystemParamString(PSP_SYSTEMPARAM_ID_STRING_NICKNAME,nickname,sizeof nickname);nickname[sizeof nickname-1]=0;result("read system nickname",rc);Game g;game_init(&g,nickname,sound_command);state("ENTER",&g,0);
 int index=1;unsigned frame_no=0,slow_frames=0;uint64_t last=sceKernelGetSystemTimeWide(),acc=1000000;uint32_t pending=0,last_polled=0;
 while(running&&!g.quit){uint64_t now=sceKernelGetSystemTimeWide(),dt=now-last;last=now;if(dt>100000){slow_frames++;if(verbose||slow_frames==1||slow_frames%30==0)logmsg("TIMING","clamped dt=%llu us count=%u",(unsigned long long)dt,slow_frames);dt=100000;}acc+=dt*30;
  home_mode((g.room==4&&controls.bind[ACT_CURSE]==B_HOME)||(menu_open&&menu_capture&&menu_row==4));poll_buttons();
  uint32_t keys=controls_keys(&controls,filtered_buttons,g.room,home_disabled);if(g.room==2&&(filtered_buttons&~B_HOME))keys|=K_CONFIRM;int steps=0,force_redraw=0;
  if(menu_open){int oldrow=menu_row,oldcapture=menu_capture;const char *oldmsg=menu_message;Controls oldcontrols=controls;menu_update();force_redraw=!menu_open||oldrow!=menu_row||oldcapture!=menu_capture||oldmsg!=menu_message||memcmp(&oldcontrols,&controls,sizeof controls)!=0;
   if(menu_capture){if(!oldcapture){menu_pulse_start=now;menu_pulse_step=0;}
    unsigned phase=(unsigned)(((now-menu_pulse_start)/33333u)%40u);
    if(phase!=menu_pulse_step){menu_pulse_step=phase;force_redraw=1;}}
   else menu_pulse_step=0;
   acc=0;pending=last_polled=0;g.previous=0;}
  else if(menu_gate){keys=0;pending=last_polled=0;g.previous=0;if(!raw_buttons&&!filtered_buttons)menu_gate=0;}
  else if(g.room==9&&(keys&K_MENU)&&!(last_polled&K_MENU)){menu_begin();force_redraw=1;acc=0;pending=last_polled=0;g.previous=0;}
  else {if(raw_exit&&controls.bind[ACT_CURSE]!=B_HOME&&(filtered_buttons&B_SQUARE)&&controls.bind[0]!=B_SQUARE&&controls.bind[1]!=B_SQUARE&&controls.bind[2]!=B_SQUARE&&controls.bind[3]!=B_SQUARE)keys|=K_Q;pending|=keys&~last_polled;last_polled=keys;}
  if(menu_open||force_redraw||menu_gate)keys=0;
  if(screenshot_request){screenshot_request=0;logmsg("SHOT","capture frame=%u room=%d tick=%d",frame_no,g.room,g.tick);if(save_screenshot_bmp(display_buffer,PITCH,SCREEN_W,SCREEN_H)&&!audio_failed)sound_command(SOUND_PLAY,21);}

  while(!menu_open&&!force_redraw&&acc>=1000000&&steps<3){int room=g.room,warp=g.warp,dialog=g.dialog_active,part=g.dialog_part;uint32_t used=keys|pending;pending=0;if(verbose)state("STEP_BEGIN",&g,used);game_step(&g,used);acc-=1000000;steps++;if(verbose||g.room!=room||g.warp!=warp||g.dialog_active!=dialog||g.dialog_part!=part||g.quit)state(g.room!=room?"ENTER":g.quit?"QUIT":"STEP_END",&g,used);if(g.quit)break;}
  if(g.quit)break;
  if(steps||force_redraw){frame_no++;int trace=verbose||frame_no<=10||frame_no%60==0;uint64_t rt=sceKernelGetSystemTimeWide();if(trace)logmsg("RENDER","begin frame=%u room=%d tick=%d",frame_no,g.room,g.tick);
   if(menu_open)menu_render();else game_render(&g,display_buffer,PITCH,SCREEN_W,SCREEN_H);if(test){for(int y=0;y<SCREEN_H;y++)for(int x=0;x<SCREEN_W;x++)display_buffer[y*PITCH+x]=x<160?0xff0000ffu:x<320?0xff00ff00u:0xffff0000u;}
   unsigned lit=0;uint32_t hash=trace?checksum(display_buffer,&lit):0;void *back=(void *)((uintptr_t)base+index*FRAME_BYTES);if(trace)logmsg("RENDER","end frame=%u hash=%08x lit=%u us=%llu target=%p",frame_no,(unsigned)hash,lit,(unsigned long long)(sceKernelGetSystemTimeWide()-rt),back);
   if(!present_frame(back,frame_no,trace)){error("Display flip failed. See lavender.log.");break;}index^=1;
  }else sceDisplayWaitVblankStart();}
 logmsg("EXIT","main loop ended running=%d quit=%d reason=%s frame=%u",running,g.quit,g.quit_reason?g.quit_reason:running?"display error":"system exit callback",frame_no);code=g.quit||!running?0:1;
 cleanup:home_mode(0);audio_stop();game_unload_visual();
 done:logmsg("EXIT","sceKernelExitGame code=%d",code);if(logfd>=0){sceIoClose(logfd);logfd=-1;}sceKernelExitGame();return code;
}
