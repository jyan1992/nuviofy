// Casa (2026-12-15): issue #6, IMDb id for items that only carry a TMDB id, so a custom poster
// template written with {imdb} also works inside collection folders. See ppimdb.c.
#ifndef NUVIO_PPIMDB_H
#define NUVIO_PPIMDB_H
#include <stddef.h>

// 1 = known, tt in out; -1 = known to have no IMDb id (or the lookup failed); 0 = asked, not back yet.
// Never blocks: the lookup runs on its own thread, at most one request at a time.
int ppimdb_obter(long tmdb, int serie, char *out, size_t n);

#endif
