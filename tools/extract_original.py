#!/usr/bin/env python3
"""Static extractor for the supplied Escape From Lavender Town GM8.0 build.
No Windows executable is executed. Python 3 + Pillow required.
Format reference: OpenGMK gm8exe (https://github.com/OpenGMK/OpenGMK).
"""
import sys, pathlib, struct, hashlib
if len(sys.argv) not in (2,3):
    raise SystemExit("usage: python tools/extract_original.py escape_from_lavender_town.exe [output_directory]")
p=pathlib.Path(sys.argv[1])
b=p.read_bytes()
if hashlib.sha256(b).hexdigest() != "9036c65dff966ce6cbc5a2e48ff046f32ee5466f705abcd23040f7685ac6da4f":
    raise SystemExit("This extractor targets the exact original EXE supplied for the port; unexpected SHA256.")
u=lambda o:struct.unpack_from("<I",b,o)[0]
assert b[0xa49be:0xa49be+8]==bytes.fromhex("8b45f4e82abdfdff")
o=u(0x144ac0)
assert u(o)==0x12d591 and u(o+4)==800

import zlib,time
d=bytearray(b)
o+=16
n=u(o); settings=zlib.decompress(b[o+4:o+4+n]);o+=4+n
n=u(o); print(b[o+4:o+4+n]);o+=4+n
n=u(o); print('dll',n);o+=4+n
a,c=struct.unpack_from('<II',b,o);o+=8+4*a
swap=b[o:o+256];o+=256+4*c
n=u(o);o+=4
print(a,c,n,o,len(b),len(set(swap)))
rev=bytes(swap.index(i) for i in range(256))
t=time.time()
for i in range(n-1,0,-1): d[o+i]=(rev[d[o+i]]-d[o+i-1]-i)&255
for i in range(n-1,-1,-1):
    j=max(i-swap[i&255],0);d[o+i],d[o+j]=d[o+j],d[o+i]
print(time.time()-t,d[o:o+80].hex())
q=o+4+4*struct.unpack_from('<I',d,o)[0]+24
print(q,d[q:q+100].hex())
q0=q
def readu():
 global q
 v=struct.unpack_from('<I',d,q)[0];q+=4;return v
def blob():
 global q
 n=readu();v=bytes(d[q:q+n]);q+=n;return v
print(readu(),readu())
assets={}
for k in ['triggers','constants','sounds','sprites','backgrounds','paths','scripts','fonts','timelines','objects','rooms']:
 ver=readu(); count=readu();print(k,ver,count,q)
 assert ver==800
 if k=='constants':
  assets[k]=[(blob(),blob()) for _ in range(count)]
 else:
  assets[k]=[zlib.decompress(blob()) for _ in range(count)]
  print('live',sum(x[:4]!=b'\0'*4 for x in assets[k]))
print('last',readu(),readu())
print('included',readu(),(count:=readu()))
assets['included']=[zlib.decompress(blob()) for _ in range(count)]
print('help',readu()); helpdata=zlib.decompress(blob())
print('libs',readu(),(count:=readu())); libs=[blob() for _ in range(count)]
print('order',readu(),(count:=readu())); order=[readu() for _ in range(count)]
print(order,q,len(d))
class R:
 def __init__(self,b):self.b=b;self.p=4
 def take(self,n):
  assert 0<=n<=len(self.b)-self.p,(self.p,n,len(self.b))
  v=self.b[self.p:self.p+n];self.p+=n;return v
 def i(self):return struct.unpack('<i',self.take(4))[0]
 def ints(self,n):return [self.i() for _ in range(n)]
 def s(self):return self.take(self.i()).decode('cp1252',errors='replace')
 def block(self):return self.take(self.i())
def live(k):
 return [(i,R(x)) for i,x in enumerate(assets[k]) if x[:4]!=b'\0'*4]
