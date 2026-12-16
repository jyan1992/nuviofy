// CUSTOM POSTERS: an external provider that returns the poster ALREADY MADE (artwork
// without text + logo + ratings + 4K/HDR/DV badges + Top 10 band) by URL.
//
// Three known providers and one free-form model:
//   SpatialPosters  <instance>/api/poster/{movie|series}/{tt...|tmdb}?fmt=jpeg
//                   [&config=<token>]   (AGPL-3.0: we only call its HTTP endpoints,
//                   we do not copy code. Public instance: https://spatial-posters.vercel.app)
//   RPDB            https://api.ratingposterdb.com/<key>/imdb/poster-default/
//                   <tt...>.jpg?fallback=true
//   Own model       any URL with {imdb} {tmdb} {type} {tipo_tmdb}
//
// PORTRAIT POSTER (2:3) ONLY, FOR CARDS: home, library, search, collections, "Mais
// como este". It does not go into the highlight nor into a landscape background: none
// of the three providers serves 16:9.
//
// FLOW. Whoever draws the card calls posterprov_card(): with the setting off (the
// default), or with no id the provider understands, it returns the `orig` without
// touching anything. On, it returns the provider's URL, and the rest (tex_cache, disk,
// decode) is the usual path. If tex_cache says that URL FAILED (HTTP, deadline,
// decode), the item uses the normal poster until the end of the session; without this
// the card would ask again on every frame. Too many consecutive failures open a 5 min
// CIRCUIT BREAKER: an instance that is down must not cost 8 s of deadline per card of
// a 200-card home.
//
// CREDENTIAL. The SpatialPosters token and the RPDB key live only in posteres.txt
// (data, per device) and in the requested URL. Never in the log: posterprov_redigir()
// is the only way to print a provider URL.
#ifndef NV_POSTERPROV_H
#define NV_POSTERPROV_H
#include <stddef.h>
#include "arteurl.h"

typedef enum {
  PP_DESLIGADO = 0,     // ordem = a de V_POSTER_PROV em ajustes.c e a gravada
  PP_SPATIAL,
  PP_RPDB,
  PP_MODELO
} PosterProv;

#define PP_URL_MAX      NV_ARTE_URL_MAX  // Same limit as catalog posters and texture URLs.
#define PP_INSTANCIA_MAX 128
#define PP_TOKEN_MAX    400    // The complete URL must fit PP_URL_MAX.
#define PP_EXTRA_MAX    120
#define PP_CHAVE_MAX     64
#define PP_MODELO_MAX   PP_URL_MAX  // Long provider settings must survive input and persistence.
#define PP_INSTANCIA_PADRAO "https://spatial-posters.vercel.app"

typedef struct {
  int  prov;                          // PosterProv
  char instancia[PP_INSTANCIA_MAX];   // SpatialPosters: https://host[:porta]
  char token[PP_TOKEN_MAX + 1];       // SpatialPosters: token de configuracao
  char extra[PP_EXTRA_MAX + 1];       // SpatialPosters: "bs=vetro&side=right"
  char lang[8];                       // SpatialPosters: "pt" (idioma da interface)
  char chave[PP_CHAVE_MAX];           // RPDB
  char modelo[PP_MODELO_MAX];         // Modelo proprio
} PosterProvCfg;

// ---------------------------------------------------------------- input
// "spatial.exemplo.com", "http://nas:3000/", "stremio://x/c/tok/manifest.json"
// -> "https://spatial.exemplo.com" (no trailing slash, no path). Without a scheme it
// becomes https://, except for local network hosts (IP/.local/localhost/port), which
// become http://. Empty is NOT valid. 1 if valid (in `out`).
int posterprov_normalizar_instancia(const char *entrada, char *out, size_t n);

// Configuration token from what the person pasted: the bare token, the manifest URL
// (.../c/<token>/manifest.json, or stremio://), the configure URL
// (.../c/<token>/configure) or a poster URL with ?config=<token>. If the input brought
// a host, `inst` (optional) receives the normalized instance; otherwise it stays empty.
// Token only with [A-Za-z0-9_.~=-] and up to PP_TOKEN_MAX. Empty -> 1 with `tok` empty
// (erase). 0 if it is not a valid token.
int posterprov_extrair_token(const char *entrada, char *tok, size_t n,
                             char *inst, size_t ni);

// Short SpatialPosters parameters, an alternative to the token field:
// "bs=vetro&side=right&lang=pt". Accepts ?/& in front, only [A-Za-z0-9_=&.,%-], and
// refuses fmt/format/config/c (the format is ours; the token has its own field).
// 1 if valid (normalized in `out`, empty = erase).
int posterprov_extra_normalizar(const char *entrada, char *out, size_t n);

