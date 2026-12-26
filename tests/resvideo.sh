#!/bin/bash
# Casa (17/12/2026): video resolution class from the real frame size (src/resvideo.h).
set -eu
cd "$(dirname "$0")/.."
cc -std=c11 -Wall -Wextra -Werror -Isrc tests/resvideo.c -o "${TMPDIR:-/tmp}/nuvio-resvideo"
"${TMPDIR:-/tmp}/nuvio-resvideo"
