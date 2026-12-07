#ifndef LAVENDER_CONTROLS_H
#define LAVENDER_CONTROLS_H
#include <stdint.h>
#include <stdio.h>
#include "game.h"
/* PSP digital masks and private analog direction bits. */
enum { B_SELECT=1, B_START=8, B_UP=16, B_RIGHT=32, B_DOWN=64, B_LEFT=128,
 B_L=256,B_R=512,B_TRI=4096,B_O=8192,B_X=16384,B_SQUARE=32768,B_HOME=65536,
 B_AUP=1u<<24,B_ARIGHT=1u<<25,B_ADOWN=1u<<26,B_ALEFT=1u<<27 };
#define B_DPAD (B_UP|B_RIGHT|B_DOWN|B_LEFT)
#define B_ANALOG (B_AUP|B_ARIGHT|B_ADOWN|B_ALEFT)
#define B_ALL (B_DPAD|B_ANALOG|B_SELECT|B_START|B_L|B_R|B_TRI|B_O|B_X|B_SQUARE|B_HOME)
enum { MOVE_DPAD, MOVE_ANALOG, MOVE_BOTH };
enum { ACT_ACTION,ACT_START,ACT_MENU,ACT_CURSE,ACT_COUNT };
typedef struct { int movement; uint32_t bind[ACT_COUNT]; } Controls;
static inline Controls controls_default(void){return (Controls){MOVE_BOTH,{B_X,B_START,B_SELECT,B_HOME}};}
static inline uint32_t movement_mask(int mode){return mode==MOVE_DPAD?B_DPAD:mode==MOVE_ANALOG?B_ANALOG:B_DPAD|B_ANALOG;}
static inline int binding_allowed(const Controls *c,int action,uint32_t b){
 if(!b||(b&(b-1))||!(b&B_ALL)||b==B_L||(b&movement_mask(c->movement)))return 0;
 if(b==B_HOME&&action!=ACT_CURSE)return 0;
 if(b==B_SQUARE&&action!=ACT_CURSE&&c->bind[ACT_CURSE]==B_HOME)return 0;
 if(action==ACT_CURSE&&b==B_HOME)for(int i=0;i<ACT_CURSE;i++)if(c->bind[i]==B_SQUARE)return 0;
 return 1;
}
static inline int controls_valid(const Controls *c){if(c->movement<0||c->movement>2)return 0;for(int i=0;i<ACT_COUNT;i++){if(!binding_allowed(c,i,c->bind[i]))return 0;for(int j=0;j<i;j++)if(c->bind[j]==c->bind[i])return 0;}return 1;}
/* Swap colliding bindings if both remain legal. Otherwise reject. */
static inline int controls_bind(Controls *c,int a,uint32_t b){if(a<0||a>=ACT_COUNT)return 0;Controls n=*c;for(int i=0;i<ACT_COUNT;i++)if(i!=a&&n.bind[i]==b)n.bind[i]=n.bind[a];n.bind[a]=b;if(!controls_valid(&n))return 0;*c=n;return 1;}
/* Keep valid bindings; reassign directions newly occupied by movement. */
static inline void controls_movement(Controls *c,int mode){
 if(mode<0||mode>2)return;
 Controls n=*c;n.movement=mode;Controls d=controls_default();
 for(int i=0;i<ACT_COUNT;i++)if(n.bind[i]&movement_mask(mode))n.bind[i]=0;
 const uint32_t order[]={B_X,B_START,B_SELECT,B_HOME,B_O,B_TRI,B_R,B_SQUARE,B_UP,B_RIGHT,B_DOWN,B_LEFT,B_AUP,B_ARIGHT,B_ADOWN,B_ALEFT};
 for(int i=0;i<ACT_COUNT;i++)if(!n.bind[i]){for(unsigned k=0;k<=sizeof order/sizeof *order;k++){uint32_t b=k?order[k-1]:d.bind[i];if(!binding_allowed(&n,i,b))continue;int used=0;for(int j=0;j<ACT_COUNT;j++)if(n.bind[j]==b)used=1;if(!used){n.bind[i]=b;break;}}}
 if(controls_valid(&n))*c=n;else {d.movement=mode;*c=d;}
}
static inline const char *button_name(uint32_t b){switch(b){case B_X:return "X";case B_O:return "Circle";case B_TRI:return "Triangle";case B_SQUARE:return "Square";case B_START:return "START";case B_SELECT:return "SELECT";case B_L:return "L";case B_R:return "R";case B_HOME:return "HOME";case B_UP:return "D-Pad Up";case B_DOWN:return "D-Pad Down";case B_LEFT:return "D-Pad Left";case B_RIGHT:return "D-Pad Right";case B_AUP:return "Analog Up";case B_ADOWN:return "Analog Down";case B_ALEFT:return "Analog Left";case B_ARIGHT:return "Analog Right";default:return "None";}}
static inline const char *movement_name(int m){return m==MOVE_DPAD?"D-Pad only":m==MOVE_ANALOG?"Analog only":"D-Pad + Analog";}
static inline uint32_t analog_update(uint32_t old,int x,int y){uint32_t r=0;if(x<((old&B_ALEFT)?88:72))r|=B_ALEFT;else if(x>((old&B_ARIGHT)?168:184))r|=B_ARIGHT;if(y<((old&B_AUP)?88:72))r|=B_AUP;else if(y>((old&B_ADOWN)?168:184))r|=B_ADOWN;return r;}
static inline uint32_t controls_keys(const Controls *c,uint32_t raw,int room,int home_ok){uint32_t k=0,m=raw&movement_mask(c->movement);if(m&(B_UP|B_AUP))k|=K_UP;if(m&(B_DOWN|B_ADOWN))k|=K_DOWN;if(m&(B_LEFT|B_ALEFT))k|=K_LEFT;if(m&(B_RIGHT|B_ARIGHT))k|=K_RIGHT;if(raw&c->bind[ACT_ACTION])k|=K_CONFIRM;if(raw&c->bind[ACT_START])k|=K_START;if(room==9&&(raw&c->bind[ACT_MENU]))k|=K_MENU;if(raw&B_L)k|=K_SCALE;if((room==4||room==10)&&((raw&c->bind[ACT_CURSE]&&(c->bind[ACT_CURSE]!=B_HOME||home_ok))||(c->bind[ACT_CURSE]==B_HOME&&(raw&B_SQUARE))))k|=K_ESC;return k;}
static inline int controls_read(const char *path,Controls *out){FILE *f=fopen(path,"r");if(!f)return 0;Controls c;unsigned a,b,d,e;int n=fscanf(f,"LAVENDER1 %d %x %x %x %x",&c.movement,&a,&b,&d,&e);fclose(f);if(n!=5)return 0;c.bind[0]=a;c.bind[1]=b;c.bind[2]=d;c.bind[3]=e;if(!controls_valid(&c))return 0;*out=c;return 1;}
static inline int controls_save(const Controls *c){FILE *f=fopen("controls.tmp","w");if(!f)return 0;int ok=fprintf(f,"LAVENDER1 %d %08x %08x %08x %08x\n",c->movement,(unsigned)c->bind[0],(unsigned)c->bind[1],(unsigned)c->bind[2],(unsigned)c->bind[3])>0;if(fclose(f))ok=0;if(!ok){remove("controls.tmp");return 0;}remove("controls.bak");int backed=rename("controls.cfg","controls.bak")==0;if(rename("controls.tmp","controls.cfg")){if(backed)rename("controls.bak","controls.cfg");remove("controls.tmp");return 0;}remove("controls.bak");return 1;}
#endif