def act(r):
 h=r.ints(8); assert h[0]==440
 fn,code=r.s(),r.s();n=r.i();assert r.i()==8
 types=r.ints(8);target,rel,num=r.ints(3);assert num==8
 args=[r.s() for _ in range(8)];inv=r.i()
 return dict(id=h[2],lib=h[1],kind=h[3],condition=h[5],exec=h[7],fn=fn,code=code,args=args[:n],types=types[:n],target=target,relative=rel,invert=inv)
objs={}
for i,r in live('objects'):
 name=r.s(); ver=r.i(); fields=r.ints(7); assert r.i()==11
 ev={}
 for cat in range(12):
  while (idx:=r.i())>=0:
   assert r.i()==400
   ev[f'{cat}:{idx}']=[act(r) for _ in range(r.i())]
 assert r.p==len(r.b)
 objs[i]=dict(name=name,fields=fields,events=ev)
 print(i,name,fields,list(ev))

rooms={}
for i,r in live('rooms'):
 name=r.s();ver=r.i();cap=r.s();f=r.ints(6);code=r.s()
 bg=[r.ints(10) for _ in range(r.i())];ve=r.i();views=[r.ints(14) for _ in range(r.i())]
 inst=[r.ints(4)+[r.s()] for _ in range(r.i())]
 tiles=[r.ints(9) for _ in range(r.i())];assert r.p==len(r.b)
 rooms[i]=dict(name=name,caption=cap,fields=f,code=code,bg=bg,views_enabled=ve,views=views,instances=inst,tiles=tiles)
 from collections import Counter
 print(i,name,f, 'code',repr(code),'views', [x for x in views if x[0]],'instances',Counter(objs[x[2]]['name'] for x in inst),'tiles',len(tiles))

from pathlib import Path
from PIL import Image
import json, re, math, collections, subprocess, zipfile
root=Path(sys.argv[2]).resolve() if len(sys.argv)==3 else Path(__file__).resolve().parents[1]
root.mkdir(exist_ok=True)
for s in ['original/raw','original/sounds','original/images','original/fonts','data','src','tools','tests']:
 (root/s).mkdir(parents=True,exist_ok=True)
def writej(path,x):path.write_text(json.dumps(x,indent=2,ensure_ascii=False),encoding='utf8')
sprs={};bgs={};snds={};fonts={};scripts={}
for k,v in assets.items():
 if k=='constants':continue
 for i,raw in enumerate(v):
  (root/'original/raw'/f'{k}_{i:03}.bin').write_bytes(raw)
for i,r in live('sprites'):
 name=r.s();ver=r.i();ox,oy,n=r.ints(3)
 frames=[]
 for j in range(n):
  v,w,h=r.ints(3);raw=r.block();assert v==800 and len(raw)==w*h*4
  fn=f's{i:02}_{j:03}.png'
  im=Image.frombytes('RGBA',(w,h),raw,'raw','BGRA')
  im.save(root/'original/images'/fn)
  frames.append(dict(w=w,h=h,file=fn))
 col=[]
 if n:
  if ver==810:r.i()
  per=r.i()
  for j in range(n if per else 1):
   v,w,h,l,ri,bot,top=r.ints(7); assert v==800
   raw=r.take(w*h*4)
   col.append(dict(w=w,h=h,left=l,right=ri,bottom=bot,top=top))
 assert r.p==len(r.b) or (n==0 and r.p+4==len(r.b)),(i,r.p,len(r.b))
 sprs[i]=dict(name=name,origin=[ox,oy],frames=frames,collision=col)
for i,r in live('backgrounds'):
 name=r.s();v1,v2,w,h=r.ints(4)
 fn=None
 if w*h:
  raw=r.block();assert len(raw)==w*h*4
  fn=f'b{i:02}.png'
  Image.frombytes('RGBA',(w,h),raw,'raw','BGRA').save(root/'original/images'/fn)
 assert r.p==len(r.b)
 bgs[i]=dict(name=name,w=w,h=h,file=fn)
