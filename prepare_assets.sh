#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
if [[ $# -lt 1 || $# -gt 2 ]]; then
  echo "Usage: bash prepare_assets.sh /path/to/escape_from_lavender_town.exe [GM soundfont.sf2]" >&2
  exit 2
fi
exe=$(realpath "$1")
sf=${2:-/usr/share/sounds/sf2/TimGM6mb.sf2}
sf=$(realpath "$sf")
[[ -f "$exe" && -f "$sf" ]] || { echo 'Original EXE or SoundFont missing.' >&2; exit 1; }
for cmd in python3 ffmpeg ffprobe; do
  command -v "$cmd" >/dev/null || { echo "Missing: $cmd" >&2; exit 1; }
done
python3 - <<'PY'
import ctypes.util
from PIL import Image
for lib in ('fluidsynth','lz4'):
    if not ctypes.util.find_library(lib): raise SystemExit('Missing shared library: '+lib)
PY
python3 tools/extract_original.py "$exe"
python3 tools/prepare_audio.py "$sf"
python3 tools/prepare_compact.py
cp compact/visual.lz4 compact/a{16,17,18,19,23,24,26}.mp3 compact/a{20,21,22,25}.pcm data/
echo 'Assets ready. Run bash build_psp.sh.'
