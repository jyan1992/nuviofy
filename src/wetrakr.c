// Casa (2026-12-14): see wetrakr.h.
#include "wetrakr.h"
#include "admin.h"   // admin_sha256_hex
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------- pure helpers

int wetrakr_corpo(char *dst, size_t n, const char *id, double pct) {
  char imdb[32];
  size_t d;
  int t = -1, e = 0;
  if (!dst || !n || !id || strncmp(id, "tt", 2)) return 0;
  d = strspn(id + 2, "0123456789");
  if (d < 1 || d + 2 >= sizeof imdb) return 0;
  memcpy(imdb, id, d + 2); imdb[d + 2] = 0;
  if (id[d + 2] && (sscanf(id + d + 2, ":%d:%d", &t, &e) != 2 || t < 0 || e < 1)) return 0;
  // WeTrakr requires a progress and ignores a zero one.
  if (!(pct >= 0.01)) pct = 0.01;
  if (pct > 100) pct = 100;
  if (t < 0) snprintf(dst, n, "{\"progress\":%.2f,\"movie\":{\"ids\":{\"imdb\":\"%s\"}}}", pct, imdb);
  else snprintf(dst, n, "{\"progress\":%.2f,\"show\":{\"ids\":{\"imdb\":\"%s\"}},\"episode\":{\"season\":%d,\"number\":%d}}",
                pct, imdb, t, e);
  return 1;
}

static int hexVal(int c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

int wetrakr_desafio(const char *verificador, char *dst, size_t n) {
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  unsigned char d[33];
  char hex[65];
  size_t i, k = 0;
  if (!verificador || !verificador[0] || !dst || n < 44) return 0;
  admin_sha256_hex((const unsigned char *)verificador, (unsigned long)strlen(verificador), hex);
  for (i = 0; i < 32; i++) {
    int a = hexVal(hex[i * 2]), b = hexVal(hex[i * 2 + 1]);
    if (a < 0 || b < 0) return 0;
    d[i] = (unsigned char)(a * 16 + b);
  }
  d[32] = 0;   // padding byte for the last group; its bits are not emitted
  for (i = 0; i < 30; i += 3) {
    unsigned v = ((unsigned)d[i] << 16) | ((unsigned)d[i + 1] << 8) | d[i + 2];
    dst[k++] = A[(v >> 18) & 63]; dst[k++] = A[(v >> 12) & 63];
    dst[k++] = A[(v >> 6) & 63];  dst[k++] = A[v & 63];
  }
  { unsigned v = ((unsigned)d[30] << 16) | ((unsigned)d[31] << 8);
    dst[k++] = A[(v >> 18) & 63]; dst[k++] = A[(v >> 12) & 63]; dst[k++] = A[(v >> 6) & 63]; }
  dst[k] = 0;
  return 1;
}

int wetrakr_codigo_limpar(const char *bruto, char *dst, size_t n) {
  size_t k = 0;
  if (!bruto || !dst || !n) return 0;
  dst[0] = 0;
  for (; *bruto; bruto++) {
    unsigned char c = (unsigned char)*bruto;
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
          c == '-' || c == '.' || c == '_' || c == '~' || c == '+' || c == '/' || c == '=')) { dst[0] = 0; return 0; }
    if (k + 1 >= n) { dst[0] = 0; return 0; }
    dst[k++] = (char)c;
  }
  dst[k] = 0;
  return k > 0;
}

int wetrakr_url_montar(char *dst, size_t n, const char *clienteId, const char *desafio, const char *estado) {
  int k;
  if (!dst || !n || !clienteId || !clienteId[0] || !desafio || !estado) return 0;
  // Every piece is already URL-safe (hex id, base64url challenge and state); the redirect is the
  // fixed out-of-band one, with its colons escaped.
  k = snprintf(dst, n, "https://api.wetrakr.com/oauth/authorize?client_id=%s"
               "&redirect_uri=urn%%3Aietf%%3Awg%%3Aoauth%%3A2.0%%3Aoob"
               "&code_challenge=%s&code_challenge_method=S256&state=%s", clienteId, desafio, estado);
  if (k < 0 || (size_t)k >= n) { dst[0] = 0; return 0; }
  return 1;
}

