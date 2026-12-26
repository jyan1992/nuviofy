#include "addons.h"
#include "plugins.h"
#include "idbase.h"
#include "armids.h"
#include "idcanal.h"
#include "idioma.h"
#include "linguas.h"
#include "streams.h"
#include "livetv_regras.h"
#include "debrid.h"
#include "perfisessao.h"
#include "rede.h"
#include "js.h"
#include "marco.h"
#include "ondever.h"
#include "addonstats.h"
#include "fontecache.h"
#include "fontefalha.h"
#include "sessao.h"
#include "sync.h"
#include "perfis.h"
#include "fontesmortas.h"
#include "servidores.h"
#include "badges.h"
// This is for the UNIQUE manifest cache (desc_manifesto_cache_obter/guardar): see
// the big note in sondar(), further down.
#include "descoberta.h"
#include "legextras.h"
#include "watchstate.h"
#include "watchstate_envio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <pthread.h>
#include <time.h>
#include <stdatomic.h>

// 16, not 12. The sync reads up to SY_ADD_MAX (16) add-ons from the account and used to
// hand the whole list here; the loop in addons_definir_lista cut it at the 12th SILENTLY,
// and the log said "12 vindos da conta" as if that were all of them. Anyone with more
// than twelve add-ons saw the last ones vanish with no explanation, which is exactly the
// "some addons were missing (i dont know the reason)" of #42. Both caps are now the same
// number, and the cut, should it ever happen again, is reported.
// 32, not 16 (30/09): the official app moved to 32, and people with many add-ons were
// losing precisely their subtitle add-ons, which tend to be at the end of the list.
// 128: accounts with 100 add-ons went past the previous cap and lost the rest.
// The cap in lerAddons (sync.c) is the same number; the cut is still logged.
#define ADD_MAX ADDONS_MAX
#define ADD_PREF_MAX 8
#define ADD_PREF_TAM 24

// `fonte` marks who really delivers streams. Discovered from the manifest: Xperience
// declares resources catalog/meta/subtitles and NO stream, so it answered {"streams":[]}
// for everything. Querying a provider that does not supply it is a round-trip thrown away
// on EVERY title opening.
// `ativo` exists because the list has to SHOW what is switched off. Before, an add-on
// switched off in the account was discarded on reading, so there was no way to see it or
// switch it back on from the TV, only from the phone.
// `sondado` says whether the capabilities came from the MANIFEST or are the initial guess.
// The difference matters on screen: "ainda nao sei" (not known yet) is different from
// "nao fornece" (does not supply).
static struct {
  char nome[64]; char base[NV_ADDON_URL_MAX];
  int fonte, catalogo, legenda;
  int meta;      // declara o resource "meta" (ficha e lista de episodios)
  int ativo, sondado;
  // sondado=1 and capPresumida=1: the manifest was read, but without a readable "resources"
  // at the root (FrostView, 23/10). fonte/catalogo/legenda remain the initial guess, and a
  // malformed /stream/ or one without this add-on's resource is never an error for the user.
  int capPresumida;
  // With capPresumida: the manifest POSITIVELY declares only live content (types/catalogs
  // only tv|channel|live|iptv, or idPrefixes that do not match "tt"). Only that waives the
  // movie/series query; a guess without such a declaration keeps trying.
  int soVivo;
  char id[96];   // "id" of the manifest; the account's collections point to it
  int identidadeFalhou;   // attempt ended without an id; this is not a confirmed absence
  // Channel catalogs from the manifest (see addons_catalogos_canal). `canalLido` separates
  // "declares none" from "manifest not read yet".
  AddCatCanal canal[ADD_CANAL_MAX]; int nCanal, canalLido;
  char tipoCatalogo[16];  // Exact first non-VOD catalog type for stream fallback.
  // #182: CONSECUTIVE queries in which the add-on got no response on both attempts. At 2 or
  // more it is taken as down and does not get the second chance (otherwise a dead add-on
  // would add the second chance's wait to every opening).
  int mudoSeg;
  // WHAT THE "meta" RESOURCE DECLARES (addons_aceita_id). `metaTipos` is "|series|movie|"
  // in lowercase; empty = the manifest did not say. `metaPref` are the resource's
  // idPrefixes (or, failing that, the manifest's); nMetaPref = 0 = did not say.
  char metaTipos[64];
  char metaPref[ADD_PREF_MAX][ADD_PREF_TAM]; int nMetaPref;
  char streamTipos[64];
  char streamPref[ADD_PREF_MAX][ADD_PREF_TAM]; int nStreamPref;
  WsDecl ws;     // resource "watch_state" v2 (watchstate.h); zerado = nao participa
} addon[ADD_MAX];
static pthread_mutex_t addonTrava = PTHREAD_MUTEX_INITIALIZER;
static uint64_t statsEscopo;
static int nAddon;
static pthread_mutex_t listaTrava = PTHREAD_MUTEX_INITIALIZER;
void addons_lista_travar(void) { pthread_mutex_lock(&listaTrava); }
void addons_lista_destravar(void) { pthread_mutex_unlock(&listaTrava); }
// Ordem: addonTrava (snapshot por sessao) -> listaTrava (leitores de fora).
static _Atomic unsigned versaoLista;   // ver addons_versao
typedef struct {
  char nome[64], base[NV_ADDON_URL_MAX], estatistica[32], tipoCanal[16];
  int ativo, fonte, legenda, sondado, capPresumida, soVivo, mudoSeg;
  char streamTipos[64];
  char streamPref[ADD_PREF_MAX][ADD_PREF_TAM]; int nStreamPref;
} AddonPedido;
static uint64_t hashTexto(uint64_t h, const char *s) {
  for (; s && *s; s++) { h ^= (unsigned char)*s; h *= UINT64_C(1099511628211); }
  return h;
}
static void chaveEstatistica(const char *id, int plugin, char chave[32]) {
  uint64_t h = hashTexto(statsEscopo, id);
  snprintf(chave, 32, "%c-%016llx", plugin ? 'p' : 'a', (unsigned long long)h);
}
static void copiarPedido(int i, AddonPedido *p) {
  memset(p, 0, sizeof *p);
  snprintf(p->nome, sizeof p->nome, "%s", addon[i].nome);
  snprintf(p->base, sizeof p->base, "%s", addon[i].base);
  p->ativo = addon[i].ativo; p->fonte = addon[i].fonte;
  p->legenda = addon[i].legenda; p->sondado = addon[i].sondado;
  p->capPresumida = addon[i].capPresumida;
  p->soVivo = addon[i].soVivo;
  p->mudoSeg = addon[i].mudoSeg;
  memcpy(p->streamTipos, addon[i].streamTipos, sizeof p->streamTipos);
  chaveEstatistica(p->base, 0, p->estatistica);
  snprintf(p->tipoCanal, sizeof p->tipoCanal, "%s", addon[i].tipoCatalogo);
  p->nStreamPref = addon[i].nStreamPref;
  memcpy(p->streamPref, addon[i].streamPref, sizeof p->streamPref);
}
static AddonPedido *capturarPedidos(uint64_t sessao, int *n, unsigned *versao) {
  AddonPedido *p = NULL;
  *n = 0;
  if (!nv_perfil_sessao_travar(sessao)) return NULL;
  pthread_mutex_lock(&addonTrava);
  if (versao) *versao = versaoLista;
  if (nAddon > 0) {
    p = calloc((size_t)nAddon, sizeof *p);
    if (p) {
      *n = nAddon;
      for (int i = 0; i < *n; i++) copiarPedido(i, &p[i]);
    }
  }
  pthread_mutex_unlock(&addonTrava);
  nv_perfil_sessao_destravar();
  return p;
}
static void chaveDoAddon(int i, char chave[32]) {
  pthread_mutex_lock(&addonTrava);
  chaveEstatistica(i >= 0 && i < nAddon ? addon[i].base : "", 0, chave);
  pthread_mutex_unlock(&addonTrava);
}
typedef struct { char addon[32], plugin[32]; } ChavesEstatistica;
static pthread_key_t chavesStats;
static pthread_once_t chavesStatsUmaVez = PTHREAD_ONCE_INIT;
static int chavesStatsProntas;
static void iniciarChavesStats(void) {
  chavesStatsProntas = pthread_key_create(&chavesStats, free) == 0;
}
static ChavesEstatistica *chavesEstatistica(void) {
  pthread_once(&chavesStatsUmaVez, iniciarChavesStats);
  if (!chavesStatsProntas) return NULL;
  ChavesEstatistica *c = pthread_getspecific(chavesStats);
  if (!c) {
    c = calloc(1, sizeof *c);
    if (c && pthread_setspecific(chavesStats, c)) { free(c); c = NULL; }
  }
  return c;
}
static const char *chaveEstatisticaAddon(int i) {
  ChavesEstatistica *c = chavesEstatistica();
  if (!c) return "";
  chaveDoAddon(i, c->addon); return c->addon;
}
static const char *chaveEstatisticaPlugin(const char *nome) {
  ChavesEstatistica *c = chavesEstatistica();
  if (!c) return "";
  chaveEstatistica(nome, 1, c->plugin); return c->plugin;
}
static _Atomic AddEstado estado = ADD_PARADO;
static pthread_t fio;
static char alvoId[64], alvoTipo[16];
// The current target is a personal-server item (jfid.h: Jellyfin/Emby/Plex): sources come from the
// server's PlaybackInfo, never from addons (an opaque server id must not
// reach third-party addons).
static int jfAlvo;
// BASE OF THE ADD-ON THAT PUBLISHED THE TARGET, when it is known (channel coming from the
// guide). With it, the query goes ONLY to that add-on. Empty = all, as it always was.
//
// WHY: a channel from "Meu Futebol" was asking FrostView, Debridio and AIOStreams for
// streams, and FrostView, down with 408 all day, held the answer until its own timeout.
// MEASURED on the C9 on 18/09, owner's TV: FrostView on, tens of seconds and an error card;
// off, 1.6 s from the key press to the stream. The channel was never theirs. There is no
// reason to ask whoever did not publish the channel: the channel's id belongs to the
// add-on that declared it, and another add-on does not know it (Meu Futebol answers 404 to
// a foreign id, already measured today).
static char alvoBase[NV_ADDON_URL_MAX];
// THE COPY THE THREAD READS. app.c calls addons_definir_origem(NULL) right after
// addons_buscar, and the thread only wakes up after that. Reading alvoBase directly, it
// found the origin empty and asked ALL the add-ons. MEASURED on the C9 on 18/09 (Debridio
// and AIOStreams queried for a Meu Futebol channel with the origin set). The search copies
// it at dispatch; whatever the app clears afterwards no longer matters.
static char fioBase[NV_ADDON_URL_MAX];
static int fioVivo;
static _Atomic int fioTerminou;
static Stream *resultado;
static int nResultado;
static Uint32 resultadoQuando;
static int resultadoCacheavel;
static FontecacheEscopo fioEscopo;
static char pendId[64], pendTipo[16];
// THE ORIGIN OF THE REQUEST THAT WAS QUEUED. Zapping with a channel search still in the air
// queues the new channel (pendId), but app.c clears the origin right after addons_buscar:
// when the request was taken off the queue, alvoBase was empty and the query went to ALL the
// stream add-ons. MEASURED in report #283 (2.0.2, LG): the Fenix TV channel, which alone took
// 0.3-0.5 s, started waiting for ProwJack (16.4 s), UnioFlix (9.1 s) and three 12 s timeouts.
// The origin travels with the request.
static char pendBase[NV_ADDON_URL_MAX];
static int pendRenovar;
// The current target is being searched by the guide's PREFETCH (fontecache.c), and not by
// `fio`: addons_buscar found it on its way and chose to wait instead of repeating it.
// addons_estado is who collects. See addons_buscar.
static int adotado;
static void dispararBusca(void);
static void progDrenar(void);

// THE SHEET FILLS UP AS EACH ADD-ON RESPONDS (#221). Measured on the D1 (1.7.0, tizen-tpk,
// 1186 queries): the first source arrives in 0.85 s (p90), but the list was only published
// at the end, p90 of 12.2 s, maximum of 34.7 s, because consultar() waited for the last
// add-on, and whatever did not answer in 12 s still got the second chance of 20 s BEFORE
// publication. On the report's TV (UE55RU7170, Tizen 5.0): Torrentio with 29 sources in
// 0.2 s, and the list on screen at 32.9 s, held up by a silent StreamViX in both rounds.
//
// Now the real search (VOD only; a channel still runs at once, its list belongs to a single
// add-on) leaves each response in this queue, on the network thread, and addons_estado /
// addons_drenar publish to the UI thread with stream_lista_acrescentar. The final list is
// still assembled by consultar() IN THE ADD-ON ORDER for the cache; the on-screen one uses
// the same order (streams.c sorts the display by add-on).
//
// `progEstado` says who is missing, for the sheet: 1 = waiting, 2 = responded,
// 3 = gave up (no response and no second chance ahead).
//
// THE PLUGINS (F09) ARE MORE ORIGINS IN THE SAME QUEUE. Each scraper of the extra origin
// (plugins.c) has its own slot in `progEstadoEx`, with its name, and its sources enter the
// sheet with order ADD_MAX + k: after all the add-ons, in manifest order.
#define ADD_EXTRA_MAX 160   // = PLUG_SCRAPERS_MAX (plugins.h)
typedef struct { int idx; Stream *a; int n; } Chegada;
static pthread_mutex_t progTrava = PTHREAD_MUTEX_INITIALIZER;
static unsigned char progEstado[ADD_MAX];
static unsigned char progEstadoEx[ADD_EXTRA_MAX];
static char progNomeEx[ADD_EXTRA_MAX][48];
// The plugin tab's key comes from the scraper's ID ("plugin:<id>"), the same one that
// fonteExtraChave takes from the sources' bingeGroup. Keying by display name opened a
// duplicate tab for each plugin that delivered sources.
static char progChaveEx[ADD_EXTRA_MAX][FONTEFALHA_CHAVE];
// Goes up on each progMarcar/progMarcarEx: the sheet watches and re-evaluates the tabs even
// when a part ended with no sources (0 or a failure do not generate an Arrival).
static _Atomic unsigned progRev;
static Chegada progFila[ADD_MAX * 2 + ADD_EXTRA_MAX];
static int progN;
static int progLigado, progPublicou, progExtraPublicou;
// WHAT HAS ALREADY BEEN PUBLISHED IN THIS SEARCH, in arrival order (blocker 2.0.3, the
// owner's TCL TV). If the on-screen list is erased while the search is in the air and the
// SAME target is requested again, the search in progress does not repeat the network
// (buscarPedido returns early). Without this, the add-on sources already published
// vanished while the plugin sources that arrived later came in: "28 fontes ... descartadas",
// then "+2 de MegaEmbed (lista com 2)" and the automatic choice picking from 2. Only the UI
// thread touches it here (progDrenar, buscarPedido, progLimpar). Cost: a copy of the sources
// while the search lasts; progLimpar releases it at the end.
static Chegada progPub[ADD_MAX * 2 + ADD_EXTRA_MAX];
static int progPubN;
static Uint32 progInicio;

// The manifest name is for display only: two AIOStreams installations can have the same name
// and different bases/configurations. The stamp is created before any copy for partial
// publication or cache, without storing the URL.
static void fonteAddonCarimbar(Stream *l, int n, int i, const char *base) {
  char chave[FONTEFALHA_CHAVE];
  if (!l || n <= 0 || i < 0 || i >= ADD_MAX || !base || !*base) return;
  fontefalha_addon_chave(base, chave, sizeof chave);
  for (int k = 0; k < n; k++) {
    snprintf(l[k].addonChave, sizeof l[k].addonChave, "%s", chave);
    l[k].addonOrdem = i;
  }
}
// The extra origin does not deliver the repository URL in the callback. For plugins, the
// scraper's stable ID comes in the bingeGroup; quality is not part of the ID.
// Equal IDs in different repositories share this fallback. Other extras without an ID (Plex)
// have no key; never guess from the display name.
static void fonteExtraChave(const Stream *s, char *chave, unsigned n) {
  const char *id, *fim;
  char base[80];
  if (!chave || !n) return;
  chave[0] = 0;
  if (!s || strncmp(s->bingeGroup, "nuvio-plugin|", 13)) return;
  id = s->bingeGroup + 13; fim = strchr(id, '|');
  if (!fim || fim == id || fim - id > 64) return;
  snprintf(base, sizeof base, "plugin:%.*s", (int)(fim - id), id);
  fontefalha_addon_chave(base, chave, n);
}
static void fonteExtraCarimbar(Stream *l, int n, int k) {
  for (int i = 0; l && i < n; i++) {
    if (!l[i].addonChave[0]) fonteExtraChave(&l[i], l[i].addonChave, sizeof l[i].addonChave);
    l[i].addonOrdem = ADD_MAX + k;
  }
}

static void progMarcar(int i, const Stream *a, int n, int estadoNovo) {
  Stream *copia = NULL;
  if (i < 0 || i >= ADD_MAX) return;
  stream_preparar_dica_p2p(a, n);
  if (a && n > 0) {
    copia = malloc(sizeof(Stream) * (size_t)n);
    if (copia) memcpy(copia, a, sizeof(Stream) * (size_t)n);
  }
  atomic_fetch_add(&progRev, 1);
  pthread_mutex_lock(&progTrava);
  progEstado[i] = (unsigned char)estadoNovo;
  if (copia && progN < (int)(sizeof progFila / sizeof *progFila)) {
    progFila[progN].idx = i; progFila[progN].a = copia; progFila[progN].n = n;
    progN++; copia = NULL;
  }
  pthread_mutex_unlock(&progTrava);
  free(copia);
}

// Part `k` of the extra origin (a scraper). Same contract as progMarcar, with the display
// order ADD_MAX + k. `id` identifies the scraper in the tab key ("plugin:<id>", the same as
// the sources'); fallback: the sources' own.
static void progMarcarEx(int k, const char *nome, const char *id, const Stream *a, int n, int estadoNovo) {
  Stream *copia = NULL;
  char chave[FONTEFALHA_CHAVE];
  if (k < 0 || k >= ADD_EXTRA_MAX) return;
  stream_preparar_dica_p2p(a, n);
  if (a && n > 0) {
    copia = malloc(sizeof(Stream) * (size_t)n);
    if (copia) {
      memcpy(copia, a, sizeof(Stream) * (size_t)n);
      fonteExtraCarimbar(copia, n, k);
    }
  }
  chave[0] = 0;
  if (id && *id) {
    char base[80];
    snprintf(base, sizeof base, "plugin:%s", id);
    fontefalha_addon_chave(base, chave, sizeof chave);
  } else if (a && n > 0)
    fonteExtraChave(a, chave, sizeof chave);
  atomic_fetch_add(&progRev, 1);
  pthread_mutex_lock(&progTrava);
  progEstadoEx[k] = (unsigned char)estadoNovo;
  if (nome) snprintf(progNomeEx[k], sizeof progNomeEx[k], "%s", nome);
  if (chave[0]) snprintf(progChaveEx[k], sizeof progChaveEx[k], "%s", chave);
  if (copia && progN < (int)(sizeof progFila / sizeof *progFila)) {
    progFila[progN].idx = ADD_MAX + k; progFila[progN].a = copia; progFila[progN].n = n;
    progN++; copia = NULL;
  }
  pthread_mutex_unlock(&progTrava);
  free(copia);
}

static void progMarcarSessao(uint64_t sessao, int i, const Stream *a, int n, int estadoNovo) {
  if (!nv_perfil_sessao_travar(sessao)) return;
  progMarcar(i, a, n, estadoNovo);
  nv_perfil_sessao_destravar();
}

static void progLimpar(void) {
  int q;
  pthread_mutex_lock(&progTrava);
  for (q = 0; q < progN; q++) free(progFila[q].a);
  progN = 0;
  memset(progEstado, 0, sizeof progEstado);
  memset(progEstadoEx, 0, sizeof progEstadoEx);
  memset(progChaveEx, 0, sizeof progChaveEx);
  pthread_mutex_unlock(&progTrava);
  for (q = 0; q < progPubN; q++) free(progPub[q].a);
  progPubN = 0;
}

void addons_capturar_escopo(FontecacheEscopo *e) {
  memset(e, 0, sizeof *e);
  e->sessao = nv_perfil_sessao_ler();
  if (!nv_perfil_sessao_travar(e->sessao)) return;
  snprintf(e->conta, sizeof e->conta, "%s", sessao_usuario());
  e->perfil = perfis_ativo();
  e->sessao = nv_perfil_sessao_ler();
  e->addons = versaoLista;
  e->geracao = fontecache_vod_geracao();
  nv_perfil_sessao_destravar();
}

static int escopoAindaAtual(const FontecacheEscopo *e) {
  FontecacheEscopo atual;
  addons_capturar_escopo(&atual);
  return nv_perfil_sessao_atual(e->sessao) && atual.sessao == e->sessao && atual.perfil == e->perfil && atual.addons == e->addons &&
         atual.geracao == e->geracao && !strcmp(atual.conta, e->conta);
}

static int alvoVod(void) {
  return !strcmp(alvoTipo, "movie") || !strcmp(alvoTipo, "series");
}

// The writer takes listaTrava; the pruning takes envio -> lista, never the reverse.
static void listaMudou(void) {
  versaoLista++;
  addons_lista_destravar();
  fontecache_vod_limpar();
  // THE JOURNAL PRUNING DOES NOT COME FROM HERE. "The list changed" is also said by
  // addons_carregar of the PACKAGE (art/addons.txt, the sample list), which at startup runs
  // right AFTER the account has restored its list. Pruning against the sample list erased the
  // pending journal of the account's add-ons on EVERY boot. Pruning lives with whoever removes
  // by the user's choice (addons_definir_lista, addons_esquecer, addons_alternar); what the
  // current list does not know stays held in the send until the account's list comes back.
}

// THE BASE of an add-on from the stored URL (local file or account). The URL points to the
// manifest; the base is that without the suffix, and <base>/catalog/..., <base>/stream/...
// and <base>/manifest.json come from it.
//
// THERE IS ONE RULE, AND IT LIVES HERE. There were three copies of it (local file, account,
// and the "list changed?" comparison), and all three had the same hole: they only recognised
// "/manifest.json" at the EXACT END of the string. Bingecat delivers the URL as
// .../manifest.json?ver=N, with a query string, and the suffix did not match. The "base"
// ended up being the whole URL, and EVERY request became
// .../manifest.json?ver=N/catalog/movie/<id>.json. Its server answers that with the manifest
// itself (HTTP 200, body with "catalogs" and no "metas"), so lerCatalogo read "answered, zero
// items" and the log said "catalogo vazio" for all 21 catalogs, including "Because you
// watched Silo", a catalog that, requested at the right base, returns 12 titles. That is the
// whole of issue #24: it was not a missing parameter, it was the URL.
//
// THE QUERY NOW STAYS (parity with the official Nuvio, see nv_addon_base in addonurl.h):
// Bingecat stays correct because every request is built with nv_addon_url, which puts the
// path BEFORE the query (".../catalog/movie/<id>.json?ver=N", what Nuvio web and Stremio
// request). Measured on the owner's TV: for Bingecat the catalog answers the same with or
// without the query; an add-on that keeps its configuration in the query needs it.
static void baseNormalizada(const char *url, char *dst, size_t tam) {
  nv_addon_base(url, dst, tam);
}

// IS THE SAME ADD-ON ALREADY in addon[0..ate)? (B4) The account, the saved copy and addons.txt
// could bring the same add-on in URL variants, and each copy became a line in the list, a
// manifest, a query. The first one is kept.
static int jaNaLista(const char *url, int ate) {
  char c[NV_ADDON_URL_MAX], ci[NV_ADDON_URL_MAX];
  int i;
  nv_addon_chave(url, c, sizeof c);
  for (i = 0; i < ate; i++) {
    nv_addon_chave(addon[i].base, ci, sizeof ci);
    if (!strcmp(c, ci)) return 1;
  }
  return 0;
}

// Did the request to add-on `i` fit in the buffer? See nv_addon_pedido_coube (addonurl.h).
// --- reading the configuration file ------------------------------------------

// Profile whose account sent the current list; 0 = package or nothing. See addons.h.
// Read by discovery (another thread) and written by the sync: atomic.
static int perfilLista;
void addons_marcar_da_conta(int perfil) {
  __atomic_store_n(&perfilLista, perfil > 0 ? perfil : 0, __ATOMIC_SEQ_CST);
}
int  addons_perfil_da_lista(void) { return __atomic_load_n(&perfilLista, __ATOMIC_SEQ_CST); }

