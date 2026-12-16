#include "simklauth.h"
#include "perfisessao.h"
#include "idioma.h"
#include "nuvem.h"
#include "dados.h"
#include "rede.h"
#include "sync.h"
#include "sessao.h"
#include "js.h"
#include "jsw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "credfio.h"
#include "simkl.h"
#include <time.h>

// THE LINK IS PER PROFILE (simkl-p<N>.txt), for the same reason and with the same migration as Trakt
// (see the top of traktauth.c): the old simkl.txt belongs to profile 1 (before profiles the app only
// synced 1), and it is RENAMED to simkl-p1.txt, never copied to another profile.
#define SMK_ARQ_LEGADO "simkl.txt"
#define SMK_ARQ_FMT    "simkl-p%d.txt"
#define SMK_PERFIS     16   // o logout varre p0..16, como fontepref/traktauth
#define SMK_BASE "https://api.simkl.com"
// The device request returns `interval` (5 s in practice); without it, 5 s. Never poll
// faster than that: Simkl answers "slow_down".
#define SMK_POLL_MS 5000u
#define SMK_LIMITE_PADRAO_MS 900000u
// Consecutive network/HTTP failures are tolerated before giving up. A Wi-Fi drop or a passing 5xx/429 is
// NOT the refused code.
#define SMK_FALHAS_MAX 8
// Casa (2026-12-14): the V2 access token lasts 7 days; it is renewed when less than this is left (a day, as the
// documentation advises). A failed renewal (network, 5xx) is tried again after SMK_RENOVAR_ESPERA_MS.
#define SMK_MARGEM_S 86400LL
#define SMK_RENOVAR_ESPERA_MS 300000u
#define SMK_EXPIRA_PADRAO 604800.0
// A 401 asks for a renewal; two of them closer than this are one (the token was just renewed).
#define SMK_RENOVAR_MIN_S 60LL

// Casa (2026-12-14): room for the V2 tokens, whose length the documentation does not promise. A value that fills its
// buffer was cut by js_texto, and a cut token must never be saved (it would 401 forever, or unlink on renewal).
#define SMK_TK 1024
#define SMK_DC 600
static int cabeInteiro(const char *s, size_t tam) { return strlen(s) + 1 < tam; }

static SmkEstado estado = SMK_PARADO;
static char userCode[48];
static char url[200];
static char erro[200];
static char token[SMK_TK];
// Casa (2026-12-14): V2 renewal data. refresco[0] == 0 means a V1 token (no renewal, no expiry).
// expira is an epoch in seconds, 0 = unknown. All under `trava`.
static char refresco[SMK_TK];
static long long expira;
static long long ultimaRenovS;
static unsigned proximaRenovMs;
static int renovarJa;     // a 401 asked for a renewal; served by simklauth_passo
static int recusadoJa;    // the renewal was refused for good: the UI thread clears the caches of simkl.c
// device_code: the secret that is polled with. Memory only, never logged, cleared as soon as it is useless.
static char devCode[SMK_DC];
static unsigned long long credGeracao = 1;
static unsigned proximoPoll, comecouMs, limiteMs = SMK_LIMITE_PADRAO_MS, passoMs = SMK_POLL_MS;
static unsigned ultimoAgora;
static int falhasSeguidas;

static pthread_t fio;
static int fioVivo, fioPronto, tokenNovo;

// WHOSE THE STATE ABOVE IS. Same seam as traktauth.c: a profile switch raises `geracao`, and a thread that
// left before it never publishes to the live variables: a PIN authorized after the switch goes to the
// file of the profile that asked for it.
static int perfil = 1;
static unsigned geracao, gerFio;
static int perfilFio;
static char userCodeFio[48];
static char devCodeFio[SMK_DC], refrescoFio[SMK_TK];
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

// The profile can change while the PIN responds; the Nuvio account must not inherit the authorization of
// whoever left. Local capture, with no renewal or network in the UI.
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