#ifndef NV_WETRAKR_SO_PURO
#include "dados.h"
#include "js.h"
#include "rede.h"
#include "traktscrobble.h"
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#ifndef NV_WETRAKR_CLIENT_ID
#define NV_WETRAKR_CLIENT_ID ""
#endif
#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
#define WTK_API     "https://api.wetrakr.com"
#define WTK_ARQ_FMT "wetrakr-p%d.txt"
#define WTK_PERFIS  16
#define WTK_TOKEN   2048
// The access token lives a week; it is renewed when less than this is left.
#define WTK_MARGEM_S 300
#define WTK_EXPIRA_PADRAO 604800
#define WTK_LOGIN_S 600   // how long WeTrakr keeps a sign-in open

typedef struct {
  char acesso[WTK_TOKEN], renova[WTK_TOKEN], usuario[64];
  long long expira;   // epoch seconds
} WtkCred;

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static WtkCred cred;                 // active profile
static unsigned long long credGer = 1;   // bumps whenever `cred` stops being the same sign-in
static int perfil = 1;
// Sign-in in progress: the PKCE verifier lives only in memory, for one profile.
static char verificador[72];
static int  verPerfil;
static time_t verQuando;
static int trocando, resultado;

typedef struct { char s[40]; } WtkNome;
static WtkNome arq(int p) {
  WtkNome n;
  snprintf(n.s, sizeof n.s, WTK_ARQ_FMT, p);
  return n;
}

// A token goes into a JSON body and a header: nothing that could break out of either.
static int tokenSeguro(const char *s) {
  if (!s || !s[0]) return 0;
  for (; *s; s++) if ((unsigned char)*s < 0x21 || (unsigned char)*s > 0x7e || *s == '"' || *s == '\\') return 0;
  return 1;
}

static void gravarEm(int p, const WtkCred *c) {
  static char buf[WTK_TOKEN * 2 + 200];   // under `trava`
  snprintf(buf, sizeof buf, "acesso %s\nrenova %s\nexpira %lld\nusuario %s\n", c->acesso, c->renova, c->expira, c->usuario);
  dados_gravar(arq(p).s, buf);
  memset(buf, 0, sizeof buf);
}

static void lerDe(int p, WtkCred *c) {
  char *b = dados_ler(arq(p).s), *l, *prox;
  memset(c, 0, sizeof *c);
  if (!b) return;
  for (l = b; l && *l; l = prox) {
    char *v;
    prox = strchr(l, '\n');
    if (prox) *prox++ = 0;
    { size_t k = strlen(l); if (k && l[k - 1] == '\r') l[k - 1] = 0; }
    v = strchr(l, ' ');
    if (!v) continue;
    *v++ = 0;
    if (!strcmp(l, "acesso")) snprintf(c->acesso, sizeof c->acesso, "%s", v);
    else if (!strcmp(l, "renova")) snprintf(c->renova, sizeof c->renova, "%s", v);
    else if (!strcmp(l, "expira")) c->expira = atoll(v);
    else if (!strcmp(l, "usuario")) snprintf(c->usuario, sizeof c->usuario, "%s", v);
  }
  memset(b, 0, strlen(b));
  free(b);
  // A damaged file is the same as no sign-in.
  if (!tokenSeguro(c->acesso) || !tokenSeguro(c->renova)) memset(c, 0, sizeof *c);
}

int wetrakr_disponivel(void) { return NV_WETRAKR_CLIENT_ID[0] != 0; }

int wetrakr_ligado(void) {
  int l;
  pthread_mutex_lock(&trava);
  l = cred.renova[0] != 0;
  pthread_mutex_unlock(&trava);
  return l && wetrakr_disponivel();
}

