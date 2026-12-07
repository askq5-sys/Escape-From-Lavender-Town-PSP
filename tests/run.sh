#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
flags=(-std=c11 -Wall -Wextra -Werror -O2)
cc "${flags[@]}" -DTEST_RENDER src/game.c tests/test_game.c -lm -o "$tmp/test_game"
"$tmp/test_game" "$@"
cc "${flags[@]}" tests/test_controls.c -lm -o "$tmp/test_controls"
"$tmp/test_controls"
cc "${flags[@]}" tests/test_text.c -lm -o "$tmp/test_text"
"$tmp/test_text"
cc "${flags[@]}" src/game.c tests/test_menu_pulse.c -lm -o "$tmp/test_menu_pulse"
"$tmp/test_menu_pulse"
cc "${flags[@]}" tests/test_audio_mix.c -o "$tmp/test_audio_mix"
"$tmp/test_audio_mix"
