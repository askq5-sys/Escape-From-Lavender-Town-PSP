#ifndef VISUAL_PACK_H
#define VISUAL_PACK_H
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
/* LVZ1: little-endian total length and block size, then pairs of packed/plain
 * lengths and independent LZ4 blocks. Equal lengths denote literal blocks. */
static uint32_t vp_u32(const unsigned char *b){return (uint32_t)b[0]|((uint32_t)b[1]<<8)|((uint32_t)b[2]<<16)|((uint32_t)b[3]<<24);}
static int vp_length(const unsigned char **p,const unsigned char *end,size_t *n){unsigned x;do{if(*p==end)return 0;x=*(*p)++;if(*n>SIZE_MAX-x)return 0;*n+=x;}while(x==255);return 1;}
static int vp_decode(const unsigned char *src,size_t sn,unsigned char *dst,size_t dn){
 const unsigned char *p=src,*end=src+sn;size_t written=0;
 while(p<end){unsigned token=*p++;size_t lit=token>>4,match=token&15;
  if(lit==15&&!vp_length(&p,end,&lit))return 0;
  if(lit>(size_t)(end-p)||lit>dn-written)return 0;
  memcpy(dst+written,p,lit);written+=lit;p+=lit;
  if(p==end)return written==dn;
  if(end-p<2)return 0;
  unsigned offset=p[0]|((unsigned)p[1]<<8);p+=2;
  if(!offset||offset>written)return 0;
  if(match==15&&!vp_length(&p,end,&match))return 0;
  if(dn-written<4||match>dn-written-4)return 0;
  match+=4;
  if(offset>=match)memcpy(dst+written,dst+written-offset,match);
  else for(size_t i=0;i<match;i++)dst[written+i]=dst[written+i-offset];
  written+=match;
 }
 return written==dn;
}
static int vp_load(FILE *f,unsigned char *dst,size_t size){
 unsigned char head[12];if(fread(head,1,sizeof head,f)!=sizeof head)return 0;
 if(memcmp(head,"LVZ1",4)){if(fseek(f,0,SEEK_SET)!=0)return 0;return fread(dst,1,size,f)==size&&fgetc(f)==EOF&&!ferror(f);}
 size_t block=vp_u32(head+8);if(vp_u32(head+4)!=size||!block||block>256*1024)return 0;
 unsigned char *buf=malloc(block);if(!buf)return 0;size_t done=0;int ok=0;
 while(done<size){unsigned char h[8];if(fread(h,1,8,f)!=8)goto end;
  size_t packed=vp_u32(h),plain=vp_u32(h+4),expected=size-done<block?size-done:block;
  if(plain!=expected||!packed||packed>plain)goto end;
  if(packed==plain){if(fread(dst+done,1,plain,f)!=plain)goto end;}
  else if(fread(buf,1,packed,f)!=packed||!vp_decode(buf,packed,dst+done,plain))goto end;
  done+=plain;
 }
 ok=fgetc(f)==EOF&&!ferror(f);
 end:free(buf);return ok;
}
#endif
