#include "game.h"
#include "game_data.h"
#include "visual_pack.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#define WHITE 0xffffffffu
#define BLACK 0xff000000u
#define PI 3.14159265358979323846
static unsigned char *visual;
static unsigned char opaque[sizeof images/sizeof images[0]];
static uint32_t frame[300*300];
static int cw,ch;
static char start_label[32]="START",menu_label[32]="SELECT";
static char intro_full[1024];
static unsigned text_revision=0;
static const char *intro_string(void){
 if(!intro_full[0])snprintf(intro_full,sizeof intro_full,"%s##That's all. Press %s to start.#Press L to toggle display mode.#Press %s for controls.",intro_text,start_label,menu_label);
 return intro_full;
}
void game_set_control_labels(const char *start,const char *menu){snprintf(start_label,sizeof start_label,"%s",start);snprintf(menu_label,sizeof menu_label,"%s",menu);intro_full[0]=0;text_revision++;}
/* Older generated data headers may still contain the original PC key name.
 * Normalize the ending at runtime too, so rebuilding assets is not required. */
static const char *ending_home_text(const char *src,char *out,size_t cap){
 const char *p=strstr(src,"escape");if(!p)p=strstr(src,"Escape");if(!p)p=strstr(src,"ESCAPE");
 if(!p)return src;
 int n=snprintf(out,cap,"%.*sHOME%s",(int)(p-src),src,p+6);
 return n>=0&&(size_t)n<cap?out:src;
}
static const char *end_string(void){
 static char text[sizeof end_text];static const char *result;
 if(!result)result=ending_home_text(end_text,text,sizeof text);
 return result;
}
int game_text_length(int room){return (int)strlen(room==9?intro_string():end_string());}
static int min(int a,int b){return a<b?a:b;}
static int max(int a,int b){return a>b?a:b;}
static int clamp(int v,int lo,int hi){return min(max(v,lo),hi);}
static void sound(Game *g,SoundCommand c,int id){if(g->audio)g->audio(c,id);}
static uint32_t rand32(Game *g){g->rng^=g->rng<<13;g->rng^=g->rng>>17;g->rng^=g->rng<<5;return g->rng;}
int game_load_visual(const char *name){FILE *f=fopen(name,"rb");if(!f)return 0;unsigned char *v=malloc(VISUAL_SIZE);if(!v){fclose(f);return 0;}int ok=vp_load(f,v,VISUAL_SIZE);fclose(f);if(!ok){free(v);return 0;}free(visual);visual=v;
 /* Classify actual loaded images, rather than assuming atlas transparency. */
 for(unsigned i=0;i<sizeof images/sizeof images[0];i++){
  const ImageInfo *im=&images[i];const unsigned char *a=visual+im->offset+3;
  unsigned n=(unsigned)im->w*im->h,k=0;while(k<n&&a[k*4]==255)k++;
  opaque[i]=(k==n);
 }
 return 1;}
void game_unload_visual(void){free(visual);visual=NULL;}
static const Town *town(const Game *g){return g->room==5?&town_5:&town_4;}
static void camera(Game *g){const Town *t=town(g);if(g->room==5){g->vw=(int)(160+20*sin(g->flash_timer*PI/50));g->vh=(int)(160+20*cos(g->flash_timer*PI/50));g->vx=g->px-g->vw/2;g->vy=g->py-g->vh/2;}else {g->vw=g->vh=160;g->vx=clamp(g->px-80,0,t->w-160);g->vy=clamp(g->py-80,0,t->h-160);}}
void game_enter(Game *g,int room){g->room=room;g->tick=0;g->typed=0;g->chars=0;g->dialog_active=0;g->dialog_obj=-1;g->dialog_part=0;g->delay_dialog=0;g->warp=0;g->remaining=0;g->dx=g->dy=0;g->walkframe=0;g->dir=3;g->npc_frame=0;g->flash_timer=g->flash_timing=g->flash_frame=g->flash_visible=0;switch(room){case 2:break;case 9:sound(g,SOUND_LOOP,19);break;case 4:sound(g,SOUND_STOP_ALL,0);sound(g,SOUND_LOOP,16);g->fit=1;g->px=town_4.px;g->py=town_4.py;camera(g);break;case 6:sound(g,SOUND_STOP_ALL,0);g->fit=1;break;case 7:g->fit=0;break;case 5:sound(g,SOUND_LOOP,18);g->fit=0;g->px=town_5.px;g->py=town_5.py;camera(g);break;case 10:sound(g,SOUND_STOP_ALL,0);sound(g,SOUND_LOOP,26);break;default:g->quit_reason="invalid room";g->quit=1;}}
void game_init(Game *g,const char *player,SoundSink audio){memset(g,0,sizeof *g);g->audio=audio;g->rng=0x5b19c473;g->fit=1;snprintf(g->player,sizeof g->player,"%s",player&&*player?player:"PLAYER");game_enter(g,2);}
int game_solid(const Game *g,int x,int y){const Town *t=town(g);for(int i=0;i<t->ni;i++){const MapInstance *p=&t->inst[i];if(p->obj!=26 && x<p->x+16 && x+16>p->x && y<p->y+16 && y+16>p->y)return 1;}return 0;}
static const char *const *dialogue(int obj,int *n){switch(obj){
#define D(i) case i:*n=sizeof(dialog_##i)/sizeof(dialog_##i[0]);return dialog_##i;
D(30) D(35) D(36) D(38) D(39) D(40)
#undef D
 default:*n=0;return NULL;}}
