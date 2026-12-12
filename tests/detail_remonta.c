// The title page does not say "catalogue rebuilt" when nothing was rebuilt.
//
// In D1 (ids 15821..15897, Samsung .tpk; 15747, 1.6.5): "[detail] catalogo remontou:
// tt20285780 saiu de 0 para 0" roughly 3400 times every 5 min. The series card stores the
// episode in the id ("tt..:1:32") and the copy in the same position does not (or the
// other way round): the strcmp of revalidarIdx failed every frame, the search by title
// returned the index itself, and the line came out again. The 200 KB record was filled with
// just that.
#include "catalogo.h"
#include "detail.h"
#include "home.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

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

int main(void) {
  CatItem v[3];
  HomeItem hi;
  v[0] = item("tt0000001", "Outro", "movie");
  v[1] = item("tt0052520:1:32", "Twilight Zone", "series");
  v[2] = item("tt0000002", "Silo", "series");
  cat_definir_tudo(v, 3, NULL, 0);

  memset(&hi, 0, sizeof hi);
  hi.indice = 1;
  detail_abrir(&hi);
  quadros(5);
  assert(detail_indice() == 1);

  // 1) The SAME title in the same position, with the id without the episode.
  v[1] = item("tt0052520", "Twilight Zone", "series");
  cat_definir_tudo(v, 3, NULL, 0);
  printf("--- mesmo titulo, id sem episodio\n"); fflush(stdout);
  quadros(60);
  assert(detail_indice() == 1);

  // 2) Real rebuild: the title moves down one position. It follows the title and says so once.
  { CatItem w[4];
    w[0] = item("tt0000009", "Novo", "movie");
    w[1] = v[0]; w[2] = v[1]; w[3] = v[2];
    cat_definir_tudo(w, 4, NULL, 0); }
  printf("--- remontou de verdade\n"); fflush(stdout);
  quadros(60);
  assert(detail_indice() == 2);
  assert(!strcmp(cat_item(detail_indice())->titulo, "Twilight Zone"));

  // 3) Id longer than 23 characters (live TV channel "pp-live:..."). In D1 of 1.7.0 (tizen
  //    and tizen-tpk): "pp-live:binged~ev.p-pl- saiu de 740 para 741", "741 para 742"... one
  //    line and one cat_acrescentar PER FRAME. idxImdb[24] cut the id, the search did not find
  //    the title, and the opening's copy was reinserted again every frame.
  { CatItem w[2]; int n0;
    w[0] = item("tt0000001", "Outro", "movie");
    w[1] = item("pp-live:binged~ev.p-pl-canal-longo-123", "Canal", "tv");
    cat_definir_tudo(w, 2, NULL, 0);
    memset(&hi, 0, sizeof hi);
    hi.indice = 1;
    detail_abrir(&hi);
    n0 = cat_n();
    printf("--- id longo\n"); fflush(stdout);
    quadros(60);
    assert(cat_n() == n0);
    assert(detail_indice() == 1); }
  printf("FIM\n");
  return 0;
}
