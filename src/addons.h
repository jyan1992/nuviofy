// Bridge to the addons (Stremio protocol): the sources of truth.
//
// An addon is a base URL; the sources of a title come from
//   <base>/stream/<movie|series>/<id>.json
// and arrive as {"streams":[{name,title|description,url,behaviorHints},...]}.
// There is no authentication of its own: the key, when there is one, is already
// embedded in the addon's URL path (which is why addons.txt is the owner's sensitive
// content and must not go into any repository).
//
// The search BLOCKS and runs on its own thread. The result enters through
// stream_definir_lista, and the screen only needs to look at addons_estado().
#ifndef NV_ADDONS_H
#define NV_ADDONS_H
#include "watchstate.h"
#include "addonurl.h"
#include "fontefalha.h"
#include <stdint.h>

// A single cap for the list and for the consumers that need ALL of the owner's addons.
#define ADDONS_MAX 128
typedef struct { char id[96], base[NV_ADDON_URL_MAX]; int ativo; } AddonIdentidade;
// Copy under the lock; -1 if the list changed, belongs to another profile, or does not fit whole.
int addons_copiar_identidades(AddonIdentidade *saida, int max, unsigned versao, int perfil);
// Publish the cleanup only while the SAME account list is still protected.
// Lock order: profile session, addon list, rows/collections.
int addons_travar_lista(unsigned versao, int perfil);
void addons_destravar_lista(void);

typedef enum { ADD_PARADO = 0, ADD_BUSCANDO, ADD_PRONTO, ADD_VAZIO } AddEstado;

// Reads art/addons.txt (name<TAB>url per line). Without it the list stays empty.
int  addons_carregar(const char *dirArte);

// List coming from the ACCOUNT, replacing the file. This is what makes the package
// distributable: while the list comes from art/addons.txt, the .ipk carries the debrid
// keys of whoever built it, embedded in the URLs.
//
// An EMPTY list is ignored on purpose. The server can answer empty for a wrong profile,
// a badly handled 401, or an outage, and none of those is "the user removed all the addons".
// Swapping in an empty list would leave the person with no source at all and no idea why.
// `url` with NV_ADDON_URL_MAX (addonurl.h), not 600: the Comet URL is 870 long and was
// being cut here, before any other module saw it (#201).
typedef struct { char nome[64]; char url[NV_ADDON_URL_MAX]; int ativo; } AddonRemoto;
// Returns 1 when the list CHANGED and was applied; 0 when nothing changed, when it came
// empty, or when nothing in it was usable. The caller uses this to decide whether it is worth
// rebuilding the catalog, and not to know how many addons there are.
int  addons_definir_lista(const AddonRemoto *lista, int n);

// WHO THE CURRENT LIST BELONGS TO. The sync calls addons_marcar_da_conta(profile) every time
// the account's answer for the ACTIVE profile has been applied, whether the list changed or not;
// addons_carregar (the art/addons.txt of the package) and addons_esquecer reset it to 0.
// addons_perfil_da_lista returns that profile, or 0 when the list did not come from the account.
//
// It exists for the pruning of rows (fil_podar_catalogos): at startup the first discovery round runs
// with the PACKAGE list, and pruning with it erased the profile's choices about the addons that only
// its account has.
void addons_marcar_da_conta(int perfil);
int  addons_perfil_da_lista(void);

// Current list, so the sync can push back what this device has.
int  addons_exportar(AddonRemoto *saida, int max);

// How many addons were ADDED and how many were REMOVED between two lists, compared by URL (not by
// name: two addons can have the same name), and how many of those that stayed CHANGED (on/off or
// order). This is what the "Sincronizar addons" button (#360) reports after the round trip. Any
// output pointer may be NULL.
void addons_diferenca(const AddonRemoto *antes, int na, const AddonRemoto *depois, int nd,
                      int *entraram, int *sairam, int *mudaram);

