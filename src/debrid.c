#include "debrid.h"
#include "rede.h"
#include "js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <stdatomic.h>
#include <time.h>
#include <pthread.h>

// The three bases. The version is EMBEDDED in the path on purpose: TorBox asks for
// /v1/ before /api/ (api.torbox.app/v1/api/...), and leaving that implicit in the
// assembly of each route is the kind of detail you get wrong once and pay for with
// a silent 404.
#define RD "https://api.real-debrid.com/rest/1.0"
#define TB "https://api.torbox.app/v1/api"
#define PM "https://www.premiumize.me/api"
// AllDebrid API v4 (docs.alldebrid.com). Base WITHOUT a version: the status routes
// are v4.1 and the rest are v4, so the version goes in each route, for the same
// reason as TorBox above. `agent` stays in the query even though the documentation
// says it stopped being required on 15/01/2025 ("Removed agent and version
// requirements"): it is an identifier with no secret, and a server that ignores an
// extra parameter does not complain.
#define AD "https://api.alldebrid.com"
#define AD_AGENTE "agent=nuvio"

enum { SRD = DEBRID_RD, STB = DEBRID_TB, SPM = DEBRID_PM, SAD = DEBRID_AD, SN = DEBRID_N };
static const char *nomeServ[SN] = { "Real-Debrid", "TorBox", "Premiumize", "AllDebrid" };
static const char *idServ[SN] = { "realdebrid", "torbox", "premiumize", "alldebrid" };

// ONE KEY PER SERVICE, not a single one. The account can bring more than one
// "debrid:*" credential (sync.c calls this function once per provider), and keeping
// only the last one would make the result depend on the ORDER in which the server
// returns the lines: the worst kind of defect, because it changes on its own.
//
// THREE ORIGINS, and `chave` is the EFFECTIVE one: the one that applies to the resolver.
//   chaveConta: comes from the sync ("debrid:<servico>"), disappears on logout;
//   chaveLocal: typed on this TV (Ajustes > Integracoes > Debrid), stays on the
//               device and SURVIVES logout: it belongs to nobody's account.
// The local one wins when it exists: it is the person saying "use this one". Without
// it, the account's applies. AllDebrid only comes in through here: the official web
// app (0.3.38) does not have the service (grep in debridProviders.js: only torbox,
// premiumize and realdebrid), so no account brings it today.
static char chave[SN][200];
static char chaveConta[SN][200];
static char chaveLocal[SN][200];
static int  alvoT, alvoE;
static pthread_mutex_t chaveTrava = PTHREAD_MUTEX_INITIALIZER;
static uint64_t sessaoAtual;
static atomic_uint tbGeracao;
unsigned debrid_tb_geracao(void) { return atomic_load(&tbGeracao); }

// ACCOUNT REFUSAL PER SEARCH. recusado[q] keeps the HTTP status of the refusal (0 =
// none); `geracao` goes up on every debrid_nova_busca. Atomic because debrid_resolver
// used to run in up to 4 threads of the verification at the same time; since #130 the
// verification is serial, but its thread is still a different one from the drawing
// thread, and the lock costs nothing.
//
// The GENERATION is what stops a thread from the PREVIOUS search (a streams.c
// verification that is still within its deadline) from marking a refusal on the new
// search: it saved the generation when it entered and only writes if it did not change.
//
// THE LIMIT THAT WAS ACCEPTED HERE FELL WITH #130: with 4 threads, up to 4
// createtorrent calls went out before the first 403 came back. With the serial
// verification, the first 403 marks the refusal before the next candidate.
static _Atomic unsigned geracao;
static _Atomic int recusado[SN];

// ACCOUNT WITHOUT A PLAN, and this is not "refusal of this search": it applies to the
// whole SESSION. Records 1731-1774 (webOS 1.4.1): TorBox answered 403
// PLAN_RESTRICTED_FEATURE ("API feature not available on your plan") and Premiumize
// 200 with "Account not premium.": a free account in both cases. A plan does not change
// between one search and the next, and refusing per search made the same person pay
// 4 createtorrent calls for every title opened; Premiumize, which was not even
// recognized as an account error, was asked torrent by torrent (197 lines). Only a new
// key (debrid_definir_chave) or logout clears it.
// `avisado` is the "I already showed the warning" of each service, for the same period.
static _Atomic int semPlano[SN];
static _Atomic int avisado[SN];
// One query per key every five minutes, shared by Ajustes and play.
static pthread_mutex_t contaMutex = PTHREAD_MUTEX_INITIALIZER;
// ponytail: consultas serializadas; separar por provedor se houver contencao.
static pthread_mutex_t consultaMutex = PTHREAD_MUTEX_INITIALIZER;
static time_t contaConsultada[SN], contaAte[SN];
static int contaEstado[SN]; // 0 desconhecida, 1 premium, 2 sem plano, 3 chave recusada

const char *debrid_servico_nome(int q) { return q >= 0 && q < SN ? nomeServ[q] : ""; }
const char *debrid_servico_id(int q) { return q >= 0 && q < SN ? idServ[q] : ""; }
// An expired negative result has to reach the resolver to be queried again.
// No network here: these readers also run on the interface thread.
static int contaBloqueada(int q) {
  int bloqueada;
  pthread_mutex_lock(&contaMutex);
  bloqueada = atomic_load(&semPlano[q]) &&
      (!contaConsultada[q] || time(NULL) - contaConsultada[q] < 300);
  pthread_mutex_unlock(&contaMutex);
  return bloqueada;
}

// Torrents que a busca atual achou fora de cache (debrid_fora_de_cache).
static _Atomic int foraCache;

// INTERNAL code of the resolvers: "fora de cache" (out of cache), which for the caller
// is 0 (nothing was touched), but which the manual choice has to tell apart from
// "falhou" (failed) to know whether it is worth asking the service to download it.
// It never leaves this file.
#define FORA 3

// pthread_key, not the compiler's TLS: the Samsung Tizen 4/5 loader does not accept
// _Thread_local (the same restriction documented in rede.c).
static pthread_key_t contextoChave;
static pthread_once_t contextoUmaVez = PTHREAD_ONCE_INIT;
static int contextoCriado;
static void contextoIniciar(void) { contextoCriado = pthread_key_create(&contextoChave, NULL) == 0; }
static const DebridContexto *contextoDoFio(void) {
  pthread_once(&contextoUmaVez, contextoIniciar);
  return contextoCriado ? pthread_getspecific(contextoChave) : NULL;
}
void debrid_contexto_capturar(DebridContexto *c) {
  if (!c) return;
  pthread_mutex_lock(&chaveTrava);
  memcpy(c->chave, chave, sizeof c->chave);
  c->temporada = alvoT; c->episodio = alvoE;
  c->sessao = sessaoAtual; c->busca = atomic_load(&geracao);
  pthread_mutex_unlock(&chaveTrava);
}
void debrid_contexto_entrar(const DebridContexto *c) {
  pthread_once(&contextoUmaVez, contextoIniciar);
  if (contextoCriado) pthread_setspecific(contextoChave, c);
}
void debrid_contexto_sair(void) {
  pthread_once(&contextoUmaVez, contextoIniciar);
  if (contextoCriado) pthread_setspecific(contextoChave, NULL);
}
static int contextoAbrir(DebridContexto *c) {
  if (contextoDoFio()) return 0;
  debrid_contexto_capturar(c);
  debrid_contexto_entrar(c);
  return 1;
}
static int contextoValeSemTrava(const DebridContexto *c) {
  return c && c->sessao == sessaoAtual && c->busca == atomic_load(&geracao);
}
static int contextoVale(void) {
  int vale;
  pthread_mutex_lock(&chaveTrava);
  vale = contextoValeSemTrava(contextoDoFio());
  pthread_mutex_unlock(&chaveTrava);
  return vale;
}
static int semPlanoMarcar(int q, int status) {
  int zero = 0, mudou;
  pthread_mutex_lock(&chaveTrava);
  mudou = contextoValeSemTrava(contextoDoFio()) &&
          atomic_compare_exchange_strong(&semPlano[q], &zero, status);
  pthread_mutex_unlock(&chaveTrava);
  return mudou;
}
static const char *chaveDoFio(int q) {
  const DebridContexto *c = contextoDoFio();
  return c && q >= 0 && q < SN ? c->chave[q] : "";
}

static int idServico(const char *s) {
  if (!strcasecmp(s, "realdebrid") || !strcasecmp(s, "real-debrid")) return SRD;
  if (!strcasecmp(s, "torbox")     || !strcasecmp(s, "tor-box"))     return STB;
  if (!strcasecmp(s, "premiumize") || !strcasecmp(s, "premiumize-me")
      || !strcasecmp(s, "premiumizeme")) return SPM;
  if (!strcasecmp(s, "alldebrid")  || !strcasecmp(s, "all-debrid")
      || !strcasecmp(s, "all_debrid") || !strcasecmp(s, "ad")) return SAD;
  return -1;
}
int debrid_servico_por_nome(const char *nome) { return nome && *nome ? idServico(nome) : -1; }

int debrid_servico_disponivel(int q) {
  const DebridContexto *c = contextoDoFio();
  int vale = 0;
  if (q < 0 || q >= SN) return 0;
  pthread_mutex_lock(&chaveTrava);
  if (!c || contextoValeSemTrava(c))
    vale = (c ? c->chave[q][0] : chave[q][0]) &&
           !atomic_load(&recusado[q]) && !contaBloqueada(q);
  pthread_mutex_unlock(&chaveTrava);
  return vale;
}

// Recalculates the effective key of a service. A new key clears "sem plano" (no plan)
// and the warning: the person changed the key precisely to leave that state.
static void efetiva(int q) {
  const char *k = chaveLocal[q][0] ? chaveLocal[q] : chaveConta[q];
  pthread_mutex_lock(&contaMutex);
  if (strcmp(chave[q], k)) {
    if (q == STB) atomic_fetch_add(&tbGeracao, 1u);
    atomic_fetch_add(&geracao, 1u);
    atomic_store(&recusado[q], 0);
    atomic_store(&semPlano[q], 0); atomic_store(&avisado[q], 0);
    contaConsultada[q] = contaAte[q] = 0; contaEstado[q] = 0;
  }
  snprintf(chave[q], sizeof chave[q], "%s", k);
  pthread_mutex_unlock(&contaMutex);
}

