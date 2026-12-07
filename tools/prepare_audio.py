#!/usr/bin/env python3
import ctypes as C, ctypes.util, pathlib, subprocess, json, sys, tempfile
root=pathlib.Path(__file__).resolve().parents[1]
manifest=json.loads((root/'original/manifest.json').read_text())
output=root/'data';output.mkdir(exist_ok=True)
RATE=44100

def midi_to_wave(source,dest,sf):
    lib=C.CDLL(ctypes.util.find_library('fluidsynth') or 'libfluidsynth.so.3'); P=C.c_void_p;I=C.c_int;S=C.c_char_p
    def bind(name,ret,*args):
        f=getattr(lib,name);f.restype=ret;f.argtypes=args;return f
    settings=bind('new_fluid_settings',P)()
    setnum=bind('fluid_settings_setnum',I,P,S,C.c_double);setstr=bind('fluid_settings_setstr',I,P,S,S)
    setnum(settings,b'synth.sample-rate',RATE);setnum(settings,b'synth.gain',0.55)
    setstr(settings,b'audio.file.name',str(dest).encode());setstr(settings,b'audio.file.type',b'wav');setstr(settings,b'audio.file.format',b's16');setstr(settings,b'player.timing-source',b'sample')
    synth=bind('new_fluid_synth',P,P)(settings)
    assert synth and bind('fluid_synth_sfload',I,P,S,I)(synth,str(sf).encode(),1)>=0
    player=bind('new_fluid_player',P,P)(synth)
    assert player and bind('fluid_player_add',I,P,S)(player,str(source).encode())==0 and bind('fluid_player_play',I,P)(player)==0
    render=bind('new_fluid_file_renderer',P,P)(synth);assert render
    status=bind('fluid_player_get_status',I,P);process=bind('fluid_file_renderer_process_block',I,P)
    try:
        blocks=0
        while status(player)==1:
            if process(render)!=0:raise RuntimeError('MIDI rendering failed')
            blocks+=1
            if blocks>RATE*1800//64:raise RuntimeError('MIDI exceeds 30 minutes')
        for _ in range(RATE//64):process(render)
    finally:
        for name,ptr in [('delete_fluid_file_renderer',render),('delete_fluid_player',player),('delete_fluid_synth',synth),('delete_fluid_settings',settings)]:bind(name,None,P)(ptr)

def main():
    sf=pathlib.Path(sys.argv[1]) if len(sys.argv)>1 else pathlib.Path('/usr/share/sounds/sf2/TimGM6mb.sf2');table=[]
    for sid,sound in manifest['sounds'].items():
        original=root/'original/sounds'/sound['file'];dst=output/f'a{int(sid):02}.pcm'
        with tempfile.TemporaryDirectory() as temp:
            source=original
            if original.suffix.lower()=='.mid':
                source=pathlib.Path(temp)/'render.wav';midi_to_wave(original,source,sf);channels=2
            else:
                channels=int(subprocess.check_output(['ffprobe','-v','error','-select_streams','a:0','-show_entries','stream=channels','-of','csv=p=0',str(original)]).strip());channels=min(2,max(1,channels))
            subprocess.run(['ffmpeg','-nostdin','-v','error','-y','-i',str(source),'-ar',str(RATE),'-ac',str(channels),'-c:a','pcm_s16le','-f','s16le',str(dst)],check=True)
        n=dst.stat().st_size;assert n>0 and n%(channels*2)==0
        table.append((int(sid),channels,n//(channels*2),round(sound['volume']*32767)))
        print(sid,channels,n,round(n/(channels*2*RATE),2),flush=True)
    (root/'src/audio_data.h').write_text('#ifndef AUDIO_DATA_H\n#define AUDIO_DATA_H\n#define AUDIO_RATE 44100\ntypedef struct {int channels,frames,gain;} AudioInfo;\nstatic const AudioInfo audio_info[27]={\n'+''.join(f' [{i}]={{{c},{f},{g}}},\n' for i,c,f,g in table)+'};\n#endif\n')
if __name__=='__main__':main()