static void substitute(Game *g,const char *text){const char *token="{PLAYER}",*p=strstr(text,token);if(p)snprintf(g->dialog,sizeof g->dialog,"%.*s%s%s",(int)(p-text),text,g->player,p+strlen(token));else snprintf(g->dialog,sizeof g->dialog,"%s",text);g->dialog_len=(int)strlen(g->dialog);g->chars=0;g->dialog_active=1;g->remaining=0;g->dx=g->dy=0;sound(g,SOUND_PLAY,g->room==5?25:22);}
static void npc_part(Game *g,int part){int n;const char *const *d=dialogue(g->dialog_obj,&n);if(part>=n){if(g->dialog_obj==40)game_enter(g,10);g->dialog_obj=-1;g->dialog_part=0;return;}g->dialog_part=part;if(g->dialog_obj==40){int fx=part==2?24:part==4?20:part==5?17:part==6?23:-1;if(fx>=0)sound(g,SOUND_PLAY,fx);}substitute(g,d[part]);}
static void interact(Game *g){const Town *t=town(g);int x=g->px+(g->dir==0?16:g->dir==2?-16:0),y=g->py+(g->dir==3?16:g->dir==1?-16:0);for(int i=0;i<t->ni;i++){const MapInstance *p=&t->inst[i];if(p->x!=x||p->y!=y)continue;if(p->obj==29){g->dialog_obj=-1;substitute(g,p->text);return;}int n;dialogue(p->obj,&n);if(n){g->dialog_obj=p->obj;npc_part(g,0);return;}}}
static void check_warp(Game *g){const Town *t=town(g);for(int i=0;i<t->ni;i++){const MapInstance *p=&t->inst[i];if(p->obj==26&&p->x==g->px&&p->y==g->py){g->warp=1;g->wx=p->tx;g->wy=p->ty;g->remaining=g->dx=g->dy=0;return;}}}
void game_step(Game *g,uint32_t keys){uint32_t press=keys&~g->previous,release=g->previous&~keys;g->previous=keys;g->tick++;if(g->quit)return;
 if((press&K_SCALE)&&(g->room==9||g->room==4||g->room==10))g->fit=!g->fit;
 switch(g->room){
 case 2:if(press&K_ESC){g->quit_reason="warning: escape";g->quit=1;}else if(press)game_enter(g,9);break;
 case 9:case 10:{const char *s=g->room==9?intro_string():end_string();int n=(int)strlen(s);if(g->typed<n){if(s[g->typed]!=' '&&s[g->typed]!='#'&&s[g->typed]!='\n')sound(g,SOUND_PLAY,21);g->typed++;}if(press&K_Q){g->quit_reason="text: Q";g->quit=1;}else if(g->room==9&&(press&K_SKIP))game_enter(g,4);else if(g->room==10&&(press&K_ESC)){g->quit_reason="ending: escape";g->quit=1;}else if(g->typed>=(g->room==9?(int)strlen(intro_text):n)&&(press&K_START)){if(g->room==9)game_enter(g,4);else {g->quit_reason="ending: enter";g->quit=1;}}break;}
 case 6:if(g->tick==100)sound(g,SOUND_PLAY,17);if(g->tick>=150)game_enter(g,7);break;
 case 7:if(g->tick==5||g->tick==60)g->fit=0;else if(g->tick==50)g->fit=1;if(g->tick>=100)game_enter(g,5);break;
 case 4:case 5:{
  if(g->room==4&&(press&K_ESC)){game_enter(g,6);break;}
  if((keys&(K_CONFIRM|K_Q))==(K_CONFIRM|K_Q)){g->quit_reason="town: Q+confirm";g->quit=1;break;}
  if(g->room==5){g->flash_timer=(g->flash_timer+1)%100;g->flash_timing+=1+(g->px>1500)+(g->px>2000?2:0);if(g->flash_timing>100)g->flash_visible=1;if((g->flash_timing>104&&g->px<1500)||(g->flash_timing>106&&g->px<2000)||g->flash_timing>120){g->flash_visible=0;g->flash_timing=0;g->flash_frame=(g->flash_frame+1)%6;}}
  if(g->room==4&&!g->dialog_active&&rand32(g)%70==0)g->npc_frame^=1;
  if(g->dialog_active){if(g->chars<g->dialog_len)g->chars++;else if(release&(K_CONFIRM|K_START)){g->dialog_active=0;if(g->dialog_obj>=0)g->delay_dialog=1;}camera(g);break;}
  if(g->delay_dialog){g->delay_dialog=0;npc_part(g,g->dialog_part+1);if(g->room==4||g->room==5)camera(g);break;}
  if(g->warp){g->warp++;if(g->warp==12){g->px=g->wx;g->py=g->wy;}if(g->warp>=23)g->warp=0;camera(g);break;}
  if(!g->remaining){if((press&(K_CONFIRM|K_START))){interact(g);if(g->dialog_active){camera(g);break;}}
   int dx=0,dy=0;if(keys&K_DOWN){g->dir=3;dy=2;}else if(keys&K_UP){g->dir=1;dy=-2;}else if(keys&K_RIGHT){g->dir=0;dx=2;}else if(keys&K_LEFT){g->dir=2;dx=-2;}
   if((dx||dy)&&!game_solid(g,g->px+8*dx,g->py+8*dy)){g->dx=dx;g->dy=dy;g->remaining=8;}else g->walkframe=0;
  }
  if(g->remaining){g->px+=g->dx;g->py+=g->dy;g->remaining--;g->walkframe=(g->tick/3)%3+1;if(!g->remaining)check_warp(g);}
  camera(g);break;}
 default:g->quit_reason="invalid room";g->quit=1;}
}
/* Rounded division by 255 for two independent 16-bit lanes. The largest
 * numerator is 255*255+127; adding the correction cannot carry across lanes. */
