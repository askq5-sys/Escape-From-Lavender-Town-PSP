#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
cc -std=c11 -Wall -Wextra -Werror -O2 src/game.c tests/test_game.c -lm -o tests/test_game
./tests/test_game "$@"
