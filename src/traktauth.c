#include "traktauth.h"
#include "perfisessao.h"
#include "idioma.h"
#include "nuvem.h"
#include "dados.h"
#include "rede.h"
#include "trakt.h"
#include "sync.h"
#include "sessao.h"
#include "descoberta.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "credfio.h"
#include <time.h>

// THE LINK IS PER PROFILE: trakt-p<N>.txt and trakt-fluxo-p<N>.txt.
//
// Until now there was ONE trakt.txt per device, and profile 2 of an account used the Trakt of profile 1: watchlist,
// "continue watching", history, everything. Report from the owner on the C9 (account with 2 profiles): "profile 2
// shows the same Trakt as 1", with "[trakt] vinculo desta TV mantido" (this TV's link kept) in the log right after
// the switch. The official app keeps the provider credentials per profile (sync_pull_provider_credentials takes
// p_profile_id), and this file now says the same.
//
// MIGRATION OF THE OLD trakt.txt: it belongs to PROFILE 1, and only to it. Before profiles the app always synced
// profile 1 (perfis.h), so whoever linked Trakt on this TV linked profile 1. It is RENAMED to trakt-p1.txt on the first
// read (see migrarLegado) and is NOT copied to any other profile: copying it would recreate exactly the leak this
// separation exists to close. If profile 1 already has its own file, the old one is stale and is only deleted. The
// same goes for the pending request (trakt-fluxo.txt).
#define TRA_ARQ_LEGADO   "trakt.txt"
#define TRA_FLUXO_LEGADO "trakt-fluxo.txt"
#define TRA_ARQ_FMT      "trakt-p%d.txt"
#define TRA_FLUXO_FMT    "trakt-fluxo-p%d.txt"
// How many profiles the logout sweeps. Same ceiling as fontepref/buscasrec (twice CONTA_PERFIL_MAX): dados_apagar on a
// file that does not exist costs nothing.
#define TRA_PERFIS 16
// Casa (2026-12-13): Trakt moved every /oauth/ path to its own host (developer.trakt.tv, authentication guide).
#define TRA_BASE "https://auth.trakt.tv"
// Casa (2026-12-13): the redirect URI registered in the Trakt application. The device flow never opens it, but the renewal
// has to send the registered one; the old "urn:ietf:wg:oauth:2.0:oob" is not what our application has.
#define TRA_REDIRECT "http://localhost"
// When Trakt does not send `interval`, 5 s is what its documentation suggests.
#define TRA_POLL_PADRAO 5000u

static TraEstado estado = TRA_PARADO;
static char deviceCode[128];
static char userCode[32];
static char url[160];
static char erro[200];
static char token[300], refresh[300];
// 1 when the load found the access token expired on paper but with a valid refresh: the renewal goes out in the first
// step, without waiting for the first 401 and without spending the discovery cycle's calls on a dead credential.
static int renovacaoPend, desconectado;
static unsigned pollMs = TRA_POLL_PADRAO;
static unsigned proximoPoll, comecouMs, limiteMs;
static unsigned esperaMs, retomarEm, recuoMs = TRA_POLL_PADRAO;
static int esperaArmada;
static unsigned pollsPendentes;
// Deadline in WALL-CLOCK time, not ticks: the request has to survive an app restart, and SDL_GetTicks resets with the process.
static long expiraEm;

static pthread_t fio;
static int fioVivo, fioPronto;

// WHOSE THE STATE ABOVE IS. `perfil` chooses the files; `geracao` goes up at each profile switch. A thread that left before
// the switch (code poll, renewal) comes back with the answer of the PREVIOUS profile: publishing it to the variables here
// would hand profile 1's token to profile 2, the same leak, only through a race. The thread carries the generation and the
// profile from when it left, compares under the lock and, if it changed, writes the result to the file of ITS profile without
// touching the live state. Write rather than discard, because the renewal ROTATES the refresh: throwing the answer away would
// kill the link of the previous profile.
static int perfil = 1;
static unsigned geracao;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
// Copied on the main thread by soltar(), before pthread_create: the thread does not read the live `refresh`/`deviceCode`,
// which the profile switch zeroes.
static unsigned gerFio;
static int perfilFio;
static char refreshFio[300], deviceCodeFio[128];
// 1 when the thread has just obtained the token and the main loop has not applied it yet. Applying it inside the thread would
// touch trakt.c while the UI reads from it.
static int tokenNovo;
static long criadoEm, expiraSeg;   // of the token: the web requires both on the account
static int  pushGeracaoAtual, pushGeracao; // generation of the token (on each link) and that of the push in the air
static int  pushPendente;          // the account does not have this token yet (push failed or never went out)