// Forgets the account's list. Called on SIGN-OUT: without this, the next person to use this TV browses
// with the previous one's addons, and since the debrid keys are embedded in the URLs, they also spend
// the previous one's subscription, until the first sync finishes. Being without a source for a few
// seconds is the correct behavior of "nobody logged in".
void addons_esquecer(void);
// Opens a clean profile session; does not wait for or redo earlier requests.
void addons_abrir_sessao(void);
int  addons_n(void);
// A number that goes up on every change to the addon list (account, on/off, addition). app.c redoes
// the source search of the open title when it changes: it was the open title, from before the account
// list arrived, that was left without a source.
unsigned addons_versao(void);
// Capture in the UI for the independent query of the next episode. Private bases and provenance belong
// to the snapshot; no worker reads the addon list of a profile that came in later. NULL = capture
// unavailable or incomplete.
typedef struct AddonsConsulta AddonsConsulta;
AddonsConsulta *addons_consulta_capturar(void);
int addons_consulta_atual(const AddonsConsulta *consulta);
// BLOCKS in the worker; returns its own complete list, without publishing or caching.
// A cancelled or incomplete query returns -1 and leaves *saida as NULL.
int addons_consulta_consultar(const AddonsConsulta *consulta, const char *id, const char *tipo,
                              int fios, int (*cancelado)(void *), void *ctx, void *saida /* Stream ** */);
// Serial installed add-on availability probe; no plugins, retries, cache, or list publication.
int addons_consulta_filme(const AddonsConsulta *consulta, const char *id,
                          int (*cancelado)(void *), void *ctx);
void addons_consulta_liberar(AddonsConsulta *consulta);
// Casa (2026-12-18): tests ONE add-on of the snapshot with a known title (see addons.c). BLOCKS in the worker.
// >= 0 sources parsed, -1 no usable response, -2 cancelled/session changed, -3 does not serve the test titles.
// *ms = elapsed; *uteis = how many of the parsed sources the app would offer.
int addons_consulta_teste(const AddonsConsulta *consulta, int i, int prazoS,
                          int (*cancelado)(void *), void *ctx, unsigned *ms, int *uteis);
// Add-ons of the snapshot itself: count, and whether i is on and serves streams (copies its address).
int addons_consulta_n(const AddonsConsulta *consulta);
int addons_consulta_stream(const AddonsConsulta *consulta, int i, char *base, unsigned tam);
const char *addons_base(int i);   // URL base, sem /manifest.json
void addons_catalogo_chave(const char *id, const char *base, const char *tipo,
                           const char *catalogo, char *dst, unsigned tam);
const char *addons_id_manifesto(int i);   // "id" do manifesto; "" ate a sonda ler
const char *addons_nome_por_id(const char *id);   // display name; "" if there is none
const char *addons_base_por_id(const char *idManifesto);   // "" ate a sonda conhecer o id
int addons_base_por_id_copiar(const char *idManifesto, char *base, unsigned tam);
typedef enum {
  ADD_IDENTIDADE_AUSENTE = 0, ADD_IDENTIDADE_PENDENTE,
  ADD_IDENTIDADE_FALHOU, ADD_IDENTIDADE_PRONTA
} AddonIdentidadeEstado;
// Absence is only confirmed after identifying the whole installed list.
// An attempt without a response/id is an identification failure, not a removed addon.
AddonIdentidadeEstado addons_identidade_estado(const char *idManifesto);
// Publishes ONLY the id, without waiting for the Home/CW assembly. The request belongs to this base,
// list version and session; an old response does not change the list.
// NULL/a manifest without an id ends the attempt as a failure, keeping the known id.
int addons_identidade_recebida(const char *base, unsigned versao, uint64_t sessao,
                               const char *corpo);
// Final capability publication keeps the same request ownership as identity.
int addons_manifesto_recebido(const char *base, unsigned versao, uint64_t sessao,
                              const char *corpo);
