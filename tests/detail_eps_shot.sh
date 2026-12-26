#!/bin/bash
export TMPDIR="${TMPDIR:-/tmp}"
TMPDIR="${TMPDIR%/}"
# Capturas das fileiras de TEMPORADA e de EPISODIO da pagina de titulo, em PNG,
# sem rede e sem interacao. Nao entra na suite (testa-tudo.sh pula *_shot.sh):
# precisa de janela GL e de olho humano para julgar.
#
#   bash tests/detail_eps_shot.sh /tmp/nuvio-deteps
#
# Compila tudo MENOS src/main.c e src/detail.c, que a captura inclui — ela
# precisa do foco, do nivel e da rolagem, que sao estaticos de detail.c, e
# intercepta extras.h por #define para nao depender de rede nenhuma.
#
# NUVIO_DADOS APONTA PARA UMA PASTA TEMPORARIA: modulos da pagina gravam cache,
# e sem isso escreveriam no ~/.nuvio de quem executa.
set -eu
cd "$(dirname "$0")/.."

NUVIO_DADOS=$(mktemp -d ${TMPDIR:-/tmp}/nuvio-deteps-dados.XXXXXX)
export NUVIO_DADOS
trap 'rm -rf "$NUVIO_DADOS"' EXIT
echo "dados do teste em $NUVIO_DADOS"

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
  case "$source" in
    src/reacao.c|src/notasui.c)
      if [ -n "${NV_REACAO_BASELINE:-}" ]; then source="$NV_REACAO_BASELINE/${source#src/}"; fi;;
  esac
  sources+=("$source")
done

baseline_flags=()
if [ -n "${NV_REACAO_BASELINE:-}" ]; then
  baseline_flags+=("-DNV_REACAO_DETAIL_SOURCE=\"$NV_REACAO_BASELINE/detail.c\"")
fi
cc "${sources[@]}" tests/detail_eps_shot.c ${baseline_flags[@]+"${baseline_flags[@]}"} -Isrc -o ${TMPDIR:-/tmp}/nuvio-deteps-shot \
  -O1 -g "${plat[@]}" "${libs[@]}" \
  -Wall -Wextra -Wno-deprecated-declarations ${NV_CC_EXTRA:-}
${run[@]+"${run[@]}"} ${TMPDIR:-/tmp}/nuvio-deteps-shot "$@"
