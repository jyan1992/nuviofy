// Source cache per channel and of recent movie/episode responses.
//
// WHAT IT SHORTENS, and what it does not fix. Opening a channel asks the sources of
// all the addons and only then plays; zapping repeats that wait on every channel.
// With the channel above and below already asked while the person is still reading
// the guide, the zap to them does not wait for the network. This does NOT change the
// time an addon takes to answer: the report of "source takes minutes" still applies
// to the first channel, to whoever skips three at once, and to every channel whose
// list is not here. The cache takes the wait out of the common case; the slowness
// itself lives in the addons and in addons.c.
//
// WHY IT IS A SEPARATE MODULE. addons.c keeps ONE target at a time (alvoId,
// resultado, estado, pendId): searching the neighbour along that path would run over
// the search for the channel the person has just asked for. So the neighbour search
// runs through addons_consultar, the same query but reentrant, touching none of
// that, and the result stays here, keyed by id, until someone asks.
//
// RULES, all visible from here:
//   - The guide anticipates channels; posplay anticipates the next episode's list.
//     Both only query metadata: they do not pre-open video or resolve debrid.
//   - SHORT validity (FONTECACHE_VALIDADE_MS): the channel link is signed and
//     expires; see stream_idade_ms in streams.h.
//   - A HIT CONSUMES the entry. The stored list is a "next step ready", never a
//     source to retry: whoever reopens a channel that has just failed goes to the
//     network, as before.
//   - An EMPTY list is not stored. Zero sources is indistinguishable from the network
//     being down, and the real request has to go and check for itself.
//   - The prefetch only STARTS while the main search is idle; the guide avoids the
//     player loading, posplay anticipates while playing. Both YIELD (fontecache_ceder)
//     as soon as a real request goes to the network.
#ifndef NV_FONTECACHE_H
#define NV_FONTECACHE_H
#include "streams.h"
#include <stdint.h>

// --- the guide's call --------------------------------------------------------
//
// The guide's focus has changed: `idAntes` and `idDepois` are the ids of the
// neighbouring channels (the one above and the one below in the published list, the
// same ones CH-/CH+ would give). Either can be NULL or "" (end of the list). It
// returns at once; nothing blocks. Calling on every movement is cheap and expected:
// the start only happens when the focus RESTS (FONTECACHE_ESPERA_MS), so holding the
// arrow triggers nothing along the way.
//
// REACH: one neighbour on each side, and only that. Each prefetch is a request to
// EACH source addon for a channel the person may never open; two per focus stop is
// what covers CH+ and CH- without turning the guide's reading into a network tracker.
// The whole row would cost N times that per stop.
// `base*` is the addon that published each channel (GCanal.base in the guide): the
// prefetch asks only that one. NULL/empty = ask all.
void fontecache_engatilhar(const char *idAntes, const char *baseAntes,
                           const char *idDepois, const char *baseDepois);

// --- o lado de addons.c ---------------------------------------------------------

// THE ADDON QUERY, SYNCHRONOUS AND REENTRANT, defined in addons.c and declared here
// because addons.h cannot depend on streams.h (see there). It asks every source addon
// for `id`/`tipo` with up to `fios` threads in parallel and returns the list in
// *saida (the caller frees it). It does not touch the target, the state or the result
// of addons_buscar: that is what lets the prefetch run alongside a real search without
// running over it. BLOCKS: call from its own thread.
//
// `cancelado(ctx)`, when given, is checked between one addon and the next; if it
// returns 1, the addons still missing are not asked, what has arrived is discarded,
// and the function returns -1 with *saida NULL. In the other cases it returns the
// number of sources (0 = no addon answered with a source).
int  addons_consultar(const char *id, const char *tipo, const char *base, int fios,
                      int (*cancelado)(void *), void *ctx, Stream **saida);
int addons_consultar_sessao(const char *id, const char *tipo, const char *base, int fios,
                      int (*cancelado)(void *), void *ctx, Stream **saida, uint64_t sessao);

enum { FC_NADA = 0, FC_ACERTO, FC_EM_CURSO };

// One call, under a single lock, so that "just arrived" and "still downloading" do
// not get lost between two questions:
//   FC_ACERTO    *lista/*n receive a copy (the caller frees it) and the entry is
//                CONSUMED.
//   FC_EM_CURSO  the prefetch for this id is on the network now and was NOT
//                cancelled: it is worth waiting for it instead of repeating the
//                same requests.
//   FC_NADA      there is nothing: go to the network.
int  fontecache_pegar(const char *id, const char *tipo, Stream **lista, int *n);

// Stores a list that the main search has just received (the channel on air), for the
// zap back. It copies; the caller keeps ownership of `lista`. An empty list, a type
// that is not a channel, or a list bigger than the per-entry cap do not get in, and
// that is said in the log.
void fontecache_guardar(const char *id, const char *tipo, const Stream *lista, int n);

// A REAL REQUEST GOES TO THE NETWORK NOW. The prefetch in progress, if any, stops
// asking the missing addons and discards what it has gathered: a half list must not
// be stored as if it were whole. The download already in the air finishes on its own
// (libcurl does not interrupt), so the cost of the cancel is at most
// FONTECACHE_FIOS more addon responses still arriving.
void fontecache_ceder(void);