static int carregarSemTrava(const char *dirArte) {
  // The line is name<TAB>url<TAB>columns: the whole URL plus margin for the rest.
  char caminho[600], linha[NV_ADDON_URL_MAX + 256];
  FILE *f;
  addons_marcar_da_conta(0);
  snprintf(caminho, sizeof caminho, "%s/addons.txt", dirArte ? dirArte : ".");
  f = fopen(caminho, "r");
  if (!f) { printf("[addons] sem %s\n", caminho); return 0; }
  addons_lista_travar();
  nAddon = 0;
  while (nAddon < ADD_MAX && fgets(linha, sizeof linha, f)) {
    char *tab = strchr(linha, '\t');
    char *fim;
    // LINE LONGER THAN THE BUFFER: fgets would return the rest of it as if it were another line.
    // It eats the rest and skips the add-on, saying so: half a URL is another URL (addonurl.h).
    if (!strchr(linha, '\n') && !feof(f)) {
      int c, extra = 0;
      while ((c = fgetc(f)) != EOF && c != '\n') extra++;
      if (tab) *tab = 0;
      nv_addon_url_cabe(tab ? linha : "addons.txt", sizeof linha - 1 + (size_t)extra);
      continue;
    }
    // TAB, not "|", as the separator: add-on names really do contain "|" ("AIOStreams | ElfHosted"),
    // and splitting at the first pipe corrupted the URL.
    if (!tab) continue;
    *tab = 0;
    fim = tab + 1 + strlen(tab + 1);
    while (fim > tab + 1 && (fim[-1] == '\n' || fim[-1] == '\r' || fim[-1] == ' ')) *--fim = 0;
    if (linha[0] == '#' || !tab[1]) continue;
    { const char *fimUrl = strchr(tab + 1, '\t');
      size_t lenUrl = fimUrl ? (size_t)(fimUrl - (tab + 1)) : strlen(tab + 1);
      if (!nv_addon_url_cabe(linha, lenUrl)) continue; }
    memset(&addon[nAddon], 0, sizeof addon[nAddon]);
    // Without a capability column, 1 applies, as in the account (see addons_definir_lista):
    // legenda=0 hid the subtitle add-on until the probe, and a probe that failed left it out of
    // the subtitles forever (#552).
    addon[nAddon].fonte = 1;
    addon[nAddon].catalogo = 1;
    addon[nAddon].legenda = 1;
    { char *tab2 = strchr(tab + 1, '\t');
      if (tab2) {
        char *tab3;
        *tab2 = 0;
        tab3 = strchr(tab2 + 1, '\t');
        if (tab3) {
          char *tab4 = strchr(tab3 + 1, '\t');
          *tab3 = 0;
          if (tab4) { *tab4 = 0; addon[nAddon].legenda = atoi(tab4 + 1); }
          addon[nAddon].catalogo = atoi(tab3 + 1);
        }
        addon[nAddon].fonte = atoi(tab2 + 1);
      } }
    // ENABLED. The file has no enabled/disabled column; whoever writes it is saying "use these".
    // This line was missing, and the entry was born with ativo=0 (the vector is static, it is
    // born zeroed): addons_consultar requires `ativo && fonte`, so NO add-on from the file was
    // queried for streams, for subtitles (the buscarLegendas loop), or for catalogs
    // (addons_tem_catalogo). They showed in the list and were useless. It was never reported
    // only because the account list arrives right after and replaces the file's on almost every
    // device; anyone without an account was left with nothing.
    addon[nAddon].ativo = 1;
    snprintf(addon[nAddon].nome, sizeof addon[nAddon].nome, "%s", linha);
    baseNormalizada(tab + 1, addon[nAddon].base, sizeof addon[nAddon].base);
    if (jaNaLista(addon[nAddon].base, nAddon)) continue;
    nAddon++;
  }
  fclose(f);
  listaMudou();
  { int f = 0, k;
    for (k = 0; k < nAddon; k++) f += addon[k].fonte;
    printf("[addons] %d configurados, %d fornecem stream\n", nAddon, f); }
  return nAddon;
}

// Is the list that arrived the SAME as the one already in force?
//
// Without this question, `remontar` was triggered on every sync cycle just because the
// response arrived, and the response arrives every five minutes, identical. The result was a
// complete discovery cycle (Trakt, all the manifests, all the catalogs) every five minutes,
// forever, with the home screen re-settling along with it. It is also what republishes the
// catalog underneath someone who is parked on a title page.
static int listaIgual(const AddonRemoto *nova, int n) {
  int i, k = 0;
  for (i = 0; i < n && k < ADD_MAX; i++) {
    char base[NV_ADDON_URL_MAX];
    if (!nova[i].url[0]) continue;
    baseNormalizada(nova[i].url, base, sizeof base);
    if (jaNaLista(base, k)) continue;   // a duplicata que addons_definir_lista pula
    if (k >= nAddon) return 0;
    if (strcmp(addon[k].base, base)) return 0;
    if (addon[k].ativo != (nova[i].ativo ? 1 : 0)) return 0;
    k++;
  }
  return k == nAddon;
}

static int definirListaSemTrava(const AddonRemoto *nova, int n) {
  int i, aceitos = 0, dup = 0;
  if (!nova || n <= 0) {
    // Empty does not replace. See the comment in the header: an empty response cannot be told
    // apart from a deletion, and the difference between the two is whether the person is left
    // with no sources at all or not.
    printf("[addons] lista da conta veio vazia; mantendo a local (%d)\n", nAddon);
    return 0;
  }
  // NOTHING CHANGED: it does not replace, and it says nothing changed. Replacing would be worse
  // than useless: the loop below zeroes `sondado` and the manifest's `id`, so reapplying an
  // identical list would throw away what the probe had learned and make the account's
  // collections lose the URL of the add-ons until the next read.
  addons_lista_travar();
  if (listaIgual(nova, n)) { addons_lista_destravar(); return 0; }
  for (i = 0; i < n && aceitos < ADD_MAX; i++) {
    // A DISABLED add-on also enters: it appears in the list and can be switched back on here.
    // It just is not queried (see ativoParaConsulta).
    if (!nova[i].url[0]) continue;
    // ZERO THE WHOLE ENTRY, not just the fields the account carries.
    //
    // `id` (the manifest's) is only filled in by the probe, and this loop never touched it: on a
    // second call (and it happens on every sync cycle), the slot inherited the id of the add-on
    // that was BEFORE it in that position, now with a different base. addons_base_por_id then
    // returned the WRONG base for that id, and whoever consults that map is the sources of the
    // account's collections (colecoes.c): the folder opened another add-on's catalog, or none.
    memset(&addon[aceitos], 0, sizeof addon[aceitos]);
    snprintf(addon[aceitos].nome, sizeof addon[aceitos].nome, "%s",
             nova[i].nome[0] ? nova[i].nome : "Addon");
    baseNormalizada(nova[i].url, addon[aceitos].base, sizeof addon[aceitos].base);
    if (jaNaLista(addon[aceitos].base, aceitos)) { dup++; continue; }
    // The account does not say what each add-on supplies; the manifest would, and querying all of
    // them at startup would cost one round-trip per add-on. Assuming it supplies everything causes
    // at most one extra empty query per title; the opposite (assuming it supplies nothing) would
    // hide real sources. Until the manifest answers, it is assumed to supply everything, including
    // SUBTITLES, which used to stay at 0 and contradicted the comment above. The effect of
    // legenda=0 was worse than one extra query: buscarLegendas skips whoever does not declare
    // subtitles, so on a synced account OpenSubtitles was never queried and there were no
    // subtitles at all.
    addon[aceitos].fonte = 1;
    addon[aceitos].catalogo = 1;
    addon[aceitos].legenda = 1;
    addon[aceitos].sondado = 0;
    addon[aceitos].canalLido = 0; addon[aceitos].nCanal = 0; addon[aceitos].mudoSeg = 0;
    addon[aceitos].ativo = nova[i].ativo ? 1 : 0;
    aceitos++;
  }
  if (aceitos == 0) {
    addons_lista_destravar();
    printf("[addons] a conta veio sem addons utilizaveis; mantendo a local\n");
    return 0;
  }
  nAddon = aceitos;
  printf("[addons] %d vindos da conta\n", nAddon);
  { static int avisou; int q, off = 0;
    for (q = 0; q < nAddon; q++) if (!addon[q].ativo) off++;
    if (off && !avisou) {
      avisou = 1;
      printf("[addons] %d desligados na conta: nao consultados\n", off);
    } }
  // SAY WHEN IT WAS CUT. An add-on that disappears without a log line is indistinguishable from
  // an add-on the account does not have.
  { int uteis = 0, q;
    for (q = 0; q < n; q++) if (nova[q].url[0]) uteis++;
    if (dup) printf("[addons] %d repetidos na conta: ficou um de cada\n", dup);
    if (uteis > aceitos + dup)
      printf("[addons] %d da conta ficaram de fora: o app guarda no maximo %d\n",
             uteis - aceitos - dup, ADD_MAX); }
  listaMudou();
  // The account's list IS the user's correct list, so the journal may be pruned against it, and
  // only now, with the list lock already released (pruning takes envio -> lista, never the
  // reverse). An add-on the account no longer has does not receive what was left pending.
  wsenvio_podar();
  return 1;
}

int addons_exportar(AddonRemoto *saida, int max) {
  int i, k = 0;
  for (i = 0; i < nAddon && k < max; i++) {
    snprintf(saida[k].nome, sizeof saida[k].nome, "%s", addon[i].nome);
    snprintf(saida[k].url, sizeof saida[k].url, "%s", addon[i].base);
    saida[k].ativo = addon[i].ativo;
    k++;
  }
  return k;
}

static int listaPos(const AddonRemoto *l, int n, const char *url) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(l[i].url, url)) return i;
  return -1;
}
void addons_diferenca(const AddonRemoto *antes, int na, const AddonRemoto *depois, int nd,
                      int *entraram, int *sairam, int *mudaram) {
  int i, e = 0, s = 0, m = 0, k = 0;
  for (i = 0; i < nd; i++) if (listaPos(antes, na, depois[i].url) < 0) e++;
  for (i = 0; i < na; i++) if (listaPos(depois, nd, antes[i].url) < 0) s++;
  // The ones that remain: enabled/disabled differs, or out of the relative order from before
  // (k is the position of the previous one that remained; moving backwards means reordering).
  for (i = 0; i < nd; i++) {
    int j = listaPos(antes, na, depois[i].url);
    if (j < 0) continue;
    if ((antes[j].ativo ? 1 : 0) != (depois[i].ativo ? 1 : 0) || j < k) m++;
    if (j > k) k = j;
  }
  if (entraram) *entraram = e;
  if (sairam) *sairam = s;
  if (mudaram) *mudaram = m;
}

static void esquecerSemTrava(void) {
  addons_lista_travar();
  memset(addon, 0, sizeof addon);
  nAddon = 0;
  addons_marcar_da_conta(0);
  listaMudou();
  wsenvio_podar();   // empty list: nothing from the journal is left over for whoever logged in later
  printf("[addons] lista esquecida (saiu da conta)\n");
}

int addons_travar_lista(unsigned versao, int perfil) {
  pthread_mutex_lock(&addonTrava);
  if (perfil > 0 && versao == versaoLista && perfil == addons_perfil_da_lista()) return 1;
  pthread_mutex_unlock(&addonTrava);
  return 0;
}
void addons_destravar_lista(void) { pthread_mutex_unlock(&addonTrava); }

int addons_copiar_identidades(AddonIdentidade *saida, int max, unsigned versao, int perfil) {
  int n = -1;
  if (!saida || max < 0 || perfil <= 0) return -1;
  pthread_mutex_lock(&addonTrava);
  if (versao == versaoLista && perfil == addons_perfil_da_lista() && nAddon <= max) {
    n = nAddon;
    for (int i = 0; i < n; i++) {
      snprintf(saida[i].id, sizeof saida[i].id, "%s", addon[i].id);
      snprintf(saida[i].base, sizeof saida[i].base, "%s", addon[i].base);
      saida[i].ativo = addon[i].ativo;
    }
    if (perfil != addons_perfil_da_lista()) n = -1;
  }
  pthread_mutex_unlock(&addonTrava);
  return n;
}

int addons_n(void) { return nAddon; }
// Goes up on each change to the LIST (account, switch on/off, addition, forget). Whoever already
// queried sources with the old list runs the query again when they see it change.
unsigned addons_versao(void) { return versaoLista; }

// The manifest's id ("com.frostview"), or "" while the probe has not read it. It is the prefix of
// this add-on's catalogs' homeCatalogKey, which is why the ghost-row pruning in fileiras.c asks
// for it by this id.
// Preserve the first instance's legacy row settings; further instances use URL keys.
void addons_catalogo_chave(const char *id, const char *base, const char *tipo,
                           const char *catalogo, char *dst, unsigned tam) {
  int matches = 0;
  char instance[32];
  addons_lista_travar();
  for (int i = 0; id && *id && i < nAddon; i++) {
    if (!strcmp(addon[i].base, base)) break;
    if (!strcmp(addon[i].id, id)) matches++;
  }
  addons_lista_destravar();
  if (matches || !id || !*id) {
    nv_addon_chave(base, instance, sizeof instance);
    id = instance;
  }
  snprintf(dst, tam, "%s_%s_%s", id, tipo, catalogo);
}

const char *addons_id_manifesto(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].id : "";
}
// Display name by the manifest's id; "" when no add-on in the list has this id (add-on removed,
// or the probe has not read the manifest yet).
const char *addons_nome_por_id(const char *id) {
  int i;
  if (!id || !id[0]) return "";
  for (i = 0; i < nAddon; i++) if (addon[i].id[0] && !strcmp(addon[i].id, id)) return addon[i].nome;
  return "";
}

const char *addons_base(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].base : "";
}

// Fourth column of addons.txt. Like the stream column, when absent it counts as 1: an old file
// keeps working, it just makes one extra query that may come back empty.
int addons_tem_catalogo(int i) {
  return (i >= 0 && i < nAddon) ? (addon[i].ativo && addon[i].catalogo) : 0;
}
AddEstado addons_estado(void) {
  AddEstado e = atomic_load(&estado);
  if (jfAlvo) {
    Stream *l = NULL;
    int n = 0, r = servidores_fontes_colher(alvoId, &l, &n), i;
    if (r == JF_FONTES_PENDENTE) return ADD_BUSCANDO;
    jfAlvo = 0;
    if (r == JF_FONTES_PRONTO) {
      for (i = 0; i < n; i++) {
        char t[2400];
        snprintf(t, sizeof t, "%s %s", l[i].rotulo, l[i].descricao);
        l[i].badges = badges_detectar(t);
      }
      stream_definir_lista(l, n);
      printf("[addons] %d personal-server source(s)\n", n);
    } else {
      stream_definir_lista(NULL, 0);
      printf("[addons] personal-server sources unavailable\n");
    }
    free(l);
    estado = n ? ADD_PRONTO : ADD_VAZIO;
    return atomic_load(&estado);
  }
  // The responses that have already arrived go to the sheet before anything else (#221).
  progDrenar();
  // Publishes to the UI thread: no drawing observes a partially written list.
  if (fioVivo && atomic_load_explicit(&fioTerminou, memory_order_acquire)) {
    pthread_join(fio, NULL);
    fioVivo = 0;
    // What the thread left in the queue since the last drain.
    progDrenar();
    if (!escopoAindaAtual(&fioEscopo)) {
      // Account/profile/configuration changed while the network was in use. That response no longer
      // belongs to the screen, nor may it recreate the cache after logout.
      free(resultado); resultado = NULL; nResultado = 0;
      estado = ADD_PARADO;
      if (progPublicou && !pendId[0]) stream_invalidar("account or profile changed during the search");
    } else {
      if (alvoVod() && resultadoCacheavel)
        fontecache_vod_guardar(alvoId, alvoTipo, fioBase, &fioEscopo,
                              resultado, nResultado, resultadoQuando);
      // PUBLISHED GRADUALLY: the on-screen list is already the whole list. Replacing it now would reset
      // the sheet's focus, the source being played and the verification in progress, which is exactly
      // what per-add-on publication exists to preserve.
      if (!pendId[0] && !progPublicou) {
        if (alvoVod())
          stream_definir_lista_idade(resultado, nResultado, SDL_GetTicks() - resultadoQuando);
        else stream_definir_lista(resultado, nResultado);
      }
      if (progPublicou)
        printf("[addons] busca %s em %u ms\n", addons_busca_incompleta() ? "parcial encerrada" : "completa",
               (unsigned)(SDL_GetTicks() - progInicio));
    }
    progLigado = 0; progPublicou = 0; progExtraPublicou = 0;
    progLimpar();
    free(resultado); resultado = NULL; nResultado = 0;
    if (pendId[0]) {
      char id[64], tipo[16];
      int renovar = pendRenovar;
      snprintf(id, sizeof id, "%s", pendId);
      snprintf(tipo, sizeof tipo, "%s", pendTipo);
      pendId[0] = 0;
      pendRenovar = 0;
      snprintf(alvoBase, sizeof alvoBase, "%s", pendBase);
      pendBase[0] = 0;
      if (renovar) addons_buscar_renovar(id, tipo);
      else addons_buscar(id, tipo);
      return ADD_BUSCANDO;
    }
    e = atomic_load(&estado);
  }
  // The target is on its way via the prefetch: it is collected when it arrives. If the prefetch gave
  // up or brought nothing, the real search goes out from here, so the request never stays hanging in
  // "buscando" because of a shortcut that did not work out.
  if (adotado && !fioVivo) {
    Stream *l; int n;
    int r = fontecache_pegar(alvoId, alvoTipo, &l, &n);
    if (r == FC_ACERTO) {
      adotado = 0;
      printf("[addons] %s: %d fontes do prefetch\n", alvoId, n);
      stream_definir_lista(l, n);
      free(l);
      estado = n ? ADD_PRONTO : ADD_VAZIO;
      return atomic_load(&estado);
    }
    if (r == FC_NADA) { adotado = 0; dispararBusca(); }
    return ADD_BUSCANDO;
  }
  // Main search idle: it is the pending prefetch's turn, if there is one.
  if (e != ADD_BUSCANDO && !fioVivo) fontecache_avancar();
  if (fioVivo && !atomic_load_explicit(&fioTerminou, memory_order_acquire) && escopoAindaAtual(&fioEscopo))
    return ADD_BUSCANDO;
  return e;
}

// --- publication per add-on (#221) -----------------------------------------------
// On the UI thread. A search response that is no longer the one on screen (a new request in the
// queue, account/profile switched) is thrown away here, without ever reaching the list.
static void progDrenar(void) {
  static Chegada local[ADD_MAX * 2 + ADD_EXTRA_MAX]; // only the UI thread drains
  int q, k;
  if (!progLigado) return;
  pthread_mutex_lock(&progTrava);
  k = progN;
  memcpy(local, progFila, sizeof(Chegada) * (size_t)k);
  progN = 0;
  pthread_mutex_unlock(&progTrava);
  for (q = 0; q < k; q++) {
    if (!pendId[0] && escopoAindaAtual(&fioEscopo)) {
      if (!progPublicou)
        printf("[addons] primeira resposta em %u ms: %s\n",
               (unsigned)(SDL_GetTicks() - progInicio),
               local[q].idx < ADD_MAX ? addon[local[q].idx].nome : local[q].a[0].provedor);
      if (local[q].idx >= ADD_MAX && !progExtraPublicou) {
        progExtraPublicou = 1;
        printf("[plugins] primeira fonte de plugin em %u ms: %s\n",
               (unsigned)(SDL_GetTicks() - progInicio), local[q].a[0].provedor);
      }
      stream_lista_acrescentar(local[q].a, local[q].n, local[q].idx);
      progPublicou = 1;
      if (progPubN < (int)(sizeof progPub / sizeof *progPub)) {
        progPub[progPubN++] = local[q];
        continue;
      }
    }
    free(local[q].a);
  }
}

// The on-screen list is no longer this search's (erased in the middle: target change undone,
// "episode changed"), and the same target was requested again: it becomes this search's again,
// with everything that has already arrived, add-on and plugin together, in the order they arrived,
// and the rest keeps coming in gradually.
static void progRepublicar(void) {
  int q, k = 0;
  stream_definir_lista(NULL, 0);
  for (q = 0; q < progPubN; q++) {
    stream_lista_acrescentar(progPub[q].a, progPub[q].n, progPub[q].idx);
    k += progPub[q].n;
  }
  printf("[addons] %s: lista apagada com a busca no ar; %d fonte(s) ja recebida(s) de volta\n",
         alvoId, k);
  fflush(stdout);
}

void addons_drenar(void) { progDrenar(); }

int addons_busca_parcial(void) {
  return fioVivo && progLigado && atomic_load(&estado) == ADD_BUSCANDO;
}

unsigned addons_parcial_rev(void) { return atomic_load(&progRev); }

unsigned addons_busca_ms(void) {
  return addons_busca_parcial() ? SDL_GetTicks() - progInicio : 0;
}

static void juntarNome(char *nomes, unsigned tam, size_t *usado, int k, const char *nome) {
  if (nomes && tam && *usado + 1 < tam) {
    int w = snprintf(nomes + *usado, tam - *usado, "%s%s", k ? ", " : "", nome);
    if (w > 0) *usado += (size_t)w;
    if (*usado >= tam) *usado = tam - 1;
  }
}

int addons_faltam_tipo(char *nomes, unsigned tam, int *plugins) {
  int i, k = 0, p = 0;
  size_t usado = 0;
  if (nomes && tam) nomes[0] = 0;
  if (plugins) *plugins = 0;
  if (!addons_busca_parcial()) return 0;
  pthread_mutex_lock(&progTrava);
  for (i = 0; i < nAddon && i < ADD_MAX; i++) {
    if (progEstado[i] != 1) continue;
    juntarNome(nomes, tam, &usado, k, addon[i].nome);
    k++;
  }
  // The plugins after the add-ons, as in the sheet.
  for (i = 0; i < ADD_EXTRA_MAX; i++) {
    if (progEstadoEx[i] != 1) continue;
    juntarNome(nomes, tam, &usado, k, progNomeEx[i]);
    k++; p++;
  }
  pthread_mutex_unlock(&progTrava);
  if (plugins) *plugins = p;
  return k;
}

int addons_faltam(char *nomes, unsigned tam) { return addons_faltam_tipo(nomes, tam, NULL); }

// WHO NO LONGER HOLDS THE AUTOMATIC DECISION (#202, addonstats.h). The wait in Settings ("Espera
// pelos add-ons") counts as the limit of "slow": an add-on that, on this TV, goes past it in most
// searches almost never arrives in time, and waiting for it only spends the whole deadline. 0 =
// nobody is ignored (Instant; "Todos os add-ons" is the person asking to wait).
// It is still queried and, when it responds, enters the list as usual.
static unsigned espDecisaoMs;
void addons_definir_espera_decisao(int ms) { espDecisaoMs = ms > 0 ? (unsigned)ms : 0; }
static int naoSegura(const char *nome) {
  return nome && nome[0] && addonstats_ignoravel(nome, espDecisaoMs);
}

int addons_faltam_decisivos(void) {
  int i, k = 0;
  if (!addons_busca_parcial()) return 0;
  pthread_mutex_lock(&progTrava);
  for (i = 0; i < nAddon && i < ADD_MAX; i++)
    if (progEstado[i] == 1 && !naoSegura(chaveEstatisticaAddon(i))) k++;
  for (i = 0; i < ADD_EXTRA_MAX; i++)
    if (progEstadoEx[i] == 1 && !naoSegura(chaveEstatisticaPlugin(progNomeEx[i]))) k++;
  pthread_mutex_unlock(&progTrava);
  return k;
}

// What the player's island says about the wait (inicio.h): the first one the decision is still
// waiting for, and the first one that gave up in this search.
void addons_inicio_info(AddonsInicioInfo *o) {
  int i;
  memset(o, 0, sizeof *o);
  if (!addons_busca_parcial()) return;
  pthread_mutex_lock(&progTrava);
  for (i = 0; i < nAddon && i < ADD_MAX; i++) {
    if (progEstado[i] == 1 && !naoSegura(chaveEstatisticaAddon(i))) {
      if (!o->pendentes++) {
        snprintf(o->pendente, sizeof o->pendente, "%s", addon[i].nome);
        o->pendenteMudo = addonstats_mudo_seguidas(chaveEstatisticaAddon(i)) > 0;
      }
    } else if (progEstado[i] == 3 && !o->semResposta++)
      snprintf(o->semRespostaNome, sizeof o->semRespostaNome, "%s", addon[i].nome);
  }
  for (i = 0; i < ADD_EXTRA_MAX; i++) {
    if (progEstadoEx[i] == 1 && !naoSegura(chaveEstatisticaPlugin(progNomeEx[i]))) {
      if (!o->pendentes++) {
        snprintf(o->pendente, sizeof o->pendente, "%s", progNomeEx[i]);
        o->pendenteMudo = addonstats_mudo_seguidas(chaveEstatisticaPlugin(progNomeEx[i])) > 0;
      }
    } else if (progEstadoEx[i] == 3 && !o->semResposta++)
      snprintf(o->semRespostaNome, sizeof o->semRespostaNome, "%s", progNomeEx[i]);
  }
  pthread_mutex_unlock(&progTrava);
}

int addons_pendente_antes(int idx) {
  int i, r = 0;
  if (!addons_busca_parcial()) return 0;
  pthread_mutex_lock(&progTrava);
  for (i = 0; i < idx && i < nAddon && i < ADD_MAX; i++)
    if (progEstado[i] == 1 && !naoSegura(chaveEstatisticaAddon(i))) { r = 1; break; }
  for (i = 0; !r && i < idx - ADD_MAX && i < ADD_EXTRA_MAX; i++)
    if (progEstadoEx[i] == 1 && !naoSegura(chaveEstatisticaPlugin(progNomeEx[i]))) r = 1;
  pthread_mutex_unlock(&progTrava);
  return r;
}

int addons_pendente_nome(const char *nome) {
  int i, r = 0;
  if (!nome || !*nome || !addons_busca_parcial()) return 0;
  pthread_mutex_lock(&progTrava);
  for (i = 0; i < nAddon && i < ADD_MAX; i++)
    if (progEstado[i] == 1 && !strcasecmp(addon[i].nome, nome)) { r = 1; break; }
  for (i = 0; !r && i < ADD_EXTRA_MAX; i++)
    if (progEstadoEx[i] == 1 && !strcasecmp(progNomeEx[i], nome)) r = 1;
  pthread_mutex_unlock(&progTrava);
  return r;
}

// THE BEST GROUP (fonteregra.h, #202) that any add-on/plugin that has not yet responded can still
// bring: the smallest `f(nome, plugin)` >= 0 among the pending ones; 99 when no pending one can
// change the choice.
int addons_pendente_grupo_min(int (*f)(const char *nome, int plugin, void *u), void *u) {
  int i, m = 99;
  if (!f || !addons_busca_parcial()) return m;
  pthread_mutex_lock(&progTrava);
  for (i = 0; i < nAddon && i < ADD_MAX; i++)
    if (progEstado[i] == 1 && !naoSegura(chaveEstatisticaAddon(i))) { int g = f(addon[i].nome, 0, u); if (g >= 0 && g < m) m = g; }
  for (i = 0; i < ADD_EXTRA_MAX; i++)
    if (progEstadoEx[i] == 1 && !naoSegura(chaveEstatisticaPlugin(progNomeEx[i]))) { int g = f(progNomeEx[i], 1, u); if (g >= 0 && g < m) m = g; }
  pthread_mutex_unlock(&progTrava);
  return m;
}

static int abaEstado(unsigned char est) {
  if (est == 1) return ADDON_ABA_BUSCANDO;
  if (est == 3) return ADDON_ABA_FALHOU;
  return ADDON_ABA_PRONTO;
}