static inline uint32_t div255_rb(uint32_t n){return ((n+0x00010001u+((n>>8)&0x00ff00ffu))>>8)&0x00ff00ffu;}
static uint32_t blend(uint32_t dst,uint32_t src,int alpha){
 unsigned sa=src>>24;if(!sa||!alpha)return dst;if(sa==255&&alpha==255)return src;
 unsigned a=alpha==255?sa:(sa*alpha+127)/255;if(a==255)return src|0xff000000u;if(!a)return dst;
 unsigned b=255-a;
 /* The original warp transition can pass alpha=260. Preserve its exact
  * unsigned arithmetic rather than silently changing the visual effect. */
 if(a>255){unsigned r=((src&255)*a+(dst&255)*b+127)/255;unsigned g=(((src>>8)&255)*a+((dst>>8)&255)*b+127)/255;unsigned bl=(((src>>16)&255)*a+((dst>>16)&255)*b+127)/255;return r|(g<<8)|(bl<<16)|0xff000000u;}
 uint32_t rb=(src&0x00ff00ffu)*a+(dst&0x00ff00ffu)*b+0x007f007fu;
 unsigned g=(((src>>8)&255)*a+((dst>>8)&255)*b+127)/255;
 return div255_rb(rb)|(g<<8)|0xff000000u;
}
static void fill_pixels(uint32_t *dst,int n,uint32_t c){for(int i=0;i<n;i++)dst[i]=c;}
static void clear(uint32_t c){fill_pixels(frame,cw*ch,c);}
static void rect(int x,int y,int w,int h,uint32_t color,int alpha){
 int x0=max(0,x),x1=min(cw,x+w),y0=max(0,y),y1=min(ch,y+h);if(alpha<=0||x0>=x1||y0>=y1)return;
 if(color==BLACK&&alpha<=255){
  if(alpha==255){for(int j=y0;j<y1;j++)fill_pixels(frame+j*cw+x0,x1-x0,BLACK);return;}
  /* For alpha=128, rounded x*127/255 is exactly floor(x/2)
   * for every 8-bit channel. The cursed dialog uses this every frame. */
  if(alpha==128){for(int j=y0;j<y1;j++){uint32_t *d=frame+j*cw+x0;int n=x1-x0;for(int i=0;i<n;i++)d[i]=((d[i]&0x00fefefeu)>>1)|BLACK;}return;}
  /* Exact special case for the full-screen dialog/warp darkening. */
  unsigned b=255-alpha;
  for(int j=y0;j<y1;j++){uint32_t *d=frame+j*cw+x0;for(int i=x0;i<x1;i++,d++){
   uint32_t c=*d,rb=(c&0x00ff00ffu)*b+0x007f007fu;
   unsigned g=(((c>>8)&255)*b+127)/255;*d=div255_rb(rb)|(g<<8)|BLACK;
  }}return;
 }
 for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++)frame[j*cw+i]=blend(frame[j*cw+i],color,alpha);
}
static uint32_t load_pixel(const unsigned char *p){
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
 uint32_t c;memcpy(&c,p,4);return c;
#else
 return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
#endif
}
static uint32_t pixel(const ImageInfo *im,int x,int y){return load_pixel(visual+im->offset+(y*im->w+x)*4);}
static void blit(int image,int sx,int sy,int w,int h,int x,int y,int dw,int dh,int alpha,uint32_t tint){
 if(!visual||image<0||image>=(int)(sizeof images/sizeof images[0])||w<=0||h<=0||dw<=0||dh<=0||alpha==0)return;
 const ImageInfo *im=&images[image];int x0=max(0,x),x1=min(cw,x+dw),y0=max(0,y),y1=min(ch,y+dh);
 if(x0>=x1||y0>=y1)return;
 if(w==dw&&h==dh){
  x0=max(x0,x-sx);x1=min(x1,x+im->w-sx);y0=max(y0,y-sy);y1=min(y1,y+im->h-sy);
  if(x0>=x1||y0>=y1)return;
  /* The town atlases and warning/flash backgrounds are opaque. Copy whole
   * clipped scanlines when no tint/fade is required. */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  if(opaque[image]&&alpha==255&&tint==WHITE){
   for(int j=y0;j<y1;j++)memcpy(frame+j*cw+x0,visual+im->offset+((j-y+sy)*im->w+x0-x+sx)*4,(size_t)(x1-x0)*4);
   return;
  }
#endif
  for(int j=y0;j<y1;j++){uint32_t *dst=frame+j*cw+x0;const unsigned char *src=visual+im->offset+((j-y+sy)*im->w+x0-x+sx)*4;
   for(int i=x0;i<x1;i++,src+=4,dst++){unsigned a=src[3];if(!a)continue;uint32_t c=load_pixel(src);if(tint!=WHITE)c=(c&0xff000000u)|(tint&0xffffffu);*dst=blend(*dst,c,alpha);}}
  return;
 }
 /* Small scaled glyphs: compute the X mapping once instead of dividing
  * for every pixel of every glyph row. Keep clipping and floor mapping. */
 if(x1-x0<=64){int map[64];for(int i=x0;i<x1;i++)map[i-x0]=sx+(i-x)*w/dw;
  for(int j=y0;j<y1;j++){int py=sy+(j-y)*h/dh;if(py<0||py>=im->h)continue;
   uint32_t *dst=frame+j*cw+x0;const unsigned char *row=visual+im->offset+py*im->w*4;
   for(int i=0;i<x1-x0;i++){int px=map[i];if(px<0||px>=im->w)continue;const unsigned char *src=row+px*4;if(!src[3])continue;uint32_t c=load_pixel(src);if(tint!=WHITE)c=(c&0xff000000u)|(tint&0xffffffu);dst[i]=blend(dst[i],c,alpha);}}
  return;
 }
 for(int j=y0;j<y1;j++){int py=sy+(j-y)*h/dh;if(py<0||py>=im->h)continue;for(int i=x0;i<x1;i++){int px=sx+(i-x)*w/dw;if(px<0||px>=im->w)continue;uint32_t c=pixel(im,px,py);if(tint!=WHITE)c=(c&0xff000000u)|(tint&0xffffffu);frame[j*cw+i]=blend(frame[j*cw+i],c,alpha);}}
}
static void sprite(int id,int sub,int x,int y,int alpha){const SpriteInfo *s=&sprites[id];if(!s->count)return;int k=s->first+(sub%s->count+s->count)%s->count;const ImageInfo *im=&images[k];blit(k,0,0,im->w,im->h,x-s->ox,y-s->oy,im->w,im->h,alpha,WHITE);}
static int advance(int f,unsigned char c){int a=fonts[f].glyphs[c].advance;return a>0?a:1;}
static void text(int f,int x,int y,const char *s,int wrap,int sep,float xs,float ys,uint32_t color){int cx=0,cy=0;const FontInfo *ft=&fonts[f];for(size_t k=0;s[k];k++){unsigned char c=s[k];if(c=='#'||c=='\n'){cx=0;cy+=sep;continue;}if(c=='\r')continue;if(c!=' '&&(k==0||s[k-1]==' '||s[k-1]=='#'||s[k-1]=='\n')){int wd=0;for(size_t z=k;s[z]&&s[z]!=' '&&s[z]!='#'&&s[z]!='\n';z++)wd+=advance(f,(unsigned char)s[z]);if(cx>0&&cx+wd>wrap){cx=0;cy+=sep;}}int adv=advance(f,c);if(cx>0&&cx+adv>wrap){cx=0;cy+=sep;if(c==' ')continue;}const Glyph *g=&ft->glyphs[c];if(c!=' '&&g->w>0&&g->h>0&&g->x>=0&&g->y>=0&&g->x+g->w<=images[ft->image].w&&g->y+g->h<=images[ft->image].h)blit(ft->image,g->x,g->y,g->w,g->h,x+(int)((cx+g->offset)*xs),y+(int)(cy*ys),max(1,(int)(g->w*xs)),max(1,(int)(g->h*ys)),255,color);cx+=adv;}}
/* Original glyphs have a common baseline: font 3 visible rows 6..20,
 * font 0 rows 3..12. Keep those rows intact at native PSP resolution. */