int  addons_tem_catalogo(int i);  // 1 quando o addon fornece catalogo

// Triggers the source search for `imdb` ("tt1234567", or "tt1234567:1:2" for an episode). Returns right
// away; the result arrives through stream_definir_lista.
//
// CHECKS THE CACHE BEFORE THE NETWORK (fontecache.h): a channel the guide has primed answers without any
// thread, and a channel whose prefetch is on the network right now is awaited instead of repeated. The
// network path is the usual one.
// Origin of the next target (the base of the addon that published the channel). With it the search asks
// ONLY that addon; empty, it asks all of them. See alvoBase in addons.c.
void addons_definir_origem(const char *base);

// Extra source of sources (the Nuvio plugins, plugins.h, F09), queried in parallel with the addons and
// added after them. `ativa` says whether it is worth asking.
// EACH PART OF THE EXTRA SOURCE IS ONE MORE SOURCE IN THE SHEET (#221): `aviso` (may be NULL) is called
// from the source's thread for part `k` (the scraper, in manifest order) with state 1 = will run, 2 = done
// (with `n` sources in `fontes`, a Stream *; copied right away), 3 = gave up. `id` is the part's stable id
// (the scraper's id in the manifest; may be NULL when there is none).
typedef void (*OrigemAviso)(void *u, int k, const char *nome, const char *id,
                            int estado,
                            const void *fontes /* const Stream * */, int n);
typedef int (*OrigemExtra)(const char *id, const char *tipo, int (*cancelado)(void *),
                           void *ctx, OrigemAviso aviso, void *avisoU,
                           void *saida /* Stream ** */);
void addons_definir_origem_extra(OrigemExtra f, int (*ativa)(void));
// Capture in the UI; query only its own state in the worker. 0 is a valid empty response; -1 is a failure,
// cancellation or incomplete response.
typedef struct Stream Stream;
typedef struct {
  void *(*capturar)(void);
  int (*atual)(const void *);
  int (*consultar)(const void *, const char *id, const char *tipo,
                   int (*cancelado)(void *), void *ctx,
                   OrigemAviso aviso, void *avisoU, Stream **saida);
  void (*liberar)(void *);
} OrigemPreparoOps;
void addons_definir_origem_extra_preparo(OrigemExtra f, const OrigemPreparoOps *ops);
int  addons_origem_extra_ativa(void);
void addons_buscar(const char *imdb, const char *tipo);
// Explicit reload: discards the previous response and goes to the network, including when the current list
// is empty or was filtered for lack of debrid.
void addons_buscar_renovar(const char *imdb, const char *tipo);

// --- search in progress, addon by addon (#221) ------------------------------------
// The real movie/series search publishes each addon that answers, without waiting for the others: the
// sheet fills up gradually and the automatic choice can come out before the end (app.c). addons_estado
// already drains; addons_drenar is only the draining, so that app.c can call it while the check runs
// (without touching the rest of the state).
void addons_drenar(void);
// 1 while the real VOD search is on the air, publishing per addon.
int  addons_busca_parcial(void);
// Goes up on every state change of an addon/plugin (announcement, end, giving up): the sheet includes it
// in the cache key so the tab leaves "searching" even without new sources.
unsigned addons_parcial_rev(void);
int  addons_busca_incompleta(void); // Finished search still missing responses.
// Milissegundos desde o disparo dessa busca; 0 fora dela.
unsigned addons_busca_ms(void);
// How many addons have not answered yet (counting those waiting for a second chance) and, in `nomes`,
// their names separated by commas. 0 outside the search.
int  addons_faltam(char *nomes, unsigned tam);
// The same, also counting the plugin scrapers; *plugins = how many of them.
int  addons_faltam_tipo(char *nomes, unsigned tam, int *plugins);
// How many still hold up the AUTOMATIC decision: addons_faltam without those that are silent in a row or
// slower than the Settings wait on this TV (addonstats.h, #202). Those that leave here keep being queried and
// join the list when they answer.
int  addons_faltam_decisivos(void);
// The Settings wait in ms, which is the threshold for "slow"; <= 0 = nobody leaves.
void addons_definir_espera_decisao(int ms);
// So the island can explain the wait (inicio.h).
typedef struct {
  int pendentes, pendenteMudo, semResposta;
  char pendente[64], semRespostaNome[64];
} AddonsInicioInfo;
void addons_inicio_info(AddonsInicioInfo *o);
// Is any addon with an index lower than `idx` (installation order) still missing?
int  addons_pendente_antes(int idx);
// Is the addon with this name (Stream.provedor) still missing?
int  addons_pendente_nome(const char *nome);
// The lowest auto-play group (fonteregra.h, #202) that a pending one can bring; `f` receives the name, says
// whether it is a plugin, and returns the group (-1 = never). 99 = none.
int  addons_pendente_grupo_min(int (*f)(const char *nome, int plugin, void *u), void *u);

