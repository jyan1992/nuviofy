// STREMIO EXTRAS IN THE SUBTITLE SEARCH (#201, #269).
//
// The addon protocol sends, along with the subtitle request, what is known about the FILE being played:
// `filename`, `videoSize` and `videoHash` (the OpenSubtitles hash), as one more segment in the path:
//   <base>/subtitles/<tipo>/<id>/videoHash=..&videoSize=..&filename=...json
// https://github.com/Stremio/stremio-addon-sdk/blob/master/docs/api/requests/defineSubtitlesHandler.md
//
// The app asked only for `<base>/subtitles/<tipo>/<id>.json`. An addon that matches subtitles
// by file (Stremio Community Subtitles, the OpenSubtitles family) had no way to know WHICH release
// was playing: it answered empty or with a generic subtitle from another cut. The official Nuvio
// started sending all three in NuvioMedia/NuvioMobile#2102 (same order and same encoding as here).
//
// This module is only the rule, with no network and no state, for the Mac test.
#ifndef NV_LEGEXTRAS_H
#define NV_LEGEXTRAS_H

#include <stddef.h>
#include <stdint.h>

// "videoHash=..&videoSize=..&filename=..", each value in percent-encoding
// (only A-Z a-z 0-9 - . _ ~ stay as they are; a space becomes %20, UTF-8 becomes one %XX
// per byte). An empty/zero field is left out. Returns the size written, 0
// when there are no extras at all and -1 when it did not fit (dst becomes "").
int legextras_segmento(char *dst, size_t n, const char *arquivo,
                       uint64_t tamanho, const char *hash);

// The whole request. An empty or NULL `seg` = the old format, with no extras.
// Returns 1 when it fit, 0 when not (dst becomes "").
int legextras_url(char *dst, size_t n, const char *base, const char *tipo,
                  const char *id, const char *seg);

// OpenSubtitles hash: size + sum (modulo 2^64) of the 64-bit little-endian words of the first and the
// last 64 KiB. `out` receives 16 lowercase hexadecimal digits. Returns 0 when the pieces do not have 64 KiB each or
// the file is smaller than 128 KiB (the hash is not defined for it).
#define LEGEXTRAS_BLOCO 65536
int legextras_hash(const unsigned char *ini, size_t nIni,
                   const unsigned char *fim, size_t nFim,
                   uint64_t tamanho, char out[17]);

// File name from the LAST segment of the URL path, decoded, only when it looks like video
// (.mkv, .mp4...). It serves the source that does not send
// behaviorHints.filename but whose debrid link ends in the name. 0 = nothing.
int legextras_nome_da_url(const char *url, char *dst, size_t n);

// Is it worth measuring the hash by Range? Only http(s) that is not the device itself: the local P2P
// server and the downloaded file do not respond like the CDN, and reading
// 128 KiB of a torrent that does not yet have those pieces would make the engine fetch the end
// of the file too early.
int legextras_url_remota(const char *url);

#endif
