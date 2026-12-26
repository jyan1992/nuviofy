// Metadata provider: the Nuvio official catalogue first, Cinemeta only as a fallback.
//
// Cinemeta (v3-cinemeta.strem.io) is slow, times out, and only speaks English. The Nuvio
// catalogue (catalog.nuvio.tv, id com.nuvio.tmdb.catalogs) answers in the SAME Stremio format
// (/meta/<tipo>/<tt>.json, /catalog/.../search=<q>.json) and is localised by a path segment with
// the configuration in JSON:
//   https://catalog.nuvio.tv/%7B%22language%22%3A%22pt-BR%22%7D/meta/movie/tt....json
//
// This module only builds URLs and decides the fallback; whoever downloads is a callback
// (rede_baixar_st by default), so the test can swap the network for fake answers.
// No __thread, no GNU extensions: it compiles on Emscripten and on Tizen 4/5.
#ifndef METAPROV_H
#define METAPROV_H

#include <stddef.h>

enum { METAPROV_NUVIO = 0, METAPROV_CINEMETA = 1 };

#define METAPROV_NUVIO_HOST   "https://catalog.nuvio.tv"
#define METAPROV_CINEMETA_URL "https://v3-cinemeta.strem.io"
// Casa (2026-12-18): 3, not 5. catalog.nuvio.tv answered in 1.9 to 5+ s on the Mi Box (four tries, two timed out), and
// the season tabs wait for this answer before asking Cinemeta (~0.3 s): Report showed its seasons after 5.3 s. A
// timeout still pauses Nuvio for METAPROV_PAUSA_S, so the next titles go straight to Cinemeta.
#define METAPROV_NUVIO_S      3     // Nuvio catalogue deadline, in seconds
#define METAPROV_PAUSA_S      60    // apos falha de REDE, o Nuvio descansa

// Downloads `url` within `seg` seconds. Returns the body (malloc) ONLY for 2xx, otherwise NULL;
// *st receives the HTTP code (0 = no network / timeout).
typedef char *(*MetaprovGet)(const char *url, int seg, int *st, void *ctx);

// TMDB code of the metadata language ("pt-BR"...; "en-US" if empty or invalid).
const char *metaprov_idioma(void);

// "https://catalog.nuvio.tv/<JSON {"language":"<lang>"} escapado>".
void metaprov_base_nuvio(char *dst, size_t n, const char *lang);

// URL de /meta (prov NUVIO usa `lang`; CINEMETA ignora). tipo "movie"|"series".
void metaprov_url_meta(char *dst, size_t n, int prov, const char *tipo,
                       const char *id, const char *lang);
// Search URL. `termo` is escaped here (it never goes raw into the path).
void metaprov_url_busca(char *dst, size_t n, int prov, const char *tipo,
                        const char *termo, const char *lang);

// In-memory cache key: provider + language + type + id. Changing the language changes the key and
// redoes the request; the TYPE stays in the key (a film and a series with the same id are different
// titles).
void metaprov_chave(char *dst, size_t n, const char *tipo, const char *id);

// Is the body a usable /meta? ({"meta":{...not empty, with "name"...}}).
int metaprov_meta_valido(const char *corpo);
// Is the body a valid search? (it has the "metas" array; empty is valid).
int metaprov_busca_valida(const char *corpo);

// /meta with fallback. `seg_cine` = the Cinemeta deadline (the caller's usual one).
// *prov (optional) says who answered; NULL on body = nobody.
char *metaprov_meta_com(const char *tipo, const char *id, int seg_cine,
                        MetaprovGet get, void *ctx, int *prov);
char *metaprov_meta(const char *tipo, const char *id, int seg_cine, int *prov);
// Casa (2026-12-18): 1 when metaprov_meta would ask the Nuvio catalogue first for `id` (not paused). The season
// tabs then ask Cinemeta on their own first, so a slow Nuvio does not hold them back (descoberta.c).
int metaprov_nuvio_primeiro(const char *id);
// Cinemeta only (without going through the Nuvio catalogue); NULL if it fails or comes without a
// valid record. For whoever needs to check what Nuvio did not list.
typedef enum {
  METAPROV_CINE_RETRY,
  METAPROV_CINE_FOUND,
  METAPROV_CINE_ABSENT
} MetaprovCineResult;
// Empty meta objects confirm absence; missing/null meta or errors stay retryable.
// A found object still needs the caller's episode lookup.
char *metaprov_meta_cinemeta_com(const char *tipo, const char *id, int seg,
                                 MetaprovGet get, void *ctx, MetaprovCineResult *result);

// Search with fallback: Cinemeta only when the Nuvio one FAILS (network/HTTP/invalid JSON); a valid,
// empty answer does not fall back to Cinemeta.
char *metaprov_busca_com(const char *tipo, const char *termo, int seg_nuvio,
                         int seg_cine, MetaprovGet get, void *ctx, int *prov);

// Duration in the house format. The Nuvio catalogue sends "148m" (film) and "25min" (episode);
// Cinemeta, "148 min". A bare number followed by m/min, with or without a space, becomes "N min";
// anything else stays as it came.
void metaprov_duracao(char *s, size_t n);

// Default callback (rede_baixar_st without headers).
char *metaprov_get_rede(const char *url, int seg, int *st, void *ctx);

// Memory of "Nuvio out of service" (test only: resets the pause).
void metaprov_zerar_pausa(void);

#endif
