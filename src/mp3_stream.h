#ifndef LAV_MP3_STREAM_H
#define LAV_MP3_STREAM_H
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
typedef struct LavMp3 LavMp3;
/* FILE ownership remains with the caller. Output is interleaved signed PCM. */
LavMp3 *lav_mp3_open(FILE *f,int channels,unsigned frames,int *error);
/* Memory remains owned by the caller and must outlive the decoder. */
LavMp3 *lav_mp3_open_memory(const void *data,size_t size,int channels,unsigned frames,int *error);
int lav_mp3_read(LavMp3 *s,int16_t *pcm,int frames);
int lav_mp3_rewind(LavMp3 *s);
void lav_mp3_close(LavMp3 *s);
#endif