// The per-profile files belong to the Nuvio account that started the flow. A response may survive a profile switch, but never a
// logout/login. The local copy does not renew the JWT nor make network calls on the main thread.
extern int sessao_identidade_local_copiar(char *, size_t, char *, size_t) NV_PERFIL_OPCIONAL;
extern const char *sessao_usuario(void) NV_PERFIL_OPCIONAL;
static char usuarioFio[80], usuarioEstado[80];
static void usuarioCopiar(char dst[80]) {
  char jwt[3000];
  dst[0] = 0;
  if (sessao_identidade_local_copiar) {
    sessao_identidade_local_copiar(dst, 80, jwt, sizeof jwt);
    memset(jwt, 0, sizeof jwt);
  } else if (sessao_usuario) snprintf(dst, 80, "%s", sessao_usuario());
}
static int mesmaConta(const char *usuario) {
  char atual[80];
  usuarioCopiar(atual);
  return !strcmp(usuario, atual);
}

// The worker records a delay; the frame loop starts it after the response.
static void esperar429(int segundos) {
  unsigned ms = segundos > 0 ? (unsigned)(segundos > 2147483 ? 2147483 : segundos) * 1000u : 0;
  if (recuoMs < pollMs) recuoMs = pollMs;
  if (recuoMs < 60000u) recuoMs *= 2;
  if (recuoMs > 60000u) recuoMs = 60000u;
  esperaMs = ms > recuoMs ? ms : recuoMs;
  if (estado == TRA_AGUARDANDO && expiraEm) {
    long restante = expiraEm - (long)time(NULL);
    unsigned teto = restante > 0 ? (unsigned)restante * 1000u : 1u;
    if (esperaMs > teto) esperaMs = teto;
  }
  printf("[trakt] HTTP 429; espera %u ms\n", esperaMs);
  fflush(stdout);
}

static char *postar(const char *caminho, const char *corpo, int *status, int *retry) {
  char completo[300];
  const char *cab[2];
  snprintf(completo, sizeof completo, "%s%s", TRA_BASE, caminho);
  // Trakt requires the API version header; without it, it answers 412.
  cab[0] = "trakt-api-version: 2";
  cab[1] = NULL;
  return rede_postar_st_retry(completo, 20, cab, corpo, status, retry);
}

// ---------------------------------------------------------------- disco

// THE PENDING REQUEST goes to disk. Without this, the device code lived only in memory: it was enough for the app to restart, or
// for the deploy itself, for the authorisation done on the phone to have nobody asking for it any more. That is exactly what
// happened: the owner authorised and the app "did not update", because the instance that had requested the code no longer
// existed. The web app keeps the same state (TraktAuthStore.saveDeviceFlow).
// THE NAME COMES BACK BY VALUE, not from a static buffer: the poll and renewal threads build the file name of THEIR profile while
// the main loop builds that of the new profile. A shared buffer could swap one for the other in the middle, writing profile 1's
// token into trakt-p2.txt, which is the whole defect.
typedef struct { char s[40]; } TraNome;
static TraNome arqToken(int p) {
  TraNome n;
  snprintf(n.s, sizeof n.s, TRA_ARQ_FMT, p);
  return n;
}
static TraNome arqFluxo(int p) {
  TraNome n;
  snprintf(n.s, sizeof n.s, TRA_FLUXO_FMT, p);
  return n;
}

static void gravarFluxo(void) {
  char buf[600];
  snprintf(buf, sizeof buf, "%s\t%s\t%s\t%ld\n", deviceCode, userCode, url, expiraEm);
  dados_gravar(arqFluxo(perfil).s, buf);
}

static void esquecerFluxo(void) {
  deviceCode[0] = userCode[0] = 0;
  expiraEm = 0;
  dados_apagar(arqFluxo(perfil).s);
}

