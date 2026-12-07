#!/usr/bin/env python3
"""Local intro MP3 upgrade using quality-based VBR encoding."""
import pathlib, re, shutil, subprocess, tempfile

root = pathlib.Path(__file__).resolve().parents[1]
data = root / 'data'
header = root / 'src/audio_data.h'
source = data / 'a19.pcm'
dest = data / 'a19.mp3'
text = header.read_text()
m = re.search(r'(\[19\]=\{(\d+),(\d+),\d+,)(\d+)(,1\})', text)
if not m:
    raise SystemExit('Unexpected audio_data.h format; no changes made.')
channels, frames, old_size = map(int, (m[2], m[3], m[4]))
if channels != 2 or not source.is_file() or source.stat().st_size != frames * channels * 2:
    raise SystemExit('Original stereo data/a19.pcm missing or wrong size. Run prepare_assets.sh with your original EXE instead.')
if not dest.is_file() or dest.stat().st_size != old_size:
    raise SystemExit('Existing a19.mp3 and audio_data.h disagree; no changes made.')
with tempfile.TemporaryDirectory(dir=data) as temp:
    out = pathlib.Path(temp) / 'a19.mp3'
    subprocess.run(['ffmpeg','-nostdin','-v','error','-y','-f','s16le','-ar','44100','-ac',str(channels),'-i',str(source),'-c:a','libmp3lame','-q:a','5','-compression_level','0','-write_xing','1','-id3v2_version','0','-map_metadata','-1',str(out)], check=True)
    pcm = subprocess.check_output(['ffmpeg','-nostdin','-v','error','-i',str(out),'-f','s16le','-acodec','pcm_s16le','-'])
    if len(pcm) != source.stat().st_size:
        raise SystemExit('Decoded duration mismatch; no changes made.')
    size = out.stat().st_size
    # Known original track fits the old PSP-1000 cache at this size.
    if size > 1640071:
        raise SystemExit(f'VBR file is {size} bytes (cache target <= 1640071); no changes made.')
    new_text = text[:m.start(4)] + str(size) + text[m.end(4):]
    backup = data / 'intro96_backup'
    if not backup.exists():
        backup.mkdir()
        shutil.copy2(dest, backup / 'a19.mp3')
        shutil.copy2(header, backup / 'audio_data.h')
    backup_current = data / 'intro_before_vbr'
    if not backup_current.exists():
        backup_current.mkdir()
        shutil.copy2(dest, backup_current / 'a19.mp3')
        shutil.copy2(header, backup_current / 'audio_data.h')
    shutil.copy2(out, dest)
    header.write_text(new_text)
    print(f'Intro: {old_size} -> {size} bytes, {frames} stereo frames; previous version backed up in {backup_current.relative_to(root)}')