void debrid_conta_iniciar(DebridConta *c) { if (c) memset(c, 0, sizeof *c); }
void debrid_conta_definir(DebridConta *c, const char *servico, const char *k) {
  int q = servico ? idServico(servico) : -1;
  if (c && q >= 0) snprintf(c->chave[q], sizeof c->chave[q], "%s", k ? k : "");
}
int debrid_aplicar_chaves_conta(const DebridConta *c, uint64_t sessao) {
  int q;
  if (!c) return 0;
  pthread_mutex_lock(&chaveTrava);
  if (sessao != sessaoAtual) { pthread_mutex_unlock(&chaveTrava); return 0; }
  for (q = 0; q < SN; q++) {
    snprintf(chaveConta[q], sizeof chaveConta[q], "%.*s", (int)sizeof c->chave[q] - 1, c->chave[q]);
    efetiva(q);
  }
  pthread_mutex_unlock(&chaveTrava);
  return 1;
}
void debrid_aplicar_chaves_locais(const DebridConta *c) {
  int q;
  pthread_mutex_lock(&chaveTrava);
  for (q = 0; q < SN; q++) {
    if (c) snprintf(chaveLocal[q], sizeof chaveLocal[q], "%.*s", (int)sizeof c->chave[q] - 1, c->chave[q]);
    else chaveLocal[q][0] = 0;
    efetiva(q);
  }
  pthread_mutex_unlock(&chaveTrava);
}
void debrid_abrir_sessao(uint64_t sessao) {
  int q;
  pthread_mutex_lock(&chaveTrava);
  sessaoAtual = sessao;
  atomic_fetch_add(&tbGeracao, 1u);
  atomic_fetch_add(&geracao, 1u);
  memset(chaveConta, 0, sizeof chaveConta); alvoT = alvoE = 0;
  atomic_store(&foraCache, 0);
  for (q = 0; q < SN; q++) {
    atomic_store(&recusado[q], 0); atomic_store(&semPlano[q], 0); atomic_store(&avisado[q], 0);
    efetiva(q);
  }
  pthread_mutex_unlock(&chaveTrava);
}

void debrid_definir_chave(const char *servico, const char *k) {
  int q;
  if (!servico || !k || !*k) return;
  q = idServico(servico);
  if (q < 0) {
    printf("[debrid] %s: servico sem resolvedor aqui, ignorado\n", servico);
    return;
  }
  pthread_mutex_lock(&chaveTrava);
  snprintf(chaveConta[q], sizeof chaveConta[q], "%s", k);
  efetiva(q);
  pthread_mutex_unlock(&chaveTrava);
  printf("[debrid] chave do %s vinda da conta\n", nomeServ[q]);
}

// Key typed on this TV. Empty erases it (the account's one applies again, if there is one).
// The log says only the service: the key never goes to it.
void debrid_definir_chave_local(const char *servico, const char *k) {
  int q = servico ? idServico(servico) : -1;
  if (q < 0) return;
  pthread_mutex_lock(&chaveTrava);
  snprintf(chaveLocal[q], sizeof chaveLocal[q], "%s", k ? k : "");
  efetiva(q);
  pthread_mutex_unlock(&chaveTrava);
  printf("[debrid] chave local do %s %s\n", nomeServ[q], k && *k ? "definida" : "apagada");
}
int debrid_origem(const char *servico) {
  int r, q = servico ? idServico(servico) : -1;
  if (q < 0) return 0;
  pthread_mutex_lock(&chaveTrava);
  r = chaveLocal[q][0] ? 2 : chaveConta[q][0] ? 1 : 0;
  pthread_mutex_unlock(&chaveTrava);
  return r;
}
// "····abcd": only the last 4, enough to recognize WHICH key it is.
const char *debrid_chave_mascarada(const char *servico, char *dst, unsigned n) {
  int q = servico ? idServico(servico) : -1;
  size_t L;
  if (dst && n) dst[0] = 0;
  if (q < 0 || !dst || !n) return dst;
  pthread_mutex_lock(&chaveTrava);
  if (chave[q][0]) {
    L = strlen(chave[q]);
    snprintf(dst, n, "····%s", L > 8 ? chave[q] + L - 4 : "");
  }
  pthread_mutex_unlock(&chaveTrava);
  return dst;
}
// Only lists services that CAN resolve: with all the keys in the account on a plan-less
// account, streams.c discards the torrents without url right away in the list (as with no
// debrid) and the verification goes straight to the direct sources, instead of spending the
// batch on them. The origins of the APIs of the keyed services that CAN resolve, to warm up
// (aquecer.c). No path, no key: just "https://host".
int debrid_origens(const char **o, int max) {
  static const char *const API[SN] = { "https://api.real-debrid.com", "https://api.torbox.app",
                                       "https://www.premiumize.me", "https://api.alldebrid.com" };
  const DebridContexto *c = contextoDoFio();
  int q, k = 0;
  pthread_mutex_lock(&chaveTrava);
  if (!c || contextoValeSemTrava(c))
    for (q = 0; q < SN && k < max; q++)
      if ((c ? c->chave[q][0] : chave[q][0]) && !contaBloqueada(q)) o[k++] = API[q];
  pthread_mutex_unlock(&chaveTrava);
  return k;
}
int debrid_ativo(void) {
  const DebridContexto *c = contextoDoFio();
  int q, r = 0;
  pthread_mutex_lock(&chaveTrava);
  if (!c || contextoValeSemTrava(c))
    for (q = 0; q < SN; q++)
      if ((c ? c->chave[q][0] : chave[q][0]) && !contaBloqueada(q)) { r = 1; break; }
  pthread_mutex_unlock(&chaveTrava);
  return r;
}
void debrid_esquecer(void) {
  int q;
  pthread_mutex_lock(&chaveTrava);
  atomic_fetch_add(&tbGeracao, 1u);
  atomic_fetch_add(&geracao, 1u);
  // Logout: the ACCOUNT's key goes; the one typed on this TV stays (see chaveLocal).
  memset(chaveConta, 0, sizeof chaveConta); alvoT = alvoE = 0;
  atomic_store(&foraCache, 0);
  for (q = 0; q < SN; q++) {
    atomic_store(&recusado[q], 0);
    atomic_store(&semPlano[q], 0);
    atomic_store(&avisado[q], 0);
    pthread_mutex_lock(&contaMutex);
    contaConsultada[q] = contaAte[q] = 0; contaEstado[q] = 0;
    pthread_mutex_unlock(&contaMutex);
    efetiva(q);
  }
  pthread_mutex_unlock(&chaveTrava);
}
void debrid_nova_busca(void) {
  int q;
  pthread_mutex_lock(&chaveTrava);
  atomic_fetch_add(&geracao, 1u);
  atomic_store(&foraCache, 0);
  for (q = 0; q < SN; q++) atomic_store(&recusado[q], 0);
  pthread_mutex_unlock(&chaveTrava);
}
int debrid_recusa(char *dst, unsigned n) {
  int q;
  for (q = 0; q < SN; q++) {
    int st = atomic_load(&recusado[q]);
    if (!st && atomic_load(&semPlano[q])) {
      if (dst && n) snprintf(dst, n, "%s free-plan", nomeServ[q]);
      return 1;
    }
    if (!st) continue;
    if (dst && n) snprintf(dst, n, "%s %d", nomeServ[q], st);
    return 1;
  }
  return 0;
}

int debrid_fora_de_cache(void) { return atomic_load(&foraCache); }

int debrid_sem_plano(void) {
  const DebridContexto *c = contextoDoFio();
  int q, m = 0;
  pthread_mutex_lock(&chaveTrava);
  if (!c || contextoValeSemTrava(c))
    for (q = 0; q < SN; q++)
      if ((c ? c->chave[q][0] : chave[q][0]) && atomic_load(&semPlano[q])) m |= 1 << q;
  pthread_mutex_unlock(&chaveTrava);
  return m;
}

// FIXED phrases per service, one translation key each (idioma_tab.h): text built with %s
// would never match the table.
const char *debrid_sem_plano_frase(int mascara) {
  int tb = (mascara & (1 << STB)) != 0, pm = (mascara & (1 << SPM)) != 0;
  int rd = (mascara & (1 << SRD)) != 0, ad = (mascara & (1 << SAD)) != 0;
  for (int q = 0; q < SN; q++)
    if (q != SAD && (mascara & (1 << q)) && atomic_load(&semPlano[q]) == 2)
      return "Chave de debrid recusada — confira em Ajustes > Integrações > Debrid";
  pthread_mutex_lock(&contaMutex);
  int vencida = 0;
  for (int q = 0; q < SN; q++)
    if ((mascara & (1 << q)) && contaEstado[q] == 2 && contaAte[q] > 0 && contaAte[q] <= time(NULL)) vencida = 1;
  pthread_mutex_unlock(&contaMutex);
  if (vencida) return "Sua conta de debrid expirou — renove o plano em seu provedor";
  if (tb + pm + rd + ad > 1)
    return "Suas contas de debrid são gratuitas e não permitem uso pela API — as fontes torrent ficam de fora";
  if (tb) return "Sua conta TorBox é gratuita e não permite uso pela API — fontes torrent do TorBox ficam de fora";
  if (pm) return "Sua conta Premiumize é gratuita e não permite uso pela API — fontes torrent do Premiumize ficam de fora";
  if (rd) return "Sua conta Real-Debrid não é premium e não permite uso pela API — fontes torrent do Real-Debrid ficam de fora";
  // semPlano == 2 e a chave RECUSADA (AUTH_BAD_APIKEY), nao o plano: a
  // pessoa age em lugares diferentes (trocar a chave x assinar).
  if (ad) return atomic_load(&semPlano[SAD]) == 2
      ? "Sua chave do AllDebrid foi recusada — confira em Ajustes > Integrações > Debrid"
      : "Sua conta AllDebrid não é premium — as fontes torrent do AllDebrid ficam de fora";
  return NULL;
}

const char *debrid_sem_plano_nome(int mascara) {
  int tb = (mascara & (1 << STB)) != 0, pm = (mascara & (1 << SPM)) != 0;
  int rd = (mascara & (1 << SRD)) != 0, ad = (mascara & (1 << SAD)) != 0;
  if (tb + pm + rd + ad != 1) return NULL;
  for (int q = 0; q < SN; q++)
    if ((mascara & (1 << q)) && atomic_load(&semPlano[q]) == 2) return NULL;
  if (tb) return "TorBox";
  if (pm) return "Premiumize";
  if (rd) return "Real-Debrid";
  return atomic_load(&semPlano[SAD]) == 2 ? NULL : "AllDebrid";
}

int debrid_sem_plano_novo(void) {
  int q, m = 0;
  pthread_mutex_lock(&chaveTrava);
  for (q = 0; q < SN; q++) {
    int zero = 0;
    if (!chave[q][0] || !atomic_load(&semPlano[q])) continue;
    if (atomic_compare_exchange_strong(&avisado[q], &zero, 1)) m |= 1 << q;
  }
  pthread_mutex_unlock(&chaveTrava);
  return m;
}
void debrid_definir_episodio(int t, int e) {
  // The episode of a worker that has already been dispatched is immutable. It may not change
  // the live target after the person has opened another profile/title.
  if (contextoDoFio()) return;
  pthread_mutex_lock(&chaveTrava); alvoT = t; alvoE = e; pthread_mutex_unlock(&chaveTrava);
}
void debrid_episodio(int *t, int *e) {
  const DebridContexto *c = contextoDoFio();
  if (c) { if (t) *t = c->temporada; if (e) *e = c->episodio; return; }
  pthread_mutex_lock(&chaveTrava);
  if (t) *t = alvoT;
  if (e) *e = alvoE;
  pthread_mutex_unlock(&chaveTrava);
}

// ---------------------------------------------------------------- http

static void urlenc(char *dst, unsigned n, const char *s) {
  unsigned k = 0;
  for (; *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') dst[k++] = (char)c;
    else k += (unsigned)snprintf(dst + k, n - k, "%%%02X", c);
  }
  dst[k] = 0;
}