#define MAX_TEXT 1024
#define TEXT_TOP 6
#define TEXT_INK_H 15
static int text_width(int f,const char *s){int n=0;while(*s)n+=advance(f,(unsigned char)*s++);return n;}
static void native_glyph(uint32_t *out,int pitch,int w,int h,int f,unsigned char c,int x,int y,uint32_t color){
 const Glyph *g=&fonts[f].glyphs[c];const ImageInfo *im=&images[fonts[f].image];
 if(!visual||c==' '||g->w<=0||g->h<=0||g->x<0||g->y<0||g->x+g->w>im->w||g->y+g->h>im->h)return;
 int top=f==3?TEXT_TOP:f==0?3:0;int bottom=f==3?TEXT_TOP+TEXT_INK_H:f==0?13:g->h;
 for(int j=max(top,-y+top);j<min(min(bottom,g->h),h-y+top);j++){
  const unsigned char *src=visual+im->offset+4*((g->y+j)*im->w+g->x);
  for(int i=max(0,-x);i<min(g->w,w-x);i++){unsigned a=src[i*4+3];if(a){uint32_t *d=out+(y+j-top)*pitch+x+i;*d=blend(*d,(color&0xffffffu)|(a<<24),255);}}
 }
}
typedef struct {short x,y;} TextPos;
static TextPos page_pos[MAX_TEXT];
static int page_room=-1,page_fit,page_w,page_h,page_width,page_height,page_count,page_drawn;
static unsigned page_rev;
static int page_cache=0;
/* Lay out the complete string once. Unrevealed characters participate in
 * wrapping, so a word never jumps to a different line while being typed. */
