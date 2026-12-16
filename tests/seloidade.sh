#!/bin/bash
export TMPDIR="${TMPDIR:-/tmp}"
TMPDIR="${TMPDIR%/}"
# Casa (2026-12-15): item 52, age badge levels, official Italian conversion, descriptor categories. See tests/seloidade.c.
set -eu
cd "$(dirname "$0")/.."
cc -Wall -Wextra -Werror -O2 tests/seloidade.c src/seloidade.c -Isrc -o ${TMPDIR:-/tmp}/nuvio-seloidade-test
${TMPDIR:-/tmp}/nuvio-seloidade-test
rm -f ${TMPDIR:-/tmp}/nuvio-seloidade-test