// Casa (17/12/2026): HTTP 429 ("too many requests") IS A PAUSE, NOT A VERDICT. Before this, the
// first 429 of TorBox or Real-Debrid counted as an account refusal (erroDeConta) and the service was
// dropped for the rest of the search, even though the account was fine and one second later the same
// call would have worked. Now every API call of a service goes through a brake shared by the threads:
//   - at least FREIO_GAP_MS between two requests to the same service;
//   - after a 429 it waits the Retry-After of the response (capped at FREIO_MAX_MS) or, without it,
//     0.5 s, 1 s, 2 s, 4 s, then 8 s while the 429s keep coming (the count survives between calls,
//     so a burst of candidates does not hammer a service that is already saying no);
//   - up to FREIO_TENTATIVAS requests per call; only when all of them get 429 does the caller see the
//     429, and then the service sits out THIS search only (recusado[] is cleared by debrid_nova_busca).
// The waits run on the resolver threads (never the drawing thread: see app.c, debrid_resolver_escolhido
// "NUM FIO PROPRIO", and the streams.c verification thread) and are cut in FREIO_FATIA_MS slices that
// check contextoVale, so a new search or a profile change does not wait for an old brake.
// Behaviour learned from Debrid Stream (studied with the author's permission, 17/12/2026), code our own.
// AllDebrid's MAGNET_TOO_MANY_ACTIVE, translated to 429 by adStatusSintetico, is not touched here: it
// arrives as HTTP 200 and is a real limit of active magnets, which waiting a few seconds does not lift.
#define FREIO_GAP_MS 500
#define FREIO_BASE_MS 500
#define FREIO_MAX_MS 8000
#define FREIO_FALHAS_MAX 5
#define FREIO_TENTATIVAS 5
#define FREIO_FATIA_MS 100

typedef struct {
  int falhas;            // consecutive 429s of this service, at most FREIO_FALHAS_MAX
  long long proximaMs;   // first moment (monotonic clock) a new request may leave
} FreioServ;
static FreioServ freio[SN];
static pthread_mutex_t freioTrava = PTHREAD_MUTEX_INITIALIZER;

static long long freioAgoraMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// Waits for this service's turn and books the next one (FREIO_GAP_MS later).
// 0 = the search was abandoned while waiting: the caller gives up without asking.
static int freioEsperarVez(int q) {
  for (;;) {
    long long agora = freioAgoraMs(), falta;
    pthread_mutex_lock(&freioTrava);
    falta = freio[q].proximaMs - agora;
    if (falta <= 0) {
      freio[q].proximaMs = agora + FREIO_GAP_MS;
      pthread_mutex_unlock(&freioTrava);
      return 1;
    }
    pthread_mutex_unlock(&freioTrava);
    // Only a call made for a search gives up: debrid_tb_adicionar and the other calls that do not
    // depend on the search run without a context and simply wait their turn.
    if (contextoDoFio() && !contextoVale()) return 0;
    usleep((useconds_t)((falta < FREIO_FATIA_MS ? falta : FREIO_FATIA_MS) * 1000));
  }
}

// Records the answer: a 429 pushes the next turn back, anything that came back from the service
// (any status but 0, which is "no response") clears the count.
static long long freioResposta(int q, int st, int retryAfterS) {
  long long espera = 0;
  pthread_mutex_lock(&freioTrava);
  if (st == 429) {
    if (freio[q].falhas < FREIO_FALHAS_MAX) freio[q].falhas++;
    espera = retryAfterS > 0 ? (long long)retryAfterS * 1000
                             : (long long)FREIO_BASE_MS << (freio[q].falhas - 1);
    if (espera > FREIO_MAX_MS) espera = FREIO_MAX_MS;
    freio[q].proximaMs = freioAgoraMs() + espera;
  } else if (st > 0) {
    freio[q].falhas = 0;
  }
  pthread_mutex_unlock(&freioTrava);
  return espera;
}

// GET (corpo == NULL) or form POST to a debrid API, with the brake above. Same contract as
// rede_baixar_st / rede_postar_st: NULL only without a response, the body of a 4xx comes back.
static char *pedirComFreio(int q, const char *url, int segundos, const char *const *cab,
                           const char *corpo, int *st) {
  char *r = NULL;
  int tent, s = 0;
  for (tent = 1; tent <= FREIO_TENTATIVAS; tent++) {
    int depois = 0;
    long long espera;
    if (!freioEsperarVez(q)) { s = 0; r = NULL; break; }
    r = corpo ? rede_postar_st_retry(url, segundos, cab, corpo, &s, &depois)
              : rede_baixar_st_retry(url, segundos, cab, &s, &depois);
    espera = freioResposta(q, s, depois);
    if (s != 429) break;
    if (tent == FREIO_TENTATIVAS) {
      printf("[debrid] %s: HTTP 429 em %d tentativas seguidas (muitas requisicoes), fora so desta "
             "busca, volta na proxima\n", nomeServ[q], FREIO_TENTATIVAS);
      break;
    }
    printf("[debrid] %s: HTTP 429, tentativa %d/%d em %lld ms%s\n", nomeServ[q], tent + 1,
           FREIO_TENTATIVAS, espera, depois > 0 ? " (Retry-After)" : "");
    free(r); r = NULL;
  }
  if (st) *st = s;
  return r;
}

// All three services accept the key as "Authorization: Bearer", which is what each one's
// documentation recommends, including Premiumize's, which still accepts ?apikey= for
// compatibility and says in plain text that the header exists precisely so the key does NOT
// end up in server logs or in Referer. The only exception is the TorBox requestdl, further below.
static char *get_auth(const char *base, const char *rota, int qual, int *st) {
  char url[900], auth[260];
  const char *cab[2];
  if (!contextoVale()) { if (st) *st = 0; return NULL; }
  snprintf(url, sizeof url, "%s/%s", base, rota);
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", chaveDoFio(qual));
  cab[0] = auth; cab[1] = NULL;
  return pedirComFreio(qual, url, 15, cab, NULL, st);
}
static char *post_form(const char *base, const char *rota, int qual,
                       const char *corpo, int *st) {
  char url[900], auth[260];
  const char *cab[3];
  if (!contextoVale()) { if (st) *st = 0; return NULL; }
  snprintf(url, sizeof url, "%s/%s", base, rota);
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", chaveDoFio(qual));
  cab[0] = auth; cab[1] = "Content-Type: application/x-www-form-urlencoded"; cab[2] = NULL;
  return pedirComFreio(qual, url, 15, cab, corpo, st);
}
static int ok2xx(const char *r, int st) { return r && st >= 200 && st < 300; }

// ---------------------------------------------------------------- diagnostics
//
// THE BODY OF THE ERROR RESPONSE GOES TO THE LOG. In record 1541 (webOS 1.4.0) TorBox answered
// `createtorrent: HTTP 403` eight times and the log only had the number: TorBox's JSON carries
// `error` (code) and `detail` (sentence), and that is where the difference lay between "chave
// sem plano" (key without a plan), "limite de torrents ativos" (active torrent limit) and
// "add_only_if_cached recusado" (add_only_if_cached refused). Without the body there is no way to choose.
//
// 160 BYTES: it fits the whole {"success":false,"error":"...","detail":"..."} of TorBox and the
// {"error":"...","error_code":N} of Real-Debrid, and a WAF HTML page shows the <title>, which is what identifies it.
//
// THE KEY IS CUT FROM THE TEXT even though it should not be there: it goes in the Authorization
// header (or in the requestdl query), not in the body, but an API that echoes the request in the
// error would put it in the log, and the log leaves the TV. The cut runs on a window of 160 + 200
// bytes (200 = the largest key size) BEFORE truncating, so that a key crossing byte 160 does not
// leave its beginning in the log.
//
// ONLY NON-2xx RESPONSES GO RAW. A 2xx body can carry a direct link (the `links` of RD's torrents/info
// is a credential, see rede_url_publica); from a 2xx that did not serve, only the error fields
// (error/detail/message) go out, passed through the same cut.
#define CORPO_LOG 160

static void corpoSeguro(const char *r, char *dst, unsigned n) {
  char jan[CORPO_LOG + sizeof chave[0] + 1];
  size_t L = strlen(r), i;
  int q;
  if (L > sizeof jan - 1) L = sizeof jan - 1;
  memcpy(jan, r, L); jan[L] = 0;
  // quebra de linha e tab viram espaco: uma linha de log por falha
  for (i = 0; i < L; i++) if ((unsigned char)jan[i] < ' ') jan[i] = ' ';
  for (q = 0; q < SN; q++) {
    const char *k = chaveDoFio(q);
    size_t K = strlen(k);
    char *p;
    if (!K) continue;
    while ((p = strstr(jan, k)) != NULL) {
      memcpy(p, "***", 3);
      memmove(p + 3, p + K, strlen(p + K) + 1);
    }
  }
  if (strlen(jan) > CORPO_LOG) jan[CORPO_LOG] = 0;
  snprintf(dst, n, "%s", jan);
}

// strcasestr is not standard C and the webOS toolset does not declare it without _GNU_SOURCE; there
// are three uses, not worth the define.
static int contem(const char *r, const char *s) {
  size_t L = strlen(s);
  for (; r && *r; r++) if (!strncasecmp(r, s, L)) return 1;
  return 0;
}

// ACCOUNT ERROR OR TORRENT ERROR? The rule:
//   - the body says the item is not in cache -> of the TORRENT: the next torrent of the same
//     search may be, keep trying the service;
//   - 401, 403 or 429 -> of the ACCOUNT: key, plan or limit are the same for every torrent, and
//     repeating only costs up to 15 s per attempt; (Casa, 17/12/2026: a 429 only gets here after
//     pedirComFreio has already waited and retried FREIO_TENTATIVAS times, and recusado[] lasts one search);
//   - the TorBox account error codes in any status (ACTIVE_LIMIT, MONTHLY_LIMIT, COOLDOWN_LIMIT,
//     PLAN_RESTRICTED_FEATURE, BAD_TOKEN, AUTH_ERROR, NO_AUTH: list from the TorBox documentation/SDK,
//     NOT yet checked against a real response: the new log is what will show which of them the 403
//     of record 1541 carries);
//   - the rest (400, 404, 5xx, no response) -> of the torrent.
// This applies to all three services: Real-Debrid's 403 "permission_denied" is also the account's.
// ACCOUNT WITHOUT A PLAN THAT ALLOWS THE API. The texts are the ones the services really sent
// (records 1731-1774): TorBox `"error": "PLAN_RESTRICTED_FEATURE"` with HTTP 403, Premiumize
// `"Account not premium."` with HTTP 200. If Real-Debrid sends a text like that, it comes in by the
// same path, but no record has shown RD like that yet; its 403 is still a refusal per search, as before.
int debrid_eh_sem_plano(int st, const char *r) {
  (void)st;
  if (!r) return 0;
  return strstr(r, "PLAN_RESTRICTED") != NULL || contem(r, "not premium")
      || contem(r, "not_premium") || contem(r, "premium account required")
      || strstr(r, "MAGNET_MUST_BE_PREMIUM") != NULL;
}

