#include "trakt.h"
#include "perfisessao.h"
#include "vistoep.h"
#include "ajustes.h"
#include "artemetahub.h"
#include "descoberta.h"
#include "jsw.h"
#include "idioma.h"
#include "rede.h"
#include "metaprov.h"
#include "fichameta.h"
#include "js.h"
#include "nuvem.h"
#include "cwordem.h"
#include "traktscrobble.h"
#include "traktult.h"
#include "metaep.h"
#include "simkl.h"

extern int simkl_e_a_seguir(const char *) NV_PERFIL_OPCIONAL;
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include <limits.h>
#include <stdint.h>
#include <math.h>
#include "provedorhttp.h"


static char token[128], cliente[80];
static _Atomic int ligado;
// Session confirmed dead (401, and the refresh was refused too): no authenticated request
// goes out until a new token arrives (trakt_definir). Each one was a 401 in the log.
static _Atomic int sessaoMorta;
// The header and the generation belong to the same credential. Switching or unlinking
// Trakt in the same profile also invalidates responses, without erasing the account's proof.
static pthread_mutex_t travaCred = PTHREAD_MUTEX_INITIALIZER;
static unsigned long long credGeracao = 1;
static char filmesAtiv[40];
static unsigned long long filmesAtivMapa;
typedef struct {
  unsigned long long mapa, credencial;
  uint64_t sessao;
  char aut[200], chave[140];
} HistoricoPedido;
// The request owns its authentication. A response must also own the opening
// that issued it; profile A -> B -> A is not the same opening.
static HistoricoPedido historicoPedido(void) {
  HistoricoPedido p = {0};
  p.sessao = nv_perfil_sessao_ler();
  if (!nv_perfil_sessao_travar(p.sessao)) return p;
  p.mapa = cat_historico_geracao();
  pthread_mutex_lock(&travaCred);
  p.credencial = credGeracao;
  if (ligado && !sessaoMorta) {
    snprintf(p.aut, sizeof p.aut, "Authorization: Bearer %s", token);
    snprintf(p.chave, sizeof p.chave, "trakt-api-key: %s", cliente);
  }
  pthread_mutex_unlock(&travaCred);
  nv_perfil_sessao_destravar();
  return p;
}
// Lock order is profile opening -> credential -> leaf cache. Never HTTP.
static int pedidoCredTravar(HistoricoPedido p) {
  if (!nv_perfil_sessao_travar(p.sessao)) return 0;
  pthread_mutex_lock(&travaCred);
  if (p.credencial != credGeracao) {
    pthread_mutex_unlock(&travaCred); nv_perfil_sessao_destravar(); return 0;
  }
  return 1;
}
static int pedidoTravar(HistoricoPedido p) {
  if (!pedidoCredTravar(p)) return 0;
  if (p.mapa != cat_historico_geracao()) {
    pthread_mutex_unlock(&travaCred); nv_perfil_sessao_destravar(); return 0;
  }
  return 1;
}
static void pedidoDestravar(void) {
  pthread_mutex_unlock(&travaCred);
  nv_perfil_sessao_destravar();
}
static int historicoPedidoAtual(HistoricoPedido p) {
  if (!pedidoTravar(p)) return 0;
  pedidoDestravar();
  return 1;
}
unsigned long long trakt_credencial_geracao(void) {
  unsigned long long g;
  pthread_mutex_lock(&travaCred); g = credGeracao; pthread_mutex_unlock(&travaCred);
  return g;
}
int trakt_historico_aplicar(const char *id, const char *tipo, int visto,
                            unsigned long long mapa, unsigned long long credencial) {
  HistoricoPedido p = { .mapa = mapa, .credencial = credencial,
                         .sessao = nv_perfil_sessao_ler() };
  if (!pedidoTravar(p)) return 0;
  int atual = cat_historico_definir_se_geracao(id, tipo, visto, p.mapa);
  pedidoDestravar();
  return atual;
}
static int historicoDefinirPedido(const char *id, const char *tipo, int visto,
                                   HistoricoPedido p) {
  if (!pedidoTravar(p)) return 0;
  int atual = cat_historico_definir_se_geracao(id, tipo, visto, p.mapa);
  pedidoDestravar();
  return atual;
}

// State of the last write started from the menu. The body of a POST is not proof of
// success: Trakt also returns a body on 4xx. The consumer uses this state to mirror the
// local intent only after an HTTP 2xx.
enum { TK_OP_NENHUMA, TK_OP_PENDENTE, TK_OP_CONFIRMADA, TK_OP_FALHA };
enum { TK_OP_LISTA = 1, TK_OP_HISTORICO = 2 };
static volatile int listaEstado, historicoEstado;

// Keeps the old contract (IMDb only) without losing the type when the item is already
// in the catalog. The episode suffix is still a fallback for old calls made before
// the catalog was built.
extern const char *cat_tipo_por_imdb(const char *imdb);
extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

static const char *tipo_item(const char *tipo, const char *imdb) {
  if (tipo && (!strcmp(tipo, "series") || !strcmp(tipo, "show"))) return "series";
  if (tipo && !strcmp(tipo, "movie")) return "movie";
  return cat_tipo_por_imdb(imdb);
}
static pthread_mutex_t travaLista = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t travaHistorico = PTHREAD_MUTEX_INITIALIZER;

static void estadoEscrever(volatile int *estado, int valor) {
  __atomic_store_n(estado, valor, __ATOMIC_RELEASE);
}

static int estadoLer(const volatile int *estado) {
  return __atomic_load_n(estado, __ATOMIC_ACQUIRE);
}

// Request ownership follows the calling thread to rede's URL-only 401
// notification. pthread keys also work on older Tizen loaders without TLS.
typedef struct { uint64_t sessao; unsigned long long credencial; } DonoHttp;
static pthread_once_t donoHttpUmaVez = PTHREAD_ONCE_INIT;
static pthread_key_t donoHttpChave;
static int donoHttpPronto;
static void donoHttpCriar(void) { donoHttpPronto = pthread_key_create(&donoHttpChave, free) == 0; }
static void donoHttpDefinir(HistoricoPedido p) {
  pthread_once(&donoHttpUmaVez, donoHttpCriar);
  if (!donoHttpPronto) return;
  DonoHttp *d = pthread_getspecific(donoHttpChave);
  if (!d) {
    d = malloc(sizeof *d);
    if (!d || pthread_setspecific(donoHttpChave, d)) { free(d); return; }
  }
  d->sessao = p.sessao; d->credencial = p.credencial;
}

// A dispatched action may finish for the outgoing profile using only the
// copied token; its completion must never publish into a different opening.
static int cabecalhosCongelados(HistoricoPedido p, const char **cab,
                                char *aut, size_t nAut, char *chave, size_t nChave) {
  if (!p.aut[0]) return 0;
  donoHttpDefinir(p);
  snprintf(aut, nAut, "%s", p.aut); snprintf(chave, nChave, "%s", p.chave);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = chave; cab[3] = NULL;
  return 1;
}

static int cabecalhosPedido(HistoricoPedido p, const char **cab,
                            char *aut, size_t nAut, char *chave, size_t nChave) {
  if (!p.aut[0] || !historicoPedidoAtual(p)) return 0;
  donoHttpDefinir(p);
  snprintf(aut, nAut, "%s", p.aut);
  snprintf(chave, nChave, "%s", p.chave);
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = chave; cab[3] = NULL;
  return 1;
}

// Small API internal to the port: the declaration stays in the consumer because the historic
// public contract of trakt_watchlist/trakt_assistido stays void.
int trakt_operacao_estado(int tipo) {
  if (tipo == TK_OP_LISTA) return estadoLer(&listaEstado);
  if (tipo == TK_OP_HISTORICO) return estadoLer(&historicoEstado);
  return TK_OP_NENHUMA;
}

int trakt_ativo(void) { return ligado; }
int trakt_aguardando(void) { return provedorEspera(); }

void trakt_sessao_morta(void) {
  pthread_mutex_lock(&travaCred);
  if (ligado && !sessaoMorta) {
    sessaoMorta = 1;
    printf("[trakt] sessao expirada: sem pedidos ate reconectar\n");
  }
  pthread_mutex_unlock(&travaCred);
}
int trakt_sessao_e_morta(void) { return sessaoMorta; }

// Defined next to trakt_social; declared here because trakt_definir calls it.
void trakt_social_reavaliar(void);

// THE CREDENTIAL WAS REFUSED (HTTP 401). The 401 only reached the log: the screen kept saying
// "connected" and the owner only noticed when "Continuar
// assistindo" did not show up. The network layer (rede_avisar_401) gives the warning,
// because the 401 can come from any call: continue, history, extras.
// traktauth_passo is the one that acts: it tries to renew with the saved refresh token and, if
// the refresh is dead too, drops the state to invalid.
static volatile int credRecusada;
static void avisoHttp401(const char *url) {
  // /oauth/* answers 401 for a bad APP credential: that is a problem of the package,
  // not of the user's session.
  //
  // .../activities IS ALSO NOT PROOF OF ANYTHING. MEASURED on the LG with this TV's good token:
  // friends/activities and following/activities ALWAYS answer 401 (the aggregated feed requires a scope
  // this account does not have), while sync/playback, sync/history and the lists answer 200 with the SAME token.
  // Since this warning fired on them, EVERY startup marked "credential refused", spent the refresh token
  // (which Trakt rotates on every use) and also asked for the home to be rebuilt. The honest fallback
  // already exists in socialPorSeguidos.
  if (!strstr(url, "api.trakt.tv") || strstr(url, "/oauth/") ||
      strstr(url, "/activities")) return;
  pthread_once(&donoHttpUmaVez, donoHttpCriar);
  if (!donoHttpPronto) return;
  DonoHttp *d = pthread_getspecific(donoHttpChave);
  if (!d || !nv_perfil_sessao_travar(d->sessao)) return;
  pthread_mutex_lock(&travaCred);
  if (d->credencial == credGeracao && ligado && !estadoLer(&credRecusada)) {
    estadoEscrever(&credRecusada, 1);
    printf("[trakt] HTTP 401: credencial recusada — renovacao pendente\n");
    fflush(stdout);
  }
  pthread_mutex_unlock(&travaCred);
  nv_perfil_sessao_destravar();
}
int trakt_recusada(void) { return estadoLer(&credRecusada); }
static pthread_once_t aviso401UmaVez = PTHREAD_ONCE_INIT;
static void aviso401Registrar(void) { rede_avisar_401(avisoHttp401); }

// The tables from the last read (defined further down, next to whoever fills them). The counters
// live here because trakt_esquecer resets them.
static int nUlt, nProxIds, nPlay;
// play[]/nPlay: trakt_continuar (the sync thread) clears and rewrites them; trakt_playback_remover (the
// menu thread, tirarremoto) reads and deletes. A LEAF lock: nobody takes another lock while holding it,
// and it never crosses a network call.
static pthread_mutex_t playTrava = PTHREAD_MUTEX_INITIALIZER;
static void proxMemLimpar(void);   // "a seguir" memory (further below)
static void escritasAbrirSessao(void);
static void escritasEsquecerOperacoes(void);

void trakt_abrir_sessao(void) {
  pthread_mutex_lock(&travaCred);
  if (!++credGeracao) ++credGeracao;
  filmesAtiv[0] = 0;
  nUlt = nProxIds = 0;
  pthread_mutex_lock(&playTrava); nPlay = 0; pthread_mutex_unlock(&playTrava);
  proxMemLimpar();
  pthread_mutex_unlock(&travaCred);
  escritasAbrirSessao();
  estadoEscrever(&credRecusada, 0);
  trakt_social_reavaliar();
}

void trakt_esquecer(void) {
  int listaPendente = estadoLer(&listaEstado) == TK_OP_PENDENTE;
  int histPendente = estadoLer(&historicoEstado) == TK_OP_PENDENTE;
  trakt_abrir_sessao();
  if (listaPendente) estadoEscrever(&listaEstado, TK_OP_FALHA);
  if (histPendente) estadoEscrever(&historicoEstado, TK_OP_FALHA);
  pthread_mutex_lock(&travaCred);
  sessaoMorta = 0;
  token[0] = cliente[0] = 0;
  ligado = 0;
  pthread_mutex_unlock(&travaCred);
  printf("[trakt] credencial esquecida\n");
}

int trakt_credencial_igual(const char *tk, const char *cli) {
  int igual;
  pthread_mutex_lock(&travaCred);
  const char *c = (cli && *cli) ? cli : cliente;
  igual = ligado && tk && *tk && strlen(tk) < sizeof token &&
    !strcmp(token, tk) && !strcmp(cliente, c);
  pthread_mutex_unlock(&travaCred);
  return igual;
}

// Marca do ultimo /sync/watched/movies aplicado (carregarFilmesVistos).
int trakt_definir(const char *tk, const char *cli) {
  if (!tk || !*tk || strlen(tk) >= sizeof token ||
      (cli && strlen(cli) >= sizeof cliente)) return 0;
  pthread_mutex_lock(&travaCred);
  if (!++credGeracao) ++credGeracao;
  sessaoMorta = 0;
  filmesAtiv[0] = 0;   // conta nova: o mapa de filmes vistos vem de novo
  snprintf(token, sizeof token, "%s", tk);
  if (cli && *cli) snprintf(cliente, sizeof cliente, "%s", cli);
  ligado = token[0] && cliente[0];
  int ativo = ligado;
  nUlt = nProxIds = 0;
  pthread_mutex_lock(&playTrava); nPlay = 0; pthread_mutex_unlock(&playTrava);
  proxMemLimpar();
  escritasEsquecerOperacoes();
  pthread_mutex_unlock(&travaCred);
  // A NEW token clears the refusal mark: this is also the path by which the renewal (traktauth)
  // and the new pairing arrive.
  estadoEscrever(&credRecusada, 0);
  trakt_social_reavaliar();
  pthread_once(&aviso401UmaVez, aviso401Registrar);
  printf("[trakt] credencial da conta: %s\n",
         ativo ? "ativa" : "sem client id do aplicativo (ver tools/env.sh)");
  return ativo;
}


int trakt_cabecalhos(const char **cab, char *aut, size_t nAut,
                     char *chave, size_t nChave) {
  HistoricoPedido pedido = historicoPedido();
  return cabecalhosPedido(pedido, cab, aut, nAut, chave, nChave);
}

// The APP key, wherever it comes from. Two sources, in this order:
// the `cliente` of this module (this TV's link, or art/trakt.txt) and, if that is missing,
// the key compiled into the package that nuvem.c keeps. The second one is the one that matters here:
// it is the only one that exists for someone who never linked any account.
int trakt_cabecalhos_publicos(const char **cab, char *chave, size_t nChave) {
  pthread_mutex_lock(&travaCred);
  const char *k = cliente[0] ? cliente : nuvem_trakt_cliente();
  int ok = k && k[0];
  if (ok) snprintf(chave, nChave, "trakt-api-key: %s", k);
  pthread_mutex_unlock(&travaCred);
  if (!ok) return 0;
  cab[0] = "trakt-api-version: 2"; cab[1] = chave; cab[2] = NULL;
  return 1;
}

