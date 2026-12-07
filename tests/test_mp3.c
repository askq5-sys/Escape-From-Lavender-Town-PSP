#include "../src/audio_data.h"
#include "../src/mp3_stream.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
 for(int id=16;id<=26;id++){
  const AudioInfo *a=&audio_info[id];if(!a->mp3)continue;
  char path[64];snprintf(path,sizeof path,"data/a%02d.mp3",id);
  FILE *f=fopen(path,"rb");if(!f)return 1;
  int err=0;LavMp3 *s=lav_mp3_open(f,a->channels,(unsigned)a->frames,&err);
  if(!s){fprintf(stderr,"MP3 %d open error %d\n",id,err);return 1;}
  int16_t buf[1024],first[1024];unsigned done=0;
  while(done<(unsigned)a->frames){int want=a->frames-(int)done;if(want>512)want=512;
   int n=lav_mp3_read(s,buf,want);if(n!=want){fprintf(stderr,"MP3 %d frame %u expected %d got %d\n",id,done,want,n);return 1;}
   if(!done)memcpy(first,buf,(size_t)n*a->channels*2);done+=(unsigned)n;
  }
  if(lav_mp3_read(s,buf,512)!=0||lav_mp3_rewind(s)||lav_mp3_read(s,buf,512)!=512||memcmp(first,buf,512*a->channels*2)){fprintf(stderr,"MP3 %d EOF/loop test failed\n",id);return 1;}
  lav_mp3_close(s);fclose(f);printf("PASS MP3 %d: %u frames, EOF and repeat\n",id,done);
 }
 return 0;
}
