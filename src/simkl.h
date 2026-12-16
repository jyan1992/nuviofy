// SIMKL AS SOURCE OF "CONTINUE WATCHING" AND TARGET OF THE "+" (issue #110).
//
// The report: "I can link Simkl in Settings, but it is not used in
// Continue watching or in the watchlist, only Nuvio and Trakt show up". That was
// true: simklauth.c stored the token and the only consumer was the Lists tab
// of the Library. This module is the counterpart of trakt.c for the two things the
// report asks for, and only those.
//
// ROUTES, ALL CHECKED AGAINST THE OFFICIAL DOCUMENTATION on 22/09/2026
// (https://simkl.docs.apiary.io, frozen, and https://api.simkl.org, the new one):
//   GET  /sync/activities                 timestamps per list; "call first"
//   GET  /sync/playback                   paused (<80%) items of all types:
//                                         "Useful for Continue Watching rails"
//   DEL  /sync/playback/{id}              deletes a paused item by the record id
//   GET  /sync/all-items/shows/watching   series in "watching", with the field
//                                         next_to_watch ("S01E05")
//   GET  /sync/all-items/anime/<state>    anime is a THIRD type (root and internal
//                                         object "anime"): the same endpoints, the
//                                         same envelope
//   GET  /sync/all-items/{movies|shows}/plantowatch
//   POST /sync/add-to-list                {"movies":[{"to":"plantowatch",
//                                          "ids":{"imdb":".."}}]}
//   POST /sync/history                    mark as watched (checked on 22/09 at
//                                         api.simkl.org/api-reference/simkl/
//                                         add-to-history and guides/mark-as-
//                                         watched): shows[{ids,seasons[{number,
//                                         episodes[{number}]}]}]; film in
//                                         movies[{ids}]; a series with only ids marks
//                                         all the episodes
//   POST /sync/history/remove             unmark, SAME shape (remove-from-
//                                         history). Without seasons it removes the title
//                                         from the Simkl library;
//                                         the new doc says it is the canonical path for "Remove from list" (the
//                                         `to:"remove"` of add-to-list exists but is NOT documented, not used)
// Every call carries client_id, app-name and app-version IN THE QUERY (the new doc
// calls all three required) and Authorization: Bearer. The `simkl-api-key` in a header is a
// documented alternative to the client_id in the query; it is NOT sent
// because on the Samsung the request goes out through the browser fetch, and one more header is
// one more name the server's CORS has to accept. User-Agent comes from
// rede.c.
//
// Anime next_to_watch 12, "12" or "E12" uses absolute numbering. Cached provider videos
// map it to season/episode; missing mapping keeps a title-only CW entry.
// Paused anime uses tvdb_season/tvdb_number from /sync/playback.
// Scrobble (start/pause/stop) and history are declared below.
//
// THREAD MODEL: that of trakt.c. Reads BLOCK and are only called from the discovery thread
// (montarContinuar, montar); writes from the "+" and from "remove from resume" go out on their
// own thread and the drawing thread only reads a state.
#ifndef NV_SIMKL_H
#define NV_SIMKL_H
#include "catalogo.h"
#include "perfildados.h"
#include "vistoep.h"
#include <stddef.h>
#include <time.h>
#include <stdint.h>

// 1 when there is a Simkl token on this TV (linked in Settings).
int simkl_ativo(void);
int simkl_aguardando(void);

// Monthly snapshot of the Profile and Stats screen. The JSON reading is separate from the
// network so the tests cover the official shape of /users/settings and
// /sync/all-items. `agora` chooses the month shown.
int simkl_perfil_ler(const char *settings, const char *itens,
                     PerfilDados *saida, time_t agora);
int simkl_perfil(PerfilDados *saida);  // bloqueia; chamar de worker

// The honest phrase for when the chosen option is Simkl and there is no link.
// Key of idioma_tab.h; whoever draws it goes through i18n like any text.
#define SIMKL_VINCULE "Vincule o Simkl em Ajustes"
// SIMKL_VINCULE when the option asks for Simkl and there is no token; NULL when everything
// is fine (or when the option is not Simkl: `querSimkl` 0).
const char *simkl_aviso_sem_vinculo(int querSimkl);

// --- PURE readers (no network), public for the test -------------------------