int trakt_carregar(const char *dirArte) {
  char caminho[600], linha[300], *tab;
  FILE *f;
  // A link made on THIS TV (traktauth_carregar, which runs before) wins over the package file.
  // MEASURED: a development art/trakt.txt with a token from 31/08 already expired overwrote the
  // token just authorized on every startup, and everything from Trakt went back to 401: "I authorized it and it still doesn't work".
  if (token[0]) { printf("[trakt] vinculo deste perfil mantido; arquivo do pacote ignorado\n"); return 1; }
  snprintf(caminho, sizeof caminho, "%s/trakt.txt", dirArte ? dirArte : ".");
  f = fopen(caminho, "r");
  if (!f) { printf("[trakt] sem %s\n", caminho); return 0; }
  if (fgets(linha, sizeof linha, f)) {
    char *fim;
    tab = strchr(linha, '\t');
    if (tab) {
      *tab = 0;
      snprintf(cliente, sizeof cliente, "%s", tab + 1);
      fim = cliente + strlen(cliente);
      while (fim > cliente && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
    }
    snprintf(token, sizeof token, "%s", linha);
  }
  fclose(f);
  ligado = token[0] && cliente[0];
  // The 401 listener also covers the PACKAGE credential: this path does not go through trakt_definir,
  // and without the registration the dead session from the file stayed invisible, exactly
  // the case the owner reported.
  pthread_once(&aviso401UmaVez, aviso401Registrar);
  printf("[trakt] %s\n", ligado ? "credencial carregada" : "credencial incompleta");
  return ligado;
}


// THE FIRST URL OF AN IMAGE LIST from Trakt's "images" block.
//
// `?extended=full` already returns, inside each movie/show, an object like this:
//   "images":{"logo":["media.trakt.tv/.../x.png.webp"],"fanart":[...],
//             "poster":[...],"thumb":[],"banner":[],"clearart":[]}
// MEASURED on the LG: the 39 items of /sync/playback had poster and fanart, 37
// had logo. Each of these artworks cost a GET to Cinemeta that now does not need to happen.
//
// js_texto does not work: the value is an ARRAY of strings, not a string. The URLs
// come WITHOUT a scheme ("media.trakt.tv/..."), so https:// is added here.
static int imagemTrakt(const char *bloco, const char *fim, const char *chave,
                       char *dst, size_t n) {
  char alvo[24];
  const char *img, *p, *ini;
  size_t L;
  if (!bloco || !dst || !n) return 0;
  img = strstr(bloco, "\"images\"");
  if (!img || (fim && img >= fim)) return 0;
  snprintf(alvo, sizeof alvo, "\"%s\"", chave);
  p = strstr(img, alvo);
  if (!p || (fim && p >= fim)) return 0;
  p = strchr(p + strlen(alvo), '[');
  if (!p) return 0;
  // An EMPTY list ("thumb":[]) is not artwork: do not invent one.
  while (*++p && (unsigned char)*p <= ' ') { }
  if (*p != '"') return 0;
  ini = ++p;
  while (*p && *p != '"') p++;
  L = (size_t)(p - ini);
  if (!L || L + 9 >= n) return 0;
  if (!strncmp(ini, "http", 4)) snprintf(dst, n, "%.*s", (int)L, ini);
  else                          snprintf(dst, n, "https://%.*s", (int)L, ini);
  return 1;
}

// WHAT TRAKT ITSELF ALREADY SENT, used instead of downgraded.
// Fills artwork, synopsis and the caption (missing year/duration/minutes) from the
// movie/show block of `?extended=full`. Whoever leaves here with poster, backdrop
// and synopsis does not go back to Cinemeta: see the guard in trakt_enfeitar_lote.
static void doBlocoTrakt(CatItem *d, const char *bloco, const char *fim,
                         const char *tipo) {
  int minutos, ano;
  if (!bloco) return;
  imagemTrakt(bloco, fim, "poster", d->poster, sizeof d->poster);
  imagemTrakt(bloco, fim, "fanart", d->backdrop, sizeof d->backdrop);
  snprintf(d->backdropTrakt, sizeof d->backdropTrakt, "%s", d->backdrop);
  imagemTrakt(bloco, fim, "logo",   d->logo,     sizeof d->logo);
  if (!d->backdrop[0] && strlen(d->poster) < sizeof d->backdrop)
    snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (!d->sinopse[0]) js_texto(bloco, fim, "overview", d->sinopse, sizeof d->sinopse);
  minutos = (int)js_num(bloco, fim, "runtime", 0.0);
  ano     = (int)js_num(bloco, fim, "year", 0.0);
  if (ano > 0 || minutos > 0) {
    char a[16] = "", r[16] = "";
    if (ano > 0)     snprintf(a, sizeof a, "%d", ano);
    if (minutos > 0) snprintf(r, sizeof r, "%d min", minutos);
    snprintf(d->meta, sizeof d->meta, "%s%s%s", a,
             (a[0] && r[0]) ? "  \xc2\xb7  " : "", r);
  }
  // Mesma conta de enfeitar: a porcentagem e do Trakt, a duracao e daqui.
  if (minutos > 0) {
    if (d->progresso > 0 && d->progresso < 100)
      d->restanteMin = minutos - (minutos * d->progresso) / 100;
    else if (d->progresso == 0)
      d->restanteMin = minutos;
  }
  // THE TYPE LABEL GOES THROUGH THE TABLE. This field goes straight to the screen (the
  // "Programa de TV · 2025 · 51 min" line of the highlight). Composed, it never matches a key, for the same
  // reason already written in contalib.c, which fixed its half. With the app in English the line came out in Portuguese.
  snprintf(d->genero, sizeof d->genero, "%s",
           i18n((tipo && !strcmp(tipo, "series")) ? "Programa de TV" : "Filme"));
  // RATING ONLY WITH A REAL VALUE (#243). There was a hard-coded "14" here: it was the only
  // badge left on a Continuar assistindo line that was not the title's. Trakt sends `certification` in the block (extended=full); without it, empty.
  if (!d->classificacao[0]) {
    char cert[sizeof d->classificacao] = "";
    if (js_texto(bloco, fim, "certification", cert, sizeof cert) && cert[0])
      snprintf(d->classificacao, sizeof d->classificacao, "%s", cert);
  }
}

// Artwork and synopsis by IMDb id. Trakt returns only identifiers and
// progress; whoever has the image is Cinemeta, which is the same index the addons
// use, so what appears on screen is what can be requested from a source.
// THE LAST EPISODE WATCHED OF EACH SERIES, from the history (issue #66).
//
// /sync/playback only has what is PAUSED in the middle. Whoever watches an episode
// to the end and stops there has no playback record, and the series disappeared from
// "Continuar assistindo" until the next episode was started somewhere. That is the
// "missing shows" of the report. The history (/sync/history, which this cycle
// already downloads to mark things as watched) says which was the last episode watched of each
// series; its next one is the "a seguir". A side table and not a field in
// CatItem, for the reason given in `play[]`: sizeof(CatItem) is the header of the
// disk cache.
#define TK_ULT_MAX 64
// TkUltimo e a regra de empate: traktult.h (issue #213).
static TkUltimo *ult;   // nUlt: ver trakt_esquecer
static int ultCap;
// Keep Trakt-confirmed episodes distinct from guesses that metadata must validate.
typedef struct { char id[32]; int confirmado; } TkProximo;
static TkProximo proxIds[TK_ULT_MAX];   // nProxIds: ver trakt_esquecer
static int ehProximo(const char *id) {
  int i, achou = 0;
  pthread_mutex_lock(&travaCred);
  for (i = 0; i < nProxIds && !achou; i++)
    if (!strcmp(proxIds[i].id, id)) achou = proxIds[i].confirmado ? 2 : 1;
  pthread_mutex_unlock(&travaCred);
  return achou;
}
int trakt_e_a_seguir(const char *id) { return id && ehProximo(id) != 0; }
int trakt_cw_concluiu_tvdb(const char *id, int tvdbEp, long long progressoMs) {
  char base[24]; int t = 0, e = 0, i;
  const char *sep = id ? strchr(id, ':') : NULL;
  if (!sep || sscanf(sep + 1, "%d:%d", &t, &e) != 2) return 0;
  snprintf(base, sizeof base, "%.*s", (int)(sep - id), id);
  int concluiu = 0;
  pthread_mutex_lock(&travaCred);
  for (i = 0; i < nUlt && !concluiu; i++)
    concluiu = !strcmp(ult[i].imdb, base) && ult[i].quandoMs > progressoMs &&
        ((tvdbEp > 0 && ult[i].tvdbEp > 0) ? ult[i].tvdbEp == tvdbEp :
         (ult[i].temporada == t && ult[i].episodio == e));
  pthread_mutex_unlock(&travaCred);
  return concluiu;
}
int trakt_cw_concluiu(const char *id, long long progressoMs) {
  return trakt_cw_concluiu_tvdb(id, 0, progressoMs);
}
// SHOWS ALREADY TRIED ON CINEMETA FOR THE RATING, in this session (#243). Without this, whoever
// Cinemeta gives no rating (or that times out) went back to the network on every rebuild of the
// row. Tried once (found it, no rating, or failed) counts as satisfied.
#define TK_TENTADAS_MAX 64
static char tentadas[TK_TENTADAS_MAX][24];
static int nTentadas, proxTentada;
static pthread_mutex_t tentadasTrava = PTHREAD_MUTEX_INITIALIZER;
static void obraBase(const char *imdb, char *out, size_t n) {
  size_t i = 0;
  while (imdb[i] && imdb[i] != ':' && i + 1 < n) { out[i] = imdb[i]; i++; }
  out[i] = 0;
}
static int jaTentada(const char *imdb) {
  char b[24]; int i, r = 0;
  obraBase(imdb, b, sizeof b);
  pthread_mutex_lock(&tentadasTrava);
  for (i = 0; i < nTentadas && !r; i++) r = !strcmp(tentadas[i], b);
  pthread_mutex_unlock(&tentadasTrava);
  return r;
}
static void marcarTentada(const char *imdb) {
  char b[24];
  obraBase(imdb, b, sizeof b);
  if (jaTentada(imdb)) return;
  pthread_mutex_lock(&tentadasTrava);
  if (nTentadas < TK_TENTADAS_MAX) snprintf(tentadas[nTentadas++], sizeof tentadas[0], "%s", b);
  else { snprintf(tentadas[proxTentada], sizeof tentadas[0], "%s", b);
         proxTentada = (proxTentada + 1) % TK_TENTADAS_MAX; }
  pthread_mutex_unlock(&tentadasTrava);
}

// MEMORY OF THE CATALOG ENTRIES (B2, startup). The C9 log shows the SAME ids
// being downloaded again on every round of discovery (tt4955642 three times
// in the first 40 s, the whole "Continuar" list rebuilt 3x): each round
// paid again one entry per title, ~12-20 GETs, for the text and the duration that
// do not change in minutes. It keeps the body by (type, id, language) for 15 min, at
// most 24 entries and only those up to 256 KB (the videos[] of a long series is big).
// A failure is never kept: the next cycle tries the network again.
#define TK_FICHA_MAX 24
#define TK_FICHA_TTL_S 900
#define TK_FICHA_BYTES (256 * 1024)
// Casa (2026-12-15): `rede` marks a body that came from the network in THIS cycle window. A next-up episode
// the body does not list (new season not out yet) made every round drop the cached body and fetch it again,
// then write it to disk (1-2 s per write on the Mi Box flash, while the home was trying to draw). A network
// body is the freshest answer there is: reuse it for the TTL.
static struct { char chave[64]; char *corpo; time_t quando; int rede; } fichas[TK_FICHA_MAX];
static int fichaProx;
static pthread_mutex_t fichaTrava = PTHREAD_MUTEX_INITIALIZER;

static char *fichaChave(char *k, size_t n, const char *tipo, const char *id) {
  snprintf(k, n, "%s/%s/%s", tipo, id, metaprov_idioma());
  return k;
}
static char *fichaBuscar(const char *tipo, const char *id) {
  char k[64], *r = NULL;
  int i;
  fichaChave(k, sizeof k, tipo, id);
  pthread_mutex_lock(&fichaTrava);
  for (i = 0; i < TK_FICHA_MAX && !r; i++)
    if (fichas[i].corpo && !strcmp(fichas[i].chave, k) &&
        time(NULL) - fichas[i].quando < TK_FICHA_TTL_S)
      r = strdup(fichas[i].corpo);
  pthread_mutex_unlock(&fichaTrava);
  return r;
}
static void fichaGuardar(const char *tipo, const char *id, const char *corpo) {
  char k[64], *c;
  int i;
  if (!corpo || strlen(corpo) > TK_FICHA_BYTES) return;
  c = strdup(corpo);
  if (!c) return;
  fichaChave(k, sizeof k, tipo, id);
  pthread_mutex_lock(&fichaTrava);
  for (i = 0; i < TK_FICHA_MAX; i++)
    if (fichas[i].corpo && !strcmp(fichas[i].chave, k)) break;
  if (i == TK_FICHA_MAX) { i = fichaProx; fichaProx = (fichaProx + 1) % TK_FICHA_MAX; }
  free(fichas[i].corpo);
  snprintf(fichas[i].chave, sizeof fichas[i].chave, "%s", k);
  fichas[i].corpo = c; fichas[i].quando = time(NULL); fichas[i].rede = 0;
  pthread_mutex_unlock(&fichaTrava);
}
// marcar > 0 records that the memory entry of (tipo, id) came from the network (marcar = provider + 2);
// returns that value while the entry is fresh, 0 otherwise.
static int fichaRede(const char *tipo, const char *id, int marcar) {
  char k[64];
  int i, r = 0;
  fichaChave(k, sizeof k, tipo, id);
  pthread_mutex_lock(&fichaTrava);
  for (i = 0; i < TK_FICHA_MAX; i++)
    if (fichas[i].corpo && !strcmp(fichas[i].chave, k)) {
      if (marcar > 0) fichas[i].rede = marcar;
      r = time(NULL) - fichas[i].quando < TK_FICHA_TTL_S ? fichas[i].rede : 0;
      break;
    }
  pthread_mutex_unlock(&fichaTrava);
  return r;
}

// NEGATIVE CACHE OF CINEMETA (P2). 329 lines of "episode missing from the
// Nuvio entry; Cinemeta does not have it either" in 14 records, with the SAME tt SxEy
// repeated on every sync (155 in a single record). Two things were repeating:
//   1. the LINE, per episode (tt:SxEy): the log noise;
//   2. the GET to Cinemeta, per series: the network.
// Both stay for 24 h without repeating. The log key is the EPISODE (S9E19 does not
// disappear, but it does not reprint; S9E2 is still checked, #356). The GET key
// is the SERIES, because without an entry there is nothing to check for any episode, and
// this only applies when the answer was "does not have it": a series that Cinemeta has stays
// in the positive cache (fichaGuardar), which comes first.
#define TK_CINE_NEG_MAX 32
#define TK_CINE_NEG_S (24 * 3600)
static struct { char chave[32]; time_t quando; } cineNeg[TK_CINE_NEG_MAX];
static int cineNegProx;
static pthread_mutex_t cineNegTrava = PTHREAD_MUTEX_INITIALIZER;

// 1 = the key (episode "tt:SxEy" or series "tt") already gave a negative within the time limit.
static int cineNegSabe(const char *chave) {
  int i, r = 0;
  pthread_mutex_lock(&cineNegTrava);
  for (i = 0; i < TK_CINE_NEG_MAX && !r; i++)
    if (cineNeg[i].chave[0] && !strcmp(cineNeg[i].chave, chave) &&
        time(NULL) - cineNeg[i].quando < TK_CINE_NEG_S)
      r = 1;
  pthread_mutex_unlock(&cineNegTrava);
  return r;
}

static void cineNegMarcar(const char *chave) {
  int i;
  pthread_mutex_lock(&cineNegTrava);
  for (i = 0; i < TK_CINE_NEG_MAX; i++)
    if (!strcmp(cineNeg[i].chave, chave)) break;
  if (i == TK_CINE_NEG_MAX) {
    for (i = 0; i < TK_CINE_NEG_MAX; i++)
      if (!cineNeg[i].chave[0]) break;
    if (i == TK_CINE_NEG_MAX) { i = cineNegProx; cineNegProx = (cineNegProx + 1) % TK_CINE_NEG_MAX; }
  }
  snprintf(cineNeg[i].chave, sizeof cineNeg[i].chave, "%s", chave);
  cineNeg[i].quando = time(NULL);
  pthread_mutex_unlock(&cineNegTrava);
}

// Cinemeta entry (only it) in its own cache, to check episodes that the
// Nuvio entry does not list. Returns a copy (free) or NULL.
static char *cinemetaDaSerie(const char *tipo, const char *serie) {
  MetaprovCineResult result;
  char *c = fichaBuscar("cinemeta-series", serie);
  if (c) return c;
  if (cineNegSabe(serie)) return NULL;   // did not have it: do not ask again
  c = metaprov_meta_cinemeta_com(tipo, serie, 8, NULL, NULL, &result);
  if (result == METAPROV_CINE_FOUND) fichaGuardar("cinemeta-series", serie, c);
  else if (result == METAPROV_CINE_ABSENT) cineNegMarcar(serie);
  return c;
}

// Weak: the tests that stand in for cwordem.c do not have it.
extern void cwo_conta_fim_marcar(const char *serie) __attribute__((weak));
static int enfeitar(CatItem *d, const char *tipo, uint64_t sessao) {
  if (!nv_perfil_sessao_atual(sessao)) return 0;
  char url[300], *corpo;
  char serie[24];
  const char *dp;
  int precisaCinemeta, proximo, confirmado, daConta, virou = 0, provFicha = -1;
  const char *epc;   // where the name and date of the "a seguir" episode come from
  char *corpoCine = NULL;
  // Artwork FIRST, no network: the same URL that trakt_lista already builds. Before, each
  // history/local item made a GET to Cinemeta just to read poster/logo:
  // measured 2.1 s on the Mac with parallelism, and worse: if Cinemeta failed the
  // item DISAPPEARED from the row (compaction). Metahub is deterministic by tt.
  arte_metahub_preencher(d);
  // Cinemeta only understands IMDb. Keep confirmed Simkl next-up entries
  // with their title even when the provider has no artwork for a fallback ID.
  if (strncmp(d->imdb, "tt", 2))
    return d->poster[0] || (d->titulo[0] && simkl_e_a_seguir && simkl_e_a_seguir(d->imdb));
  snprintf(serie, sizeof serie, "%s", d->imdb);
  dp = strchr(serie, ':');
  if (dp) *(char *)dp = 0;
  // Cinemeta only for what metahub does not have: validate "a seguir", synopsis,
  // runtime/meta and rating. The artwork is already there; a failure there does NOT delete the item.
  // Metadata validates guesses; Trakt next_episode already confirms its target.
  if (!nv_perfil_sessao_travar(sessao)) return 0;
  daConta = cwo_conta_a_seguir(d->imdb);
  proximo = ehProximo(d->imdb);
  confirmado = proximo == 2;
  proximo = proximo || daConta;
  nv_perfil_sessao_destravar();
  precisaCinemeta = proximo || d->tvdbEp > 0 || !d->sinopse[0] ||
                    !d->meta[0] || d->nota <= 0;
  if (!precisaCinemeta)
    return d->poster[0] != 0;

  // 8 s and not 20: up to eight of these in parallel before the first row.
  // Measured on the Mac: 2.1 s in the good case; with one slow item it was 20 s of emptiness.
  // Nuvio catalog first (5 s, and it disappears for 1 min if it drops), Cinemeta afterwards.
  { int deCache = 0;
    char dk[64];
    int daRede;
    corpo = fichaBuscar(tipo, serie);
    daRede = corpo ? fichaRede(tipo, serie, 0) : 0;
    if (daRede) provFicha = daRede - 2;   // same provider as the fetch that brought it
    if (!corpo) {
      // Disk: the entry from a previous run (6 h). Shows title, synopsis and
      // duration on the first round without network; memory and the network renew it.
      fichaChave(dk, sizeof dk, tipo, serie);
      corpo = fichameta_ler(dk, 6 * 3600);
      if (corpo) fichaGuardar(tipo, serie, corpo);
    }
    deCache = corpo != NULL;
    // A "a seguir" that the cache does not confirm may be a new episode: ask the network
    // before discarding the item.
    if (corpo && proximo && !confirmado && !daRede &&
        !metaep_existe(corpo, d->temporada, d->episodio) &&
        !metaep_proximo(corpo, d->temporada, d->episodio, NULL)) {
      free(corpo); corpo = NULL; deCache = 0;
    }
    if (!corpo) {
      corpo = metaprov_meta(tipo, serie, 8, &provFicha);
      if (corpo) {
        fichaGuardar(tipo, serie, corpo);
        fichaRede(tipo, serie, provFicha + 2);
        fichaChave(dk, sizeof dk, tipo, serie);
        fichameta_gravar(dk, corpo);
      }
    }
    (void)deCache; }
  marcarTentada(d->imdb);
  if (!corpo) {
    // A metadata outage cannot invalidate Trakt next_episode.
    if (proximo && !confirmado) return 0;
    return d->poster[0] != 0;
  }
  // Trakt identifies the episode by TVDB, while anime addons may expose another season
  // numbering. The entry was already obtained by the normal path; matching the ID here adds no
  // network and lets the card ask the source by the addon's canonical pair.
  if (!strcmp(tipo, "series") && d->tvdbEp > 0) {
    MetaEpInfo exato;
    if (metaep_buscar_tvdb(corpo, d->tvdbEp, &exato)) {
      d->temporada = exato.temporada; d->episodio = exato.episodio;
      snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", serie,
               d->temporada, d->episodio);
    }
  }
  // Only unconfirmed guesses may advance to another metadata episode.
  epc = corpo;
  if (proximo && !confirmado && !metaep_existe(corpo, d->temporada, d->episodio) &&
      !metaep_proximo(corpo, d->temporada, d->episodio, NULL) &&
      provFicha != METAPROV_CINEMETA && !strcmp(tipo, "series")) {
    // The Nuvio entry may be behind Cinemeta (The Rookie: 1 future episode
    // against 18). Before dropping the item, check there; the Nuvio entry stays
    // valid for everything else.
    corpoCine = cinemetaDaSerie(tipo, serie);
    if (corpoCine) {
      MetaEpInfo prox;
      if (metaep_existe(corpoCine, d->temporada, d->episodio)) {
        printf("[trakt] episodio ausente na ficha Nuvio; Cinemeta tem: %s S%dE%d\n",
               serie, d->temporada, d->episodio);
        epc = corpoCine;
      } else if (metaep_proximo(corpoCine, d->temporada, d->episodio, &prox)) {
        printf("[trakt] episodio ausente na ficha Nuvio; Cinemeta tem: %s S%dE%d\n",
               serie, prox.temporada, prox.episodio);
        epc = corpoCine;
      }
    }
    if (epc == corpo && (corpoCine || cineNegSabe(serie))) {
      char chave[32];
      snprintf(chave, sizeof chave, "%s:%d:%d", serie, d->temporada, d->episodio);
      // THE LINE does not reprint within 24 h: it was the map's noise (155 times the
      // same tt SxEy in one record). Another episode of the same series still comes out.
      if (!cineNegSabe(chave)) {
        printf("[trakt] episodio ausente na ficha Nuvio; Cinemeta tambem nao tem: %s S%dE%d\n",
               serie, d->temporada, d->episodio);
        cineNegMarcar(chave);
      }
    }
  }
  if (proximo) {
    MetaEpInfo prox;
    if (!confirmado && !metaep_existe(epc, d->temporada, d->episodio)) {
      if (metaep_proximo(epc, d->temporada, d->episodio, &prox)) {
        char velho[sizeof d->imdb];
        snprintf(velho, sizeof velho, "%s", d->imdb);
        d->temporada = prox.temporada;
        d->episodio = prox.episodio;
        snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", serie, d->temporada, d->episodio);
        // Only the account's one follows the new id. Trakt's stays as it was
        // (ehProximo of the new id is 0); changing it is not part of this fix.
        if (daConta && nv_perfil_sessao_travar(sessao)) {
          cwo_conta_trocar(velho, d->imdb); nv_perfil_sessao_destravar();
        }
        virou = 1;
      } else {
        // Casa (2026-12-13): a real answer only when the entry brought episodes and Cinemeta, if it was
        // needed, did not fail.
        if (daConta && cwo_conta_fim_marcar && js_array(corpo, NULL, "videos") &&
            (provFicha == METAPROV_CINEMETA || corpoCine || cineNegSabe(serie)))
          cwo_conta_fim_marcar(serie);
        free(corpo); free(corpoCine); return 0;
      }
    }
    metaep_nome(epc, d->temporada, d->episodio, d->nomeEpisodio, sizeof d->nomeEpisodio);
  }
  // THE AIR DATE OF THE "A SEGUIR" EPISODE (issue #127), from the same videos[]
  // that just confirmed it exists. It is what separates what has already aired
  // from what is still to come: the Continuar assistindo ordering (cwordem.h) puts the future
  // ones at the end or in their own row. It also applies to Simkl: its batch goes through
  // here (simkl_continuar -> trakt_enfeitar_lote). An episode without `released` has no date, and no date counts as aired, as on the web.
  if (d->progresso == 0 && d->temporada >= 0 && d->episodio > 0 && !strcmp(tipo, "series")) {
    char quando[40] = "";
    long long ms;
    if (metaep_lancamento(epc, d->temporada, d->episodio, quando, sizeof quando)) {
      ms = js_ms_iso(quando);
      if (nv_perfil_sessao_travar(sessao)) {
        cwo_marcar_estreia(d->imdb, ms > 0 ? ms : CWO_SEM_DATA); nv_perfil_sessao_destravar();
      }
      if (ms <= 0)
        printf("[trakt] estreia: %s sem released/firstAired no Cinemeta (\"%s\")\n",
               d->imdb, quando);
      // NEW SEASON OF THE ACCOUNT: only with a date, and up to 7 days ahead
      // (cwo_virada_aceita). A finished series with the next season only announced does not become "a seguir".
      if (daConta && virou &&
          !cwo_virada_aceita(ms > 0 ? ms : CWO_SEM_DATA, (long long)time(NULL) * 1000LL)) {
        printf("[trakt] a seguir da conta %s: temporada nova sem data ou a mais de 7 dias; fora\n",
               d->imdb);
        if (cwo_conta_fim_marcar) cwo_conta_fim_marcar(serie);
        free(corpo); free(corpoCine);
        return 0;
      }
    } else {
      printf("[trakt] estreia: %s fora do videos[] do Cinemeta; sem data\n", d->imdb);
      if (daConta && virou) { free(corpo); free(corpoCine); return 0; }
    }
  }
  // Only fills gaps: do not replace metahub with empty if Cinemeta omits it.
  if (!d->poster[0])   js_texto(corpo, NULL, "poster", d->poster, sizeof d->poster);
  if (!d->backdrop[0]) js_texto(corpo, NULL, "background", d->backdrop, sizeof d->backdrop);
  if (!d->logo[0])     js_texto(corpo, NULL, "logo", d->logo, sizeof d->logo);
  // Continuar assistindo WITHOUT artwork: ids without "tt" (or metahub without the title).
  // With `tmdb_enrich_continue_watching`, TMDB fills it in. With tt, metahub
  // has already filled it in; this block almost never runs on the hot path any more.
  if (ajustes_tmdb_cw() && (!d->backdrop[0] || !d->poster[0])) {
    const char *chave = desc_chave_tmdb();
    if (chave[0]) {
      char *c2;
      snprintf(url, sizeof url,
               "https://api.themoviedb.org/3/find/%s?api_key=%s"
               "&external_source=imdb_id", serie, chave);
      c2 = rede_baixar(url, 8);
      if (c2) {
        long idT = 0;
        const char *p = js_array(c2, NULL,
                      !strcmp(tipo, "series") ? "tv_results" : "movie_results");
        if (p) idT = (long)js_num(p, js_fim(p), "id", 0.0);
        free(c2);
        if (idT > 0) {
          snprintf(url, sizeof url,
                   "https://api.themoviedb.org/3/%s/%ld?api_key=%s&language=%s",
                   !strcmp(tipo, "series") ? "tv" : "movie", idT, chave,
                   desc_tmdb_idioma());
          c2 = rede_baixar(url, 8);
          if (c2) {
            char pp[160] = "";
            if (!d->backdrop[0] &&
                js_texto(c2, NULL, "backdrop_path", pp, sizeof pp) &&
                pp[0] == '/')
              // w1280 as in the rest of the app: w780 stretched for the hero of
              // 1421 (or 1920 full screen) came out blurry: #54.
              snprintf(d->backdrop, sizeof d->backdrop,
                       "https://image.tmdb.org/t/p/w1280%s", pp);
            pp[0] = 0;
            if (!d->poster[0] &&
                js_texto(c2, NULL, "poster_path", pp, sizeof pp) &&
                pp[0] == '/')
              snprintf(d->poster, sizeof d->poster,
                       "https://image.tmdb.org/t/p/w342%s", pp);
            free(c2);
          }
        }
      }
    }
  }
  if (!d->titulo[0]) js_texto(corpo, NULL, "name", d->titulo, sizeof d->titulo);
  if (!d->sinopse[0]) js_texto(corpo, NULL, "description", d->sinopse, sizeof d->sinopse);
  if (!d->backdrop[0] && strlen(d->poster) < sizeof d->backdrop)
    snprintf(d->backdrop, sizeof d->backdrop, "%s", d->poster);
  if (!d->meta[0] || d->restanteMin <= 0) {
    char r[24] = "", ano[24] = "";
    js_texto(corpo, NULL, "runtime", r, sizeof r);
    // The Nuvio catalog has no SERIES duration, only per episode ("25min"):
    // the one from the first episode plays the part of Cinemeta's "54 min".
    if (!r[0]) { const char *v = js_videos_temporadas_falsas(corpo) ? NULL : js_array(corpo, NULL, "videos");
                 if (v) js_texto(v, js_fim(v), "runtime", r, sizeof r); }
    metaprov_duracao(r, sizeof r);
    js_texto(corpo, NULL, "releaseInfo", ano, sizeof ano);
    { char *tr = strstr(ano, "\xe2\x80\x93"); if (tr) *tr = 0; }
    if (ano[0] >= '0' && ano[0] <= '9' && ano[1] && ano[2] && ano[3] && ano[4] == '-') ano[4] = 0;
    if (!d->meta[0])
      snprintf(d->meta, sizeof d->meta, "%.20s%s%.20s", ano,
               (ano[0] && r[0]) ? "  \xc2\xb7  " : "", r);
    // Missing minutes: Trakt gives the %, Cinemeta gives the duration.
    if (d->restanteMin <= 0) {
      if (d->progresso > 0 && d->progresso < 100) {
        int total = atoi(r);
        if (total > 0) d->restanteMin = total - (total * d->progresso) / 100;
      } else if (d->progresso == 0) {
        d->restanteMin = atoi(r);
      }
    }
  }
  if (!d->genero[0])
    snprintf(d->genero, sizeof d->genero, "%s",
             i18n(strcmp(tipo, "series") ? "Filme" : "Programa de TV"));
  // THE RATING COMES FROM THE ROOT: in a series the meta has videos[] below, but imdbRating
  // exists only in the outer object (same field as the catalog). x10, issue #87.
  if (d->nota <= 0) {
    double nota = js_num(corpo, NULL, "imdbRating", 0.0);
    if (nota > 0.0) {
      int n10 = (int)(nota * 10.0 + 0.5);
      if (n10 > 99) n10 /= 10;
      d->nota = n10;
    }
  }
  free(corpo);
  free(corpoCine);
  return d->poster[0] != 0;
}

