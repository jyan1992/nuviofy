#!/bin/bash
# Casa: icones do player no estilo Netflix (Material Icons, Apache 2.0) em
# deploy/app/art/icones/nf_<nome>.png, 128x128, branco com a forma no alfa.
# Rasteriza com o librsvg da imagem legacy-shot:1 (sem sips/magick no servidor).
set -e
cd "$(dirname "$0")/.."
T=/tmp/icones-netflix-svg
mkdir -p "$T"
for f in deploy/app/art/icones/netflix/*.svg; do
  sed 's/currentColor/#ffffff/' "$f" > "$T/$(basename "$f")"
done
docker run --rm --memory 512m -v "$T":/in:ro -v "$PWD/tools/icones-netflix":/s:ro \
  -v "$PWD/deploy/app/art/icones":/out --user "$(id -u):$(id -g)" \
  --entrypoint python3 legacy-shot:1 -I /s/rasteriza.py /in /out