void wetrakr_usuario(char *dst, size_t n) {
  if (!dst || !n) return;
  pthread_mutex_lock(&trava);
  snprintf(dst, n, "%s", cred.usuario);
  pthread_mutex_unlock(&trava);
}

int wetrakr_carregar_perfil(int p) {
  int l;
  pthread_mutex_lock(&trava);
  perfil = p > 0 ? p : 1;
  credGer++;
  lerDe(perfil, &cred);
  // A sign-in started on the other profile does not follow the switch.
  memset(verificador, 0, sizeof verificador);
  verPerfil = 0;
  l = cred.renova[0] != 0;
  pthread_mutex_unlock(&trava);
  return l;
}

int wetrakr_trocar_perfil(int p) {
  int mesmo;
  if (p <= 0) p = 1;
  pthread_mutex_lock(&trava);
  mesmo = p == perfil;
  pthread_mutex_unlock(&trava);
  return mesmo ? 0 : wetrakr_carregar_perfil(p);
}

// ---------------------------------------------------------------- requests

// Headers of every call. `aut` receives "Authorization: Bearer <token>" when there is a token.
static void cabecalhos(const char *cab[7], char *aut, size_t autN, const char *token) {
  int i = 0;
  cab[i++] = "Accept: application/json";
  cab[i++] = "Content-Type: application/json";
  cab[i++] = "wetrakr-api-key: " NV_WETRAKR_CLIENT_ID;
  cab[i++] = "wetrakr-api-version: 1";
  cab[i++] = "User-Agent: Nuviofy/" NV_VERSAO " (Android TV)";
  if (token && token[0]) { snprintf(aut, autN, "Authorization: Bearer %s", token); cab[i++] = aut; }
  cab[i] = NULL;
}

// Tokens out of a /oauth/token or /oauth/token/refresh answer. 1 = both present and sane.
static int lerTokens(const char *r, WtkCred *c, const char *renovaAntes) {
  char ac[WTK_TOKEN] = "", rn[WTK_TOKEN] = "";
  double exp;
  int ok;
  js_texto(r, NULL, "access_token", ac, sizeof ac);
  if (!js_texto(r, NULL, "new_refresh_token", rn, sizeof rn) || !rn[0]) js_texto(r, NULL, "refresh_token", rn, sizeof rn);
  if (!rn[0] && renovaAntes) snprintf(rn, sizeof rn, "%s", renovaAntes);
  ok = tokenSeguro(ac) && tokenSeguro(rn);
  // Casa (2026-12-14): js_texto cuts a value that does not fit. A cut token would be saved, fail
  // with 401 forever and take the sign-in with it, so a token that fills the buffer is refused here.
  if (strlen(ac) >= sizeof ac - 1 || strlen(rn) >= sizeof rn - 1) ok = 0;
  if (ok) {
    exp = js_num(r, NULL, "expires_in", WTK_EXPIRA_PADRAO);
    if (!(exp >= 1.0) || exp > 10.0 * 365 * 86400) exp = WTK_EXPIRA_PADRAO;
    snprintf(c->acesso, sizeof c->acesso, "%s", ac);
    snprintf(c->renova, sizeof c->renova, "%s", rn);
    c->expira = (long long)time(NULL) + (long long)exp;
  }
  memset(ac, 0, sizeof ac); memset(rn, 0, sizeof rn);
  return ok;
}

// Keeps a renewed sign-in: in memory when it is still the active one, otherwise in the file of
// the profile it belongs to, and only if nobody signed out or in again there meanwhile.
static void guardar(int dono, unsigned long long ger, const char *renovaVelho, const WtkCred *c) {
  pthread_mutex_lock(&trava);
  if (ger == credGer) { cred = *c; gravarEm(perfil, &cred); }
  else {
    static WtkCred f;   // under `trava`
    lerDe(dono, &f);
    if (f.renova[0] && !strcmp(f.renova, renovaVelho)) gravarEm(dono, c);
    memset(&f, 0, sizeof f);
  }
  pthread_mutex_unlock(&trava);
}

