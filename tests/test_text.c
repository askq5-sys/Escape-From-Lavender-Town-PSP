/* Host-only white-box regression tests for original glyph layout. */
#include "../src/game.c"
#include "../src/controls.h"
#include <assert.h>
static uint32_t pixels[512*272], saved[512*272];
static unsigned clicks;
static void sink(SoundCommand c,int id){if(c==SOUND_PLAY&&id==21)clicks++;}
static void check_page(Game *g){
 game_render(g,pixels,512,480,272);
 assert(page_height<=260&&page_width<=464);
 int ox=(480-page_width)/2,oy=max(6,(272-page_height)/2);
 const char *s=g->room==9?intro_string():end_text;
 for(int i=0;i<g->typed&&i<page_count;i++)if(page_pos[i].x>=0){
  const Glyph *glyph=&fonts[3].glyphs[(unsigned char)s[i]];
  assert(ox+page_pos[i].x>=0&&ox+page_pos[i].x+glyph->w<=480);
  assert(oy+page_pos[i].y>=0&&oy+page_pos[i].y+TEXT_INK_H<=272);
 }
}
int main(void){assert(game_load_visual("data/visual.lz4"));Game g;game_init(&g,"PLAYER",sink);g.tick=20;game_render(&g,pixels,512,480,272);for(int y=0;y<272;y++){assert(pixels[y*512]==pixels[0]);assert(pixels[y*512+479]==pixels[0]);}assert((pixels[0]&0xffffffu)>0xe0e0e0u);
 game_enter(&g,9);int body=strlen(intro_text),full=game_text_length(9);assert(full>body);for(int i=0;i<body;i++)game_step(&g,0);assert(g.typed==body);check_page(&g);memcpy(saved,pixels,sizeof pixels);
 game_step(&g,0);game_step(&g,0);unsigned before=clicks;game_step(&g,0);assert(g.typed==body+3&&clicks==before+1);check_page(&g);assert(memcmp(saved,pixels,sizeof pixels));while(g.typed<full)game_step(&g,0);check_page(&g);memcpy(saved,pixels,sizeof pixels);page_cache=0;check_page(&g);assert(!memcmp(saved,pixels,sizeof pixels));
 const uint32_t buttons[]={B_X,B_O,B_TRI,B_SQUARE,B_START,B_SELECT,B_R,B_UP,B_DOWN,B_LEFT,B_RIGHT,B_AUP,B_ADOWN,B_ALEFT,B_ARIGHT};
 for(unsigned a=0;a<sizeof buttons/sizeof *buttons;a++)for(unsigned b=0;b<sizeof buttons/sizeof *buttons;b++){game_set_control_labels(button_name(buttons[a]),button_name(buttons[b]));g.typed=game_text_length(9);for(int f=0;f<2;f++){g.fit=f;check_page(&g);}}
 game_enter(&g,10);g.typed=game_text_length(10);for(int f=0;f<2;f++){g.fit=f;check_page(&g);}game_enter(&g,4);strcpy(g.dialog,"Sorry,the game is not finished. You can quit with escape.");g.dialog_active=1;g.chars=g.dialog_len=strlen(g.dialog);TextPos pos[512];assert(dialog_layout(g.dialog,pos,144)==3);game_render(&g,pixels,512,480,272);
 game_unload_visual();puts("PASS: full-screen warning background, sequential footer, cache rebuild, 450 remapped prologue layouts, both ending layouts, three-line dialog");}