// Casa (2026-12-14): POST of a form to the V2 oauth endpoints. The documentation puts client_id (and the grant) in the
// BODY, as application/x-www-form-urlencoded, with a User-Agent that names the app. Never logs the body: it
// carries device_code or refresh_token.
static char *postarForm(const char *caminho, const char *corpo, int *status) {
  char alvo[640], cid[200], nome[120];
  const char *cab[4];
  // The api rules want client_id, app-name and app-version on EVERY request, the oauth ones included.
  nuvem_url_escapar(nuvem_simkl_cliente(), cid, sizeof cid);
  nuvem_url_escapar(nuvem_simkl_app()[0] ? nuvem_simkl_app() : "nuvio", nome, sizeof nome);
  snprintf(alvo, sizeof alvo, "%s%s?client_id=%s&app-name=%s&app-version=%s", SMK_BASE, caminho, cid, nome, NV_VERSAO);
  cab[0] = "Accept: application/json";
  cab[1] = "Content-Type: application/x-www-form-urlencoded";
  cab[2] = SMK_USER_AGENT;
  cab[3] = NULL;
  return rede_postar_st(alvo, 20, cab, corpo, status);
}

// A token goes into a file line and an HTTP header: nothing that could break out of either.
static int tokenSeguro(const char *s) {
  if (!s || !s[0]) return 0;
  for (; *s; s++) if ((unsigned char)*s < 0x21 || (unsigned char)*s > 0x7e) return 0;
  return 1;
}

// ---------------------------------------------------------------- disco

// By value, not in a static buffer: the poll thread builds its profile name while the main loop builds the
// new profile's (see arqToken in traktauth.c).
typedef struct { char s[40]; } SmkNome;
static SmkNome arq(int p) {
  SmkNome n;
  snprintf(n.s, sizeof n.s, SMK_ARQ_FMT, p);
  return n;
}

// Casa (2026-12-14): line 1 = access token; "renova"/"expira" lines only when there is a refresh token (V2).
static void gravarEm(int p, const char *tk, const char *rn, long long ex) {
  char buf[SMK_TK * 2 + 64];
  if (rn && rn[0]) snprintf(buf, sizeof buf, "%s\nrenova %s\nexpira %lld\n", tk, rn, ex);
  else snprintf(buf, sizeof buf, "%s\n", tk);
  dados_gravar(arq(p).s, buf);
  memset(buf, 0, sizeof buf);
}
// Under `trava`.
static void gravar(void) { gravarEm(perfil, token, refresco, expira); }

// Reads a profile file: first line = access token, then "renova X" / "expira N" (any order, unknown lines
// ignored). A one-line file (the old V1 flow) gives only the token. Returns 0 when there is no usable file.
static int lerArquivo(int p, char *ac, size_t acN, char *rn, size_t rnN, long long *ex) {
  char *b = dados_ler(arq(p).s), *l, *prox;
  ac[0] = rn[0] = 0;
  *ex = 0;
  if (!b) return 0;
  for (l = b; l && *l; l = prox) {
    size_t k;
    prox = strchr(l, '\n');
    if (prox) *prox++ = 0;
    k = strlen(l);
    if (k && l[k - 1] == '\r') l[k - 1] = 0;
    if (l == b) snprintf(ac, acN, "%s", l);
    else if (!strncmp(l, "renova ", 7)) snprintf(rn, rnN, "%s", l + 7);
    else if (!strncmp(l, "expira ", 7)) *ex = atoll(l + 7);
  }
  memset(b, 0, strlen(b));
  free(b);
  if (!tokenSeguro(rn)) rn[0] = 0;
  if (!rn[0]) *ex = 0;
  return 1;
}

// simkl.txt antigo -> simkl-p1.txt. Idempotente; ver a nota no topo.
static void migrarLegado(void) {
  char *b = dados_ler(SMK_ARQ_LEGADO), *ja;
  if (!b) return;
  ja = dados_ler(arq(1).s);
  if (ja) { free(ja); dados_apagar(SMK_ARQ_LEGADO); }
  else if (dados_gravar(arq(1).s, b)) {
    dados_apagar(SMK_ARQ_LEGADO);
    printf("[simkl] simkl.txt migrado para simkl-p1.txt (so o perfil 1)\n");
    fflush(stdout);
  }
  free(b);
}

int simklauth_carregar(void) {
  char ac[SMK_TK], rn[SMK_TK];
  long long ex;
  int ligado;
  usuarioCopiar(usuarioEstado);
  migrarLegado();
  if (!lerArquivo(perfil, ac, sizeof ac, rn, sizeof rn, &ex)) return 0;
  pthread_mutex_lock(&trava);
  if (ac[0] && strcmp(ac, "!")) {
    // Casa (2026-12-14): a different access token with the SAME refresh token is a renewal, not another account.
    if (strcmp(token, ac)) credGeracao++;
    snprintf(token, sizeof token, "%s", ac);
    snprintf(refresco, sizeof refresco, "%s", rn);
    expira = ex;
    estado = SMK_LIGADO;
  }
  ligado = token[0] != 0;
  pthread_mutex_unlock(&trava);
  memset(ac, 0, sizeof ac);
  memset(rn, 0, sizeof rn);
  return ligado;
}

