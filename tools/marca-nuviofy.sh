#!/bin/bash
# Casa: marca Nuviofy (abertura, Sobre e banner do launcher; simbolo e icone sao os originais do Nuvio)
# a partir de tools/marca-nuviofy/*.svg, com o librsvg da imagem legacy-shot:1.
set -e
cd "$(dirname "$0")/.."
T=/tmp/nuviofy-png; mkdir -p "$T"
docker run --rm --memory 512m -v "$PWD/tools/marca-nuviofy":/in:ro \
  -v "$PWD/deploy/app/fonts":/usr/share/fonts/truetype/app:ro -v "$T":/out \
  --user "$(id -u):$(id -g)" -e HOME=/tmp --entrypoint python3 legacy-shot:1 -I /in/rasteriza.py /in /out
cp "$T"/logo-novo-marca.png "$T"/logo-novo-horizontal.png deploy/app/art/marcas/

cp "$T"/banner.png android/app/src/main/res/drawable-nodpi/