// WeTrakr refused the saved sign-in: it is gone, and Settings offers to connect again.
static void recusar(int dono, unsigned long long ger, const char *renovaVelho) {
  pthread_mutex_lock(&trava);
  if (ger == credGer) {
    memset(&cred, 0, sizeof cred);
    credGer++;
    dados_apagar(arq(perfil).s);
  } else {
    static WtkCred f;   // under `trava`
    lerDe(dono, &f);
    if (f.renova[0] && !strcmp(f.renova, renovaVelho)) dados_apagar(arq(dono).s);
    memset(&f, 0, sizeof f);
  }
  pthread_mutex_unlock(&trava);
  printf("[wetrakr] WeTrakr refused the saved sign-in of profile %d; sign in again from Settings\n", dono);
  fflush(stdout);
}

// 1 = renewed (c updated and kept), 0 = no answer now (keep the sign-in), -1 = refused.
static int renovar(WtkCred *c, int dono, unsigned long long ger) {
  static char corpo[WTK_TOKEN + 64], velho[WTK_TOKEN];   // only the queue thread renews
  const char *cab[7];
  char *r;
  int st = 0, ok = 0;
  snprintf(velho, sizeof velho, "%s", c->renova);
  snprintf(corpo, sizeof corpo, "{\"refresh_token\":\"%s\"}", c->renova);
  cabecalhos(cab, NULL, 0, NULL);
  r = rede_postar_st(WTK_API "/oauth/token/refresh", 20, cab, corpo, &st);
  memset(corpo, 0, sizeof corpo);
  if (r && st >= 200 && st < 300) ok = lerTokens(r, c, velho);
  if (r) { memset(r, 0, strlen(r)); free(r); }
  printf("[wetrakr] token renewal -> HTTP %d\n", st);
  fflush(stdout);
  if (ok) guardar(dono, ger, velho, c);
  // Casa (2026-12-14): only 400 and 401 mean "this refresh token is no good". A 403 can come from
  // the CDN in front of the API and says nothing about the token, so it keeps the sign-in.
  else if (st == 400 || st == 401) recusar(dono, ger, velho);
  { int ret = ok ? 1 : (st == 400 || st == 401) ? -1 : 0;
    memset(velho, 0, sizeof velho);
    return ret; }
}

// ---------------------------------------------------------------- sign-in

static int aleatorio(char *dst, int n) {
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  unsigned char b[96];
  int f, i, k = 0;
  if (n > (int)sizeof b) return 0;
  f = open("/dev/urandom", O_RDONLY);
  if (f < 0) return 0;
  while (k < n) {
    ssize_t r = read(f, b + k, (size_t)(n - k));
    if (r <= 0) { close(f); return 0; }
    k += (int)r;
  }
  close(f);
  for (i = 0; i < n; i++) dst[i] = A[b[i] & 63];   // 256 is a multiple of 64: no bias
  dst[n] = 0;
  memset(b, 0, sizeof b);
  return 1;
}

int wetrakr_login_url(char *dst, size_t n) {
  char ver[72], des[48], est[40];
  int ok;
  if (!wetrakr_disponivel() || !aleatorio(ver, 64) || !aleatorio(est, 32) || !wetrakr_desafio(ver, des, sizeof des)) return 0;
  ok = wetrakr_url_montar(dst, n, NV_WETRAKR_CLIENT_ID, des, est);
  pthread_mutex_lock(&trava);
  if (ok) {
    snprintf(verificador, sizeof verificador, "%s", ver);
    verPerfil = perfil;
    verQuando = time(NULL);
  }
  pthread_mutex_unlock(&trava);
  memset(ver, 0, sizeof ver);
  return ok;
}

typedef struct { char codigo[WTK_TOKEN], ver[72]; int perfil; } WtkTroca;