// An old file becomes profile 1's (see the note at the top). Idempotent: without the old file it does nothing, and it runs on every load.
static void migrarUm(const char *legado, const char *novo) {
  char *b = dados_ler(legado), *ja;
  char alvo[40];
  if (!b) return;
  snprintf(alvo, sizeof alvo, "%s", novo);   // `novo` e temporario de arq*()
  ja = dados_ler(alvo);
  if (ja) {
    free(ja);
    dados_apagar(legado);
    printf("[trakt] %s antigo descartado: o perfil 1 ja tem %s\n", legado, alvo);
  } else if (dados_gravar(alvo, b)) {
    dados_apagar(legado);
    printf("[trakt] %s migrado para %s (so o perfil 1)\n", legado, alvo);
  }
  fflush(stdout);
  free(b);
}
static void migrarLegado(void) {
  migrarUm(TRA_ARQ_LEGADO, arqToken(1).s);
  migrarUm(TRA_FLUXO_LEGADO, arqFluxo(1).s);
}

static void gravarLinha(int p, const char *tk, const char *rf, long criado,
                        long expira, int pendente) {
  char buf[800];
  // Same format as the art/trakt.txt of before ("token<TAB>clientId"), so the file stays readable by anyone who knew the old one.
  // The difference is the PLACE: here it is the install folder, not the package.
  // Columns 3-6 (refresh, created_at, expires_in, pending) are new: without the stored refresh the token cannot be sent to the
  // account again after a restart, and a failed push was lost for good.
  snprintf(buf, sizeof buf, "%s\t%s\t%s\t%ld\t%ld\t%d\n", tk, nuvem_trakt_cliente(),
           rf, criado, expira, pendente);
  dados_gravar(arqToken(p).s, buf);
}

static void gravar(void) {
  gravarLinha(perfil, token, refresh, criadoEm, expiraSeg, pushPendente);
}

// Zeroes what belongs to the profile in memory. Does NOT delete the file nor touch trakt.c.
static void zerarEstado(void) {
  token[0] = refresh[0] = url[0] = erro[0] = 0;
  deviceCode[0] = userCode[0] = 0;
  expiraEm = 0;
  criadoEm = expiraSeg = 0;
  pushPendente = 0;
  renovacaoPend = desconectado = 0;
  tokenNovo = 0;
  comecouMs = 0;
  pollMs = recuoMs = TRA_POLL_PADRAO;
  esperaMs = retomarEm = proximoPoll = 0;
  esperaArmada = 0;
  estado = TRA_PARADO;
}