static int layout_page(const char *s,int wrap,int line,int blank){
 int x=0,y=0,ink=0;
 for(int k=0;s[k]&&k<MAX_TEXT-1;k++){
  unsigned char c=s[k];page_pos[k]=(TextPos){-1,-1};
  if(c=='#'||c=='\n'){y+=ink?line:blank;x=0;ink=0;continue;}
  if(c=='\r')continue;
  if(c!=' '&&(k==0||s[k-1]==' '||s[k-1]=='#'||s[k-1]=='\n')){int word=0;for(int z=k;s[z]&&s[z]!=' '&&s[z]!='#'&&s[z]!='\n';z++)word+=advance(3,(unsigned char)s[z]);if(x&&x+word>wrap){x=0;y+=line;ink=0;}}
  int a=advance(3,c);if(x+a>wrap){if(c==' ')continue;x=0;y+=line;ink=0;}
  if(c!=' '){page_pos[k]=(TextPos){x+fonts[3].glyphs[c].offset,y};ink=1;}x+=a;
 }
 return y+TEXT_INK_H;
}
static void page_render(const Game *g,uint32_t *out,int pitch,int w,int h){
 const char *s=g->room==9?intro_string():end_string();
 if(page_room!=g->room||page_fit!=g->fit||page_w!=w||page_h!=h||page_rev!=text_revision){
  page_room=g->room;page_fit=g->fit;page_w=w;page_h=h;page_rev=text_revision;
  int width=min(w-16,g->fit?400:340);if(width<1)return;
  int height=layout_page(s,width-4,16,7);
  while(height>h-12&&width<w-16){width=min(w-16,width+8);height=layout_page(s,width-4,16,7);}
  page_width=width;page_height=height;page_count=min((int)strlen(s),MAX_TEXT-1);page_cache=0;
 }
 int visible=clamp(g->typed,0,page_count),ox=(w-page_width)/2,oy=max(6,(h-page_height)/2);
 /* Reuse the existing 90k-pixel work buffer, no new screen allocation.
  * When it fits, only newly revealed glyphs are rasterized. */
 if(page_width*page_height<=(int)(sizeof frame/sizeof *frame)){
  if(!page_cache||visible<page_drawn){for(int i=0;i<page_width*page_height;i++)frame[i]=BLACK;page_drawn=0;page_cache=1;}
  for(int i=page_drawn;i<visible;i++)if(page_pos[i].x>=0)native_glyph(frame,page_width,page_width,page_height,3,(unsigned char)s[i],page_pos[i].x,page_pos[i].y,WHITE);
  page_drawn=visible;
  for(int y=0;y<min(page_height,h-oy);y++)memcpy(out+(oy+y)*pitch+ox,frame+y*page_width,(size_t)page_width*4);
 }else{
  for(int i=0;i<visible;i++)if(page_pos[i].x>=0)native_glyph(out,pitch,w,h,3,(unsigned char)s[i],ox+page_pos[i].x,oy+page_pos[i].y,WHITE);
 }
 /* Cursor is drawn on the output, never baked into the cached text. */
 if(visible>0&&visible<page_count&&page_pos[visible-1].x>=0){int x=page_pos[visible-1].x+advance(3,(unsigned char)s[visible-1]);int y=page_pos[visible-1].y;if(x+10<page_width)native_glyph(out,pitch,w,h,3,'_',ox+x,oy+y,WHITE);}
}
static void native_line(uint32_t *out,int pitch,int w,int h,int x,int y,const char *s,uint32_t color){
 for(;*s;s++){unsigned char c=(unsigned char)*s;native_glyph(out,pitch,w,h,3,c,x+fonts[3].glyphs[c].offset,y,color);x+=advance(3,c);}
}
static void screen_rect(uint32_t *out,int pitch,int w,int h,int x,int y,int rw,int rh,uint32_t color){int x0=max(0,x),x1=min(w,x+rw);if(x0>=x1)return;for(int j=max(0,y);j<min(h,y+rh);j++)fill_pixels(out+j*pitch+x0,x1-x0,color);}
/* Build a small list of actual visible objects once per town. The hundreds
 * of collision/warp records do not need to be inspected on every render. */