// Casa (2026-12-14): the renewal rewrites `token` from another thread, so the pointer handed out is a snapshot
// taken under the lock, from a small ring (no _Thread_local: the Tizen 4 build cannot use it). A reader never sees
// a half-written token; the slot is only reused after SMK_TOKEN_ANEL more calls.
#define SMK_TOKEN_ANEL 8
const char *simklauth_token(void) {
  static char anel[SMK_TOKEN_ANEL][SMK_TK];
  static unsigned prox;
  char *dst;
  pthread_mutex_lock(&trava);
  dst = anel[prox++ % SMK_TOKEN_ANEL];
  snprintf(dst, sizeof anel[0], "%s", token);
  pthread_mutex_unlock(&trava);
  return dst;
}

unsigned long long simklauth_credencial_copiar(char *dst, size_t tam) {
  unsigned long long g;
  pthread_mutex_lock(&trava);
  if (dst && tam) snprintf(dst, tam, "%s", token);
  g = credGeracao;
  pthread_mutex_unlock(&trava);
  return g;
}

static void zerarEstado(void) {
  credGeracao++;
  token[0] = userCode[0] = url[0] = erro[0] = 0;
  memset(refresco, 0, sizeof refresco);
  memset(devCode, 0, sizeof devCode);
  expira = 0;
  renovarJa = 0;
  tokenNovo = 0;
  comecouMs = 0;
  falhasSeguidas = 0;
  estado = SMK_PARADO;
}

int simklauth_carregar_perfil(int p) {
  pthread_mutex_lock(&trava);
  perfil = p > 0 ? p : 1;
  geracao++;
  zerarEstado();
  pthread_mutex_unlock(&trava);
  return simklauth_carregar();
}

// Casa (2026-12-16): simkl.c keys its watched-history cache by profile.
int simklauth_perfil_atual(void) {
  int p;
  pthread_mutex_lock(&trava); p = perfil; pthread_mutex_unlock(&trava);
  return p;
}

int simklauth_trocar_perfil(int p) {
  int antes;
  if (p <= 0) p = 1;
  if (p == perfil) return 0;
  antes = token[0] != 0;
  simklauth_carregar_perfil(p);
  printf("[simkl] perfil %d: %s\n", perfil,
         token[0] ? "vinculo deste perfil carregado" : "sem vinculo neste perfil");
  fflush(stdout);
  return antes || token[0];
}

void simklauth_desconectar(void) {
  pthread_mutex_lock(&trava);
  geracao++;
  zerarEstado();
  dados_gravar(arq(perfil).s, "!");
  pthread_mutex_unlock(&trava);
}

void simklauth_esquecer(void) {
  int p;
  pthread_mutex_lock(&trava);
  geracao++;
  zerarEstado();
  // LOGOUT: todos os perfis e o arquivo antigo.
  for (p = 0; p <= SMK_PERFIS; p++) dados_apagar(arq(p).s);
  dados_apagar(SMK_ARQ_LEGADO);
  perfil = 1;
  pthread_mutex_unlock(&trava);
}

// Simkl answered 401 to a request that left with the credential of generation `cred`
// (simklauth_credencial_copiar). It only undoes the link if it is still THAT one: with a profile switch or
// a new link in mid-flight, the 401 is from a token that is no longer here and the current profile's stays.
// Returns 1 when it undid it. (The forget above is the logout, it sweeps everything.)
int simklauth_invalidar_se(unsigned long long cred) {
  int atual;
  pthread_mutex_lock(&trava);
  atual = cred == credGeracao;
  if (atual) {
    geracao++;
    zerarEstado();
    dados_apagar(arq(perfil).s);
  }
  pthread_mutex_unlock(&trava);
  return atual;
}

// ---------------------------------------------------------------- fluxo

// Casa (2026-12-14): the scope that came back with the token. Without media:write every scrobble and "+" fails
// later with a 403, so it is worth one line at link time. Only the scope is logged, never a token.
static void avisarEscopo(const char *r) {
  char esc[120] = "";
  js_texto(r, r + strlen(r), "scope", esc, sizeof esc);
  if (!strstr(esc, "media:write")) {
    printf("[simkl] AVISO: o token veio sem media:write (scope \"%s\"); marcar como visto e o + nao vao funcionar\n", esc);
    fflush(stdout);
  }
}

