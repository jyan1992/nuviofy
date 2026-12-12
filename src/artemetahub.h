// Deterministic artwork from the IMDb id, without querying Cinemeta.
//
// images.metahub.space serves poster/background/logo by `tt…`. The same rule already
// existed in trakt_lista / contalib / social; the Continue Watching decoration still
// went to Cinemeta just to find those URLs, and a failure there DELETED the item from
// the row. Filling here is the fast path; Cinemeta stays only for what only it has
// (episodes, synopsis, runtime).
#ifndef NV_ARTEMETAHUB_H
#define NV_ARTEMETAHUB_H
#include "catalogo.h"
#include <stdio.h>
#include <string.h>

// Fills EMPTY poster/backdrop/logo. Does not overwrite what already came from the catalogue,
// Trakt or an addon. Ids that do not start with "tt" stay untouched (kitsu/anime has no
// metahub). Returns 1 if there is a poster afterwards.
static inline int arte_metahub_preencher(CatItem *d) {
  char serie[24];
  const char *dp;
  if (!d || !d->imdb[0]) return 0;
  snprintf(serie, sizeof serie, "%s", d->imdb);
  dp = strchr(serie, ':');
  if (dp) *(char *)dp = 0;
  if (serie[0] != 't' || serie[1] != 't' || !serie[2])
    return d->poster[0] != 0;
  if (!d->poster[0])
    snprintf(d->poster, sizeof d->poster,
             // medium = JPEG on this TV; small = WEBP, which SDL2_image cannot open.
             "https://images.metahub.space/poster/medium/%s/img", serie);
  if (!d->backdrop[0])
    snprintf(d->backdrop, sizeof d->backdrop,
             "https://images.metahub.space/background/medium/%s/img", serie);
  if (!d->logo[0])
    snprintf(d->logo, sizeof d->logo,
             "https://images.metahub.space/logo/medium/%s/img", serie);
  return d->poster[0] != 0;
}

#endif