typedef struct {const MapInstance *p;int sprite_id;} DrawNpc;
static DrawNpc draw_npcs[32];static int draw_count;static const Town *draw_town;
static int npc_sprite(int obj){return obj==30?44:obj==35?45:obj==36?46:(obj==38||obj==40)?47:obj==39?49:-1;}
static void render_town(const Game *g){
 const Town *t=town(g);cw=g->vw;ch=g->vh;
 /* If an opaque tile covers the viewport, all earlier layers and the
  * black clear are invisible. Start at the last such tile. */
 int first=0,covered=0;
 if(visual)for(int i=t->nt-1;i>=0;i--){const MapTile *p=&t->tiles[i];const ImageInfo *im=&images[p->image];
  if(opaque[p->image]&&p->sx>=0&&p->sy>=0&&p->sx+p->w<=im->w&&p->sy+p->h<=im->h&&p->x<=g->vx&&p->y<=g->vy&&p->x+p->w>=g->vx+cw&&p->y+p->h>=g->vy+ch){first=i;covered=1;break;}}
 if(!covered)clear(BLACK);
 for(int i=first;i<t->nt;i++){const MapTile *p=&t->tiles[i];blit(p->image,p->sx,p->sy,p->w,p->h,p->x-g->vx,p->y-g->vy,p->w,p->h,255,WHITE);}
 int sp=g->dir==0?4:g->dir==1?5:g->dir==2?36:2;sprite(sp,g->walkframe,g->px-g->vx,g->py-g->vy,255);
 if(draw_town!=t){draw_town=t;draw_count=0;for(int i=0;i<t->ni;i++){const MapInstance *p=&t->inst[i];int id=npc_sprite(p->obj);if(id<0)continue;if(draw_count==32){draw_count=-1;break;}draw_npcs[draw_count++]=(DrawNpc){p,id};}}
 if(draw_count>=0){for(int i=0;i<draw_count;i++){const MapInstance *p=draw_npcs[i].p;sprite(draw_npcs[i].sprite_id,p->obj==35?g->npc_frame:0,p->x-g->vx,p->y-g->vy,255);}}
 else for(int i=0;i<t->ni;i++){const MapInstance *p=&t->inst[i];int id=npc_sprite(p->obj);if(id>=0)sprite(id,p->obj==35?g->npc_frame:0,p->x-g->vx,p->y-g->vy,255);}

 if(g->warp){int a=g->warp<=12?min(255,g->warp*26):max(0,(23-g->warp)*26);rect(0,0,cw,ch,BLACK,a);}
 if(g->dialog_active){if(g->room==4){sprite(42,0,0,112,255);if(g->chars>=g->dialog_len)sprite(41,0,148,148,255);}else {rect(0,0,cw,ch,BLACK,128);float fx=.8f+(g->rng%10)*.01f,fy=.5f+((g->tick*7)%10)*.01f;text(2,0,60,g->dialog,140,20,fx,fy,WHITE);}}
 if(g->room==5&&g->flash_visible)sprite(48,g->flash_frame,-10,-10,255);
}
/* Draw ordinary dialog glyphs at final output resolution. The same
 * scale applies to both axes; coverage averaging avoids dropping strokes. */
/* Cache the coverage of each ASCII glyph for the current viewport scale.
 * Only 50 KiB; avoids repeated area resampling in the dialog render loop. */
#define DIALOG_CELL 20
static unsigned char dialog_alpha[128][DIALOG_CELL*DIALOG_CELL];
static unsigned char dialog_ready[128];
static int dialog_scale=0;
static unsigned dialog_coverage(const Glyph *g,const ImageInfo *im,int i,int j,int scale){
 int x0=i*256,x1=min((i+1)*256,g->w*scale),y0=j*256,y1=min((j+1)*256,10*scale);
 unsigned sum=0;for(int sy=y0/scale;sy<10&&sy*scale<y1;sy++)for(int sx=x0/scale;sx<g->w&&sx*scale<x1;sx++){
  unsigned a=visual[im->offset+4*((g->y+3+sy)*im->w+g->x+sx)+3];
  int wx=min(x1,(sx+1)*scale)-max(x0,sx*scale),wy=min(y1,(sy+1)*scale)-max(y0,sy*scale);sum+=a*(unsigned)wx*(unsigned)wy;
 }
 return (sum+32768)/65536;
}
static void dialog_glyph(uint32_t *out,int pitch,int w,int h,unsigned char c,int x,int y,int scale){
 const Glyph *g=&fonts[0].glyphs[c];const ImageInfo *im=&images[fonts[0].image];
 if(!visual||c==' '||g->w<=0||g->h<13||g->x<0||g->y<0||g->x+g->w>im->w||g->y+g->h>im->h)return;
 if(scale==256){native_glyph(out,pitch,w,h,0,c,x,y,BLACK);return;}
 int dw=(g->w*scale+255)/256,dh=(10*scale+255)/256;
 if(dialog_scale!=scale){dialog_scale=scale;memset(dialog_ready,0,sizeof dialog_ready);}
 int cached=c<128&&dw<=DIALOG_CELL&&dh<=DIALOG_CELL;
 if(cached&&!dialog_ready[c]){for(int j=0;j<dh;j++)for(int i=0;i<dw;i++)dialog_alpha[c][j*DIALOG_CELL+i]=dialog_coverage(g,im,i,j,scale);dialog_ready[c]=1;}
 for(int j=max(0,-y);j<min(dh,h-y);j++)for(int i=max(0,-x);i<min(dw,w-x);i++){
  unsigned a=cached?dialog_alpha[c][j*DIALOG_CELL+i]:dialog_coverage(g,im,i,j,scale);
  if(a){uint32_t *d=out+(y+j)*pitch+x+i;*d=blend(*d,a<<24,255);}
 }
}
/* Ordinary-town dialog: keep word boundaries and measure glyph ink, not
 * only the advance (some glyphs extend past their advance). */
