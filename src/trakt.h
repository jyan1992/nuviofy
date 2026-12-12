// Continue Assistindo coming from Trakt.
//
// Before, the history was a snapshot exported from the web app (watchProgressItems of the
// localStorage) and froze at the moment of export. The owner already uses Trakt
// as the progress source (traktSettings.watchProgressSource = "trakt"), so asking it directly
// is what keeps the row alive, and what makes the native app agree with the web app without the two writing to each other.
//
// CREDENTIALS live in art/trakt.txt ("token<TAB>clientId"), the owner's file:
// treat it as a secret, do not version it. Without the file the module simply does
// nothing and the row falls back to what came in the package.
#include "vistoep.h"
#ifndef NV_TRAKT_H
#define NV_TRAKT_H
#include "catalogo.h"
#include "perfil.h"
#include "traktscrobble.h"
#include <stddef.h>
#include <stdint.h>

int  trakt_carregar(const char *dirArte);   // 1 quando ha credencial

// Builds the three headers that EVERY request to Trakt requires (token, api version
// and the app key) in `cab`, which must have 4 positions: the
// last one receives NULL. Returns 0 when no credential is loaded.
//
// It exists because this same block was copied into every function of trakt.c, and
// extras.c would be the fourth copy. The buffers `aut` and `chave` belong to the caller:
// the headers point to them and they must live until the end of the request.
int  trakt_cabecalhos(const char **cab, char *aut, size_t nAut,
                      char *chave, size_t nChave);
// HEADERS WITHOUT AN ACCOUNT, for the Trakt endpoints that answer only with the APP key.
// `cab` needs 3 positions (the last one receives NULL) and
// `chave` is the caller's buffer, as in trakt_cabecalhos.
//
// MEASURED on 16/09/2026 against the real api, with `trakt-api-version: 2` and
// `trakt-api-key` and NO Authorization:
//
//   /shows/tt0903747/stats                        -> 200
//   /shows/tt0903747/seasons/1/episodes/1/stats   -> 200
//   /shows/tt0903747/seasons?extended=episodes,full -> 200
//   without any key                               -> 403
//
// In other words: what separated the audience charts and the per-episode ratings from
// someone who NEVER linked Trakt was not the api, it was this module: the app key only went out through
// trakt_cabecalhos(), which requires a token. The key is nobody's secret: it comes compiled into the
// package (-DNV_TRAKT_CLIENT_ID) and it is the same for everyone who installs. Returns 0 when neither the link nor the
// package brings a key, and then the caller hides the section instead of trying.
int  trakt_cabecalhos_publicos(const char **cab, char *chave, size_t nChave);
int  trakt_ativo(void);
int  trakt_aguardando(void);
// Other workers (extras) capture both generations before the network. Switching
// Trakt on the same profile invalidates the response without clearing the account/local proofs.
unsigned long long trakt_credencial_geracao(void);
int trakt_historico_aplicar(const char *imdb, const char *tipo, int visto,
                            unsigned long long mapa, unsigned long long credencial);
// 1 when the last Trakt response was 401 for THIS token. traktauth
// watches this to trigger the renewal through the refresh token.
int  trakt_recusada(void);
// Sessao confirmada morta: para os pedidos autenticados ate trakt_definir/esquecer.
void trakt_sessao_morta(void);
int  trakt_sessao_e_morta(void);

// Credential coming from the ACCOUNT, in place of the file. The token comes out of
// sync_pull_provider_credentials (provider "trakt"); the clientId belongs to the
// APP, not to the person, and it is compiled in (-DNV_TRAKT_CLIENT_ID, generated from
// local.properties). Until this existed, the native app's Trakt link was the package owner's
// one, for everyone who installed it.
int  trakt_definir(const char *token, const char *clientId);
// 1 when Trakt is already connected with EXACTLY this token and this client id.
// Whoever receives the account credential on each sync cycle uses this so as not to rebuild
// the whole home for a credential that did not change.
int  trakt_credencial_igual(const char *token, const char *clientId);

// Forgets the credential. Called on SIGN OUT: a Trakt token that survives the logout keeps
// WRITING (trakt_marcar) to the account of whoever signed out, with what the
// next person watches.
void trakt_esquecer(void);
// Reset transient tracker state for every profile opening; saved auth stays.
void trakt_abrir_sessao(void);

// Completes items that already have imdb, type and progress with art (metahub, no
// network), synopsis/meta/rating (Cinemeta only if still missing) and remaining
// minutes, in parallel. Compacts whoever was left without a poster or an invalid "next up":
// a Cinemeta failure alone does NOT remove the item. It does not depend on a
// Trakt credential. BLOCKS: call it from the discovery thread.
int  trakt_enfeitar_lote(CatItem *saida, int n);
int trakt_enfeitar_lote_sessao(CatItem *saida, int n, uint64_t sessao);

