#include <assert.h>
#include <stdio.h>
#include "../src/shot_combo.h"
#define T 0x1000u
#define R 0x0200u
#define X 0x4000u
#define MASK (T|R)
static void check(ShotCombo *s,unsigned raw,unsigned want,int want_capture){
    int capture=-1;
    unsigned got=shot_combo_update(s,raw,MASK,&capture);
    assert(got==want && capture==want_capture);
}
int main(void){
    for(int i=0;i<2;i++)for(int j=0;j<2;j++){
        unsigned first=i?T:R, last=j?T:R;
        ShotCombo s={0};
        check(&s,first,0,0);
        for(int k=0;k<120;k++)check(&s,first,0,0);
        check(&s,MASK,0,1);
        check(&s,MASK,0,0);
        check(&s,last,0,0);
        check(&s,MASK,0,0);
        check(&s,last,0,0);
        check(&s,0,0,0);
        check(&s,MASK,0,1);
        check(&s,0,0,0);
        check(&s,T,0,0);check(&s,0,T,0);check(&s,0,0,0);
        check(&s,R,0,0);check(&s,0,R,0);check(&s,0,0,0);
    }
    ShotCombo s={0};check(&s,X|T,X,0);check(&s,X|MASK,X,1);check(&s,X|R,X,0);check(&s,X,X,0);check(&s,0,0,0);
    puts("PASS: staggered chord, both press/release orders, long hold, repeat, standalone taps, unrelated input");
}