// READY = artwork + synopsis + RATING (#243). Without the rating, the item that came from Trakt
// (extended=full brings artwork and synopsis) never reached Cinemeta, the only source of the
// `nota`, and the IMDb badge stayed blank. The guard remains: it only skips the network
// for whoever already has everything.
static int itemPronto(const CatItem *d) {
  return d->poster[0] && d->backdrop[0] && d->sinopse[0] &&
         (d->nota > 0 || jaTentada(d->imdb));
}

// ENRICHING IN PARALLEL.
//
// Artwork comes from metahub (no GET). Cinemeta only enters when the synopsis/
// runtime/rating is missing or to validate "a seguir". Up to 8 GETs in parallel in the
// worst case; whoever already came from Trakt `extended=full` skips everything.
//
// Each `enfeitar` writes only to its own CatItem and does not touch shared state,
// so parallelizing it is direct. The history order is preserved because each thread writes to the
// position that was already its own.
// Casa (2026-12-15): 4 instead of 3, "Continue watching faster"; SIMKL now enriches its batch at the same time as Trakt.
#define TK_FIOS 4

typedef struct { CatItem *d; char tipo[8]; int ok; } TarefaEnf;
// THE QUEUE OF EACH BATCH BELONGS TO THE BATCH (B2, startup). They were global (enfTarefas/enfN/
// enfProx), which forced whoever enriches to run one at a time: the social feed waited for the whole
// "Continuar assistindo" row (measured on the LG: 7 s, and 2.7 s
// on Android) only because both shared this queue. With a queue per batch, the two batches
// enrich at the same time; each thread writes only to the CatItem it took.
typedef struct {
  TarefaEnf *t;
  int n, prox;
  uint64_t sessao;
  pthread_mutex_t trava;
} FilaEnf;

static void *fioEnfeitar(void *u) {
  FilaEnf *f = (FilaEnf *)u;
  for (;;) {
    int meu;
    pthread_mutex_lock(&f->trava);
    if (f->prox >= f->n) { pthread_mutex_unlock(&f->trava); return NULL; }
    meu = f->prox++;
    pthread_mutex_unlock(&f->trava);
    { CatItem *d = f->t[meu].d;
      // Ready = artwork + synopsis. Artwork alone (metahub) may still want
      // Cinemeta for text; `ok` 1 survives compaction.
      if (itemPronto(d)) f->t[meu].ok = 1;
      else f->t[meu].ok = enfeitar(d, f->t[meu].tipo, f->sessao); }
  }
}

// Roda a fila em TK_FIOS fios e espera todos.
static void enfeitarFila(FilaEnf *f) {
  pthread_t fios[TK_FIOS];
  int criados = 0, q;
  pthread_mutex_init(&f->trava, NULL);
  f->prox = 0;
  for (q = 0; q < TK_FIOS; q++)
    if (pthread_create(&fios[criados], NULL, fioEnfeitar, f) == 0) criados++;
  if (!criados) fioEnfeitar(f);      // no threads: in series, same result
  for (q = 0; q < criados; q++) pthread_join(fios[q], NULL);
  pthread_mutex_destroy(&f->trava);
}

// ENRICH the n items on TK_FIOS threads, and only then compact. Compacts whoever
// was left without a poster (id without tt / without metahub) or a "a seguir" whose episode Cinemeta
// does not confirm. It NO LONGER compacts for a generic Cinemeta failure:
// the artwork already came from metahub.
//
// It is public because the "Continuar assistindo" row built from LOCAL progress
// (descoberta.c, without Trakt) needs exactly the same enrichment: it has imdb,
// type and percentage, and lacks artwork, synopsis and remaining minutes.
int trakt_enfeitar_lote_sessao(CatItem *saida, int n, uint64_t sessao) {
  int jaFeitos = 0, q0;
  if (!nv_perfil_sessao_atual(sessao) || n <= 0) return 0;
  // WHOEVER ALREADY HAS EVERYTHING DOES NOT GO BACK TO THE NETWORK. The item coming from Trakt with
  // `?extended=full` arrives with artwork and synopsis (see doBlocoTrakt); the item coming from LOCAL
  // progress arrives empty: metahub covers the artwork without Cinemeta, and Cinemeta is only tried for text. The guard works by CONTENT, not by origin.
  for (q0 = 0; q0 < n; q0++)
    if (itemPronto(&saida[q0])) jaFeitos++;
  if (jaFeitos) { printf("[trakt] enfeite: %d de %d ja vieram prontos\n", jaFeitos, n);
                  fflush(stdout); }
  if (jaFeitos == n) return n;
  { FilaEnf fila;
    fila.t = calloc((size_t)n, sizeof(TarefaEnf));
    fila.n = n; fila.sessao = sessao;
    if (fila.t) {
      int q, r, w;
      for (q = 0; q < n; q++) {
        fila.t[q].d = &saida[q];
        snprintf(fila.t[q].tipo, sizeof fila.t[q].tipo, "%s", saida[q].tipo);
      }
      enfeitarFila(&fila);
      for (r = 0, w = 0; r < n; r++)
        if (fila.t[r].ok) { if (w != r) saida[w] = saida[r]; w++; }
      n = w;
      free(fila.t);
    } else {
      // No memory for the queue: in series, on its own thread.
      int r, w;
      for (r = 0, w = 0; r < n; r++)
        if (itemPronto(&saida[r]) ||
            enfeitar(&saida[r], saida[r].tipo, sessao)) { if (w != r) saida[w] = saida[r]; w++; }
      n = w;
    } }
  return nv_perfil_sessao_atual(sessao) ? n : 0;
}

int trakt_enfeitar_lote(CatItem *saida, int n) {
  return trakt_enfeitar_lote_sessao(saida, n, nv_perfil_sessao_ler());
}

// THE PLAYBACK RECORD IDS from the last read, so they can be DELETED.
// Filled in trakt_continuar; consumed by trakt_playback_remover. The same amount that the row shows fits with room to spare.
#define TK_PLAY_MAX 64
typedef struct { char chave[64], visivel[64]; long long id; } TkPlay;
static TkPlay play[TK_PLAY_MAX];   // nPlay: ver trakt_esquecer