for i,r in live('sounds'):
 name=r.s();v,k=r.ints(2);ext,src=r.s(),r.s();raw=r.block() if r.i() else b''
 fx=r.i();vol,pan=struct.unpack('<dd',r.take(16));pre=r.i();assert r.p==len(r.b)
 fn=f'{i:02}_{name}{ext}'
 (root/'original/sounds'/fn).write_bytes(raw)
 snds[i]=dict(name=name,source=src,kind=k,fx=fx,volume=vol,pan=pan,preload=pre,file=fn)
for i,r in live('fonts'):
 name=r.s();v=r.i();sysname=r.s();size,bold,italic,lo,hi=r.ints(5)
 glyphs=[r.ints(6) for _ in range(256)];w,h=r.ints(2);raw=r.block();assert len(raw)==w*h and r.p==len(r.b)
 fn=f'f{i:02}.png';im=Image.frombytes('L',(w,h),raw);im.save(root/'original/fonts'/fn)
 fonts[i]=dict(name=name,sysname=sysname,size=size,bold=bold,italic=italic,lo=lo,hi=hi,w=w,h=h,file=fn,glyphs=glyphs)
 print(i,name,sysname,size,w,h,glyphs[65],glyphs[32])
for i,r in live('scripts'):
 name=r.s();v=r.i();code=r.s();assert r.p==len(r.b)
 scripts[i]=dict(name=name,code=code)
(root/'original/settings.bin').write_bytes(settings)
(root/'original/help.bin').write_bytes(helpdata)
writej(root/'original/manifest.json',dict(source_sha256=hashlib.sha256(b).hexdigest(),order=order,objects=objs,rooms=rooms,sprites=sprs,backgrounds=bgs,sounds=snds,fonts=fonts,scripts=scripts,library_init=[x.decode('cp1252','replace') for x in libs]))
print('frames',sum(len(x['frames']) for x in sprs.values()))
# write asset pack and generated metadata
import itertools
from collections import Counter
src=root/'src'
visual=bytearray(); image_meta=[]; imap={}
def add_image(key, im):
 im=im.convert('RGBA'); idx=len(image_meta); imap[key]=idx
 image_meta.append((len(visual),im.width,im.height)); visual.extend(im.tobytes()); return idx
for i in [2,4,5,36,37,41,42,43,44,45,46,47,48,49]:
 for j,f in enumerate(sprs[i]['frames']):
  add_image(('s',i,j),Image.open(root/'original/images'/f['file']))
for i in sorted(set(t[2] for rr in rooms.values() for t in rr['tiles'])):
 add_image(('b',i,0),Image.open(root/'original/images'/bgs[i]['file']))
for i in [0,2,3,4]:
 a=Image.open(root/'original/fonts'/fonts[i]['file'])
 im=Image.new('RGBA',a.size,(255,255,255,255));im.putalpha(a);add_image(('f',i,0),im)
(root/'data/visual.bin').write_bytes(visual)
print(len(visual),len(image_meta))
def cstr(s):
 # ascii escape for all nonascii
 return json.dumps(s,ensure_ascii=True).replace('\\u00','\\x') if all(ord(c)<128 for c in s) else '"'+''.join(chr(c) if 32<=c<127 and c not in (34,92) else '\\%03o'%c for c in s.encode('cp1252','replace'))+'"'
def carray(values):return '{'+','.join(map(str,values))+'}'
lines=['/* Generated from the supplied GM8.0 executable. Do not edit. */','#ifndef GAME_DATA_H','#define GAME_DATA_H','#include <stdint.h>',
'typedef struct {uint32_t offset; int w,h;} ImageInfo;',
'typedef struct {int first,count,ox,oy;} SpriteInfo;',
'typedef struct {int x,y,obj,tx,ty; const char *text;} MapInstance;',
'typedef struct {int x,y,image,sx,sy,w,h;} MapTile;',
'typedef struct {int w,h,px,py; const MapInstance *inst; int ni; const MapTile *tiles; int nt;} Town;',
'typedef struct {int x,y,w,h,advance,offset;} Glyph;',
'typedef struct {int image; const Glyph *glyphs; int height;} FontInfo;',
f'#define VISUAL_SIZE {len(visual)}u',
'static const ImageInfo images[] = {'+','.join(carray(x) for x in image_meta)+'};']
for i in [2,4,5,36,37,41,42,43,44,45,46,47,48,49]:
 pass