// The main search is IDLE in this frame: if a prefetch is pending and the conditions
// allow, it starts. addons_estado calls this every frame; it is what makes the second
// neighbour get fetched after the first, and what makes a request queued during a real
// search happen when that search ends.
// The CALLER guarantees the main search is idle: this function does not check, because
// it is called from inside addons_estado.
void fontecache_avancar(void);

// Cancela e espera o fio de prefetch, e esvazia o cache. addons_encerrar chama.
void fontecache_encerrar(void);
// Invalida listas e pedidos antigos sem esperar a rede em curso.
void fontecache_abrir_sessao(void);
void fontecache_guardar_sessao(const char *id, const char *tipo, const Stream *lista, int n, uint64_t sessao);

// Quantas entradas VALIDAS ha agora. Diagnostico e teste.
int  fontecache_n(void);

// VOD responses, kept apart from the channel prefetch. The key includes account/profile,
// addon version and origin, plus id/tipo (the id includes T/E for series). `geracao`
// is captured before the network; clearing also invalidates late responses.
typedef struct {
  char conta[80];
  int perfil;
  unsigned addons, geracao;
  uint64_t sessao;
} FontecacheEscopo;
// UI: same scope as addons_buscar; next uses an empty origin (all).
void addons_capturar_escopo(FontecacheEscopo *escopo);
int fontecache_precarregar_proximo(const char *id, const FontecacheEscopo *escopo);
void fontecache_cancelar_proximo(void);
unsigned fontecache_vod_geracao(void);
void fontecache_vod_limpar(void);
// Copies the whole response, without truncating. `quando` is the end of the original
// query, not the moment it reached the UI. Empty, error or large lists stay out.
void fontecache_vod_guardar(const char *id, const char *tipo, const char *origem,
                            const FontecacheEscopo *escopo,
                            const Stream *lista, int n, Uint32 quando);
// Returns a copy and the original age. The entry stays available until the original
// deadline, without extending its validity on each hit. No network here.
int fontecache_vod_pegar(const char *id, const char *tipo, const char *origem,
                        const FontecacheEscopo *escopo,
                        Stream **lista, int *n, Uint32 *idade);
// Recarregar/iniciar retry descarta a resposta anterior deste alvo.
void fontecache_vod_apagar(const char *id, const char *tipo, const char *origem,
                          const FontecacheEscopo *escopo);
#define FONTECACHE_VOD_MAX 2
#define FONTECACHE_VOD_BYTES (512u * 1024u)
#define FONTECACHE_VOD_VALIDADE_MS 30000

// --- dimensions, exposed because the test exercises them ------------------------
//
// ENTRY AND SOURCE CAPS, with the account. sizeof(Stream) is 8320 bytes
// (url[4096] + descricao[2048] + fontes[640] + cabecalhos[512] + the rest; measured
// with the Mac compiler, and the alignment on ARM/Wasm does not change the order of
// magnitude). The worst case for the whole cache is
//   FONTECACHE_MAX * FONTECACHE_FONTES_MAX * 8320 = 4 * 16 * 8320 = 532,480 bytes,
// 520 KiB, or 0.20% of the 256 MiB fixed heap on Tizen. Memory is only requested when
// an entry is used (malloc per entry), so the common case is smaller.
//
// Four entries: the channel on air (kept by the real search, for the zap back), the
// two neighbours, and one spare so that the neighbour just left behind does not push
// out what is still useful.
//
// Sixteen sources per channel: a live channel rarely passes ten, and whoever passes
// sixteen is not cut. It is left out of the cache, so the cache never delivers a
// different list from the one the network would deliver.
#define FONTECACHE_MAX        4
#define FONTECACHE_FONTES_MAX 16

// VOD has a byte cap: two lists of at most 512 KiB each (1 MiB), independent of the
// 520 KiB for channels. Today 63 sources fit per list; if Stream grows, the byte limit
// still applies. Larger lists keep working through the normal search and do not enter
// the cache. Memory only, no disk.

// VALIDITY. Half of NV_LINK_VALIDO_MS (60 s, app.c): stream_definir_lista restarts
// stream_idade_ms from zero when the cache is served, so the app has no way to know
// that the list already had an age. Thirty seconds of cache plus the time to open
// stays below what the app already accepts for a link. More than that means handing
// over an expired link that looks fresh, which is exactly the failure mode that
// stream_idade_ms exists to prevent.
#define FONTECACHE_VALIDADE_MS 30000

// FOCUS REST before starting. The arrow's auto-repeat on the LG remote sits around
// 100 ms; 350 ms only happens when the person has stopped on a channel.
#define FONTECACHE_ESPERA_MS 350

// Prefetch network threads: two, not the ADD_FIOS (12) of the real search. The prefetch
// shares the same link with the real request, which can arrive at any moment; half the
// threads is half the concurrency it imposes.
#define FONTECACHE_FIOS 2

#endif