// GET /sync/playback -> items of the row. `ids` receives the id of the playback RECORD (what the DELETE
// asks for), in the same position as the item; it may be NULL.
// An item without ids.imdb does not enter: without imdb there is no art, source or resume.
int simkl_ler_playback(const char *json, CatItem *dst, long long *ids, int max);

// GET /sync/all-items/<shows|anime>/watching -> the NEXT episode of each
// series or anime (next_to_watch "S02E05"), with progress 0 and last_watched_at
// as the instant. A series without next_to_watch (up to date with what aired) does not enter.
int simkl_ler_assistindo(const char *json, CatItem *dst, int max);

// GET /sync/all-items/<movies|shows|anime>/plantowatch -> itens com
// naLista = 1. `serie` = 0 le "movies"; 1 le "shows" e "anime".
int simkl_ler_plantowatch(const char *json, int serie, CatItem *dst, int max);

// Body and route of the "+" (add = 1) and of the "-" (0). 1 when it was built; 0 for an id that
// is not an IMDb tt (the body would go with garbage in it).
int simkl_corpo_lista(char *dst, size_t tam, const char *imdb,
                      const char *tipo, int adicionar);
const char *simkl_rota_lista(int adicionar);

// --- network reads: BLOCK, only from the discovery thread ---------------------

// Paused + "next up", most recent first, already with art. Returns 0 without a link.
// Skips the network when /sync/activities answers the same as last time (the doc says not to download
// all-items "on a timer").
int simkl_continuar(CatItem *saida, int max);
// Casa (2026-12-15): reads the Simkl watched history when /sync/activities changed, for rows that skip Simkl.
void simkl_vistos_sincronizar(void);
int simkl_continuar_falhou(void);   // Casa (2026-12-14): 1 = the last read got no complete answer
// The id ("tt:S:E") is a Simkl "next up" from the last reading (progress 0).
int simkl_e_a_seguir(const char *id);

// O Plan to Watch inteiro (filmes e series), com naLista = 1.
int simkl_plantowatch(CatItem *saida, int max);
// 1 when `imdb` was in Plan to Watch in the last reading (or was put there by
// this app after it). It is the GUARD of the "-": see simkl_lista_tipo.
int simkl_na_plantowatch(const char *imdb);

// --- escritas: NAO bloqueiam --------------------------------------------------

// States of a write, with the SAME numbers that ctxmenu.c uses for
// Trakt (CTX_PENDENTE = 1, CONFIRMADA = 2, FALHA = 3).
enum { SMK_OP_NENHUMA = 0, SMK_OP_PENDENTE, SMK_OP_CONFIRMADA, SMK_OP_FALHA };

// Puts (1) or removes (0) the title from Plan to Watch, on a thread. 1 when the write
// went out; 0 without a link, with another write in flight, or, on the "-", when the title
// is not in the known Plan to Watch. In that last case nothing is sent ON PURPOSE:
// /sync/history/remove without seasons deletes the WHOLE title from the Simkl library,
// watch history of its episodes included. A "-" on a title that is in Saved because of Trakt or the
// local list, and that on Simkl is in "completed", would delete what the person watched.
int simkl_lista_tipo(const char *imdb, const char *tipo, int adicionar);
int simkl_lista_estado(void);

// POST /sync/ratings (1 to 10), on a thread. 0 without a link or with an invalid imdb/rating.
int simkl_avaliar(const char *imdb, const char *tipo, int nota);

// DELETE /sync/playback/<id> of the row item, on a thread. `imdb` is the composite key
// of the row ("tt:S:E" or "tt"). 0 when there is no known id: the item did not
// come from Simkl.
int simkl_playback_remover(const char *imdb);

// --- historico ("marcar como assistido") --------------------------------------

// Batch ceiling per request. An anime season goes over 64; 256 covers
// any real season and still fits in a body of about 5 KB.
#define SMK_LOTE_MAX 256

// Body of /sync/history (and /remove, same shape) for a batch of episodes,
// grouped by season. 0 for an id that is not a tt, empty batch or short buffer.
int simkl_corpo_historico_eps(char *dst, size_t tam, const char *imdb,
                              const VistoPar *pares, int qtd);
// Body for the whole title. Film: movies[{ids}]. Series marked: shows[{ids}].
// An UNMARKED series needs `temporadas` (numbers), otherwise 0: see simkl.c.
int simkl_corpo_historico_titulo(char *dst, size_t tam, const char *imdb,
                                 const char *tipo, const int *temporadas,
                                 int nt, int visto);