// Removes the item from the Trakt resume bar. `imdb` is the COMPOSITE key, the same way
// trakt_continuar built it ("tt123:2:8" for a series, "tt123" for a movie), which is exactly
// what CatItem.imdb carries in a row item.
//
// Returns 0 when there is nothing to delete: Trakt off, or an unknown id because
// the row came from the ACCOUNT's progress and not from Trakt. This is not an error; the caller
// has its own removal to do in any case.
int trakt_remocao_capturar(TraktRemocao *r, const char *imdb) {
  if (!r || !imdb || !*imdb) return 0;
  memset(r, 0, sizeof *r); snprintf(r->imdb, sizeof r->imdb, "%s", imdb);
  HistoricoPedido pedido = historicoPedido();
  if (!pedido.aut[0] || !pedidoTravar(pedido)) return 0;
  r->destino.sessao = pedido.sessao; r->destino.mapa = pedido.mapa; r->destino.credencial = pedido.credencial;
  snprintf(r->destino.aut, sizeof r->destino.aut, "%s", pedido.aut);
  snprintf(r->destino.chave, sizeof r->destino.chave, "%s", pedido.chave);
  pthread_mutex_lock(&playTrava);
  for (int i = 0; i < nPlay && r->n < TRAKT_REMOVER_MAX; i++)
    if (play[i].id && (!strcmp(play[i].chave, imdb) || !strcmp(play[i].visivel, imdb)))
      r->ids[r->n++] = play[i].id;
  pthread_mutex_unlock(&playTrava); pedidoDestravar();
  return 1;
}
int trakt_remocao_executar(const TraktRemocao *r) {
  if (!r || !r->destino.aut[0] || r->n < 1 || r->n > TRAKT_REMOVER_MAX) return 0;
  HistoricoPedido pedido = { .sessao = r->destino.sessao, .mapa = r->destino.mapa, .credencial = r->destino.credencial };
  snprintf(pedido.aut, sizeof pedido.aut, "%s", r->destino.aut);
  snprintf(pedido.chave, sizeof pedido.chave, "%s", r->destino.chave);
  const char *cab[4]; char aut[200], chave[140], url[96]; int todos = 1;
  if (!cabecalhosCongelados(pedido, cab, aut, sizeof aut, chave, sizeof chave)) return 0;
  for (int i = 0; i < r->n; i++) {
    int st = 0;
    snprintf(url, sizeof url, "https://api.trakt.tv/sync/playback/%lld", r->ids[i]);
    char *res = rede_apagar(url, 20, cab, &st); int ok = st >= 200 && st < 300; free(res);
    if (ok && pedidoTravar(pedido)) {
      pthread_mutex_lock(&playTrava);
      for (int k = 0; k < nPlay; k++)
        if (play[k].id == r->ids[i] &&
            (!strcmp(play[k].chave, r->imdb) || !strcmp(play[k].visivel, r->imdb))) {
          play[k].chave[0] = 0; play[k].visivel[0] = 0;
        }
      pthread_mutex_unlock(&playTrava); pedidoDestravar();
    }
    if (!ok) todos = 0;
    printf("[trakt] playback remover %s (id %lld) -> %s (HTTP %d)\n", r->imdb, r->ids[i], ok ? "ok" : "falhou", st);
  }
  fflush(stdout); return todos;
}
int trakt_playback_remover(const char *imdb) {
  TraktRemocao r;
  return trakt_remocao_capturar(&r, imdb) && trakt_remocao_executar(&r);
}

// HIDES (or undoes) THE SERIES IN TRAKT'S "PROGRESS WATCHED" (#203). This is what stops the
// "a seguir" from coming back from Trakt on another device: /sync/playback only has the paused one;
// the next episode comes from the series progress, which Trakt lets you hide at
// /users/hidden/progress_watched. One POST, synchronous: call it from a work thread. Trakt's limit for POST: 1/s, and here one goes out per gesture.
// Only works with IMDb (tt...); an id from another catalog does not exist in Trakt.
int trakt_progresso_ocultar_destino(const TraktDestino *destino, const char *imdb, int ocultar) {
  const char *cab[5];
  char aut[200], chaveCab[140], id[24], url[96];
  Jsw w;
  char *r;
  int i, st = 0, ok;
  if (!destino || !destino->aut[0] || !imdb || imdb[0] != 't' || imdb[1] != 't') return 0;
  for (i = 0; imdb[i] && imdb[i] != ':' && i < (int)sizeof id - 1; i++) id[i] = imdb[i];
  id[i] = 0;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_chave(&w, "shows");
  jsw_arr_ini(&w);
  jsw_obj_ini(&w);
  jsw_chave(&w, "ids");
  jsw_obj_ini(&w);
  jsw_cs(&w, "imdb", id);
  jsw_obj_fim(&w);
  jsw_obj_fim(&w);
  jsw_arr_fim(&w);
  jsw_obj_fim(&w);
  HistoricoPedido pedido = { .sessao = destino->sessao, .mapa = destino->mapa, .credencial = destino->credencial };
  snprintf(pedido.aut, sizeof pedido.aut, "%s", destino->aut);
  snprintf(pedido.chave, sizeof pedido.chave, "%s", destino->chave);
  if (!cabecalhosCongelados(pedido, cab, aut, sizeof aut, chaveCab, sizeof chaveCab)) { jsw_livre(&w); return 0; }
  snprintf(url, sizeof url, "https://api.trakt.tv/users/hidden/progress_watched%s",
           ocultar ? "" : "/remove");
  r = rede_postar_st(url, 20, cab, jsw_texto_final(&w), &st);
  jsw_livre(&w);
  ok = st >= 200 && st < 300;
  free(r);
  printf("[trakt] %s %s do progresso -> %s (HTTP %d)\n",
         ocultar ? "ocultar" : "reexibir", id, ok ? "ok" : "falhou", st);
  fflush(stdout);
  return ok;
}

int trakt_progresso_ocultar(const char *imdb, int ocultar) {
  TraktDestino d;
  return trakt_destino_capturar(&d) && trakt_progresso_ocultar_destino(&d, imdb, ocultar);
}

// MARKS OR UNMARKS A BATCH OF EPISODES IN TRAKT.
//
// One POST, not one per episode: /sync/history and /sync/history/remove accept
// shows[{ids:{imdb}, seasons:[{number, episodes:[{number}]}]}], and it is this shape that makes
// "up to here" and "the whole season" a single request. Marking 20 episodes one by one would be 20 trips and 20 chances to finish halfway.
//
// SYNCHRONOUS, on the thread of whoever called. The screen already applied the local effect before
// arriving here (vistoep_marcar_lote), so what is expected here is the confirmation, not the drawing. Whoever calls
// from the drawing thread must send it to its own thread; today the only caller comes from episodios.c via app.c.
//
// The batch arrives ORDERED by season, but that is not assumed: the loop groups
// by looking for each season once, which for the few episodes of one gesture
// costs less than sorting.
int trakt_episodios_marcar_alvos_destino(const TraktDestino *destino, const char *imdb,
                           const TraktEpisodioAlvo *alvos, int qtd, int visto) {
  const char *cab[4];
  char aut[200], chaveCab[140], id[24], url[64];
  Jsw w;
  char *r;
  int i, j, st = 0, ok, numericos = 0, exatos = 0;
  // 256 and not 64: the season batch now also comes from the catalog (visto.c),
  // and an anime season goes past 64: with 64 the rest was silently cut off.
  char feita[256];
  if (!destino || !destino->aut[0] || !imdb || imdb[0] != 't' || !alvos || qtd < 1) return 0;
  if (qtd > (int)sizeof feita) qtd = (int)sizeof feita;
  for (i = 0; imdb[i] && imdb[i] != ':' && i < (int)sizeof id - 1; i++) id[i] = imdb[i];
  id[i] = 0;
  if (!id[0]) return 0;
  memset(feita, 0, sizeof feita);
  for (i = 0; i < qtd; i++) {
    if (alvos[i].tvdbEp <= 0) numericos++;
    else {
      for (j = 0; j < i; j++) if (alvos[j].tvdbEp == alvos[i].tvdbEp) break;
      if (j == i) exatos++;
    }
  }

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  if (exatos) {
    jsw_chave(&w, "episodes");
    jsw_arr_ini(&w);
    for (i = 0; i < qtd; i++) if (alvos[i].tvdbEp > 0) {
      for (j = 0; j < i; j++) if (alvos[j].tvdbEp == alvos[i].tvdbEp) break;
      if (j < i) continue;
      jsw_obj_ini(&w); jsw_chave(&w, "ids"); jsw_obj_ini(&w);
      jsw_ci(&w, "tvdb", alvos[i].tvdbEp); jsw_obj_fim(&w); jsw_obj_fim(&w);
    }
    jsw_arr_fim(&w);
  }
  if (numericos) {
    jsw_chave(&w, "shows");
    jsw_arr_ini(&w);
    jsw_obj_ini(&w);
    jsw_chave(&w, "ids");
    jsw_obj_ini(&w);
    jsw_cs(&w, "imdb", id);
    jsw_obj_fim(&w);
    jsw_chave(&w, "seasons");
    jsw_arr_ini(&w);
    for (i = 0; i < qtd; i++) {
      if (feita[i] || alvos[i].tvdbEp > 0) continue;
      jsw_obj_ini(&w);
      jsw_ci(&w, "number", alvos[i].par.temporada);
      jsw_chave(&w, "episodes");
      jsw_arr_ini(&w);
      for (j = i; j < qtd; j++) {
        if (feita[j] || alvos[j].tvdbEp > 0 ||
            alvos[j].par.temporada != alvos[i].par.temporada) continue;
        feita[j] = 1;
        jsw_obj_ini(&w);
        jsw_ci(&w, "number", alvos[j].par.episodio);
        jsw_obj_fim(&w);
      }
      jsw_arr_fim(&w);
      jsw_obj_fim(&w);
    }
    jsw_arr_fim(&w);
    jsw_obj_fim(&w);
    jsw_arr_fim(&w);
  }
  jsw_obj_fim(&w);

  HistoricoPedido pedido = { .sessao = destino->sessao, .mapa = destino->mapa, .credencial = destino->credencial };
  snprintf(pedido.aut, sizeof pedido.aut, "%s", destino->aut);
  snprintf(pedido.chave, sizeof pedido.chave, "%s", destino->chave);
  if (!cabecalhosCongelados(pedido, cab, aut, sizeof aut, chaveCab, sizeof chaveCab)) { jsw_livre(&w); return 0; }
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/history%s",
           visto ? "" : "/remove");
  r = rede_postar_st(url, 20, cab, jsw_texto_final(&w), &st);
  jsw_livre(&w);
  ok = st >= 200 && st < 300;
  // O corpo diz quantos o Trakt de fato mexeu (added/deleted/not_found): HTTP
  // 200 com "not_found" era indistinguivel de sucesso (Silo, 08/10).
  printf("[trakt] %s %d episodios de %s -> %s (HTTP %d) %.160s\n",
         visto ? "marcar" : "desmarcar", qtd, id, ok ? "ok" : "falhou", st,
         r ? r : "");
  free(r);
  fflush(stdout);
  return ok;
}

int trakt_titulo_marcar_destino(const TraktDestino *d, const char *imdb, const char *tipo, int visto) {
  const char *cab[4];
  char aut[200], chave[140], corpo[200], url[80], id[24];
  int st = 0;
  if (!d || !imdb || imdb[0] != 't') return 0;
  size_t n = strcspn(imdb, ":");
  if (n >= sizeof id) return 0;
  memcpy(id, imdb, n); id[n] = 0;
  HistoricoPedido p = { .sessao = d->sessao, .mapa = d->mapa, .credencial = d->credencial };
  snprintf(p.aut, sizeof p.aut, "%s", d->aut);
  snprintf(p.chave, sizeof p.chave, "%s", d->chave);
  if (!cabecalhosCongelados(p, cab, aut, sizeof aut, chave, sizeof chave)) return 0;
  snprintf(corpo, sizeof corpo, "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}",
           tipo && !strcmp(tipo, "series") ? "shows" : "movies", id);
  snprintf(url, sizeof url, "https://api.trakt.tv/sync/history%s", visto ? "" : "/remove");
  char *r = rede_postar_st(url, 20, cab, corpo, &st);
  int ok = r && st >= 200 && st < 300;
  free(r);
  return ok;
}

int trakt_episodios_marcar_destino(const TraktDestino *destino, const char *imdb,
                                   const VistoPar *pares, int qtd, int visto) {
  TraktEpisodioAlvo alvos[256];
  if (!pares || qtd < 1) return 0;
  if (qtd > (int)(sizeof alvos / sizeof alvos[0])) qtd = (int)(sizeof alvos / sizeof alvos[0]);
  for (int i = 0; i < qtd; i++) { alvos[i].par = pares[i]; alvos[i].tvdbEp = 0; }
  return trakt_episodios_marcar_alvos_destino(destino, imdb, alvos, qtd, visto);
}

int trakt_destino_capturar(TraktDestino *d) {
  if (!d) return 0;
  HistoricoPedido p = historicoPedido();
  memset(d, 0, sizeof *d); d->sessao = p.sessao; d->mapa = p.mapa; d->credencial = p.credencial;
  snprintf(d->aut, sizeof d->aut, "%s", p.aut); snprintf(d->chave, sizeof d->chave, "%s", p.chave);
  return p.aut[0] != 0;
}
int trakt_episodios_marcar(const char *imdb, const VistoPar *pares, int qtd, int visto) {
  TraktDestino d;
  if (!trakt_destino_capturar(&d)) return 0;
  return trakt_episodios_marcar_destino(&d, imdb, pares, qtd, visto);
}

// The resume bar comes from /sync/playback and does not say whether the title was
// marked as watched. We query the real history once in the same discovery cycle so that the
// modal does not treat high progress as proof of having watched it.
// For series, records with `episode` are deliberately ignored: having watched one episode
// does not mean having marked the whole series as watched.
static void carregarHistoricoReal(const char *const *cab, HistoricoPedido pedido,
                                    TkUltimo *ultSaida, int *nUltSaida) {
  char *corpo = provedorBaixar("https://api.trakt.tv/sync/history?limit=100&extended=full", 25, cab);
  const char *p;
  if (!corpo) return;
  if (!historicoPedidoAtual(pedido)) { free(corpo); return; }
  *nUltSaida = 0;
  p = strchr(corpo, '[');
  p = p ? p + 1 : NULL;
  while (p && *p) {
    const char *f, *obj;
    char id[24] = "";
    const char *tipo = NULL;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_fim(p);
    { const char *ep = strstr(p, "\"episode\"");
      if (ep && ep < f) {
        // EPISODE: does not mark the series as watched (see above), but notes the
        // last one watched of each series. The history comes from the most recent to the
        // oldest; on a TIE of instant (a series marked whole at once) the largest episode is kept:
        // tk_ult_anotar, issue #213.
        const char *sh = strstr(p, "\"show\"");
        char id[24] = "";
        if (sh && sh < f) js_texto(sh, js_fim(strchr(sh, '{')), "imdb", id, sizeof id);
        if (id[0]) {
          const char *fe = js_fim(strchr(ep, '{'));
          char quando[40] = "";
          js_texto(p, f, "watched_at", quando, sizeof quando);
          tk_ult_anotar_tvdb(ultSaida, nUltSaida, TK_ULT_MAX, id,
                        (int)js_num(ep, fe, "season", 0), (int)js_num(ep, fe, "number", 0),
                        quando[0] ? js_ms_iso(quando) : 0, metaep_tvdb_video(ep, fe));
        }
        p = js_prox(f);
        continue;
      } }
    obj = strstr(p, "\"movie\"");
    if (obj && obj < f) tipo = "movie";
    else {
      obj = strstr(p, "\"show\"");
      if (obj && obj < f) tipo = "series";
    }
    if (obj && tipo) {
      const char *fo = js_fim(strchr(obj, '{'));
      js_texto(obj, fo, "imdb", id, sizeof id);
      if (id[0]) historicoDefinirPedido(id, tipo, 1, pedido);
    }
    p = js_prox(f);
  }
  free(corpo);
}

// ALL SERIES WATCHED ON TRAKT (issue traktcw, log PRPMM8). The history above
// only has the last 100 plays: whoever watched series in the Trakt app (or imported them) and has
// something else recent had no "a seguir" candidate, nor the watched-series badge on the poster; they only showed up after opening the title
// (extras.c). /sync/watched/shows?extended=noseasons is light (no episode map, which the old
// measurement showed to be unreliable) and brings the instant of the last episode; the one who says the "next" is /progress/watched in consultarProximos.
// It enters with season -1: without confirmed progress there is no episode guess.
static const char *filmesPula(const char *p);
static const char *filmesObjetoFim(const char *p);

static void carregarSeriesVistas(const char *const *cab, HistoricoPedido pedido,
                                 TkUltimo **ult, int *nUlt, int *ultCap) {
  TkUltimo *acc = NULL;
  int nAcc = 0, cap = 0, pagina = 1, ok = 0;
  char *anterior = NULL;
  if (!historicoPedidoAtual(pedido)) return;
  for (;; pagina++) {
    char url[128], *corpo;
    const char *p;
    int st = 0, objetos = 0;
    snprintf(url, sizeof url,
             "https://api.trakt.tv/sync/watched/shows?extended=noseasons&page=%d&limit=250", pagina);
    corpo = provedorBaixarSt(url, 25, cab, &st);
    if (!corpo || st != 200 || (anterior && !strcmp(anterior, corpo))) { free(corpo); break; }
    free(anterior); anterior = corpo;
    p = filmesPula(corpo);
    if (*p != '[') break;
    p = filmesPula(p + 1);
    while (*p == '{') {
      const char *f, *sh;
      f = filmesObjetoFim(p);
      if (!f) break;
      objetos++;
      sh = strstr(p, "\"show\"");
      if (sh && sh < f) {
        char id[24] = "", quando[40] = "";
        js_texto(sh, js_fim(strchr(sh, '{')), "imdb", id, sizeof id);
        js_texto(p, sh, "last_watched_at", quando, sizeof quando);
        if (!quando[0]) js_texto(p, f, "last_watched_at", quando, sizeof quando);
        if (!strncmp(id, "tt", 2)) {
          long long ms = quando[0] ? js_ms_iso(quando) : 0;
          if (nAcc == cap) {
            if (cap > INT_MAX / 2) goto fimSeries;
            int novaCap = cap ? cap * 2 : 128;
            TkUltimo *novo = realloc(acc, sizeof *acc * (size_t)novaCap);
            if (!novo) goto fimSeries;
            acc = novo; cap = novaCap;
          }
          snprintf(acc[nAcc].imdb, sizeof acc[0].imdb, "%s", id);
          acc[nAcc].temporada = -1;
          acc[nAcc].episodio = (int)((ms / 1000) & 0x3fffffff) + 1;
          acc[nAcc].quandoMs = ms;
          acc[nAcc].tvdbEp = 0;
          nAcc++;
        }
      }
      p = filmesPula(f);
      if (*p == ']') break;
      if (*p != ',') break;
      p = filmesPula(p + 1);
      if (*p != '{') break;
    }
    if (*p != ']' || *filmesPula(p + 1)) break;
    if (!objetos) { ok = 1; break; }
    if (pagina == INT_MAX || !historicoPedidoAtual(pedido)) break;
  }
fimSeries:
  free(anterior);
  if (!ok || !historicoPedidoAtual(pedido)) {
    free(acc);
    printf("[trakt] series vistas: falhou na pagina %d; lista anterior mantida\n", pagina);
    fflush(stdout);
    return;
  }
  if (nAcc > INT_MAX - *nUlt) { free(acc); return; }
  if (*ultCap < *nUlt + nAcc) {
    TkUltimo *novo = realloc(*ult, sizeof **ult * (size_t)(*nUlt + nAcc));
    if (!novo) { free(acc); return; }
    *ult = novo; *ultCap = *nUlt + nAcc;
  }
  for (int i = 0; i < nAcc; i++) {
    int k;
    for (k = 0; k < *nUlt; k++) if (!strcmp((*ult)[k].imdb, acc[i].imdb)) break;
    if (k == *nUlt) (*ult)[(*nUlt)++] = acc[i];
  }
  free(acc);
  printf("[trakt] series vistas: %d (%d pagina(s))\n", nAcc, pagina);
  fflush(stdout);
}

