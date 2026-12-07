#include "mp3_stream.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_STDIO
#include "../third_party/minimp3/minimp3_ex.h"
struct LavMp3 {mp3dec_ex_t dec;mp3dec_io_t io;FILE *f;int channels;unsigned frames;const unsigned char *mem;size_t size,pos;};
static size_t read_cb(void *buf,size_t n,void *ctx){return fread(buf,1,n,(FILE*)ctx);}
static int seek_cb(uint64_t pos,void *ctx){if(pos>LONG_MAX)return -1;return fseek((FILE*)ctx,(long)pos,SEEK_SET);}
static size_t mem_read(void *buf,size_t n,void *ctx){LavMp3 *s=ctx;size_t left=s->size-s->pos;if(n>left)n=left;memcpy(buf,s->mem+s->pos,n);s->pos+=n;return n;}
static int mem_seek(uint64_t pos,void *ctx){LavMp3 *s=ctx;if(pos>s->size)return -1;s->pos=(size_t)pos;return 0;}
static int begin(LavMp3 *s){
 int rc=mp3dec_ex_open_cb(&s->dec,&s->io,MP3D_SEEK_TO_SAMPLE|MP3D_DO_NOT_SCAN);
 if(rc)return rc;
 if(s->dec.info.hz!=44100||s->dec.info.channels!=s->channels||s->dec.info.layer!=3)return -101;
 if(s->dec.detected_samples!=(uint64_t)s->frames*s->channels)return -102;
 return 0;
}
LavMp3 *lav_mp3_open(FILE *f,int channels,unsigned frames,int *error){
 LavMp3 *s=calloc(1,sizeof *s);if(!s){*error=-100;return NULL;}
 s->f=f;s->channels=channels;s->frames=frames;s->io.read=read_cb;s->io.read_data=f;s->io.seek=seek_cb;s->io.seek_data=f;
 *error=begin(s);if(*error){lav_mp3_close(s);return NULL;}return s;
}
LavMp3 *lav_mp3_open_memory(const void *data,size_t size,int channels,unsigned frames,int *error){
 LavMp3 *s=calloc(1,sizeof *s);if(!s){*error=-100;return NULL;}
 s->mem=data;s->size=size;s->channels=channels;s->frames=frames;
 s->io.read=mem_read;s->io.read_data=s;s->io.seek=mem_seek;s->io.seek_data=s;
 *error=begin(s);if(*error){lav_mp3_close(s);return NULL;}return s;
}
int lav_mp3_read(LavMp3 *s,int16_t *pcm,int frames){
 size_t n=mp3dec_ex_read(&s->dec,pcm,(size_t)frames*s->channels);
 if(s->dec.last_error||(s->f&&ferror(s->f))||n%(size_t)s->channels)return -1;
 return (int)(n/s->channels);
}
int lav_mp3_rewind(LavMp3 *s){/* Reopen to reset delay/padding without scanning the full file for a seek index. */
 mp3dec_ex_close(&s->dec);if(s->f)clearerr(s->f);else s->pos=0;return begin(s);
}
void lav_mp3_close(LavMp3 *s){if(s){mp3dec_ex_close(&s->dec);free(s);}}