static int erroDeConta(int st, const char *r) {
  if (r && (contem(r, "not cached") || contem(r, "not_cached")
            || contem(r, "uncached")))
    return 0;
  if (st == 401 || st == 403 || st == 429) return 1;
  if (debrid_eh_sem_plano(st, r)) return 1;
  if (r && (strstr(r, "ACTIVE_LIMIT") || strstr(r, "MONTHLY_LIMIT")
            || strstr(r, "COOLDOWN_LIMIT") || strstr(r, "PLAN_RESTRICTED")
            || strstr(r, "BAD_TOKEN") || strstr(r, "AUTH_ERROR")
            || strstr(r, "NO_AUTH")
            // AllDebrid answers account errors with HTTP 200 and the code in the body
            // (docs.alldebrid.com, "Error codes")
            || strstr(r, "AUTH_BAD_APIKEY") || strstr(r, "AUTH_MISSING_APIKEY")
            || strstr(r, "AUTH_BLOCKED") || strstr(r, "MAGNET_TOO_MANY_ACTIVE")))
    return 1;
  return 0;
}

// AllDebrid returns HTTP 200 with {"status":"error","error":{"code":...}}, and the "HTTP status" that
// the rest of this file keeps in recusado[] (and shows in the log as "AllDebrid 401") has to be a
// number. It translates the code to the equivalent: key = 401, plan = 403, limit = 429. Any other code
// (from the torrent, not the account) stays as it came.
static int adStatusSintetico(int st, const char *r) {
  if (!r) return st;
  if (strstr(r, "AUTH_BAD_APIKEY") || strstr(r, "AUTH_MISSING_APIKEY")) return 401;
  if (strstr(r, "AUTH_BLOCKED") || strstr(r, "MAGNET_MUST_BE_PREMIUM")) return 403;
  if (strstr(r, "MAGNET_TOO_MANY_ACTIVE")) return 429;
  return st;
}

// Records the failure of a call and returns what the resolver returns: 0 (this torrent failed) or -st
// (failed because of the ACCOUNT; debrid_resolver stops using the service in this search). `rota` is
// the name of the call, NEVER the URL: the one for requestdl carries the token.
static int falha(int q, const char *rota, int st, const char *r) {
  char txt[CORPO_LOG + 1];
  if (!contextoVale()) return 0;
  if (!r) {
    printf("[debrid] %s %s: HTTP %d sem corpo\n", nomeServ[q], rota, st);
  } else if (st < 200 || st >= 300) {
    corpoSeguro(r, txt, sizeof txt);
    printf("[debrid] %s %s: HTTP %d (%u bytes) %s\n", nomeServ[q], rota, st,
           (unsigned)strlen(r), txt);
  } else {
    char campo[CORPO_LOG + 1], e[64] = "", d[CORPO_LOG + 1] = "";
    if (js_texto(r, NULL, "error", campo, sizeof campo)) corpoSeguro(campo, e, sizeof e);
    // AllDebrid: "error" e um objeto {code,message}
    else if (js_texto(r, NULL, "code", campo, sizeof campo)) corpoSeguro(campo, e, sizeof e);
    if (js_texto(r, NULL, "detail", campo, sizeof campo)
        || js_texto(r, NULL, "message", campo, sizeof campo))
      corpoSeguro(campo, d, sizeof d);
    printf("[debrid] %s %s: HTTP %d sem o esperado; error=%s detail=%s\n",
           nomeServ[q], rota, st, e[0] ? e : "-", d[0] ? d : "-");
  }
  if (debrid_eh_sem_plano(st, r)) {
    if (semPlanoMarcar(q, 1))
      printf("[debrid] %s: conta sem plano para a API; fora pelo resto da sessao\n",
             nomeServ[q]);
  }
  if (q == SAD) {
    // chave recusada e diferente de plano (ver debrid_sem_plano_frase)
    if (r && (strstr(r, "AUTH_BAD_APIKEY") || strstr(r, "AUTH_MISSING_APIKEY"))) {
      if (semPlanoMarcar(q, 2))
        printf("[debrid] AllDebrid: chave recusada; fora pelo resto da sessao\n");
    }
    if (st >= 200 && st < 300) st = adStatusSintetico(st, r);
  }
  return erroDeConta(st, r) ? -(st > 0 ? st : 1) : 0;
}

static void minusc(char *s) { for (; *s; s++) *s = (char)tolower((unsigned char)*s); }

// Copy of the hash in lowercase. TorBox stores the infohash in lowercase and the cache query compares
// TEXT: a hash the addon sent in uppercase comes back "not in cache" even when it is.
static void hashMin(char *dst, unsigned n, const char *h) {
  snprintf(dst, n, "%s", h);
  minusc(dst);
}

// ---------------------------------------------------------------- arquivo

static int ehVideo(const char *nome) {
  static const char *ext[] = { ".mp4", ".mkv", ".webm", ".avi", ".mov", ".m4v", ".ts", ".m2ts", ".wmv", NULL };
  size_t L = strlen(nome); int i;
  for (i = 0; ext[i]; i++) {
    size_t e = strlen(ext[i]);
    if (L > e && !strcasecmp(nome + L - e, ext[i])) return 1;
  }
  return 0;
}

// Same order as the web's selectDebridFile: standard SxxEyy > fileIdx > largest video. Returns the
// CHOSEN ELEMENT (a pointer to its '{', inside `files`) or NULL.
//
// WHY IT RETURNS THE ELEMENT AND NOT AN id. The three services name the fields their own way: RD sends
// "path"/"bytes" and the file has "id"; TorBox sends "name"/"size" with "id"; Premiumize sends
// "path"/"size" and has NO id at all, the direct link comes inside the element itself. By returning the
// element, each resolver takes from it what its service uses, and the CHOICE ORDER, which is the one thing
// that must not differ among the three, is written only once. The field names come in as parameters for the same reason.
static const char *escolherArquivo(const char *files, int fileIdx,
                                   const char *kNome, const char *kTam) {
  char pad1[16] = "", pad2[16] = "";
  const char *p, *melhor = NULL; int idx = 0, porIndice = 0; double melhorTam = -1;
  int temporada = 0, episodio = 0;
  debrid_episodio(&temporada, &episodio);
  if (temporada >= 0 && episodio > 0) {
    snprintf(pad1, sizeof pad1, "s%02de%02d", temporada, episodio);
    snprintf(pad2, sizeof pad2, "%dx%02d", temporada, episodio);
  }
  for (p = files; p && *p == '{'; p = js_prox(js_fim(p)), idx++) {
    const char *f = js_fim(p);
    char nome[600]; double tam;
    if (!js_texto(p, f, kNome, nome, sizeof nome)) continue;
    tam = js_num(p, f, kTam, 0);
    minusc(nome);
    if (!ehVideo(nome)) continue;
    if (pad1[0] && (strstr(nome, pad1) || strstr(nome, pad2))) return p;
    if (idx == fileIdx && fileIdx >= 0) { melhor = p; melhorTam = 1e18; porIndice = 1; continue; }
    if (tam > melhorTam) { melhor = p; melhorTam = tam; }
  }
  // Without a match or a published index, do not swap a special for the largest regular episode of a pack.
  // The failure allows another source.
  if (temporada == 0 && episodio > 0 && !porIndice) return NULL;
  return melhor;
}

// ---------------------------------------------------------------- Real-Debrid
//
// Rotas (api.real-debrid.com/rest/1.0, documentacao oficial "REST API"):
//   POST torrents/addMagnet, GET torrents/info/<id>,
//   POST torrents/selectFiles/<id>, POST unrestrict/link.

// `pct` receives the progress (0-100) of the torrent that RD was downloading, when it was not ready on
// the three looks; the manual choice shows it.
static int resolverRD(const char *infoHash, int fileIdx, char *url, unsigned n,
                      int *pct) {
  char corpo[700], enc[600], rota[120], tid[64], status[32], link[600];
  char *r; int st = 0, id, tent;
  const char *files, *links, *el;

  snprintf(corpo, sizeof corpo, "magnet:?xt=urn:btih:%s", infoHash);
  urlenc(enc, sizeof enc, corpo);
  snprintf(corpo, sizeof corpo, "magnet=%s", enc);
  r = post_form(RD, "torrents/addMagnet", SRD, corpo, &st);
  if (!ok2xx(r, st) || !js_texto(r, NULL, "id", tid, sizeof tid)) {
    int v = falha(SRD, "addMagnet", st, r); free(r); return v;
  }
  free(r);

  snprintf(rota, sizeof rota, "torrents/info/%s", tid);
  r = get_auth(RD, rota, SRD, &st);
  if (!ok2xx(r, st) || !(files = js_array(r, NULL, "files"))) {
    int v = falha(SRD, "info", st, r); free(r); return v;
  }
  el = escolherArquivo(files, fileIdx, "path", "bytes");
  id = el ? (int)js_num(el, js_fim(el), "id", -1) : -1;
  free(r);
  if (id < 0) { printf("[debrid] torrent sem video utilizavel\n"); return 0; }

  snprintf(rota, sizeof rota, "torrents/selectFiles/%s", tid);
  snprintf(corpo, sizeof corpo, "files=%d", id);
  r = post_form(RD, rota, SRD, corpo, &st);
  if (!(st == 204 || st == 202 || (st >= 200 && st < 300))) {
    int v = falha(SRD, "selectFiles", st, r); free(r); return v;
  }
  free(r);

  // On cache RD marks "downloaded" almost at once; out of cache it would START DOWNLOADING, and that is
  // not "touching now". Three looks and it gives up.
  link[0] = 0;
  for (tent = 0; tent < 3 && !link[0]; tent++) {
    snprintf(rota, sizeof rota, "torrents/info/%s", tid);
    r = get_auth(RD, rota, SRD, &st);
    if (ok2xx(r, st) && pct) *pct = (int)js_num(r, NULL, "progress", -1);
    if (ok2xx(r, st) && js_texto(r, NULL, "status", status, sizeof status)
        && !strcmp(status, "downloaded") && (links = js_array(r, NULL, "links"))
        && *links == '"') {
      const char *fim = strchr(links + 1, '"');
      if (fim && (size_t)(fim - links - 1) < sizeof link) {
        memcpy(link, links + 1, (size_t)(fim - links - 1)); link[fim - links - 1] = 0;
      }
    } else if (r && !ok2xx(r, st)) {
      // only the non-2xx stops: a 2xx "has not downloaded yet" is the case of the three looks
      int v = falha(SRD, "info", st, r); free(r); return v;
    }
    free(r);
    if (!link[0]) sleep(1);
  }
  if (!link[0]) {
    printf("[debrid] %s nao esta em cache no Real-Debrid\n", infoHash);
    // ponytail: the torrent stays in RD's list. Erasing it requires DELETE /torrents/delete/<id>, and
    // rede_apagar already exists, but removing it here changes the visible behavior of the account of
    // whoever uses it, and that is a decision for whoever is in charge, not a side effect of a resolver fix.
    return FORA;
  }

  urlenc(enc, sizeof enc, link);
  snprintf(corpo, sizeof corpo, "link=%s", enc);
  r = post_form(RD, "unrestrict/link", SRD, corpo, &st);
  if (!ok2xx(r, st) || !js_texto(r, NULL, "download", url, n)) {
    int v = falha(SRD, "unrestrict", st, r); free(r); return v;
  }
  free(r);
  return 1;
}