#define DIALOG_WRAP 140
#define DIALOG_LEFT 8
#define DIALOG_TOP 118
#define DIALOG_BOTTOM 154
#define DIALOG_LINE_STEP 12
static int dialog_layout(const char *s,TextPos *pos,int wrap){
 int x=0,y=0;
 for(int i=0;s[i]&&i<511;i++){
  unsigned char c=s[i];pos[i]=(TextPos){-1,-1};if(c=='#'||c=='\n'){x=0;y++;continue;}if(c=='\r')continue;
  if(c==' '){if(x&&x+advance(0,c)<=wrap)x+=advance(0,c);continue;}
  if(i==0||s[i-1]==' '||s[i-1]=='#'||s[i-1]=='\n'){
   int pen=0,word=0;for(int j=i;j<511&&s[j]&&s[j]!=' '&&s[j]!='#'&&s[j]!='\n'&&s[j]!='\r';j++){
    unsigned char q=(unsigned char)s[j];const Glyph *gl=&fonts[0].glyphs[q];word=max(word,pen+gl->offset+gl->w);pen+=advance(0,q);
   }word=max(word,pen);if(x&&x+word>wrap){x=0;y++;}
  }
  const Glyph *gl=&fonts[0].glyphs[c];int a=advance(0,c);if(x&&x+max(a,gl->offset+gl->w)>wrap){x=0;y++;}
  /* A negative first bearing must not place a glyph outside the panel. */
  if(!x&&gl->offset<0)x=-gl->offset;
  pos[i]=(TextPos){x+gl->offset,y};x+=a;
 }
 return y+1;
}
static int dialog_top(int lines){
 int height=10+(lines-1)*DIALOG_LINE_STEP;
 return DIALOG_TOP+max(0,(DIALOG_BOTTOM-DIALOG_TOP-height)/2);
}
static void dialog_render_native(const Game *g,uint32_t *out,int pitch,int w,int h,int ox,int oy,int dw,int dh){
 int scale=min(dw,dh)*256/160;if(scale<1)return;
 TextPos pos[512];int lines=dialog_layout(g->dialog,pos,DIALOG_WRAP),top=dialog_top(lines);
 for(int i=0;i<min(g->chars,511)&&g->dialog[i];i++)if(pos[i].x>=0){
  dialog_glyph(out,pitch,w,h,(unsigned char)g->dialog[i],ox+(DIALOG_LEFT+pos[i].x)*dw/160,oy+(top+pos[i].y*DIALOG_LINE_STEP)*dh/160,scale);
 }
}
void game_render(const Game *g,uint32_t *out,int pitch,int w,int h){if(!out||w<=0||h<=0||pitch<w)return;
 if(g->room==9||g->room==10){screen_rect(out,pitch,w,h,0,0,w,h,BLACK);page_render(g,out,pitch,w,h);return;}
 page_cache=0;page_room=-1;
 switch(g->room){case 2:cw=ch=300;clear(WHITE);sprite(43,0,0,0,min(255,g->tick*26));break;case 4:case 5:render_town(g);break;case 6:cw=ch=1;clear(WHITE);break;case 7:cw=900;ch=707;break;default:screen_rect(out,pitch,w,h,0,0,w,h,BLACK);return;}
 int dw,dh;int aspectw=(g->room==4||g->room==5)?160:cw,aspecth=(g->room==4||g->room==5)?160:ch;if(g->room==6){dw=dh=1;}else if(w*aspecth<h*aspectw){dw=w;dh=w*aspecth/aspectw;}else{dh=h;dw=h*aspectw/aspecth;}
 /* The Windows window/fullscreen toggles are emulated inside the PSP display. */
 if(!g->fit&&(g->room==4||g->room==9||g->room==10)){dw=min(dw,aspectw);dh=min(dh,aspecth);}if(g->room==7&&!g->fit){dw=dw*3/4;dh=dh*3/4;}int ox=(w-dw)/2,oy=(h-dh)/2;
 uint32_t margin=BLACK;
 if(g->room==2){dw=dw*9/10;dh=dh*9/10;ox=(w-dw)/2;oy=(h-dh)/2;margin=frame[0];}
 if(dw<=0||dh<=0){screen_rect(out,pitch,w,h,0,0,w,h,margin);return;}
 /* Every output pixel is written once, apart from dialog overlays. */
 screen_rect(out,pitch,w,h,0,0,w,oy,margin);
 screen_rect(out,pitch,w,h,0,oy+dh,w,h-oy-dh,margin);
 screen_rect(out,pitch,w,h,0,oy,ox,dh,margin);
 screen_rect(out,pitch,w,h,ox+dw,oy,w-ox-dw,dh,margin);
 /* Same exact floor mapping as the old accumulator. Precompute horizontal
  * indices once per frame; reuse output rows when source Y repeats. */
 /* Quotient/remainder stepping is identical to floor(i*src/dst),
  * without hundreds of integer divides per frame on Allegrex. */
 int xmap[480],mapped=dw<=480;
 if(mapped){int q=cw/dw,r=cw%dw,k=0,err=0;for(int x=0;x<dw;x++){xmap[x]=k;k+=q;err+=r;if(err>=dw){err-=dw;k++;}}}
 int prev_sy=-1,sy_next=0,sy_err=0,yq=ch/dh,yr=ch%dh;
 for(int y=0;y<dh;y++){uint32_t *dst=out+(oy+y)*pitch+ox;int sy=sy_next;sy_next+=yq;sy_err+=yr;if(sy_err>=dh){sy_err-=dh;sy_next++;}
  if(sy==prev_sy){memcpy(dst,dst-pitch,(size_t)dw*4);continue;}prev_sy=sy;
  if(g->room==7){const ImageInfo *im=&images[FLASH_BG];
   for(int x=0;x<dw;x++){int sx=mapped?xmap[x]:x*cw/dw;uint32_t c=visual?pixel(im,sx,sy):0xffc0c0c0u;dst[x]=opaque[FLASH_BG]?c:blend(0xffc0c0c0u,c,255);}}
  else{const uint32_t *src=frame+sy*cw;if(dw==cw)memcpy(dst,src,(size_t)dw*4);else if(mapped){int x=0;for(;x+3<dw;x+=4){dst[x]=src[xmap[x]];dst[x+1]=src[xmap[x+1]];dst[x+2]=src[xmap[x+2]];dst[x+3]=src[xmap[x+3]];}for(;x<dw;x++)dst[x]=src[xmap[x]];}else for(int x=0;x<dw;x++)dst[x]=src[x*cw/dw];}
 }
 if(g->room==4&&g->dialog_active)dialog_render_native(g,out,pitch,w,h,ox,oy,dw,dh);
}