// Modelo livre: http(s)://, marcadores {imdb} {tmdb} {type} {tipo_tmdb},
// aliases {imdb_id} {tmdb_id} e {id} (IMDb se houver, senao TMDB).
// {shape} = poster/landscape; its presence opts landscape cards into overrides.
// Nuvio alternatives {tmdb_id|imdb_id}: first non-empty value wins.
// {id_type} = imdb/tmdb; {typed_id} = tt... or movie-N/series-N.
// Percent-encoded braces/pipes are accepted; other URL escapes stay unchanged.
// {id} retains Legacy's IMDb-or-numeric-TMDB meaning for saved templates.
// Identity markers may end in ? to emit an empty value when unavailable.
// Pelo menos um deles. 1 se valido.
int posterprov_modelo_valido(const char *modelo);
// For what the person TYPES now: valid and, in the worst case of each marker, the
// assembled URL fits in PP_URL_MAX. Otherwise the model would be saved and never
// assemble (#390). It does not apply to what is already recorded in posteres.txt:
// there only posterprov_modelo_valido() applies, and the assembly refuses the real URL
// if it is too large.
int posterprov_modelo_cabe(const char *modelo);

// ---------------------------------------------------------------- assembly
// URL of the poster of ONE title. `imdb` is the item's id ("tt0111161", "tmdb:278",
// "tmdb:t1399" or another one: channel etc.), `tmdb` the numeric id when already known
// (0 = unknown), `tipo` that of the catalog ("movie"/"series"; "tv" too). 1 and `out`
// filled; 0 when the provider does not understand the item (channel id, type that is
// not film/series, provider without the data it requires, URL larger than PP_URL_MAX).
// Pure function: it does not read global state.
int posterprov_montar_url(const PosterProvCfg *c, const char *imdb, long tmdb,
                          const char *tipo, char *out, size_t n);

// No credential: "https://host/..." For every log and screen that cite the URL.
const char *posterprov_redigir(const char *url, char *out, size_t n);

// ---------------------------------------------------------------- estado
void posterprov_configurar(const PosterProvCfg *c);   // zera falhas e disjuntor
const PosterProvCfg *posterprov_cfg(void);
int  posterprov_ativo(void);                          // ligado E configurado

// State of a URL in tex_cache: -1 failed, 1 ready, 0 pending. Set by tex_iniciar; without
// it nothing is treated as failed.
void posterprov_hook_estado(int (*fn)(const char *url));
// Casa (2026-12-15): IMDb id for a TMDB-only item (issue #6): 1 known, -1 none, 0 pending. Set by app.c.
void posterprov_hook_imdb(int (*fn)(long tmdb, int serie, char *out, size_t n));
// Clock in seconds, only for the circuit breaker tests.
void posterprov_hook_relogio(long (*fn)(void));

// The URL to draw. NEVER returns NULL if `orig` is not NULL; the pointer holds as long
// as the same identity does not collide in the internal cache (256 slots), which is
// enough for "requesting the texture and the aspect in the same stretch".
const char *posterprov_card(const char *imdb, long tmdb, const char *tipo,
                            const char *orig);
// PRECEDENCE WITH THE ADD-ON'S ARTWORK (setting "Pôsteres do addon", off by default).
// On, the poster that the add-on itself sent wins over the provider: `origem` is the
// CatItem.origem (empty = did not come from an add-on catalog: Trakt, Saved, progress)
// and `orig` the item's poster. The generic Cinemeta poster (images.metahub.space, the
// same for every add-on that just passes IMDb through) does NOT count as the add-on's
// artwork: there the provider continues. In the other cases, or with the setting off,
// it is posterprov_card() with no change at all.
void posterprov_preferir_addon(int sim);
int  posterprov_addon_vence(const char *origem, const char *orig);
const char *posterprov_card_addon(const char *origem, const char *imdb, long tmdb,
                                  const char *tipo, const char *orig);

const char *posterprov_card_formato(const char *origem, const char *imdb, long tmdb,
                                    const char *tipo, const char *orig, int landscape);

// 1 when `url` is a URL assembled by the active provider (for the concurrency gate and
// for redacting the log).
int posterprov_e_provedor(const char *url);

// CONCURRENCY GATE. At most PP_SIMULT downloads from the provider at the same time, even
// with four network threads: a home with 200 cards must not open 200 renders on a free
// Vercel instance. Blocking; call in pairs.
#define PP_SIMULT 3
void posterprov_portao_entrar(void);
void posterprov_portao_sair(void);

// Estatisticas para o diagnostico e os testes.
typedef struct { int falhas, seguidas, disjuntor_aberto; } PosterProvStat;
void posterprov_stat(PosterProvStat *s);

#endif