// State of an addon/plugin in the partial search, for the Sources sheet.
enum { ADDON_ABA_PRONTO = 0, ADDON_ABA_BUSCANDO = 1, ADDON_ABA_FALHOU = 2 };
typedef struct {
  char nome[96];
  char chave[FONTEFALHA_CHAVE];
  int ordem;   // ordem de instalacao (addons) ou ADD_MAX + k (plugins)
  int estado;  // ADDON_ABA_*
} AddonAba;
// Lists the addons/plugins of this search, in display order, with those that have not answered yet or
// failed. Returns how many fit in `out`.
int addons_parcial_abas(AddonAba *out, int max);

// The same query, SYNCHRONOUS AND REENTRANT, is addons_consultar: declared in fontecache.h, and not here,
// because its signature needs Stream (streams.h, which pulls in SDL) and this header is included by modules
// that the tests compile without SDL (tests/colecoes.sh). Defined in addons.c.

// --- external subtitles from the addons -------------------------------------------
// A subtitle addon answers at /subtitles/<type>/<id>.json with
// {"subtitles":[{lang,url,subtitleFileName,...}]}. There are dozens per title, most in languages that do
// not matter, so the list is FILTERED by language before it reaches the screen: 70 lines to scroll would be
// worse than none.
// 36 = 12 per language with three groups (main, secondary, English); with a single group ("Todas"/no
// preference) it is 36 at once (#268). Each Legenda is about 1.3 KB: copies of LEG_MAX do NOT go on the
// stack (128 KB thread on LG/Tizen), they use malloc (faixas.c, legendasui.c, addons.c).
#define LEG_MAX 36

typedef struct {
  char rotulo[64];   // "Portugues (BR)  ·  Silo.S01E05.WEB"
  char idioma[8];
  // 1024, not 600 (#201): an addon that embeds the configuration in the download link (Community Subtitles puts
  // a base64 of the context there, which grows with the file name) went past 600 and the link came out CUT,
  // with no error at all, until the time to download. A link that still does not fit is discarded (addons.c).
  char url[1024];
  char provedor[64]; // name of the addon that returned this subtitle
  char arquivo[96];  // subtitleFileName / movieReleaseName as sent; "" = not sent
  char id[256];      // identity sent by the addon; "" = not sent
  int addonIndice;   // origem para dedup por id+addon
} Legenda;

void addons_buscar_legendas(const char *imdb, const char *tipo);

// THE FILE IT TOUCHES, for the Stremio extras (legextras.h, #201): with the source confirmed, the title's
// search is redone sending `filename`, `videoSize` and `videoHash`. `hash` is behaviorHints.videoHash when the
// source addon sends it; if empty, it is measured here from two 64 KiB Ranges on `urlVideo` (remote link only,
// with no required header and with an exact `tamanho`).
// Adds the new list to the current one without moving indices, up to LEG_MAX; an error/empty keeps what already
// exists. Duplicates by URL or id+addon are left out. Same id and same extras as before: does nothing.
void addons_legendas_fonte(const char *imdb, const char *tipo, const char *arquivo,
                           unsigned long long tamanho, const char *hash,
                           const char *urlVideo, int exigeCabecalhos);