// ---------------------------------------------------------------- TorBox
//
// Routes (api.torbox.app/v1/api, official documentation at api-docs.torbox.app and the official
// SDK torbox-sdk-py/src/torbox_api/services/torrents.py):
//   GET  torrents/checkcached?hash=&format=list   (get_torrent_cached_availability)
//   POST torrents/createtorrent                   (create_torrent)
//   GET  torrents/mylist?id=&bypass_cache=true    (get_torrent_list)
//   GET  torrents/requestdl?token=&torrent_id=&file_id=  (request_download_link)
//
// createtorrent goes as multipart/form-data and NOT as urlencoded: that is what the official SDK sends
// (set_body(request_body, "multipart/form-data")) and the documentation does not promise that the other
// format works. Assembling the multipart by hand here is ugly, but it is the only confirmed format: guessing
// urlencoded would give a 4xx that only shows up at the home of someone who has TorBox.
#define BND "----nuvio-debrid"

// `soCache` 1 = add_only_if_cached (the automatic one); 0 = the person chose the out-of-cache torrent
// and TorBox must DOWNLOAD it: that is TorBox's "P2P".
static char *tbCriarCom(const char *chaveTB, const char *magnet, int soCache, int *st) {
  char url[300], auth[260], corpo[1200];
  const char *cab[3];
  snprintf(url, sizeof url, TB "/torrents/createtorrent");
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", chaveTB);
  cab[0] = auth;
  cab[1] = "Content-Type: multipart/form-data; boundary=" BND;
  cab[2] = NULL;
  // add_only_if_cached=true is what guarantees this house rule: the service REFUSES what is not in cache
  // instead of starting to download. The cache query above already filtered, but between one call and the
  // next the item can leave the cache, and without this the TV would be waiting for a download to start.
  snprintf(corpo, sizeof corpo,
           "--" BND "\r\nContent-Disposition: form-data; name=\"magnet\"\r\n\r\n%s\r\n"
           "--" BND "\r\nContent-Disposition: form-data; name=\"add_only_if_cached\"\r\n\r\n%s\r\n"
           "--" BND "--\r\n", magnet, soCache ? "true" : "false");
  // Casa (17/12/2026): through the 429 brake too; createtorrent is the call TorBox rate-limits first.
  return pedirComFreio(STB, url, 15, cab, corpo, st);
}
static char *tb_criar(const char *magnet, int soCache, int *st) {
  if (!contextoVale()) { if (st) *st = 0; return NULL; }
  return tbCriarCom(chaveDoFio(STB), magnet, soCache, st);
}

// READY FOR requestdl? On cache, mylist already comes with download_finished (or download_present) true.
// A torrent that TorBox is still downloading brings the file list as soon as it reads the metadata, and its
// requestdl fails. So, when the person asked for a download, a listed file is not enough: the flag counts.
static int tbPronto(const char *r) {
  char b[16];
  return (js_bruto(r, NULL, "download_finished", b, sizeof b) && !strncmp(b, "true", 4))
      || (js_bruto(r, NULL, "download_present", b, sizeof b) && !strncmp(b, "true", 4));
}

// `baixar` 0: cache only (the automatic one). 1: the person chose the torrent and TorBox must download what
// it does not have: no checkcached (the caller already asked) and no add_only_if_cached. `pct` receives the
// progress when the torrent is still downloading.
static int resolverTB(const char *infoHash, int fileIdx, char *url, unsigned n,
                      int baixar, int *pct) {
  char h[80], magnet[300], rota[600];
  char *r; int st = 0, fid = -1, tent, tid, pronto = !baixar;
  const char *files, *el;

  hashMin(h, sizeof h, infoHash);
  if (baixar) goto criar;

  // 1) ONLY CONTENT ALREADY IN CACHE plays right away. `data` comes back as a list of {name,size,hash}; a
  //    missing or empty list means out of cache, and then nothing is requested from the service.
  snprintf(rota, sizeof rota, "torrents/checkcached?hash=%s&format=list", h);
  r = get_auth(TB, rota, STB, &st);
  // A non-2xx here is NOT "out of cache": that is how 1.4.0 wrote it, and a refused key (401/403) appeared in
  // the log as if the content were simply not there.
  if (!ok2xx(r, st)) { int v = falha(STB, "checkcached", st, r); free(r); return v; }
  if (!js_array(r, NULL, "data")) {
    printf("[debrid] TorBox: %s fora de cache (HTTP %d)\n", h, st);
    free(r); return FORA;
  }
  free(r);

criar:
  snprintf(magnet, sizeof magnet, "magnet:?xt=urn:btih:%s", h);
  r = tb_criar(magnet, !baixar, &st);
  tid = ok2xx(r, st) ? (int)js_num(r, NULL, "torrent_id", -1) : -1;
  // THE 403 OF RECORD 1541 COMES OUT HERE. The line still starts with "TorBox createtorrent: HTTP" (what is
  // searched for in D1), now with the body.
  //
  // HYPOTHESIS DISCARDED BEFORE WRITING THIS: "the app's libcurl does not send a User-Agent and TorBox's WAF
  // refuses clients with no UA" (measured with Trakt: 401 with UA, 403 without). It does not apply: rede.c:617
  // (GET) and rede.c:768 (POST with status) put "Nuvio/1.0 (webOS)" on EVERY libcurl request, and on Tizen the
  // XHR does not let you set the UA and the browser sends its own. If the new body comes back as a WAF HTML page
  // instead of TorBox's JSON, the question returns to the UA (the value, not its absence).
  // When asked to download with the account at its limit of active downloads, TorBox QUEUES the torrent and returns
  // `queued_id` in place of `torrent_id` (a field from the documentation, NOT checked against a real response).
  // It is not a failure: it is "downloading", only still in the queue.
  if (tid < 0 && baixar && ok2xx(r, st) && js_num(r, NULL, "queued_id", -1) >= 0) {
    printf("[debrid] TorBox: %s na fila de downloads do TorBox; fica na conta\n", h);
    if (pct) *pct = -1;
    free(r); return DEBRID_BAIXANDO;
  }
  if (tid < 0) {
    // "Not in cache" on the automatic createtorrent (the item left the cache between the two calls) and out of cache
    // too: it is not a failure.
    int foraC = !baixar && r && (contem(r, "not cached") || contem(r, "not_cached"));
    int v = falha(STB, "createtorrent", st, r); free(r);
    return v == 0 && foraC ? FORA : v;
  }
  free(r);

  // 3) The fields here are "name"/"size", not RD's "path"/"bytes": that is why escolherArquivo receives the names.
  //    Three looks of 1 s, as with RD: on cache the list already comes ready, and if it does not, it is not worth
  //    freezing the TV. When asked to download: the same three looks, but only a READY torrent counts (tbPronto).
  //    What TorBox is still downloading becomes DEBRID_BAIXANDO with the progress: the TV is not stuck for minutes
  //    on a network thread, and the torrent stays in the account for the next choice to play.
  { char estado[48] = "";
    double prog = -1;
    for (tent = 0; tent < 3 && (fid < 0 || !pronto); tent++) {
      snprintf(rota, sizeof rota, "torrents/mylist?id=%d&bypass_cache=true", tid);
      r = get_auth(TB, rota, STB, &st);
      if (ok2xx(r, st)) {
        if (baixar) {
          pronto = tbPronto(r);
          prog = js_num(r, NULL, "progress", -1);
          js_texto(r, NULL, "download_state", estado, sizeof estado);
        }
        if ((files = js_array(r, NULL, "files"))
            && (el = escolherArquivo(files, fileIdx, "name", "size")) != NULL)
          fid = (int)js_num(el, js_fim(el), "id", -1);
      } else if (r) {
        int v = falha(STB, "mylist", st, r); free(r); return v;
      }
      free(r);
      if (fid < 0 || !pronto) sleep(1);
    }
    if (baixar && !pronto) {
      // progress do TorBox e fracao 0-1; algum cliente antigo mandava 0-100
      int p = prog < 0 ? -1 : prog <= 1.0 ? (int)(prog * 100 + 0.5) : (int)prog;
      if (pct) *pct = p;
      printf("[debrid] TorBox: %s baixando no TorBox (%d%%, estado=%s); fica na conta, "
             "a proxima escolha toca quando terminar\n", h, p, estado[0] ? estado : "-");
      return DEBRID_BAIXANDO;
    }
  }
  if (fid < 0) { printf("[debrid] TorBox: sem video utilizavel em %s\n", h); return 0; }

  // 4) THIS IS THE ONLY ROUTE THAT CARRIES THE KEY IN THE QUERY, and not by our choice: request_download_link puts
  //    `token` in add_query, not in a header. So this URL may never go to a log, neither whole nor in a piece: what
  //    comes out at the end of debrid_resolver is only the response passed through rede_url_publica.
  { char u[1200]; const char *cab[1];
    cab[0] = NULL;
    snprintf(u, sizeof u, TB "/torrents/requestdl?token=%s&torrent_id=%d&file_id=%d&redirect=false",
             chaveDoFio(STB), tid, fid);
    r = contextoVale() ? rede_baixar_st(u, 15, cab, &st) : NULL; }
  if (!ok2xx(r, st) || !js_texto_raiz(r, "data", url, n)) {
    // "requestdl" e nao a URL: a URL leva o token (ver acima)
    int v = falha(STB, "requestdl", st, r); free(r); return v;
  }
  free(r);
  return 1;
}

// ---------------------------------------------------------------- Premiumize
//
// Routes (www.premiumize.me/api, official documentation):
//   POST cache/check          items[]=<link>  -> {"status","response":[bool],...}
//   POST transfer/directdl    src=<link>      -> {"status","content":[{path,size,link}]}
//
// There is no "select file" step as in RD: directdl already returns ALL the torrent's files with the direct link
// of each one, and the choice is local.

static int resolverPM(const char *infoHash, int fileIdx, char *url, unsigned n) {
  char magnet[300], enc[500], corpo[600], bruto[64];
  char *r; int st = 0, emCache;
  const char *cont, *el;

  snprintf(magnet, sizeof magnet, "magnet:?xt=urn:btih:%s", infoHash);
  urlenc(enc, sizeof enc, magnet);

  // The whole magnet as the item, not the bare hash: the documentation describes the parameter as "links to check",
  // and the directdl just below receives that same text in `src`: using the same form in both avoids "in cache" and
  // "gives me the link" talking about different things.
  snprintf(corpo, sizeof corpo, "items%%5B%%5D=%s", enc);
  r = post_form(PM, "cache/check", SPM, corpo, &st);
  // Premiumize answers account errors as 200 {"status":"error","message":...}, without "response": falha() covers
  // both (a raw non-2xx, a 2xx only with the message).
  if (!ok2xx(r, st) || !js_bruto(r, NULL, "response", bruto, sizeof bruto)) {
    int v = falha(SPM, "cache/check", st, r); free(r); return v;
  }
  // The "response" array is of BOOLEANS, and js_array can only open an array of objects or of text: hence the raw reading.
  emCache = 1;
  {
    const char *q = bruto;
    if (*q == '[') q++;
    while (*q && (unsigned char)*q <= ' ') q++;
    emCache = !strncmp(q, "true", 4);
  }
  free(r);
  if (!emCache) {
    printf("[debrid] Premiumize: %s fora de cache (HTTP %d)\n", infoHash, st);
    return FORA;
  }

  snprintf(corpo, sizeof corpo, "src=%s", enc);
  r = post_form(PM, "transfer/directdl", SPM, corpo, &st);
  if (!ok2xx(r, st) || !(cont = js_array(r, NULL, "content"))) {
    int v = falha(SPM, "directdl", st, r); free(r); return v;
  }
  el = escolherArquivo(cont, fileIdx, "path", "size");
  // "link" and not "stream_link": the second is the transcoded version, which does not always exist and is not always
  // the file that was requested.
  if (!el || !js_texto(el, js_fim(el), "link", url, n)) {
    printf("[debrid] Premiumize: sem video utilizavel em %s\n", infoHash);
    free(r); return 0;
  }
  free(r);
  return 1;
}