static void *fioTroca(void *u) {
  WtkTroca *t = u;
  static WtkCred novo;                       // one exchange at a time (`trocando`)
  static char corpo[WTK_TOKEN + 300];
  const char *cab[7];
  char aut[WTK_TOKEN + 32], *r;
  int st = 0, ok = 0, res;
  memset(&novo, 0, sizeof novo);
  snprintf(corpo, sizeof corpo, "{\"client_id\":\"" NV_WETRAKR_CLIENT_ID "\",\"code\":\"%s\",\"code_verifier\":\"%s\"}",
           t->codigo, t->ver);
  cabecalhos(cab, NULL, 0, NULL);
  r = rede_postar_st(WTK_API "/oauth/token", 20, cab, corpo, &st);
  memset(corpo, 0, sizeof corpo);
  if (r && st >= 200 && st < 300) ok = lerTokens(r, &novo, NULL);
  if (r) { memset(r, 0, strlen(r)); free(r); }
  printf("[wetrakr] code exchange -> HTTP %d%s\n", st, ok ? "" : st >= 200 && st < 300 ? " (no tokens in the answer)" : "");
  fflush(stdout);
  if (ok) {
    // The account name, only to show it in Settings: a failure here does not undo the sign-in.
    int st2 = 0;
    cabecalhos(cab, aut, sizeof aut, novo.acesso);
    r = rede_baixar_st(WTK_API "/account/settings", 15, cab, &st2);
    memset(aut, 0, sizeof aut);
    if (r && st2 == 200) {
      char nome[64] = "";
      size_t i;
      if (!js_texto(r, NULL, "username", nome, sizeof nome) || !nome[0]) js_texto(r, NULL, "display_name", nome, sizeof nome);
      // One line of the file: no line break or control character in the name.
      for (i = 0; nome[i]; i++) if ((unsigned char)nome[i] < 0x20) nome[i] = ' ';
      snprintf(novo.usuario, sizeof novo.usuario, "%s", nome);
    }
    free(r);
  }
  res = ok ? WTK_OK : st == 0 || st >= 500 || st == 429 ? WTK_SEM_REDE : WTK_RECUSADO;
  pthread_mutex_lock(&trava);
  if (ok) {
    gravarEm(t->perfil, &novo);
    if (t->perfil == perfil) { cred = novo; credGer++; }
    printf("[wetrakr] linked on profile %d\n", t->perfil);
  }
  // The code is spent either way; only a missing answer leaves the same sign-in usable.
  if (res != WTK_SEM_REDE) { memset(verificador, 0, sizeof verificador); verPerfil = 0; }
  resultado = res;
  // Wiped before `trocando` drops: the next exchange reuses this static buffer.
  memset(&novo, 0, sizeof novo);
  trocando = 0;
  pthread_mutex_unlock(&trava);
  fflush(stdout);
  memset(t, 0, sizeof *t);
  free(t);
  return NULL;
}

int wetrakr_trocar(const char *codigo) {
  WtkTroca *t;
  pthread_t th;
  if (!wetrakr_disponivel()) return 0;
  t = calloc(1, sizeof *t);
  if (!t) return 0;
  if (!wetrakr_codigo_limpar(codigo, t->codigo, sizeof t->codigo)) { free(t); return 0; }
  pthread_mutex_lock(&trava);
  if (trocando || !verificador[0] || verPerfil != perfil || time(NULL) - verQuando > WTK_LOGIN_S) {
    pthread_mutex_unlock(&trava);
    memset(t, 0, sizeof *t); free(t);
    return 0;
  }
  snprintf(t->ver, sizeof t->ver, "%s", verificador);
  t->perfil = perfil;
  trocando = 1;
  resultado = WTK_NADA;
  pthread_mutex_unlock(&trava);
  if (pthread_create(&th, NULL, fioTroca, t) != 0) {
    pthread_mutex_lock(&trava); trocando = 0; pthread_mutex_unlock(&trava);
    memset(t, 0, sizeof *t); free(t);
    return 0;
  }
  pthread_detach(th);
  return 1;
}