static void *fioPedir(void *u) {
  char *r, corpo[400], cid[200];
  int st = 0;
  char uc[48] = "", vu[200] = "", vc[200] = "", dc[SMK_DC] = "";
  unsigned novoLimite = 0, novoPasso = 0;
  (void)u;

  if (!nuvem_simkl_cliente()[0]) {
    pthread_mutex_lock(&trava);
    if (gerFio == geracao && mesmaConta(usuarioFio)) {
      snprintf(erro, sizeof erro, "pacote sem a chave do Simkl");
      estado = SMK_ERRO;
    }
    pthread_mutex_unlock(&trava);
    fioPronto = 1;
    return NULL;
  }

  // Casa (2026-12-14): POST /oauth2/device (V2). The scope is spelled out: omitting it gives read-only.
  nuvem_url_escapar(nuvem_simkl_cliente(), cid, sizeof cid);
  snprintf(corpo, sizeof corpo, "client_id=%s&scope=media%%3Aread%%20media%%3Awrite", cid);
  r = postarForm("/oauth2/device", corpo, &st);
  if (r && st >= 200 && st < 300) {
    const char *fim = r + strlen(r);
    double expira_s;
    js_texto(r, fim, "user_code", uc, sizeof uc);
    js_texto(r, fim, "device_code", dc, sizeof dc);
    if (!cabeInteiro(dc, sizeof dc)) dc[0] = 0;   // cut: polling with it could never succeed
    js_texto(r, fim, "verification_uri", vu, sizeof vu);
    js_texto(r, fim, "verification_uri_complete", vc, sizeof vc);
    expira_s = js_num(r, fim, "expires_in", 0);
    if (expira_s > 30.0 && expira_s < 3600.0) novoLimite = (unsigned)(expira_s * 1000.0);
    expira_s = js_num(r, fim, "interval", 0);   // reuses the variable
    if (expira_s >= 1.0 && expira_s <= 60.0) novoPasso = (unsigned)(expira_s * 1000.0);
  }
  if (r) { memset(r, 0, strlen(r)); free(r); }   // it held the device_code
  pthread_mutex_lock(&trava);
  // A code requested by a profile that already left the screen: nobody will type it.
  if (gerFio != geracao || !mesmaConta(usuarioFio)) {
    pthread_mutex_unlock(&trava);
    memset(dc, 0, sizeof dc);
    fioPronto = 1;
    return NULL;
  }
  erro[0] = 0;
  snprintf(userCode, sizeof userCode, "%s", uc);
  // The QR carries verification_uri_complete (the code already filled in); without it, the plain page + the code
  // typed by hand, as the screen already shows it.
  snprintf(url, sizeof url, "%s", vc[0] ? vc : vu);
  snprintf(devCode, sizeof devCode, "%s", dc);
  // Each new code brings its own clock; without the field, the default: never the previous code's limit.
  limiteMs = novoLimite ? novoLimite : SMK_LIMITE_PADRAO_MS;
  passoMs = novoPasso ? novoPasso : SMK_POLL_MS;
  falhasSeguidas = 0;
  comecouMs = 0;
  if (!userCode[0] || !devCode[0]) {
    userCode[0] = 0;
    memset(devCode, 0, sizeof devCode);
    snprintf(erro, sizeof erro, i18n("nao consegui pedir o codigo ao Simkl (HTTP %d)"), st);
    estado = SMK_ERRO;
  } else {
    if (!url[0]) snprintf(url, sizeof url, "https://simkl.com/pin");
    estado = SMK_AGUARDANDO;
  }
  pthread_mutex_unlock(&trava);
  memset(dc, 0, sizeof dc);
  fioPronto = 1;
  return NULL;
}