int addons_parcial_abas(AddonAba *out, int max) {
  int i, k = 0;
  if (!out || max <= 0) return 0;
  if (!addons_busca_parcial()) return 0;
  pthread_mutex_lock(&progTrava);
  for (i = 0; i < nAddon && i < ADD_MAX && k < max; i++) {
    if (!progEstado[i]) continue;
    snprintf(out[k].nome, sizeof out[k].nome, "%s", addon[i].nome);
    fontefalha_addon_chave(addon[i].base, out[k].chave, sizeof out[k].chave);
    out[k].ordem = i;
    out[k].estado = abaEstado(progEstado[i]);
    k++;
  }
  for (i = 0; i < ADD_EXTRA_MAX && k < max; i++) {
    if (!progEstadoEx[i]) continue;
    snprintf(out[k].nome, sizeof out[k].nome, "%s", progNomeEx[i]);
    snprintf(out[k].chave, sizeof out[k].chave, "%s", progChaveEx[i]);
    out[k].ordem = ADD_MAX + i;
    out[k].estado = abaEstado(progEstadoEx[i]);
    k++;
  }
  pthread_mutex_unlock(&progTrava);
  return k;
}

int addons_ocupado(void) {
  return fioVivo || adotado || atomic_load(&estado) == ADD_BUSCANDO;
}

// --- tolerant JSON reading ---------------------------------------------------------
// A full parser does not pay off here: the format is known and shallow, and what matters is never
// hanging on a missing field. Each function returns what it found or nothing, and the caller decides.

static const char *pulaEspaco(const char *p) {
  while (*p && (unsigned char)*p <= ' ') p++;
  return p;
}

// Copies the textual value of "chave" inside the object that starts at `obj`, respecting escapes.
// Returns 1 if it found it.
static int campoTexto(const char *obj, const char *fimObj, const char *chave,
                      char *dst, size_t tam) {
  char busca[48];
  const char *p;
  size_t k = 0;
  snprintf(busca, sizeof busca, "\"%s\"", chave);
  p = strstr(obj, busca);
  if (!p || p >= fimObj) return 0;
  p = pulaEspaco(p + strlen(busca));
  if (*p != ':') return 0;
  p = pulaEspaco(p + 1);
  if (*p != '"') return 0;
  p++;
  while (*p && *p != '"' && k + 1 < tam) {
    if (*p == '\\' && p[1]) {
      p++;
      // \u..... becomes "?" on purpose: the names come full of emoji and the text is only for display.
      // Decoding UTF-16 here would be work with no return.
      if (*p == 'u') { p += 5; dst[k++] = ' '; continue; }
      if (*p == 'n' || *p == 't' || *p == 'r') { p++; dst[k++] = ' '; continue; }
    }
    dst[k++] = *p++;
  }
  dst[k] = 0;
  return k > 0;
}

// Finds the end of the JSON object that starts at `p` (which points to '{').
static const char *fimObjeto(const char *p) {
  int prof = 0, texto = 0;
  for (; *p; p++) {
    if (texto) { if (*p == '\\') p++; else if (*p == '"') texto = 0; continue; }
    if (*p == '"') texto = 1;
    else if (*p == '{') prof++;
    else if (*p == '}' && --prof == 0) return p + 1;
  }
  return p;
}

// --- legendas ---------------------------------------------------------------

static Legenda legs[LEG_MAX];
static int nLegs;
static pthread_t fioLeg;
static int fioLegVivo, fioLegCriado, legParar;
static char legId[64], legTipo[16];
static unsigned legGeracao;
static uint64_t legSessao;
// Stremio extras of the file being played (#201). They are valid only for `id`: the next title does
// not inherit the name or the hash of the previous one.
typedef struct {
  char id[64];
  char arquivo[256];
  unsigned long long tamanho;
  char hash[20];
  char video[4096];
  int exigeCab;
} LegExtras;
static LegExtras legExt;
// A search with extras adds its results to the previous list when it finishes.
static int legManter;
// Hash already measured, so the same source does not go to the CDN again on every search.
static char hashDeUrl[4096], hashMedido[20];
static unsigned long long hashTam;
static pthread_mutex_t legTrava = PTHREAD_MUTEX_INITIALIZER;

int addons_n_legendas(void) {
  int n;
  pthread_mutex_lock(&legTrava); n = nLegs; pthread_mutex_unlock(&legTrava);
  return n;
}
int addons_legendas_prontas(void) {
  int r;
  pthread_mutex_lock(&legTrava); r = !fioLegVivo && legId[0]; pthread_mutex_unlock(&legTrava);
  return r;
}
// Tizen 4/5's manual ELF loader cannot initialize compiler TLS.
static pthread_key_t legCopiaChave;
static pthread_once_t legCopiaUmaVez = PTHREAD_ONCE_INIT;
static int legCopiaPronta;
static void iniciarLegCopia(void) {
  legCopiaPronta = pthread_key_create(&legCopiaChave, free) == 0;
}
const Legenda *addons_legenda(int i) {
  pthread_once(&legCopiaUmaVez, iniciarLegCopia);
  if (!legCopiaPronta) return NULL;
  Legenda *copia = pthread_getspecific(legCopiaChave);
  if (!copia) {
    copia = malloc(sizeof *copia);
    if (!copia) return NULL;
    if (pthread_setspecific(legCopiaChave, copia)) { free(copia); return NULL; }
  }
  const Legenda *r = NULL;
  pthread_mutex_lock(&legTrava);
  if (i >= 0 && i < nLegs) { *copia = legs[i]; r = copia; }
  pthread_mutex_unlock(&legTrava);
  return r;
}

int addons_legendas_copiar(Legenda *dst, int max, unsigned *geracao, int *prontas) {
  int n, i;
  pthread_mutex_lock(&legTrava);
  n = nLegs < max ? nLegs : max;
  if (n < 0) n = 0;
  for (i = 0; i < n; i++) dst[i] = legs[i];
  if (geracao) *geracao = legGeracao;
  if (prontas) *prontas = !fioLegVivo && legId[0];
  pthread_mutex_unlock(&legTrava);
  return n;
}

#ifdef NV_SHOT_HOOKS
// Captures (tests/legendas_shot.c): a subtitle list without network.
void addons_shot_legendas(const Legenda *v, int n) {
  pthread_mutex_lock(&legTrava);
  if (n > LEG_MAX) n = LEG_MAX;
  if (n < 0) n = 0;
  memcpy(legs, v, (size_t)n * sizeof *v);
  nLegs = n;
  legGeracao++;
  pthread_mutex_unlock(&legTrava);
}
#endif

// Language groups of the subtitle search, IN THE ORDER they appear.
//
// WHAT WAS HERE: two hard-coded lists ("pob","pt-br",... and "eng","en",...) with the comment
// "o usuario pediu explicitamente estes dois grupos" ("the user explicitly asked for these two
// groups"). Every subtitle in another language was discarded without warning: whoever installs
// the package and speaks Spanish opened the player and found no subtitles at all.
//
// NOW: the groups come from the preference (this TV's Settings, otherwise the account), and
// ENGLISH comes last when there is a preference. With no preference (including "Todas" on this
// TV), the list accepts any language up to LEG_MAX. With chosen languages, English stays as a
// fallback for whoever cannot find their own.
static int gruposIdioma(const char *g[3]) {
  const char *a = ling_legenda(), *b = ling_legenda2();
  int n = 0;
  // Empty preferences include the explicit local "All" choice. One
  // unfiltered group must keep every language, rather than only English.
  if (!a[0] && !b[0]) { g[0] = ""; return 1; }
  if (a[0] && strcasecmp(a, "none")) g[n++] = a;
  if (b[0] && strcasecmp(b, "none") && !(n && ling_casa(b, a))) g[n++] = b;
  { int i, tem = 0;
    for (i = 0; i < n; i++) if (ling_casa("en", g[i])) tem = 1;
    if (!tem) g[n++] = "en"; }
  return n;
}


static int pedidoMudou(unsigned geracao) {
  int mudou;
  pthread_mutex_lock(&legTrava);
  mudou = legParar || geracao != legGeracao;
  pthread_mutex_unlock(&legTrava);
  return mudou;
}

static void episodioPedido(const char *id, int *temporada, int *episodio) {
  // idbase_episodio, and not the cut at the first ':': "kitsu:41370:5" read season 41370 and
  // filtered out every source (idbase.h).
  idbase_episodio(id, temporada, episodio);
  // Kitsu id:E does not state a season; zero there does not mean special. The explicit zero of
  // id:T:E must filter the right special.
  if (id && !idbase_e_imdb(id)) {
    const char *p = id + idbase_len(id);
    int t, e;
    if (*p == ':' && sscanf(p + 1, "%d:%d", &t, &e) == 1) *temporada = -1;
  }
}

static int episodioCorreto(const char *obj, const char *fim, int temporada, int episodio) {
  int t, e;
  if (temporada < 0 || episodio <= 0) return 1;
  t = (int)js_num(obj, fim, "season", -1);
  e = (int)js_num(obj, fim, "episode", -1);
  // Some old add-ons do not return the fields. When they do, they are a guarantee: never show T2E3 in
  // a search for T2E4.
  if ((t >= 0 && t != temporada) || (e >= 0 && e != episodio)) return 0;
  if (t >= 0 || e >= 0) return 1;
  // Some add-ons omit season/episode but return the episode in the file name. Before, we accepted
  // S02E03 in a search for T2E4 and then fabricated the label T2E4 from the request, hiding the error.
  // If the name carries a verifiable identity, it has to match; a name without a marker is still accepted.
  { char nome[160] = "", baixo[160]; size_t i;
    if (!js_texto(obj, fim, "subtitleFileName", nome, sizeof nome))
      js_texto(obj, fim, "movieReleaseName", nome, sizeof nome);
    for (i = 0; nome[i] && i + 1 < sizeof baixo; i++)
      baixo[i] = (char)tolower((unsigned char)nome[i]);
    baixo[i] = 0;
    for (i = 0; baixo[i]; i++) {
      int nt = -1, ne = -1;
      if (sscanf(baixo + i, "s%2de%2d", &nt, &ne) == 2 ||
          sscanf(baixo + i, "%2dx%2d", &nt, &ne) == 2)
        return nt == temporada && ne == episodio;
    }
  }
  return 1;
}

// A per-add-on bucket, before the sheet's cap. The first add-on can respond with hundreds of subtitles;
// that does not give it all 12 places nor stop the following ones from being queried (#158).
typedef struct {
  Legenda itens[LEG_MAX];
  unsigned char grupo[LEG_MAX];
  int n;
  int comExtras;   // Casa (2026-12-14): this answer came from the request WITH extras (the add-on knew the file)
} LegLote;

static int arrayDeLegendas(const char *corpo) {
  const char *p;
  if (!corpo) return 0;
  for (p = corpo; *p; p++) {
    const char *fim, *valor;
    if (*p != '"') continue;
    for (fim = p + 1; *fim && *fim != '"'; fim++)
      if (*fim == '\\' && fim[1]) fim++;
    if (!*fim) return 0;
    valor = pulaEspaco(fim + 1);
    if (fim - p == 10 && !strncmp(p + 1, "subtitles", 9) && *valor == ':')
      return *pulaEspaco(valor + 1) == '[';
    p = fim;
  }
  return 0;
}

static int legendaRepetida(const Legenda *v, int n, const Legenda *l) {
  int i;
  for (i = 0; i < n; i++)
    if (!strcmp(v[i].url, l->url) ||
        (l->id[0] && v[i].addonIndice == l->addonIndice && !strcmp(v[i].id, l->id))) return 1;
  return 0;
}

static int distribuirLegendas(const LegLote *lotes, int nLotes, int nGrupos,
                              Legenda *saida) {
  int gi, n = 0;
  for (gi = 0; gi < nGrupos; gi++) {
    static int prox[ADD_MAX]; // publicacao serializada por B->m
    int noGrupo = 0, avancou = 1;
    memset(prox, 0, sizeof prox);
    int teto = LEG_MAX / nGrupos;
    // One result per provider roughly, within each language. It keeps the main -> secondary -> English
    // order and fills vacant places with whoever still has candidates when an add-on responded empty or failed.
    while (noGrupo < teto && avancou) {
      int i;
      avancou = 0;
      for (i = 0; i < nLotes && noGrupo < teto; i++) {
        while (prox[i] < lotes[i].n && lotes[i].grupo[prox[i]] != gi) prox[i]++;
        if (prox[i] >= lotes[i].n) continue;
        const Legenda *l = &lotes[i].itens[prox[i]++];
        avancou = 1;
        if (legendaRepetida(saida, n, l)) continue;
        saida[n++] = *l;
        noGrupo++;
      }
    }
  }
  return n;
}

// PARALLEL SUBTITLE SEARCH (automatic subtitles, 04/10).
//
// It was SERIAL: one add-on at a time, 25 s cap each, and the list only appeared to the rest of the app
// when the LAST one finished. A slow add-on held the automatic subtitle (addons_legendas_prontas) and the
// sheet for up to 75 s, and in the TV log the three add-ons responded one after another (0.5 + 0.4 + 0.6 s).
// Now each add-on has its own thread, the cap is LEG_TETO_S, and the list is PUBLISHED on each response
// (the sheet gains lines live); "prontas" only when all have returned.
//
// 30 s, not 8 (#202, "the add-on Subtitlesync.stream nao esta carregando"). The Nuvio web gives each
// subtitle add-on 20 s (subtitleRepository, PER_ADDON_TIMEOUT_MS) and Stremio waits longer. Subtitle Sync
// aligns the subtitle to the video BEFORE responding, and documents "usually a few seconds, at most about
// 25" the first time for each video (faq.wait in subtitlesync.stream/web/i18n.mjs): with 8 s it was cut
// off whenever the video was new. Because the list goes out on each response, the long deadline only
// weighs on "prontas", and the automatic subtitle decides by itself at FX_AUTO_FIM_MS (faixas.c).
#define LEG_TETO_S 30

typedef struct {
  LegLote *lotes;          // um por addon
  int nLotes, nGrupos;
  int proximo;            // fila dos trabalhadores: proximo addon a consultar
  int consultados;        // for the "concluida" log line
  int manter;              // extras: merged only at the end, preserving indices
  char extras[1200];       // segmento legextras_segmento; "" = sem extras
  const char *grupos[3];
  char gruposTexto[3][16];
  char id[64], tipo[16];
  int temporada, episodio;
  unsigned geracao;
  uint64_t sessao;
  AddonPedido *origens;
  pthread_mutex_t m;       // guarda lotes
} LegBusca;

typedef struct { LegBusca *B; int i; } LegFio;

static void publicarLegendas(LegBusca *B, int final) {
  Legenda *achadas;
  int n;
  unsigned char comExtras[ADD_MAX];
  if (B->manter && !final) return;
  achadas = calloc(LEG_MAX, sizeof *achadas);
  if (!achadas) return;
  memset(comExtras, 0, sizeof comExtras);
  pthread_mutex_lock(&B->m);
  n = distribuirLegendas(B->lotes, B->nLotes, B->nGrupos, achadas);
  { int a; for (a = 0; a < B->nLotes && a < ADD_MAX; a++) comExtras[a] = B->lotes[a].comExtras && B->lotes[a].n > 0; }
  pthread_mutex_unlock(&B->m);
  int atual = nv_perfil_sessao_travar(B->sessao);
  pthread_mutex_lock(&legTrava);
  if (atual && !legParar && B->geracao == legGeracao) {
    if (B->manter) {
      int i, antes = nLegs, trocadas = 0;
      static unsigned char usada[LEG_MAX];   // serialized by legTrava
      memset(usada, 0, sizeof usada);
      // Mantem ordem e indices atuais: a escolha ativa continua na mesma entrada.
      // Casa (2026-12-14), Legacy issue 1096: an add-on that now answered knowing the file (Subtitle Sync: synced
      // versions) used to have its new entries appended AFTER its first, blind answer, so the menu opened on
      // "not synced" lines and the automatic pick took one of those. Its new entry now takes the PLACE of one of
      // its old entries in the same language: no index moves (the player addresses this list by index), the
      // language of each line stays, and the informed answer wins. What has no old place is appended as before;
      // an add-on that answered without extras (or with nothing) keeps everything it had.
      for (i = 0; i < n; i++) {
        const Legenda *l = &achadas[i];
        int j, lugar = -1;
        // An entry the informed answer repeats keeps its place: it is not a seat for another new entry.
        { int rep = 0;
          for (j = 0; j < nLegs; j++)
            if (!strcmp(legs[j].url, l->url) ||
                (l->id[0] && legs[j].addonIndice == l->addonIndice && !strcmp(legs[j].id, l->id))) { if (j < antes) usada[j] = 1; rep = 1; }
          if (rep) continue; }
        if (l->addonIndice >= 0 && l->addonIndice < ADD_MAX && comExtras[l->addonIndice])
          for (j = 0; j < antes; j++)
            if (!usada[j] && legs[j].addonIndice == l->addonIndice && !strcmp(legs[j].idioma, l->idioma)) { lugar = j; break; }
        if (lugar >= 0) { legs[lugar] = *l; usada[lugar] = 1; trocadas++; }
        else if (nLegs < LEG_MAX) legs[nLegs++] = *l;
      }
      if (trocadas) printf("[legendas] com extras: %d entrada(s) tomaram o lugar das sem extras\n", trocadas);
    } else {
      memcpy(legs, achadas, sizeof legs);
      nLegs = n;
    }
  }
  pthread_mutex_unlock(&legTrava);
  if (atual) nv_perfil_sessao_destravar();
  free(achadas);
}

static void *buscarUmAddon(void *u) {
  LegFio *F = u;
  LegBusca *B = F->B;
  AddonPedido copia;
  const AddonPedido *origem;
  if (B->origens) origem = &B->origens[F->i];
  else { pthread_mutex_lock(&addonTrava); copiarPedido(F->i, &copia); pthread_mutex_unlock(&addonTrava); origem = &copia; }
  int i = F->i, array = 0, recebidas = 0, gi, comExtras = 0, recuou = 0, cortadas = 0;
  char url[NV_ADDON_PEDIDO_MAX], *corpo = NULL;
  const char *p, *q;
  RedeMedida medida = {0};
  LegLote *lote = calloc(1, sizeof *lote);
  if (!lote) return NULL;
  if ((!nv_perfil_sessao_atual(B->sessao) || pedidoMudou(B->geracao)) || !origem->ativo) { free(lote); return NULL; }
  // With extras (#201) when there are any; the old format remains the request for whoever does not know
  // the file. The protocol says extras are optional, but an add-on that answers 4xx/5xx to the path with
  // extras gets the old request right after: a generic subtitle is better than none.
  if (B->extras[0] && legextras_url(url, sizeof url, origem->base, B->tipo, B->id, B->extras)) {
    comExtras = 1;
    corpo = rede_baixar_medido_controle(url, LEG_TETO_S, NULL, NULL, &medida);
    if ((!nv_perfil_sessao_atual(B->sessao) || pedidoMudou(B->geracao))) { free(corpo); free(lote); return NULL; }
    if (medida.status >= 400) { free(corpo); corpo = NULL; recuou = 1; }
  }
  if (!comExtras || recuou) {
    memset(&medida, 0, sizeof medida);
    corpo = nv_addon_pedido_coube(origem->nome, legextras_url(url, sizeof url, origem->base, B->tipo, B->id, NULL)
                             ? (int)strlen(url) : (int)sizeof url, sizeof url)
            ? rede_baixar_medido_controle(url, LEG_TETO_S, NULL, NULL, &medida) : NULL;
  }
  if ((!nv_perfil_sessao_atual(B->sessao) || pedidoMudou(B->geracao))) { free(corpo); free(lote); return NULL; }
  p = js_array(corpo, NULL, "subtitles");
  // js_array also returns NULL for []: the diagnosis has to distinguish an empty array from a response
  // without the expected resource.
  array = arrayDeLegendas(corpo);
  for (q = p; q;) {
    const char *f = js_fim(q);
    if (!f || f <= q) break;
    { char id[256] = "";
      js_texto(q, f, "id", id, sizeof id);
      if (!strncmp(id, "error.", 6)) {
        // id/lang podem repetir URL autenticada, configuracao ou quebras de linha.
        printf("[legendas] addon avisou: erro na resposta de legendas\n");
      } else recebidas++;
    }
    q = js_prox(f);
  }
  for (gi = 0; gi < B->nGrupos; gi++) {
    int noGrupo = 0, teto = LEG_MAX / B->nGrupos;
    for (q = p; q && noGrupo < teto;) {
      const char *f = js_fim(q);
      char l[64] = "", cod[16], nome[120] = "", link[2048], id[256] = "";
      Legenda *d = &lote->itens[lote->n];
      if (!f || f <= q) break;
      js_texto(q, f, "id", id, sizeof id);
      // Subtitle Sync serves explanatory SRTs as notice-* entries, not dialogue.
      if (!strncmp(id, "error.", 6) || !strncmp(id, "notice-", 7)) { q = js_prox(f); continue; }
      if (*q == '{' && episodioCorreto(q, f, B->temporada, B->episodio) &&
          (js_texto(q, f, "lang", l, sizeof l) ||
           js_texto(q, f, "language", l, sizeof l))) {
        // "PORTUGUESE" / "Portuguese (Brazil)" / "por" / "pt-BR" become one single code; before, the name went in
        // cut to 8 bytes ("PORTUGU") and did not match the preference.
        ling_normalizar(l, cod, sizeof cod);
        // Link read into a buffer LARGER than the field: what does not fit in d->url is discarded and counted,
        // instead of becoming a cut link that only fails when it is downloaded.
        if (ling_casa(cod, B->grupos[gi]) && js_texto(q, f, "url", link, sizeof link) &&
            !(strlen(link) >= sizeof d->url && ++cortadas)) {
          snprintf(d->url, sizeof d->url, "%s", link);
          snprintf(d->id, sizeof d->id, "%s", id);
          d->addonIndice = i;
          if (legendaRepetida(lote->itens, lote->n, d)) { q = js_prox(f); continue; }
          js_texto(q, f, "subtitleFileName", nome, sizeof nome);
          if (!nome[0]) js_texto(q, f, "movieReleaseName", nome, sizeof nome);
          if (!nome[0]) js_texto(q, f, "filename", nome, sizeof nome);
          if (!nome[0]) js_texto(q, f, "fileName", nome, sizeof nome);
          if (!nome[0]) js_texto(q, f, "name", nome, sizeof nome);
          if (!nome[0]) js_texto(q, f, "title", nome, sizeof nome);
          if (!nome[0]) js_texto(q, f, "release", nome, sizeof nome);
          if (!nome[0]) {
            const char *host = strstr(link, "://");
            const char *path = host ? host + 3 : link;
            const char *end = path + strcspn(path, "?#"), *last = end;
            while (last > path && last[-1] != '/') last--;
            if (last > path) snprintf(nome, sizeof nome, "%.*s", (int)(end - last), last);
          }
          snprintf(d->idioma, sizeof d->idioma, "%s", cod);
          snprintf(d->provedor, sizeof d->provedor, "%s", origem->nome);
          snprintf(d->arquivo, sizeof d->arquivo, "%s", nome);
          if (B->temporada >= 0 && B->episodio > 0)
            snprintf(d->rotulo, sizeof d->rotulo, i18n("T%dE%d  \xc2\xb7  %s%s%.22s"),
                     B->temporada, B->episodio, i18n(ling_nome(cod)), nome[0] ? "  \xc2\xb7  " : "", nome);
          else
            snprintf(d->rotulo, sizeof d->rotulo, "%s%s%.36s",
                     i18n(ling_nome(cod)), nome[0] ? "  \xc2\xb7  " : "", nome);
          // Stremio labels carry sync status and release details for providers
          // that omit subtitleFileName. Keep them separate from release matching.
          js_texto(q, f, "label", nome, sizeof nome);
          if (nome[0]) snprintf(d->rotulo, sizeof d->rotulo, "%s", nome);
          lote->grupo[lote->n++] = (unsigned char)gi;
          noGrupo++;
        }
      }
      q = js_prox(f);
    }
  }
  // Only public measurements and enumerations. Do not log the URL, the title's id, the body, the file name,
  // the configured name or the headers.
  printf("[addon-recurso] addon=%d resource=subtitles tipo=%s http=%d bytes=%ld ms=%lu array=%d recebidas=%d candidatas=%d extras=%d%s cortadas=%d\n",
         i + 1, !strcmp(B->tipo, "movie") ? "movie" : !strcmp(B->tipo, "series") ? "series" : "outro",
         medida.status, medida.bytes, medida.ms, array, recebidas, lote->n,
         comExtras && !recuou, recuou ? " (recusou extras: pedido antigo)" : "", cortadas);
  // THE SAME LINE AS THE SOURCES, with the name (#202). "addon=3" did not say which one was Subtitle Sync
  // in a user's log, and "[legendas] concluida: 3" did not separate "responded empty" from "exceeded the
  // deadline". The add-on's name already goes in the sources' log ("[addons] X: N fontes"); URL, id and body
  // stay out (an error body can repeat the configuration, see tests/addons_legendas.sh). The libcurl text
  // only says the kind of failure and the host.
  { const char *erro = medida.status ? "" : rede_ultimo_erro();
    printf("[legendas] %s: %d legendas, %d no idioma (HTTP %d, %ld bytes, %lu ms)%s%s%s\n",
           origem->nome, recebidas, lote->n, medida.status, medida.bytes, medida.ms,
           comExtras && !recuou ? ", com extras" : "",
           erro && erro[0] ? ": " : "", erro ? erro : ""); }
  fflush(stdout);
  free(corpo);
  lote->comExtras = comExtras && !recuou;
  pthread_mutex_lock(&B->m);
  B->lotes[i] = *lote;
  pthread_mutex_unlock(&B->m);
  free(lote);
  publicarLegendas(B, 0);
  return NULL;
}

// ONE WORKER of the subtitle search (B4): it pulls the next add-on from the queue until the queue is empty.
// The queue replaces the BATCH (waiting for the whole batch before creating the next thread): the batch
// tied the fast add-on to the SLOWEST of the group, so 12 slow ones of 30 s held up the 13th for 60 s, and
// the automatic choice gives up at FX_AUTO_FIM_MS (faixas.c). The cap covers the whole list the app accepts,
// so no add-on waits for a slow request to free a worker.
static void *legFioPuxa(void *u) {
  LegBusca *B = ((LegFio *)u)->B;
  LegFio F;
  for (;;) {
    int i;
    pthread_mutex_lock(&B->m);
    i = B->proximo < B->nLotes ? B->proximo++ : -1;
    pthread_mutex_unlock(&B->m);
    if (i < 0) return NULL;
    // Only a known manifest can authorize a subtitles request.
    if (!B->origens || !B->origens[i].ativo || !B->origens[i].sondado || !B->origens[i].legenda) continue;
    pthread_mutex_lock(&B->m);
    B->consultados++;
    pthread_mutex_unlock(&B->m);
    F.B = B; F.i = i;
    buscarUmAddon(&F);
  }
}

