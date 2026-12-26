#!/bin/bash
# #595: opening another title clears a queued watched action.
#   bash tests/detail_assistido.sh
export TMPDIR="${TMPDIR:-/tmp}"
TMPDIR="${TMPDIR%/}"
set -eu
cd "$(dirname "$0")/.."
sources=()
for source in src/*.c src/dts/*.c; do
  case "$source" in src/main.c|src/detail.c|src/rede.c) continue;; esac
  sources+=("$source")
done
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
cc -Drede_pedir=nv_base_rede_pedir -c src/rede.c -o "${TMPDIR}/rede-595.o" \
  -Isrc -O1 -g "${plat[@]}" -Wno-deprecated-declarations
cc "${sources[@]}" tests/detail_assistido.c "${TMPDIR}/rede-595.o" -Isrc \
  -o "${TMPDIR}/nuvio-detail-assistido-tests" -O1 -g "${plat[@]}" "${libs[@]}" \
  -Wno-deprecated-declarations
"${TMPDIR}/nuvio-detail-assistido-tests"
