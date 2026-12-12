// OPTIMISTIC "CONTINUE WATCHING" ON PLAYER EXIT (owner's request, 03/10:
// "if the movie isn't in continue watching, it only enters after it leaves the
// island"). The title that has just left mid-way goes to the FRONT of the row already
// in the frame where the home reappears, under the flight to the island. It is the
// same position that montarContinuar gives it (the newest moment wins), so the
// rebuild that comes after (fecharSessao -> desc_refazer_continuar) republishes the
// same order and the home does not remount anything (hash by identity, home.c).
//
// Pure composition, no lock and no catalogue, for the regression (tests/cwfrente.c).
#ifndef NV_CWFRENTE_H
#define NV_CWFRENTE_H
#include "catalogo.h"
#include "idbase.h"
#include <string.h>

// `novo` at the front, the other works in the order they were in (the same work in
// another episode leaves: a series enters once), up to `max`. *mudou = 0 when the row
// was already that (same order and same bar at the front): nothing to publish.
static inline int cw_frente_compor(const CatItem *atual, int n, const CatItem *novo,
                                   CatItem *saida, int max, int *mudou) {
  size_t L = idbase_len(novo->imdb);
  int i, k = 0;
  *mudou = 0;
  if (max < 1 || !novo->imdb[0]) return 0;
  saida[k++] = *novo;
  for (i = 0; i < n && k < max; i++) {
    if (idbase_len(atual[i].imdb) == L && !strncmp(atual[i].imdb, novo->imdb, L)) continue;
    saida[k++] = atual[i];
  }
  if (k != n || atual[0].progresso != novo->progresso) *mudou = 1;
  for (i = 0; i < k && !*mudou; i++)
    if (strcmp(saida[i].imdb, atual[i].imdb)) *mudou = 1;
  return k;
}
#endif
