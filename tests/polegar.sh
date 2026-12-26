#!/bin/bash
# Casa (2026-12-18): the green thumb's average and freeze (src/polegar.h).
set -e
cc -Isrc -o /tmp/polegar_teste tests/polegar.c src/polegar.c src/notasfontes.c -lm
/tmp/polegar_teste