// WHAT A POLL RESPONSE MEANS. Before, any 2xx that was not exactly {"result":"KO"} and had no token became
// "Simkl invalidated this code" at once, and any non-2xx HTTP too: empty body, Cloudflare page, 429 from
// Simkl's own limit, a 5xx: the code was given as refused seconds after appearing. It is only a real end:
// the deadline expiring (simklauth_passo), or Simkl saying it expired or the key is wrong.
// Casa (2026-12-14): V2 answers errors as {"error":"authorization_pending"} with HTTP 400, and invalid_client
// with 401, so the body is read for any status. The V1 shape ({"result":"KO",...}) is still understood.
SmkPoll simklauth_classificar(int st, const char *corpo, char *tk, unsigned tam) {
  char res[16] = "", msg[120] = "", err[40] = "";
  const char *fim;
  if (tk && tam) tk[0] = 0;
  if (st == 429) return SMK_POLL_LENTO;
  if (!corpo) return SMK_POLL_FALHA;
  fim = corpo + strlen(corpo);
  if (st >= 200 && st < 300 && tk && tam && js_texto(corpo, fim, "access_token", tk, tam) && tk[0])
    return SMK_POLL_OK;
  if (js_texto(corpo, fim, "error", err, sizeof err) && err[0]) {
    if (!strcmp(err, "authorization_pending")) return SMK_POLL_ESPERA;
    if (!strcmp(err, "slow_down")) return SMK_POLL_LENTO;
    if (!strcmp(err, "expired_token") || !strcmp(err, "access_denied") ||
        !strcmp(err, "invalid_client") || !strcmp(err, "invalid_grant"))
      return SMK_POLL_NEGADO;
    return SMK_POLL_FALHA;
  }
  if (st < 200 || st >= 300) return SMK_POLL_FALHA;
  js_texto(corpo, fim, "result", res, sizeof res);
  js_texto(corpo, fim, "message", msg, sizeof msg);
  if (!strcmp(res, "KO") || !strcmp(res, "ko")) {
    char m[120];
    unsigned i;
    for (i = 0; i < sizeof m - 1 && msg[i]; i++)
      m[i] = (char)((msg[i] >= 'A' && msg[i] <= 'Z') ? msg[i] + 32 : msg[i]);
    m[i] = 0;
    if (strstr(m, "slow")) return SMK_POLL_LENTO;
    // "Authorization pending" e o caso comum: continuar. So palavras de fim
    // de verdade encerram.
    if (strstr(m, "expire") || strstr(m, "denied") || strstr(m, "reject") ||
        strstr(m, "invalid") || strstr(m, "not found") || strstr(m, "revoked"))
      return SMK_POLL_NEGADO;
    return SMK_POLL_ESPERA;
  }
  // Nem erro nem token (corpo vazio, HTML, JSON estranho): resposta ruim, nao veredito.
  return SMK_POLL_FALHA;
}

// Casa (2026-12-14): reads access/refresh/expiry out of a /oauth2/token answer. 1 = access token present and sane.
static int lerTokens(const char *r, char *ac, size_t acN, char *rn, size_t rnN, long long *ex) {
  const char *fim = r + strlen(r);
  double dur;
  ac[0] = rn[0] = 0;
  if (!js_texto(r, fim, "access_token", ac, acN) || !tokenSeguro(ac) || !cabeInteiro(ac, acN)) {
    if (ac[0]) { printf("[simkl] access token recusado (grande demais ou com caractere invalido)\n"); fflush(stdout); }
    ac[0] = 0;
    return 0;
  }
  js_texto(r, fim, "refresh_token", rn, rnN);
  if (!tokenSeguro(rn) || !cabeInteiro(rn, rnN)) rn[0] = 0;
  dur = js_num(r, fim, "expires_in", SMK_EXPIRA_PADRAO);
  if (dur < 60.0 || dur > 31536000.0) dur = SMK_EXPIRA_PADRAO;
  *ex = (long long)time(NULL) + (long long)dur;
  return 1;
}

