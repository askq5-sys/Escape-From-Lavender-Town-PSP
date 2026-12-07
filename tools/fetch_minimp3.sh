#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
rev=afb604c06bc8beb145fecd42c0ceb5bda8795144
dest=third_party/minimp3
if [[ -s "$dest/minimp3.h" && -s "$dest/minimp3_ex.h" && -s "$dest/LICENSE" && -f "$dest/REVISION" && "$(cat "$dest/REVISION")" == "$rev" ]]; then exit 0; fi
command -v curl >/dev/null || { echo 'Install curl: sudo apt install curl' >&2; exit 1; }
mkdir -p "$dest"
for name in minimp3.h minimp3_ex.h LICENSE; do
  curl -fL --retry 2 --connect-timeout 15 "https://raw.githubusercontent.com/lieff/minimp3/$rev/$name" -o "$dest/$name.tmp"
  test -s "$dest/$name.tmp"
  mv "$dest/$name.tmp" "$dest/$name"
done
printf '%s\n' "$rev" > "$dest/REVISION"
