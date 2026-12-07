import pathlib,re,subprocess,ctypes as C,ctypes.util,struct,json,hashlib
root=pathlib.Path(__file__).resolve().parents[1]; data=root/'data'; out=root/'compact';out.mkdir(exist_ok=True)
bitrates={16:64,17:80,18:80,19:160,23:96,24:96,26:96}
info=(root/'src/audio_data.h').read_text(); rows=[]; report=[]
for sid,ch,frames,gain in (map(int,m) for m in re.findall(r'\[(\d+)\]=\{(\d+),(\d+),(\d+)(?:,\d+,\d+)?\}',info)):
 src=data/f'a{sid:02}.pcm'; dst=out/f'a{sid:02}.{"mp3" if sid in bitrates else "pcm"}'
 if sid in bitrates:
  cmd=['ffmpeg','-nostdin','-v','error','-y','-f','s16le','-ar','44100','-ac',str(ch),'-i',str(src),'-c:a','libmp3lame','-b:a',str(bitrates[sid])+'k','-compression_level','0','-write_xing','1','-id3v2_version','0','-map_metadata','-1']
  if sid==19:
   # VBR preserves the quiet synth detail and fits the original RAM cache.
   cmd[cmd.index('-b:a'):cmd.index('-b:a')+2]=['-q:a','5']
  if sid==16:cmd+=['-cutoff','15000']
  subprocess.run(cmd+[str(dst)],check=True)
  dec=subprocess.check_output(['ffmpeg','-nostdin','-v','error','-i',str(dst),'-f','s16le','-acodec','pcm_s16le','-'])
  assert len(dec)==src.stat().st_size,(sid,len(dec),src.stat().st_size)
 else: dst.write_bytes(src.read_bytes())
 rows.append((sid,ch,frames,gain,dst.stat().st_size,int(sid in bitrates)))
 report.append(dict(id=sid,original=src.stat().st_size,packed=dst.stat().st_size,frames=frames,channels=ch,codec=dst.suffix[1:],kbps=(round(dst.stat().st_size*8*44100/frames/1000,1) if sid==19 else bitrates.get(sid))))
 print(sid,src.stat().st_size,dst.stat().st_size,frames,flush=True)
lib=C.CDLL(C.util.find_library('lz4')); lib.LZ4_compress_HC.argtypes=[C.c_char_p,C.c_void_p,C.c_int,C.c_int,C.c_int];lib.LZ4_compress_HC.restype=C.c_int
visual=(data/'visual.bin').read_bytes(); block=256*1024; packed=bytearray(b'LVZ1'+struct.pack('<II',len(visual),block))
for i in range(0,len(visual),block):
 chunk=visual[i:i+block]; buf=C.create_string_buffer(len(chunk)+len(chunk)//255+32); n=lib.LZ4_compress_HC(chunk,buf,len(chunk),len(buf),12); assert n>0
 if n>=len(chunk): packed+=struct.pack('<II',len(chunk),len(chunk))+chunk
 else: packed+=struct.pack('<II',n,len(chunk))+buf.raw[:n]
(out/'visual.lz4').write_bytes(packed)
(root/'src/audio_data.h').write_text('#ifndef AUDIO_DATA_H\n#define AUDIO_DATA_H\n#define AUDIO_RATE 44100\ntypedef struct {int channels,frames,gain;unsigned bytes;int mp3;} AudioInfo;\nstatic const AudioInfo audio_info[27]={\n'+''.join(f' [{i}]={{{c},{f},{g},{b},{m}}},\n' for i,c,f,g,b,m in rows)+'};\n#define VISUAL_PACKED_SIZE '+str(len(packed))+'u\n#endif\n')
report={'audio':report,'visual':{'original':len(visual),'packed':len(packed),'sha256':hashlib.sha256(visual).hexdigest()}}; (root/'PACK_REPORT.json').write_text(json.dumps(report,indent=2)); print('total',sum(p.stat().st_size for p in out.iterdir()),'visual',len(packed))