// ---------------------------------------------------------------- AllDebrid
//
// Routes (official documentation, docs.alldebrid.com; the auth is the "Authorization: Bearer" header, so the key
// NEVER goes in the URL):
//   POST v4/magnet/upload      magnets[]=<magnet>     -> data.magnets[0]{id,ready,error?}
//   POST v4.1/magnet/status    id=<id>                -> data.magnets{statusCode,downloaded,size}
//   POST v4/magnet/files       id[]=<id>              -> data.magnets[0].files (tree n/s/l/e)
//   POST v4/link/unlock        link=<l>               -> data.link (or data.delayed)
//   POST v4/link/delayed       id=<delayed>           -> data.status 2 = ready, data.link
//   POST v4/magnet/delete      id=<id>
//   GET  v4/user                                      -> data.user{isPremium,premiumUntil}
//
// NO SEPARATE CACHE QUERY. RD/TorBox/Premiumize have a route for "is it in cache?"; AllDebrid's (magnet/instant) is
// no longer in the current documentation. The documented way is the upload itself: `ready` true = "already available".
// That means asking ALSO ADDS the magnet to the account (like RD's addMagnet). To avoid filling the limit of 30 active
// magnets (MAGNET_TOO_MANY_ACTIVE) with every out-of-cache candidate of the automatic one, see adDescartar.
//
// THE ROUTES WERE READ IN THE DOCUMENTATION AND TESTED AGAINST A FAKE NETWORK; none of this was measured against a
// real AllDebrid account (a hypothesis until someone has one).

// Two "urlencoded" formats for the same field: a plain `id` and `id[]`.
static char *adPost(const char *rota, const char *corpo, int *st) {
  char r2[200];
  snprintf(r2, sizeof r2, "%s%c" AD_AGENTE, rota, strchr(rota, '?') ? '&' : '?');
  return post_form(AD, r2, SAD, corpo, st);
}

// Resposta 2xx de sucesso? O AllDebrid erra com HTTP 200 e "status":"error".
static int adOk(const char *r, int st) {
  char s[16];
  return ok2xx(r, st) && js_texto(r, NULL, "status", s, sizeof s) && !strcmp(s, "success");
}

// Buffer crescente para a lista achatada de arquivos.
typedef struct { char *p; size_t n, cap; int itens; } AdBuf;
static void adAdd(AdBuf *b, const char *t, size_t L) {
  if (!b->p) return;
  if (b->n + L + 1 > b->cap) {
    size_t c = (b->cap + L + 1) * 2;
    char *q = realloc(b->p, c);
    if (!q) { free(b->p); b->p = NULL; return; }
    b->p = q; b->cap = c;
  }
  memcpy(b->p + b->n, t, L); b->n += L; b->p[b->n] = 0;
}
static void adEsc(AdBuf *b, const char *t) {
  for (; *t; t++) {
    unsigned char c = (unsigned char)*t;
    if (c == '"' || c == '\\') { char e[2] = { '\\', (char)c }; adAdd(b, e, 2); }
    else if (c < ' ') adAdd(b, " ", 1);
    else adAdd(b, t, 1);
  }
}

// The tree {"n":name,"e":[...]} (folder) / {"n","s","l"} (file) becomes the flat list [{"path","size","link"}] in
// DOCUMENT ORDER, which is what escolherArquivo knows how to read: the choice order stays written only once.
// The addon's fileIdx index is that of the whole torrent; the AllDebrid tree's order is a HYPOTHESIS that it matches
// (in a season in folders it may not).
#define AD_MAX_ARQUIVOS 2000
#define AD_PROF 8
static void adAchatar(const char *arr, AdBuf *b, int prof) {
  const char *p;
  for (p = arr; p && (*p == '{') && b->itens < AD_MAX_ARQUIVOS; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *sub = js_array(p, f, "e");
    char nome[600], link[900];
    if (sub) { if (prof < AD_PROF) adAchatar(sub, b, prof + 1); continue; }
    if (!js_texto(p, f, "n", nome, sizeof nome)) continue;
    if (!js_texto(p, f, "l", link, sizeof link)) continue;
    if (b->itens) adAdd(b, ",", 1);
    adAdd(b, "{\"path\":\"", 9); adEsc(b, nome);
    { char t[48]; snprintf(t, sizeof t, "\",\"size\":%.0f,\"link\":\"", js_num(p, f, "s", 0));
      adAdd(b, t, strlen(t)); }
    adEsc(b, link); adAdd(b, "\"}", 2);
    b->itens++;
  }
}

// Deletes a magnet that THIS request has just created and that is no use. Only what has not downloaded anything yet
// and is queued/starting (statusCode 0 or 1, 0 bytes): a magnet the person already had in the account, moving along,
// is not deleted. It is a hypothesis that uploading an existing magnet returns its id; if it returns another one, the
// worst case is deleting a 0-byte download that has just started.
static void adDescartar(const char *id) {
  char corpo[64], *r; int st = 0;
  snprintf(corpo, sizeof corpo, "id=%s", id);
  r = adPost("v4/magnet/delete", corpo, &st);
  free(r);
}

// `manual` 0 (automatic): only what is already ready (`ready`). 1: the person chose the torrent; if it is not ready,
// AllDebrid keeps downloading and returns DEBRID_BAIXANDO with the progress, which stays in the account for the next choice.
static int resolverAD(const char *infoHash, int fileIdx, char *url, unsigned n,
                      int manual, int *pct) {
  char corpo[700], enc[600], id[32], lnk[900], sub[16], h[80];
  char *r; int st = 0, tent, sc = -1, pronto;
  const char *files, *el;
  AdBuf b = { NULL, 0, 0, 0 };

  hashMin(h, sizeof h, infoHash);      // o servico compara TEXTO, como o TorBox
  snprintf(corpo, sizeof corpo, "magnet:?xt=urn:btih:%s", h);
  urlenc(enc, sizeof enc, corpo);
  snprintf(corpo, sizeof corpo, "magnets%%5B%%5D=%s", enc);
  r = adPost("v4/magnet/upload", corpo, &st);
  if (!adOk(r, st)) { int v = falha(SAD, "upload", st, r); free(r); return v; }
  // a per-MAGNET error (MAGNET_INVALID_URI...) comes inside magnets[0]
  // AllDebrid's id is a NUMBER in the JSON ("id":123), not text.
  if (js_texto(r, NULL, "code", sub, sizeof sub) || js_num(r, NULL, "id", -1) < 0) {
    int v = falha(SAD, "upload", st, r); free(r); return v;
  }
  snprintf(id, sizeof id, "%.0f", js_num(r, NULL, "id", -1));
  { char rd[16];
    pronto = js_bruto(r, NULL, "ready", rd, sizeof rd) && !strncmp(rd, "true", 4); }
  free(r);

  if (!pronto && !manual) {
    // out of cache: the automatic one does not wait. It discards what it has just created (see adDescartar) and says "fora de cache".
    int sc0 = -1; double baixado = 0;
    snprintf(corpo, sizeof corpo, "id=%s", id);
    r = adPost("v4.1/magnet/status", corpo, &st);
    if (adOk(r, st)) { sc0 = (int)js_num(r, NULL, "statusCode", -1); baixado = js_num(r, NULL, "downloaded", 0); }
    free(r);
    if (sc0 >= 0 && sc0 <= 1 && baixado <= 0) adDescartar(id);
    printf("[debrid] AllDebrid: %s fora de cache\n", infoHash);
    return FORA;
  }

  // statusCode 4 = Ready. 5-15 = torrent error (no peers, too large, 20 min without downloading...). Three looks of 1 s, like the
  // others; on cache the first one already says 4.
  for (tent = 0; tent < 3; tent++) {
    snprintf(corpo, sizeof corpo, "id=%s", id);
    r = adPost("v4.1/magnet/status", corpo, &st);
    if (!adOk(r, st)) { int v = falha(SAD, "status", st, r); free(r); return v; }
    sc = (int)js_num(r, NULL, "statusCode", -1);
    if (pct) {
      double tam = js_num(r, NULL, "size", 0), bx = js_num(r, NULL, "downloaded", 0);
      *pct = tam > 0 ? (int)(bx * 100.0 / tam) : -1;
    }
    free(r);
    if (sc == 4) break;
    if (sc >= 5) {
      printf("[debrid] AllDebrid: %s falhou no servico (statusCode %d)\n", infoHash, sc);
      return 0;
    }
    if (tent < 2) sleep(1);
  }
  if (sc != 4) {
    if (!manual) return FORA;
    printf("[debrid] AllDebrid: %s baixando (%d%%, statusCode %d); fica na conta, "
           "a proxima escolha toca quando terminar\n", infoHash, pct ? *pct : -1, sc);
    return DEBRID_BAIXANDO;
  }

  snprintf(corpo, sizeof corpo, "id%%5B%%5D=%s", id);
  r = adPost("v4/magnet/files", corpo, &st);
  if (!adOk(r, st) || !(files = js_array(r, NULL, "files"))) {
    int v = falha(SAD, "files", st, r); free(r); return v;
  }
  b.p = malloc(4096); b.cap = 4096;
  if (b.p) { b.p[0] = '['; b.p[1] = 0; b.n = 1; }
  adAchatar(files, &b, 0);
  free(r);
  if (!b.p) return 0;
  adAdd(&b, "]", 1);
  el = escolherArquivo(b.p + 1, fileIdx, "path", "size");
  if (!el || !js_texto(el, js_fim(el), "link", lnk, sizeof lnk)) {
    printf("[debrid] AllDebrid: sem video utilizavel em %s\n", infoHash);
    free(b.p); return 0;
  }
  free(b.p);

  urlenc(enc, sizeof enc, lnk);
  snprintf(corpo, sizeof corpo, "link=%s", enc);
  r = adPost("v4/link/unlock", corpo, &st);
  if (!adOk(r, st)) { int v = falha(SAD, "unlock", st, r); free(r); return v; }
  if (js_texto(r, NULL, "link", url, n)) { free(r); return 1; }
  // "delayed": links that need time to be generated. Rare for a torrent (the link for a ready file usually comes out at once),
  // but it is the contract.
  { char did[48];
    if (js_bruto(r, NULL, "delayed", did, sizeof did)) {
      char *q = did; int t2;
      while (*q == '"') q++;
      { char *e = q; while (*e && *e != '"') e++; *e = 0; }
      free(r);
      for (t2 = 0; t2 < 3; t2++) {
        snprintf(corpo, sizeof corpo, "id=%s", q);
        r = adPost("v4/link/delayed", corpo, &st);
        if (adOk(r, st) && js_num(r, NULL, "status", 0) == 2 && js_texto(r, NULL, "link", url, n)) {
          free(r); return 1;
        }
        free(r);
        sleep(1);
      }
      return 0;
    } }
  falha(SAD, "unlock", st, r); free(r);
  return 0;
}