static unsigned relogioMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

// OPENSUBTITLES HASH OVER THE NETWORK (#201): two 64 KiB Ranges, start and end. Only a 206 with the whole
// segment is valid: a server that ignores the Range returns the start of the file with 200, and adding that
// up as "the end" would give a wrong hash, worse than none (the add-on would match the subtitle of ANOTHER file).
static int medirHash(const char *url, unsigned long long tam, char out[17],
                     char *motivo, size_t nMotivo) {
  long n1 = 0, n2 = 0;
  int st1 = 0, st2 = 0, e1 = 0, e2 = 0, ok = 0, tent = 0;
  char *a, *b = NULL;
  unsigned inicio = relogioMs();
  a = rede_baixar_trecho_st(url, 6, 0, LEGEXTRAS_BLOCO - 1, &n1, &st1, &e1, NULL, 0);
  if (a && st1 == 206 && n1 == LEGEXTRAS_BLOCO) {
    // Cold seek on the debrid: up to 8 s and ONE new attempt, but the two Ranges together keep the previous cap
    // of 12 s. The add-on still has to respond before the 30 s of automatic selection; the hash is optional, the subtitle is not.
    while (!b && tent < 2) {
      unsigned gasto = relogioMs() - inicio;
      int segundos;
      if (gasto >= 12000u) break;
      segundos = (int)((12000u - gasto) / 1000u);
      if (!segundos) break;
      if (segundos > 8) segundos = 8;
      tent++;
      b = rede_baixar_trecho_st(url, segundos, (long long)(tam - LEGEXTRAS_BLOCO), (long long)(tam - 1),
                                &n2, &st2, &e2, NULL, 0);
    }
  }
  if (b && st2 == 206 && n2 == LEGEXTRAS_BLOCO)
    ok = legextras_hash((const unsigned char *)a, (size_t)n1, (const unsigned char *)b,
                        (size_t)n2, tam, out);
  // Numbers only: never the URL (it carries the debrid token).
  snprintf(motivo, nMotivo, "%s st1=%d n1=%ld e1=%d st2=%d n2=%ld e2=%d tent=%d",
           ok ? "measured" : !a ? "first range failed" : st1 != 206 ? "first range not 206"
           : n1 != LEGEXTRAS_BLOCO ? "first range short" : !b ? "tail range failed"
           : st2 != 206 ? "tail range not 206" : "tail range short",
           st1, n1, e1, st2, n2, e2, tent);
  free(a); free(b);
  return ok;
}

// Prepares the extras segment of a search, with the hash when it can be measured. Runs on the search thread,
// before the add-ons: the hash costs two short requests (up to 12 s in total, including retry), and the result is valid for all of them.
static void prepararExtras(LegBusca *B) {
  LegExtras e;
  char hash[20] = "", nome[256];
  const char *motivo = "no source";
  char motivoMedido[160];
  pthread_mutex_lock(&legTrava);
  e = legExt;
  pthread_mutex_unlock(&legTrava);
  B->extras[0] = 0;
  if (!nv_perfil_sessao_atual(B->sessao) || !e.id[0] || strcmp(e.id, B->id)) return;
  snprintf(nome, sizeof nome, "%s", e.arquivo);
  if (!nome[0]) legextras_nome_da_url(e.video, nome, sizeof nome);
  if (e.hash[0]) { snprintf(hash, sizeof hash, "%s", e.hash); motivo = "from the addon"; }
  else if (!e.video[0] || !legextras_url_remota(e.video)) motivo = "local or P2P";
  else if (e.exigeCab) motivo = "source needs headers";
  else if (e.tamanho < 2ull * LEGEXTRAS_BLOCO) motivo = "no exact size";
  else {
    int cache;
    pthread_mutex_lock(&legTrava);
    cache = hashMedido[0] && hashTam == e.tamanho && !strcmp(hashDeUrl, e.video);
    if (cache) snprintf(hash, sizeof hash, "%s", hashMedido);
    pthread_mutex_unlock(&legTrava);
    if (cache) motivo = "measured (cached)";
    else {
      int ok = medirHash(e.video, e.tamanho, hash, motivoMedido, sizeof motivoMedido);
      motivo = motivoMedido;
      if (ok && nv_perfil_sessao_travar(B->sessao)) {
      pthread_mutex_lock(&legTrava);
      snprintf(hashDeUrl, sizeof hashDeUrl, "%s", e.video);
      snprintf(hashMedido, sizeof hashMedido, "%s", hash);
      hashTam = e.tamanho;
      pthread_mutex_unlock(&legTrava);
      nv_perfil_sessao_destravar();
      }
    }
  }
  if (legextras_segmento(B->extras, sizeof B->extras, nome, e.tamanho, hash) < 0)
    legextras_segmento(B->extras, sizeof B->extras, NULL, e.tamanho, hash);   // nome enorme: sem ele
  // No values in the log: the file name and the hash identify what the person is looking at.
  printf("[legendas] extras: nome=%d tamanho=%d hash=%d (%s)\n", nome[0] != 0,
         e.tamanho != 0, hash[0] != 0, motivo);
  fflush(stdout);
}

// All the accepted add-ons have to start before the automatic selection deadline: 32 slow requests must not
// hide the 33rd for 30 s.
#define LEG_FIOS ADD_MAX
static void *buscarLegendas(void *u) {
  (void)u;
  for (;;) {
    LegBusca B;
    LegFio fio[LEG_FIOS]; // uma busca de legendas por vez
    pthread_t th[LEG_FIOS];
    unsigned t0 = relogioMs();
    int i, nFios = 0;

    memset(&B, 0, sizeof B);
    pthread_mutex_init(&B.m, NULL);
    pthread_mutex_lock(&legTrava);
    if (legParar || !legId[0]) { fioLegVivo = 0; pthread_mutex_unlock(&legTrava); pthread_mutex_destroy(&B.m); return NULL; }
    snprintf(B.id, sizeof B.id, "%s", legId);
    snprintf(B.tipo, sizeof B.tipo, "%s", legTipo);
    B.geracao = legGeracao; B.sessao = legSessao;
    B.manter = legManter;
    pthread_mutex_unlock(&legTrava);
    prepararExtras(&B);
    episodioPedido(B.id, &B.temporada, &B.episodio);
    B.nGrupos = gruposIdioma(B.grupos);
    for (i = 0; i < B.nGrupos; i++) {
      snprintf(B.gruposTexto[i], sizeof B.gruposTexto[i], "%s", B.grupos[i]);
      B.grupos[i] = B.gruposTexto[i];
    }
    B.origens = capturarPedidos(B.sessao, &B.nLotes, NULL);
    B.lotes = calloc((size_t)(B.nLotes > 0 ? B.nLotes : 1), sizeof *B.lotes);
    if (!B.lotes) printf("[legendas] candidatos: memoria indisponivel\n");

    // The list already removes duplicates. Covering all add-ons lets the last one respond even when the earlier
    // ones occupy the whole network cap.
    for (i = 0; B.lotes && i < B.nLotes && i < LEG_FIOS; i++) {
      fio[i].B = &B;
      if (pthread_create(&th[i], NULL, legFioPuxa, &fio[i]) == 0) nFios++;
      else { legFioPuxa(&fio[i]); break; }   // no new thread: drains the queue right here
    }
    for (i = 0; i < nFios; i++) pthread_join(th[i], NULL);

    // Redo with extras: adds the new list in one go, now that everyone has responded (publicarLegendas discards
    // it if the generation has already changed).
    if (B.manter && B.lotes) publicarLegendas(&B, 1);
    free(B.lotes); free(B.origens);
    pthread_mutex_destroy(&B.m);
    pthread_mutex_lock(&legTrava);
    if (legParar) { fioLegVivo = 0; pthread_mutex_unlock(&legTrava); return NULL; }
    if (B.geracao != legGeracao || !nv_perfil_sessao_atual(B.sessao)) { pthread_mutex_unlock(&legTrava); continue; }
    fioLegVivo = 0;
    legManter = 0;
    i = nLegs;
    pthread_mutex_unlock(&legTrava);
    printf("[legendas] concluida: %d (%d addon(s) em paralelo, %u ms)\n", i, B.consultados,
           relogioMs() - t0);
    fflush(stdout);
    return NULL;
  }
}


// ------------------------------------------------------------ lista e sonda

int addons_ativo(int i)   { return (i >= 0 && i < nAddon) ? addon[i].ativo : 0; }

// THE SINGLE PREDICATE OF "THIS ADD-ON WAS SWITCHED OFF IN THE ACCOUNT". Every request to an add-on by BASE
// (catalog, search, "see all", guide, meta) goes through here. The owner's log (D1 58666) showed "Minha TV:
// desligado na conta" and, after an OK, the TV asking and waiting 20 s for minhatv: switching it off only
// removed the row. A base that no add-on in the list claims (Stalker portal, Cinemeta, a removed add-on) is
// NOT switched off.
int addons_base_desligada(const char *base) {
  char alvo[NV_ADDON_URL_MAX], mine[NV_ADDON_URL_MAX];
  int i;
  if (!base || !*base) return 0;
  baseNormalizada(base, alvo, sizeof alvo);
  for (i = 0; i < nAddon; i++) {
    baseNormalizada(addon[i].base, mine, sizeof mine);
    if (!strcmp(mine, alvo)) return !addon[i].ativo;
  }
  return 0;
}
int addons_sondado(int i) { return (i >= 0 && i < nAddon) ? addon[i].sondado : 0; }
int addons_catalogos_canal(int i, AddCatCanal *saida, int max) {
  int k;
  if (i < 0 || i >= nAddon || !addon[i].canalLido) return -1;
  for (k = 0; k < addon[i].nCanal && k < max; k++) saida[k] = addon[i].canal[k];
  return k;
}
const char *addons_nome(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].nome : "";
}
int addons_fornece(int i, int oque) {
  if (i < 0 || i >= nAddon) return 0;
  if (oque == ADD_CATALOGO) return addon[i].catalogo;
  if (oque == ADD_STREAM)   return addon[i].fonte;
  if (oque == ADD_META)     return addon[i].meta;
  return addon[i].legenda;
}
static int alternarSemTrava(int i) {
  int novo;
  char base[NV_ADDON_URL_MAX];
  addons_lista_travar();
  if (i < 0 || i >= nAddon) { addons_lista_destravar(); return 0; }
  addon[i].ativo = !addon[i].ativo;
  novo = addon[i].ativo;
  snprintf(base, sizeof base, "%s", addon[i].base);   // antes de soltar a trava
  listaMudou();
  // Switched off: this add-on's pending item leaves the journal, and only its. Pruning by absence does not
  // apply here: the current list may still be the package's sample, and it must not erase the account add-ons' journal.
  if (!novo) wsenvio_podar_addon(base);
  printf("[addons] %s: %s\n", addon[i].nome, novo ? "ligado" : "desligado");
  fflush(stdout);
  return novo;
}

// ADDS AN ADD-ON, without going through addons_definir_lista.
//
// WHY NOT REUSE addons_definir_lista: it REBUILDS the whole list, and with that it zeroes `sondado` and the
// manifest `id` of ALL the add-ons, including those already probed and unrelated to this installation. The
// manifest id is the key the account's collections use (addons_base_por_id), so losing it makes a collection
// open empty until the next probe. It also logs "[addons] N vindos da conta", which would be a lie for a list
// that came from the guide.
//
// Capabilities are born ASSUMED, as in the account list: all 1, including subtitles (see addons_definir_lista).
// `sondado` at 0 until the manifest probe: until then one extra empty query is better than a subtitle add-on
// installed by the guide never being queried (#552).
//
// Returns 1 if it was added, 0 if the list is full or the add-on already exists. Comparison by NORMALIZED base,
// not the raw URL: "<base>", "<base>/" and "<base>/manifest.json" are the same add-on.
static int adicionarSemTrava(const char *nome, const char *urlManifest) {
  char nova[NV_ADDON_URL_MAX];
  if (!urlManifest || !*urlManifest) return 0;
  // Before normalising: what does not fit does not enter, not even cut (addonurl.h).
  // #203: a long URL becomes a nickname (addonurl.h) instead of being refused.
  { static char ap[NV_ADDON_URL_MAX];   // so o fio principal instala
    if (!nv_addon_url_guardar(nome, urlManifest, ap, sizeof ap)) return 0;
    urlManifest = ap; }
  baseNormalizada(urlManifest, nova, sizeof nova);
  if (!nova[0]) return 0;
  addons_lista_travar();
  if (nAddon >= ADD_MAX) {
    addons_lista_destravar();
    printf("[addons] nao coube: a lista ja tem %d\n", ADD_MAX);
    fflush(stdout);
    return 0;
  }
  if (jaNaLista(nova, nAddon)) {
    printf("[addons] ja instalado\n");
    fflush(stdout);
    addons_lista_destravar();
    return 0;
  }
  memset(&addon[nAddon], 0, sizeof addon[nAddon]);
  snprintf(addon[nAddon].nome, sizeof addon[nAddon].nome, "%s",
           nome && *nome ? nome : nova);
  snprintf(addon[nAddon].base, sizeof addon[nAddon].base, "%s", nova);
  addon[nAddon].fonte = 1;
  addon[nAddon].catalogo = 1;
  addon[nAddon].legenda = 1;
  addon[nAddon].ativo = 1;
  addon[nAddon].sondado = 0;
  addon[nAddon].canalLido = 0; addon[nAddon].nCanal = 0; addon[nAddon].mudoSeg = 0;
  addon[nAddon].tipoCatalogo[0] = 0;
  nAddon++;
  listaMudou();
  // Only the host: the whole base used to go into the log here, with the add-on's key in the path (see
  // rede_url_publica in rede.h).
  { char seg[120];
    printf("[addons] instalado pelo guia: %s (%s)\n",
           addon[nAddon - 1].nome, rede_url_publica(nova, seg, sizeof seg)); }
  fflush(stdout);
  return 1;
}

// MANIFEST PROBE. Until it responds, the app assumes every add-on supplies everything, and that assumption
// costs at most one empty query. The manifest tells the truth, and it is what the screen shows: without it,
// the list could only repeat the assumption, which amounts to not reporting anything.
//
// It runs on its own thread and ONCE per list: there are N round-trips, and doing them at startup would delay
// the first screen by one per configured add-on.
static pthread_t fioSonda;
static _Atomic int sondaViva;

// --- WHAT THE "meta" RESOURCE DECLARES (idPrefixes and types) ----------------------
//
// A Stremio manifest can say WHICH IDS each resource serves, in two ways: at the root ("idPrefixes":["tt"]) or
// inside the resource, as an object ({"name":"meta","types":["anime"],"idPrefixes":["kitsu:"]}). The inner one
// wins over the root one. Without this, the app only knew that the add-on HAS "meta", never for which ids,
// and to decide whom to ask for the record of "kitsu:41370" it is the prefix that answers.

// Value (position of the '[', '{' or of the text) of `chave` at DEPTH 1 of [ini,fim): the keys inside
// catalogs[]/resources[] do not count. NULL without it. `fim` NULL = up to the end of the string.
static const char *chaveNaRaiz(const char *ini, const char *fim, const char *chave) {
  size_t kl = strlen(chave);
  int prof = 0;
  const char *p;
  if (!ini) return NULL;
  if (!fim) fim = ini + strlen(ini);
  for (p = ini; p < fim; p++) {
    if (*p == '"') {
      const char *a = p + 1, *q = a;
      while (q < fim && *q != '"') { if (*q == '\\' && q + 1 < fim) q++; q++; }
      if (prof == 1 && (size_t)(q - a) == kl && !strncmp(a, chave, kl)) {
        const char *v = q + 1;
        while (v < fim && (*v == ' ' || *v == '\t' || *v == '\n' || *v == '\r')) v++;
        if (v < fim && *v == ':') {          // era chave, nao valor de outra
          v++;
          while (v < fim && (*v == ' ' || *v == '\t' || *v == '\n' || *v == '\r')) v++;
          return v < fim ? v : NULL;
        }
      }
      p = q;
    } else if (*p == '{' || *p == '[') prof++;
    else if (*p == '}' || *p == ']') prof--;
  }
  return NULL;
}

// Strings of a JSON array (v points to the '['). Returns how many it copied.
static int lerStringsDoArray(const char *v, char (*out)[ADD_PREF_TAM], int max) {
  const char *fim, *p;
  int n = 0;
  if (!v || *v != '[') return 0;
  fim = js_fim(v);
  if (!fim) return 0;
  for (p = v + 1; p < fim && n < max; p++) {
    if (*p == '"') {
      size_t k = 0;
      for (p++; p < fim && *p != '"'; p++) {
        if (*p == '\\' && p + 1 < fim) p++;
        if (k + 1 < ADD_PREF_TAM) out[n][k++] = *p;
      }
      out[n][k] = 0;
      if (k) n++;
    }
  }
  return n;
}

static void lerDeclaracao(const char *corpo, const char *resources, const char *recurso,
                           char tipos[64], char pref[ADD_PREF_MAX][ADD_PREF_TAM], int *nPref) {
  char lista[ADD_PREF_MAX][ADD_PREF_TAM];
  char tiposTopo[ADD_PREF_MAX][ADD_PREF_TAM];
  char prefTopo[ADD_PREF_MAX][ADD_PREF_TAM];
  int nT, nPT, n, k;
  (*nPref) = 0;
  tipos[0] = 0;
  nT  = lerStringsDoArray(chaveNaRaiz(corpo, NULL, "types"), tiposTopo, ADD_PREF_MAX);
  nPT = lerStringsDoArray(chaveNaRaiz(corpo, NULL, "idPrefixes"), prefTopo, ADD_PREF_MAX);
  // Resource declarations override the manifest defaults.
  for (k = 0; k < nPT; k++)
    snprintf(pref[k], ADD_PREF_TAM, "%s", prefTopo[k]);
  (*nPref) = nPT;
  n = nT;
  for (k = 0; k < nT; k++) snprintf(lista[k], ADD_PREF_TAM, "%s", tiposTopo[k]);
  if (resources && *resources == '[') {
    const char *fimR = js_fim(resources), *e;
    e = resources + 1;
    while (fimR && e < fimR) {
      while (e < fimR && (*e == ' ' || *e == ',' || *e == '\n' || *e == '\t' || *e == '\r')) e++;
      if (e >= fimR) break;
      if (*e == '{') {
        const char *fe = js_fim(e);
        char nome[24] = "";
        if (!fe) break;
        js_texto_raiz_em(e, fe, "name", nome, sizeof nome);
        if (!strcasecmp(nome, recurso)) {
          const char *tp = chaveNaRaiz(e, fe, "types");
          const char *pf = chaveNaRaiz(e, fe, "idPrefixes");
          if (tp) n = lerStringsDoArray(tp, lista, ADD_PREF_MAX);
          if (pf) {
            char pr[ADD_PREF_MAX][ADD_PREF_TAM];
            int np = lerStringsDoArray(pf, pr, ADD_PREF_MAX);
            for (k = 0; k < np; k++) snprintf(pref[k], ADD_PREF_TAM, "%s", pr[k]);
            (*nPref) = np;
          }
          break;
        }
        e = fe + 1;
      } else if (*e == '"') {       // Short resource names inherit root declarations.
        for (e++; e < fimR && *e != '"'; e++) if (*e == '\\') e++;
        e++;
      } else e++;
    }
  }
  if (n > 0) {
    size_t o = 0;
    tipos[o++] = '|';
    for (k = 0; k < n; k++) {
      const char *t = lista[k];
      for (; *t && o + 2 < 64; t++)
        tipos[o++] = (char)tolower((unsigned char)*t);
      tipos[o++] = '|';
    }
    tipos[o] = 0;
  }
}

// Does the add-on `i` accept asking for /meta/<type>/<id>?
//   1  = declares meta for that type AND that id prefix;
//   0  = does not serve: it has no "meta", or it declared types/prefixes and this one is not among them;
//  -1  = cannot be known (manifest not read yet, or no idPrefixes): whoever calls decides whether it is
//        worth trying ONCE.
// The type "" or NULL does not filter by type.
int addons_aceita_id(int i, const char *tipo, const char *id) {
  int k;
  if (i < 0 || i >= nAddon || !id || !id[0]) return 0;
  if (!addon[i].sondado) return -1;
  if (!addon[i].meta) return 0;
  if (tipo && tipo[0] && addon[i].metaTipos[0]) {
    char marca[40];
    snprintf(marca, sizeof marca, "|%s|", tipo);
    for (k = 0; marca[k]; k++) marca[k] = (char)tolower((unsigned char)marca[k]);
    if (!strstr(addon[i].metaTipos, marca)) return 0;
  }
  if (addon[i].nMetaPref <= 0) return -1;
  for (k = 0; k < addon[i].nMetaPref; k++) {
    size_t l = strlen(addon[i].metaPref[k]);
    if (l && !strncmp(id, addon[i].metaPref[k], l)) return 1;
  }
  return 0;
}

int addons_watchstate(int i, WsDecl *out) {
  if (i < 0 || i >= nAddon || !addon[i].ativo || !addon[i].ws.push) return 0;
  *out = addon[i].ws;
  return 1;
}

static int identidadeDoManifesto(int i, const char *corpo) {
  char id[sizeof addon[i].id];
  if (corpo && js_texto_raiz(corpo, "id", id, sizeof id) && id[0]) {
    snprintf(addon[i].id, sizeof addon[i].id, "%s", id);
    addon[i].identidadeFalhou = 0;
    return 1;
  }
  if (!addon[i].id[0]) addon[i].identidadeFalhou = 1;
  return 0;
}

int addons_identidade_recebida(const char *base, unsigned versao, uint64_t sessao,
                               const char *corpo) {
  int aplicada = 0;
  if (!base || !base[0] || !nv_perfil_sessao_travar(sessao)) return 0;
  pthread_mutex_lock(&addonTrava);
  if (versao == versaoLista)
    for (int i = 0; i < nAddon; i++) if (!strcmp(addon[i].base, base)) {
      identidadeDoManifesto(i, corpo);
      aplicada = 1;
      break;
    }
  pthread_mutex_unlock(&addonTrava);
  nv_perfil_sessao_destravar();
  return aplicada;
}

// Does the manifest declare ONLY LIVE content? Used when "resources" cannot be read: types/catalogs only
// tv|channel|live|iptv, or declared idPrefixes that do not match "tt" (a movie/series id), mark a channel
// add-on, and the movie/series query is waived. With no declaration at all it stays optimistic, as before.
static int tipoVivo(const char *t) {
  return !strcasecmp(t, "tv") || !strcasecmp(t, "channel") ||
         !strcasecmp(t, "channels") || !strcasecmp(t, "live") ||
         !strcasecmp(t, "iptv");
}
static int manifestoSoVivo(const char *corpo, const AddCatCanal *canal, int nCanal) {
  char tipos[ADD_PREF_MAX][ADD_PREF_TAM];
  char pref[ADD_PREF_MAX][ADD_PREF_TAM];
  int n = lerStringsDoArray(chaveNaRaiz(corpo, NULL, "types"), tipos, ADD_PREF_MAX);
  int nP = lerStringsDoArray(chaveNaRaiz(corpo, NULL, "idPrefixes"), pref, ADD_PREF_MAX);
  int k;
  if (n > 0) {
    for (k = 0; k < n; k++) if (!tipoVivo(tipos[k])) return 0;
    return 1;
  }
  if (nCanal > 0) {
    for (k = 0; k < nCanal; k++) if (!tipoVivo(canal[k].tipo)) return 0;
    return 1;
  }
  if (nP > 0) {
    for (k = 0; k < nP; k++) if (!strncmp(pref[k], "tt", 2)) return 0;
    return 1;
  }
  return 0;
}

