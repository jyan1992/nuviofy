#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR:-/tmp}/nuvio-wetrakr.XXXXXX")
trap 'rm -rf "$work"' EXIT
cc -Wall -Wextra -DNV_WETRAKR_SO_PURO src/wetrakr.c src/admin.c tests/wetrakr.c -o "$work/test"
"$work/test"
