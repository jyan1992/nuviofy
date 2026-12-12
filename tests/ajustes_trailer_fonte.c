// #204: "Trailer source" = YouTube on the LG left the TV with no trailer at all.
//
// The 1.6.5 log from the report: "[trailer] detalhe: sem trailer (ajuste 3, apple
// tem, imdb tem, youtube n/a)" and "[trailer] hero: sem fonte ... (ajuste 3)".
// YouTube only plays in the Samsung .wgt (trailerfonte.c, exists); outside it the
// value 3 was selectable and zeroed the source list: no trailer on the highlight and
// no Trailer button on the title page.
//
// Outside the .wgt the row has 3 values: the 3 stored by an earlier version reads as
// out of range and becomes Automatic; the arrow never reaches it.
#include "../src/ajustes.c"
#include "nvtmp.h"
#include <assert.h>
#include <unistd.h>

static void escrever(const char *caminho, const char *texto) {
  FILE *f = fopen(caminho, "w");
  assert(f);
  fputs(texto, f);
  fclose(f);
}

int main(void) {
  char dir[NVT_MAX]; nvt_set(dir, sizeof dir, "/nuvio-aj-trailerfonte-XXXXXX");
  char caminho[700];
  assert(mkdtemp(dir));
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);

  assert(nValores(AJ_TRAILER_FONTE) == 3);

  // The report's file: YouTube stored in 1.6.3.
  escrever(caminho, "trailerFonteLocal 3\n");
  valor[AJ_TRAILER_FONTE] = 0;
  ajustes_dir(dir);
  assert(valor[AJ_TRAILER_FONTE] == 0);
  assert(ajustes_trailer_fonte() == 0);

  // The sources that exist here still apply.
  escrever(caminho, "trailerFonteLocal 2\n");
  ajustes_dir(dir);
  assert(valor[AJ_TRAILER_FONTE] == 2 && ajustes_trailer_fonte() == 2);
  escrever(caminho, "trailerFonteLocal 1\n");
  ajustes_dir(dir);
  assert(valor[AJ_TRAILER_FONTE] == 1 && ajustes_trailer_fonte() == 1);

  // Opening the Settings screen does not reset a valid choice.
  ajustes_iniciar();
  assert(valor[AJ_TRAILER_FONTE] == 1);

  // The arrow goes from IMDb to Automatic, without stopping at YouTube.
  valor[AJ_TRAILER_FONTE] = 2;
  assert(passoAdiante(AJ_TRAILER_FONTE, 1) == 0);
  valor[AJ_TRAILER_FONTE] = 0;
  assert(passoAdiante(AJ_TRAILER_FONTE, -1) == 2);

  // Even if valor[] receives 3 from outside, the source read is Automatic.
  valor[AJ_TRAILER_FONTE] = 3;
  assert(ajustes_trailer_fonte() == 0);

  // INVISIBLE VETO (herotrailer, 2.0.5): the "Trailer on the highlight" row stays On
  // and the home plays nothing. SAFE or the vetoed GPU remove the effective value without
  // touching the stored one. ajustes_trailer_hero_vetado() says what the veto is, for the
  // row's help and for the gate log.
  valor[AJ_HERO_TRAILER] = 0;              // Ligado (V_LIGA: 0 = ligado)
  valor[AJ_FOCO_TRAILER] = AJ_TRAILER_CARTAZ_DESLIGADO;
  assert(ajustes_trailer_hero() == 1);
  assert(ajustes_trailer_hero_vetado() == 0);
  ajustes_trailer_hero_vetar("Mali-450");
  assert(ajustes_trailer_hero() == 0);
  assert(ajustes_trailer_hero_vetado() == 2);
  // Desligado de verdade: o veto nao conta (a linha diz Desligado, pronto).
  valor[AJ_HERO_TRAILER] = 1;
  assert(ajustes_trailer_hero_vetado() == 0);
  // O cartaz em foco ligado sozinho tambem acusa o veto.
  valor[AJ_FOCO_TRAILER] = AJ_TRAILER_CARTAZ_CHEIA;
  assert(ajustes_trailer_hero_vetado() == 2);
  valor[AJ_FOCO_TRAILER] = AJ_TRAILER_CARTAZ_DESLIGADO;

  unlink(caminho);
  rmdir(dir);
  printf("ajustes_trailer_fonte: ok\n");
  return 0;
}
