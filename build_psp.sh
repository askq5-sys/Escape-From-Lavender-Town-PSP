#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
export PSPDEV="${PSPDEV:-$HOME/pspdev}"
export PATH="$PSPDEV/bin:$PATH"
command -v psp-config >/dev/null || { echo 'PSPSDK not found. Set PSPDEV to your SDK directory.' >&2; exit 1; }
for file in src/game_data.h src/audio_data.h data/visual.lz4 data/a{16,17,18,19,23,24,26}.mp3 data/a{20,21,22,25}.pcm; do
  [[ -s "$file" ]] || { echo "Missing $file. Run bash prepare_assets.sh /path/to/escape_from_lavender_town.exe first." >&2; exit 1; }
done
bash tools/fetch_minimp3.sh
# Verify the actual decoder and every packed audio file before building the PSP executable.
command -v cc >/dev/null || { echo 'Host compiler required: sudo apt install build-essential' >&2; exit 1; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -O2 -std=gnu11 src/mp3_stream.c tests/test_mp3.c -lm -o "$tmp/test_mp3"
"$tmp/test_mp3"
make clean
make -j"$(nproc)"
dist=dist/PSP/GAME/EscapeFromLavenderTown
mkdir -p "$dist/data"
cp EBOOT.PBP "$dist/"
# Remove only obsolete generated files from dist; keep the original source assets.
rm -f "$dist/data/visual.bin" "$dist/data/"a{16,17,18,19,23,24,26}.pcm
cp data/visual.lz4 data/a{16,17,18,19,23,24,26}.mp3 data/a{20,21,22,25}.pcm "$dist/data/"
echo "Copy dist/PSP/GAME/EscapeFromLavenderTown to ms0:/PSP/GAME/ (replace old data folder)"
du -sh "$dist"
