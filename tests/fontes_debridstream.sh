#!/bin/bash
# Casa (2026-12-18): rules taken from Debrid Stream for the source list. Linux flags
# (--gc-sections), so it runs in the legacy-shot:1 container:
#   docker run --rm --memory 512m -v "$PWD":/w -w /w legacy-shot:1 bash tests/fontes_debridstream.sh
set -eu
cd "$(dirname "$0")/.."
dir=$(mktemp -d "${TMPDIR:-/tmp}/nuvio-debridstream.XXXXXX")
trap 'rm -rf "$dir"' EXIT
flags=(-O1 -g -Isrc -Itests -pthread -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections)
cat > "$dir/stub.c" <<'STUB'
#include "addons.h"
int addons_parcial_abas(AddonAba *out, int max) { (void)out; (void)max; return 0; }
STUB
cc "${flags[@]}" tests/fontes_debridstream.c "$dir/stub.c" src/fontesmortas.c src/fontefalha.c \
  src/fontefiltro.c src/fontetitulo.c src/linguas.c -o "$dir/teste" 2>"$dir/cc.log" || { cat "$dir/cc.log"; exit 1; }
"$dir/teste"