// THE TRAKT "A SEGUIR" ITSELF (issue #213). The history only says the last
// episode watched; whoever knows whether there is still something to watch is /shows/<id>/progress/
// watched (next_episode). One GET per candidate series, TK_FIOS in parallel,
// only for whoever passed the playback filter. Network failure: the history's guess stays, as before (the enfeitar still checks Cinemeta).
typedef struct { int u, estado, t, e, tvdbEp; } TarefaProx;
typedef struct {
  TarefaProx *tarefas; const TkUltimo *ult;
  int n, prox; const char *const *cab; HistoricoPedido pedido;
  pthread_mutex_t trava;
} FilaProx;

// MEMORY OF THE CONFIRMED "A SEGUIR" (B2, startup). Each round of discovery (startup, profile choice, sync that brought addons, 5 min cycle)
// redid a GET per candidate series: 21 of them = ~4 s measured on the LG and on Android, almost always with the same answer. The "next episode" that Trakt returns is a function
// of what was watched, and what was watched appears in the last episode of the history;
// so the key (series, season and episode watched) is enough: watch one more,
// the key changes and the GET goes out again. It keeps only the POSITIVE answer (state 1):
// "no next" changes on its own when the new episode airs, and is not kept.
#define TK_PROX_MEM 64
static struct { char imdb[24]; int tv, ev, t, e, tvdbEp; } proxMem[TK_PROX_MEM];
static int nProxMem, proxMemProx;
static pthread_mutex_t proxMemTrava = PTHREAD_MUTEX_INITIALIZER;

static int proxMemBuscar(const char *imdb, int tv, int ev, int *t, int *e, int *tvdbEp) {
  int i, r = 0;
  pthread_mutex_lock(&proxMemTrava);
  for (i = 0; i < nProxMem && !r; i++)
    if (proxMem[i].tv == tv && proxMem[i].ev == ev && !strcmp(proxMem[i].imdb, imdb)) {
      *t = proxMem[i].t; *e = proxMem[i].e; *tvdbEp = proxMem[i].tvdbEp; r = 1;
    }
  pthread_mutex_unlock(&proxMemTrava);
  return r;
}
static void proxMemGuardar(const char *imdb, int tv, int ev, int t, int e, int tvdbEp,
                           HistoricoPedido pedido) {
  int i;
  if (!pedidoTravar(pedido)) return;
  pthread_mutex_lock(&proxMemTrava);
  for (i = 0; i < nProxMem; i++)
    if (!strcmp(proxMem[i].imdb, imdb)) break;
  if (i == nProxMem) {
    if (nProxMem < TK_PROX_MEM) i = nProxMem++;
    else { i = proxMemProx; proxMemProx = (proxMemProx + 1) % TK_PROX_MEM; }
  }
  snprintf(proxMem[i].imdb, sizeof proxMem[i].imdb, "%s", imdb);
  proxMem[i].tv = tv; proxMem[i].ev = ev; proxMem[i].t = t; proxMem[i].e = e;
  proxMem[i].tvdbEp = tvdbEp;
  pthread_mutex_unlock(&proxMemTrava);
  pedidoDestravar();
}
// Esquecida quando a credencial muda (outra conta Trakt, outro historico).
static void proxMemLimpar(void) {
  pthread_mutex_lock(&proxMemTrava);
  nProxMem = 0; proxMemProx = 0;
  pthread_mutex_unlock(&proxMemTrava);
}

// The "a seguir" GETs are only network waiting: more threads than the enrichment.
#define TK_FIOS_PROX 6

static void *fioProximo(void *x) {
  FilaProx *fila = x;
  donoHttpDefinir(fila->pedido);
  for (;;) {
    int meu, tv, ev;
    char url[160], *corpo;
    const char *imdb;
    pthread_mutex_lock(&fila->trava);
    if (fila->prox >= fila->n) { pthread_mutex_unlock(&fila->trava); return NULL; }
    meu = fila->prox++;
    pthread_mutex_unlock(&fila->trava);
    if (!historicoPedidoAtual(fila->pedido)) return NULL;
    TarefaProx *tarefa = &fila->tarefas[meu];
    const TkUltimo *ultimo = &fila->ult[tarefa->u];
    imdb = ultimo->imdb; tv = ultimo->temporada; ev = ultimo->episodio;
    if (pedidoTravar(fila->pedido)) {
      int achou = proxMemBuscar(imdb, tv, ev, &tarefa->t, &tarefa->e, &tarefa->tvdbEp);
      pedidoDestravar();
      if (achou) {
        tarefa->estado = 1;
        historicoDefinirPedido(imdb, "series", 0, fila->pedido);
        continue;
      }
    } else return NULL;
    snprintf(url, sizeof url,
             "https://api.trakt.tv/shows/%s/progress/watched?hidden=false&specials=false", imdb);
    corpo = provedorBaixar(url, 8, fila->cab);
    tarefa->estado = tk_prog_proximo(corpo, &tarefa->t, &tarefa->e);
    if (tarefa->estado == 1 && corpo) {
      const char *p = strstr(corpo, "\"next_episode\"");
      p = p ? strchr(p, '{') : NULL;
      if (p) tarefa->tvdbEp = metaep_tvdb_video(p, js_fim(p));
    }
    // THE WATCHED-SERIES BADGE COMES OUT HERE, not from opening the title: the header
    // (aired/completed, before "seasons") says whether everything that aired has been watched.
    if (corpo) {
      const char *sz = strstr(corpo, "\"seasons\"");
      const char *fimCab = sz ? sz : corpo + strlen(corpo);
      int exib = (int)js_num(corpo, fimCab, "aired", 0.0);
      int vist = (int)js_num(corpo, fimCab, "completed", 0.0);
      if (exib > 0) historicoDefinirPedido(imdb, "series", vist >= exib, fila->pedido);
    }
    if (tarefa->estado == 1)
      proxMemGuardar(imdb, tv, ev, tarefa->t, tarefa->e, tarefa->tvdbEp, fila->pedido);
    free(corpo);
  }
}

static void consultarProximos(TarefaProx *v, int n, const TkUltimo *ultimo,
                               const char *const *cab, HistoricoPedido pedido) {
  pthread_t fios[TK_FIOS_PROX];
  int q, criados = 0;
  if (n <= 0) return;
  FilaProx fila = { .tarefas = v, .ult = ultimo, .n = n, .cab = cab, .pedido = pedido };
  pthread_mutex_init(&fila.trava, NULL);
  for (q = 0; q < TK_FIOS_PROX && q < n; q++)
    if (pthread_create(&fios[criados], NULL, fioProximo, &fila) == 0) criados++;
  if (!criados) fioProximo(&fila);
  for (q = 0; q < criados; q++) pthread_join(fios[q], NULL);
  pthread_mutex_destroy(&fila.trava);
}

// ALL WATCHED MOVIES (#212). carregarHistoricoReal reads the last 100
// plays, and whoever watches series fills that limit with episodes: in the #212 log
// ("historico: 12 serie(s) com ultimo episodio visto") no movie got in, and the
// watched badge on the poster and the eye on the detail had nowhere to come from.
// The full map comes from ALL the pages of /sync/watched/movies. Since
// June 2026, without page/limit Trakt only returns the first 100 movies.
//
// It only downloads again when Trakt says something changed: /sync/last_activities is a body of
// ~1 KB, and the discovery cycle runs every 5 min. What the person marks on this TV has already gone into the
// history right away (ctxmenu/app), without waiting.
typedef struct { char (*ids)[24]; size_t n, cap; } FilmesVistos;

static const char *filmesPula(const char *p) {
  while (*p && (unsigned char)*p <= ' ') p++;
  return p;
}

// The shared reader tolerates a truncated object. Here an incomplete body cannot confirm the activity or publish half the map.
static const char *filmesObjetoFim(const char *p) {
  char pilha[64];
  size_t n = 0;
  int texto = 0;
  for (; *p; p++) {
    if (texto) {
      if (*p == '\\') { if (!p[1]) return NULL; p++; }
      else if (*p == '"') texto = 0;
    } else if (*p == '"') texto = 1;
    else if (*p == '{' || *p == '[') {
      if (n == sizeof pilha) return NULL;
      pilha[n++] = *p;
    } else if (*p == '}' || *p == ']') {
      if (!n || pilha[n - 1] != (*p == '}' ? '{' : '[')) return NULL;
      if (--n == 0) return p + 1;
    }
  }
  return NULL;
}

static int filmesAdicionar(FilmesVistos *v, const char *id) {
  if (v->n >= INT_MAX) return 0;
  if (v->n == v->cap) {
    size_t cap = v->cap ? v->cap * 2 : 256;
    void *novo;
    if (cap < v->cap || cap > SIZE_MAX / sizeof *v->ids) return 0;
    novo = realloc(v->ids, cap * sizeof *v->ids);
    if (!novo) return 0;
    v->ids = novo; v->cap = cap;
  }
  snprintf(v->ids[v->n++], sizeof *v->ids, "%s", id);
  return 1;
}

// Returns the number of OBJECTS, including movies without IMDb: those do not enter
// the catalog, but they cannot be confused with the empty page that ends it.
static int filmesLerPagina(const char *corpo, FilmesVistos *v) {
  const char *p;
  int objetos = 0;
  if (!corpo) return -1;
  p = filmesPula(corpo);
  if (*p != '[') return -1;
  p = filmesPula(p + 1);
  while (*p != ']') {
    const char *f, *obj;
    char id[24] = "";
    if (*p != '{' || objetos == INT_MAX) return -1;
    f = filmesObjetoFim(p);
    if (!f) return -1;
    obj = strstr(p, "\"movie\"");
    if (obj && obj < f) {
      const char *o = filmesPula(obj + 7);
      if (*o == ':') {
        o = filmesPula(o + 1);
        if (*o == '{') js_texto(o, filmesObjetoFim(o), "imdb", id, sizeof id);
      }
    }
    if (id[0] && !filmesAdicionar(v, id)) return -1;
    objetos++;
    p = filmesPula(f);
    if (*p == ']') break;
    if (*p != ',') return -1;
    p = filmesPula(p + 1);
    if (*p != '{') return -1;
  }
  return *filmesPula(p + 1) ? -1 : objetos;
}

static int filmesAplicar(const FilmesVistos *v, HistoricoPedido pedido) {
  int atual;
  if (!pedidoTravar(pedido)) return 0;
  atual = 1;
  for (size_t i = 0; atual && i < v->n; i++)
    atual = cat_historico_definir_se_geracao(v->ids[i], "movie", 1, pedido.mapa);
  pedidoDestravar();
  if (atual && v->n) {
    printf("[visto] marcado por trakt-importacao pos=0 dur=0 assistido=0s n=%zu filmes (sem reproducao local)\n", v->n);
    fflush(stdout);
  }
  return atual;
}

int trakt_ler_filmes_vistos(const char *corpo) {
  FilmesVistos v = {0};
  HistoricoPedido pedido = historicoPedido();
  int n = filmesLerPagina(corpo, &v);
  if (n >= 0) { if (filmesAplicar(&v, pedido)) n = (int)v.n; else n = -1; }
  free(v.ids);
  return n;
}

static void carregarFilmesVistos(const char *const *cab, HistoricoPedido pedido) {
  FilmesVistos v = {0};
  char ativ[40] = "";
  char url[128], *anterior = NULL;
  int pagina = 1, ok = 0;
  char *corpo = provedorBaixar("https://api.trakt.tv/sync/last_activities", 15, cab);
  if (corpo) {
    const char *m = strstr(corpo, "\"movies\"");
    const char *o = m ? strchr(m, '{') : NULL;
    if (o) js_texto(o, js_fim(o), "watched_at", ativ, sizeof ativ);
    free(corpo);
  }
  pthread_mutex_lock(&travaCred);
  int repetida = pedido.credencial == credGeracao && pedido.mapa == filmesAtivMapa &&
    ativ[0] && !strcmp(ativ, filmesAtiv);
  pthread_mutex_unlock(&travaCred);
  if (!historicoPedidoAtual(pedido) || repetida) return;
  for (;;) {
    int st = 0, n;
    snprintf(url, sizeof url, "https://api.trakt.tv/sync/watched/movies?page=%d&limit=250", pagina);
    corpo = provedorBaixarSt(url, 25, cab, &st);
    if (!corpo || st != 200 || (anterior && !strcmp(anterior, corpo))) { free(corpo); break; }
    n = filmesLerPagina(corpo, &v);
    free(anterior); anterior = corpo;
    if (n < 0) break;
    // Trakt may cap the page below the requested limit. Only [] ends it;
    // a page of 37 objects may still have another after it.
    if (!n) { ok = 1; break; }
    if (pagina == INT_MAX || !historicoPedidoAtual(pedido)) break;
    pagina++;
  }
  free(anterior);
  if (ok && filmesAplicar(&v, pedido)) {
    if (pedidoTravar(pedido)) {
    if (ativ[0]) {
      snprintf(filmesAtiv, sizeof filmesAtiv, "%s", ativ);
      filmesAtivMapa = pedido.mapa;
    }
    pedidoDestravar();
    }
    printf("[trakt] filmes vistos: %d (%d pagina(s))\n", (int)v.n, pagina);
  } else printf("[trakt] filmes vistos: falhou na pagina %d; mapa anterior mantido\n", pagina);
  fflush(stdout);
  free(v.ids);
}

static _Atomic int continuarFalhou;
int trakt_continuar_falhou(void) { return continuarFalhou; }

// ONE WORK, ONE CARD (#244). /sync/playback brings one record per pause: the same
// episode paused on five devices was five identical CatItem. The one with the newest `retomadoMs` per work is kept (the same rule as continuarLocal), at the position of the first. The ids of the discarded records move to the key of the one kept,
// so trakt_playback_remover deletes ALL of them at once.
static size_t obraLen(const char *imdb) {
  const char *c = strchr(imdb, ':');
  return c ? (size_t)(c - imdb) : strlen(imdb);
}
static int dedupObras(CatItem *v, int n, TkPlay *playLocal, int nPlayLocal) {
  int i, j, w = 0;
  for (i = 0; i < n; i++) {
    size_t L = obraLen(v[i].imdb);
    int achou = -1;
    for (j = 0; j < w && achou < 0; j++)
      if (obraLen(v[j].imdb) == L && !strncmp(v[j].imdb, v[i].imdb, L)) achou = j;
    if (achou < 0) { if (w != i) v[w] = v[i]; w++; continue; }
    { char velho[sizeof v[0].imdb];
      int k;
      if (v[i].retomadoMs > v[achou].retomadoMs) {
        snprintf(velho, sizeof velho, "%s", v[achou].imdb);
        v[achou] = v[i];
      } else snprintf(velho, sizeof velho, "%s", v[i].imdb);
      for (k = 0; k < nPlayLocal; k++)
        if (!strcmp(playLocal[k].chave, velho))
          snprintf(playLocal[k].chave, sizeof playLocal[k].chave, "%s", v[achou].imdb);
      printf("[trakt] playback repetido de %.*s; fica o mais recente (%s)\n",
             (int)L, v[achou].imdb, v[achou].imdb); }
  }
  return w;
}

// HISTORY AND WATCHED MOVIES DO NOT DEPEND ON PLAYBACK (B2, startup). The three
// GETs went out one after the other (playback, history, last_activities + movie pages) and, on the LG and on Android, they were ~4 s of the 9-14 s until the "Continuar
// assistindo" row. Now they go out together; each writes to its own state (play[]/nPlay
// only playback, ult[]/nUlt only history, the watched map under travaCred).
typedef struct {
  const char *const *cab; HistoricoPedido pedido; TkUltimo **ult; int *nUlt, *ultCap;
} PedidoHist;

// *ult entra com TK_ULT_MAX vagas (o historico); as series vistas crescem a tabela.
static void carregarHistoricoTudo(const char *const *cab, HistoricoPedido pedido,
                                  TkUltimo **ult, int *nUlt, int *ultCap) {
  carregarHistoricoReal(cab, pedido, *ult, nUlt);
  carregarSeriesVistas(cab, pedido, ult, nUlt, ultCap);
}
static void *fioHistorico(void *u) {
  PedidoHist *h = (PedidoHist *)u;
  donoHttpDefinir(h->pedido);
  carregarHistoricoTudo(h->cab, h->pedido, h->ult, h->nUlt, h->ultCap);
  return NULL;
}
static void *fioFilmesVistos(void *u) {
  PedidoHist *h = (PedidoHist *)u;
  donoHttpDefinir(h->pedido);
  carregarFilmesVistos(h->cab, h->pedido);
  return NULL;
}

