#include "../src/game.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t pixels[512*272], before[512*272];
static const char *labels[]={"Movement","Action","Start","Controls Menu","Cursed World","Reset to Defaults","Back"};
static const char *values[]={"D-Pad + Analog","X","START","SELECT","HOME / Square",NULL,NULL};
static void draw(int row,int capture,unsigned phase){game_render_controls(pixels,512,480,272,labels,values,row,"Press a button...",capture,phase);}
static uint32_t sample(int row){return pixels[(36+25*row-3)*512+12];}
int main(void){assert(game_load_visual("data/visual.lz4"));
 for(int row=0;row<7;row++){
  draw(row,0,0);assert(sample(row)==0xff45382fu);
  draw(row,1,0);assert(sample(row)==0xff45382fu);memcpy(before,pixels,sizeof before);
  draw(row,1,20);
  if(row>=1&&row<=4){assert(sample(row)==0xff080808u);
   for(int y=0;y<272;y++)for(int x=0;x<480;x++){if(y<36+25*row-4||y>=36+25*row+20||x<10||x>=470)assert(pixels[y*512+x]==before[y*512+x]);if(before[y*512+x]==0xffffffffu)assert(pixels[y*512+x]==0xffffffffu);}
   unsigned prev=0xff45382fu;for(unsigned t=0;t<=20;t++){draw(row,1,t);unsigned c=sample(row);assert(c<=prev);prev=c;}for(unsigned t=21;t<=40;t++){draw(row,1,t);unsigned c=sample(row);assert(c>=prev);prev=c;}assert(prev==0xff45382fu);
  }else assert(sample(row)==0xff45382fu);
  draw(row,0,20);assert(sample(row)==0xff45382fu);
 }
 game_unload_visual();puts("PASS: all 4 binding rows fade to background and back, fixed non-binding rows, unchanged white glyphs and other rows, steady selection restored");
}