static void *fioPoll(void *u) {
  char *r, corpo[SMK_DC * 3 + 400], cid[200], dcEsc[SMK_DC * 3];
  int st = 0;
  (void)u;
  nuvem_url_escapar(nuvem_simkl_cliente(), cid, sizeof cid);
  nuvem_url_escapar(devCodeFio, dcEsc, sizeof dcEsc);
  snprintf(corpo, sizeof corpo,
           "grant_type=urn%%3Aietf%%3Aparams%%3Aoauth%%3Agrant-type%%3Adevice_code&client_id=%s&device_code=%s",
           cid, dcEsc);
  r = postarForm("/oauth2/token", corpo, &st);
  memset(corpo, 0, sizeof corpo);
  memset(dcEsc, 0, sizeof dcEsc);
  pthread_mutex_lock(&trava);
  if (!mesmaConta(usuarioFio)) {
    pthread_mutex_unlock(&trava);
    if (r) { memset(r, 0, strlen(r)); free(r); }
    fioPronto = 1;
    return NULL;
  }
  char *salvo = dados_ler(arq(perfilFio).s);
  int saiu = salvo && !strcmp(salvo, "!");
  free(salvo);
  if (saiu && gerFio != geracao) {
    pthread_mutex_unlock(&trava); if (r) { memset(r, 0, strlen(r)); free(r); } fioPronto = 1; return NULL;
  }
  if (gerFio != geracao) {
    // Authorized after the profile switch: it belongs to the profile that asked for the code.
    char t[SMK_TK], rn[SMK_TK];
    long long ex;
    if (r && st >= 200 && st < 300 && lerTokens(r, t, sizeof t, rn, sizeof rn, &ex)) {
      gravarEm(perfilFio, t, rn, ex);
      printf("[simkl] autorizacao do perfil %d chegou depois da troca; guardada no arquivo dele\n",
             perfilFio);
    }
    memset(t, 0, sizeof t); memset(rn, 0, sizeof rn);
    pthread_mutex_unlock(&trava);
    if (r) { memset(r, 0, strlen(r)); free(r); }
    fioPronto = 1;
    return NULL;
  }
  { char t[SMK_TK], rn[SMK_TK];
    long long ex = 0;
    switch (simklauth_classificar(st, r, t, sizeof t)) {
      case SMK_POLL_OK:
        if (lerTokens(r, t, sizeof t, rn, sizeof rn, &ex)) {
          if (strcmp(token, t)) credGeracao++;
          snprintf(token, sizeof token, "%s", t);
          snprintf(refresco, sizeof refresco, "%s", rn);
          expira = rn[0] ? ex : 0;
          memset(devCode, 0, sizeof devCode);
          ultimaRenovS = (long long)time(NULL);
          tokenNovo = 1;
          estado = SMK_LIGADO;
          falhasSeguidas = 0;
          avisarEscopo(r);
        } else {
          // Authorized, but the token is unusable: the device_code is spent, so waiting longer is pointless.
          memset(devCode, 0, sizeof devCode);
          snprintf(erro, sizeof erro, i18n("falha ao consultar o Simkl (HTTP %d)"), st);
          estado = SMK_ERRO;
        }
        break;
      case SMK_POLL_ESPERA:
        falhasSeguidas = 0;
        break;
      case SMK_POLL_LENTO:
        falhasSeguidas = 0;
        passoMs += 5000u;   // Simkl asked for calm: slows the step (RFC 8628: +5 s)
        if (passoMs > 30000u) passoMs = 30000u;
        break;
      case SMK_POLL_NEGADO:
        snprintf(erro, sizeof erro, "o Simkl invalidou este código");
        memset(devCode, 0, sizeof devCode);
        estado = SMK_ERRO;
        break;
      default:   // SMK_POLL_FALHA: rede, 5xx, corpo ilegivel
        printf("[simkl] poll sem resposta util (HTTP %d, %d seguidas); sigo esperando\n",
               st, falhasSeguidas + 1);
        fflush(stdout);
        // Dead network, timeout, 5xx and a cut-off body (the Shield's slow Wi-Fi) only end at the code's deadline.
        // Giving up earlier only fits a 4xx that repeats (refused key), not a transport failure.
        falhasSeguidas++;
        if (st >= 400 && st < 500 && st != 408 && falhasSeguidas >= SMK_FALHAS_MAX) {
          snprintf(erro, sizeof erro, i18n("falha ao consultar o Simkl (HTTP %d)"), st);
          memset(devCode, 0, sizeof devCode);
          estado = SMK_ERRO;
        }
        break;
    }
    memset(t, 0, sizeof t); memset(rn, 0, sizeof rn);
  }
  pthread_mutex_unlock(&trava);
  if (r) { memset(r, 0, strlen(r)); free(r); }
  fioPronto = 1;
  return NULL;
}