static void capacidadesDoManifesto(int i, const char *corpo) {
  // chaveNaRaiz, not strstr: the first "resources" in the document may be inside a STRING (description:
  // "resources required..."), inside catalogs[]/resources[], or in another key. strstr picked that one, the
  // next strchr found the ':' of something else, and the stretch became unreadable. FrostView TV's (TCL, 23/10):
  // an earlier "resources" like this made the whole add-on fall into the "assumed" branch, and a 200 /stream/
  // without the resource became an error on screen: it only serves channels.
  const char *r = corpo ? chaveNaRaiz(corpo, NULL, "resources") : NULL;
  int cat = 0, str = 0, leg = 0, met = 0;
  // THE ID AND THE NAME COME FIRST, BEFORE ANY EARLY RETURN.
  //
  // They used to be at the end of the function, after three `return`s that depend on "resources", a field the
  // protocol requires but a real add-on sometimes omits or writes in a form this reader does not reach. In that
  // case the add-on stayed FOREVER without an id, addons_base_por_id returned "", and the account's collection
  // folders opened without any row (issue #10). The capabilities remain an optimistic assumption when the field
  // cannot be read, which is what `sondado` distinguishes.
  // The ROOT "id", not the document's first "id": a Stremio manifest has an "id" inside catalogs[] and
  // behaviorHints too. See js_texto_raiz in js.h, which is where this reader lives now (TMDB needed the same).
  // The HOST, redacted, BEFORE the rest. Without it you cannot say where an add-on speaks from, and "from where?" is
  // the first question when an add-on works on one device and not on another. The path is left out because
  // credentials travel in it: Xperience embeds a JWT there; see rede_url_publica in rede.h.
  { char seg[120];
    printf("[addons] %s: de %s\n", addon[i].nome,
           rede_url_publica(addons_base(i), seg, sizeof seg)); }
  if (identidadeDoManifesto(i, corpo))
    printf("[addons] %s: id do manifesto = %s\n", addon[i].nome, addon[i].id);
  // js_texto_raiz, not js_texto: exactly the same trap the comment above describes for "id", repeated in the next
  // instruction. A Stremio manifest has a "name" inside each catalogs[] as well, and the loose reader picks the
  // FIRST one in the document. Bingecat declares a catalog called "search", and the whole add-on started to be
  // called "search": in the log, in the rows sheet in Settings, and everywhere else that shows where a row came from.
  { char nome[64];
    if (js_texto_raiz(corpo, "name", nome, sizeof nome) && nome[0])
      snprintf(addon[i].nome, sizeof addon[i].nome, "%s", nome); }
  ws_decl_ler(corpo, &addon[i].ws);   // before the early returns, like the id
  // CHANNEL CATALOGS, before the early return of "resources": a manifest without a readable resources still
  // declares catalogs[], and the guide needs them.
  { const char *p = js_array(corpo, NULL, "catalogs");
    addon[i].nCanal = 0;
    addon[i].tipoCatalogo[0] = 0;
    while (p && addon[i].nCanal < ADD_CANAL_MAX) {
      const char *f = js_fim(p);
      AddCatCanal c;
      memset(&c, 0, sizeof c);
      js_texto(p, f, "type", c.tipo, sizeof c.tipo);
      js_texto(p, f, "id",   c.id,   sizeof c.id);
      js_texto_raiz_em(p, f, "name", c.nome, sizeof c.nome);
      if (!addon[i].tipoCatalogo[0] && c.tipo[0] &&
          strcasecmp(c.tipo, "movie") && strcasecmp(c.tipo, "series"))
        snprintf(addon[i].tipoCatalogo, sizeof addon[i].tipoCatalogo, "%s", c.tipo);
      if (c.id[0] && (!strcasecmp(c.tipo, "channel") || !strcasecmp(c.tipo, "tv") ||
                      !strcasecmp(c.tipo, "channels") || !strcasecmp(c.tipo, "live") ||
                      !strcasecmp(c.tipo, "iptv")))
        addon[i].canal[addon[i].nCanal++] = c;
      p = js_prox(f);
    }
    addon[i].canalLido = 1; }
  // No "resources" at the root, or with a value that is neither an array nor an object: the capabilities keep
  // the initial assumption, `sondado` marks that the manifest has responded, and `capPresumida` separates
  // "assumed" from "declared". A /stream/ 200 without this add-on's resource means "no source for the title",
  // never an error. The rule is ONE: missing or non-array/non-object ("resources":0, null, "", true) all mean the
  // same "cannot be read".
  if (!r || (*r != '[' && *r != '{')) {
    addon[i].capPresumida = 1;
    addon[i].soVivo = manifestoSoVivo(corpo, addon[i].canal, addon[i].nCanal);
    __atomic_store_n(&addon[i].sondado, 1, __ATOMIC_RELEASE);
    printf("[addons] %s: manifesto sem \"resources\" legivel; capacidades ficam supostas%s\n",
           addon[i].nome, addon[i].soVivo ? " soVivo=1" : "");
    fflush(stdout);
    return;
  }
  addon[i].capPresumida = 0;
  addon[i].soVivo = 0;
  // chaveNaRaiz already returns THE VALUE. (Before, the key was skipped with strchr +11 from a loose strstr, which
  // picked "resources" inside catalogs[] or in a string, and the following ':' belonged to another key.)
  // The field accepts two forms in the Stremio protocol: a list of strings ("catalog") and a list of objects
  // ({"name":"stream",...}). Searching for the bare NAME covers both without writing two parsers.
  //
  // CASE-INSENSITIVE (#83): some manifests use "Stream"/"Catalog". A case-sensitive strstr marked stream=0 and the
  // add-on disappeared from the sources sheet.
  { const char *fim = js_fim(r);
    if (!fim) fim = corpo + strlen(corpo);
    { size_t n = (size_t)(fim - r);
      char *trecho = malloc(n + 1);
      size_t k;
      if (!trecho) return;
      memcpy(trecho, r, n); trecho[n] = 0;
      for (k = 0; k < n; k++)
        trecho[k] = (char)tolower((unsigned char)trecho[k]);
      cat = strstr(trecho, "catalog")   != NULL;
      str = strstr(trecho, "stream")    != NULL;
      leg = strstr(trecho, "subtitles") != NULL;
      met = strstr(trecho, "\"meta\"") != NULL;
      free(trecho); } }
  lerDeclaracao(corpo, r, "meta", addon[i].metaTipos, addon[i].metaPref, &addon[i].nMetaPref);
  lerDeclaracao(corpo, r, "stream", addon[i].streamTipos, addon[i].streamPref, &addon[i].nStreamPref);
  addon[i].catalogo = cat;
  // Atomic: discovery may republish the manifest (addons_manifesto_lido) while a search thread reads the source in
  // semStreamSondado.
  __atomic_store_n(&addon[i].fonte, str, __ATOMIC_RELAXED);
  addon[i].legenda  = leg;
  addon[i].meta     = met;
  // Publishes AFTER the capabilities: whoever reads sondado with acquire (semStreamSondado, in the search threads)
  // sees the right source.
  __atomic_store_n(&addon[i].sondado, 1, __ATOMIC_RELEASE);
  printf("[addons] %s: catalogo=%d stream=%d legenda=%d meta=%d\n",
         addon[i].nome, cat, str, leg, met);
  fflush(stdout);
}

// UNIFICATION WITH THE DISCOVERY MANIFEST CACHE (descoberta.c: maniCache).
//
// Before, this probe downloaded manifest.json on its own, without knowing that discovery (desc_iniciar/desc_repetir)
// had often just downloaded the SAME manifest for the same list version: two identical GETs, sometimes in the same
// startup round. `desc_manifesto_cache_obter` first avoids the download when discovery has already done the work;
// `_guardar` at the end leaves the body available for discovery to reuse, if it asks later (same url + same
// addons_versao()).
//
// THREAD: it is still the probe's own thread (fioSonda). The cache itself is protected by a lock inside descoberta.c
// (maniTrava).
// Cache calls must stay outside addon locks: discovery takes maniTrava
// before the addon-list lock. No network runs under the cache lock.
typedef struct {
  AddonPedido *origens;
  int n;
  unsigned versao;
  uint64_t sessao;
} PedidoSonda;
int addons_manifesto_recebido(const char *base, unsigned versao, uint64_t sessao,
                              const char *corpo) {
  int aplicada = 0;
  if (!base || !base[0] || !corpo || !nv_perfil_sessao_travar(sessao)) return 0;
  pthread_mutex_lock(&addonTrava);
  if (versao == versaoLista)
    for (int i = 0; i < nAddon; i++) if (!strcmp(addon[i].base, base)) {
      capacidadesDoManifesto(i, corpo);
      aplicada = 1;
      break;
    }
  pthread_mutex_unlock(&addonTrava);
  nv_perfil_sessao_destravar();
  return aplicada;
}

static void *sondar(void *u) {
  PedidoSonda *pedido = u;
  for (int i = 0; i < pedido->n; i++) {
    const AddonPedido *a = &pedido->origens[i];
    char url[NV_ADDON_PEDIDO_MAX], *corpo;
    if (!nv_perfil_sessao_atual(pedido->sessao) || pedido->versao != addons_versao()) break;
    if (a->sondado) continue;
    if (!nv_addon_pedido_coube(a->nome, nv_addon_url(url, sizeof url, a->base, "/manifest.json"), sizeof url)) continue;
    corpo = desc_manifesto_cache_obter(url, pedido->versao);
    if (!corpo) corpo = rede_baixar(url, 12);
    addons_identidade_recebida(a->base, pedido->versao, pedido->sessao, corpo);
    if (corpo && nv_perfil_sessao_travar(pedido->sessao)) {
      int publicar = 0;
      pthread_mutex_lock(&addonTrava);
      addons_lista_travar();
      if (pedido->versao == versaoLista && i < nAddon && !strcmp(a->base, addon[i].base)) {
        capacidadesDoManifesto(i, corpo);
        publicar = 1;
      }
      addons_lista_destravar();
      pthread_mutex_unlock(&addonTrava);
      if (publicar) desc_manifesto_cache_guardar(url, pedido->versao, corpo);
      nv_perfil_sessao_destravar();
    }
    free(corpo);
  }
  free(pedido->origens); free(pedido);
  sondaViva = 0;
  return NULL;
}

void addons_manifesto_lido(int i, const char *corpo) {
  pthread_mutex_lock(&addonTrava);
  addons_lista_travar();
  if (i >= 0 && i < nAddon && corpo && *corpo) capacidadesDoManifesto(i, corpo);
  addons_lista_destravar();
  pthread_mutex_unlock(&addonTrava);
}

// THE DISCOVERY PATH. The manifest is downloaded with the list as of one instant (rede_baixar, up to 20 s), and the
// slot may have become ANOTHER add-on by the time the response arrives: the account swapped or reordered the list
// during the trip. Without the identity recheck (the same one as in the probe, there in sondar()), a late manifest
// from A would write watch_state and A's capabilities into B's slot, and the send thread would start delivering
// playback events to B's URL, an add-on that never asked for that resource. A response that does not belong to the
// slot's current add-on: discarded.
void addons_manifesto_lido_base(int i, const char *base, const char *destino,
                                unsigned versao, const char *corpo) {
  char atual[NV_ADDON_URL_MAX], identidade[20];
  int atrasado = 0;
  if (!base || !*base) return;
  pthread_mutex_lock(&addonTrava);
  addons_lista_travar();
  baseNormalizada(base, atual, sizeof atual);
  if (i >= 0 && i < nAddon && corpo && *corpo) {
    ws_destino(addon[i].base, sessao_usuario(), perfis_ativo(), identidade);
    if (versao == versaoLista && destino && !strcmp(destino, identidade) &&
        !strcmp(addon[i].base, atual)) capacidadesDoManifesto(i, corpo);
    else atrasado = 1;
  }
  addons_lista_destravar();
  pthread_mutex_unlock(&addonTrava);
  if (atrasado) {
    printf("[addons] manifesto atrasado descartado: o slot %d ja e outro addon\n", i);
    fflush(stdout);
  }
}

void addons_sondar_manifestos(void) {
  if (sondaViva || nAddon <= 0) return;
  PedidoSonda *pedido = calloc(1, sizeof *pedido);
  if (!pedido) return;
  pedido->sessao = nv_perfil_sessao_ler();
  pedido->origens = capturarPedidos(pedido->sessao, &pedido->n, &pedido->versao);
  sondaViva = 1;
  if (pthread_create(&fioSonda, NULL, sondar, pedido) != 0) {
    free(pedido->origens); free(pedido); sondaViva = 0;
  } else pthread_detach(fioSonda);
}

void addons_legendas_reiniciar(void) {
  char id[64], tp[16];
  pthread_mutex_lock(&legTrava);
  snprintf(id, sizeof id, "%s", legId);
  snprintf(tp, sizeof tp, "%s", legTipo);
  // Zeroing the target is what disarms the "same request" guard just below; the new generation makes the live thread,
  // if there is one, discard what it had already gathered.
  legId[0] = 0; legTipo[0] = 0;
  nLegs = 0;
  legGeracao++;
  pthread_mutex_unlock(&legTrava);
  if (id[0]) addons_buscar_legendas(id, tp[0] ? tp : "movie");
}

static void dispararLegendas(int juntar);

void addons_buscar_legendas(const char *imdb, const char *tipo) {
  int serie, juntar = 0;
  char id[64], tp[16];
  if (!nAddon || !imdb || !*imdb || jfid_e(imdb)) return;   // never send server ids to addons
  serie = tipo && !strcmp(tipo, "series");
  if (serie && !idbase_tem_episodio(imdb))
    snprintf(id, sizeof id, idbase_e_imdb(imdb) ? "%s:1:1" : "%s:1", imdb);
  else
    snprintf(id, sizeof id, "%s", imdb);
  snprintf(tp, sizeof tp, "%s", serie ? "series" : "movie");

  pthread_mutex_lock(&legTrava);
  if (!strcmp(id, legId) && !strcmp(tp, legTipo) && (fioLegVivo || nLegs > 0)) {
    pthread_mutex_unlock(&legTrava);
    return;
  }
  snprintf(legId, sizeof legId, "%s", id);
  snprintf(legTipo, sizeof legTipo, "%s", tp);
  legGeracao++; legSessao = nv_perfil_sessao_ler();
  legManter = 0;
  nLegs = 0;
  if (fioLegVivo) { pthread_mutex_unlock(&legTrava); return; }
  juntar = fioLegCriado;
  pthread_mutex_unlock(&legTrava);
  dispararLegendas(juntar);
}

// See addons.h. Same normalised id as addons_buscar_legendas, so that the extras and the list speak about the SAME request.
void addons_legendas_fonte(const char *imdb, const char *tipo, const char *arquivo,
                           unsigned long long tamanho, const char *hash,
                           const char *urlVideo, int exigeCabecalhos) {
  int serie, juntar, manter;
  char id[64], tp[16];
  LegExtras novo;
  if (!nAddon || !imdb || !*imdb || jfid_e(imdb)) return;
  serie = tipo && !strcmp(tipo, "series");
  if (serie && !idbase_tem_episodio(imdb))
    snprintf(id, sizeof id, idbase_e_imdb(imdb) ? "%s:1:1" : "%s:1", imdb);
  else
    snprintf(id, sizeof id, "%s", imdb);
  snprintf(tp, sizeof tp, "%s", serie ? "series" : "movie");
  memset(&novo, 0, sizeof novo);
  snprintf(novo.id, sizeof novo.id, "%s", id);
  snprintf(novo.arquivo, sizeof novo.arquivo, "%s", arquivo ? arquivo : "");
  novo.tamanho = tamanho;
  snprintf(novo.hash, sizeof novo.hash, "%s", hash ? hash : "");
  snprintf(novo.video, sizeof novo.video, "%s", urlVideo ? urlVideo : "");
  novo.exigeCab = exigeCabecalhos != 0;
  // Nothing an add-on can use: the request without extras is already what is done.
  if (!novo.arquivo[0] && !novo.tamanho && !novo.hash[0] &&
      !legextras_url_remota(novo.video)) return;

  pthread_mutex_lock(&legTrava);
  if (!memcmp(&novo, &legExt, sizeof novo) && !strcmp(id, legId) && !strcmp(tp, legTipo)) {
    pthread_mutex_unlock(&legTrava);
    return;
  }
  legExt = novo;
  // Same title: adds results, even if the first search is still running.
  manter = !strcmp(id, legId) && !strcmp(tp, legTipo);
  snprintf(legId, sizeof legId, "%s", id);
  snprintf(legTipo, sizeof legTipo, "%s", tp);
  legGeracao++; legSessao = nv_perfil_sessao_ler();
  legManter = manter;
  if (!manter) nLegs = 0;
  printf("[legendas] fonte conhecida: refazendo a busca com extras%s\n",
         manter ? " (soma a lista atual)" : "");
  fflush(stdout);
  if (fioLegVivo) { pthread_mutex_unlock(&legTrava); return; }
  juntar = fioLegCriado;
  pthread_mutex_unlock(&legTrava);
  dispararLegendas(juntar);
}

static void dispararLegendas(int juntar) {
  if (juntar) pthread_join(fioLeg, NULL);
  pthread_mutex_lock(&legTrava);
  fioLegCriado = 0;
  legParar = 0;
  fioLegVivo = 1;
  if (pthread_create(&fioLeg, NULL, buscarLegendas, NULL) != 0) fioLegVivo = 0;
  else fioLegCriado = 1;
  pthread_mutex_unlock(&legTrava);
}

// ONE THREAD PER SOURCE ADD-ON.
//
// MEASURED ON THE TV, in the owner's session: 16.5 s between opening the title and having a source chosen
// (detail_abrir 51098 -> fonte escolhida 67659). They were SERIAL queries, each with a 25 s timeout; one slow
// add-on delays all the others, and the screen stays with "buscando" the whole time.
//
// The add-ons are independent, and `extrair` only writes to the bucket it receives, so each one reads into its own.
// The ORDER is preserved at the join: it decides which source the automatic choice sees first, and changing the
// order would change the chosen source.
//
// FOUR ON TIZEN TOO. In 1.3.4-rc1 there were 2 (#72): the hypothesis was that the threads/Workers were blocking the
// main thread. The data knocked it down: the cause was image decoding, and with that moved off the main thread, rc1
// was fluid with the same add-ons. What was left of the 2 threads was a side effect: with six add-ons and one of
// them stuck at 25 s, the source list only closed on the third round ("some streams take a very long time to open,
// especially the first time", rawldon on rc1). The network thread spends its life waiting on the socket; it is not
// what costs.
// NV_ADD_FIOS via -D: the comparison build of #80 (rawldon: "v1.3.4, now it's back to freezing") returns to 2 on
// Tizen to isolate whether this was the cause.
#ifdef NV_ADD_FIOS
#define ADD_FIOS NV_ADD_FIOS
#elif defined(__EMSCRIPTEN__)
// 2 ON TIZEN (1.3.5): rc1 (2 threads) was "smooth" on the AU7000, and 1.3.4 (4 threads, together with the GIF at
// 3 frames) froze again (#80). It is not proven which of the two it was; both go back to the rc1 value, and the
// [navegador] longtask is what tells them apart.
#define ADD_FIOS 2
#else
// ONE THREAD PER ADD-ON (#221), up to 12. With 4, the fifth query only went out when one of the first four freed up,
// and a silent add-on holds its thread for the full 12 s. On the D1 of 1.7.0 the .tpk has 4 to 13 source add-ons per
// query; with a queue, the fast add-on installed last waited for the slow one in front of it. The thread spends its
// life waiting on the socket (see above): twelve do not cost CPU.
#define ADD_FIOS 12
#endif

typedef struct {
  int    idx;                 // qual addon
  Stream *achados;
  int    n;
  int    respondeu;           // 1 = a body came back (even with 0 sources)
  unsigned ms;                // from the query dispatch to the response (addonstats)
} BaldeFonte;

// SUBTITLE (OR CATALOG) ONLY, ACCORDING TO THE PROBE (owner's TCL TV, 09/10). Whoever comes from the account enters
// with fonte=1 until sondar() reads the manifest, which may arrive with the search already in the air: OpenSubtitles v3
// received /stream/ in the 1st round and in the second chance, got a 404, and the sheet said it "nao respondeu" (did
// not respond). ONLY READING the fields the probe publishes: its bucket comes out of the second chance and the summary
// (it does not count as queried, silent or empty).
// WHAT THE LAST REAL SEARCH SAW, so that the empty sources sheet can state the cause (B6/#107 and D5). The sheet only
// said "Nenhuma fonte direta disponivel" (no direct source available), and three different situations gave that same phrase:
//   - id 1504 (#107): 4 source add-ons queried, all 4 responded {"streams":[]} (14 bytes): the title does not exist on them;
//   - id 1220 (rel. 22 §2): the account has 2 add-ons and NONE declares stream: there was no one to ask;
//   - add-on down (FrostView with 408, 18/09): "sem resposta" (no response).
// Each one asks for a different action from the person on the sofa (wait, install an add-on, reload), and the single
// phrase did not say which.
//
// Written by the `buscar` thread BEFORE the atomic_store of `estado`, read by the UI after it sees the state change:
// the same order that already publishes `resultado`. `valido` = 0 when the list came from the cache/prefetch (it is not
// known who responded), in which case the sheet falls back to the generic phrase.
typedef struct {
  int valido;
  int instalados, comFonte, ligadosComFonte;   // da lista
  int consultados, responderam, semResposta, comFontes;   // da consulta
  int extraIncompleta;
  char mudo[64], vazio[64];   // one example name of each, for the singular
} Resumo;
static Resumo resumo;

// ONE WHOLE QUERY, with everything its threads share. It was a handful of statics (buckets, proxBalde, alvoId, alvoTipo),
// which tied the module to ONE query at a time: the guide's neighbour prefetch (fontecache.c) needs to query without
// touching the real search's target, so the state now travels here and each query has its own. The lock is per query too:
// two queries at the same time do not compete for anything.
typedef struct {
  const char *id, *tipo;
  BaldeFonte *baldes;
  int nBaldes, proxBalde;
  int (*cancelado)(void *);   // NULL = nunca cancela
  void *ctx;
  int timeout;                // seconds per addon round, shared by type fallbacks
  int progresso;              // 1 = a busca real que publica aos poucos (#221)
  int rodada;                 // 0/1 = primeira, 2 = segunda chance
  Uint32 inicio;              // SDL_GetTicks at the dispatch, for the per-add-on log
  AddonPedido *origens;
  int nOrigens;
  unsigned versao;
  uint64_t sessao;
  int congelada;             // immutable provider capabilities captured on the UI thread
  pthread_mutex_t trava;
  struct ArmFontes *arm;      // ids of the same title on other sites (streamIdsExtras)
} Consulta;

// THE SAME EPISODE WITH ANOTHER ID (armids.h). In anime each id finds sources that the other does not: Torrentio answers
// "kitsu:41370:5" with the absolute-numbering releases (fansubs, packs) and "tt9335498:1:5" with the season ones; an
// add-on that only has "tt" answers nothing to a "kitsu:", and an anime-only add-on answers nothing to a "tt". An add-on
// that declares in its "stream" idPrefixes of another id family is also asked by that family, and the lists add up
// without repeating a source. The conversion to the ARM is ONE per search, done by the first thread that needs it.
struct ArmFontes {
  pthread_mutex_t trava;
  int feito, n;
  char alt[ARM_COLS + 1][ARM_ALT_TAM];
};

// 1 = the add-on's /stream declares this prefix; 0 = it declares others; -1 = it did not say.
static int streamAceita(const AddonPedido *a, const char *id) {
  int k;
  if (a->nStreamPref <= 0) return -1;
  for (k = 0; k < a->nStreamPref; k++) {
    size_t l = strlen(a->streamPref[k]);
    if (l && !strncmp(id, a->streamPref[k], l)) return 1;
  }
  return 0;
}

// Query each declared mapped namespace once; ARM returns unique alternate IDs.
static int streamIdsExtras(Consulta *c, const AddonPedido *a, int cobreOriginal,
                           char (*out)[ARM_ALT_TAM]) {
  struct ArmFontes *arm = c->arm;
  int n = 0, k;
  if (!arm || a->nStreamPref <= 0) return 0;

  // Avoid ARM when the addon accepts only the original namespace.
  { int precisa = 0;
    if ((!cobreOriginal || !idbase_e_imdb(c->id)) && streamAceita(a, "tt1") == 1) precisa = 1;
    for (k = 0; k < ARM_COLS && !precisa; k++) {
      char amostra[32];
      if (cobreOriginal && !strncmp(c->id, arm_prefixo(k), strlen(arm_prefixo(k)))) continue;
      snprintf(amostra, sizeof amostra, "%s1", arm_prefixo(k));
      if (streamAceita(a, amostra) == 1) precisa = 1;
    }
    if (!precisa) return 0; }
  pthread_mutex_lock(&arm->trava);
  if (!arm->feito) {
    arm->feito = 1;
    arm->n = arm_ids_stream(c->id, c->tipo, arm->alt, ARM_COLS + 1);
    if (arm->n > 0) {
      printf("[addons] ARM: %d ids do mesmo titulo para as fontes\n", arm->n);
      fflush(stdout);
    }
  }
  pthread_mutex_unlock(&arm->trava);
  for (k = 0; k < arm->n && n < ARM_COLS + 1; k++) {
    if (!strcmp(c->id, arm->alt[k]) || streamAceita(a, arm->alt[k]) != 1) continue;
    snprintf(out[n++], ARM_ALT_TAM, "%s", arm->alt[k]);
  }
  return n;
}

// The same source coming in through both ids. Same URL; same torrent (infoHash + file); or, when the source already comes
// with a URL (AIOStreams/MediaFusion with debrid: the playback URL carries the request inside and changes with the id), the
// same hashTorrent, or the same file name with the same videoSize.
static int mesmaFonte(const Stream *x, const Stream *y) {
  if (x->url[0] && !strcmp(x->url, y->url)) return 1;
  if (x->infoHash[0] && y->infoHash[0])
    return !strcasecmp(x->infoHash, y->infoHash) && x->fileIdx == y->fileIdx;
  if (x->hashTorrent[0] && y->hashTorrent[0] && strcasecmp(x->hashTorrent, y->hashTorrent)) return 0;
  if (x->arquivo[0] && !strcmp(x->arquivo, y->arquivo))
    return x->hashTorrent[0] && y->hashTorrent[0] ? 1
         : x->tamanhoBytes && x->tamanhoBytes == y->tamanhoBytes;
  return 0;
}
static int consultaCancelada(const Consulta *c) {
  return !nv_perfil_sessao_atual(c->sessao) || (c->cancelado && c->cancelado(c->ctx));
}
static int semStreamSondado(const Consulta *c, int i) {
  const AddonPedido *p = &c->origens[i];
  int semStream = p->sondado && !p->fonte;
  if (c->congelada || semStream || !nv_perfil_sessao_travar(c->sessao)) return semStream;
  pthread_mutex_lock(&addonTrava);
  // Accept a late manifest only for the same session and addon instance.
  if (c->versao == versaoLista && i < nAddon && !strcmp(addon[i].base, p->base))
    semStream = addon[i].sondado && !addon[i].fonte;
  pthread_mutex_unlock(&addonTrava);
  nv_perfil_sessao_destravar();
  return semStream;
}

#define ADD_PRAZO_VOD_S 30   // 1st round of movie/series; the 2nd adds 30 = 60 s of the official
// WHAT THE SECOND ATTEMPT OF A SILENT ADD-ON COSTS (#202). Measured on the D1: 396 lines "sem resposta: segunda tentativa
// (30 s)" (no response: second attempt (30 s)). Whoever did not respond in 30 s got another 30 s, and the full search only
// closed after that. Whoever was already silent in this TV's last search tries again for 10 s; silent the last three times,
// does not even try (addonstats.h). Responding quickly on the second attempt is still possible for whoever was only cold
// (AIOStreams, #182): its first failure does not mark it as silent in a row.
static int semSegunda(const AddonPedido *a) {
  return a->mudoSeg >= 2 || addonstats_segunda_s(a->estatistica, ADD_PRAZO_VOD_S) == 0;
}
static int aceitaStream(const AddonPedido *p, const char *tipo, const char *id) {
  if (!p->ativo || !p->fonte) return 0;
  // Capabilities only PRESUMED: the query stays optimistic, EXCEPT when the manifest positively declares only live content
  // (soVivo): FrostView TV, a channel add-on, responded 200 without the resource and turned into "stream query failed" on
  // screen (TCL, 23/10).
  if (p->capPresumida && p->soVivo && tipo &&
      (!strcmp(tipo, "movie") || !strcmp(tipo, "series"))) return 0;
  if (p->streamTipos[0]) {
    char marca[40];
    snprintf(marca, sizeof marca, "|%s|", tipo);
    if (!strstr(p->streamTipos, marca)) return 0;
  }
  if (!id || !p->nStreamPref) return 1;
  char longo[IDCANAL_LONGO_MAX + 1];
  id = idcanal_longo(id, longo, sizeof longo);
  for (int k = 0; k < p->nStreamPref; k++)
    if (!strncmp(id, p->streamPref[k], strlen(p->streamPref[k]))) return 1;
  return 0;
}