// REDOES the search for the title that is loaded now, discarding the current list.
//
// addons_buscar_legendas DECLINES when the requested id is the one already in memory: that is the right decision,
// otherwise every frame of the detail would redo dozens of requests. But the list ALSO depends on the preferred
// language (gruposIdioma), and changing the language in Settings did not change any id: the subtitle sheet kept
// showing exactly what the previous language had left, which from the sofa reads as "I changed the setting and
// nothing changes" (issue #9). Calling this is what makes the setting observable without weakening the guard.
//
// With no title loaded it does nothing.
void addons_legendas_reiniciar(void);

int  addons_n_legendas(void);
// 1 when the search for the requested title FINISHED (the list no longer grows). 0 while the thread runs, and
// also when nothing was requested: without a request, the list in memory may belong to another title. Whoever
// turns subtitles on by itself (faixas.c, #129) needs this distinction; the sheet does not, it only shows what is there.
int  addons_legendas_prontas(void);
// Thread-local copy, valid until this thread calls addons_legenda() again.
const Legenda *addons_legenda(int i);
// ATOMIC SNAPSHOT of the subtitle list: copies up to `max` entries while the
// list mutex is held, so a reader never sees a list being replaced.
// `geracao` (optional) receives the list generation; `prontas`
// (optional) the same answer as addons_legendas_prontas(), from the same lock.
// Returns how many entries were copied.
int  addons_legendas_copiar(Legenda *dst, int max, unsigned *geracao, int *prontas);
#ifdef NV_SHOT_HOOKS
void addons_shot_legendas(const Legenda *v, int n);
#endif


// --- list for the addons screen --------------------------------------------
//
// The account may have an addon OFF, and it stays in the list: it disappears from the queries but shows on the
// screen, so it can be turned back on without picking up the phone.
enum { ADD_CATALOGO = 0, ADD_STREAM, ADD_LEGENDA, ADD_META };

const char *addons_nome(int i);
int  addons_ativo(int i);
int  addons_base_desligada(const char *base);   // 1 = addon in the list, turned off in the account
int  addons_alternar(int i);          // devolve o estado NOVO
// Adds an addon without redoing the list (see the note in addons.c). 1 = added, 0 = list full, already installed,
// or a URL that does not fit (addonurl.h). #360 one-way: the addition is valid only on this TV; the next pull brings
// the account over it.
int  addons_adicionar(const char *nome, const char *urlManifest);
// Does the addon provide this resource? Until the probe answers, this is an optimistic assumption; addons_sondado()
// says which of the two cases it is.
int  addons_fornece(int i, int oque);
int  addons_sondado(int i);
// Does addon `i` serve /meta/<type>/<id>.json? Reads what the manifest DECLARES in the "meta" resource (types and
// idPrefixes, from the resource or from the root):
//   1 = declares meta for that type and that id prefix;
//   0 = does not serve it (no "meta", or declared types/prefixes and this one is not among them);
//  -1 = cannot tell (manifest not read, or no idPrefixes).
// An empty `tipo` does not filter by type.
int  addons_aceita_id(int i, const char *tipo, const char *id);
// Does addon `i` (on, manifest read) declare push watch_state v2? Copies the declaration to `out` and returns 1;
// 0 = does not take part. The one that pushes is watchstate.c, which crosses this with type/ids/event (ws_decl_aceita).
int  addons_watchstate(int i, WsDecl *out);
// Protects the snapshots of base/identity/declaration with the same lock as the writers of the list and the manifest.
// Release it before the network or wsenvio_podar.
void addons_lista_travar(void);
void addons_lista_destravar(void);
// Reads the manifest of each addon on its own thread, once per list.
//
// TODAY IT ONLY SERVES AS A FALLBACK, and the distinction matters: it was called from a single place, the addons
// screen of Settings (addonsui.c), so anyone who never opened that screen spent the WHOLE session with `addon[].id`
// empty. Since the manifest id is the key that addons_base_por_id uses, and since the account's collection sources
// store that id and no URL, EVERY account collection opened empty. This was the root cause of issue #10, and it was
// not in any of the functions that looked guilty. The normal path is now addons_manifesto_lido, below.
void addons_sondar_manifestos(void);