// Casa (2026-12-14): token RENEWAL (grant_type=refresh_token). Runs in the same single worker slot as the
// others (soltar), so it never overlaps a poll, and never on the UI thread. Simkl keeps ONE live access token
// per grant: renewing replaces the old one at once, so this is the only place in the app that renews, and the
// result is saved before anything else. The refresh token is non-rotating (the same one comes back) and its
// 180 days slide on every use.
static void *fioRenovar(void *u) {
  char *r, corpo[SMK_TK * 3 + 400], cid[200], rnEsc[SMK_TK * 3];
  char ac[SMK_TK] = "", rn[SMK_TK] = "";
  long long ex = 0;
  int st = 0, ok = 0, definitivo = 0;
  (void)u;
  nuvem_url_escapar(nuvem_simkl_cliente(), cid, sizeof cid);
  nuvem_url_escapar(refrescoFio, rnEsc, sizeof rnEsc);
  snprintf(corpo, sizeof corpo, "grant_type=refresh_token&client_id=%s&refresh_token=%s", cid, rnEsc);
  r = postarForm("/oauth2/token", corpo, &st);
  memset(corpo, 0, sizeof corpo);
  memset(rnEsc, 0, sizeof rnEsc);
  if (r && st >= 200 && st < 300) ok = lerTokens(r, ac, sizeof ac, rn, sizeof rn, &ex);
  else if (r && (st == 400 || st == 401)) {
    // Only invalid_grant means "this refresh token is dead" (revoked in Simkl, or unused for 180 days). A 401
    // invalid_client or a 400 for another reason says nothing about the token: the link stays.
    char e[40] = "";
    js_texto(r, r + strlen(r), "error", e, sizeof e);
    definitivo = !strcmp(e, "invalid_grant");
  }
  if (r) { memset(r, 0, strlen(r)); free(r); }
  printf("[simkl] renovacao do token -> HTTP %d%s\n", st, ok ? " (ok)" : definitivo ? " (recusada)" : "");
  fflush(stdout);
  if (ok && !rn[0]) snprintf(rn, sizeof rn, "%s", refrescoFio);   // it should repeat it; if not, keep ours

  pthread_mutex_lock(&trava);
  ultimaRenovS = (long long)time(NULL);
  if (gerFio == geracao && mesmaConta(usuarioFio) && !strcmp(refresco, refrescoFio)) {
    if (ok) {
      // Same account, same grant: a new access token only. credGeracao stays, so reads in flight are not discarded.
      snprintf(token, sizeof token, "%s", ac);
      snprintf(refresco, sizeof refresco, "%s", rn);
      expira = ex;
      gravar();
      tokenNovo = 1;   // simklauth_passo also pushes it to the account copy (credfio)
    } else if (definitivo) {
      // Same effect as simklauth_invalidar_se: the profile is unlinked and its file removed.
      geracao++;
      zerarEstado();
      dados_apagar(arq(perfilFio).s);
      recusadoJa = 1;
    }
  } else if (ok) {
    // The profile changed while the request was in the air. The old access token is already dead on the server,
    // so the new pair goes to the file of the profile that owned it (if that file still holds this grant).
    char a2[SMK_TK], r2[SMK_TK];
    long long e2;
    if (lerArquivo(perfilFio, a2, sizeof a2, r2, sizeof r2, &e2) && strcmp(a2, "!") && !strcmp(r2, refrescoFio))
      gravarEm(perfilFio, ac, rn, ex);
    memset(a2, 0, sizeof a2); memset(r2, 0, sizeof r2);
  }
  pthread_mutex_unlock(&trava);
  memset(ac, 0, sizeof ac);
  memset(rn, 0, sizeof rn);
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
  snprintf(userCodeFio, sizeof userCodeFio, "%s", userCode);
  // Casa (2026-12-14): the secrets the worker needs travel in their own copies, taken under the lock.
  pthread_mutex_lock(&trava);
  snprintf(devCodeFio, sizeof devCodeFio, "%s", devCode);
  snprintf(refrescoFio, sizeof refrescoFio, "%s", refresco);
  pthread_mutex_unlock(&trava);
  if (pthread_create(&fio, NULL, rotina, NULL) == 0) { pthread_detach(fio); fioVivo = 1; }
  else { snprintf(erro, sizeof erro, "sem fio para falar com o Simkl"); estado = SMK_ERRO; }
}

void simklauth_comecar(void) {
  if (estado == SMK_PEDINDO || estado == SMK_AGUARDANDO) return;
  usuarioCopiar(usuarioEstado);
  erro[0] = 0;
  comecouMs = 0;
  estado = SMK_PEDINDO;
  soltar(fioPedir);
}

// Casa (2026-12-14): a 401 on a request that left with generation `cred`. With a refresh token the link is kept
// and a renewal is asked for (served by simklauth_passo); without one (V1 token) the caller keeps its old
// behaviour. Asking twice within SMK_RENOVAR_MIN_S counts as once: the token was just renewed.
int simklauth_renovar_apos_401(unsigned long long cred) {
  int tem;
  pthread_mutex_lock(&trava);
  tem = cred == credGeracao && refresco[0];
  if (tem && (long long)time(NULL) - ultimaRenovS >= SMK_RENOVAR_MIN_S) renovarJa = 1;
  pthread_mutex_unlock(&trava);
  return tem;
}

