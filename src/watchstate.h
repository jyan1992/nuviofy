// watch_state v2 (AIOStreams): the player PUSHES playback events to the installed addons that declare the "watch_state"
// resource. This module is the contract, with no network or SDL: it reads the manifest, filters, and builds the body and
// the id. The persistent queue with retry and the push body are here too. Local spec:
// .mercado/aiostreams-watch-state.md, plan in docs/issues/PLANO-MERCADO.md (W1-W3).
#ifndef NV_WATCHSTATE_H
#define NV_WATCHSTATE_H

#include <stddef.h>

enum { WS_START = 1, WS_PAUSE = 2, WS_STOP = 4, WS_PLAYED = 8, WS_UNPLAYED = 16,
       WS_TODOS = 31 };

#define WS_PREF_MAX 12
#define WS_PREF_TAM 24

// What the manifest of ONE addon declares. Zeroed = does not take part.
typedef struct {
  int  push;                 // 1 = resource watch_state + watchState.version 2 + push{}
  int  eventos;              // WS_* mask that the addon wants (playback only)
  int  viewers;              // watchState.viewers (adiado: so 0 e empurrado, ver watchstate_aceita)
  char tipos[64];            // "|movie|series|" minusculo; vazio = qualquer tipo
  char pref[WS_PREF_MAX][WS_PREF_TAM]; int nPref;   // vazio = qualquer id
} WsDecl;

// Reads the manifest `corpo`. Always zeroes `d` first; without the watch_state resource, without watchState.push, or
// with a version other than 2, it leaves push = 0.
void ws_decl_ler(const char *corpo, WsDecl *d);

// Does the addon want the event `ev` (WS_*) for a video of type `tipo` ("movie" | "series"), of meta `metaId` and video
// `videoId`? The idPrefixes match ANY of the two ids (W9: IMDb meta with Kitsu videos).
int ws_decl_aceita(const WsDecl *d, int ev, const char *tipo,
                   const char *metaId, const char *videoId);

// ---- Evento, corpo, id, URL ------------------------------------------------

#define WS_ID_MAX 96

// A playback transition already resolved by the player. Without a clear identity (type, videoId, and season/episode in
// series) there is no event: ws_corpo returns 0.
typedef struct {
  int       ev;                       // WS_START | WS_PAUSE | WS_STOP | WS_PLAYED | WS_UNPLAYED
  char      tipo[12];                 // "movie" | "series"
  char      metaId[WS_ID_MAX], videoId[WS_ID_MAX];
  long long atMs;                     // quando aconteceu (ms Unix); "at" sai em segundos
  long long iniMs;                    // when playback started (ms); only start/pause/stop
  long long posMs;                    // posicao REAL; <0 = desconhecida (so played/unplayed)
  long long durMs;                    // <=0 = desconhecida: a chave nao sai
  int       played;
  int       season, episode;          // -1 = not applicable (film)
  char      imdb[16], tmdb[16];       // ids of the title; empty = does not go out
} WsEvento;

// Stable id between attempts: start/pause/stop end at the position and start of the playback, played/unplayed at the
// instant. 0 if the event is not valid.
int ws_id(const WsEvento *e, char *out, size_t n);
// JSON body of the push (fields in the spec's order). 0 if invalid or if it did not fit.
int ws_corpo(const WsEvento *e, char *out, size_t n);
// {base}/watch_state/push/{tipo}/{videoId}.json, id percent-encoded. base is the manifest without /manifest.json. 0 if
// base is not http(s) or if it did not fit.
int ws_url(const char *base, const WsEvento *e, char *out, size_t n);

// ---- Fila com retry --------------------------------------------------------

#define WS_FILA_MAX   64
#define WS_VIDA_S     86400      // an event older than that is discarded
#define WS_SEGURA_S   21600      // 401/403: o backlog do addon espera 6 h
#define WS_AUSENTE    (-1)       // destination outside the current list: held, not discarded
#define WS_AUSENTE_S  5          // ...e reconferencia a lista logo (a lista do pacote
                                // at start-up it is not the account's list, and it disappears when the account sync applies the real one)

typedef struct {
  char *addon, *caminho, *id, *corpo;
  long long criadoS, proxS;      // criacao e proxima tentativa (s Unix)
  int tentativas;                // falhas ate agora
} WsItem;
typedef struct { WsItem it[WS_FILA_MAX]; int n; } WsFila;

// Opaque identity of the configuration, linked to the account and profile. It does not store credentials; sending resolves
// this identity in the current addon list.
void ws_destino(const char *base, const char *usuario, int perfil, char out[20]);

// Segundos ate a tentativa seguinte depois de `falhas` falhas seguidas:
// 30 s, 2 min, 10 min, 1 h, 6 h (e 6 h dai em diante ate o item vencer).
long long ws_espera_s(int falhas);

// Enqueues for the identity `addon`. 1 = entered; 0 = duplicate or invalid. When full, the oldest leaves. It only stores the
// identity and the path, without the query.
int  ws_fila_empurrar(WsFila *f, const char *addon, const char *caminho, const char *id,
                      const char *corpo, long long agoraS);
void ws_fila_limpar(WsFila *f);

// One line per item, separated by TAB; no field carries a TAB or a line break. Returns malloc (free) or NULL. carregar
// accepts what serializar wrote and ignores a malformed line. Old journals without an account/profile link are discarded;
// the current version does not persist URLs or credentials.
char *ws_fila_serializar(const WsFila *f);
void  ws_fila_carregar(WsFila *f, const char *texto);

// Removes items whose destination is no longer authorised by the current list and context.
int  ws_fila_podar(WsFila *f, int (*ainda)(const char *addon, void *u), void *u);

// Transport: returns the HTTP status, 0 for a network failure or deadline, or WS_AUSENTE when the destination is not in the
// current list (the journal holds the item so as not to lose backlog against a list that is not the account's). Writes the
// Retry-After into *retryAfterS (0 if it did not come). Runs with what the caller holds; the real transport releases the
// lock during the request.
typedef int (*WsEnvio)(const char *addon, const char *caminho, const char *corpo,
                       int *retryAfterS, void *u);

// Discards the expired and tries everything that has expired now. Per addon the order is FIFO: while the item at the front
// waits, those behind it from the SAME addon wait. 200/204 delivers; 401/403 holds the addon for WS_SEGURA_S; 429, 5xx and
// network failure retry (waiting >= Retry-After); WS_AUSENTE holds without counting an attempt; any other status discards the
// item. Returns how many requests it made.
int  ws_fila_passo(WsFila *f, long long agoraS, WsEnvio envia, void *u);
// When the next addon head expires (Unix s); -1 if the queue is empty.
long long ws_fila_proxima(const WsFila *f);

#endif
