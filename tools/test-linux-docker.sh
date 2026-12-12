#!/bin/bash
# Usage on the server (Casa, 06/12/2026): docker run --rm --memory 3g --cpus 3 -v <repo>:/repo:ro -v <dir of this script>:/t:ro --tmpfs /work:exec,size=2g debian:bookworm-slim bash /t/test-linux-docker.sh fonte_qualidade fontepref ...
# Runs the source-choice tests on Linux: copies the repo, swaps macOS flags.
set -u
apt-get update -qq >/dev/null && apt-get install -y -qq --no-install-recommends gcc libc6-dev libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev zlib1g-dev libgl-dev >/dev/null 2>&1 || { echo "apt fallito"; exit 1; }
cp -r /repo/src /repo/tests /work/ && cd /work
for t in "$@"; do
  sed -i -e 's#-I/opt/homebrew/include/SDL2#-I/usr/include/SDL2#g' -e 's#-I/opt/homebrew/include##g' \
    -e 's#-L/opt/homebrew/lib##g' -e 's#-framework OpenGL#-lGL -lm -lpthread#g' \
    -e 's#-Wno-macro-redefined#-D_GNU_SOURCE -w#g' -e 's#-O1 #-O0 -D_GNU_SOURCE -w #g' tests/$t.sh
  if timeout 600 bash tests/$t.sh > /tmp/$t.out 2>&1; then echo "PASSOU $t"; else echo "FALHOU $t"; grep -E "error|Assertion|DBG|\[fonte\]" /tmp/$t.out | cut -c1-400 | head -30; tail -5 /tmp/$t.out; fi
done
