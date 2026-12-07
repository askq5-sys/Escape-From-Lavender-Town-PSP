#ifndef GAME_H
#define GAME_H
#include <stdint.h>
#include <stddef.h>
enum { K_UP=1,K_DOWN=2,K_LEFT=4,K_RIGHT=8,K_CONFIRM=16,K_START=32,K_ESC=64,K_SKIP=128,K_Q=256,K_SCALE=512,K_MENU=1024 };
typedef enum { SOUND_PLAY, SOUND_LOOP, SOUND_STOP_ALL } SoundCommand;
typedef void (*SoundSink)(SoundCommand command,int id);
typedef struct {
 int room,tick,quit,fit,px,py,dir,dx,dy,remaining,walkframe;
 int vx,vy,vw,vh,warp,wx,wy,flash_timer,flash_timing,flash_frame,flash_visible,npc_frame;
 int dialog_obj,dialog_part,dialog_active,chars,dialog_len,typed,delay_dialog;
 uint32_t previous,rng;
 char player[64],dialog[512];
 const char *quit_reason;
 SoundSink audio;
} Game;
int game_load_visual(const char *filename);
void game_unload_visual(void);
void game_init(Game *g,const char *player,SoundSink audio);
void game_enter(Game *g,int room);
void game_step(Game *g,uint32_t keys);
int game_text_length(int room);
void game_set_control_labels(const char *start,const char *menu);
void game_render_controls(uint32_t *out,int pitch,int w,int h,const char *const *labels,const char *const *values,int selected,const char *message,int capture,unsigned pulse_step);
void game_render(const Game *g,uint32_t *out,int pitch,int width,int height);
int game_render_changed(const Game *previous,const Game *current);
int game_solid(const Game *g,int x,int y);
#endif