int trakt_continuar(CatItem *saida, int max) {
  const char *cab[4];
  char aut[200], chave[140];
  char *corpo;
  const char *p;
  int n = 0;
  TkPlay playLocal[TK_PLAY_MAX] = {0}; int nPlayLocal = 0;
  TkUltimo *ultLocal; int nUltLocal = 0, capUltLocal = TK_ULT_MAX;
  TkProximo proxIdsLocal[TK_ULT_MAX] = {0}; int nProxLocal = 0;
  HistoricoPedido pedido = historicoPedido();
  if (!cabecalhosPedido(pedido, cab, aut, sizeof aut, chave, sizeof chave)) return 0;
  if (pedidoTravar(pedido)) { continuarFalhou = 0; pedidoDestravar(); } else return 0;
  if (!(ultLocal = calloc(TK_ULT_MAX, sizeof *ultLocal))) {
    if (pedidoTravar(pedido)) { continuarFalhou = 1; pedidoDestravar(); }
    return 0;
  }
  // History and watched movies on their own threads while the playback downloads. Without a thread (pthread_create failed, or WebAssembly without threads): they stay in series,
  // after the playback, as before.
  PedidoHist ph = { cab, pedido, &ultLocal, &nUltLocal, &capUltLocal };
  pthread_t fioHist, fioFilmes;
  int hist = pthread_create(&fioHist, NULL, fioHistorico, &ph) == 0;
  int filmes = pthread_create(&fioFilmes, NULL, fioFilmesVistos, &ph) == 0;
  corpo = provedorBaixar("https://api.trakt.tv/sync/playback?extended=full", 25, cab);
  if (!corpo) {
    if (hist) pthread_join(fioHist, NULL);
    if (filmes) pthread_join(fioFilmes, NULL);
    if (pedidoTravar(pedido)) { continuarFalhou = 1; pedidoDestravar(); }
    free(ultLocal);
    printf("[trakt] sem resposta\n"); return 0;
  }
  // The completion proof needs to be ready before consuming playback slots.
  if (hist) pthread_join(fioHist, NULL);
  else carregarHistoricoTudo(cab, pedido, &ultLocal, &nUltLocal, &capUltLocal);
  if (!historicoPedidoAtual(pedido)) {
    free(corpo); free(ultLocal); if (filmes) pthread_join(fioFilmes, NULL); return 0;
  }
  // The body is an array at the root; js_array looks for a key, so it is walked by hand.
  p = strchr(corpo, '[');
  p = p ? p + 1 : NULL;
  while (p && *p && n < max) {
    const char *f;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_fim(p);
    {
      CatItem *d = &saida[n];
      const char *ep = strstr(p, "\"episode\"");
      int serie = ep && ep < f;
      char imdb[24] = "";
      memset(d, 0, sizeof *d);
      d->progresso = (int)js_num(p, f, "progress", 0.0);
      if (d->progresso < ajustes_cw_minimo() || d->progresso >= ajustes_cw_concluido()) {
        p = js_prox(f); continue;
      }
      // WHEN it was paused. It is the only data in this response that allows comparing
      // a Trakt item with one from the Nuvio account progress: without it the "Continuar
      // assistindo" row would have to guess the order between the two sources.
      // See retomadoMs in catalogo.h and montarContinuar in descoberta.c.
      { char quando[40];
        if (js_texto(p, f, "paused_at", quando, sizeof quando))
          d->retomadoMs = js_ms_iso(quando); }
      // The "movie"/"show" block has the title and the ids; the "episode" has
      // season and number. Searching for "imdb" in the whole range would pick up the episode's, which addons also accept but which does not identify the work.
      { const char *bloco = strstr(p, serie ? "\"show\"" : "\"movie\"");
        if (bloco && bloco < f) {
          const char *fb = js_fim(strchr(bloco, '{'));
          js_texto(bloco, fb, "title", d->titulo, sizeof d->titulo);
          js_texto(bloco, fb, "imdb", imdb, sizeof imdb);
          // ARTWORK, SYNOPSIS AND DURATION ALREADY COME HERE (extended=full). Without this each
          // item cost a GET to Cinemeta, up to 15 of them before the first row of the home even existed.
          doBlocoTrakt(d, bloco, fb, serie ? "series" : "movie");
        } }
      if (!imdb[0]) { p = js_prox(f); continue; }
      if (serie) {
        const char *fe = js_fim(strchr(ep, '{'));
        d->temporada = (int)js_num(ep, fe, "season", 1);
        d->episodio  = (int)js_num(ep, fe, "number", 0);
        d->tvdbEp = metaep_tvdb_video(ep, fe);
        js_texto(ep, fe, "title", d->nomeEpisodio, sizeof d->nomeEpisodio);
        snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb,
                 d->temporada >= 0 && d->episodio > 0 ? d->temporada : 1, d->episodio > 0 ? d->episodio : 1);
        snprintf(d->tipo, sizeof d->tipo, "series");
      } else {
        snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
        snprintf(d->tipo, sizeof d->tipo, "movie");
      }
      // Only the later history of the SAME episode confirms advancing a paused one.
      int concluiu = 0;
      for (int u = 0; u < nUltLocal && !concluiu; u++)
        concluiu = !strcmp(ultLocal[u].imdb, imdb) && ultLocal[u].quandoMs > d->retomadoMs &&
          ((d->tvdbEp > 0 && ultLocal[u].tvdbEp > 0) ? d->tvdbEp == ultLocal[u].tvdbEp :
           (ultLocal[u].temporada == d->temporada && ultLocal[u].episodio == d->episodio));
      if (serie && concluiu) { p = js_prox(f); continue; }
      // THE ID OF THE PLAYBACK RECORD, kept here and nowhere else.
      //
      // Trakt removes an item from the resume bar with DELETE
      // /sync/playback/<id>, and that <id> belongs to the RECORD, not to the title or the
      // IMDb. Without keeping it at read time there is no way to delete it later, and that was
      // the missing half of issue #22: "I select remove, the prompt goes away and
      // nothing is removed". The local one was deleted; Trakt's came back on the next cycle.
      //
      // SIDE TABLE, and not a field in CatItem: sizeof(CatItem) is part of the header of the
      // disk cache (catalogo.c), and growing the struct invalidates every Home cache already written.
      //
      // The "id" at the top of the object is the record's; the nested blocks carry
      // "ids" (plural), which does not match the search for "id".
      { double pid = js_num(p, f, "id", 0.0);
        if (nPlayLocal < TK_PLAY_MAX && pid > 0.0) {
          snprintf(playLocal[nPlayLocal].chave, sizeof playLocal[nPlayLocal].chave, "%s", d->imdb);
          snprintf(playLocal[nPlayLocal].visivel, sizeof playLocal[nPlayLocal].visivel, "%s", d->imdb);
          playLocal[nPlayLocal].id = (long long)pid;
          nPlayLocal++;
        }
      }
      // Enriching is left for AFTER the loop, in parallel. Here the item is already assembled:
      // only the artwork and synopsis are missing, and they come from the network.
      n++;
      n = dedupObras(saida, n, playLocal, nPlayLocal);
    }
    p = js_prox(f);
  }
  free(corpo);
  // The watched movies keep running during the "a seguir" GETs and the enrichment
  // below; they are only awaited at the end, before the row goes out.
  if (!filmes) carregarFilmesVistos(cab, pedido);
  printf("[trakt] historico: %d serie(s) com ultimo episodio visto\n", nUltLocal);
  // Up Next uses Trakt next_episode when available. Only history guesses
  // need episode validation during metadata enrichment.
  nProxLocal = 0;
  { int u, nTar = 0, acabou = 0;
    TarefaProx *tar = calloc((size_t)nUltLocal, sizeof *tar);
    int *tarDe = calloc((size_t)nUltLocal, sizeof *tarDe); // ultLocal[u] -> indice em tar[]
    if (nUltLocal && (!tar || !tarDe)) {
      free(tar); free(tarDe); free(ultLocal);
      if (filmes) pthread_join(fioFilmes, NULL);
      if (pedidoTravar(pedido)) { continuarFalhou = 1; pedidoDestravar(); }
      return 0;
    }
    // Without the "Proximo episodio" toggle the GET still goes out: it is what gives the badge.
    for (u = 0; u < nUltLocal; u++) {
      tarDe[u] = -1;
      if (ultLocal[u].temporada == 0 || ultLocal[u].episodio <= 0 || strncmp(ultLocal[u].imdb, "tt", 2)) continue;
      tar[nTar].u = u; tar[nTar].estado = -1; tar[nTar].t = tar[nTar].e = 0;
      tarDe[u] = nTar++;
    }
    consultarProximos(tar, nTar, ultLocal, cab, pedido);
    for (u = 0; ajustes_cw_proximo() && u < nUltLocal; u++) {
      int k, ja = 0, alvo, proxT = ultLocal[u].temporada, proxE = ultLocal[u].episodio + 1;
      int proxTvdb = 0;
      size_t L = strlen(ultLocal[u].imdb);
      if (ultLocal[u].temporada == 0 || ultLocal[u].episodio <= 0) continue;
      for (k = 0; k < n; k++)
        if (!strncmp(saida[k].imdb, ultLocal[u].imdb, L) &&
            (saida[k].imdb[L] == 0 || saida[k].imdb[L] == ':')) { ja = 1; break; }
      if (ja) continue;
      if (tarDe[u] >= 0) {
        TarefaProx *r = &tar[tarDe[u]];
        if (r->estado == 0) {
          // Trakt says there is no next: the series is over (or everything that aired has already been
          // watched). It is not "continuar".
          printf("[trakt] a seguir: %s sem proximo no Trakt (ultimo visto T%dE%d); fora\n",
                 ultLocal[u].imdb, ultLocal[u].temporada, ultLocal[u].episodio);
          acabou++;
          continue;
        }
        if (r->estado == 1) { proxT = r->t; proxE = r->e; proxTvdb = r->tvdbEp; }
      }
      // Unknown episode (coming from /sync/watched/shows): without the next from
      // Trakt there is no possible guess.
      if (ultLocal[u].temporada < 0 && !(tarDe[u] >= 0 && tar[tarDe[u]].estado == 1)) continue;
      // Pausados validos nunca cedem lugar a sugestoes de outras obras.
      if (n < max) alvo = n++;
      else {
        int vel = -1;
        for (k = 0; k < n; k++)
          if (saida[k].progresso == 0 &&
              (vel < 0 || saida[k].retomadoMs < saida[vel].retomadoMs)) vel = k;
        if (vel < 0 || saida[vel].retomadoMs >= ultLocal[u].quandoMs) continue;
        alvo = vel;
      }
      { CatItem *d = &saida[alvo];
        memset(d, 0, sizeof *d);
        d->temporada = proxT;
        d->episodio = proxE;
        d->tvdbEp = proxTvdb;
        snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", ultLocal[u].imdb, d->temporada, d->episodio);
        snprintf(d->tipo, sizeof d->tipo, "series");
        d->progresso = 0;
        d->retomadoMs = ultLocal[u].quandoMs;
        if (nProxLocal < TK_ULT_MAX) {
          TkProximo *p = &proxIdsLocal[nProxLocal++];
          snprintf(p->id, sizeof p->id, "%s", d->imdb);
          p->confirmado = tarDe[u] >= 0 && tar[tarDe[u]].estado == 1;
        }
        printf("[trakt] a seguir: %s (ultimo visto T%dE%d, %lld)\n", d->imdb, ultLocal[u].temporada, ultLocal[u].episodio, ultLocal[u].quandoMs);
      }
    }
    if (nTar)
      printf("[trakt] a seguir conferido no Trakt: %d serie(s), %d sem proximo\n", nTar, acabou);
    free(tar); free(tarDe);
  }
  // Last watched first, including next episodes after a completed episode.
  { int a, b;
    for (a = 1; a < n; a++) {
      CatItem t = saida[a];
      for (b = a - 1; b >= 0 && saida[b].retomadoMs < t.retomadoMs; b--)
        saida[b + 1] = saida[b];
      saida[b + 1] = t;
    } }
  // THE MAP OF WATCHED EPISODES DOES NOT COME FROM HERE. It is fetched by SERIES, in
  // extras.c, when that title's episode list opens, and from there it feeds
  // vistoep.h. An earlier attempt used /sync/watched/shows, which the documentation describes as the full map per season; MEASURED on the TV with
  // 75 series, it returned 90675 bytes with ZERO occurrences of "seasons" and
  // "number", even with ?extended=full. Do not retry without a new measurement.

  // Publish only complete request-owned tables. No old worker can refill
  // them after a new profile opening clears them.
  if (pedidoTravar(pedido)) {
    if (ultCap < nUltLocal) {
      TkUltimo *novo = realloc(ult, sizeof *ult * (size_t)nUltLocal);
      if (novo) { ult = novo; ultCap = nUltLocal; }
    }
    nUlt = ultCap >= nUltLocal ? nUltLocal : 0;
    if (nUlt) memcpy(ult, ultLocal, sizeof *ult * (size_t)nUlt);
    memcpy(proxIds, proxIdsLocal, sizeof proxIdsLocal); nProxIds = nProxLocal;
    pthread_mutex_lock(&playTrava);
    memcpy(play, playLocal, sizeof playLocal); nPlay = nPlayLocal;
    pthread_mutex_unlock(&playTrava);
    pedidoDestravar();
    n = trakt_enfeitar_lote_sessao(saida, n, pedido.sessao);
    // Enriching may translate Trakt's numbering to the addon's canonical numbering. Keep the original key for DELETE, but also publish the key that the user has started to see.
    for (int i = 0; i < nPlayLocal; i++) {
      size_t L = obraLen(playLocal[i].chave);
      for (int k = 0; k < n; k++)
        if (obraLen(saida[k].imdb) == L && !strncmp(saida[k].imdb, playLocal[i].chave, L)) {
          snprintf(playLocal[i].visivel, sizeof playLocal[i].visivel, "%s", saida[k].imdb);
          break;
        }
    }
    { TkProximo mapeados[TK_ULT_MAX] = {0}; int nm = 0;
      for (int i = 0; i < nProxLocal && nm < TK_ULT_MAX; i++) {
        size_t L = obraLen(proxIdsLocal[i].id);
        for (int k = 0; k < n; k++)
          if (obraLen(saida[k].imdb) == L && !strncmp(saida[k].imdb, proxIdsLocal[i].id, L)) {
            mapeados[nm] = proxIdsLocal[i];
            snprintf(mapeados[nm].id, sizeof mapeados[nm].id, "%s", saida[k].imdb);
            nm++;
            break;
          }
      }
      memset(proxIdsLocal, 0, sizeof proxIdsLocal);
      memcpy(proxIdsLocal, mapeados, sizeof mapeados); nProxLocal = nm;
    }
    if (pedidoTravar(pedido)) {
      memcpy(proxIds, proxIdsLocal, sizeof proxIdsLocal); nProxIds = nProxLocal;
      pthread_mutex_lock(&playTrava);
      memcpy(play, playLocal, sizeof playLocal); nPlay = nPlayLocal;
      pthread_mutex_unlock(&playTrava);
      pedidoDestravar();
    }
  } else n = 0;
  free(ultLocal);
  if (filmes) pthread_join(fioFilmes, NULL);

  printf("[trakt] %d em andamento\n", n);
  fflush(stdout);
  return historicoPedidoAtual(pedido) ? n : 0;
}

