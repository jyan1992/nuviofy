// TRAILER THROUGH THE APPLE TV API (UTS), as HLS.
//
// Owner's request (20/09/2026): "use the Apple TV API for the films and
// leave only YouTube as the fallback": and the source that his app for tvOS already
// uses (NuvioTVOS, AppleTrailerService.swift). tv.apple.com/api/uts/v3 is the backend of
// the Apple TV app itself, with no public documentation: search by
// title (pfm=appletv, otherwise only Apple originals show up), matches an EXACT normalised title and year +-1, and the
// film page carries data.content.backgroundVideo.assets.hlsUrl: a clean HLS master (video +
// audio, no key, no login) with HEVC up to 3840 wide, MATTED to the film's aspect
// (3836x1606, 1920x804): no burned-in letterbox, unlike the IMDb MP4. The `utsk` of the query is
// required but not validated today.
//
// A note the owner has already seen and accepted on tvOS: Apple's robots.txt does not
// allow it, and there is no content licence covering this promotional material. If this
// file is a problem, deleting it leaves the rest of the ladder (IMDb, YouTube) standing.
//
// Memory cache per IMDb and disk cache (dados_dir()/trailer/<imdb>-apple):
// a hit is valid for 1 h, a miss for 12 h ("this film has no trailer on Apple" is a property
// of the catalog, not a passing failure).
#ifndef NV_TRAILERAPPLE_H
#define NV_TRAILERAPPLE_H

// Requests on its own thread. `meta` is the "2022 · 3 temporadas" line of the catalog,
// from which the year comes; without a year there is no search (Apple has five "Weapons").
void        trailerapple_pedir(const char *imdb, const char *titulo, const char *meta, int serie);
const char *trailerapple_url(const char *imdb);
int         trailerapple_respondeu(const char *imdb);

// Apple TV KEY ART (the "Apple TV" source of the highlight): the mzstatic url template
// ("...{w}x{h}.{f}") of the item the search matched. It reuses the trailer search when it has
// already run; otherwise it does ONE search, SYNCHRONOUS: call it only from the network
// thread (arte_fonte_resolver). 1 found, 0 Apple does not have it, -1 no response.
#include <stddef.h>
int trailerapple_arte(const char *imdb, const char *titulo, int ano, int serie,
                      char *modelo, size_t n);

#endif
