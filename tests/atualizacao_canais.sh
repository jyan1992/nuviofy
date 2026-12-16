#!/bin/bash
# Casa (2026-12-14): version order with alpha/beta suffixes, and the choice of the release in the Alpha channel.
# The functions are static in atualizacao.c: this test cuts them out of the source, so it needs neither SDL nor the core.
#   docker run --rm --memory 512m -v "$PWD":/w -w /w legacy-shot:1 bash tests/atualizacao_canais.sh
set -eu
cd "$(dirname "$0")/.."
D="$(mktemp -d)"; trap 'rm -rf "$D"' EXIT
{
  printf '#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n'
  sed -n '/^static int cmpNum(/,/^\/\/ Copies the value of the JSON string/p' src/atualizacao.c
  cat <<'C'

static int falhas;
#define OK(c) do { if (!(c)) { falhas++; printf("FAIL: %s\n", #c); } } while (0)
int main(void) {
  const char *ord[] = { "2.1.4", "2.1.5-alpha.1", "2.1.5-alpha.2", "2.1.5-alpha.10", "2.1.5-beta.1", "2.1.5", "2.1.6-alpha.1", "2.2.0" };
  int n = sizeof ord / sizeof *ord;
  for (int i = 0; i < n; i++) for (int j = 0; j < n; j++)
    if (maisNova(ord[i], ord[j]) != (i > j)) { falhas++; printf("FAIL: %s > %s\n", ord[i], ord[j]); }
  OK(!maisNova("2.1.5", "2.1.5"));
  const char *lista = "[{\"tag_name\":\"v2.1.4\",\"draft\": false,\"body\":\"a } and \\\" here\"},{\"tag_name\":\"v2.1.5\",\"draft\":true}]";
  const char *i1, *f1, *i2, *f2, *x, *y;
  OK(proximoObjeto(lista, &i1, &f1));
  OK(proximoObjeto(f1, &i2, &f2));
  OK(!strncmp(i2, "{\"tag_name\":\"v2.1.5\"", 20));
  OK(jsonVerdadeiro(i2, "draft"));
  OK(!proximoObjeto(f2, &x, &y));
  puts(falhas ? "atualizacao_canais: FAILED" : "atualizacao_canais: ok");
  return falhas != 0;
}
C
} > "$D/t.c"
cc -O1 -g -fsanitize=address,undefined -o "$D/t" "$D/t.c" 2>"$D/err" || cc -O1 -o "$D/t" "$D/t.c"
"$D/t"