int wetrakr_resultado(void) {
  int r;
  pthread_mutex_lock(&trava);
  r = resultado;
  resultado = WTK_NADA;
  pthread_mutex_unlock(&trava);
  return r;
}

int wetrakr_trocando(void) {
  int r;
  pthread_mutex_lock(&trava);
  r = trocando;
  pthread_mutex_unlock(&trava);
  return r;
}

static void *fioSair(void *u) {
  WtkCred *c = u;
  char corpo[WTK_TOKEN + 64];
  const char *cab[7];
  char aut[WTK_TOKEN + 32], *r;
  int st = 0;
  snprintf(corpo, sizeof corpo, "{\"refresh_token\":\"%s\"}", c->renova);
  cabecalhos(cab, aut, sizeof aut, c->acesso);
  r = rede_postar_st(WTK_API "/oauth/logout", 15, cab, corpo, &st);
  memset(corpo, 0, sizeof corpo); memset(aut, 0, sizeof aut);
  free(r);
  printf("[wetrakr] sign-out -> HTTP %d\n", st);
  fflush(stdout);
  memset(c, 0, sizeof *c);
  free(c);
  return NULL;
}

void wetrakr_desligar(void) {
  WtkCred *c = calloc(1, sizeof *c);
  pthread_t th;
  pthread_mutex_lock(&trava);
  if (c) *c = cred;
  memset(&cred, 0, sizeof cred);
  credGer++;
  dados_apagar(arq(perfil).s);
  pthread_mutex_unlock(&trava);
  // Local sign-out is done; telling WeTrakr to drop the session is best effort.
  if (!c) return;
  if (!c->renova[0] || !c->acesso[0] || pthread_create(&th, NULL, fioSair, c) != 0) { memset(c, 0, sizeof *c); free(c); return; }
  pthread_detach(th);
}

void wetrakr_esquecer(void) {
  int p;
  pthread_mutex_lock(&trava);
  for (p = 0; p <= WTK_PERFIS; p++) dados_apagar(arq(p).s);
  memset(&cred, 0, sizeof cred);
  memset(verificador, 0, sizeof verificador);
  verPerfil = 0;
  credGer++;
  pthread_mutex_unlock(&trava);
}

// ---------------------------------------------------------------- scrobble queue (the shape of mdbscrobble.c)

typedef struct { int tem, acao, perfil; unsigned long long ger; double pct; char id[64]; } WtkPedido;
static ScrobbleEstado estado;
static WtkPedido pend;
// The start of the NEXT title, kept while a stop still waits (see mdbscrobble.c).
static WtkPedido prox;
static int fioVivo;

static void enviar(const WtkPedido *p) {
  static WtkCred c;   // queue thread only
  static char aut[WTK_TOKEN + 32];
  const char *cab[7];
  char url[96], corpo[200], *r;
  int st = 0, espera = 0, volta;
  if (!wetrakr_corpo(corpo, sizeof corpo, p->id, p->pct)) return;
  pthread_mutex_lock(&trava);
  if (p->ger == credGer) c = cred;
  else lerDe(p->perfil, &c);   // the profile changed after this call was queued: it still belongs to the old one
  pthread_mutex_unlock(&trava);
  if (!c.renova[0] || !c.acesso[0]) { memset(&c, 0, sizeof c); return; }
  if (c.expira && (long long)time(NULL) >= c.expira - WTK_MARGEM_S && renovar(&c, p->perfil, p->ger) < 0) {
    memset(&c, 0, sizeof c);
    return;
  }
  snprintf(url, sizeof url, WTK_API "/scrobble/%s", scrobble_nome(p->acao));
  for (volta = 0; volta < 2; volta++) {
    cabecalhos(cab, aut, sizeof aut, c.acesso);
    r = rede_postar_st_retry(url, 20, cab, corpo, &st, &espera);
    free(r);
    // The log never carries a token: only the call, the title and the status.
    printf("[wetrakr] scrobble %s %s %.1f%% -> HTTP %d\n", scrobble_nome(p->acao), p->id, p->pct, st);
    fflush(stdout);
    if (volta) break;
    if (st == 401) {
      // Refused token: renew once and repeat. A refusal of the renewal forgets the sign-in.
      if (renovar(&c, p->perfil, p->ger) != 1) break;
    } else if (st == 429 && p->acao == SCR_STOP) {
      // About one write a second is allowed; a watched mark is worth one short wait.
      if (espera < 1) espera = 1;
      if (espera > 5) break;
      sleep((unsigned)espera);
    } else break;
  }
  memset(aut, 0, sizeof aut);
  memset(&c, 0, sizeof c);
}