int traktauth_carregar(void) {
  char *b;
  char *col[6] = { NULL, NULL, NULL, NULL, NULL, NULL };
  usuarioCopiar(usuarioEstado);
  migrarLegado();
  b = dados_ler(arqToken(perfil).s);
  if (!b) goto fluxo;
  if (!strcmp(b, "!")) { desconectado = 1; free(b); return 0; }
  { char *fim = b + strlen(b);
    while (fim > b && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0; }
  { int i; col[0] = b;
    for (i = 1; i < 6 && col[i - 1]; i++) { col[i] = strchr(col[i - 1], '\t'); if (col[i]) *col[i]++ = 0; } }
  if (col[2]) snprintf(refresh, sizeof refresh, "%s", col[2]);
  criadoEm  = col[3] ? atol(col[3]) : 0;
  expiraSeg = col[4] ? atol(col[4]) : 0;
  // An old file (2 columns) does not say whether the account received it: it is assumed not, and it tries once. The server answers,
  // and the answer stays in the log.
  pushPendente = col[5] ? atoi(col[5]) : 1;
  if (b[0]) {
    snprintf(token, sizeof token, "%s", b);
    // Expired on paper: created_at + expires_in have already passed. Setting this token would make each call of the first discovery
    // cycle go to the network and come back 401: seconds per call, in the pool the rest of the home also uses. With the refresh in
    // hand, the renewal resolves first; the step applies the new token and orders the rows to be rebuilt.
    if (refresh[0] && criadoEm > 0 && expiraSeg > 0 &&
        (long)time(NULL) >= criadoEm + expiraSeg - 300) {
      renovacaoPend = 1;
      printf("[trakt] token vencido no arquivo — renovando antes do 401\n");
    } else {
      trakt_definir(token, nuvem_trakt_cliente());
    }
    estado = TRA_LIGADO;
  }
  free(b);
  if (token[0]) return 1;

fluxo:
  // No token, but there may be a request in progress from before the restart.
  { char *f = dados_ler(arqFluxo(perfil).s);
    if (f) {
      char *c[4] = { f, NULL, NULL, NULL };
      int i;
      for (i = 1; i < 4 && c[i - 1]; i++) {
        c[i] = strchr(c[i - 1], '\t');
        if (c[i]) *c[i]++ = 0;
      }
      { char *fim = f + strlen(f);
        while (fim > f && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0; }
      if (c[3]) {
        long agora = (long)time(NULL);
        long ate = atol(c[3]);
        if (ate > agora + 5) {
          snprintf(deviceCode, sizeof deviceCode, "%s", c[0]);
          snprintf(userCode, sizeof userCode, "%s", c[1]);
          snprintf(url, sizeof url, "%s", c[2]);
          expiraEm = ate;
          estado = TRA_AGUARDANDO;
          printf("[trakt] retomando o pedido pendente (%lds restantes)\n", ate - agora);
        } else {
          dados_apagar(arqFluxo(perfil).s);
        }
      }
      free(f);
    } }
  return 0;
}

int traktauth_carregar_perfil(int p) {
  pthread_mutex_lock(&trava);
  perfil = p > 0 ? p : 1;
  geracao++;
  zerarEstado();
  pthread_mutex_unlock(&trava);
  return traktauth_carregar();
}

int traktauth_trocar_perfil(int p) {
  int antes;
  if (p <= 0) p = 1;
  if (p == perfil) return 0;
  antes = trakt_ativo() || token[0];
  // The credential IN USE goes out whole, whether it comes from this file or from the account (sync.c, temTraktRem): trakt_esquecer
  // zeroes the token of trakt.c and the tables of the last read. What the new profile has arrives by traktauth_carregar (local link)
  // or by the next sync cycle (its account credential).
  trakt_esquecer();
  traktauth_carregar_perfil(p);
  printf("[trakt] perfil %d: %s\n", perfil,
         token[0] ? "vinculo deste perfil carregado" : "sem vinculo neste perfil");
  fflush(stdout);
  return antes || trakt_ativo() || token[0];
}

int traktauth_perfil(void) { return perfil; }

int traktauth_desconectado(void) { return desconectado; }

void traktauth_desconectar(void) {
  pthread_mutex_lock(&trava);
  geracao++;
  pushGeracaoAtual++;
  zerarEstado();
  desconectado = 1;
  dados_gravar(arqToken(perfil).s, "!"); // Persist local opt-out from account sync.
  dados_apagar(arqFluxo(perfil).s);
  pthread_mutex_unlock(&trava);
  trakt_esquecer();
}

void traktauth_esquecer(void) {
  int p;
  pthread_mutex_lock(&trava);
  geracao++;
  zerarEstado();
  // LOGOUT: the link of ALL profiles goes, and the old file too. The next one to sign in starts at profile 1 of their account
  // (perfis_esquecer), and a trakt-p1.txt left behind would be the Trakt of whoever signed out.
  for (p = 0; p <= TRA_PERFIS; p++) {
    dados_apagar(arqToken(p).s);
    dados_apagar(arqFluxo(p).s);
  }
  dados_apagar(TRA_ARQ_LEGADO);
  dados_apagar(TRA_FLUXO_LEGADO);
  perfil = 1;
  pthread_mutex_unlock(&trava);
}

// 1 when the thread still speaks for the profile in force. Call with the lock held.
static int fioAtual(void) { return gerFio == geracao; }
static int fioDesconectado(void) {
  char *b = dados_ler(arqToken(perfilFio).s);
  int saiu = !fioAtual() && b && !strcmp(b, "!");
  free(b);
  return saiu;
}

// ---------------------------------------------------------------- fluxo

static void *fioPedir(void *u) {
  Jsw w;
  char *r;
  int st = 0, retry = 0;
  char dc[128] = "", uc[32] = "", vu[160] = "";
  unsigned novoPoll = 0, novoLimite = 600000u;
  (void)u;

  // Casa (2026-12-13): the client id is enough. Trakt made client_secret optional, and a public APK must not carry one.
  if (!nuvem_trakt_cliente()[0]) {
    // A COMPILE-TIME case, not the user's: the package went out without the application keys. Saying so stops the person from trying
    // again forever.
    pthread_mutex_lock(&trava);
    if (fioAtual() && mesmaConta(usuarioFio)) {
      snprintf(erro, sizeof erro, "pacote sem as chaves do Trakt");
      printf("[trakt] erro: pacote sem chaves\n"); fflush(stdout);
      estado = TRA_ERRO;
    }
    pthread_mutex_unlock(&trava);
    fioPronto = 1;
    return NULL;
  }

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "client_id", nuvem_trakt_cliente());
  jsw_obj_fim(&w);
  r = postar("/oauth/device/code", jsw_texto_final(&w), &st, &retry);
  jsw_livre(&w);

  if (r && st >= 200 && st < 300) {
    const char *fim = r + strlen(r);
    double intervalo, expira;
    js_texto(r, fim, "device_code", dc, sizeof dc);
    js_texto(r, fim, "user_code", uc, sizeof uc);
    js_texto(r, fim, "verification_url", vu, sizeof vu);
    intervalo = js_num(r, fim, "interval", 0);
    expira = js_num(r, fim, "expires_in", 0);
    if (intervalo >= 1.0 && intervalo <= 60.0) novoPoll = (unsigned)(intervalo * 1000.0);
    if (expira > 30.0 && expira < 3600.0) novoLimite = (unsigned)(expira * 1000.0);
  }
  printf("[trakt] pedido de codigo HTTP %d; intervalo %u ms; validade %u ms\n",
         st, novoPoll ? novoPoll : TRA_POLL_PADRAO, novoLimite);
  fflush(stdout);
  pthread_mutex_lock(&trava);
  // Request from a profile that is no longer on screen: the code is not shown to anyone, so there is nothing to store.
  if (!fioAtual() || !mesmaConta(usuarioFio)) {
    pthread_mutex_unlock(&trava);
    free(r);
    fioPronto = 1;
    return NULL;
  }
  erro[0] = 0;
  snprintf(deviceCode, sizeof deviceCode, "%s", dc);
  snprintf(userCode, sizeof userCode, "%s", uc);
  snprintf(url, sizeof url, "%s", vu);
  if (novoPoll) pollMs = novoPoll;
  limiteMs = novoLimite;
  if (!deviceCode[0] || !userCode[0]) {
    if (st == 429) { esperar429(retry); estado = TRA_PEDINDO; }
    else {
      snprintf(erro, sizeof erro, i18n("nao consegui pedir o codigo ao Trakt (HTTP %d)"), st);
      printf("[trakt] erro ao pedir codigo HTTP %d\n", st); fflush(stdout);
      estado = TRA_ERRO;
    }
  } else {
    if (!url[0]) snprintf(url, sizeof url, "https://auth.trakt.tv/activate");
    expiraEm = (long)time(NULL) + (long)(limiteMs / 1000u);
    gravarFluxo();
    estado = TRA_AGUARDANDO;
  }
  pthread_mutex_unlock(&trava);
  free(r);
  fioPronto = 1;
  return NULL;
}

static void *fioPoll(void *u) {
  Jsw w;
  char *r;
  int st = 0, retry = 0;
  (void)u;

  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "code", deviceCodeFio);
  jsw_cs(&w, "client_id", nuvem_trakt_cliente());
  if (nuvem_trakt_segredo()[0]) jsw_cs(&w, "client_secret", nuvem_trakt_segredo());
  jsw_obj_fim(&w);
  r = postar("/oauth/device/token", jsw_texto_final(&w), &st, &retry);
  jsw_livre(&w);

  pthread_mutex_lock(&trava);
  if (!mesmaConta(usuarioFio)) {
    pthread_mutex_unlock(&trava);
    free(r);
    fioPronto = 1;
    return NULL;
  }
  if (fioDesconectado()) {
    pthread_mutex_unlock(&trava); free(r); fioPronto = 1; return NULL;
  }
  if (!fioAtual()) {
    // The profile changed while the poll was in the air. Authorised: the link belongs to the profile that asked for the code, and goes
    // to THAT profile's file; the profile in force sees nothing. Any other answer is simply discarded.
    char t[300], rf[300] = "";
    if (r && st >= 200 && st < 300 &&
        js_texto(r, r + strlen(r), "access_token", t, sizeof t)) {
      js_texto(r, r + strlen(r), "refresh_token", rf, sizeof rf);
      gravarLinha(perfilFio, t, rf,
                  (long)js_num(r, r + strlen(r), "created_at", (double)time(NULL)),
                  (long)js_num(r, r + strlen(r), "expires_in", 86400), 1);
      dados_apagar(arqFluxo(perfilFio).s);
      printf("[trakt] autorizacao do perfil %d chegou depois da troca; guardada no arquivo dele\n",
             perfilFio);
    }
    pthread_mutex_unlock(&trava);
    free(r);
    fioPronto = 1;
    return NULL;
  }
  if (st != 400 || pollsPendentes++ % 10u == 0) {
    printf("[trakt] poll HTTP %d\n", st); fflush(stdout);
  }
  if (r && st >= 200 && st < 300) {
    char t[300];
    if (js_texto(r, r + strlen(r), "access_token", t, sizeof t)) {
      snprintf(token, sizeof token, "%s", t);
      // The refresh goes along to the account: without it, the link dies on the day the access token expires, and the web app would have
      // no way to renew it.
      if (!js_texto(r, r + strlen(r), "refresh_token", refresh, sizeof refresh))
        refresh[0] = 0;
      // The web keeps created_at and expires_in on the account and decides on renewal by them. Without both, the server refuses the row
      // (HTTP 400) and the link stays only on this TV.
      criadoEm  = (long)js_num(r, r + strlen(r), "created_at", (double)time(NULL));
      expiraSeg = (long)js_num(r, r + strlen(r), "expires_in", 86400);
      tokenNovo = 1;
      esquecerFluxo();
      printf("[trakt] autorizado\n"); fflush(stdout);
      estado = TRA_LIGADO;
    } else {
      snprintf(erro, sizeof erro, "o Trakt respondeu sem token");
      estado = TRA_ERRO;
    }
  } else if (st == 400) {
    recuoMs = TRA_POLL_PADRAO;
    /* not authorised yet: keep asking */
  } else if (st == 429) {
    esperar429(retry);
  } else if (st == 409) {
    snprintf(erro, sizeof erro, "este código já foi usado");
    esquecerFluxo();
    estado = TRA_ERRO;
  } else if (st == 410) {
    snprintf(erro, sizeof erro, "o código expirou");
    esquecerFluxo();
    estado = TRA_ERRO;
  } else if (st == 418) {
    snprintf(erro, sizeof erro, "autorizacao negada no Trakt");
    esquecerFluxo();
    estado = TRA_ERRO;
  } else if (st) {
    snprintf(erro, sizeof erro, i18n("falha ao trocar o codigo (HTTP %d)"), st);
    estado = TRA_ERRO;
  }
  if (estado == TRA_ERRO) {
    printf("[trakt] erro no poll HTTP %d: %s\n", st, erro); fflush(stdout);
  }
  pthread_mutex_unlock(&trava);
  free(r);
  fioPronto = 1;
  return NULL;
}

