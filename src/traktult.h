#ifndef NV_TRAKTULT_H
#define NV_TRAKTULT_H
// TRAKT'S "A SEGUIR" WITHOUT SUGGESTING WHAT WAS ALREADY WATCHED (issue #213).
//
// Report (LG G5, log 16676): Trakt source, 6 cards, 3 of series already watched that
// Trakt does not put in "continuar". Marking as watched in the app did not remove them. MEASURED
// in the log: six series with the SAME watched_at (1790885880000, marked all at once)
// gave "ultimo visto T2E1", "T1E1", "T1E2"; after marking the whole series in the app (POST /sync/history, HTTP 201;
// "50 episodios no mapa (50 vistos)") the history came back with the new instant and STILL
// "ultimo visto T2E1" and "T1E1". Whoever marks the whole series records all the episodes at the same
// instant, and among ties the history does not come in episode order: "the
// first occurrence is the last one" picked a middle episode.
//
// Two guards, here without network for the test (tests/traktult.c):
//  1. tk_ult_anotar: on an instant tie the LARGEST (season, episode) stays.
//  2. tk_prog_proximo: reads next_episode from /shows/<id>/progress/watched, which is
//     Trakt's own "a seguir". null = the series is over for Trakt and the card
//     does not come in; with an episode, that is the one that comes in.
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef struct { char imdb[24]; int temporada, episodio; long long quandoMs; int tvdbEp; } TkUltimo;

// One episode line of the history (which comes from newest to oldest).
// Returns 1 if it created or replaced the series entry.
static inline int tk_ult_anotar(TkUltimo *v, int *n, int max, const char *imdb,
                                int t, int e, long long ms) {
  int k;
  if (!imdb || !imdb[0]) return 0;
  for (k = 0; k < *n; k++) {
    if (strcmp(v[k].imdb, imdb)) continue;
    // Older than the one noted: it is passed over. Newer should not come after
    // (history order), but if it does, it wins. Tie: the larger episode.
    if (ms < v[k].quandoMs) return 0;
    if (ms == v[k].quandoMs &&
        (t < v[k].temporada || (t == v[k].temporada && e <= v[k].episodio))) return 0;
    v[k].temporada = t; v[k].episodio = e; v[k].quandoMs = ms; v[k].tvdbEp = 0;
    return 1;
  }
  if (*n >= max) return 0;
  snprintf(v[*n].imdb, sizeof v[*n].imdb, "%s", imdb);
  v[*n].temporada = t; v[*n].episodio = e; v[*n].quandoMs = ms; v[*n].tvdbEp = 0;
  (*n)++;
  return 1;
}

static inline int tk_ult_anotar_tvdb(TkUltimo *v, int *n, int max, const char *id,
                                    int t, int e, long long ms, int tvdbEp) {
  if (!tk_ult_anotar(v, n, max, id, t, e, ms)) return 0;
  for (int k = 0; k < *n; k++) if (!strcmp(v[k].imdb, id)) { v[k].tvdbEp = tvdbEp; break; }
  return 1;
}

// Body of /shows/<id>/progress/watched. 1 = next in *t/*e; 0 = next_episode
// null (nothing to follow for Trakt); -1 = could not read (the history's guess stays,
// as before).
static inline int tk_prog_proximo(const char *corpo, int *t, int *e) {
  const char *p, *s, *nn, *fim;
  int depth;
  if (!corpo) return -1;
  p = strstr(corpo, "\"next_episode\"");
  if (!p) return -1;
  p += 14;
  while (*p == ' ' || *p == ':' || *p == '\t' || *p == '\n' || *p == '\r') p++;
  if (!strncmp(p, "null", 4)) return 0;
  if (*p != '{') return -1;
  // Only the top level of the object: a nested "ids" has "tvdb"/"trakt", not
  // "season"/"number", but the limit stops it from reading the next object.
  for (fim = p, depth = 0; *fim; fim++) {
    if (*fim == '{') depth++;
    else if (*fim == '}' && --depth == 0) break;
  }
  s = strstr(p, "\"season\"");
  nn = strstr(p, "\"number\"");
  if (!s || !nn || s > fim || nn > fim) return -1;
  s += 8; nn += 8;
  while (*s == ' ' || *s == ':') s++;
  while (*nn == ' ' || *nn == ':') nn++;
  *t = atoi(s); *e = atoi(nn);
  return *e > 0 ? 1 : -1;
}

#endif