// Keep declared type filtering while admitting IDs that ARM can translate.
static int candidatoStream(const AddonPedido *p, const char *tipo, const char *id) {
  if (aceitaStream(p, tipo, id)) return 1;
  if (!aceitaStream(p, tipo, NULL) ||
      (strcmp(tipo, "movie") && strcmp(tipo, "series")) ||
      (!idbase_e_imdb(id) && !arm_id_anime(id))) return 0;
  if (streamAceita(p, "tt1") == 1) return 1;
  for (int k = 0; k < ARM_COLS; k++) {
    char sample[32];
    snprintf(sample, sizeof sample, "%s1", arm_prefixo(k));
    if (streamAceita(p, sample) == 1) return 1;
  }
  return 0;
}

// Resolve unknown capabilities inside the search worker, never on the UI thread.
// A failed manifest keeps the legacy optimistic stream fallback.
static int resolverStream(Consulta *c, int i) {
  AddonPedido *p = &c->origens[i];
  if (!p->sondado && !c->congelada) {
    char url[NV_ADDON_PEDIDO_MAX];
    char *corpo = NULL;
    if (nv_addon_pedido_coube(p->nome,
          nv_addon_url(url, sizeof url, p->base, "/manifest.json"), sizeof url)) {
      corpo = rede_baixar(url, 12);
      if (corpo) addons_manifesto_recebido(p->base, c->versao, c->sessao, corpo);
      free(corpo);
    }
    if (consultaCancelada(c) || !nv_perfil_sessao_travar(c->sessao)) return 0;
    pthread_mutex_lock(&addonTrava);
    int atual = c->versao == versaoLista && i < nAddon && !strcmp(addon[i].base, p->base);
    if (atual) copiarPedido(i, p);
    pthread_mutex_unlock(&addonTrava);
    nv_perfil_sessao_destravar();
    if (!atual) return 0;
  }
  return candidatoStream(p, c->tipo, c->id);
}

static int prazoDoAddon(const Consulta *c, int i) {
  int s = c->timeout > 0 ? c->timeout : 12;
  if (c->rodada == 2) {
    int m = addonstats_segunda_s(c->origens[i].estatistica, s);
    if (m > 0) s = m;
  }
  return s;
}

// Diagnose stream failures without logging provider URLs or payloads.
// `semRecurso` (when not NULL) receives 1 = HTTP ok but the body has no "streams" array: a valid response from whoever does
// not serve this endpoint, not a failure; 0 = the array came (empty counts). 4xx/no body: *semRecurso = -1.
static char *baixarStream(const char *nome, const char *url, int segundos,
                          int *semRecurso) {
  int status = 0;
  (void)nome;
  if (semRecurso) *semRecurso = -1;
  char host[256];
  const char *h = strstr(url, "://");
  h = h ? h + 3 : url;
  size_t len = strcspn(h, "/?#");
  const char *at = memchr(h, '@', len);
  if (at) { len -= (size_t)(at + 1 - h); h = at + 1; }
  snprintf(host, sizeof host, "%.*s", (int)len, h);
  char *corpo = rede_baixar_st(url, segundos, NULL, &status);
  printf("[addons] stream host=%s HTTP %d\n", host, status);
  if (status >= 400) {
    free(corpo); return NULL;
  }
  if (!corpo) {
    return NULL;
  }
  {
    const char *fim = corpo + strlen(corpo);
    char curto[4];
    // js_array returns the first ITEM: a legitimate [] (an add-on with no source for the title) comes out NULL and must be
    // distinguished from a response without the "streams" resource: the first one answered and counts as a response, the second
    // is a parse error. js_bruto only fits in 4 bytes when the value is `[]`.
    if (!js_array(corpo, fim, "streams") &&
        !(js_bruto(corpo, fim, "streams", curto, sizeof curto) && curto[0] == '[')) {
      printf("[addons] stream host=%s HTTP %d (missing streams array)\n", host, status);
      if (semRecurso) *semRecurso = 1;
      free(corpo); return NULL;
    }
    if (semRecurso) *semRecurso = 0;
  }
  return corpo;
}

// The extra ids of ONE add-on (streamIdsExtras) on their own thread, at the same time as the request by the item's id: a slow
// aggregator (AIOStreams waits for its scrapers on every request) does not add the two times together, and whatever comes in by
// the item's id goes to the screen first. `ac` 1 = the thread chooses the ids (the ARM may take time); 0 = `extra[xi..]` already chosen.
typedef struct {
  Consulta *c;
  const AddonPedido *a;
  Uint32 inicio;
  int prazoS, ac, nExtra, xi;
  char extra[ARM_COLS + 1][ARM_ALT_TAM];
  Stream *l;
  int n, respondeu;
} IdsExtras;
static int arrayDeFontesCompleto(const char *corpo);
static void *fioIdsExtras(void *u) {
  IdsExtras *x = u;
  char url[NV_ADDON_PEDIDO_MAX], idX[3 * IDCANAL_LONGO_MAX + 1];
  if (x->ac == 1) { x->nExtra = streamIdsExtras(x->c, x->a, 1, x->extra); x->xi = 0; }
  for (; x->xi < x->nExtra && !consultaCancelada(x->c); x->xi++) {
    char *cx;
    Stream *ax = NULL;
    int nx, novos = 0, restanteS;
    Uint32 gasto = SDL_GetTicks() - x->inicio;
    if (gasto >= (Uint32)x->prazoS * 1000u) break;
    restanteS = (int)(((Uint32)x->prazoS * 1000u - gasto) / 1000u);
    if (restanteS <= 0) break;
    if (!nv_addon_id(idX, sizeof idX, x->extra[x->xi]) || !idX[0]) continue;
    cx = nv_addon_pedido_coube(x->a->nome, nv_addon_url(url, sizeof url, x->a->base, "/stream/%s/%s.json",
                                 x->c->tipo, idX), sizeof url)
         ? baixarStream(x->a->nome, url, restanteS, NULL) : NULL;
    if (!cx) continue;
    if (x->c->congelada && !arrayDeFontesCompleto(cx)) { free(cx); continue; }
    x->respondeu = 1;
    nx = stream_extrair(cx, x->a->nome, &ax);
    free(cx);
    if (nx > 0) {
      Stream *tmp = realloc(x->l, sizeof(Stream) * (size_t)(x->n + nx));
      if (tmp) {
        x->l = tmp;
        for (int j = 0; j < nx; j++) {
          int dup = 0;
          for (int q = 0; q < x->n + novos && !dup; q++) dup = mesmaFonte(&x->l[q], &ax[j]);
          if (!dup) x->l[x->n + novos++] = ax[j];
        }
        x->n += novos;
      }
    }
    free(ax);
    printf("[addons] %s: %d fontes pelo id %s\n", x->a->nome, novos, x->extra[x->xi]);
  }
  return NULL;
}
// Appends to the end of `*l` (with `*n`) what the thread brought, and the item request does not. Returns how many entered.
static int idsExtrasJuntar(IdsExtras *x, Stream **l, int *n) {
  int novos = 0;
  if (x->n > 0) {
    Stream *tmp = realloc(*l, sizeof(Stream) * (size_t)(*n + x->n));
    if (tmp) {
      *l = tmp;
      for (int j = 0; j < x->n; j++) {
        int dup = 0;
        for (int q = 0; q < *n && !dup; q++) dup = mesmaFonte(&(*l)[q], &x->l[j]);
        if (!dup) (*l)[*n + novos++] = x->l[j];
      }
      *n += novos;
    }
  }
  free(x->l); x->l = NULL; x->n = 0;
  return novos;
}

static void *fioFontes(void *u) {
  Consulta *c = u;
  for (;;) {
    int meu, i, n, prazoS;
    const AddonPedido *origem;
    char url[NV_ADDON_PEDIDO_MAX], idUrl[3 * IDCANAL_LONGO_MAX + 1], *corpo;
    const char *t1;
    const char *tipos[7];
    int nTipos;
    Stream *achados;
    pthread_mutex_lock(&c->trava);
    if (c->proxBalde >= c->nBaldes) { pthread_mutex_unlock(&c->trava); return NULL; }
    meu = c->proxBalde++;
    pthread_mutex_unlock(&c->trava);
    // Cancellation between one add-on and another: the download in progress is not interrupted (libcurl), but the next one does not start.
    if (consultaCancelada(c)) continue;
    i = c->baldes[meu].idx; origem = &c->origens[i];
    if (!origem->ativo) continue;   // switched off in the account: never queried
    if (!resolverStream(c, i)) continue;
    if (semStreamSondado(c, i)) continue;   // the probe finished after the buckets
    // The id that the add-on serves. Movie/series of anime: if its /stream declares other prefixes and not the item's, the SAME episode
    // goes out under the id it speaks (streamIdsExtras); without a translation, the item's id as always.
    const char *primario = c->id;
    char extra[ARM_COLS + 1][ARM_ALT_TAM];
    int nExtra = 0, xi = 0, ac = -1;
    int vod = !strcmp(c->tipo, "movie") || !strcmp(c->tipo, "series");
    if (vod) ac = streamAceita(origem, c->id);
    if (ac == 0) {
      nExtra = streamIdsExtras(c, origem, 0, extra);
      if (!nExtra) { c->baldes[meu].respondeu = 1; continue; }
      primario = extra[0]; xi = 1;
    }
    IdsExtras ex;
    pthread_t exFio;
    int exVivo = 0, exUsar = ac == 1 || (ac == 0 && nExtra > 1), publicados = 0;
    // Id codificado como o Nuvio web (nv_addon_id): "tt123:1:2" sai igual.
    { char longo[IDCANAL_LONGO_MAX + 1];   // apelido de canal longo (idcanal.h)
      if (!nv_addon_id(idUrl, sizeof idUrl, idcanal_longo(primario, longo, sizeof longo)) || !idUrl[0]) {
        printf("[addons] %s: stream build error (invalid or oversized ID; request not sent)\n", origem->nome);
        continue;
      } }
    // #588: preserve the clicked type, then the exact catalog type, before
    // legacy channel names. Movie/series requests keep their single type.
    t1 = c->tipo;
    tipos[0] = t1; tipos[1] = origem->tipoCanal;
    tipos[2] = "channel"; tipos[3] = "tv"; tipos[4] = "channels";
    tipos[5] = "live"; tipos[6] = "iptv";
    nTipos = !strcmp(t1, "movie") || !strcmp(t1, "series") ? 1 : 7;
    // Query deadline (c->timeout): 30 s for movie/series, 12 s for channel and prefetch. See ADD_PRAZO_VOD_S in consultar().
    prazoS = prazoDoAddon(c, i);
    Uint32 inicioAddon = SDL_GetTicks();
    if (exUsar) {
      memset(&ex, 0, sizeof ex);
      ex.c = c; ex.a = origem; ex.inicio = inicioAddon; ex.prazoS = prazoS; ex.ac = ac;
      ex.nExtra = nExtra; ex.xi = xi;
      memcpy(ex.extra, extra, sizeof ex.extra);
      exVivo = pthread_create(&exFio, NULL, fioIdsExtras, &ex) == 0;
    }
    int semRecurso = -1, semRecursoAlt = -1;
    corpo = nv_addon_pedido_coube(origem->nome, nv_addon_url(url, sizeof url, origem->base, "/stream/%s/%s.json",
                                    t1, idUrl), sizeof url) && idUrl[0]
            ? baixarStream(origem->nome, url, prazoS, &semRecurso) : NULL;
    if (consultaCancelada(c)) {
      if (exVivo) pthread_join(exFio, NULL);
      if (exUsar) free(ex.l);
      free(corpo); break;
    }
    if (c->congelada && corpo && !arrayDeFontesCompleto(corpo)) { free(corpo); corpo = NULL; }
    achados = NULL; n = 0;
    if (corpo) n = stream_extrair(corpo, origem->nome, &achados);
    // Retry the remaining type names after an empty or failed response.
    //
    // MEASURED on 18/09 against a report's add-on ("channel appears in the guide and does not open", with "Could not open the
    // source" on screen):
    //   /stream/tv/meufutebol:premiereclubes.json       -> 200
    //   /stream/channel/meufutebol:premiereclubes.json  -> 404
    // Its manifest declares "types":["tv"]. The app ALWAYS asked for "channel" (app.c), so the response was 404, "sem resposta"
    // (no response), no source, and the error showed without the player ever having tried.
    //
    // Swapping "channel" for "tv" only moves the defect to whoever uses the other name. So the SECOND name is asked of the add-on
    // that did not bring a source with the first one, AND "DID NOT BRING" INCLUDES THE EMPTY LIST, not just the lack of a
    // response (issue #112). MEASURED on 22/09 with curl against FrostView TV, manifest "types":["channel"]:
    //   /stream/tv/cs:channel:axn.json       -> 200 {"streams":[]}  (14 bytes)
    //   /stream/channel/cs:channel:axn.json  -> 200 with 4 sources
    // The empty 200 went through the old `if (!corpo)`, the second name was never asked, and EVERY FrostView channel gave "no
    // source serves": on both targets, because this path has no platform branch (the #112 log is from a Samsung, but the URL is
    // built the same way on LG). With and without Origin: null and User-Agent the response is the same, byte for byte.
    for (int t = 1; t < nTipos && n <= 0 && !consultaCancelada(c); t++) {
      const char *t2 = tipos[t];
      int repetido = 0;
      if (!t2[0]) continue;
      for (int k = 0; k < t; k++)
        if (!strcmp(t2, tipos[k])) { repetido = 1; break; }
      if (repetido) continue;
      // The transport takes whole seconds: never round past the shared deadline.
      Uint32 gasto = SDL_GetTicks() - inicioAddon;
      if (gasto >= (Uint32)prazoS * 1000u) break;
      int restanteS = ((Uint32)prazoS * 1000u - gasto) / 1000u;
      if (restanteS <= 0) break;
      char *alt;
      alt = nv_addon_pedido_coube(origem->nome, nv_addon_url(url, sizeof url, origem->base, "/stream/%s/%s.json",
                                    t2, idUrl), sizeof url) && idUrl[0]
            ? baixarStream(origem->nome, url, restanteS, &semRecursoAlt) : NULL;
      if (consultaCancelada(c)) {
        if (exVivo) pthread_join(exFio, NULL);
        if (exUsar) free(ex.l);
        free(alt); free(corpo); free(achados); return NULL;
      }
      if (c->congelada && alt && !arrayDeFontesCompleto(alt)) { free(alt); alt = NULL; }
      if (alt) {
        Stream *a2 = NULL;
        int n2 = stream_extrair(alt, origem->nome, &a2);
        // The second only replaces the first when it brings a source, or when the first did not respond at all: a 404 on the second
        // name does not erase the "responded empty" of the first, which is what the error message is going to cite.
        if (n2 > 0 || !corpo) {
          free(achados); free(corpo);
          achados = a2; n = n2; corpo = alt;
          semRecurso = semRecursoAlt;
          printf("[addons] %s: respondeu como \"%s\" (nao como \"%s\")\n",
                 origem->nome, t2, t1);
        } else { free(a2); free(alt); }
      }
    }
    // The same episode by the id of the other family that the add-on accepts (Torrentio, AIOStreams: "tt" and "kitsu"). What has
    // already come in by the item's id goes to the screen while the other request finishes; afterwards only sources that have not
    // come in yet are added.
    if (exUsar) {
      if (exVivo && c->progresso && corpo && n > 0) {
        fonteAddonCarimbar(achados, n, i, origem->base);
        progMarcarSessao(c->sessao, i, achados, n, 1);
        publicados = n;
      }
      if (exVivo) pthread_join(exFio, NULL);
      else fioIdsExtras(&ex);
      if (consultaCancelada(c)) { free(ex.l); free(corpo); free(achados); return NULL; }
      { int novos = idsExtrasJuntar(&ex, &achados, &n);
        if (novos > 0) printf("[addons] %s: +%d fontes pelos ids do mesmo titulo\n", origem->nome, novos); }
      if (!corpo && ex.respondeu) corpo = strdup("{\"streams\":[]}");
    }
    // 200 WITHOUT the "streams" array from a channel add-on whose manifest only declares live content (capPresumida + soVivo, see
    // capacidadesDoManifesto): it counts as "responded empty", not as a failure. Presumed without that declaration, it follows the
    // usual rule: a response without the resource is an error, with no exception.
    if (!corpo && semRecurso == 1 && origem->capPresumida && origem->soVivo)
      corpo = strdup("{\"streams\":[]}");
    if (!corpo) {
      free(achados);
      printf("[addons] %s: stream query failed (%u ms, budget %d s; reason above)\n",
             origem->nome, (unsigned)(SDL_GetTicks() - inicioAddon), prazoS);
      // Gives up for good when there is no second chance ahead: the same rule as segundaChance (mudoSeg is still the previous query's here).
      if (c->progresso)
        progMarcarSessao(c->sessao, i, NULL, 0, c->rodada == 2 || semSegunda(origem) ? 3 : 1);
      continue;
    }
    fonteAddonCarimbar(achados, n, i, origem->base);
    if (c->progresso) progMarcarSessao(c->sessao, i, n > publicados ? achados + publicados : NULL,
                                       n - publicados, 2);
    c->baldes[meu].respondeu = 1;
    c->baldes[meu].ms = (unsigned)(SDL_GetTicks() - c->inicio);
    c->baldes[meu].n = n;
    c->baldes[meu].achados = achados;
    // EACH ADD-ON'S TIME IN THE LOG (#221): without it, the D1 only gave the query's total, and "who is holding it up" had to be
    // guessed from the order of the lines.
    printf("[addons] %s: %d fontes (%u bytes, %u ms)\n",
           origem->nome, c->baldes[meu].n, (unsigned)strlen(corpo),
           (unsigned)(SDL_GetTicks() - c->inicio));
    free(corpo);
  }
  return NULL;
}

// --- saude por addon (ver addons_fora_do_ar) ------------------------------------
static pthread_mutex_t foraTrava = PTHREAD_MUTEX_INITIALIZER;
static char foraNome[64];
static unsigned foraSeq;
static void foraAnotar(const char *nome) {
  pthread_mutex_lock(&foraTrava);
  snprintf(foraNome, sizeof foraNome, "%s", nome ? nome : "");
  foraSeq++;
  pthread_mutex_unlock(&foraTrava);
}
unsigned addons_fora_do_ar(char *nome, unsigned tam) {
  unsigned s;
  pthread_mutex_lock(&foraTrava);
  s = foraSeq;
  if (nome && tam) snprintf(nome, tam, "%s", foraNome);
  pthread_mutex_unlock(&foraTrava);
  return s;
}

// SECOND CHANCE (#182: "addons sometimes not loading, I must reload source a few times to see the addon fetch (AIOStreams)").
// An add-on that aggregates several scrapers (AIOStreams) takes longer than 12 s on the first query for a title and responds
// quickly on the next one, because it has already stored the result. This is what the owner did by hand with Recarregar. The
// list was published without it, and nothing asked it again. Now whoever did NOT respond (timeout or error; an empty list counts
// as a response) is asked ONE more time, in parallel, with 20 s (30 s for movie/series, #202), before the list is published. The
// cost is limited: an add-on that fails both rounds two queries in a row stops getting the second chance (mudoSeg).
static void segundaChance(Consulta *c, int fios) {
  Consulta c2;
  int q, m = 0, criados = 0, pulados = 0;
  pthread_t f[ADD_FIOS];
  int *orig;
  if (consultaCancelada(c)) return;
  orig = calloc((size_t)c->nBaldes, sizeof *orig);
  memset(&c2, 0, sizeof c2);
  c2.baldes = calloc((size_t)c->nBaldes, sizeof(BaldeFonte));
  if (!orig || !c2.baldes) { free(orig); free(c2.baldes); return; }
  for (q = 0; q < c->nBaldes; q++) {
    int i = c->baldes[q].idx;
    if (c->baldes[q].respondeu || semStreamSondado(c, i)) continue;
    if (semSegunda(&c->origens[i])) { pulados++; continue; }
    c2.baldes[m].idx = i; orig[m++] = q;
  }
  if (m > 0) {
    c2.origens = c->origens; c2.nOrigens = c->nOrigens; c2.sessao = c->sessao; c2.versao = c->versao;
    c2.id = c->id; c2.tipo = c->tipo; c2.arm = c->arm;
    c2.nBaldes = m; c2.cancelado = c->cancelado; c2.ctx = c->ctx;
    c2.timeout = c->timeout > 20 ? c->timeout : 20;
    c2.progresso = c->progresso; c2.rodada = 2; c2.inicio = c->inicio;
    pthread_mutex_init(&c2.trava, NULL);
    printf("[addons] %d sem resposta: segunda tentativa (%d s%s)", m, c2.timeout,
           pulados ? "; " : "");
    if (pulados) printf("%d mudo(s) seguidos pulado(s)", pulados);
    printf("\n");
    fflush(stdout);
    if (fios > ADD_FIOS) fios = ADD_FIOS;
    for (q = 0; q < fios && q < m; q++)
      if (pthread_create(&f[criados], NULL, fioFontes, &c2) == 0) criados++;
    if (!criados) fioFontes(&c2);
    for (q = 0; q < criados; q++) pthread_join(f[q], NULL);
    for (q = 0; q < m; q++) {
      if (!c2.baldes[q].respondeu) continue;
      c->baldes[orig[q]] = c2.baldes[q];
      printf("[addons] %s: respondeu na segunda tentativa\n", c2.origens[c2.baldes[q].idx].nome);
    }
    pthread_mutex_destroy(&c2.trava);
  }
  free(c2.baldes); free(orig);
}

// ONE MORE SOURCE OF SOURCES: the Nuvio plugins (plugins.c, F09), linked by pointer to this module so that it keeps
// compiling on its own in the tests. It runs on its own thread AT THE SAME TIME as the add-ons; each scraper enters the
// sheet as one more origin (progMarcarEx), and the final list adds its sources after those of the add-ons, with the
// scraper's name as the provider.
// Up to two origins (the Nuvio plugins and the Plex server matched by IMDb/TMDB), each on its own thread: the fast Plex
// query does not wait for the scrapers, and the scrapers do not hold up the server's sources. The lists add up in registration order.
#define ORIGENS_EXTRA_MAX 2
static OrigemExtra origensExtra[ORIGENS_EXTRA_MAX];
static int (*origensExtraAtiva[ORIGENS_EXTRA_MAX])(void);
static OrigemPreparoOps origensExtraPreparo[ORIGENS_EXTRA_MAX];
static int nOrigensExtra;
void addons_definir_origem_extra(OrigemExtra f, int (*ativa)(void)) {
  int i;
  if (!f) return;
  for (i = 0; i < nOrigensExtra; i++)
    if (origensExtra[i] == f) { origensExtraAtiva[i] = ativa; return; }
  if (nOrigensExtra < ORIGENS_EXTRA_MAX) {
    origensExtra[nOrigensExtra] = f;
    origensExtraAtiva[nOrigensExtra] = ativa;
    nOrigensExtra++;
  }
}
static int origemExtraViva(int i) {
  return origensExtra[i] && origensExtraAtiva[i] && origensExtraAtiva[i]();
}
void addons_definir_origem_extra_preparo(OrigemExtra f, const OrigemPreparoOps *ops) {
  for (int i = 0; i < nOrigensExtra; i++) if (origensExtra[i] == f) {
    origensExtraPreparo[i] = ops ? *ops : (OrigemPreparoOps){0};
    return;
  }
}
int addons_origem_extra_ativa(void) {
  int i;
  for (i = 0; i < nOrigensExtra; i++) if (origemExtraViva(i)) return 1;
  return 0;
}