// Sends the token to the ACCOUNT, so the person's other devices inherit the link. The shape of credential_json is that of the web app
// (credentialJsonFromState): access_token, refresh_token, token_type, created_at, expires_in.
static void empurrarParaConta(void) {
  Jsw c;
  if (!token[0] || !sessao_logada() || !mesmaConta(usuarioEstado)) return;
  jsw_iniciar(&c);
  jsw_obj_ini(&c);
  jsw_cs(&c, "access_token", token);
  if (refresh[0]) jsw_cs(&c, "refresh_token", refresh);
  jsw_cs(&c, "token_type", "bearer");
  jsw_ci(&c, "created_at", (int)(criadoEm ? criadoEm : (long)time(NULL)));
  jsw_ci(&c, "expires_in", (int)(expiraSeg > 0 ? expiraSeg : 86400));
  jsw_obj_fim(&c);
  // Off the loop (#203): synchronous network here froze the frame. The result comes back by credfio_resultado, read in traktauth_passo.
  // A 4xx refusal also closes the pending item: this server does not accept "trakt" (400 22023, the same the web sees), and insisting on
  // every cycle would be noise. The link stays valid on this TV, stored on disk.
  if (credfio_iniciar("trakt", jsw_texto_final(&c))) pushGeracao = pushGeracaoAtual;
  jsw_livre(&c);
}