// Fills up to `max` items of "continue watching", already with the art resolved.
// BLOCKS: call it from the discovery thread. Returns how many it filled.
// Removes an item from the Trakt resume bar (DELETE /sync/playback/<id>).
// `imdb` is the COMPOSITE key that trakt_continuar built. Returns 0 when there is no
// known id: the item came from the account's progress, not from Trakt.
typedef struct { uint64_t sessao; unsigned long long mapa, credencial; char aut[200], chave[140]; } TraktDestino;
int trakt_destino_capturar(TraktDestino *);
int trakt_titulo_marcar_destino(const TraktDestino *, const char *, const char *, int);
int trakt_episodios_marcar_destino(const TraktDestino *, const char *, const VistoPar *, int, int);
typedef struct { VistoPar par; int tvdbEp; } TraktEpisodioAlvo;
int trakt_episodios_marcar_alvos_destino(const TraktDestino *, const char *, const TraktEpisodioAlvo *, int, int);
#define TRAKT_REMOVER_MAX 64
typedef struct {
  TraktDestino destino;
  char imdb[64]; long long ids[TRAKT_REMOVER_MAX]; int n;
} TraktRemocao;
int trakt_remocao_capturar(TraktRemocao *, const char *imdb);
int trakt_remocao_executar(const TraktRemocao *);
int trakt_progresso_ocultar_destino(const TraktDestino *, const char *imdb, int ocultar);
int trakt_playback_remover(const char *imdb);
// Marks (visto=1) or unmarks (0) a batch of episodes, in a single request.
// SYNCHRONOUS: whoever calls it from the drawing thread must send it to its own thread.
int trakt_episodios_marcar(const char *imdb, const VistoPar *pares, int qtd,
                           int visto);
int  trakt_continuar(CatItem *saida, int max);
// 1 when the LAST trakt_continuar got no response (network, HTTP 5xx): the 0
// it returned means "don't know", not "nothing in progress" (#151).
int  trakt_continuar_falhou(void);
// The id ("tt:S:E") is a "next up" item from the last reading: the next episode of a
// series whose last watched one ended. It enters the row with progress 0.
int trakt_e_a_seguir(const char *id);
// The history read confirmed the same episode after the reported progress.
int trakt_cw_concluiu(const char *id, long long progressoMs);
int trakt_cw_concluiu_tvdb(const char *id, int tvdbEp, long long progressoMs);
// Hides/shows the series in the Trakt progress (POST /users/hidden/progress_watched).
// Synchronous, for a work thread. 0 without Trakt or without IMDb.
int trakt_progresso_ocultar(const char *imdb, int ocultar);

// Recent activity of the owner's FRIENDS. It uses the official Trakt social feed
// (/users/me/friends/activities), keeping the normal title/art in the CatItem and
// the social data in the presentation fields: `pais` = friend's name,
// `provNome` = action and `direcao` = episode context. BLOCKS.
int  trakt_social(CatItem *saida, int max);

// Monthly snapshot used by the Profile and Stats screen. It makes the calls on the
// app's work thread and must never run in the drawing loop.
int  trakt_perfil(PerfilDados *saida);

// Reports where the owner stopped. `imdb` may carry an episode ("tt123:4:9").
// Until now the app only READ Trakt; without this, watching here did not touch the
// "continue watching" of his other devices. It does not block: it goes out on a thread.
void trakt_marcar(const char *imdb, double posSeg, double durSeg, double assistidoSeg, int assistiu);
// Scrobble during playback (#179): /scrobble/start ("Now Watching") when
// playing, /scrobble/pause when pausing. `evento` is SCR_EV_* from traktscrobble.h.
// It does not block; repetitions (start already up, pause without start) are discarded.
// `assistidoSeg`: media actually played on this main source (seeking does
// not count); `assistiu`: the player's decision (player_regra_visto), without it no
// stop goes out. A refused exit also ends the start that is up.
int  trakt_scrobble(int evento, const char *imdb, double posSeg, double durSeg, double assistidoSeg,
                    int assistiu);
int  trakt_scrobble_alvo(int evento, const TraktScrobbleAlvo *alvo, double posSeg,
                         double durSeg, double assistidoSeg, int assistiu);

// Watchlist ("Minha Lista") and collection ("Comprados") of the owner. `qual` is
// "watchlist" or "collection". BLOCKS: call it from the discovery thread.
int  trakt_lista(const char *qual, CatItem *saida, int max);
// THE SAME READING, but the vector grows by realloc (returns it in *saida, free it
// with free). Avoids reserving TRAKT_LISTA_MAX * sizeof(CatItem) (16 KB each) in advance.
// Pages the watchlist; stops at the ceiling.
int  trakt_lista_cresc(const char *qual, CatItem **saida, int max);
// Teto de itens POR LISTA (watchlist, colecao), filmes + series.
#define TRAKT_LISTA_MAX 400

// Adds or removes the title from the owner's WATCHLIST. It does not block. The reading state already comes in CatItem.naLista, filled by trakt_lista during discovery:
// what was missing was writing back: the "+" button only changed a local vector and the
// list on the other devices never knew.
void trakt_watchlist(const char *imdb, int adicionar);

// Marks (or unmarks) the title as WATCHED in /sync/history.
//
// DO NOT confuse with trakt_marcar, which is /scrobble/pause ("stopped here") and serves
// the player. The eye button means "I have already seen this", and it used trakt_marcar with
// duration 1.0, a value that the very guard of that function rejects, so nothing
// reached Trakt.
void trakt_assistido(const char *imdb, int marcar);

// Reads the body of /sync/watched/movies and marks each film as watched in the
// catalog's history (cat_visto). Returns how many went in; -1 without a body,
// without a complete array or without memory, without partially publishing in those cases.
// The trakt_continuar cycle downloads ALL the pages before applying (#212).
int trakt_ler_filmes_vistos(const char *corpo);

// Rating from 1 to 10 in /sync/ratings (the credits reaction, reacao.c). It does not
// block; 0 when Trakt is off or the id is not IMDb.
int trakt_avaliar(const char *imdb, const char *tipo, int nota);
// Pure payload builder: title or series IMDb:season:episode; zero removes.
int trakt_nota_corpo(char *dst, size_t tam, const char *imdb, const char *tipo, int nota);
#endif