// Some clients get a 401 only on the aggregated feed. The graph and the public
// history of the profiles stay accessible with the same credential.
static char *socialPorSeguidos(const char *const *cab, int max) {
  char *lista=provedorBaixar("https://api.trakt.tv/users/me/following?extended=full",10,cab);
  if(!lista)return NULL;
  char *out=calloc(1,262144);size_t used=1;int n=0,consultados=0;
  if(!out){free(lista);return NULL;}out[0]='[';
  const char *p=strchr(lista,'[');p=p?p+1:NULL;
  while(p&&*p&&n<max&&consultados<8) {
    while(*p&&(unsigned char)*p<=' ')p++;
    if(*p!='{')break;
    const char *f=js_fim(p),*u=strstr(p,"\"user\"");
    if(!u||u>=f){p=js_prox(f);continue;}
    u=strchr(u,'{');const char *uf=js_fim(u);char id[128]="",url[400];
    js_texto(u,uf,"slug",id,sizeof id);
    if(!id[0] || strspn(id,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")!=strlen(id)){p=js_prox(f);continue;}
    consultados++;
    snprintf(url,sizeof url,"https://api.trakt.tv/users/%s/watching?extended=full",id);
    char *body=provedorBaixar(url,8,cab);int agora=body&&strchr(body,'{');
    if(!agora){free(body);snprintf(url,sizeof url,"https://api.trakt.tv/users/%s/history?limit=1&extended=full",id);body=provedorBaixar(url,8,cab);}
    const char *b=body?strchr(body,'{'):NULL,*bf=b?js_fim(b):NULL;
    if(b&&bf&&bf>b+1) {
      size_t un=(size_t)(uf-u),bn=(size_t)(bf-b-2);
      if(used+un+bn+80<262144){
        int k=snprintf(out+used,262144-used,"%s{\"user\":%.*s,%s%.*s}",n?",":"",(int)un,u,
            agora?"\"action\":\"watching\",":"",(int)bn,b+1);
        used+=(size_t)k;n++;
      }
    }
    free(body);p=js_prox(f);
  }
  out[used++]=']';out[used]=0;free(lista);
  printf("[trakt] social: %d seguidos consultados, %d atividades\n",consultados,n);
  return out;
}

// Zeroed by trakt_definir: a new credential may have the scope that was missing.
static _Atomic int socialSemFeed;
void trakt_social_reavaliar(void) { socialSemFeed = 0; }

int trakt_social(CatItem *saida, int max) {
  const char *cab[4];
  char aut[200], chave[140], *corpo;
  const char *p;
  int n = 0;
  // THE AGGREGATED FEED DOES NOT EXIST FOR THIS ACCOUNT, and that does not change in the middle of the
  // session. MEASURED on the LG: both /activities answer 401 always, and the app
  // paid for both on EVERY home cycle before falling back. A new token
  // (trakt_definir) clears the mark, because then the answer may change.
  if (!ligado || max < 1) return 0;
  HistoricoPedido pedido = historicoPedido();
  if (!cabecalhosPedido(pedido, cab, aut, sizeof aut, chave, sizeof chave)) return 0;
  corpo = NULL;
  if (!socialSemFeed) {
    corpo = provedorBaixar(
      "https://api.trakt.tv/users/me/friends/activities?extended=full&page=1&limit=12",
      20, cab);
    // Accounts without the new social scope may get a 401 on the `friends` graph,
    // even though the token stays valid for history. `following` is the honest fallback:
    // they are still people chosen by the owner, never global activity.
    if (!corpo) corpo = provedorBaixar(
      "https://api.trakt.tv/users/me/following/activities?extended=full&page=1&limit=12",
      20, cab);
    if (!corpo) {
      if (pedidoTravar(pedido)) { socialSemFeed = 1; pedidoDestravar(); }
      printf("[trakt] feed agregado indisponivel nesta conta; usando os seguidos\n");
      fflush(stdout);
    }
  }
  if (!corpo) corpo=socialPorSeguidos(cab,max);
  if (!corpo) { printf("[trakt] feed social indisponivel\n"); return 0; }
  p = strchr(corpo, '['); p = p ? p + 1 : NULL;
  while (p && *p && n < max) {
    const char *f, *bu, *bm, *bs, *be, *fb;
    CatItem *d;
    char imdb[24] = "", pessoa[64] = "", acao[32] = "";
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_fim(p);
    bu = strstr(p, "\"user\"");
    bm = strstr(p, "\"movie\"");
    bs = strstr(p, "\"show\"");
    be = strstr(p, "\"episode\"");
    if (!bu || bu >= f || ((!bm || bm >= f) && (!bs || bs >= f))) {
      p = js_prox(f); continue;
    }
    d = &saida[n]; memset(d, 0, sizeof *d);
    fb = js_fim(strchr(bu, '{'));
    js_texto(bu, fb, "name", pessoa, sizeof pessoa);
    if (!pessoa[0]) js_texto(bu, fb, "username", pessoa, sizeof pessoa);
    js_texto(bu, fb, "slug", d->socialSlug, sizeof d->socialSlug);
    const char *avatar = strstr(bu, "\"avatar\"");
    if (avatar && avatar < fb) js_texto(avatar, fb, "full", d->socialAvatar, sizeof d->socialAvatar);
    snprintf(d->socialNome, sizeof d->socialNome, "%s", pessoa[0] ? pessoa : "Amigo");
    js_texto(p, f, "action", acao, sizeof acao);
    snprintf(d->pais, sizeof d->pais, "%s", pessoa[0] ? pessoa : "Amigo");
    snprintf(d->provNome, sizeof d->provNome, "%s",
             !strcmp(acao,"watching") ? "assistindo agora" :
             !strcmp(acao, "watch") || !strcmp(acao, "scrobble") ? "assistiu" :
             !strcmp(acao, "checkin") ? "registrou um check-in" :
             !strcmp(acao, "rating") ? "avaliou" : "atividade recente");
    snprintf(d->socialAcao, sizeof d->socialAcao, "%s", d->provNome);
    if (bs && bs < f) {
      fb = js_fim(strchr(bs, '{'));
      js_texto(bs, fb, "title", d->titulo, sizeof d->titulo);
      js_texto(bs, fb, "imdb", imdb, sizeof imdb);
      snprintf(d->tipo, sizeof d->tipo, "series");
      doBlocoTrakt(d, bs, fb, "series");
      if (be && be < f) {
        const char *fe = js_fim(strchr(be, '{'));
        d->temporada = (int)js_num(be, fe, "season", 0);
        d->episodio = (int)js_num(be, fe, "number", 0);
        js_texto(be, fe, "title", d->nomeEpisodio, sizeof d->nomeEpisodio);
        // i18n here, in a worker thread: it is safe. The table is const and
        // idioma_registrar goes out on the first line when NUVIO_TEXTO_DUMP is not
        // on. The label is KEPT in the item, so changing the language requires a rebuild; ajustes.c already calls desc_repetir() on that change.
        snprintf(d->direcao, sizeof d->direcao, i18n("T%dE%d%s%s"), d->temporada,
                 d->episodio, d->nomeEpisodio[0] ? "  \xc2\xb7  " : "",
                 d->nomeEpisodio);
      }
    } else {
      fb = js_fim(strchr(bm, '{'));
      js_texto(bm, fb, "title", d->titulo, sizeof d->titulo);
      js_texto(bm, fb, "imdb", imdb, sizeof imdb);
      snprintf(d->tipo, sizeof d->tipo, "movie");
      doBlocoTrakt(d, bm, fb, "movie");
      snprintf(d->direcao, sizeof d->direcao, "Filme");
    }
    if (!imdb[0]) { p = js_prox(f); continue; }
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    n++;
    p = js_prox(f);
  }
  free(corpo);
  // The feed already comes ordered from the most recent. The artwork is resolved in parallel,
  // with the same limit of three connections used by Continue Watching.
  if (n > 0) {
    FilaEnf fila;
    fila.t = calloc((size_t)n, sizeof *fila.t);
    fila.n = n; fila.sessao = pedido.sessao;
    if (fila.t) {
      int q;
      for (q = 0; q < n; q++) {
        fila.t[q].d = &saida[q];
        snprintf(fila.t[q].tipo, sizeof fila.t[q].tipo, "%s", saida[q].tipo);
      }
      enfeitarFila(&fila);
      // Unavailable artwork must not erase a real person from the feed.
      free(fila.t);
    }
  }
  printf("[trakt] %d atividades de amigos\n", n); fflush(stdout);
  return historicoPedidoAtual(pedido) ? n : 0;
}

static void perfilGenero(PerfilDados *d, const char *nome) {
  int i;
  if (!nome || !*nome) return;
  static const char *en[]={"drama","science-fiction","comedy","crime","thriller","action","mystery","history","fantasy","horror","adventure","romance","documentary","animation"};
  static const char *pt[]={"Drama","Ficção científica","Comédia","Crime","Suspense","Ação","Mistério","História","Fantasia","Terror","Aventura","Romance","Documentário","Animação"};
  for (unsigned k=0;k<sizeof en/sizeof *en;k++) if(!strcmp(nome,en[k])) {nome=pt[k];break;}
  for (i=0;i<d->nGeneros;i++) if (!strcmp(d->generos[i].nome,nome)) {
    d->generos[i].quantidade++; return;
  }
  if (d->nGeneros < PERFIL_MAX_GENEROS) {
    PerfilGenero *g=&d->generos[d->nGeneros++];
    snprintf(g->nome,sizeof g->nome,"%s",nome); g->quantidade=1;
  }
}

static void perfilGenerosJson(PerfilDados *d, const char *b, const char *f) {
  const char *g = strstr(b,"\"genres\"");
  if (!g || g >= f || !(g=strchr(g,'[')) || g>=f) return;
  g++;
  while (g < f) {
    char nome[40]; size_t n=0;
    while (g<f && *g!='\"' && *g!=']') g++;
    if (g>=f || *g==']') break;
    g++;
    while (g<f && *g!='\"' && n+1<sizeof nome) nome[n++]=*g++;
    nome[n]=0; perfilGenero(d,nome);
    if (g<f) g++;
  }
}

int trakt_perfil(PerfilDados *d) {
  const char *cab[4]; char aut[200],chave[140],url[360],*corpo;
  time_t agora=time(NULL); struct tm tmv=*localtime(&agora);
  char inicio[48]; int diasNoMes;
  PerfilDestaque *ranking;
  int nRanking = 0;
  if (!d || !ligado) return 0;
  memset(d,0,sizeof *d);
  HistoricoPedido pedido = historicoPedido();
  if (!cabecalhosPedido(pedido,cab,aut,sizeof aut,chave,sizeof chave)) return 0;
  static const char *meses[]={"Janeiro","Fevereiro","Março","Abril","Maio","Junho","Julho","Agosto","Setembro","Outubro","Novembro","Dezembro"};
  // THE MONTH GOES THROUGH THE TABLE HERE, in the composition: "Setembro 2026" is an assembled string,
  // and text.c's translation matches the whole string: it would never find a key for it. The photo 06-profile.png showed "Setembro 2026" in the middle of an English screen.
  snprintf(d->periodo,sizeof d->periodo,"%s %d",i18n(meses[tmv.tm_mon]),tmv.tm_year+1900);
  struct tm primeiro=tmv;
  primeiro.tm_mday=1;primeiro.tm_hour=primeiro.tm_min=primeiro.tm_sec=0;primeiro.tm_isdst=-1;
  time_t limite=mktime(&primeiro);struct tm utc;
  gmtime_r(&limite,&utc);
  strftime(inicio,sizeof inicio,"%Y-%m-%dT%H%%3A%M%%3A%SZ",&utc);
  // Profile and avatar. The avatar may be WebP on the new Trakt; the renderer only asks for it
  // if the firmware accepts it, and the screen stays complete without it.
  corpo=provedorBaixar("https://api.trakt.tv/users/settings?extended=full",15,cab);
  if(corpo){ const char *u=strstr(corpo,"\"user\""); const char *fu=u?js_fim(strchr(u,'{')):NULL;
    if(u&&fu){js_texto(u,fu,"name",d->nome,sizeof d->nome);js_texto(u,fu,"username",d->usuario,sizeof d->usuario);
      js_texto(u,fu,"full",d->avatar,sizeof d->avatar);} free(corpo); }
  snprintf(url,sizeof url,
    "https://api.trakt.tv/users/me/history?start_at=%s&extended=full&page=1&limit=100",inicio);
  corpo=provedorBaixar(url,25,cab);
  if (!corpo || !strchr(corpo, '[')) { free(corpo); return 0; }
  ranking = calloc(100, sizeof *ranking);
  if (!ranking) { free(corpo); return 0; }
  d->parcial = 1;
  snprintf(d->aviso, sizeof d->aviso,
           "Recorte das 100 reproducoes mais recentes do mes. Duracoes informadas pelo Trakt.");
  { const char *p=strchr(corpo,'['); p=p?p+1:NULL;
    while(p&&*p){
      const char *f,*bm,*bs,*be,*obj,*fo; char watched[32]="",imdb[24]="",titulo[128]="";
      int runtime=0,t=0,e=0,hi=-1;
      while(*p&&(unsigned char)*p<=' ')p++; if(*p!='{')break; f=js_fim(p);
      js_texto(p,f,"watched_at",watched,sizeof watched);
      bm=strstr(p,"\"movie\""); bs=strstr(p,"\"show\""); be=strstr(p,"\"episode\"");
      obj=(bs&&bs<f)?bs:((bm&&bm<f)?bm:NULL); if(!obj){p=js_prox(f);continue;}
      fo=js_fim(strchr(obj,'{')); js_texto(obj,fo,"title",titulo,sizeof titulo); js_texto(obj,fo,"imdb",imdb,sizeof imdb);
      runtime=(int)js_num(obj,fo,"runtime",0); perfilGenerosJson(d,obj,fo);
      if(be&&be<f){const char *fe=js_fim(strchr(be,'{'));t=(int)js_num(be,fe,"season",0);e=(int)js_num(be,fe,"number",0);
        {int re=(int)js_num(be,fe,"runtime",0);if(re>0)runtime=re;} d->episodios++;}
      else d->filmes++;
      d->plays++; if (runtime > 0) d->minutos += runtime;
      { int y,m,day,h,mi,s;
        if(sscanf(watched,"%d-%d-%dT%d:%d:%d",&y,&m,&day,&h,&mi,&s)==6){
          struct tm wt={0},local;wt.tm_year=y-1900;wt.tm_mon=m-1;wt.tm_mday=day;
          wt.tm_hour=h;wt.tm_min=mi;wt.tm_sec=s;time_t stamp=timegm(&wt);
          localtime_r(&stamp,&local);
          if(local.tm_year==tmv.tm_year&&local.tm_mon==tmv.tm_mon&&local.tm_mday>=1&&local.tm_mday<=31)
            d->atividade[local.tm_mday-1]++;
        }
      }
      for(int i=0;i<nRanking;i++)if(imdb[0]&&!strcmp(ranking[i].id,imdb)){hi=i;break;}
      if(hi<0&&imdb[0]&&nRanking<100){hi=nRanking++;PerfilDestaque *h=&ranking[hi];
        snprintf(h->id,sizeof h->id,"%s",imdb);snprintf(h->titulo,sizeof h->titulo,"%s",titulo);
        if(t>=0&&e>0)snprintf(h->detalhe,sizeof h->detalhe,i18n("T%dE%d"),t,e);else snprintf(h->detalhe,sizeof h->detalhe,"Filme");
        if(imdb[0]){snprintf(h->poster,sizeof h->poster,"https://images.metahub.space/poster/medium/%s/img",imdb);
          snprintf(h->backdrop,sizeof h->backdrop,"https://images.metahub.space/background/medium/%s/img",imdb);}}
      if(hi>=0){ranking[hi].plays++;if(runtime>0)ranking[hi].minutos+=runtime;}
      p=js_prox(f);
    }
  }
  free(corpo);
  for(int i=0;i<nRanking;i++)for(int j=i+1;j<nRanking;j++)
    if(ranking[j].plays>ranking[i].plays){PerfilDestaque x=ranking[i];ranking[i]=ranking[j];ranking[j]=x;}
  d->nDestaques=nRanking<PERFIL_MAX_DESTAQUES?nRanking:PERFIL_MAX_DESTAQUES;
  memcpy(d->destaques,ranking,d->nDestaques*sizeof *ranking);
  free(ranking);
  diasNoMes=31; if(tmv.tm_mon==1) diasNoMes=((tmv.tm_year+1900)%4==0)?29:28;
  else if(tmv.tm_mon==3||tmv.tm_mon==5||tmv.tm_mon==8||tmv.tm_mon==10)diasNoMes=30;
  d->nDias=diasNoMes;
  {struct tm primeiro=tmv;primeiro.tm_mday=1;mktime(&primeiro);d->primeiroDiaSemana=primeiro.tm_wday;}
  for(int i=0;i<d->nDias;i++)if(d->atividade[i])d->diasAtivosMes++;
  // A monthly slice does not prove annual activity.
  d->diasAtivosAno=0;
  for(int i=tmv.tm_mday-1;i>=0&&i<d->nDias;i--){if(!d->atividade[i])break;d->streakAtual++;}
  // Sorts highlights and genres by volume so the visual reading is honest.
  for(int i=0;i<d->nDestaques;i++)for(int j=i+1;j<d->nDestaques;j++)if(d->destaques[j].plays>d->destaques[i].plays){PerfilDestaque x=d->destaques[i];d->destaques[i]=d->destaques[j];d->destaques[j]=x;}
  for(int i=0;i<d->nGeneros;i++)for(int j=i+1;j<d->nGeneros;j++)if(d->generos[j].quantidade>d->generos[i].quantidade){PerfilGenero x=d->generos[i];d->generos[i]=d->generos[j];d->generos[j]=x;}
  printf("[trakt] perfil: %d plays, %d min, %d destaques\n",d->plays,d->minutos,d->nDestaques);fflush(stdout);
  return historicoPedidoAtual(pedido);
}

// Watchlist pages follow response metadata, with empty/repeated-page fallback
// when headers are unavailable. Collection remains a single request per type.
#define TRAKT_LISTA_PAGINA 500
#define TRAKT_LISTA_PAGINAS_MAX 64

// `*pv`/`cap` fixed (cresce=0) or growing by realloc (cresce=1). `max` is the ceiling
// of items; `pag` receives how many pages were read and `total` how many
// items the account had up to where it was read (includes those past the ceiling).
static int listaNucleo(const char *qual, CatItem **pv, int *cap, int cresce,
                       int max, int *pag, int *total) {
  const char *cab[4];
  char aut[200], chave[140], url[200], *corpo, *anterior;
  const char *p;
  int n = 0, passo, paginas = 0, visto = 0;
  int paginavel = !strcmp(qual, "watchlist");
  HistoricoPedido pedido = historicoPedido();
  if (!cabecalhosPedido(pedido, cab, aut, sizeof aut, chave, sizeof chave)) return 0;

  // Movies and series come from separate endpoints; mixing the two lists in
  // the same row is what the owner sees as "Minha Lista".
  for (passo = 0; passo < 2; passo++) {
    const char *tipo = passo ? "shows" : "movies";
    int pagina = 1;
    anterior = NULL;
    for (;;) {
      int lidos = 0, proxima = -1;
      if (paginavel)
        // added/desc: the most recently added title comes first (#610).
        snprintf(url, sizeof url, "https://api.trakt.tv/sync/%s/%s/added/desc?page=%d&limit=%d",
                 qual, tipo, pagina, TRAKT_LISTA_PAGINA);
      else
        snprintf(url, sizeof url, "https://api.trakt.tv/sync/%s/%s", qual, tipo);
      if (!historicoPedidoAtual(pedido)) break;
      corpo = provedorGet(url, 25, cab, NULL, &proxima, pagina);
      if (!corpo) { free(anterior); return -1; }
      if (anterior && !strcmp(anterior, corpo)) { free(corpo); break; }
      paginas++;
      p = strchr(corpo, '[');
      p = p ? p + 1 : NULL;
      while (p && *p) {
        const char *f;
        const char *bloco;
        char imdb[24] = "", titulo[160] = "";
        while (*p && (unsigned char)*p <= ' ') p++;
        if (*p != '{') break;
        f = js_fim(p);
        lidos++;   // Pagination counts server entries, including titles without IMDb.
        bloco = strstr(p, passo ? "\"show\"" : "\"movie\"");
        if (bloco && bloco < f) {
          const char *fb = js_fim(strchr(bloco, '{'));
          js_texto(bloco, fb, "title", titulo, sizeof titulo);
          js_texto(bloco, fb, "imdb", imdb, sizeof imdb);
        }
        if (imdb[0]) {
          visto++;
          if (n < max) {
            CatItem *d;
            if (cresce && n >= *cap) {
              int nc = *cap ? *cap * 2 : 256;
              CatItem *m;
              if (nc > max) nc = max;
              m = realloc(*pv, sizeof(CatItem) * (size_t)nc);
              if (!m) { max = n; p = js_prox(f); continue; }
              *pv = m; *cap = nc;
            }
            d = &(*pv)[n];
            memset(d, 0, sizeof *d);
            snprintf(d->titulo, sizeof d->titulo, "%s", titulo);
            snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
            snprintf(d->tipo, sizeof d->tipo, "%s", passo ? "series" : "movie");
            if (paginavel) { d->naLista = 1; d->listaFontes = 1u << AJ_SALVOS_TRAKT; }
            else           d->naColecao = 1;
            // Artwork WITHOUT querying: metahub is deterministic by IMDb (see
            // artemetahub.h). One query per item limited the list to ten.
            arte_metahub_preencher(d);
            snprintf(d->genero, sizeof d->genero, "%s",
                     i18n(passo ? "Programa de TV" : "Filme"));
            n++;
          }
        }
        p = js_prox(f);
      }
      free(anterior); anterior = corpo;
      if (!paginavel || !lidos || !proxima || pagina >= TRAKT_LISTA_PAGINAS_MAX) break;
      if (n >= max) break;   // platform ceiling: does not ask for the rest
      pagina = proxima > pagina ? proxima : pagina + 1;
    }
    free(anterior);
  }
  if (pag) *pag = paginas;
  if (total) *total = visto;
  return historicoPedidoAtual(pedido) ? n : 0;
}

static void listaLog(const char *qual, int n, int total, int paginas, int max) {
  printf("[trakt] %s: %d de %d (paginas %d)\n", qual, n, total, paginas);
  if (total > n)
    printf("[trakt] %s: teto %d da plataforma; %d ficaram de fora\n", qual, max,
           total - n);
  fflush(stdout);
}

int trakt_lista(const char *qual, CatItem *saida, int max) {
  int pag = 0, total = 0, n, cap = max;
  CatItem *v = saida;
  if (max <= 0) return 0;
  n = listaNucleo(qual, &v, &cap, 0, max, &pag, &total);
  listaLog(qual, n, total, pag, max);
  return n < 0 ? 0 : n;
}

int trakt_lista_cresc(const char *qual, CatItem **saida, int max) {
  int pag = 0, total = 0, n, cap = 0;
  CatItem *v = NULL;
  *saida = NULL;
  if (max <= 0) return 0;
  n = listaNucleo(qual, &v, &cap, 1, max, &pag, &total);
  listaLog(qual, n, total, pag, max);
  *saida = v;
  return n;
}

// --- gravar progresso -------------------------------------------------------

// SCROBBLE (#179). A single worker is ONE PENDING slot: the last request
// wins, so pressing pause repeatedly does not stack calls (Trakt limits the
// rate). The decision of which call to send lives in traktscrobble.c.
static pthread_mutex_t travaScr = PTHREAD_MUTEX_INITIALIZER;
static ScrobbleEstado scrEstado;
// The target arrives frozen from the player. The worker does not go back to query the
// entry: that could resolve start/pause/stop in different snapshots. Without a TVDB proven by the final list, it keeps the numeric pair chosen; isolated TMDB
// or Trakt ids stay on the numeric fallback instead of a late proof.
typedef struct ScrPendente {
  int acao; TraktScrobbleAlvo alvo; double pct; HistoricoPedido pedido; struct ScrPendente *proximo;
} ScrPendente;
static ScrPendente *scrPrimeiro, *scrUltimo;
static int scrFioVivo;

static void enviarScrobble(int acao, const TraktScrobbleAlvo *alvo, double pct, HistoricoPedido pedido) {
  const char *cab[4];
  char aut[200], chave[140], corpo[400], url[64], *r;
  int status = 0;
  if (!cabecalhosCongelados(pedido, cab, aut, sizeof aut, chave, sizeof chave)) return;
  scrobble_corpo_alvo(corpo, sizeof corpo, alvo, pct);
  snprintf(url, sizeof url, "https://api.trakt.tv/scrobble/%s", scrobble_nome(acao));
  r = rede_postar_st(url, 20, cab, corpo, &status);
#ifdef NV_NUVIOFY
  // Casa (2026-12-13): the final stop is what marks the episode as watched. One lost
  // request lost the mark for good, so it gets two more tries (a repeat answers 409).
  for (int volta = 0; acao == SCR_STOP && volta < 2 && (status <= 0 || status == 429 || status >= 500); volta++) {
    SDL_Delay(status >= 502 && status <= 504 ? 5000 : 1500);
    if (!cabecalhosCongelados(pedido, cab, aut, sizeof aut, chave, sizeof chave)) break;
    free(r);
    status = 0;
    r = rede_postar_st(url, 20, cab, corpo, &status);
  }
#endif
  // The log NEVER carries the token. rede_postar returned a non-null body also on 401/422, and the old log said "ok" for that: the error stayed invisible.
  if (status >= 200 && status < 300)
    printf("[trakt] %s %s %.1f%% -> ok (%d)\n", scrobble_nome(acao), alvo->id, pct, status);
  else if (status == 409)
    printf("[trakt] %s %s %.1f%% -> 409 ja registrado, ignorado\n", scrobble_nome(acao), alvo->id, pct);
  else
    printf("[trakt] %s %s %.1f%% -> FALHOU http=%d%s%.80s\n", scrobble_nome(acao), alvo->id, pct,
           status, r && *r ? " corpo=" : "", r ? r : "");
  fflush(stdout);
  free(r);
}

static void *fioScrobble(void *u) {
  (void)u;
  for (;;) {
    int acao; TraktScrobbleAlvo alvo; double pct; HistoricoPedido pedido;
    pthread_mutex_lock(&travaScr);
    if (!scrPrimeiro) { scrFioVivo = 0; pthread_mutex_unlock(&travaScr); return NULL; }
    ScrPendente *pendente = scrPrimeiro;
    scrPrimeiro = pendente->proximo; if (!scrPrimeiro) scrUltimo = NULL;
    acao = pendente->acao; pct = pendente->pct; pedido = pendente->pedido;
    alvo = pendente->alvo;
    memset(pendente, 0, sizeof *pendente); free(pendente);
    pthread_mutex_unlock(&travaScr);
    enviarScrobble(acao, &alvo, pct, pedido);
  }
}

// Refusal. On EXIT the session has ended even without a call: with the start still "standing" the next opening of the same title would not send /scrobble/start.
static int recusar(int evento) {
  if (evento == SCR_EV_SAIU) {
    pthread_mutex_lock(&travaScr); scrEstado.ativo = 0; pthread_mutex_unlock(&travaScr);
  }
  return SCR_NADA;
}

// Queues. Returns the action decided (SCR_NADA when there is nothing to send).
int trakt_scrobble_alvo(int evento, const TraktScrobbleAlvo *alvo, double posSeg,
                        double durSeg, double assistidoSeg, int assistiu) {
  int acao;
  double pct;
  pthread_t t;
  (void)assistiu;
  const char *imdb = alvo ? alvo->id : NULL;
  if (!ligado || !imdb || !*imdb || !isfinite(posSeg) || !isfinite(durSeg) ||
      !isfinite(assistidoSeg) || durSeg < 120.0) return recusar(evento);
  // PARITY WITH THE OFFICIAL NUVIOTV: the start requires continuous playback (the player
  // only asks for it after PLR_SCR_TOCOU_S), but the EXIT speaks by position, as
  // flushPlaybackSnapshotForSwitchOrExit does there, including after a seek.
  if (evento != SCR_EV_SAIU && assistidoSeg < 5.0) return recusar(evento);
  if (evento == SCR_EV_SAIU && (posSeg < 1.0 || assistidoSeg < 1.0)) return recusar(evento);
  pct = 100.0 * posSeg / durSeg;
  // The validations above come BEFORE the pending slot: not even a stop without playback
  // gets into the queue.
  HistoricoPedido pedido = historicoPedido();
  if (!pedido.aut[0] || !nv_perfil_sessao_travar(pedido.sessao)) return recusar(evento);
  pthread_mutex_lock(&travaScr);
  acao = scrobble_decidir(&scrEstado, evento, imdb, pct);
  if (acao != SCR_NADA) {
    if (acao == SCR_STOP) {
      printf("[visto] marcado por trakt-scrobble-player pos=%.3f dur=%.3f assistido=%.3fs id=%s\n",
             posSeg, durSeg, assistidoSeg, imdb);
      fflush(stdout);
    }
    // Coalesce only within an opening. B's start must never overwrite A's
    // queued final pause/stop while A's previous request is still in flight.
    ScrPendente *pendente = scrUltimo;
    if (!pendente || pendente->pedido.sessao != pedido.sessao ||
        pendente->pedido.credencial != pedido.credencial ||
        strcmp(pendente->alvo.id, alvo->id) || pendente->alvo.tvdbEp != alvo->tvdbEp) {
      pendente = calloc(1, sizeof *pendente);
      if (pendente) {
        if (scrUltimo) scrUltimo->proximo = pendente; else scrPrimeiro = pendente;
        scrUltimo = pendente;
      }
    }
    if (!pendente) { acao = SCR_NADA; }
    else {
      pendente->acao = acao; pendente->pct = pct; pendente->pedido = pedido;
      pendente->alvo = *alvo;
    }
    if (!scrFioVivo) {
      scrFioVivo = 1;
      if (pthread_create(&t, NULL, fioScrobble, NULL) != 0) scrFioVivo = 0;
      else pthread_detach(t);
    }
  }
  pthread_mutex_unlock(&travaScr);
  nv_perfil_sessao_destravar();
  return acao;
}

int trakt_scrobble(int evento, const char *imdb, double posSeg, double durSeg,
                   double assistidoSeg, int assistiu) {
  TraktScrobbleAlvo alvo = {{0}, 0};
  if (imdb) snprintf(alvo.id, sizeof alvo.id, "%s", imdb);
  return trakt_scrobble_alvo(evento, &alvo, posSeg, durSeg, assistidoSeg, assistiu);
}

// Player exit: stop (>= 90%) or pause, as it always was.
void trakt_marcar(const char *imdb, double posSeg, double durSeg, double assistidoSeg, int assistiu) {
  trakt_scrobble(SCR_EV_SAIU, imdb, posSeg, durSeg, assistidoSeg, assistiu);
}

// --- WATCHLIST: writing and reading ------------------------------------------------
//
// The "+" button on the title screen only touched a local vector (biblioteca.c), so
// the owner's list on the other devices never knew. Now it talks to Trakt,
// which is already the source of truth for the rest of the app.
//
// The STATE matters too: without reading back, the button showed "+" even for a
// title already on the list, and a second tap would add it again.
// ci->naLista is already filled by trakt_lista during discovery; what was missing was
// keeping that field up to date after one of our writes.
typedef struct {
  char id[24], tipo[8]; int adicionar; HistoricoPedido pedido;
} ComandoTracker;
static int fioListaVivo, fioHistVivo;
static uint64_t listaSessao, histSessao;
static void escritasAbrirSessao(void) {
  pthread_mutex_lock(&travaScr);
  memset(&scrEstado, 0, sizeof scrEstado);
  // Keep an already queued final outgoing action with its immutable auth.
  pthread_mutex_unlock(&travaScr);
  escritasEsquecerOperacoes();
}
static void escritasEsquecerOperacoes(void) {
  pthread_mutex_lock(&travaLista); fioListaVivo = 0; pthread_mutex_unlock(&travaLista);
  pthread_mutex_lock(&travaHistorico); fioHistVivo = 0; pthread_mutex_unlock(&travaHistorico);
  estadoEscrever(&listaEstado, TK_OP_NENHUMA);
  estadoEscrever(&historicoEstado, TK_OP_NENHUMA);
}
static void *enviarComando(void *u, int historico) {
  ComandoTracker *a = u;
  const char *cab[4]; char aut[200], chave[140], url[120], corpo[200];
  int status = 0, confirmado = 0; char *resp = NULL;
  if (cabecalhosCongelados(a->pedido, cab, aut, sizeof aut, chave, sizeof chave)) {
    snprintf(corpo, sizeof corpo, "{\"%s\":[{\"ids\":{\"imdb\":\"%s\"}}]}",
             !strcmp(a->tipo, "series") ? "shows" : "movies", a->id);
    snprintf(url, sizeof url, "https://api.trakt.tv/sync/%s%s",
             historico ? "history" : "watchlist", a->adicionar ? "" : "/remove");
    resp = rede_postar_st(url, 20, cab, corpo, &status);
    confirmado = status >= 200 && status < 300;
    if (historico && confirmado)
      confirmado = historicoDefinirPedido(a->id, a->tipo, a->adicionar, a->pedido);
  }
  if (pedidoCredTravar(a->pedido)) {
    pthread_mutex_t *travaOp = historico ? &travaHistorico : &travaLista;
    pthread_mutex_lock(travaOp);
    estadoEscrever(historico ? &historicoEstado : &listaEstado,
                   confirmado ? TK_OP_CONFIRMADA : TK_OP_FALHA);
    if (historico) fioHistVivo = 0; else fioListaVivo = 0;
    pthread_mutex_unlock(travaOp);
    pedidoDestravar();
  }
  printf("[trakt] %s %s %s (%s) -> HTTP %d\n", historico ? "historico" : "watchlist",
         a->adicionar ? "add" : "del", a->id, a->tipo, status);
  fflush(stdout); free(resp); memset(a, 0, sizeof *a); free(a);
  return NULL;
}
static void *enviarLista(void *u) { return enviarComando(u, 0); }
static void *enviarHistorico(void *u) { return enviarComando(u, 1); }
static int iniciarComando(const char *imdb, const char *tipo, int adicionar, int historico) {
  pthread_t fio;
  ComandoTracker *a;
  pthread_mutex_t *travaOp = historico ? &travaHistorico : &travaLista;
  volatile int *estado = historico ? &historicoEstado : &listaEstado;
  if (!imdb || imdb[0] != 't') { estadoEscrever(estado, TK_OP_FALHA); return 0; }
  a = calloc(1, sizeof *a); if (!a) return 0;
  a->pedido = historicoPedido();
  if (!a->pedido.aut[0] || !pedidoTravar(a->pedido)) { free(a); return 0; }
  pthread_mutex_lock(travaOp);
  int *vivo = historico ? &fioHistVivo : &fioListaVivo;
  uint64_t *sessao = historico ? &histSessao : &listaSessao;
  if (*vivo && *sessao == a->pedido.sessao) {
    pthread_mutex_unlock(travaOp); pedidoDestravar(); free(a); return 0;
  }
  size_t k = strcspn(imdb, ":"); if (k >= sizeof a->id) k = sizeof a->id - 1;
  memcpy(a->id, imdb, k); a->id[k] = 0;
  snprintf(a->tipo, sizeof a->tipo, "%s", tipo_item(tipo, imdb)); a->adicionar = adicionar;
  *vivo = 1; *sessao = a->pedido.sessao; estadoEscrever(estado, TK_OP_PENDENTE);
  int ok = pthread_create(&fio, NULL, historico ? enviarHistorico : enviarLista, a) == 0;
  if (ok) pthread_detach(fio);
  else { *vivo = 0; estadoEscrever(estado, TK_OP_FALHA); free(a); }
  pthread_mutex_unlock(travaOp); pedidoDestravar();
  return ok;
}
int trakt_assistido_tipo(const char *imdb, const char *tipo, int marcar) {
  return iniciarComando(imdb, tipo, marcar, 1);
}
int trakt_watchlist_tipo(const char *imdb, const char *tipo, int adicionar) {
  return iniciarComando(imdb, tipo, adicionar, 0);
}

void trakt_assistido(const char *imdb, int marcar) {
  (void)trakt_assistido_tipo(imdb, cat_tipo_por_imdb(imdb), marcar);
}

void trakt_watchlist(const char *imdb, int adicionar) {
  (void)trakt_watchlist_tipo(imdb, cat_tipo_por_imdb(imdb), adicionar);
}

// --- RATING (/sync/ratings) ------------------------------------------------------
//
// THE CREDITS REACTION (reacao.c) becomes a rating on Trakt when it is on:
// the owner's decision. One request per response, on its own highlighted thread; the target travels in an allocated block, so two consecutive responses do not fight over a global
// buffer (the reaction is rare: at most one per title).
typedef struct { char id[40]; char tipo[8]; int nota; HistoricoPedido pedido; } AlvoNota;

int trakt_nota_corpo(char *dst, size_t tam, const char *imdb, const char *tipo, int nota) {
  char id[24], extra; int t, e, n;
  if (!dst || !tam || !imdb || strncmp(imdb, "tt", 2) || nota < 0 || nota > 10) return 0;
  size_t k = strcspn(imdb, ":");
  if (k < 3 || k >= sizeof id) return 0;
  for (size_t i = 2; i < k; i++) if (imdb[i] < '0' || imdb[i] > '9') return 0;
  memcpy(id, imdb, k); id[k] = 0;
  if (imdb[k]) {
    if (sscanf(imdb + k, ":%d:%d%c", &t, &e, &extra) != 2 || t < 0 || e < 1) return 0;
    n = snprintf(dst, tam, "{\"shows\":[{\"ids\":{\"imdb\":\"%s\"},\"seasons\":[{\"number\":%d,\"episodes\":[{\"number\":%d,\"rating\":%d}]}]}]}", id, t, e, nota);
  } else n = snprintf(dst, tam, "{\"%s\":[{\"rating\":%d,\"ids\":{\"imdb\":\"%s\"}}]}",
                       tipo && !strcmp(tipo, "series") ? "shows" : "movies", nota, id);
  return n > 0 && (size_t)n < tam;
}

static void *enviarNota(void *u) {
  AlvoNota *a = (AlvoNota *)u;
  const char *cab[4];
  char aut[200], chave[140], corpo[300];
  char *resp;
  int status = 0;
  if (!cabecalhosCongelados(a->pedido, cab, aut, sizeof aut, chave, sizeof chave)) { free(a); return NULL; }
  if (!trakt_nota_corpo(corpo, sizeof corpo, a->id, a->tipo, a->nota)) { free(a); return NULL; }
  resp = rede_postar_st(a->nota ? "https://api.trakt.tv/sync/ratings" : "https://api.trakt.tv/sync/ratings/remove", 20, cab, corpo, &status);
  printf("[trakt] nota %d %s (%s) -> HTTP %d\n", a->nota, a->id, a->tipo, status);
  fflush(stdout);
  free(resp);
  free(a);
  return NULL;
}

int trakt_avaliar(const char *imdb, const char *tipo, int nota) {
  AlvoNota *a;
  pthread_t f;
  char corpo[300];
  if (!ligado || !trakt_nota_corpo(corpo, sizeof corpo, imdb, tipo, nota)) return 0;
  a = (AlvoNota *)calloc(1, sizeof *a);
  if (!a) return 0;
  snprintf(a->id, sizeof a->id, "%s", imdb);
  snprintf(a->tipo, sizeof a->tipo, "%s", tipo_item(tipo, imdb));
  a->nota = nota; a->pedido = historicoPedido();
  if (!a->pedido.aut[0]) { free(a); return 0; }
  if (pthread_create(&f, NULL, enviarNota, a) != 0) { free(a); return 0; }
  pthread_detach(f);
  return 1;
}
