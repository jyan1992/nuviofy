#!/bin/bash
export TMPDIR="${TMPDIR:-/tmp}"
TMPDIR="${TMPDIR%/}"
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR}/nuvio-detail-layout.XXXXXX")
trap 'rm -rf "$work"' EXIT
# Casa (2026-12-18): portable, Homebrew on macOS and pkg-config + GLES2 on Linux (as ajustes_failover.sh).
if [[ "$(uname -s)" == Darwin ]]; then
  plat=(-I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -Wno-macro-redefined)   # clang-only flag, kept on macOS
  libs=(-L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL)
else
  read -r -a sdk_flags <<< "$(pkg-config --cflags sdl2 SDL2_image SDL2_ttf)"
  read -r -a sdk_libs <<< "$(pkg-config --libs sdl2 SDL2_image SDL2_ttf)"
  plat=(-DNV_LINUX_DESKTOP "${sdk_flags[@]}")
  libs=("${sdk_libs[@]}" -lz -lGLESv2 -pthread -lm -ldl)
fi
cc -c src/descoberta.c -Drede_baixar=buscar_fixture -Isrc \
  "${plat[@]}" -O1 -g -o "$work/descoberta.o"
sources=()
for source in src/*.c src/dts/*.c; do
  case "$source" in src/main.c|src/detail.c|src/descoberta.c) continue;; esac
  sources+=("$source")
done
cc "${sources[@]}" "$work/descoberta.o" tests/detail_layout.c -Isrc -o ${TMPDIR:-/tmp}/nuvio-detail-layout-tests \
  -O1 -g "${plat[@]}" "${libs[@]}" -Wno-deprecated-declarations
${TMPDIR:-/tmp}/nuvio-detail-layout-tests