static void *fio(void *u) {
  (void)u;
  for (;;) {
    WtkPedido p;
    pthread_mutex_lock(&trava);
    if (!pend.tem && prox.tem) { pend = prox; memset(&prox, 0, sizeof prox); }
    if (!pend.tem) { fioVivo = 0; pthread_mutex_unlock(&trava); return NULL; }
    p = pend;
    memset(&pend, 0, sizeof pend);
    pthread_mutex_unlock(&trava);
    enviar(&p);
  }
}

static void encher(WtkPedido *p, int acao, const char *id, double pct) {
  p->tem = 1; p->acao = acao; p->pct = pct; p->perfil = perfil; p->ger = credGer;
  snprintf(p->id, sizeof p->id, "%s", id);
}

int wetrakr_scrobble(int evento, const char *id, double posSeg, double durSeg, double assistidoSeg) {
  double pct;
  int acao;
  pthread_t th;
  if (!wetrakr_disponivel()) return SCR_NADA;
  pthread_mutex_lock(&trava);
  if (!cred.renova[0] || !id || strncmp(id, "tt", 2) ||
      !isfinite(posSeg) || !isfinite(durSeg) || !isfinite(assistidoSeg) ||
      durSeg < 120.0 || assistidoSeg < 5.0) {
    if (evento == SCR_EV_SAIU) estado.ativo = 0;
    pthread_mutex_unlock(&trava);
    return SCR_NADA;
  }
  pct = 100.0 * posSeg / durSeg;
  // Opened by mistake near the end and closed at once: that is not a viewing.
  if (evento == SCR_EV_SAIU && pct >= SCR_STOP_PCT && assistidoSeg < 30.0) {
    estado.ativo = 0;
    pthread_mutex_unlock(&trava);
    return SCR_NADA;
  }
  // A stop still waiting is never replaced: losing it loses the watched mark.
  if (pend.tem && pend.acao == SCR_STOP) {
    acao = SCR_NADA;
    if (evento == SCR_EV_TOCANDO && strcmp(pend.id, id)) {
      acao = scrobble_decidir(&estado, evento, id, pct);
      if (acao != SCR_NADA) encher(&prox, acao, id, pct);
    }
    pthread_mutex_unlock(&trava);
    return acao;
  }
  acao = scrobble_decidir(&estado, evento, id, pct);
  if (acao != SCR_NADA) {
    encher(&pend, acao, id, pct);
    if (!fioVivo) {
      fioVivo = 1;
      if (pthread_create(&th, NULL, fio, NULL) != 0) { fioVivo = 0; memset(&pend, 0, sizeof pend); acao = SCR_NADA; }
      else pthread_detach(th);
    }
  }
  pthread_mutex_unlock(&trava);
  return acao;
}

void wetrakr_scrobble_drenar(unsigned ms) {
  unsigned i;
  for (i = 0; i < ms / 20; i++) {
    int livre;
    pthread_mutex_lock(&trava);
    livre = !pend.tem && !prox.tem && !fioVivo;
    pthread_mutex_unlock(&trava);
    if (livre) return;
    usleep(20 * 1000);
  }
}
#endif