/* Only visible state participates. Logic, input and audio still tick at 30 Hz. */
int game_render_changed(const Game *a,const Game *b){
 if(a->room!=b->room||a->fit!=b->fit)return 1;
 switch(a->room){
 case 2:return min(a->tick,10)!=min(b->tick,10);
 case 6:case 7:return 0;
 case 9:case 10:return a->typed!=b->typed;
 case 5:
  return a->px!=b->px||a->py!=b->py||a->vx!=b->vx||a->vy!=b->vy||a->vw!=b->vw||a->vh!=b->vh||a->dir!=b->dir||a->walkframe!=b->walkframe||a->npc_frame!=b->npc_frame||a->warp!=b->warp||a->flash_visible!=b->flash_visible||(a->flash_visible&&a->flash_frame!=b->flash_frame)||a->dialog_active!=b->dialog_active||(a->dialog_active&&(a->rng%10!=b->rng%10||(a->tick*7)%10!=(b->tick*7)%10||strcmp(a->dialog,b->dialog)));
 case 4:return a->px!=b->px||a->py!=b->py||a->vx!=b->vx||a->vy!=b->vy||a->vw!=b->vw||a->vh!=b->vh||a->dir!=b->dir||a->walkframe!=b->walkframe||a->npc_frame!=b->npc_frame||a->warp!=b->warp||a->dialog_active!=b->dialog_active||(a->dialog_active&&(a->chars!=b->chars||a->dialog_len!=b->dialog_len||strcmp(a->dialog,b->dialog)));
 default:return 1;
 }
}

/* Native menu, same glyphs as the prologue; no stretched menu texture. */
void game_render_controls(uint32_t *out,int pitch,int w,int h,const char *const *labels,const char *const *values,int selected,const char *message,int capture,unsigned pulse_step){
 page_cache=0;page_room=-1;if(!out||w<=0||h<=0||pitch<w)return;
 screen_rect(out,pitch,w,h,0,0,w,h,0xff080808u);screen_rect(out,pitch,w,h,0,0,w,30,0xff242424u);
 native_line(out,pitch,w,h,18,8,"CONTROLS",WHITE);
 /* Smoothstep fade: 20 steps down, 20 up, at 30 Hz (1.33 s/cycle).
  * Blend the selection fill only; glyphs retain their original opacity. */
 uint32_t highlight=0xff45382fu;
 if(capture&&selected>=1&&selected<=4){
  unsigned phase=pulse_step%40u;
  unsigned level=phase<=20u?20u-phase:phase-20u;
  unsigned alpha=(255u*level*level*(60u-2u*level)+4000u)/8000u;
  highlight=blend(0xff080808u,highlight,(int)alpha);
 }
 for(int i=0;i<7;i++){int y=36+i*25;if(i==selected)screen_rect(out,pitch,w,h,10,y-4,w-20,24,highlight);
  native_line(out,pitch,w,h,20,y,labels[i],WHITE);
  if(values[i])native_line(out,pitch,w,h,max(20,w-20-text_width(3,values[i])),y,values[i],WHITE);}
 screen_rect(out,pitch,w,h,0,218,w,h-218,0xff181818u);
 native_line(out,pitch,w,h,18,224,message,WHITE);
 native_line(out,pitch,w,h,18,246,capture?"L: Cancel":"X: Select   Circle: Back",0xffc0c0c0u);
}