// THE MANIFEST OF ADDON `i`, ALREADY DOWNLOADED BY ANOTHER CALLER. Fills in id, name and capabilities from `corpo`.
//
// It exists so as not to download the same file twice: descoberta.c already reads the manifest of every addon at
// startup, to enumerate the catalogs. Before this function there were two readers of the same file with different
// purposes, and the one that always ran (discovery) threw away exactly the data the other one needed.
//
// CONCURRENCY, stated and not hidden: it writes to `addon[i]` on the caller's thread, and other threads read that
// array without a lock, which was already true of the probe. The worst case is a half-read `id` in one frame; whoever
// depends on it (vertudo.c) rechecks per frame. `base`, which is the field the search threads use, is not touched here.
void addons_manifesto_lido(int i, const char *corpo);

// THE SAME, with a recheck of the base/configuration, target (account/profile) and version copied under the lock
// BEFORE the download: it only writes if the slot is still the same. This is the path of discovery, which downloads
// with a list from one instant and can receive the response after the account has changed/reordered the list: a late
// manifest from one addon must not install capabilities or a watch_state declaration into another addon's slot
// (see addons_manifesto_lido_base in addons.c).
void addons_manifesto_lido_base(int i, const char *base, const char *destino,
                                unsigned versao, const char *corpo);

// THE CHANNEL CATALOGS THE MANIFEST DECLARES (type tv/channel/channels/live/iptv), read by the same pass as
// addons_manifesto_lido. It exists so that the TV Guide does NOT download the manifest again: discovery already read
// all of them at startup, in parallel, and the guide redid the same GETs in series. MEASURED as most of the wait for the
// guide to open. Returns how many it copied to `saida`; -1 when this addon's manifest has not been read yet (then the
// guide downloads it itself, as before).
typedef struct { char tipo[16], id[96], nome[96]; } AddCatCanal;
#define ADD_CANAL_MAX 4
int addons_catalogos_canal(int i, AddCatCanal *saida, int max);

// WHY THE LAST SEARCH BROUGHT NO SOURCE, in a short sentence already translated ("4 add-ons responderam: nenhum tem
// este título", "Comet não respondeu", "Nenhum add-on de fontes instalado"). Returns 1 and writes to `dst`; 0 when the
// cause is not known (list from the cache, search in progress, or some addon brought a source). Call it from the UI
// thread, after addons_estado() has left ADD_BUSCANDO.
int addons_motivo_vazio(char *dst, unsigned n);
// ADDON DOWN (the clock island, 02/10): goes up 1 each time an addon did NOT ANSWER a real source search (not even on the
// second chance), and only on the first query in a row that fails: answering again re-arms it. Copies its name into
// `nome`. Whoever warns compares the number with the last one it saw.
unsigned addons_fora_do_ar(char *nome, unsigned tam);

AddEstado addons_estado(void);
// IS A SOURCE SEARCH IN PROGRESS? A pure read, with none of the effects of addons_estado (which joins the thread and
// PUBLISHES the list: app.c avoids calling it during the source check, and whoever only wants to know whether it may use
// the network should not have that effect as a side effect). It is what fontecache.c asks before starting a prefetch.
int  addons_ocupado(void);
void addons_encerrar(void);

#endif