// "Test key" (Ajustes): GET v4/user. Returns 1 and the account sentence in `msg` (never the key, nor the email/username: this
// screen ends up in issue screenshots), or 0 with the reason. It BLOCKS; whoever calls uses a thread.
static int testarAllDebrid(char *msg, unsigned n, char *data, unsigned nd) {
  char *r; int st = 0;
  if (msg && n) msg[0] = 0;
  if (data && nd) data[0] = 0;
  if (!chaveDoFio(SAD)[0]) { if (msg && n) snprintf(msg, n, "sem chave"); return 0; }
  r = get_auth(AD, "v4/user?" AD_AGENTE, SAD, &st);
  if (!r) { if (msg && n) snprintf(msg, n, "sem resposta do servidor"); return 0; }
  if (!adOk(r, st)) {
    if (msg && n) snprintf(msg, n, "%s",
        strstr(r, "AUTH_BAD_APIKEY") || strstr(r, "AUTH_MISSING_APIKEY") ? "chave recusada"
        : strstr(r, "AUTH_BLOCKED") ? "bloqueada por região ou IP" : "sem resposta válida");
    falha(SAD, "user", st, r);
    free(r); return 0;
  }
  { char b[16]; double ate = js_num(r, NULL, "premiumUntil", 0);
    int premium = js_bruto(r, NULL, "isPremium", b, sizeof b) && !strncmp(b, "true", 4);
    if (premium && ate > 0) {
      time_t t = (time_t)ate; struct tm *m = localtime(&t); char d[16] = "";
      if (m) strftime(d, sizeof d, "%d/%m/%Y", m);
      // `msg` is an i18n key; with a date, whoever shows it uses "premium até %s"
      if (msg && n) snprintf(msg, n, "premium");
      if (data && nd) snprintf(data, nd, "%s", d);
    } else if (premium) { if (msg && n) snprintf(msg, n, "premium"); }
    else if (msg && n) snprintf(msg, n, "conta sem premium");
    free(r);
    return premium; }
}

int debrid_testar_alldebrid(char *msg, unsigned n, char *data, unsigned nd) {
  DebridContexto c;
  int abriu = contextoAbrir(&c);
  int r = testarAllDebrid(msg, n, data, nd);
  if (!contextoVale()) { r = 0; if (msg && n) msg[0] = 0; if (data && nd) data[0] = 0; }
  if (abriu) debrid_contexto_sair();
  return r;
}

// RD and TorBox use Bearer; Premiumize gets the apikey in the form. No account body goes to the log (it may contain email/token).
int debrid_testar_conta(int q, char *msg, unsigned n, char *data, unsigned nd) {
  int e = 0;
  time_t agora = time(NULL), ate = 0;
  if (msg && n) msg[0] = 0;
  if (data && nd) data[0] = 0;
  if (q == SAD) return debrid_testar_alldebrid(msg, n, data, nd);
  if (q < 0 || q >= SN) return 0;
  pthread_mutex_lock(&consultaMutex);
  pthread_mutex_lock(&contaMutex);
  if (!chave[q][0]) {
    if (msg && n) snprintf(msg, n, "sem chave");
    pthread_mutex_unlock(&contaMutex);
    pthread_mutex_unlock(&consultaMutex); return 0;
  }
  if (!contaConsultada[q] || agora - contaConsultada[q] >= 300) {
    char *r, b[64] = "", status[32] = "", k[200], auth[260];
    const char *cab[] = { auth, "Content-Type: application/x-www-form-urlencoded", NULL };
    int st = 0;
    snprintf(k, sizeof k, "%s", chave[q]);
    snprintf(auth, sizeof auth, "Authorization: Bearer %s", k);
    pthread_mutex_unlock(&contaMutex);
    if (q == SPM) {
      char enc[600], corpo[620];
      urlenc(enc, sizeof enc, k);
      snprintf(corpo, sizeof corpo, "apikey=%s", enc);
      r = rede_postar_st(PM "/account/info", 15, cab, corpo, &st);
    } else r = rede_baixar_st(q == SRD ? RD "/user" : TB "/user/me?settings=false", 15, cab, &st);
    if (st == 401 || (r && (strstr(r, "BAD_TOKEN") || strstr(r, "Invalid API key")
        || strstr(r, "Invalid API Key") || strstr(r, "Not logged in")))) e = 3;
    else if (ok2xx(r, st)) {
      if (q == SRD && js_texto(r, NULL, "type", status, sizeof status)
          && js_tem(r, NULL, "premium") && js_texto(r, NULL, "expiration", b, sizeof b)) {
        ate = (time_t)(js_ms_iso(b) / 1000);
        if (ate) e = !strcmp(status, "premium") && js_num(r, NULL, "premium", 0) > 0 && ate > agora ? 1 : 2;
        if (!strcmp(status, "free")) { e = 2; ate = 0; }
      } else if (q == SPM && js_texto(r, NULL, "status", status, sizeof status)
                 && !strcmp(status, "success") && js_tem(r, NULL, "premium_until")) {
        ate = (time_t)js_num(r, NULL, "premium_until", -1);
        if (ate >= 0) e = ate > agora ? 1 : 2;
      } else if (q == STB && js_bruto(r, NULL, "success", status, sizeof status)
                 && !strcmp(status, "true") && js_num(r, NULL, "plan", -1) >= 0) {
        if (js_num(r, NULL, "plan", -1) == 0) e = 2;
        else if (js_texto(r, NULL, "premium_expires_at", b, sizeof b)) {
          ate = (time_t)(js_ms_iso(b) / 1000);
          if (ate) e = ate > agora ? 1 : 2;
        }
      }
    }
    free(r);
    pthread_mutex_lock(&contaMutex);
    // The person may change the key or leave the account during the query.
    if (strcmp(k, chave[q])) {
      pthread_mutex_unlock(&contaMutex);
      pthread_mutex_unlock(&consultaMutex);
      if (msg && n) snprintf(msg, n, "sem resposta válida");
      return 0;
    }
    contaConsultada[q] = agora; contaAte[q] = ate; contaEstado[q] = e;
    if (e) {
      atomic_store(&semPlano[q], e == 1 ? 0 : e == 3 ? 2 : 1);
      if (e == 1) atomic_store(&avisado[q], 0);
    }
  }
  e = contaEstado[q]; ate = contaAte[q];
  // Even within the TTL, it does not let a known expiry pass.
  if (e == 1 && ate && ate <= agora) {
    e = contaEstado[q] = 2; atomic_store(&semPlano[q], 1);
  }
  if (msg && n) snprintf(msg, n, "%s", e == 1 ? "premium" : e == 2 ? (ate > 0 ? "vencida" : "conta sem premium")
                                               : e == 3 ? "chave recusada" : "sem resposta válida");
  if (e == 1 && ate && data && nd) {
    struct tm m;
    if (localtime_r(&ate, &m)) strftime(data, nd, "%d/%m/%Y", &m);
  }
  pthread_mutex_unlock(&contaMutex);
  pthread_mutex_unlock(&consultaMutex);
  return e == 1;
}

// ---------------------------------------------------------------- resolver

// One round through the keyed services, in FIXED ORDER. `baixarTB` 1 = TorBox enters the "download" mode (manual choice, second round);
// `so` >= 0 limits the round to one service. Returns 1 (url ready), DEBRID_BAIXANDO (who and how much in *qb/*pct), or 0.
// `*fora` receives the mask of the services that answered "fora de cache".
static int volta(const char *infoHash, int fileIdx, char *url, unsigned n,
                 int baixarTB, int so, int *qb, int *pct, int *fora, int *winner) {
  int q;
  const DebridContexto *ctx = contextoDoFio();
  unsigned g = ctx ? ctx->busca : 0;
  url[0] = 0;

  // FIXED ORDER: Real-Debrid, TorBox, Premiumize; the FIRST ONE THAT RESOLVES wins, not the first one that has a key. Whoever has two
  // accounts usually has a main one, and from here there is no way to know which: so the order is always the same (predictable in the
  // log, which is what gets read in a defect report) and each one costs only one cache query when it does not have the content.
  for (q = 0; q < SN; q++) {
    int deu, p = -1;
    if (!contextoVale()) { url[0] = 0; return 0; }
    if (!chaveDoFio(q)[0] || (so >= 0 && q != so)) continue;
    // Refused by the account in this search: it does not even try, it passes to the next service. This is what was missing in record 1541:
    // Premiumize was only asked after each 403 from TorBox, torrent by torrent.
    if (q != SAD) debrid_testar_conta(q, NULL, 0, NULL, 0);
    if (atomic_load(&recusado[q]) || atomic_load(&semPlano[q])) continue;
    url[0] = 0;
    // `qb != NULL` is the MANUAL choice (see debrid_resolver_escolhido): AllDebrid only lets the download go ahead when the person chose the torrent.
    deu = (q == SRD) ? resolverRD(infoHash, fileIdx, url, n, &p)
        : (q == STB) ? resolverTB(infoHash, fileIdx, url, n, baixarTB, &p)
        : (q == SAD) ? resolverAD(infoHash, fileIdx, url, n, qb != NULL, &p)
                     : resolverPM(infoHash, fileIdx, url, n);
    if (!contextoVale()) { url[0] = 0; return 0; }
    if (deu < 0) {
      int zero = 0;
      // only the first thread to see the refusal writes the line, and only if the search is still the same one (see `geracao`)
      pthread_mutex_lock(&chaveTrava);
      int recusou = contextoValeSemTrava(ctx) && atomic_load(&geracao) == g
          && atomic_compare_exchange_strong(&recusado[q], &zero, -deu);
      pthread_mutex_unlock(&chaveTrava);
      if (recusou)
        printf("[debrid] %s: recusa da conta (HTTP %d), fora do resto desta busca\n",
               nomeServ[q], -deu);
      url[0] = 0;
      continue;
    }
    if (deu == FORA) {
      if (fora) *fora |= 1 << q;
      // Real-Debrid has ALREADY STARTED downloading (addMagnet + selectFiles): for the manual choice that is "downloading", with the progress it gave.
      if (q == SRD && qb && *qb < 0) { *qb = SRD; if (pct) *pct = p; }
      url[0] = 0;
      continue;
    }
    if (deu == DEBRID_BAIXANDO) {
      if (qb && *qb < 0) { *qb = q; if (pct) *pct = p; }
      url[0] = 0;
      continue;
    }
    if (deu && url[0]) {
      // THE PATH OF THIS URL IS THE CREDENTIAL: it is the direct link the service returns, and whoever has it downloads using the account of whoever
      // asked. See rede_url_publica in rede.h. It applies to all three: RD's /d/<chave>/, TorBox's signed link and Premiumize's.
      char seg[120];
      printf("[debrid] %s: %s -> %s\n", nomeServ[q], infoHash,
             rede_url_publica(url, seg, sizeof seg));
      if (winner) *winner = q;
      return 1;
    }
    url[0] = 0;
  }
  return qb && *qb >= 0 ? DEBRID_BAIXANDO : 0;
}

