// SEEKR (seekr.tv): the PURE part: reading the /sprites response, reading the WebVTT
// of the thumbnails and choosing the thumbnail for a position. No network, no SDL, no
// GL, so the test runs on its own (tests/seekr.sh). The rest lives in seekr.c.
//
// The format, checked against the official SDK (github.com/AKhalil609/seekr-android-sdk,
// seekr-core/.../internal/Vtt.kt and LookupModels.kt):
//
//   GET https://api.seekr.tv/sprites?duration_ms=..&imdb_id=tt..      (film)
//   GET https://api.seekr.tv/sprites?duration_ms=..&show_imdb_id=tt..&season=S&episode=E
//   header X-API-Key: <personal key>
//   200 {"vtt_url":"https://sprites.seekr.tv/...vtt?sig=..","scale":1.0,
//        "source_duration_ms":7200000, ...}
//   401 {"error":"invalid or missing API key"}               (measured 02/10/2026)
//
// The VTT (no key, signed) is a plain WEBVTT: a line "START --> END" and
// the next line with the URL of the thumbnail SHEET and the fragment
// "#xywh=x,y,w,h" of the 320x180 crop inside it.
#ifndef NV_SEEKRVTT_H
#define NV_SEEKRVTT_H
#include <stddef.h>

typedef struct {
  long ini, fim;          // ms
  int  folha;             // indice em SeekrVtt.folhas
  int  x, y, w, h;        // recorte dentro da folha, em pixels
} SeekrCue;

typedef struct {
  SeekrCue *cues; int nCues;
  char **folhas;  int nFolhas;   // URLs absolutas, sem o fragmento
} SeekrVtt;

// vtt_url from the /sprites response, already absolute (a relative one gets
// https://sprites.seekr.tv in front, as the service's page says). 1 if it read.
int  seekr_ler_lookup(const char *json, char *vtt, size_t tam);
// Builds the /sprites URL. `t`/`e` zero = film. 1 if it fitted.
int  seekr_url_lookup(char *dst, size_t tam, const char *imdb, int t, int e,
                      long durMs);
// Reads the whole VTT. Returns the number of cues (0 = nothing usable). The cues
// come out in start order. Free with seekr_vtt_liberar.
int  seekr_vtt_ler(const char *vtt, SeekrVtt *out);
void seekr_vtt_liberar(SeekrVtt *v);
// Index of the cue for `posMs`, or -1 without cues. The cue that CONTAINS the position is only
// the nearest one in its first half (the frame was taken at the START); past the
// half the next one applies: the "Preview accuracy" rule of the
// documentation. Before the first, the first; after the last, the last.
int  seekr_vtt_cue(const SeekrVtt *v, long posMs);
#endif
