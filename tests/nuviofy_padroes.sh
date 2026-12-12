#!/bin/bash
# Casa (2026-12-13): a new install of Nuviofy keeps its factory values across the second start,
# and the TMDB key typed on the TV is read back, masked and forgotten. See the .c.
#   bash tests/nuviofy_padroes.sh
export TMPDIR="${TMPDIR:-/tmp}"
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c src/dts/*.c; do
  case "$source" in src/main.c|src/ajustes.c) continue;; esac
  sources+=("$source")
done
if [ "$(uname)" = Darwin ]; then
  flags="-I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -L/opt/homebrew/lib"
  libs="-lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL"
else
  flags="-I/usr/include/SDL2 -D_GNU_SOURCE"
  libs="-lSDL2 -lSDL2_image -lSDL2_ttf -lz -lGLESv2 -lGL -lm -lpthread -ldl"
fi
cc "${sources[@]}" tests/nuviofy_padroes.c -Isrc -o "$TMPDIR/nuviofy-padroes" -DNV_NUVIOFY=1 \
  -O1 -g $flags $libs -w
"$TMPDIR/nuviofy-padroes"
