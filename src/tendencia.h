// TENDENCIA: how much a title ROSE or FELL in a row since the last visit, so that the card opened on the home says "↑ 3" / "↓ 2" / "Novo".
//
// Owner's request (20/09/2026): "when opening the card, add more information, such as the rating, whether it dropped or fell in the trending: useful things for making a decision".
//
// No add-on sends the variation: Cinemeta and Trakt return TODAY's ORDER and nothing else. The variation comes from comparing today's order with that of an earlier visit, and this module is the one that stores the earlier one.
//
// TWO FILES per row (CatFileira key), in dados_dir()/tendencia/:
//   <hash>.hoje      "AAAA-MM-DD\n" + one imdb per line, the order of the day
//   <hash>.anterior  the same, from the last DIFFERENT day
// When a row is published on a new day, .hoje becomes .anterior and the new list becomes .hoje. The variations are always against .anterior: republishing the same row ten times on the same day zeroes nothing.
//
// The count is per day because that is what can be explained ("since yesterday" or "since the last time"); comparing with the previous publication 30 min ago would almost always say "same".
#ifndef NV_TENDENCIA_H
#define NV_TENDENCIA_H
#include "catalogo.h"

// Records the order of a published row. Called from catalogo.c at each cat_definir_tudo; reads/writes a file, never from the draw loop.
void tend_registrar(const CatFileira *f, const CatItem *itens);

// Variation of `imdb` in row `chave`: 1 when known, with *delta in positions (positive = rose) and *novo = 1 when the title was not in the previous list (delta stays 0). 0 = no history for this row.
int  tend_delta(const char *chave, const char *imdb, int *delta, int *novo);

// Date of the previous list ("AAAA-MM-DD") or "", so the card can say "since 19/09".
const char *tend_desde(const char *chave);

#endif
