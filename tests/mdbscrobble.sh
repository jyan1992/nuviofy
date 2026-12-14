#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR:-/tmp}/nuvio-mdbscrobble.XXXXXX")
trap 'rm -rf "$work"' EXIT
cc -Wall -Wextra -DNV_MDBSCROBBLE_SO_CORPO src/mdbscrobble.c tests/mdbscrobble.c -o "$work/test"
"$work/test"
