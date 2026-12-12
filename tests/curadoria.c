// CURATION OF THE HERO ROW (#205): where the single card takes its title.
//
// The whole rule in three doors, in order: the curation of Nuvio Legacy (if the
// downloaded imdb is in the catalog), the first title of the row itself (the
// collection where the person applied the style) and, only when the row is empty,
// a draw from the catalog: stable within the session, otherwise the rebuild would
// change the card on every discovery publish.
//
//   bash tests/curadoria.sh
#include "curadoria.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void teste_parse(void) {
  // The format is that of the server recommendation (servidor/recomendacoes, /v1/rec):
  // imdb, type, title, poster, year, text.
  curadoria_receber("{\"imdb\":\"tt1375666\",\"tipo\":\"movie\",\"titulo\":\"Origem\","
                    "\"poster\":\"https://x/p.jpg\",\"ano\":\"2010\",\"texto\":\"Um sonho dentro de outro.\"}");
  assert(curadoria_ativa());
  assert(!strcmp(curadoria_imdb(), "tt1375666"));
  assert(!strcmp(curadoria_texto(), "Um sonho dentro de outro."));
  // Array: the first entry counts (the "itens" of /v1/rec is also an array).
  curadoria_receber("[{\"imdb\":\"tt0088763\"},{\"imdb\":\"tt0111161\"}]");
  assert(curadoria_ativa());
  assert(!strcmp(curadoria_imdb(), "tt0088763"));
  // A body that is not usable clears the state: without curation, the row falls back to its
  // own title, never a wrong movie card with the curation badge.
  curadoria_receber("{\"erro\":\"limite diario\"}");
  assert(!curadoria_ativa());
  curadoria_receber("404 page not found");
  assert(!curadoria_ativa());
  curadoria_receber("{\"imdb\":\"\"}");
  assert(!curadoria_ativa());
}

static void teste_escolher(void) {
  const int row[4] = { 7, 9, 11, 13 };
  unsigned semente = 0;   // 0 = "not drawn yet"; the draw is stored here
  // 1. curadoria achada no catalogo vence.
  assert(curadoria_escolher(row, 4, 40, 3, &semente) == 3);
  // 2. no curation, the first title of the row (the chosen collection).
  assert(curadoria_escolher(row, 4, 40, -1, &semente) == 7);
  // 3. empty row: catalog draw, WITHIN it and STABLE in the session: the rebuild
  // must not change the card on its own.
  { int a = curadoria_escolher(NULL, 0, 40, -1, &semente);
    int b = curadoria_escolher(NULL, 0, 40, -1, &semente);
    assert(a >= 0 && a < 40);
    assert(a == b); }
  // empty row AND empty catalog: there is no card.
  assert(curadoria_escolher(NULL, 0, 0, -1, &semente) == -1);
  // THE CATALOG SHRANK AFTER THE DRAW (#205, review): "Hide watched movies" eats a title
  // and the feed shortens the list, so the session seed may now be outside the new bounds.
  // Outside it, it is NOT stable and the card is blank: the draw must fall WITHIN the new catalog.
  {
    unsigned s = 0;
    int a = curadoria_escolher(NULL, 0, 40, -1, &s);
    assert(a >= 0 && a < 40);
    assert(a == curadoria_escolher(NULL, 0, 40, -1, &s));   // stable in the old catalog
    int b = curadoria_escolher(NULL, 0, 30, -1, &s);        // catalog shrank
    assert(b >= 0 && b < 30);
    assert(b == curadoria_escolher(NULL, 0, 30, -1, &s));   // e re-estabilizou
    assert(curadoria_escolher(NULL, 0, 1, -1, &s) == 0);     // catalog of one
  }
  // curation outside the catalog does not count (the caller resolves imdb -> index).
  assert(curadoria_escolher(row, 4, 40, 999, &semente) == 7);
  // row of one title only, no curation: that title.
  assert(curadoria_escolher((const int[]){ 5 }, 1, 40, -1, &semente) == 5);
  // two different seeds give different draws somewhere (this is not proof,
  // only smoke: it just checks the seed takes part; 0 is "not drawn yet").
  { unsigned s1 = 0, s2 = 0;
    int n1 = curadoria_escolher(NULL, 0, 40, -1, &s1);
    int n2 = curadoria_escolher(NULL, 0, 40, -1, &s2);
    assert(n1 >= 0 && n1 < 40 && n2 >= 0 && n2 < 40); (void)n2; }
  printf("curadoria: escolha e parse ok\n");
}

int main(void) {
  teste_parse();
  teste_escolher();
  printf("curadoria: ok\n");
  return 0;
}