lines+=['static const SpriteInfo sprites[50] = {']
for i in range(50):
 if ('s',i,0) in imap:
  lines.append(f' [{i}]='+carray([imap['s',i,0],len(sprs[i]['frames']),*sprs[i]['origin']])+',')
lines+=['};']
for i in [0,2,3,4]:
 lines+= [f'static const Glyph glyphs_{i}[256] = {{'+','.join(carray(x) for x in fonts[i]['glyphs'])+'};']
lines+=['static const FontInfo fonts[5] = {']
for i in [0,2,3,4]:
 lines+=[f' [{i}]={{{imap["f",i,0]},glyphs_{i},{max(x[3] for x in fonts[i]["glyphs"])}}},']
lines+=['};']
for i in [4,5]:
 rr=rooms[i]
 inst=[]
 for x,y,obj,id,code in rr['instances']:
  if obj==7: inst.append((x,y,obj,0,0,None))
  elif obj==26:
   tx,ty=map(int,re.search(r'warpx=(\d+)\r\nwarpy=(\d+)',code).groups());inst.append((x,y,obj,tx,ty,None))
  elif obj==29:
   match=re.search(r'text="([^"]*)"',code)
   text=match.group(1) if match else "{PLAYER} run right now#he is going to kill you"
   inst.append((x,y,obj,0,0,text))
  elif obj in [30,35,36,38,39,40]:
   inst.append((x,y,obj,0,0,None))
  elif obj not in [10,31,34]:raise ValueError(obj)
 lines+=[f'static const MapInstance inst_{i}[] = {{']
 for x,y,obj,tx,ty,text in inst:
  lines.append(f'{{{x},{y},{obj},{tx},{ty},{cstr(text) if text is not None else "0"}}},')
 lines+=['};',f'static const MapTile tiles_{i}[] = {{']
 for x,y,bg,sx,sy,w,h,depth,id in rr['tiles']:
  lines.append(carray([x,y,imap['b',bg,0],sx,sy,w,h])+',')
 lines+=['};']
 p0=next(x for x in rr['instances'] if x[2]==10)
 lines+=[f'static const Town town_{i} = {{{rr["fields"][0]},{rr["fields"][1]},{p0[0]},{p0[1]},inst_{i},sizeof(inst_{i})/sizeof(inst_{i}[0]),tiles_{i},sizeof(tiles_{i})/sizeof(tiles_{i}[0])}};']
for i in [30,35,36,38,39,40]:
 gml=objs[i]['events']['3:0'][0]['args'][0]
 txt=re.findall(r'global\.text="([^"]*)"',gml)
 if i==40: txt[2]+="{PLAYER}"
 lines+=[f'static const char *const dialog_{i}[] = {{'+','.join(map(cstr,txt))+'};']
for i,label in [(37,'intro_text'),(41,'end_text')]:
 gml=objs[i]['events']['0:0'][0]['args'][0]
 txt=re.search(r'drawtext="([^"]*)"',gml).group(1)
 if label=='intro_text':
  # PSP-specific hints are appended dynamically by game.c.
  txt=txt.split("#That's all.",1)[0].split('#')
  txt='#'.join(part.strip() for part in txt).rstrip('#')
 lines+=[f'static const char {label}[] = {cstr(txt)};']
lines+=[f'#define FLASH_BG {imap["b",11,0]}','#endif']
(src/'game_data.h').write_text('\n'.join(lines)+'\n')
print(len(lines),len((src/'game_data.h').read_bytes()))