typedef struct {
  const char *id, *tipo;
  int (*cancelado)(void *); void *ctx;
  int progresso;
  uint64_t sessao;
  Stream *l; int n;
  _Atomic int pendentes, incompleta;
} PedidoExtra;
typedef struct {
  PedidoExtra *pai;
  OrigemExtra f;
  Stream *l; int n, indice;
  // Callbacks from distinct scrapers write distinct lines; the final read happens only after the origin finishes and joins its workers.
  char chaves[ADD_EXTRA_MAX][FONTEFALHA_CHAVE];
} UmaOrigem;
static int cancelaExtra(void *u) {
  PedidoExtra *p = u;
  return !nv_perfil_sessao_atual(p->sessao) || (p->cancelado && p->cancelado(p->ctx));
}
static void avisoExtra(void *u, int k, const char *nome, const char *id,
                       int estado, const void *fontes, int n) {
  UmaOrigem *o = u;
  PedidoExtra *p = o->pai;
  if (cancelaExtra(p)) return;
  if (fontes && n > 0 && k >= 0 && k < ADD_EXTRA_MAX) {
    const Stream *s = fontes;
    if (s->addonChave[0]) snprintf(o->chaves[k], sizeof o->chaves[k], "%s", s->addonChave);
    else fonteExtraChave(s, o->chaves[k], sizeof o->chaves[k]);
  }
  // Each part announces its start (1) and its end (2/3), including in the prefetch.
  // Atomic counters cover parallel scrapers and the indices of distinct origins.
  if (estado == 1) atomic_fetch_add(&p->pendentes, 1);
  if (estado == 2 || estado == 3) atomic_fetch_sub(&p->pendentes, 1);
  if (estado == 3) atomic_store(&p->incompleta, 1);
  if (!p->progresso) return;
  // A scraper that finished (2) or gave up (3) goes into the latency memory.
  if ((estado == 2 || estado == 3) && nome && !(cancelaExtra(p)))
    if (nv_perfil_sessao_travar(p->sessao)) {
      char chave[32]; chaveEstatistica(nome, 1, chave);
      addonstats_registrar(chave, (unsigned)(SDL_GetTicks() - progInicio), estado == 2);
      nv_perfil_sessao_destravar();
    }
  if (nv_perfil_sessao_travar(p->sessao)) {
    progMarcarEx(k, nome, id, (const Stream *)fontes, n, estado);
    nv_perfil_sessao_destravar();
  }
}
static void *fioUmaOrigem(void *u) {
  UmaOrigem *o = u;
  o->n = o->f(o->pai->id, o->pai->tipo, cancelaExtra, o->pai, avisoExtra, o, &o->l);
  for (int i = 0; o->l && i < o->n; i++) {
    int ordem = o->indice;
    fonteExtraCarimbar(&o->l[i], 1, ordem);
    if (o->l[i].addonChave[0])
      for (int k = 0; k < ADD_EXTRA_MAX; k++)
        if (!strcmp(o->l[i].addonChave, o->chaves[k])) { ordem = k; break; }
    o->l[i].addonOrdem = ADD_MAX + ordem;
  }
  // ponytail: zero can also be a failure without callbacks (Plex/TMDB).
  // Do not cache until the origins can tell a failure from an empty response.
  if (o->n <= 0) atomic_store(&o->pai->incompleta, 1);
  return NULL;
}
static void *fioExtra(void *u) {
  PedidoExtra *p = u;
  UmaOrigem o[ORIGENS_EXTRA_MAX];
  pthread_t f[ORIGENS_EXTRA_MAX];
  int vivo[ORIGENS_EXTRA_MAX], i, total = 0;
  memset(o, 0, sizeof o);
  for (i = 0; i < nOrigensExtra; i++) {
    vivo[i] = 0;
    if (!origemExtraViva(i)) continue;
    o[i].pai = p; o[i].f = origensExtra[i]; o[i].indice = i;
    // A ultima origem roda neste fio; as anteriores em fios proprios.
    if (i + 1 < nOrigensExtra) {
      pthread_attr_t a;
      pthread_attr_init(&a);
      pthread_attr_setstacksize(&a, 512u * 1024);
      vivo[i] = pthread_create(&f[i], &a, fioUmaOrigem, &o[i]) == 0;
      pthread_attr_destroy(&a);
      if (!vivo[i]) fioUmaOrigem(&o[i]);
    } else fioUmaOrigem(&o[i]);
  }
  for (i = 0; i < nOrigensExtra; i++) {
    if (vivo[i]) pthread_join(f[i], NULL);
    if (o[i].n > 0) total += o[i].n;
  }
  if (total > 0) {
    Stream *l = malloc(sizeof(Stream) * (size_t)total);
    int k = 0;
    if (l) {
      for (i = 0; i < nOrigensExtra; i++)
        if (o[i].n > 0) { memcpy(l + k, o[i].l, sizeof(Stream) * (size_t)o[i].n); k += o[i].n; }
      p->l = l; p->n = k;
    }
  }
  // A scraper that the cut-off (30 s) left without a response: silent in this search. A cancelled search proves nothing.
  if (p->progresso && !cancelaExtra(p) && nv_perfil_sessao_travar(p->sessao)) {
    pthread_mutex_lock(&progTrava);
    for (i = 0; i < ADD_EXTRA_MAX; i++)
      if (progEstadoEx[i] == 1 && progNomeEx[i][0]) {
        char chave[32]; chaveEstatistica(progNomeEx[i], 1, chave);
        addonstats_registrar(chave, (unsigned)(SDL_GetTicks() - progInicio), 0);
      }
    pthread_mutex_unlock(&progTrava);
    nv_perfil_sessao_destravar();
  }
  for (i = 0; i < nOrigensExtra; i++) free(o[i].l);
  return NULL;
}

static int consultar(const char *id, const char *tipo, const char *base, int fios,
                     int (*cancelado)(void *), void *ctx, Stream **saida,
                     Resumo *rs, int progresso, uint64_t sessao) {
  Consulta c;
  Stream *achados = NULL;
  int n = 0, i, q;
  PedidoExtra extra;
  pthread_t fioEx;
  int temExtra = 0;
  *saida = NULL;
  if (!id || !*id || !tipo || !*tipo) return 0;
  if (!nv_perfil_sessao_atual(sessao)) return -1;
  memset(&c, 0, sizeof c); c.sessao = sessao;
  c.origens = capturarPedidos(sessao, &c.nOrigens, &c.versao);
  // Only in the broad search: a channel with a known origin asks a single add-on.
  memset(&extra, 0, sizeof extra);
  if (!(base && *base) && addons_origem_extra_ativa()) {
    pthread_attr_t a;
    extra.id = id; extra.tipo = tipo; extra.cancelado = cancelado; extra.ctx = ctx;
    extra.progresso = progresso; extra.sessao = sessao;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512u * 1024);
    temExtra = pthread_create(&fioEx, &a, fioExtra, &extra) == 0;
    pthread_attr_destroy(&a);
    if (!temExtra) fioExtra(&extra);
  }
  if (c.nOrigens <= 0) {
    if (temExtra) pthread_join(fioEx, NULL);
    if (rs) rs->extraIncompleta = extra.pendentes != 0 || extra.incompleta;
    free(c.origens);
    if (!nv_perfil_sessao_atual(sessao) || (cancelado && cancelado(ctx))) { free(extra.l); return -1; }
    if (extra.n > 0) { *saida = extra.l; return extra.n; }
    free(extra.l);
    return 0;
  }
  c.id = id; c.tipo = tipo;
  c.cancelado = cancelado; c.ctx = ctx;
  c.progresso = progresso;
  // Movie/series: the ids of the same title on other sites, on demand (armids.h).
  struct ArmFontes arm;
  memset(&arm, 0, sizeof arm);
  pthread_mutex_init(&arm.trava, NULL);
  if (!strcmp(tipo, "movie") || !strcmp(tipo, "series")) c.arm = &arm;
  // MOVIE/SERIES SEARCH DEADLINE (parity with the official Nuvio, #202). The Nuvio web waits 60 s per add-on
  // (streamRepository, STREAM_SOURCE_REQUEST_TIMEOUT_MS) in a single request. Here it was 12 s and, for whoever did not
  // respond, a NEW request of 20 s: an add-on that scrapes indexers on the spot (StreamFusion, WAStream, Comet without cache)
  // was cut off in the middle of the work and asked again from scratch. .tpk log (2.0.0): "StreamFusionReborn falha 28 ...
  // after 12002 milliseconds with 0 bytes", and only the second round brought a source. With the list published gradually
  // (#221), the long deadline does not hold back whoever has already responded, and the automatic source has its own deadline
  // (fonteauto). Live channel and prefetch stay at 12 s.
  c.timeout = progresso ? ADD_PRAZO_VOD_S : 12;
  c.inicio = SDL_GetTicks();
  pthread_mutex_init(&c.trava, NULL);
  c.baldes = calloc((size_t)c.nOrigens, sizeof(BaldeFonte));
  if (c.baldes) {
    // ONLY THE ORIGIN ADD-ON, when it is known which one it is. Comparison by normalised base: "<base>" and
    // "<base>/manifest.json" are the same add-on.
    if (base && *base) {
      char alvo[NV_ADDON_URL_MAX], mine[NV_ADDON_URL_MAX];
      baseNormalizada(base, alvo, sizeof alvo);
      for (i = 0; i < c.nOrigens; i++) {
        if (!candidatoStream(&c.origens[i], tipo, id)) continue;
        baseNormalizada(c.origens[i].base, mine, sizeof mine);
        if (!strcmp(mine, alvo)) c.baldes[c.nBaldes++].idx = i;
      }
    }
    // No known origin, or an origin that is not (any more) in the list: everyone, as always. It is better to ask more than to ask no one.
    if (c.nBaldes == 0)
      for (i = 0; i < c.nOrigens; i++)
        if (candidatoStream(&c.origens[i], tipo, id)) c.baldes[c.nBaldes++].idx = i;
  }

  // WHO WAS LEFT OUT, AND WHY (issue #83).
  //
  // An add-on that was not queried prints NOTHING: neither "N fontes" nor "sem resposta". In the user's log it disappears, and
  // "desligado na conta" becomes indistinguishable from "queried and did not respond", which is exactly the doubt of #83 ("either
  // the addons aren't being searched or frostview might be overriding the two others"). MEASURED in the 1.3.12 records on the D1:
  // on id 1383 the PenguPlay manifest says stream=1 and it does not appear in ANY of the seven queries of the session; there is no
  // way to tell from the log whether it was `ativo` or `fonte` that blocked it.
  //
  // ONCE PER LIST VERSION, and not per query: the same response on every title opening would be noise, and the list only changes
  // when it changes.
  //
  // ONLY IN THE BROAD SEARCH. With a known origin (a guide channel) the query goes to a single add-on on purpose, and counting
  // "1 of 16" there would be a false alarm.
  //
  // The two statics are left without a lock on purpose: the prefetch and the real search may both enter here at the same time, and
  // the worst that happens is that the sheet comes out twice. A lock to avoid repeating a log line would cost more than it is worth.
  { static unsigned ultimaFolha;
    static int folhaFeita;
    if (!(base && *base) && (!folhaFeita || ultimaFolha != versaoLista)) {
      ultimaFolha = versaoLista; folhaFeita = 1;
      for (i = 0; i < c.nOrigens; i++) {
        if (c.origens[i].ativo && c.origens[i].sondado && c.origens[i].fonte) continue;
        printf("[addons] fora da busca de fontes: %s (%s)\n", c.origens[i].nome,
               !c.origens[i].ativo ? "desligado" :
               c.origens[i].sondado ? "o manifesto nao declara stream"
                                : "ainda sem manifesto");
      }
      printf("[addons] %d de %d consultados por fonte\n", c.nBaldes, c.nOrigens);
      fflush(stdout);
    } }

  if (progresso && c.baldes && nv_perfil_sessao_travar(sessao)) {
    pthread_mutex_lock(&progTrava);
    for (q = 0; q < c.nBaldes; q++)
      if (c.baldes[q].idx < ADD_MAX) progEstado[c.baldes[q].idx] = 1;
    pthread_mutex_unlock(&progTrava);
    nv_perfil_sessao_destravar();
  }

  if (c.baldes && c.nBaldes > 0) {
    pthread_t f[ADD_FIOS];
    int criados = 0;
    if (fios > ADD_FIOS) fios = ADD_FIOS;
    for (q = 0; q < fios && q < c.nBaldes; q++)
      if (pthread_create(&f[criados], NULL, fioFontes, &c) == 0) criados++;
    if (!criados) fioFontes(&c);          // no threads: serial, same result
    for (q = 0; q < criados; q++) pthread_join(f[q], NULL);
    segundaChance(&c, fios);
    // Joins IN THE ORDER OF THE ADD-ONS, which is the order the owner installed them in.
    for (q = 0; q < c.nBaldes; q++) {
      int k = c.baldes[q].n;
      // Also whoever responded 200 empty: without a stream resource (declared, or only presumed, capPresumida), "came back empty" says
      // nothing. The limit that remains: the probe finishing AFTER this summary.
      if (k <= 0 && semStreamSondado(&c, c.baldes[q].idx)) {
        printf("[addons] %s: o manifesto nao declara stream; fora do resumo da busca\n",
               c.origens[c.baldes[q].idx].nome);
        if (c.progresso && c.baldes[q].idx < ADD_MAX) progMarcarSessao(c.sessao, c.baldes[q].idx, NULL, 0, 0);
        free(c.baldes[q].achados);
        continue;
      }
      // Late work cannot alter the health or retry budget of a new session.
      if (!consultaCancelada(&c) && nv_perfil_sessao_travar(c.sessao)) {
        pthread_mutex_lock(&addonTrava);
        int idx = c.baldes[q].idx;
        const AddonPedido *a = &c.origens[idx];
        if (c.versao == versaoLista && idx < nAddon && !strcmp(addon[idx].base, a->base)) {
          if (c.progresso)
            addonstats_registrar(a->estatistica,
                c.baldes[q].respondeu ? c.baldes[q].ms : (unsigned)(SDL_GetTicks() - c.inicio),
                c.baldes[q].respondeu);
          if (c.baldes[q].respondeu) addon[idx].mudoSeg = 0;
          else if (++addon[idx].mudoSeg == 1 && rs && rs->valido) foraAnotar(a->nome);
        }
        pthread_mutex_unlock(&addonTrava);
        nv_perfil_sessao_destravar();
      }
      if (rs) {
        const char *nome = c.origens[c.baldes[q].idx].nome;
        rs->consultados++;
        if (!c.baldes[q].respondeu) {
          if (!rs->semResposta++) snprintf(rs->mudo, sizeof rs->mudo, "%s", nome);
        } else if (k > 0) rs->comFontes++;
        else if (!rs->responderam++) snprintf(rs->vazio, sizeof rs->vazio, "%s", nome);
      }
      if (k > 0) {
        Stream *tmp = realloc(achados, sizeof(Stream) * (size_t)(n + k));
        if (tmp) { achados = tmp;
          memcpy(achados + n, c.baldes[q].achados, sizeof(Stream) * (size_t)k);
          n += k;
        } else printf("[addons] memoria insuficiente para %d fontes\n", k);
      }
      free(c.baldes[q].achados);
    }
  }
  free(c.baldes); free(c.origens);
  pthread_mutex_destroy(&c.trava);
  pthread_mutex_destroy(&arm.trava);
  if (temExtra) pthread_join(fioEx, NULL);
  if (rs) rs->extraIncompleta = extra.pendentes != 0 || extra.incompleta;
  if (progresso) addonstats_salvar();
  if (extra.n > 0) {
    Stream *tmp = realloc(achados, sizeof(Stream) * (size_t)(n + extra.n));
    if (tmp) { achados = tmp; memcpy(achados + n, extra.l, sizeof(Stream) * (size_t)extra.n); n += extra.n; }
  }
  free(extra.l);
  // If cancelled, the list may be half done: that is not a response, it is garbage.
  if (!nv_perfil_sessao_atual(sessao) || (cancelado && cancelado(ctx))) { free(achados); return -1; }
  if (!progresso) stream_preparar_dica_p2p(achados, n);
  *saida = achados;
  return n;
}

int addons_consultar(const char *id, const char *tipo, const char *base, int fios,
                     int (*cancelado)(void *), void *ctx, Stream **saida) {
  // An incomplete VOD response must not hide the add-on that failed in the next real search. The main search's cache applies the same guard.
  Resumo rs = {0};
  int vod = tipo && !strcmp(tipo, "series");
  int n = consultar(id, tipo, base, fios, cancelado, ctx, saida, vod ? &rs : NULL, 0, nv_perfil_sessao_ler());
  if (vod && (rs.semResposta || rs.extraIncompleta)) { free(*saida); *saida = NULL; return -1; }
  return n;
}

// Independent speculative query. The configuration is copied in the UI, and each child also receives the captured credentials; the
// search in progress, its sources, its latency marks and its plugins stay intact.
typedef AddonPedido AddonCapturado;
typedef struct {
  OrigemExtra origem;
  OrigemPreparoOps ops;
  void *dados;
  int ativa, ordem;
} OrigemCapturada;
struct AddonsConsulta {
  AddonCapturado *addons;
  int n;
  OrigemCapturada extras[ORIGENS_EXTRA_MAX];
  int nExtras;
  unsigned versao;
  DebridContexto debrid;
  uint64_t sessao;
};
AddonsConsulta *addons_consulta_capturar(void) {
  AddonsConsulta *c = calloc(1, sizeof *c);
  if (!c) return NULL;
  c->sessao = nv_perfil_sessao_ler();
  if (!nv_perfil_sessao_travar(c->sessao)) { free(c); return NULL; }
  c->n = nAddon; c->versao = addons_versao();
  debrid_contexto_capturar(&c->debrid);
  if (c->n) c->addons = calloc((size_t)c->n, sizeof *c->addons);
  if (c->n && !c->addons) {
    nv_perfil_sessao_destravar(); free(c); return NULL;
  }
  for (int i = 0; i < c->n; i++) {
    AddonCapturado *a = &c->addons[i];
    copiarPedido(i, a);
  }
  nv_perfil_sessao_destravar();
  // The registry is stable in the UI. Each origin keeps only its own copies; no active account or manifest is queried on the speculative thread.
  c->nExtras = nOrigensExtra;
  for (int i = 0; i < c->nExtras; i++) {
    OrigemCapturada *o = &c->extras[i];
    o->origem = origensExtra[i]; o->ops = origensExtraPreparo[i];
    o->ativa = origemExtraViva(i); o->ordem = i;
    if (!o->ativa) continue;
    if (!o->ops.capturar || !o->ops.atual || !o->ops.consultar || !o->ops.liberar ||
        !(o->dados = o->ops.capturar())) { addons_consulta_liberar(c); return NULL; }
  }
  if (!addons_consulta_atual(c)) { addons_consulta_liberar(c); return NULL; }
  return c;
}
int addons_consulta_atual(const AddonsConsulta *c) {
  if (!c || !nv_perfil_sessao_travar(c->sessao)) return 0;
  int atual = c->versao == addons_versao() && c->n == nAddon;
  for (int i = 0; atual && i < c->n; i++) {
    const AddonCapturado *a = &c->addons[i];
    if (a->ativo != addon[i].ativo || a->fonte != __atomic_load_n(&addon[i].fonte, __ATOMIC_ACQUIRE) ||
        strcmp(a->nome, addon[i].nome) || strcmp(a->base, addon[i].base)) atual = 0;
  }
  nv_perfil_sessao_destravar();
  if (!atual) return 0;
  DebridContexto debridAtual = {0}; debrid_contexto_capturar(&debridAtual);
  if (c->debrid.sessao != debridAtual.sessao || c->debrid.busca != debridAtual.busca ||
      memcmp(c->debrid.chave, debridAtual.chave, sizeof debridAtual.chave)) return 0;
  if (c->nExtras != nOrigensExtra) return 0;
  for (int i = 0; i < c->nExtras; i++) {
    const OrigemCapturada *o = &c->extras[i];
    const OrigemPreparoOps *ops = &origensExtraPreparo[i];
    if (o->origem != origensExtra[i] || o->ativa != origemExtraViva(i) ||
        o->ops.capturar != ops->capturar || o->ops.atual != ops->atual ||
        o->ops.consultar != ops->consultar || o->ops.liberar != ops->liberar ||
        (o->ativa && !o->ops.atual(o->dados))) return 0;
  }
  return nv_perfil_sessao_atual(c->sessao);
}
void addons_consulta_liberar(AddonsConsulta *c) {
  if (!c) return;
  for (int i = 0; i < c->nExtras; i++)
    if (c->extras[i].dados) c->extras[i].ops.liberar(c->extras[i].dados);
  if (c->addons) memset(c->addons, 0, (size_t)c->n * sizeof *c->addons);
  free(c->addons); memset(c, 0, sizeof *c); free(c);
}
typedef struct {
  const AddonsConsulta *snapshot;
  const char *id, *tipo;
  int (*cancelado)(void *); void *ctx;
  int proximo;
  BaldeFonte *baldes;
  struct ArmFontes arm;
  pthread_mutex_t trava;
} ConsultaCapturada;
// An error/truncation page is not equivalent to {"streams":[]}.
static int arrayDeFontesCompleto(const char *corpo) {
  if (!corpo) return 0;
  const char *ini = pulaEspaco(corpo), *fim = js_fim(ini);
  if (*ini != '{' || !fim || fim <= ini || fim[-1] != '}' || *pulaEspaco(fim)) return 0;
  int profundidade = 0;
  for (const char *p = ini; p < fim; p++) {
    if (*p == '"') {
      const char *chave = p + 1, *fecha = chave;
      while (fecha < fim && *fecha != '"') {
        if (*fecha == '\\' && fecha + 1 < fim) fecha++;
        fecha++;
      }
      if (fecha >= fim) return 0;
      const char *v = pulaEspaco(fecha + 1);
      if (profundidade == 1 && fecha - chave == 7 && !memcmp(chave, "streams", 7) && *v == ':') {
        v = pulaEspaco(v + 1); const char *af = js_fim(v);
        if (*v != '[' || !af || af <= v || af > fim || af[-1] != ']') return 0;
        const char *q = pulaEspaco(v + 1);
        while (q < af - 1) {
          const char *of = js_fim(q);
          if (*q != '{' || !of || of <= q || of > af - 1 || of[-1] != '}') return 0;
          q = pulaEspaco(of);
          if (q == af - 1) break;
          if (*q != ',') return 0;
          q = pulaEspaco(q + 1); if (q == af - 1) return 0;
        }
        return q == af - 1;
      }
      p = fecha;
    } else if (*p == '{' || *p == '[') profundidade++;
    else if (*p == '}' || *p == ']') profundidade--;
  }
  return 0;
}
int addons_consulta_filme(const AddonsConsulta *c, const char *id,
                          int (*cancelado)(void *), void *ctx) {
  if (!c || !id || !*id) return -1;
  Uint32 inicio = SDL_GetTicks();
  int resultado = 0;
  for (int i = 0; i < c->n; i++) {
    if (!nv_perfil_sessao_atual(c->sessao) || (cancelado && cancelado(ctx)) ||
        SDL_GetTicks() - inicio >= 15000u) return -1;
    const AddonCapturado *a = &c->addons[i];
    if (!a->ativo || !a->fonte) continue;
    char url[NV_ADDON_PEDIDO_MAX], idUrl[768];
    if (!nv_addon_id(idUrl, sizeof idUrl, id) ||
        !nv_addon_url(url, sizeof url, a->base, "/stream/movie/%s.json", idUrl)) continue;
    // ponytail: one request, at most five seconds; whole movie at most 15 s.
    Uint32 gasto = SDL_GetTicks() - inicio;
    if (gasto >= 15000u) return -1;
    int restante = (int)((15000u - gasto) / 1000u);
    if (restante <= 0) return -1;
    // Background check: a huge add-on answer is cut off (and rejected as an
    // incomplete array) instead of growing memory during playback.
    RedeControle teto = { 2L * 1024 * 1024, NULL };
    RedeMedida medida;
    char *corpo = rede_baixar_medido_controle(url, restante < 5 ? restante : 5, NULL, &teto, &medida);
    if (!nv_perfil_sessao_atual(c->sessao) || (cancelado && cancelado(ctx))) { free(corpo); return -1; }
    if (medida.limitado || !arrayDeFontesCompleto(corpo)) { free(corpo); resultado = -1; continue; }
    Stream *fontes = NULL;
    debrid_contexto_entrar(&c->debrid);
    int n = stream_extrair(corpo, a->nome, &fontes), disponivel = 0;
    free(corpo);
    for (int k = 0; k < n; k++) if (stream_fonte_disponivel(&fontes[k])) { disponivel = 1; break; }
    debrid_contexto_sair();
    free(fontes);
    if (disponivel) return 1;
  }
  return resultado;
}

static void *fioConsultaCapturada(void *u) {
  ConsultaCapturada *c = u;
  debrid_contexto_entrar(&c->snapshot->debrid);
  for (;;) {
    pthread_mutex_lock(&c->trava);
    int i = c->proximo++;
    pthread_mutex_unlock(&c->trava);
    if (i >= c->snapshot->n) break;
    if (!nv_perfil_sessao_atual(c->snapshot->sessao) || (c->cancelado && c->cancelado(c->ctx))) break;
    AddonPedido *a = &c->snapshot->addons[i];
    if (!candidatoStream(a, c->tipo, c->id)) { c->baldes[i].respondeu = 1; continue; }
    // Use Detail's exact namespace translation, type and configured provider URL.
    BaldeFonte balde = { .idx = i };
    Consulta pedido = { .id = c->id, .tipo = c->tipo, .baldes = &balde, .nBaldes = 1,
      .cancelado = c->cancelado, .ctx = c->ctx, .timeout = 12,
      .origens = c->snapshot->addons, .nOrigens = c->snapshot->n,
      .sessao = c->snapshot->sessao, .congelada = 1, .arm = &c->arm };
    pthread_mutex_init(&pedido.trava, NULL);
    fioFontes(&pedido);
    if (!balde.respondeu && !consultaCancelada(&pedido)) {
      pedido.proxBalde = 0;
      fioFontes(&pedido);
    }
    pthread_mutex_destroy(&pedido.trava);
    c->baldes[i] = balde;
  }
  debrid_contexto_sair();
  return NULL;
}
typedef struct {
  ConsultaCapturada *pai;
  const OrigemCapturada *origem;
  Stream *fontes;
  int n;
  _Atomic int pendentes, incompleta;
  char chaves[ADD_EXTRA_MAX][FONTEFALHA_CHAVE];
} ResultadoExtraCapturado;
static int cancelaConsultaCapturada(void *u) {
  ConsultaCapturada *c = u;
  if (!nv_perfil_sessao_atual(c->snapshot->sessao)) return 1;
  return c->cancelado && c->cancelado(c->ctx);
}
static void avisoExtraCapturado(void *u, int k, const char *nome, const char *id,
                                int estado, const void *fontes, int n) {
  ResultadoExtraCapturado *o = u;
  (void)nome; (void)id;
  if (fontes && n > 0 && k >= 0 && k < ADD_EXTRA_MAX) {
    const Stream *s = fontes;
    if (s->addonChave[0]) snprintf(o->chaves[k], sizeof o->chaves[k], "%s", s->addonChave);
    else fonteExtraChave(s, o->chaves[k], sizeof o->chaves[k]);
  }
  if (estado == 1) atomic_fetch_add(&o->pendentes, 1);
  if (estado == 2 || estado == 3) atomic_fetch_sub(&o->pendentes, 1);
  if (estado == 3) atomic_store(&o->incompleta, 1);
}
static void *fioExtraCapturado(void *u) {
  ResultadoExtraCapturado *o = u;
  if (cancelaConsultaCapturada(o->pai)) { o->n = -1; return NULL; }
  debrid_contexto_entrar(&o->pai->snapshot->debrid);
  o->n = o->origem->ops.consultar(o->origem->dados, o->pai->id, o->pai->tipo,
                                cancelaConsultaCapturada, o->pai,
                                avisoExtraCapturado, o, &o->fontes);
  debrid_contexto_sair();
  if (o->n < 0 || (o->n > 0 && !o->fontes) || atomic_load(&o->pendentes) ||
      cancelaConsultaCapturada(o->pai)) atomic_store(&o->incompleta, 1);
  for (int i = 0; o->fontes && i < o->n; i++) {
    int ordem = o->origem->ordem;
    fonteExtraCarimbar(&o->fontes[i], 1, ordem);
    if (o->fontes[i].addonChave[0])
      for (int k = 0; k < ADD_EXTRA_MAX; k++)
        if (!strcmp(o->fontes[i].addonChave, o->chaves[k])) { ordem = k; break; }
    o->fontes[i].addonOrdem = ADD_MAX + ordem;
  }
  return NULL;
}
int addons_consulta_consultar(const AddonsConsulta *snapshot, const char *id, const char *tipo,
                              int fios, int (*cancelado)(void *), void *ctx, void *saida) {
  Stream **out = saida;
  if (!out) return -1;
  *out = NULL;
  if (!snapshot || !id || !*id || !tipo || !*tipo) return -1;
  ConsultaCapturada c = {0};
  c.snapshot = snapshot; c.id = id; c.tipo = tipo; c.cancelado = cancelado; c.ctx = ctx;
  if (cancelaConsultaCapturada(&c)) return -1;
  if (snapshot->n) {
    c.baldes = calloc((size_t)snapshot->n, sizeof *c.baldes);
    if (!c.baldes) return -1;
  }
  pthread_mutex_init(&c.trava, NULL);
  pthread_mutex_init(&c.arm.trava, NULL);
  // The extra origins start together with the add-on fanout, never after it.
  ResultadoExtraCapturado extras[ORIGENS_EXTRA_MAX] = {0};
  pthread_t fe[ORIGENS_EXTRA_MAX]; int extraVivo[ORIGENS_EXTRA_MAX] = {0};
  for (int i = 0; i < snapshot->nExtras; i++) {
    if (!snapshot->extras[i].ativa) continue;
    extras[i].pai = &c; extras[i].origem = &snapshot->extras[i];
    pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 512u * 1024);
    extraVivo[i] = pthread_create(&fe[i], &a, fioExtraCapturado, &extras[i]) == 0;
    pthread_attr_destroy(&a);
    if (!extraVivo[i]) fioExtraCapturado(&extras[i]);
  }
  pthread_t f[ADD_FIOS]; int vivos = 0;
  if (fios < 1) fios = 1; if (fios > ADD_FIOS) fios = ADD_FIOS;
  for (int i = 0; snapshot->n && i < fios; i++)
    if (pthread_create(&f[vivos], NULL, fioConsultaCapturada, &c) == 0) vivos++;
  if (snapshot->n && !vivos) fioConsultaCapturada(&c);
  for (int i = 0; i < vivos; i++) pthread_join(f[i], NULL);
  for (int i = 0; i < snapshot->nExtras; i++) if (extraVivo[i]) pthread_join(fe[i], NULL);
  int total = 0, incompleta = cancelaConsultaCapturada(&c);
  for (int i = 0; i < snapshot->n; i++) {
    if (!c.baldes[i].respondeu) incompleta = 1;
    if (c.baldes[i].n > 0) total += c.baldes[i].n;
  }
  for (int i = 0; i < snapshot->nExtras; i++) {
    if (atomic_load(&extras[i].incompleta)) incompleta = 1;
    if (extras[i].n > 0) total += extras[i].n;
  }
  Stream *resultado = !incompleta && total ? malloc((size_t)total * sizeof *resultado) : NULL;
  if (total && !resultado) incompleta = 1;
  int n = 0;
  for (int i = 0; i < snapshot->n; i++) {
    if (!incompleta && c.baldes[i].n > 0) {
      memcpy(resultado + n, c.baldes[i].achados, (size_t)c.baldes[i].n * sizeof *resultado);
      n += c.baldes[i].n;
    }
    free(c.baldes[i].achados);
  }
  // Mesma ordem foreground: addons instalados, depois origem/scraper.
  for (int i = 0; i < snapshot->nExtras; i++) {
    if (!incompleta && extras[i].n > 0) {
      memcpy(resultado + n, extras[i].fontes, (size_t)extras[i].n * sizeof *resultado);
      n += extras[i].n;
    }
    free(extras[i].fontes);
  }
  free(c.baldes); pthread_mutex_destroy(&c.trava);
  pthread_mutex_destroy(&c.arm.trava);
  if (incompleta) { free(resultado); return -1; }
  *out = resultado; return n;
}