void simklauth_passo(unsigned agoraMs) {
  // tokenNovo may have stayed pending while another push occupied the thread.
  if (!mesmaConta(usuarioEstado)) {
    if (fioVivo && fioPronto) { fioVivo = 0; fioPronto = 0; }
    return;
  }
  { int res; credfio_resultado("simkl", &res); }   // so libera o lugar (#203)
  if (fioVivo && fioPronto) { fioVivo = 0; fioPronto = 0; }
  // Casa (2026-12-14): the renewal was refused for good and unlinked the profile from a worker thread; the caches of
  // simkl.c are cleared here, on the UI thread, as the 401 paths do after simklauth_invalidar_se.
  { int rec;
    pthread_mutex_lock(&trava);
    rec = recusadoJa; recusadoJa = 0;
    pthread_mutex_unlock(&trava);
    if (rec) simkl_esquecer(); }
  if (fioVivo) return;
  // Request made with a thread from the previous profile still in the air: it goes out now.
  if (estado == SMK_PEDINDO) { soltar(fioPedir); return; }

  if (tokenNovo) {
    Jsw c;
    int saiu;
    pthread_mutex_lock(&trava);
    gravar();
    pthread_mutex_unlock(&trava);
    jsw_iniciar(&c);
    jsw_obj_ini(&c);
    { char tk[SMK_TK];
      simklauth_credencial_copiar(tk, sizeof tk);
      jsw_cs(&c, "access_token", tk);
      memset(tk, 0, sizeof tk); }
    jsw_obj_fim(&c);
    // Own thread (#203). If one is already in the air, tokenNovo stays and tries on the next frame.
    saiu = credfio_iniciar("simkl", jsw_texto_final(&c));
    jsw_livre(&c);
    if (saiu) {
      tokenNovo = 0;
      printf("[simkl] vinculado nesta TV\n");
      fflush(stdout);
    }
  }

  // Casa (2026-12-14): renewal check, once per frame and only while linked (not while a new code is awaited: the
  // worker slot is shared). Due when less than SMK_MARGEM_S is left, or when a 401 asked for it.
  if (estado == SMK_LIGADO && agoraMs >= proximaRenovMs) {
    int preciso;
    pthread_mutex_lock(&trava);
    preciso = refresco[0] && (renovarJa || (expira && (long long)time(NULL) >= expira - SMK_MARGEM_S));
    renovarJa = 0;
    pthread_mutex_unlock(&trava);
    if (preciso) {
      proximaRenovMs = agoraMs + SMK_RENOVAR_ESPERA_MS;   // a failed attempt is not repeated every frame
      soltar(fioRenovar);
      return;
    }
  }

  if (estado != SMK_AGUARDANDO) return;
  ultimoAgora = agoraMs;
  if (!comecouMs) { comecouMs = agoraMs ? agoraMs : 1; proximoPoll = 0; }
  if (agoraMs - comecouMs > limiteMs) {
    snprintf(erro, sizeof erro, "o código expirou");
    pthread_mutex_lock(&trava);
    memset(devCode, 0, sizeof devCode);
    pthread_mutex_unlock(&trava);
    estado = SMK_ERRO;
    return;
  }
  if (agoraMs >= proximoPoll) {
    proximoPoll = agoraMs + passoMs;
    soltar(fioPoll);
  }
}

void simklauth_cancelar(void) {
  // Casa (2026-12-14): closing the window also retires the code. Raising `geracao` makes a request still in flight
  // drop its answer (it used to put the screen back in "waiting" and poll until the code expired).
  pthread_mutex_lock(&trava);
  if (estado == SMK_PEDINDO || estado == SMK_AGUARDANDO || estado == SMK_ERRO) {
    geracao++;
    memset(devCode, 0, sizeof devCode);
    estado = token[0] ? SMK_LIGADO : SMK_PARADO;
  }
  pthread_mutex_unlock(&trava);
}

SmkEstado   simklauth_estado(void) { return estado; }
// Seconds left before the code expires (the same clock as the step), or -1 when there is no code waiting.
int simklauth_restante_s(void) {
  unsigned gasto;
  if (estado != SMK_AGUARDANDO || !comecouMs) return -1;
  gasto = ultimoAgora - comecouMs;
  return gasto >= limiteMs ? 0 : (int)((limiteMs - gasto + 999u) / 1000u);
}
const char *simklauth_codigo(void) { return userCode; }
const char *simklauth_url(void)    { return url; }
const char *simklauth_erro(void)   { return erro; }
