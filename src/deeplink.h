// External links (docs/deeplink.md): nuvio-legacy://, stremio:// and imdb.com turn
// into a request for the app to open a title, play or search. The parser is pure
// (tested in tests/deeplink.c); posting and collecting carry the request from the
// platform thread (Android Intent, webOS launch parameters) to the main loop.
#ifndef NV_DEEPLINK_H
#define NV_DEEPLINK_H

#define DL_URL_MAX 512

typedef enum { DL_NENHUM = 0, DL_TITULO, DL_TOCAR, DL_BUSCA } DlTipo;

typedef struct {
  DlTipo tipo;
  char imdb[24];        // "tt0111161"; empty if the link carried a TMDB id
  long tmdb;            // > 0 if the link carried a TMDB id
  int serie;            // 1 = series, 0 = movie
  int temporada, episodio;  // only in DL_TOCAR; 0 = not requested
  char consulta[96];    // only in DL_BUSCA (UTF-8, no control characters)
} DeepLink;

// 1 = valid URL and `out` filled; 0 = garbage (out zeroed). Never writes outside
// `out` and reads at most DL_URL_MAX bytes.
int  deeplink_parse(const char *url, DeepLink *out);

// Any thread: validates and keeps the last request (the newest wins).
void deeplink_postar(const char *url);
// Main loop: 1 delivers the pending request, once only.
int  deeplink_pegar(DeepLink *out);
#endif
