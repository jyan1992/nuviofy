#!/bin/bash
# Casa (06/12/2026): Floppy client (src/floppy.c) against a scripted fake
# server in tests/floppy.c. No SDL, no network.
set -eu
cd "$(dirname "$0")/.."
flags=()
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
tmp="$(mktemp -d "${TMPDIR:-/tmp}/nuvio-floppy-XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cc ${flags[@]+"${flags[@]}"} -O2 -g -Wall -Wextra -D_GNU_SOURCE -Isrc \
  src/floppy.c src/floppylido.c src/js.c src/jsw.c src/traktscrobble.c src/metaep.c tests/floppy.c \
  -o "$tmp/floppy" -lpthread -lm
"$tmp/floppy"