// RENEW WITH THE REFRESH TOKEN. The refresh was always STORED (column 3 of trakt.txt) but never used: an expired access token stayed
// forever, and the screen said "connected" with everything coming back 401. Standard OAuth grant_type; Trakt answers with a NEW refresh
// (rotation), which goes along to the account.
static void *fioRenovar(void *u) {
  Jsw w;
  char *r;
  int st = 0, retry = 0;
  (void)u;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "refresh_token", refreshFio);
  jsw_cs(&w, "client_id", nuvem_trakt_cliente());
  if (nuvem_trakt_segredo()[0]) jsw_cs(&w, "client_secret", nuvem_trakt_segredo());
  jsw_cs(&w, "redirect_uri", TRA_REDIRECT);
  jsw_cs(&w, "grant_type", "refresh_token");
  jsw_obj_fim(&w);
  r = postar("/oauth/token", jsw_texto_final(&w), &st, &retry);
  jsw_livre(&w);

  pthread_mutex_lock(&trava);
  if (!mesmaConta(usuarioFio)) {
    pthread_mutex_unlock(&trava);
    free(r);
    fioPronto = 1;
    return NULL;
  }
  if (fioDesconectado()) {
    pthread_mutex_unlock(&trava); free(r); fioPronto = 1; return NULL;
  }
  if (!fioAtual()) {
    // Renewal of the PREVIOUS profile. The old refresh died in this response, so discarding would kill that profile's link: the new pair goes
    // to its file, with a pending send to the account (it goes out when that profile becomes the active one again).
    char t[300], rf[300] = "";
    if (r && st >= 200 && st < 300 &&
        js_texto(r, r + strlen(r), "access_token", t, sizeof t)) {
      js_texto(r, r + strlen(r), "refresh_token", rf, sizeof rf);
      gravarLinha(perfilFio, t, rf,
                  (long)js_num(r, r + strlen(r), "created_at", (double)time(NULL)),
                  (long)js_num(r, r + strlen(r), "expires_in", 86400), 1);
      printf("[trakt] renovacao do perfil %d chegou depois da troca; guardada no arquivo dele\n",
             perfilFio);
    }
    pthread_mutex_unlock(&trava);
    free(r);
    fioPronto = 1;
    return NULL;
  }
  if (r && st >= 200 && st < 300) {
    char t[300];
    const char *fim = r + strlen(r);
    if (js_texto(r, fim, "access_token", t, sizeof t)) {
      snprintf(token, sizeof token, "%s", t);
      // O refresh ROTACIONA: o velho morre nesta resposta.
      if (!js_texto(r, fim, "refresh_token", refresh, sizeof refresh))
        refresh[0] = 0;
      criadoEm  = (long)js_num(r, fim, "created_at", (double)time(NULL));
      expiraSeg = (long)js_num(r, fim, "expires_in", 86400);
      tokenNovo = 1;
      estado = TRA_LIGADO;
      printf("[trakt] credencial renovada pelo refresh token\n");
    } else {
      snprintf(erro, sizeof erro, "a renovacao veio sem token");
      estado = TRA_INVALIDO; trakt_sessao_morta();
    }
  } else if (st == 429) {
    esperar429(retry);
  } else if (st == 400 || st == 401 || st == 403 || st == 404) {
    // invalid_grant: the refresh died too, so only re-pairing helps.
    snprintf(erro, sizeof erro, "%s",
             i18n("a sessão do Trakt expirou — conecte de novo"));
    estado = TRA_INVALIDO; trakt_sessao_morta();
  }
  // TRANSPORT failure (st==0): the state does not change; traktauth_passo tries again, because a TV without network for a minute is not a dead session.
  pthread_mutex_unlock(&trava);
  free(r);
  fioPronto = 1;
  return NULL;
}