const char *simkl_rota_historico(int visto);

// SYNCHRONOUS, block up to 20 s: only from a thread (visto.c). 1 = 2xx without
// not_found; 0 without a link, without body or refused.
typedef struct {
  uint64_t sessao, geracao; char aut[1100], cid[200], nome[120];
} SimklDestino;
int simkl_destino_capturar(SimklDestino *);
int simkl_episodios_marcar_destino(const SimklDestino *, const char *, const VistoPar *, int, int);
int simkl_titulo_marcar_destino(const SimklDestino *, const char *, const char *, const int *, int, int);
int simkl_episodios_marcar(const char *imdb, const VistoPar *pares, int qtd, int visto);
int simkl_titulo_marcar(const char *imdb, const char *tipo, const int *temporadas,
                        int nt, int visto);

// --- scrobble do player (#459) ------------------------------------------------

// Same interface as trakt_scrobble (traktscrobble.h), Simkl decision: `evento`
// is SCR_EV_*, `id` is "tt123" (film) or "tt123:T:E" (episode), and the position,
// the duration and the watched time are in seconds. It sends /scrobble/start|pause|stop with
// the percentage, on a thread (it never blocks drawing). Returns the decided action
// (SCR_*); SCR_NADA without a link, with an id that is not IMDb or without proof of playback. Pause accepts 80-90% without watched. 401 undoes the link of the profile;
// 429/5xx/400 RATE_LIMIT open a wait (30 s, doubling up to 5 min). A STOP that
// does not arrive falls into simkl_*_marcar; it stays on disk until confirmed for retry.
int simkl_scrobble(int evento, const char *id, double posSeg, double durSeg,
                   double assistidoSeg, int assistiu);
// 1 when the send thread has nothing pending or in flight (for the test).
int simkl_scrobble_ocioso(void);
// Resumes the stops persisted for the current link, at most one attempt every
// 30 s. Call it from the main loop with no player open; the network stays on the thread.
void simkl_scrobble_retentar(void);
// Espera ate `ms` o fio esvaziar. Stops sem resposta sobrevivem em disco.
void simkl_scrobble_drenar(unsigned ms);

// --- ratings coming IN (Casa 2026-12-14) ------------------------------------------
// GET /sync/ratings/{movies|shows|anime}/1,2,...,10 (api.simkl.org, get-user-ratings): `user_rating` 1-10 (null =
// removed) and `user_rated_at` (ISO) per entry, with the work under "movie"/"show"/"anime" and ids.imdb. The scale is
// the app's own (half stars 1-10), so nothing is converted. Entries without a tt id are skipped.
typedef struct { char imdb[24]; int nota; long long quandoS; } SimklNota;   // quandoS: epoch seconds, 0 = unknown
#define SIMKL_NOTAS_MAX 1200
// PURE: reads one answer of the route above. Returns how many entries were stored (<= max).
int simkl_ler_notas(const char *json, SimklNota *dst, int max);
// Starts the three reads on a background thread (never blocks). 0 = nothing started (no link, a read already running).
int simkl_notas_pedir(void);
// Main thread: takes the finished batch (newest first). Returns the count (0 = the account has no ratings) or -1 when
// nothing is ready (still reading, failed, or dropped by a profile change).
int simkl_notas_pegar(SimklNota *dst, int max);

// --- watched history coming IN (Casa 2026-12-15, issue #8) -----------------------------------------------------
// PURE: walks one /sync/all-items answer. filmes=1: the "movies" list (status completed), fn(imdb, 0, 0, ms) per film;
// filmes=0: the "shows" list with extended=full, fn(imdb, season, episode, ms) per watched episode. ms = watched_at or
// last_watched_at in epoch ms (0 = unknown). Entries without a tt id are skipped. Returns how many works the list had,
// 0 for an empty library ({} / [] / null), -1 for a body that is not a Simkl answer (HTML, error, cut).
typedef void (*SimklVistoFn)(void *u, const char *imdb, int temporada, int episodio, long long ms);
int simkl_ler_vistos(const char *json, int filmes, SimklVistoFn fn, void *u);

// Esquece caches, tabelas e o estado do scrobble (logout, troca de perfil,
// desvincular). O token e de simklauth.c.
void simkl_esquecer(void);
void simkl_abrir_sessao(void);

#endif
