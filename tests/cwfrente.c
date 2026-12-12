// cw_frente_compor (cwfrente.h): the title that left the player mid-way goes to the front of
// "Continuar assistindo" without a network, and a row that was already that is not
// republished (the home does not remount).
#include "cwfrente.h"
#include <assert.h>
#include <stdio.h>

static CatItem it(const char *imdb, int p) {
  CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", imdb);
  c.progresso = p;
  return c;
}

int main(void) {
  static CatItem atual[12], saida[12];
  CatItem novo;
  int n, mudou;

  // 1. Empty row: the title enters on its own.
  novo = it("tt1", 40);
  n = cw_frente_compor(atual, 0, &novo, saida, 12, &mudou);
  assert(n == 1 && mudou && !strcmp(saida[0].imdb, "tt1"));

  // 2. It was not there: enters at the front, the others move one place along.
  atual[0] = it("tt2", 10); atual[1] = it("tt3", 20);
  n = cw_frente_compor(atual, 2, &novo, saida, 12, &mudou);
  assert(n == 3 && mudou);
  assert(!strcmp(saida[0].imdb, "tt1") && !strcmp(saida[1].imdb, "tt2") &&
         !strcmp(saida[2].imdb, "tt3"));

  // 3. It was in the middle: goes to the front, without duplicating.
  atual[0] = it("tt2", 10); atual[1] = it("tt1", 30); atual[2] = it("tt3", 20);
  n = cw_frente_compor(atual, 3, &novo, saida, 12, &mudou);
  assert(n == 3 && mudou && !strcmp(saida[0].imdb, "tt1") && saida[0].progresso == 40 &&
         !strcmp(saida[1].imdb, "tt2") && !strcmp(saida[2].imdb, "tt3"));

  // 4. Already at the front with the same bar: nothing to publish.
  atual[0] = it("tt1", 40); atual[1] = it("tt2", 10);
  n = cw_frente_compor(atual, 2, &novo, saida, 12, &mudou);
  assert(n == 2 && !mudou);
  // ...with the new bar: publishes (the card shows the progress from now).
  atual[0].progresso = 35;
  cw_frente_compor(atual, 2, &novo, saida, 12, &mudou);
  assert(mudou);

  // 5. Series: the card of another episode of the same work leaves; "kitsu:41370" is a whole
  // id, not the prefix "kitsu".
  novo = it("tt9:1:4", 12);
  atual[0] = it("kitsu:41370", 50); atual[1] = it("tt9:1:3", 80); atual[2] = it("kitsu:41371", 5);
  n = cw_frente_compor(atual, 3, &novo, saida, 12, &mudou);
  assert(n == 3 && mudou && !strcmp(saida[0].imdb, "tt9:1:4") &&
         !strcmp(saida[1].imdb, "kitsu:41370") && !strcmp(saida[2].imdb, "kitsu:41371"));

  // 6. Full row: the oldest (the last) leaves, as in the cut of montarContinuar.
  { int i;
    for (i = 0; i < 12; i++) { char id[16]; snprintf(id, sizeof id, "tt%d", 100 + i); atual[i] = it(id, 10); }
    novo = it("tt1", 40);
    n = cw_frente_compor(atual, 12, &novo, saida, 12, &mudou);
    assert(n == 12 && mudou && !strcmp(saida[0].imdb, "tt1") && !strcmp(saida[11].imdb, "tt110")); }

  puts("PASS: Continuar assistindo otimista na saida do player");
  return 0;
}
