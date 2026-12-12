#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
cc -std=gnu11 -Wall -Isrc tests/trailerbusca_spinoff.c src/js.c $(sdl2-config --cflags --libs) -lm -o "${TMPDIR:-/tmp}/tb-spinoff"
"${TMPDIR:-/tmp}/tb-spinoff"