static void soltar(void *(*rotina)(void *)) {
  if (fioVivo) return;
  usuarioCopiar(usuarioFio);
  if (strcmp(usuarioFio, usuarioEstado)) return;
  fioPronto = 0;
  gerFio = geracao;
  perfilFio = perfil;
  snprintf(refreshFio, sizeof refreshFio, "%s", refresh);
  snprintf(deviceCodeFio, sizeof deviceCodeFio, "%s", deviceCode);
  if (pthread_create(&fio, NULL, rotina, NULL) == 0) { pthread_detach(fio); fioVivo = 1; }
  else {
    snprintf(erro, sizeof erro, "sem fio para falar com o Trakt");
    printf("[trakt] erro: sem fio\n"); fflush(stdout);
    estado = TRA_ERRO;
  }
}

void traktauth_comecar(void) {
  if (estado == TRA_PEDINDO || estado == TRA_AGUARDANDO) return;
  usuarioCopiar(usuarioEstado);
  erro[0] = 0;
  comecouMs = 0;
  pollMs = TRA_POLL_PADRAO;
  pollsPendentes = 0;
  estado = TRA_PEDINDO;
  if (!esperaMs && !esperaArmada) soltar(fioPedir);
}

void traktauth_passo(unsigned agoraMs) {
  // Includes tokenNovo and the result of a push that were waiting for the next frame. Logout must not let these paths recreate the deleted file.
  if (!mesmaConta(usuarioEstado)) {
    if (fioVivo && fioPronto) { fioVivo = 0; fioPronto = 0; }
    return;
  }
  { int res;   // result of the credential push that went out on its own thread (#203)
    if (credfio_resultado("trakt", &res) && res != 0 && pushGeracao == pushGeracaoAtual) {
      pushPendente = 0; gravar();
    } }
  if (fioVivo && fioPronto) { fioVivo = 0; fioPronto = 0; }
  if (fioVivo) return;
  if (estado == TRA_AGUARDANDO && expiraEm && (long)time(NULL) >= expiraEm) {
    snprintf(erro, sizeof erro, "o código expirou");
    printf("[trakt] erro: codigo expirou\n"); fflush(stdout);
    esquecerFluxo();
    esperaMs = 0; esperaArmada = 0;
    estado = TRA_ERRO;
    return;
  }
  if (esperaMs) {
    retomarEm = agoraMs + esperaMs;
    esperaMs = 0; esperaArmada = 1;
  }
  if (esperaArmada) {
    if ((int)(agoraMs - retomarEm) < 0) return;
    esperaArmada = 0;
  }
  // REQUESTING with no thread in the air: the request was made while a thread of the previous profile was still answering, and soltar() refused it. It goes out now.
  if (estado == TRA_PEDINDO) { soltar(fioPedir); return; }

  // 401 IN THE SESSION: the network marked the credential as refused. With a stored refresh, it renews: one attempt per minute, because a transport
  // failure does not drop the state. Without a refresh (package credential, or one from the account without it), there is no way forward: the state
  // falls to INVALID and the screen finally tells the truth ("expired", not "connected").
  //
  // The guard is not `estado == TRA_LIGADO`: a token loaded from the package leaves the state at PARADO (stopped) with trakt_ativo() on, and that was
  // precisely the case that showed "connected" with everything failing.
  if (((trakt_recusada() && trakt_ativo()) || renovacaoPend) &&
      estado != TRA_PEDINDO && estado != TRA_AGUARDANDO &&
      estado != TRA_INVALIDO) {
    // ultimaRenovacao==0 means "never tried", not "tried at instant zero": without this case, a 401 in the first minute of the app only renewed after
    // 60 s of uptime, which was the "Trakt takes a long time to appear".
    static unsigned ultimaRenovacao;
    if (refresh[0]) {
      if (!ultimaRenovacao || agoraMs - ultimaRenovacao > 60000u) {
        ultimaRenovacao = agoraMs;
        soltar(fioRenovar);
      }
    } else {
      snprintf(erro, sizeof erro, "%s",
               i18n("a sessão do Trakt expirou — conecte de novo"));
      estado = TRA_INVALIDO; trakt_sessao_morta();
    }
  }

  // A token the account does not have yet (push failed, or came from an old file): one attempt per completed sync cycle, never in a loop.
  { static unsigned ultimaTentativa;
    if (pushPendente && token[0] && estado == TRA_LIGADO && sync_estado() == SYNC_PRONTO
        && agoraMs - ultimaTentativa > 60000u) { ultimaTentativa = agoraMs; empurrarParaConta(); } }

  // Apply the token on the MAIN LOOP, never on the thread: trakt.c is read by the UI.
  if (tokenNovo) {
    tokenNovo = 0;
    desconectado = 0;
    renovacaoPend = 0;
    trakt_definir(token, nuvem_trakt_cliente());
    pushPendente = 1;
    pushGeracaoAtual++;
    empurrarParaConta();
    gravar();
    // The catalogue was built WITHOUT Trakt: continue watching, "entre amigos" (among friends) and its lists do not exist in the rows on screen.
    // Without this rebuild, linking only had a visible effect at the next startup.
    desc_repetir();
    printf("[trakt] vinculado nesta TV (perfil %d)\n", perfil);
    fflush(stdout);
  }

  if (estado != TRA_AGUARDANDO) return;
  if (!comecouMs) comecouMs = agoraMs;
  if (agoraMs >= proximoPoll) {
    proximoPoll = agoraMs + pollMs;
    soltar(fioPoll);
  }
}

void traktauth_cancelar(void) {
  if (estado == TRA_PEDINDO || estado == TRA_AGUARDANDO || estado == TRA_ERRO)
    estado = token[0] ? TRA_LIGADO : TRA_PARADO;
}

TraEstado   traktauth_estado(void) { return estado; }
const char *traktauth_codigo(void) { return userCode; }
const char *traktauth_url(void)    { return url; }
int traktauth_aguardando(void) { return esperaMs || esperaArmada; }
const char *traktauth_erro(void)   { return traktauth_aguardando() ? i18n("Trakt limitou os pedidos; tentando de novo…") : erro; }