int debrid_resolver_servico_cache(int servico, const char *infoHash, int fileIdx,
                                  char *url, unsigned n, int *foraResultado) {
  DebridContexto c;
  int fora = 0, r = 0, abriu;
  if (foraResultado) *foraResultado = 0;
  if (url && n) url[0] = 0;
  if (servico < 0 || servico >= SN || !infoHash || !*infoHash || !url || !n) return 0;
  abriu = contextoAbrir(&c);
  if (debrid_servico_disponivel(servico))
    r = volta(infoHash, fileIdx, url, n, 0, servico, NULL, NULL, &fora, NULL);
  pthread_mutex_lock(&chaveTrava);
  if (!contextoValeSemTrava(contextoDoFio())) { r = 0; fora = 0; url[0] = 0; }
  if (r != 1 && (fora & (1 << servico))) {
    atomic_fetch_add(&foraCache, 1);
    if (foraResultado) *foraResultado = 1;
  }
  pthread_mutex_unlock(&chaveTrava);
  if (abriu) debrid_contexto_sair();
  return r == 1;
}

int debrid_resolver_cache(const char *infoHash, int fileIdx, char *url, unsigned n, int *foraResultado) {
  DebridContexto c;
  int fora = 0, r, abriu;
  if (foraResultado) *foraResultado = 0;
  if (url && n) url[0] = 0;
  if (!infoHash || !*infoHash || !url || n == 0) return 0;
  abriu = contextoAbrir(&c);
  r = volta(infoHash, fileIdx, url, n, 0, -1, NULL, NULL, &fora, NULL);
  pthread_mutex_lock(&chaveTrava);
  if (!contextoValeSemTrava(contextoDoFio())) { r = 0; fora = 0; url[0] = 0; }
  if (r != 1 && fora) atomic_fetch_add(&foraCache, 1);
  pthread_mutex_unlock(&chaveTrava);
  if (foraResultado && r != 1 && fora) {
    int ativos = 0;
    for (int q = 0; q < SN; q++) if (chaveDoFio(q)[0]) ativos |= 1 << q;
    // A negative from one service plus an error/no response from another is still unknown.
    *foraResultado = (fora & ativos) == ativos;
  }
  if (abriu) debrid_contexto_sair();
  return r == 1;
}
int debrid_resolver(const char *infoHash, int fileIdx, char *url, unsigned n) {
  return debrid_resolver_cache(infoHash, fileIdx, url, n, NULL);
}

int debrid_resolver_escolhido(const char *infoHash, int fileIdx, char *url,
                              unsigned n, char *servico, unsigned ns, int *pct) {
  DebridContexto c;
  int fora = 0, qb = -1, p = -1, r, abriu, winner = -1;
  if (servico && ns) servico[0] = 0;
  if (pct) *pct = -1;
  if (url && n) url[0] = 0;
  if (!infoHash || !*infoHash || !url || n == 0) return 0;
  abriu = contextoAbrir(&c);
  printf("[debrid] escolha manual do torrent %s: em cache primeiro, depois baixar\n", infoHash);
  r = volta(infoHash, fileIdx, url, n, 0, -1, &qb, &p, &fora, &winner);
  if (r != 1 && (fora & (1 << STB)) && contextoVale()) {
    int qb2 = -1, p2 = -1;
    r = volta(infoHash, fileIdx, url, n, 1, STB, &qb2, &p2, NULL, &winner);
    if (r == DEBRID_BAIXANDO) { qb = qb2; p = p2; }
  }
  if (!contextoVale()) { r = 0; qb = -1; url[0] = 0; }
  if (r == 1 && servico && ns && winner >= 0 && winner < SN)
    snprintf(servico, ns, "%s", nomeServ[winner]);
  if (r != 1 && qb >= 0) {
    if (servico && ns) snprintf(servico, ns, "%s", nomeServ[qb]);
    if (pct) *pct = p;
    r = DEBRID_BAIXANDO;
  }
  if (abriu) debrid_contexto_sair();
  return r == 1 || r == DEBRID_BAIXANDO ? r : 0;
}

// ---------------------------------------------------------------- TorBox: files of one source
//
// THE FILE LIST OF A SOURCE (partes.h, owner 16/10/2026): the addon sends ONE link per title, and a film cut into 4 episodes
// inside the same torrent only appeared with part 1. These four calls read the item in the person's TorBox account and ask for
// the link of any of its files.
//
// THEY DO NOT DEPEND ON THE SEARCH IN PROGRESS (contextoVale): the list is requested with the sheet open, and the link of the
// next part in the middle of the film: a new search (the Reload, the background search of Retomar) does not change the account
// or the key. The key is copied under the lock at that moment; logout erases it and the next call goes out "sem chave" (no key).
static int tbChave(char *dst, size_t n) {
  int ok;
  pthread_mutex_lock(&chaveTrava);
  snprintf(dst, n, "%s", chave[STB]);
  ok = dst[0] != 0;
  pthread_mutex_unlock(&chaveTrava);
  return ok;
}

int debrid_tb_disponivel(void) {
  char k[200];
  if (!tbChave(k, sizeof k)) return 0;
  return atomic_load(&semPlano[STB]) ? -1 : 1;
}

char *debrid_tb_mylist(int usenet, int id, int pagina, int fresco, int *st) {
  char url[300], auth[260], k[200];
  const char *cab[2];
  if (st) *st = 0;
  if (!tbChave(k, sizeof k)) return NULL;
  if (id > 0)
    snprintf(url, sizeof url, TB "/%s/mylist?id=%d%s", usenet ? "usenet" : "torrents", id,
             fresco ? "&bypass_cache=true" : "");
  else
    snprintf(url, sizeof url, TB "/%s/mylist?offset=%d&limit=%d%s", usenet ? "usenet" : "torrents",
             pagina * DEBRID_TB_PAGINA, DEBRID_TB_PAGINA, fresco ? "&bypass_cache=true" : "");
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", k);
  cab[0] = auth; cab[1] = NULL;
  return rede_baixar_st(url, 20, cab, st);
}

// The requestdl carries the token IN THE QUERY (see resolverTB): this URL never goes to a log. What comes back in `url` is the
// CDN link (*.tb-cdn.st), which plays directly.
int debrid_tb_link(int usenet, int id, int arquivo, char *url, unsigned n) {
  char u[1200], k[200];
  const char *cab[1];
  char *r; int st = 0, ok;
  if (url && n) url[0] = 0;
  if (!url || n == 0 || id <= 0 || arquivo < 0 || !tbChave(k, sizeof k)) return 0;
  cab[0] = NULL;
  if (usenet)
    snprintf(u, sizeof u, TB "/usenet/requestdl?token=%s&usenet_id=%d&file_id=%d&redirect=false", k, id, arquivo);
  else
    snprintf(u, sizeof u, TB "/torrents/requestdl?token=%s&torrent_id=%d&file_id=%d&redirect=false", k, id, arquivo);
  r = rede_baixar_st(u, 15, cab, &st);
  ok = ok2xx(r, st) && js_texto_raiz(r, "data", url, n) && !strncmp(url, "http", 4);
  if (!ok) {
    // TorBox's own text (no key or URL): "error"/"detail" say whether it was the item that disappeared, the plan, or the server
    // (owner, 16/10, log 19).
    char erro[96] = "", det[160] = "";
    if (r) { js_texto_raiz(r, "error", erro, sizeof erro); js_texto_raiz(r, "detail", det, sizeof det); }
    printf("[partes] TorBox requestdl (%s): HTTP %d%s%s%s%s%s\n", usenet ? "usenet" : "torrent", st,
           r && debrid_eh_sem_plano(st, r) ? " (conta sem plano para a API)" : "",
           erro[0] ? ", error=" : "", erro, det[0] ? ", detail=" : "", det);
    if (url && n) url[0] = 0;
  }
  free(r);
  return ok;
}

int debrid_tb_adicionar(const char *hash) {
  char h[80], magnet[300], k[200];
  char *r; int st = 0, tid;
  if (!hash || !*hash || !tbChave(k, sizeof k)) return -1;
  hashMin(h, sizeof h, hash);
  snprintf(magnet, sizeof magnet, "magnet:?xt=urn:btih:%s", h);
  r = tbCriarCom(k, magnet, 1, &st);
  tid = ok2xx(r, st) ? (int)js_num(r, NULL, "torrent_id", -1) : -1;
  if (tid < 0) {
    char erro[96] = "", det[160] = "";
    if (r) { js_texto_raiz(r, "error", erro, sizeof erro); js_texto_raiz(r, "detail", det, sizeof det); }
    printf("[partes] TorBox createtorrent (so em cache): HTTP %d%s%s%s%s\n", st,
           erro[0] ? ", error=" : "", erro, det[0] ? ", detail=" : "", det);
  }
  free(r);
  return tid;
}

// AIRLOCK (api.torbox.app/openapi.json, EditTorrent/EditUsenetDownload): the item stays out of the 30-day purge without download.
// It is the same edit PUT of both types, with `airlocked` and only the id: name/tags/hashes stay as they are (absent fields, not null).
// Quota per plan (Free 0 GB): when it is exceeded, TorBox refuses and its sentence goes into `detalhe`.
int debrid_tb_airlock(int usenet, int item, int ligar, char *detalhe, unsigned n) {
  char url[300], auth[260], corpo[96], k[200], ok_[16];
  const char *cab[2];
  char *r; int st = 0, ok;
  if (detalhe && n) detalhe[0] = 0;
  if (item <= 0 || !tbChave(k, sizeof k)) return 0;
  snprintf(url, sizeof url, TB "/%s", usenet ? "usenet/editusenetdownload" : "torrents/edittorrent");
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", k);
  cab[0] = auth; cab[1] = NULL;
  snprintf(corpo, sizeof corpo, "{\"%s\":%d,\"airlocked\":%s}",
           usenet ? "usenet_download_id" : "torrent_id", item, ligar ? "true" : "false");
  r = rede_colocar_st(url, 15, cab, corpo, &st);
  // `success` false with a 2xx is also a refusal: TorBox answers several account errors this way.
  ok = ok2xx(r, st) && !(js_bruto(r, NULL, "success", ok_, sizeof ok_) && strncmp(ok_, "true", 4));
  if (!ok) {
    char erro[96] = "", det[160] = "";
    if (r) { js_texto_raiz(r, "error", erro, sizeof erro); js_texto_raiz(r, "detail", det, sizeof det); }
    printf("[partes] TorBox airlock %s (%s): HTTP %d%s%s%s%s\n", ligar ? "on" : "off",
           usenet ? "usenet" : "torrent", st, erro[0] ? ", error=" : "", erro, det[0] ? ", detail=" : "", det);
    if (detalhe && n) snprintf(detalhe, n, "%s", det[0] ? det : erro);
  } else {
    printf("[partes] TorBox airlock %s (%s): ok\n", ligar ? "on" : "off", usenet ? "usenet" : "torrent");
  }
  fflush(stdout);
  free(r);
  return ok;
}
