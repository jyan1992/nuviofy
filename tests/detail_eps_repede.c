// The page of a series requests the episode list when its track is empty: at the opening,
// and after the track is erased without the revision moving.
//
// Owner's TCL, 2.0.3 (08/10): the Silo page opened from the island (the same title that was
// playing) was left without the episode cards, and the player said "[posplay] no episode list".
// Two holes:
//   1) whoever asked for the list at the opening was only app.c, and only when the source
//      target CHANGES: reopening the series that was playing has the same target;
//   2) the wrap-around of the shared episode vector (cat_definir_episodios with
//      nEps + qtd > CAT_EP_MAX) zeroes the tracks of all titles without raising
//      cat_revisao, and the page only re-requested when the revision moved. Since
//      1a5d1670 the catalog switch no longer zeroes nEps, so the wrap-around started
//      happening every 1200 episodes published in the session.
// Before the fix, the two checks below fail.
#include "catalogo.h"
#include "descoberta.h"
#include "detail.h"
#include "home.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static CatItem item(const char *imdb, const char *titulo, const char *tipo) {
  CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", imdb);
  snprintf(c.titulo, sizeof c.titulo, "%s", titulo);
  snprintf(c.tipo, sizeof c.tipo, "%s", tipo);
  return c;
}

static void quadros(int n) {
  int i;
  for (i = 0; i < n; i++) detail_atualizar(0.016f, SDL_GetTicks());
}

static void eps(CatEp *v, int n) {
  int i;
  memset(v, 0, sizeof *v * (size_t)n);
  for (i = 0; i < n; i++) { v[i].temporada = 1 + i / 100; v[i].episodio = 1 + i % 100; }
}

int main(void) {
  CatItem v[3];
  HomeItem hi;
  CatEp *lote = malloc(sizeof(CatEp) * 2400);
  int falhas = 0;
  assert(lote);
  // ids that no service knows: the request goes out, waits on the network and publishes
  // nothing while the test checks.
  v[0] = item("tt0000001", "Outro", "movie");
  v[1] = item("tt9999901:3:5", "Serie Aberta", "series");
  v[2] = item("tt9999902", "Outra Serie", "series");
  cat_definir_tudo(v, 3, NULL, 0);

  // 1) OPENING WITH THE EMPTY TRACK, without app.c in the loop (the "same target" case).
  memset(&hi, 0, sizeof hi);
  hi.indice = 1;
  detail_abrir(&hi);
  quadros(1);
  if (!desc_episodios_carregando(1)) {
    printf("FALHA 1: pagina de serie aberta sem episodios nao pediu a lista\n");
    falhas++;
  } else printf("ok 1: a pagina pediu a lista na abertura\n");
  // Waits for the request to finish (network with no answer for these ids).
  { int k; for (k = 0; k < 400 && desc_episodios_carregando(1); k++) SDL_Delay(25); }

  // 2) THE VECTOR'S WRAP-AROUND ERASES THE LIST WITHOUT RAISING THE REVISION.
  eps(lote, 3);
  cat_definir_episodios(1, lote, 3);
  quadros(3);
  assert(cat_n_episodios(1) == 3);
  { unsigned rev = cat_revisao();
    eps(lote, 2400);
    cat_definir_episodios(2, lote, 2400);   // Fill the current 2400-episode store to force eviction.
    assert(cat_revisao() == rev);            // a revisao nao andou...
    assert(cat_n_episodios(1) == 0); }       // ...e a lista da serie aberta sumiu
  quadros(1);
  if (!desc_episodios_carregando(1)) {
    printf("FALHA 2: lista apagada pela volta do vetor e a pagina nao repediu\n");
    falhas++;
  } else printf("ok 2: a pagina repediu depois da volta do vetor\n");
  free(lote);
  printf(falhas ? "FALHOU\n" : "FIM\n");
  fflush(stdout);
  _exit(falhas ? 1 : 0);
}
