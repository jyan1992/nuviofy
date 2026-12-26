#!/bin/bash
export TMPDIR="${TMPDIR:-/tmp}"
TMPDIR="${TMPDIR%/}"
# Capturas da tela "Trocar arte" (#142) sobre a pagina do titulo, em PNG, sem
# rede. Nao entra na suite (testa-tudo.sh pula *_shot.sh): precisa de janela
# GL e de olho humano — mas as asserts de fluxo (abrir pelo circular, previa,
# OK grava, Automatico apaga, Voltar nao grava) derrubam a captura se falharem.
#
#   bash tests/trocaarte_shot.sh /tmp/nuvio-trocaarte
#
# Compila tudo MENOS src/main.c e src/detail.c, que a captura inclui (precisa
# de nivel, botao e arteDe, que sao estaticos de detail.c).
#
# NUVIO_DADOS APONTA PARA UMA PASTA TEMPORARIA: a captura GRAVA a escolha, e
# o proprio programa se recusa a rodar se dados_dir() nao for ela.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d ${TMPDIR:-/tmp}/nuvio-trocaarte-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT

# Casa (2026-12-18): portable, Homebrew on macOS and pkg-config + GLES2 on Linux (as ajustes_failover.sh);
# without a display on Linux the capture runs under xvfb-run.
run=()
if [[ "$(uname -s)" == Darwin ]]; then
  plat=(-I/opt/homebrew/include -I/opt/homebrew/include/SDL2 -Wno-macro-redefined)   # clang-only flag, kept on macOS
  libs=(-L/opt/homebrew/lib -lSDL2 -lSDL2_image -lSDL2_ttf -lz -framework OpenGL)
else
  read -r -a sdk_flags <<< "$(pkg-config --cflags sdl2 SDL2_image SDL2_ttf)"
  read -r -a sdk_libs <<< "$(pkg-config --libs sdl2 SDL2_image SDL2_ttf)"
  plat=(-DNV_LINUX_DESKTOP "${sdk_flags[@]}")
  libs=("${sdk_libs[@]}" -lz -lGLESv2 -pthread -lm -ldl)
  if [ -z "${DISPLAY:-}" ]; then run=(xvfb-run -a -s "-screen 0 1920x1080x24"); fi
fi
sources=()
for source in src/*.c src/dts/*.c; do
  case "$source" in src/main.c|src/detail.c) continue;; esac
  sources+=("$source")
done

cc "${sources[@]}" tests/trocaarte_shot.c -Isrc -o ${TMPDIR:-/tmp}/nuvio-trocaarte-shot \
  -O1 -g "${plat[@]}" "${libs[@]}" \
  -Wall -Wextra -Wno-deprecated-declarations
${run[@]+"${run[@]}"} ${TMPDIR:-/tmp}/nuvio-trocaarte-shot "$@"
