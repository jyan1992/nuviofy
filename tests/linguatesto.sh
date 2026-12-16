#!/bin/bash
set -e
cd "$(dirname "$0")/.."
cc -std=gnu11 -Wall -Wextra -fsanitize=address,undefined -Isrc tests/linguatesto.c -o /tmp/linguatesto
/tmp/linguatesto
