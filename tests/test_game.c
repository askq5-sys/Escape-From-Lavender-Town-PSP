#include "../src/game.h"
#include "../src/game_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned sounds[3][27],steps;
static void audio(SoundCommand c,int id){assert(c>=0&&c<=2&&id>=0&&id<27);sounds[c][id]++;}
#ifdef TEST_RENDER
/* Exercise the exact skip predicate throughout the complete playthrough. */
static uint32_t always_frame[512*272],kept_frame[512*272];
static Game drawn;static int drawn_valid;static unsigned skipped,rendered;
static void check_render(Game *g){
 game_render(g,always_frame,512,480,272);
 if(!drawn_valid||game_render_changed(&drawn,g)){
  game_render(g,kept_frame,512,480,272);drawn=*g;drawn_valid=1;rendered++;
 }else skipped++;
 for(int y=0;y<272;y++)assert(!memcmp(always_frame+y*512,kept_frame+y*512,480*4));
}
#endif
static void step(Game *g,unsigned k){game_step(g,k);steps++;
#ifdef TEST_RENDER
 check_render(g);
#endif
}
static void wait(Game *g,int n){while(n--)step(g,0);}
static void press(Game *g,unsigned k){step(g,k);step(g,0);}
static uint32_t screen[512*272];
static void render(Game *g,const char *file){game_render(g,screen,512,480,272);if(!file)return;FILE *f=fopen(file,"wb");assert(f);fprintf(f,"P6\n480 272\n255\n");for(int y=0;y<272;y++)for(int x=0;x<480;x++){uint32_t c=screen[y*512+x];unsigned char p[3]={c&255,(c>>8)&255,(c>>16)&255};assert(fwrite(p,1,3,f)==3);}fclose(f);}
#define CELLS (200*40)
typedef struct{int x,y,prev;unsigned key;} Node;
static int map_idx(int x,int y){return y/16*200+x/16;}
static int plan(Game *g,int tx,int ty,unsigned *path){const Town *t=g->room==4?&town_4:&town_5;int seen[CELLS];for(int i=0;i<CELLS;i++)seen[i]=-1;Node q[CELLS];int n=1,h=0;q[0]=(Node){g->px,g->py,-1,0};seen[map_idx(g->px,g->py)]=0;const int dx[]={16,-16,0,0},dy[]={0,0,16,-16};const unsigned k[]={K_RIGHT,K_LEFT,K_DOWN,K_UP};while(h<n){Node p=q[h];if(p.x==tx&&p.y==ty){int c=0;while(p.prev!=-1){path[c++]=p.key;p=q[p.prev];}for(int j=0;j<c/2;j++){unsigned z=path[j];path[j]=path[c-1-j];path[c-1-j]=z;}return c;}for(int d=0;d<4;d++){int x=p.x+dx[d],y=p.y+dy[d];if(x<0||y<0||x>=t->w||y>=t->h||game_solid(g,x,y))continue;for(int i=0;i<t->ni;i++){const MapInstance *a=&t->inst[i];if(a->obj==26&&x==a->x&&y==a->y){x=a->tx;y=a->ty;break;}}int id=map_idx(x,y);if(seen[id]>=0)continue;assert(n<CELLS);seen[id]=n;q[n++]=(Node){x,y,h,k[d]};}h++;}return -1;}
static int warps=0,interactions=0;
static void travel(Game *g,unsigned *path,int n){for(int i=0;i<n;i++){for(int j=0;j<8;j++)step(g,path[i]);assert(g->remaining==0);if(g->warp){warps++;wait(g,24);assert(!g->warp);}else wait(g,1);}}
static void approach(Game *g,int tx,int ty){unsigned path[CELLS],best[CELLS],face=0;int bn=CELLS,bx=0,by=0;const int dx[]={16,-16,0,0},dy[]={0,0,16,-16};const unsigned k[]={K_LEFT,K_RIGHT,K_UP,K_DOWN};for(int i=0;i<4;i++){int x=tx+dx[i],y=ty+dy[i];if(x<0||y<0||game_solid(g,x,y))continue;int n=plan(g,x,y,path);if(n>=0&&n<bn){bn=n;face=k[i];bx=x;by=y;memcpy(best,path,n*sizeof(*path));}}assert(face&&bn<CELLS);travel(g,best,bn);assert(g->px==bx&&g->py==by);step(g,face);wait(g,1);assert(g->px==bx&&g->py==by);press(g,K_CONFIRM);assert(g->dialog_active);interactions++;}
static void finish_dialog(Game *g,int count){for(int i=0;i<count;i++){assert(g->dialog_active);wait(g,g->dialog_len+1);press(g,K_CONFIRM);wait(g,1);}assert(!g->dialog_active);}
static int dialogues(int obj){switch(obj){case 30:return 4;case 35:return 4;case 36:return 2;case 38:return 2;case 39:return 8;case 40:return 7;default:return 1;}}
int main(int argc,char **argv){assert(game_load_visual("data/visual.lz4"));Game g;game_init(&g,"TESTER",audio);assert(g.room==2);wait(&g,11);render(&g,argc>1?"tests/warning.ppm":NULL);press(&g,K_CONFIRM);assert(g.room==9);wait(&g,200);render(&g,argc>1?"tests/intro.ppm":NULL);wait(&g,1000);assert(g.typed==game_text_length(9));press(&g,K_START);assert(g.room==4);assert(g.px==160&&g.py==16);render(&g,argc>1?"tests/town.ppm":NULL);
 for(int i=0;i<town_4.ni;i++){const MapInstance *p=&town_4.inst[i];if(p->obj==7||p->obj==26)continue;approach(&g,p->x,p->y);if(interactions==1)render(&g,argc>1?"tests/dialog.ppm":NULL);finish_dialog(&g,dialogues(p->obj));assert(g.room==4);}
 press(&g,K_ESC);assert(g.room==6);wait(&g,149);assert(g.room==7);assert(sounds[SOUND_PLAY][17]>=1);render(&g,argc>1?"tests/flash.ppm":NULL);wait(&g,100);assert(g.room==5);render(&g,argc>1?"tests/trap.ppm":NULL);
 /* Visit every sign in the altered town before the final NPC. */
 for(int i=0;i<town_5.ni;i++){const MapInstance *p=&town_5.inst[i];if(p->obj!=29)continue;approach(&g,p->x,p->y);if(strstr(p->text,"{PLAYER}"))assert(strstr(g.dialog,"TESTER"));finish_dialog(&g,1);assert(g.room==5);}
 for(int i=0;i<town_5.ni;i++){const MapInstance *p=&town_5.inst[i];if(p->obj!=40)continue;approach(&g,p->x,p->y);finish_dialog(&g,7);assert(g.room==10);}
 wait(&g,1000);render(&g,argc>1?"tests/ending.ppm":NULL);press(&g,K_ESC);assert(g.quit);for(int i=16;i<=26;i++)assert(sounds[SOUND_PLAY][i]||sounds[SOUND_LOOP][i]);assert(interactions==22);printf("PASS: all 7 rooms, %d interactions, %d traversed warps, %u simulated 30-Hz ticks, all 11 sound IDs\n",interactions,warps,steps);
#ifdef TEST_RENDER
 assert(skipped&&rendered);printf("PASS: unchanged-frame skipping, %u rendered / %u skipped, %u pixel comparisons\n",rendered,skipped,steps);
#endif
 game_unload_visual();(void)argv;return 0;}