// Casa (2026-12-18): "Test add-on sources" (Reddit request: find and switch off dead add-ons without listing them by hand
// in the sources sheet). Asks ONE add-on of a captured snapshot for the streams of a well-known title, through the same
// fioFontes path as the real search (same URL, ids, parsing, debrid context). BLOCKS: call it from a worker. Movie
// tt0111161 when the add-on declares movie streams, else series tt0903747 S1E1. Returns the number of sources (>= 0, may be
// 0), -1 = no usable response (error, timeout or truncated), -2 = cancelled or the profile session changed, -3 = the
// add-on does not serve the test titles (off, no stream resource, other types). *ms gets the elapsed time. The count is of
// sources PARSED from the answer (before the app's own filters); *uteis, when given, is how many of them the app would
// actually offer (stream_fonte_disponivel), so a torrent add-on without debrid is not mistaken for a dead one.
int addons_consulta_n(const AddonsConsulta *snapshot) { return snapshot ? snapshot->n : 0; }
// Casa (2026-12-18): add-on i of the SNAPSHOT (not of the live list): 1 when it is on and may serve streams; copies its address.
int addons_consulta_stream(const AddonsConsulta *snapshot, int i, char *base, unsigned tam) {
  if (!snapshot || i < 0 || i >= snapshot->n || !snapshot->addons[i].ativo || !snapshot->addons[i].fonte) return 0;
  snprintf(base, tam, "%s", snapshot->addons[i].base);
  return 1;
}
int addons_consulta_teste(const AddonsConsulta *snapshot, int i, int prazoS,
                          int (*cancelado)(void *), void *ctx, unsigned *ms, int *uteis) {
  const char *tipo, *id;
  struct ArmFontes arm;
  BaldeFonte balde = { .idx = i };
  Uint32 inicio = SDL_GetTicks();
  int n;
  if (ms) *ms = 0;
  if (uteis) *uteis = 0;
  if (!snapshot || i < 0 || i >= snapshot->n) return -2;
  if (!nv_perfil_sessao_atual(snapshot->sessao) || (cancelado && cancelado(ctx))) return -2;
  if (candidatoStream(&snapshot->addons[i], "movie", "tt0111161")) { tipo = "movie"; id = "tt0111161"; }
  else if (candidatoStream(&snapshot->addons[i], "series", "tt0903747:1:1")) { tipo = "series"; id = "tt0903747:1:1"; }
  else return -3;
  memset(&arm, 0, sizeof arm);
  pthread_mutex_init(&arm.trava, NULL);
  Consulta pedido = { .id = id, .tipo = tipo, .baldes = &balde, .nBaldes = 1,
    .cancelado = cancelado, .ctx = ctx, .timeout = prazoS > 0 ? prazoS : 20,
    .origens = snapshot->addons, .nOrigens = snapshot->n,
    .sessao = snapshot->sessao, .congelada = 1, .arm = &arm };
  pthread_mutex_init(&pedido.trava, NULL);
  debrid_contexto_entrar(&snapshot->debrid);
  fioFontes(&pedido);
  debrid_contexto_sair();
  pthread_mutex_destroy(&pedido.trava);
  pthread_mutex_destroy(&arm.trava);
  if (ms) *ms = SDL_GetTicks() - inicio;
  n = balde.n;
  if (uteis) {
    debrid_contexto_entrar(&snapshot->debrid);
    for (int k = 0; k < n; k++) if (stream_fonte_disponivel(&balde.achados[k])) (*uteis)++;
    debrid_contexto_sair();
  }
  free(balde.achados);
  if (consultaCancelada(&pedido)) return -2;
  return balde.respondeu ? (n > 0 ? n : 0) : -1;
}

// LIST counts (not the query's), for "there is no one to ask".
// LIST counts (not the query's), for "there is no one to ask".
int addons_consultar_sessao(const char *id, const char *tipo, const char *base, int fios,
                     int (*cancelado)(void *), void *ctx, Stream **saida, uint64_t sessao) {
  Resumo rs = {0};
  int vod = tipo && !strcmp(tipo, "series");
  int n = consultar(id, tipo, base, fios, cancelado, ctx, saida, vod ? &rs : NULL, 0, sessao);
  if (vod && (rs.semResposta || rs.extraIncompleta)) { free(*saida); *saida = NULL; return -1; }
  return n;
}

static void resumoDaLista(Resumo *rs) {
  int i;
  memset(rs, 0, sizeof *rs);
  rs->valido = 1;
  rs->instalados = nAddon;
  for (i = 0; i < nAddon; i++) {
    if (!addon[i].fonte) continue;
    rs->comFonte++;
    if (addon[i].ativo) rs->ligadosComFonte++;
  }
}

// Short phrases, one per cause. `responderam` counts only those that responded WITHOUT a source: whoever brought a source does not
// explain an empty list (if there is a source and the list is empty, the cause is the discarding of torrents without debrid, and
// streams.c is the one that says so).
//
// CHANNEL HAS ITS OWN PHRASE (issue #112). "nao tem este titulo" (it does not have this title) reads as if the channel did not exist
// in the add-on; what FrostView says with {"streams":[]} is that NOW there is no link for it. The same channels come back with a source later.
int addons_busca_incompleta(void) {
  return resumo.semResposta || resumo.extraIncompleta;
}

int addons_motivo_vazio(char *dst, unsigned n) {
  const Resumo *r = &resumo;
  int canal = !strcmp(alvoTipo, "tv") || !strcmp(alvoTipo, "channel") ||
              !strcmp(alvoTipo, "channels") || !strcmp(alvoTipo, "live") ||
              !strcmp(alvoTipo, "iptv");
  if (!dst || !n || !r->valido) return 0;
  PlugResumo plugins;
  plugins_resumo(alvoId, alvoTipo, &plugins);
  if (plugins.enfileirados && !r->comFontes)
    snprintf(dst, n, i18n("Plugins não encontraram fontes (%d de %d scrapers verificados)"),
             plugins.terminados, plugins.enfileirados);
  // Other extra providers are absent from the Stremio summary. Let callers
  // use their generic source wording while one is active.
  else if (addons_origem_extra_ativa()) return 0;
  else if (!r->instalados || !r->comFonte)
    snprintf(dst, n, "%s", i18n("Nenhum add-on de fontes instalado"));
  else if (!r->ligadosComFonte)
    snprintf(dst, n, "%s", i18n("Os add-ons de fontes estão desligados"));
  else if (!r->consultados || r->comFontes)
    return 0;
  else if (!r->semResposta && canal)
    r->responderam == 1
      ? snprintf(dst, n, i18n("%s não tem fonte para este canal agora"), r->vazio)
      : snprintf(dst, n, i18n("%d add-ons responderam: nenhum tem fonte para este canal agora"), r->responderam);
  else if (!r->semResposta)
    r->responderam == 1
      ? snprintf(dst, n, i18n("%s respondeu: não tem este título"), r->vazio)
      : snprintf(dst, n, i18n("%d add-ons responderam: nenhum tem este título"), r->responderam);
  else if (!r->responderam)
    r->semResposta == 1
      ? snprintf(dst, n, i18n("%s não respondeu"), r->mudo)
      : snprintf(dst, n, i18n("%d add-ons não responderam"), r->semResposta);
  else
    snprintf(dst, n, i18n("%d sem este título · %d sem resposta"),
             r->responderam, r->semResposta);
  return 1;
}

typedef struct {
  char id[64], tipo[16], base[NV_ADDON_URL_MAX];
  FontecacheEscopo escopo;
  Resumo resumo;
  int progresso;
} PedidoBusca;
static int cancelarBusca(void *u) {
  PedidoBusca *p = u;
  return !nv_perfil_sessao_atual(p->escopo.sessao) || p->escopo.addons != addons_versao();
}
static void *buscar(void *u) {
  Stream *achados = NULL;
  int n;
  PedidoBusca *pedido = u;
  Resumo rs = pedido->resumo;
  marco("addons: consulta inicio");
  n = consultar(pedido->id, pedido->tipo, pedido->base, ADD_FIOS, cancelarBusca, pedido, &achados, &rs,
                pedido->progresso, pedido->escopo.sessao);
  if (n < 0) n = 0;
  // Only the original profile opening can publish or refill a cache.
  if (nv_perfil_sessao_travar(pedido->escopo.sessao)) {
    if (!cancelarBusca(pedido)) {
      resultadoQuando = SDL_GetTicks();
      resultadoCacheavel = n > 0 && rs.semResposta == 0 && !rs.extraIncompleta;
      resumo = rs;
      fontecache_guardar_sessao(pedido->id, pedido->tipo, achados, n, pedido->escopo.sessao);
      resultado = achados; nResultado = n; achados = NULL;
      atomic_store(&estado, n ? ADD_PRONTO : ADD_VAZIO);
    } else atomic_store(&estado, ADD_PARADO);
    nv_perfil_sessao_destravar();
  } else atomic_store(&estado, ADD_PARADO);
  free(achados); free(pedido);
  atomic_store_explicit(&fioTerminou, 1, memory_order_release);
  return NULL;
}

// The real search of the current target goes to the network. Called with fioVivo == 0.
static void dispararBusca(void) {
  // A real request has priority: the prefetch in progress (for ANOTHER channel; this one's would have been adopted in addons_buscar)
  // drops the add-ons it is missing.
  fontecache_ceder();
  estado = ADD_BUSCANDO;
  fioVivo = 1; atomic_store(&fioTerminou, 0);
  progLimpar();
  progLigado = alvoVod();
  progPublicou = 0; progExtraPublicou = 0;
  progInicio = SDL_GetTicks();
  addons_capturar_escopo(&fioEscopo);
  snprintf(fioBase, sizeof fioBase, "%s", alvoBase);
  alvoBase[0] = 0;   // consumed: the origin belongs to the request, not to the session
  PedidoBusca *pedido = calloc(1, sizeof *pedido);
  if (pedido) {
    snprintf(pedido->id, sizeof pedido->id, "%s", alvoId);
    snprintf(pedido->tipo, sizeof pedido->tipo, "%s", alvoTipo);
    snprintf(pedido->base, sizeof pedido->base, "%s", fioBase);
    pedido->escopo = fioEscopo; pedido->progresso = progLigado;
    resumoDaLista(&pedido->resumo);
  }
  if (!pedido || pthread_create(&fio, NULL, buscar, pedido) != 0) {
    free(pedido); fioVivo = 0; progLigado = 0; estado = ADD_PARADO;
  }
}

// Says which add-on the NEXT target came from. Call BEFORE addons_buscar; the following search consumes it and zeroes it: the
// origin belongs to the request, not to the session.
void addons_definir_origem(const char *base) {
  snprintf(alvoBase, sizeof alvoBase, "%s", base ? base : "");
}

static void buscarPedido(const char *imdb, const char *tipo, int forcar) {
  int serie, renovar;
  char id[sizeof alvoId];
  if (!imdb || !*imdb) return;
  stream_filtro_tipo(tipo);
  stream_folha_canal(nv_tipo_canal(tipo));
  if (jfid_e(imdb)) {
    // PERSONAL SERVER ITEM. No addon, no source cache, no "where to watch":
    // the target is already the exact movie/episode item on that server.
    if (fioVivo) {
      snprintf(pendId, sizeof pendId, "%s", imdb);
      snprintf(pendTipo, sizeof pendTipo, "%s", tipo ? tipo : "movie");
      pendRenovar = forcar;
      pendBase[0] = 0;
      stream_invalidar("pending personal-server target");
      return;
    }
    resumo.valido = 0;
    adotado = 0;
    snprintf(alvoId, sizeof alvoId, "%s", imdb);
    snprintf(alvoTipo, sizeof alvoTipo, "%s", tipo && *tipo ? tipo : "movie");
    alvoBase[0] = 0;
    stream_definir_lista(NULL, 0);
    jfAlvo = servidores_fontes_pedir(alvoId);
    estado = jfAlvo ? ADD_BUSCANDO : ADD_VAZIO;
    return;
  }
  jfAlvo = 0;
  if (idbase_e_imdb(imdb))
    ondever_pedir(imdb, tipo && (!strcmp(tipo, "tv") || !strcmp(tipo, "series")), 0);
  resumo.valido = 0;
  // A debrid account refusal applies per search: the new one tries all of them again.
  debrid_nova_busca();
  if (!nAddon && !addons_origem_extra_ativa()) { stream_definir_lista(NULL, 0); resumoDaLista(&resumo); estado = ADD_VAZIO; return; }
  // Only IMDb has a known episode convention. Custom IDs are opaque, including
  // videos[].id values without a numeric suffix: never append an episode.
  serie = tipo && !strcmp(tipo, "series");
  if (serie && idbase_e_imdb(imdb) && !idbase_tem_episodio(imdb))
    snprintf(id, sizeof id, "%s:1:1", imdb);
  else
    snprintf(id, sizeof id, "%s", imdb);
  // THE STAMP IS THE ID THAT GOES TO THE ADD-ONS (blocker 2.0.3, the owner's TCL TV). The detail screen opened before the episode list
  // arrives stamps the raw id ("tt8714904"; app.c idDoAlvo), and the question goes out as "tt8714904:1:1"; the player checks
  // "tt8714904:1:1", finds the list "of another target" and was discarding the 28 sources of the SAME episode ("episode changed").
  // Whoever asked now stamps the raw id itself; here it becomes what was actually asked.
  if (strcmp(id, imdb)) stream_definir_alvo(id);
  if (fioVivo) {
    if (forcar || !escopoAindaAtual(&fioEscopo) || strcmp(id, alvoId) || strcmp(tipo ? tipo : "movie", alvoTipo)) {
      snprintf(pendId, sizeof pendId, "%s", imdb);
      snprintf(pendTipo, sizeof pendTipo, "%s", tipo ? tipo : "movie");
      pendRenovar = forcar;
      snprintf(pendBase, sizeof pendBase, "%s", alvoBase);
      // The running search is now obsolete; its partial list must not feed
      // Play while the new target waits for this worker to finish (#413).
      stream_invalidar("pending source target");
    } else if (progLigado && !pendId[0] && !stream_lista_do_alvo(id))
      // The SAME target, with its search in the air, and the on-screen list is no longer its: it returns what has already arrived instead
      // of waiting (or losing it). Otherwise only the sources that arrive from now on get in (the plugin ones, almost always the slowest),
      // and the automatic choice picks among them.
      progRepublicar();
    return;
  }
  // A new request cancels the wait for the previous one's prefetch; the prefetch itself carries on or gives way depending on what comes below.
  adotado = 0;
  snprintf(alvoId, sizeof alvoId, "%s", id);
  snprintf(alvoTipo, sizeof alvoTipo, "%s", tipo && *tipo ? tipo : "movie");
  // Asking again for the list that is still active is a renewal/reload, including after a playback failure: that request still goes to the network.
  renovar = forcar || (stream_n() > 0 && stream_lista_do_alvo(alvoId));
  stream_definir_lista(NULL, 0);
  { int t = 0, e = 0;
    idbase_episodio(alvoId, &t, &e);
    debrid_definir_episodio(t, e); }
  if (alvoVod()) {
    FontecacheEscopo escopo;
    Stream *l;
    int n;
    Uint32 idade;
    addons_capturar_escopo(&escopo);
    if (renovar) fontecache_vod_apagar(alvoId, alvoTipo, alvoBase, &escopo);
    else if (fontecache_vod_pegar(alvoId, alvoTipo, alvoBase, &escopo,
                            &l, &n, &idade) == FC_ACERTO) {
      stream_definir_lista_idade(l, n, idade);
      free(l);
      alvoBase[0] = 0;
      estado = ADD_PRONTO;
      printf("[addons] %d fontes VOD reaproveitadas (%u ms)\n", n, (unsigned)idade);
      return;
    }
  }
  // CACHE BEFORE THE NETWORK. A channel that the guide primed (or that has just gone off the air) answers from here, with no thread at all;
  // a channel whose prefetch is on the network NOW is adopted: waiting for what is already on its way is shorter than repeating the same
  // requests, and addons_estado publishes when it arrives.
  { Stream *l; int n;
    int r = fontecache_pegar(alvoId, alvoTipo, &l, &n);
    if (forcar && r == FC_ACERTO) { free(l); r = FC_NADA; }
    if (forcar && r == FC_EM_CURSO) r = FC_NADA;
    if (r == FC_ACERTO) {
      printf("[addons] %s: %d fontes do cache\n", alvoId, n);
      stream_definir_lista(l, n);
      free(l);
      estado = n ? ADD_PRONTO : ADD_VAZIO;
      return;
    }
    if (r == FC_EM_CURSO) {
      printf("[addons] %s: prefetch em curso, esperando por ele\n", alvoId);
      adotado = 1;
      estado = ADD_BUSCANDO;
      return;
    } }
  dispararBusca();
}

void addons_buscar(const char *imdb, const char *tipo) { buscarPedido(imdb, tipo, 0); }
void addons_buscar_renovar(const char *imdb, const char *tipo) { buscarPedido(imdb, tipo, 1); }

void addons_encerrar(void) {
  int juntarLeg;
  fontecache_encerrar();
  adotado = 0;
  if (fioVivo) pthread_join(fio, NULL);
  fioVivo = 0;
  progLigado = 0; progPublicou = 0;
  progLimpar();
  pthread_mutex_lock(&legTrava);
  legParar = 1; legGeracao++; juntarLeg = fioLegCriado;
  pthread_mutex_unlock(&legTrava);
  if (juntarLeg) pthread_join(fioLeg, NULL);
  pthread_mutex_lock(&legTrava);
  fioLegCriado = fioLegVivo = 0; nLegs = 0;
  pthread_mutex_unlock(&legTrava);
  free(resultado); resultado = NULL; nResultado = 0;
  estado = ADD_PARADO;
}

// The account collection sources carry an addonId (the manifest's "id"), not the URL. Only the probe knows the id, so the response is
// empty until it has passed through that add-on: whoever calls tries again later.
const char *addons_base_por_id(const char *id) {
  const char *base = "";
  if (!id || !*id) return "";
  pthread_mutex_lock(&addonTrava);
  for (int i = 0; i < nAddon; i++)
    if (addon[i].id[0] && !strcmp(addon[i].id, id)) { base = addon[i].base; break; }
  pthread_mutex_unlock(&addonTrava);
  return base;
}

int addons_base_por_id_copiar(const char *id, char *base, unsigned tam) {
  int copiada = 0;
  if (!base || !tam) return 0;
  base[0] = 0;
  if (!id || !id[0]) return 0;
  pthread_mutex_lock(&addonTrava);
  for (int i = 0; i < nAddon; i++) if (addon[i].id[0] && !strcmp(addon[i].id, id)) {
    size_t n = strlen(addon[i].base);
    if (n < tam) { memcpy(base, addon[i].base, n + 1); copiada = 1; }
    break;
  }
  pthread_mutex_unlock(&addonTrava);
  return copiada;
}

AddonIdentidadeEstado addons_identidade_estado(const char *id) {
  AddonIdentidadeEstado estado = ADD_IDENTIDADE_AUSENTE;
  if (!id || !id[0]) return estado;
  pthread_mutex_lock(&addonTrava);
  for (int i = 0; i < nAddon; i++) {
    if (addon[i].id[0] && !strcmp(addon[i].id, id)) {
      estado = ADD_IDENTIDADE_PRONTA;
      break;
    }
    if (!addon[i].id[0]) {
      // Disabled addons outside discovery's parallel slots may never be
      // probed. An unknown disabled identity cannot keep a collection loading.
      if (addon[i].ativo && !addon[i].identidadeFalhou) estado = ADD_IDENTIDADE_PENDENTE;
      else if (estado != ADD_IDENTIDADE_PENDENTE) estado = ADD_IDENTIDADE_FALHOU;
    }
  }
  pthread_mutex_unlock(&addonTrava);
  return estado;
}

// Published configuration is copied before starting asynchronous requests.
int addons_carregar(const char *dirArte) {
  int r;
  pthread_mutex_lock(&addonTrava);
  r = carregarSemTrava(dirArte);
  pthread_mutex_unlock(&addonTrava);
  return r;
}

int addons_definir_lista(const AddonRemoto *nova, int n) {
  int r;
  pthread_mutex_lock(&addonTrava);
  r = definirListaSemTrava(nova, n);
  pthread_mutex_unlock(&addonTrava);
  return r;
}

int addons_adicionar(const char *nome, const char *urlManifest) {
  int r;
  pthread_mutex_lock(&addonTrava);
  r = adicionarSemTrava(nome, urlManifest);
  pthread_mutex_unlock(&addonTrava);
  return r;
}

int addons_alternar(int i) {
  int r;
  char base[NV_ADDON_URL_MAX] = "";
  pthread_mutex_lock(&addonTrava);
  if (i >= 0 && i < nAddon) snprintf(base, sizeof base, "%s", addon[i].base);
  r = alternarSemTrava(i);
  pthread_mutex_unlock(&addonTrava);
  if (base[0]) sync_sujar_addons(base);
  return r;
}

void addons_esquecer(void) {
  pthread_mutex_lock(&addonTrava);
  esquecerSemTrava();
  pthread_mutex_unlock(&addonTrava);
}

void addons_abrir_sessao(void) {
  uint64_t sessao = nv_perfil_sessao_ler();
  char perfil[24];
  snprintf(perfil, sizeof perfil, ":%d", perfis_ativo());
  pthread_mutex_lock(&addonTrava);
  statsEscopo = hashTexto(hashTexto(UINT64_C(14695981039346656037), sessao_usuario()), perfil);
  pthread_mutex_unlock(&addonTrava);
  addons_esquecer();
  fontecache_abrir_sessao();
  fontesmortas_definir_escopo(sessao_usuario(), perfis_ativo());
  pendId[0] = pendTipo[0] = pendBase[0] = alvoId[0] = alvoTipo[0] = alvoBase[0] = 0;
  pendRenovar = adotado = jfAlvo = 0;
  progLigado = progPublicou = progExtraPublicou = 0;
  progLimpar();
  memset(&resumo, 0, sizeof resumo);
  if (!fioVivo || atomic_load(&estado) != ADD_BUSCANDO) {
    free(resultado); resultado = NULL; nResultado = 0;
    if (!fioVivo) atomic_store(&estado, ADD_PARADO);
  }
  stream_invalidar("profile opened");
  pthread_mutex_lock(&legTrava);
  legId[0] = legTipo[0] = 0; nLegs = legManter = 0;
  memset(legs, 0, sizeof legs); memset(&legExt, 0, sizeof legExt);
  hashDeUrl[0] = hashMedido[0] = 0; hashTam = 0;
  legGeracao++; legSessao = sessao;
  pthread_mutex_unlock(&legTrava);
  pthread_mutex_lock(&foraTrava); foraNome[0] = 0; pthread_mutex_unlock(&foraTrava);
}
