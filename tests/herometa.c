// THE META LINE OF THE HIGHLIGHT with the four settings of #205 (synopsis, ratings, year and
// runtime, each in its own place in Settings > Home screen > Style). hero_meta_linha joins
// what is left with the SAME separator, WITHOUT a gap, in any combination, and the catalogue
// sends "YEAR  ·  RUNTIME" in a single field (descoberta.c), so the year and the runtime have
// to split so that each obeys its own setting.
//
//   bash tests/herometa.sh
#include "../src/ajustes.c"
#include "../src/home.h"
#include <assert.h>
#include <string.h>

static char linha[288];

// g/a/d: 0 = Ligado (o padrao), 1 = Desligado (V_LIGA).
static void ajustes(int genero, int ano, int duracao) {
  valor[AJ_HERO_GENERO] = genero;
  valor[AJ_HERO_ANO] = ano;
  valor[AJ_HERO_DURACAO] = duracao;
}

int main(void) {
  CatItem ci;
  memset(&ci, 0, sizeof ci);
  strcpy(ci.tipo, "movie");
  strcpy(ci.genero, "Filme  \xc2\xb7  Terror");
  strcpy(ci.meta, "2022  \xc2\xb7  1 h 54 min");

  // Ligados de fabrica: o visual de sempre.
  ajustes(0, 0, 0); hero_meta_linha(&ci, linha, sizeof linha);
  assert(!strcmp(linha, "Filme" "  \xe2\x80\xa2  " "Terror" "  \xe2\x80\xa2  " "2022" "  \xe2\x80\xa2  " "1 h 54 min"));

  // Each setting hides only its own field; the separator does not stay behind.
  ajustes(0, 0, 1); hero_meta_linha(&ci, linha, sizeof linha);   // duracao off
  assert(!strcmp(linha, "Filme" "  \xe2\x80\xa2  " "Terror" "  \xe2\x80\xa2  " "2022"));
  ajustes(0, 1, 0); hero_meta_linha(&ci, linha, sizeof linha);   // ano off
  assert(!strcmp(linha, "Filme" "  \xe2\x80\xa2  " "Terror" "  \xe2\x80\xa2  " "1 h 54 min"));
  ajustes(0, 1, 1); hero_meta_linha(&ci, linha, sizeof linha);   // ano e duracao off
  assert(!strcmp(linha, "Filme" "  \xe2\x80\xa2  " "Terror"));
  ajustes(1, 0, 0); hero_meta_linha(&ci, linha, sizeof linha);   // genre off (the setting that already existed)
  assert(!strcmp(linha, "2022" "  \xe2\x80\xa2  " "1 h 54 min"));
  ajustes(1, 0, 1); hero_meta_linha(&ci, linha, sizeof linha);
  assert(!strcmp(linha, "2022"));
  ajustes(1, 1, 0); hero_meta_linha(&ci, linha, sizeof linha);
  assert(!strcmp(linha, "1 h 54 min"));
  ajustes(1, 1, 1); hero_meta_linha(&ci, linha, sizeof linha);   // tudo off
  assert(linha[0] == 0);

  // An episode in progress ("S1 E2 name") stays in front, with the same solid dot.
  strcpy(ci.nomeEpisodio, "O Rato");
  ci.temporada = 1; ci.episodio = 2;
  ci.progresso = 50; ci.restanteMin = 12;
  ajustes(0, 0, 0); hero_meta_linha(&ci, linha, sizeof linha);
  assert(!strcmp(linha, "S1 E2" "  \xe2\x80\xa2  " "O Rato" "  \xe2\x80\xa2  " "Filme" "  \xe2\x80\xa2  " "Terror" "  \xe2\x80\xa2  " "2022" "  \xe2\x80\xa2  " "1 h 54 min"));
  ajustes(1, 1, 1); hero_meta_linha(&ci, linha, sizeof linha);
  // The episode in progress has no setting: it stays, as always.
  assert(!strcmp(linha, "S1 E2" "  \xe2\x80\xa2  " "O Rato"));

  // Catalogue with no runtime ("2022") and no year (only "1 h 54 min"): the field that exists
  // obeys the right setting.
  strcpy(ci.nomeEpisodio, ""); ci.temporada = 0; ci.episodio = 0;
  ci.progresso = 0; ci.restanteMin = 0;
  strcpy(ci.meta, "2022");
  ajustes(0, 0, 0); hero_meta_linha(&ci, linha, sizeof linha);
  assert(!strcmp(linha, "Filme" "  \xe2\x80\xa2  " "Terror" "  \xe2\x80\xa2  " "2022"));
  ajustes(0, 1, 0); hero_meta_linha(&ci, linha, sizeof linha);
  assert(!strcmp(linha, "Filme" "  \xe2\x80\xa2  " "Terror"));
  strcpy(ci.meta, "1 h 54 min");
  ajustes(0, 0, 0); hero_meta_linha(&ci, linha, sizeof linha);
  assert(!strcmp(linha, "Filme" "  \xe2\x80\xa2  " "Terror" "  \xe2\x80\xa2  " "1 h 54 min"));
  ajustes(0, 1, 0); hero_meta_linha(&ci, linha, sizeof linha);   // year off: the runtime without the year obeys ITS setting
  assert(!strcmp(linha, "Filme" "  \xe2\x80\xa2  " "Terror" "  \xe2\x80\xa2  " "1 h 54 min"));
  ajustes(0, 0, 1); hero_meta_linha(&ci, linha, sizeof linha);   // duracao off: so o genero
  assert(!strcmp(linha, "Filme" "  \xe2\x80\xa2  " "Terror"));

  // Sem item: linha vazia.
  ajustes(0, 0, 0); hero_meta_linha(NULL, linha, sizeof linha);
  assert(linha[0] == 0);
  // The separator is the SAME solid dot as always: no new separator.
  strcpy(ci.meta, "2022  \xc2\xb7  1 h 54 min");
  ajustes(0, 0, 0); hero_meta_linha(&ci, linha, sizeof linha);
  assert(strstr(linha, "  \xe2\x80\xa2  ") && !strstr(linha, "\xc2\xb7"));
  puts("herometa: ok");
  return 0;
}
