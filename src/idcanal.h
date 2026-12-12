#ifndef NUVIO_IDCANAL_H
#define NUVIO_IDCANAL_H
#include <stddef.h>

// CHANNEL ID TOO LONG FOR THE CatItem (CNCVerse Bridge, community 17/10).
//
// CNCVerse publishes the channel as "cnc:" + base64url("<plugin>::<dataUrl>"), always well
// above 80 bytes. The guide stored the id in 80 bytes and the CatItem (disk cache,
// favourites, player) in 64: the channel vanished from the tab or, with 64 to 79 bytes,
// the /stream/ went out with the id CUT and came back empty ("0 sources").
//
// The whole id stays here, in a session table, and the rest of the app carries a short and
// stable alias ("~c:" + 16 hex of FNV-1a), which fits any 64 byte buffer. Only whoever builds
// the /stream/ URL (addons.c) expands it back.
#define IDCANAL_CURTO_MAX 63    // cabe em CatItem.imdb[64]
#define IDCANAL_LONGO_MAX 1024  // an id longer than this the addon should not send

// An id that fits stays as it is. A long id is registered and `dst` receives the alias.
// 0 if the id is empty, exceeds IDCANAL_LONGO_MAX, `dst` cannot hold the alias or the
// table is full.
int idcanal_curto(const char *id, char *dst, size_t n);

// A registered alias becomes the whole id again; any other text comes back unchanged.
// Always writes to `dst` (NUL guaranteed) and returns `dst`.
const char *idcanal_longo(const char *id, char *dst, size_t n);

#endif
