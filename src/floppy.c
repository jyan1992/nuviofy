// Casa (06/12/2026): Floppy client. Contract and sign-in flow in floppy.h.
#include "floppy.h"
#include "traktscrobble.h"
#include "dados.h"
#include "rede.h"
#include "nuvem.h"
#include "js.h"
#include "jsw.h"
#include "idioma.h"
#include "ajustes.h"
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define FLP_ARQ_FMT "floppy-p%d.txt"
#define FLP_PERFIS 16
#define FLP_POLL_MS 5000u
#define FLP_LIMITE_PADRAO_MS 900000u
#define FLP_FALHAS_MAX 8
#define FLP_RENOVA_MARGEM_S 60
#define FLP_TOKEN_PADRAO_S 3600
#define FLP_FILA 320   // more than one marking batch (SMK_LOTE_MAX 256)
#define FLP_CORPO 1400
#define FLP_UA "User-Agent: Nuviofy/2.0"

// ---------------------------------------------------------------- helpers

static int ehNumero(const char *s, int n) {
  int i;
  if (n <= 0) return 0;
  for (i = 0; i < n; i++) if (!isdigit((unsigned char)s[i])) return 0;
  return 1;
}

// Private and loopback IPv4 ranges, single-label names and home suffixes.
static int hostLocal(const char *h, size_t n) {
  int a = 0, b = 0;
  char tmp[128];
  if (n == 0 || n >= sizeof tmp) return 0;
  memcpy(tmp, h, n); tmp[n] = 0;
  if (sscanf(tmp, "%d.%d.", &a, &b) == 2 && strspn(tmp, "0123456789.") == n) {
    return a == 10 || a == 127 || (a == 192 && b == 168) ||
           (a == 172 && b >= 16 && b <= 31) || (a == 169 && b == 254) ||
           (a == 100 && b >= 64 && b <= 127);   // CGNAT: NetBird, Tailscale
  }
  if (!strchr(tmp, '.')) return 1;
  { size_t k = strlen(tmp);
    const char *suf[] = { ".local", ".lan", ".home", ".internal" };
    for (unsigned i = 0; i < sizeof suf / sizeof *suf; i++) {
      size_t m = strlen(suf[i]);
      if (k > m && !strcasecmp(tmp + k - m, suf[i])) return 1;
    } }
  return 0;
}

int floppy_base_normalizar(const char *entrada, char *dst, size_t tam) {
  char b[300];
  const char *p, *host;
  size_t n, hn;
  int temEsquema;
  if (!dst || tam < 12) return 0;
  dst[0] = 0;
  if (!entrada) return 0;
  while (*entrada && isspace((unsigned char)*entrada)) entrada++;
  n = strlen(entrada);
  while (n && isspace((unsigned char)entrada[n - 1])) n--;
  if (!n || n >= sizeof b) return 0;
  memcpy(b, entrada, n); b[n] = 0;
  // Trailing "/", "/api", "/api/v1" in any order the user may paste.
  for (;;) {
    n = strlen(b);
    if (n && b[n - 1] == '/') { b[n - 1] = 0; continue; }
    if (n >= 7 && !strcasecmp(b + n - 7, "/api/v1")) { b[n - 7] = 0; continue; }
    if (n >= 4 && !strcasecmp(b + n - 4, "/api")) { b[n - 4] = 0; continue; }
    break;
  }
  temEsquema = !strncasecmp(b, "http://", 7) || !strncasecmp(b, "https://", 8);
  if (!temEsquema && strstr(b, "://")) return 0;   // ftp:// and friends
  host = temEsquema ? strstr(b, "://") + 3 : b;
  hn = strcspn(host, ":/?#");
  if (!hn || strchr(host, '@') || strpbrk(host, " \t?#")) return 0;
  // Port, when present, must be numeric.
  if (host[hn] == ':') {
    const char *porta = host + hn + 1;
    if (!ehNumero(porta, (int)strcspn(porta, "/"))) return 0;
  }
  if (temEsquema) p = "";
  else p = hostLocal(host, hn) ? "http://" : "https://";
  if ((size_t)snprintf(dst, tam, "%s%s", p, b) >= tam) { dst[0] = 0; return 0; }
  // Lowercase scheme only; paths may be case sensitive.
  for (char *c = dst; *c && *c != ':'; c++) *c = (char)tolower((unsigned char)*c);
  return 1;
}

// "tt123" or "tt123:S:E". Returns 1 with *t = -1 for a movie.
static int idPartes(const char *id, char *imdb, size_t tam, int *t, int *e) {
  size_t n;
  if (!id || strncmp(id, "tt", 2)) return 0;
  n = strspn(id + 2, "0123456789");
  if (n < 1 || n + 2 >= tam) return 0;
  memcpy(imdb, id, n + 2); imdb[n + 2] = 0;
  *t = -1; *e = 0;
  if (!id[n + 2]) return 1;
  if (sscanf(id + n + 2, ":%d:%d", t, e) != 2 || *t < 0 || *e < 1) return 0;
  return 1;
}

int floppy_corpo(char *dst, size_t tam, const char *acao, const char *id, long tmdb,
                 const char *titulo, double pct, double durSeg, int manual,
                 const char *eventoId, const char *quando) {
  char imdb[32], num[32];
  int t, e, filme;
  Jsw w;
  if (!dst || !tam || !acao) return 0;
  dst[0] = 0;
  if (!idPartes(id, imdb, sizeof imdb, &t, &e)) return 0;
  filme = t < 0;
  if (!isfinite(pct)) pct = 0.0;
  if (pct < 0.0) pct = 0.0;
  if (pct > 100.0) pct = 100.0;
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "action", acao);
  jsw_cs(&w, "media_type", filme ? "movie" : "episode");
  jsw_chave(&w, "ids");
  jsw_obj_ini(&w);
  jsw_cs(&w, "imdb", imdb);
  if (tmdb > 0) { snprintf(num, sizeof num, "%ld", tmdb); jsw_cs(&w, "tmdb", num); }
  jsw_obj_fim(&w);
  if (titulo && titulo[0]) jsw_cs(&w, filme ? "title" : "series_title", titulo);
  if (!filme) { jsw_ci(&w, "season_number", t); jsw_ci(&w, "episode_number", e); }
  if (strcmp(acao, "unwatch")) {
    if (manual) {
      jsw_cb(&w, "completed", 1);
      jsw_cb(&w, "manual", 1);
      if (quando && quando[0]) jsw_cs(&w, "played_at", quando);
    } else {
      jsw_chave(&w, "progress_percent");
      jsw_num(&w, floor(pct * 100.0 + 0.5) / 100.0);
      if (isfinite(durSeg) && durSeg > 0.0) {
        jsw_ci(&w, "duration_seconds", (long long)floor(durSeg + 0.5));
        jsw_ci(&w, "position_seconds", (long long)floor(durSeg * pct / 100.0 + 0.5));
      }
      if (!strcmp(acao, "stop")) jsw_cb(&w, "completed", pct >= FLP_CONCLUIDO_PCT);
    }
  }
  if (eventoId && eventoId[0]) jsw_cs(&w, "client_event_id", eventoId);
  jsw_obj_fim(&w);
  { const char *s = jsw_texto_final(&w);
    int cabe = s && strlen(s) < tam;
    if (cabe) snprintf(dst, tam, "%s", s);
    jsw_livre(&w);
    return cabe; }
}

// Floppy: start only updates the Now Playing card, pause stores a resume
// point, stop persists progress (completed from 80%). Exit always ends with a
// stop from 1%, even after a pause (ARC parity); a second stop for the same
// play is skipped.
int floppy_decidir(FlpScrEstado *s, int evento, const char *id, double pct) {
  int mesmo;
  if (!s || !id) return SCR_NADA;
  mesmo = !strcmp(s->id, id);
  switch (evento) {
    case SCR_EV_TOCANDO:
      if (s->ativo && mesmo) return SCR_NADA;
      snprintf(s->id, sizeof s->id, "%s", id);
      s->ativo = 1; s->parado = 0;
      return SCR_START;
    case SCR_EV_PONTO:
      return s->ativo && mesmo && pct >= FLP_MIN_PCT && pct < FLP_CONCLUIDO_PCT ? SCR_START : SCR_NADA;
    case SCR_EV_PAUSOU:
      if (!s->ativo || !mesmo) return SCR_NADA;
      s->ativo = 0;
      return pct >= FLP_MIN_PCT ? SCR_PAUSE : SCR_NADA;
    case SCR_EV_SAIU:
      if (mesmo && s->parado) return SCR_NADA;
      snprintf(s->id, sizeof s->id, "%s", id);
      s->ativo = 0;
      if (pct < FLP_MIN_PCT) return SCR_NADA;
      s->parado = 1;
      return SCR_STOP;
  }
  return SCR_NADA;
}

static void eventoId(char *dst, size_t tam, const char *tipo);

// ---------------------------------------------------------------- state

typedef struct {
  char base[200], cliente[96], acesso[600], renova[600];
  char ligacao[32];   // random id of this sign-in: queued events never cross sign-ins
  long long expira;   // epoch seconds; 0 = never (static token)
} FlpCred;

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static FlpCred cred;              // active profile
static unsigned long long credGer = 1;
static int perfil = 1;
static unsigned geracao;          // bumps on profile switch / cancel
static unsigned geracaoAnulada;   // geracao after the last cancel, sign-out or forget

static FlpEstado estado = FLP_PARADO;
static char userCode[48], url[400], erro[200];
static char devCode[300], pedCliente[96], pedBase[200], pedEntrada[700];
static unsigned comecouMs, proximoPoll, ultimoAgora, limiteMs = FLP_LIMITE_PADRAO_MS,
                passoMs = FLP_POLL_MS;
static int falhas;
static int fioVivo, fioPronto;
static unsigned gerFio;
static int perfilFio;

typedef struct { char s[40]; } FlpNome;
static FlpNome arq(int p) {
  FlpNome n;
  snprintf(n.s, sizeof n.s, FLP_ARQ_FMT, p);
  return n;
}

static void gravarEm(int p, const FlpCred *c) {
  char buf[2200];
  snprintf(buf, sizeof buf, "base %s\ncliente %s\nacesso %s\nrenova %s\nexpira %lld\nligacao %s\n",
           c->base, c->cliente, c->acesso, c->renova, c->expira, c->ligacao);
  dados_gravar(arq(p).s, buf);
  memset(buf, 0, sizeof buf);
}

static void lerDe(int p, FlpCred *c) {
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
    if (!strcmp(l, "base")) snprintf(c->base, sizeof c->base, "%s", v);
    else if (!strcmp(l, "cliente")) snprintf(c->cliente, sizeof c->cliente, "%s", v);
    else if (!strcmp(l, "acesso")) snprintf(c->acesso, sizeof c->acesso, "%s", v);
    else if (!strcmp(l, "renova")) snprintf(c->renova, sizeof c->renova, "%s", v);
    else if (!strcmp(l, "expira")) c->expira = atoll(v);
    else if (!strcmp(l, "ligacao")) snprintf(c->ligacao, sizeof c->ligacao, "%s", v);
  }
  memset(b, 0, strlen(b));
  free(b);
}

int floppy_carregar_perfil(int p) {
  pthread_mutex_lock(&trava);
  perfil = p > 0 ? p : 1;
  geracao++;
  credGer++;
  lerDe(perfil, &cred);
  userCode[0] = url[0] = erro[0] = devCode[0] = 0;
  comecouMs = 0; falhas = 0;
  estado = cred.acesso[0] ? FLP_LIGADO : FLP_PARADO;
  { int lig = cred.acesso[0] != 0; pthread_mutex_unlock(&trava); return lig; }
}

int floppy_trocar_perfil(int p) {
  if (p <= 0) p = 1;
  if (p == perfil) return 0;
  return floppy_carregar_perfil(p);
}

int floppy_ativo(void) {
  int a;
  pthread_mutex_lock(&trava);
  a = cred.acesso[0] != 0 && cred.base[0] != 0;
  pthread_mutex_unlock(&trava);
  return a;
}

// Getters for the UI thread: each copies under the lock into a buffer that
// only the caller's thread writes, so a sign-in thread never tears a string
// while it is drawn.
FlpEstado floppy_estado(void) {
  FlpEstado e;
  pthread_mutex_lock(&trava); e = estado; pthread_mutex_unlock(&trava);
  return e;
}
#define FLP_COPIA(nome, fonte, tam) \
  const char *nome(void) { static char v[tam]; \
    pthread_mutex_lock(&trava); snprintf(v, sizeof v, "%s", fonte); pthread_mutex_unlock(&trava); \
    return v; }
FLP_COPIA(floppy_codigo, userCode, 48)
FLP_COPIA(floppy_url, url, 400)
FLP_COPIA(floppy_erro, erro, 200)
FLP_COPIA(floppy_endereco, cred.base, 200)
int floppy_restante_s(void) {
  int r = -1;
  pthread_mutex_lock(&trava);
  if (estado == FLP_AGUARDANDO && comecouMs) {
    unsigned gasto = ultimoAgora - comecouMs;
    r = gasto >= limiteMs ? 0 : (int)((limiteMs - gasto + 999u) / 1000u);
  }
  pthread_mutex_unlock(&trava);
  return r;
}

// ---------------------------------------------------------------- HTTP

static char *postarForm(const char *base, const char *caminho, const char *form, int *st) {
  char u[320];
  const char *cab[4] = { "Content-Type: application/x-www-form-urlencoded",
                         "Accept: application/json", FLP_UA, NULL };
  snprintf(u, sizeof u, "%s%s", base, caminho);
  *st = 0;
  return rede_postar_st(u, 20, cab, form, st);
}

static void escapar(const char *v, char *dst, unsigned tam) { nuvem_url_escapar(v ? v : "", dst, tam); }

// Token response -> credentials. 1 on success.
static int lerToken(const char *r, FlpCred *c) {
  const char *fim;
  char tipo[32] = "";
  double exp;
  if (!r) return 0;
  fim = r + strlen(r);
  if (!js_texto(r, fim, "access_token", c->acesso, sizeof c->acesso) || !c->acesso[0]) return 0;
  js_texto(r, fim, "token_type", tipo, sizeof tipo);
  if (tipo[0] && strcasecmp(tipo, "Bearer")) { c->acesso[0] = 0; return 0; }
  { char rn[600] = "";
    if (js_texto(r, fim, "refresh_token", rn, sizeof rn) && rn[0])
      snprintf(c->renova, sizeof c->renova, "%s", rn); }
  exp = js_num(r, fim, "expires_in", FLP_TOKEN_PADRAO_S);
  if (!(exp > 0 && exp < 1e8)) exp = FLP_TOKEN_PADRAO_S;
  c->expira = (long long)time(NULL) + (long long)exp;
  return 1;
}

// The errors after which a saved sign-in is gone for good (same list as ARC).
static int erroDefinitivo(const char *ec) {
  return !strcmp(ec, "invalid_grant") || !strcmp(ec, "invalid_client") || !strcmp(ec, "invalid_token");
}

static void erroCodigo(const char *r, char *dst, size_t tam) {
  dst[0] = 0;
  if (r) js_texto(r, r + strlen(r), "error", dst, tam);
}

// Refresh with the copy `c` (owned by the caller). 1 = renewed, 0 = failed
// for now, -1 = the server refused the refresh token (sign in again).
static int renovar(FlpCred *c) {
  char form[1400], rt[1000], cid[200], ec[64];
  char *r;
  int st;
  FlpCred novo = *c;
  if (!c->renova[0] || !c->cliente[0]) return 0;
  escapar(c->renova, rt, sizeof rt);
  escapar(c->cliente, cid, sizeof cid);
  snprintf(form, sizeof form, "grant_type=refresh_token&refresh_token=%s&client_id=%s", rt, cid);
  r = postarForm(c->base, "/oauth/token", form, &st);
  memset(form, 0, sizeof form); memset(rt, 0, sizeof rt);
  if (st >= 200 && st < 300 && lerToken(r, &novo)) {
    *c = novo;
    free(r);
    return 1;
  }
  erroCodigo(r, ec, sizeof ec);
  free(r);
  printf("[floppy] token refresh failed (HTTP %d %s)\n", st, ec);
  fflush(stdout);
  return (st == 400 || st == 401) && erroDefinitivo(ec) ? -1 : 0;
}

// ---------------------------------------------------------------- sign-in

static void *fioPedir(void *u) {
  char base[200], form[400], nome[80], ec[64];
  char *r = NULL, er[200] = "";
  int st = 0, ok = 0;
  FlpCred novo;
  char uc[48] = "", vu[400] = "", dc[300] = "", cid[96] = "", tok[600] = "";
  unsigned novoLimite = 0, novoPasso = 0;
  (void)u;
  memset(&novo, 0, sizeof novo);
  pthread_mutex_lock(&trava);
  { const char *e = pedEntrada, *sp;
    char end[300];
    while (*e == ' ') e++;
    sp = strchr(e, ' ');
    snprintf(end, sizeof end, "%.*s", sp ? (int)(sp - e) : (int)strlen(e), e);
    if (sp) { while (*sp == ' ') sp++; snprintf(tok, sizeof tok, "%s", sp); }
    if (!floppy_base_normalizar(end, base, sizeof base)) base[0] = 0; }
  memset(pedEntrada, 0, sizeof pedEntrada);
  pthread_mutex_unlock(&trava);

  if (!base[0]) {
    snprintf(er, sizeof er, "%s", i18n("endereço inválido"));
    goto fim;
  }
  snprintf(novo.base, sizeof novo.base, "%s", base);
  if (tok[0]) {
    // Static token from Floppy > Settings > Integrations > App tokens.
    char u2[320], aut[700];
    const char *cab[4];
    snprintf(u2, sizeof u2, "%s/api/v1/sync/connections/", base);
    snprintf(aut, sizeof aut, "Authorization: Bearer %s", tok);
    cab[0] = aut; cab[1] = "Accept: application/json"; cab[2] = FLP_UA; cab[3] = NULL;
    r = rede_baixar_st(u2, 20, cab, &st);
    memset(aut, 0, sizeof aut);
    { const char *j = r;
      while (j && (*j == ' ' || *j == '\n' || *j == '\r' || *j == '\t')) j++;
      if (st >= 200 && st < 300 && !(j && (*j == '{' || *j == '['))) st = 0; }   // proxy page, not Floppy
    if (st >= 200 && st < 300) {
      snprintf(novo.acesso, sizeof novo.acesso, "%s", tok);
      eventoId(novo.ligacao, sizeof novo.ligacao, "l");
      novo.expira = 0;
      ok = 2;
    } else if (st == 401 || st == 403) snprintf(er, sizeof er, "%s", i18n("o Floppy recusou o token"));
    else snprintf(er, sizeof er, i18n("sem resposta do Floppy (HTTP %d)"), st);
    memset(tok, 0, sizeof tok);
    goto fim;
  }
  // Device code. Register a client every time, as ARC does: a server reset
  // forgets old clients, and the id is not a secret.
  escapar("Nuviofy", nome, sizeof nome);
  snprintf(form, sizeof form, "client_name=%s", nome);
  r = postarForm(base, "/oauth/register", form, &st);
  if (st >= 200 && st < 300 && r) js_texto(r, r + strlen(r), "client_id", cid, sizeof cid);
  free(r); r = NULL;
  if (!cid[0]) {
    snprintf(er, sizeof er, i18n("sem resposta do Floppy (HTTP %d)"), st);
    goto fim;
  }
  { char c2[200]; escapar(cid, c2, sizeof c2); snprintf(form, sizeof form, "client_id=%s", c2); }
  r = postarForm(base, "/oauth/device/authorization", form, &st);
  if (st >= 200 && st < 300 && r) {
    const char *f = r + strlen(r);
    double x;
    js_texto(r, f, "device_code", dc, sizeof dc);
    js_texto(r, f, "user_code", uc, sizeof uc);
    if (!js_texto(r, f, "verification_uri_complete", vu, sizeof vu) || !vu[0])
      js_texto(r, f, "verification_uri", vu, sizeof vu);
    x = js_num(r, f, "expires_in", 0);
    if (x > 30.0 && x < 3600.0) novoLimite = (unsigned)(x * 1000.0);
    x = js_num(r, f, "interval", 0);
    if (x >= 1.0 && x <= 60.0) novoPasso = (unsigned)(x * 1000.0);
  }
  if (!dc[0] || !uc[0]) {
    erroCodigo(r, ec, sizeof ec);
    if (st == 404) snprintf(er, sizeof er, "%s", i18n("este Floppy não aceita login por código"));
    else snprintf(er, sizeof er, i18n("sem resposta do Floppy (HTTP %d)"), st);
    goto fim;
  }
  if (!vu[0]) snprintf(vu, sizeof vu, "%s/oauth/device?user_code=%s", base, uc);
  ok = 1;
fim:
  free(r);
  pthread_mutex_lock(&trava);
  if (gerFio == geracao) {
    if (ok == 2) {
      credGer++;
      cred = novo;
      gravarEm(perfil, &cred);
      estado = FLP_LIGADO;
      erro[0] = 0;
      printf("[floppy] linked with an app token on profile %d\n", perfil);
    } else if (ok == 1) {
      snprintf(userCode, sizeof userCode, "%s", uc);
      snprintf(url, sizeof url, "%s", vu);
      snprintf(devCode, sizeof devCode, "%s", dc);
      snprintf(pedCliente, sizeof pedCliente, "%s", cid);
      snprintf(pedBase, sizeof pedBase, "%s", base);
      limiteMs = novoLimite ? novoLimite : FLP_LIMITE_PADRAO_MS;
      passoMs = (novoPasso ? novoPasso : FLP_POLL_MS) + 1000u;
      comecouMs = 0; falhas = 0; erro[0] = 0;
      estado = FLP_AGUARDANDO;
    } else {
      snprintf(erro, sizeof erro, "%s", er);
      estado = FLP_ERRO;
      printf("[floppy] sign-in failed: %s\n", erro);
    }
    fflush(stdout);
  }
  memset(&novo, 0, sizeof novo);
  memset(dc, 0, sizeof dc);
  fioPronto = 1;
  pthread_mutex_unlock(&trava);
  return NULL;
}

static void *fioPoll(void *u) {
  char form[900], d2[600], c2[200], ec[64] = "";
  char base[200], *r;
  int st = 0;
  FlpCred novo;
  (void)u;
  memset(&novo, 0, sizeof novo);
  pthread_mutex_lock(&trava);
  escapar(devCode, d2, sizeof d2);
  escapar(pedCliente, c2, sizeof c2);
  snprintf(base, sizeof base, "%s", pedBase);
  snprintf(novo.base, sizeof novo.base, "%s", pedBase);
  snprintf(novo.cliente, sizeof novo.cliente, "%s", pedCliente);
  pthread_mutex_unlock(&trava);
  eventoId(novo.ligacao, sizeof novo.ligacao, "l");
  snprintf(form, sizeof form,
           "grant_type=urn%%3Aietf%%3Aparams%%3Aoauth%%3Agrant-type%%3Adevice_code"
           "&device_code=%s&client_id=%s", d2, c2);
  r = postarForm(base, "/oauth/token", form, &st);
  memset(form, 0, sizeof form); memset(d2, 0, sizeof d2);
  pthread_mutex_lock(&trava);
  if (gerFio != geracao || estado != FLP_AGUARDANDO) {
    // Approved after a profile switch: it belongs to the profile that asked.
    if (gerFio != geracao && geracaoAnulada <= gerFio && perfilFio != perfil &&
        st >= 200 && st < 300 && lerToken(r, &novo)) {
      gravarEm(perfilFio, &novo);
      printf("[floppy] approval for profile %d arrived after the switch; saved to its file\n", perfilFio);
      fflush(stdout);
    }
  } else if (st >= 200 && st < 300 && lerToken(r, &novo)) {
    credGer++;
    cred = novo;
    gravarEm(perfil, &cred);
    estado = FLP_LIGADO;
    userCode[0] = url[0] = devCode[0] = 0;
    printf("[floppy] linked on profile %d\n", perfil);
    fflush(stdout);
  } else {
    erroCodigo(r, ec, sizeof ec);
    if (!strcmp(ec, "authorization_pending")) falhas = 0;
    else if (!strcmp(ec, "slow_down")) { falhas = 0; passoMs += 5000u; if (passoMs > 60000u) passoMs = 60000u; }
    else if (!strcmp(ec, "access_denied")) { snprintf(erro, sizeof erro, "%s", i18n("acesso negado no Floppy")); estado = FLP_ERRO; }
    else if (!strcmp(ec, "expired_token") || erroDefinitivo(ec)) {
      snprintf(erro, sizeof erro, "%s", i18n("o código expirou")); estado = FLP_ERRO;
    } else if (st >= 400 && st < 500 && st != 408 && st != 429 && ++falhas >= FLP_FALHAS_MAX) {
      snprintf(erro, sizeof erro, i18n("sem resposta do Floppy (HTTP %d)"), st); estado = FLP_ERRO;
    } else {
      printf("[floppy] poll without a useful answer (HTTP %d); still waiting\n", st);
      fflush(stdout);
    }
  }
  memset(&novo, 0, sizeof novo);
  fioPronto = 1;
  pthread_mutex_unlock(&trava);
  free(r);
  return NULL;
}

// Called with `trava` held; the new thread waits for it before touching state.
static void soltar(void *(*rotina)(void *)) {
  pthread_t t;
  if (fioVivo) return;
  fioPronto = 0;
  gerFio = geracao;
  perfilFio = perfil;
  if (pthread_create(&t, NULL, rotina, NULL) == 0) { pthread_detach(t); fioVivo = 1; }
  else { snprintf(erro, sizeof erro, i18n("sem resposta do Floppy (HTTP %d)"), 0); estado = FLP_ERRO; }
}

void floppy_comecar(const char *entrada) {
  pthread_mutex_lock(&trava);
  if (estado != FLP_PEDINDO && estado != FLP_AGUARDANDO) {
    snprintf(pedEntrada, sizeof pedEntrada, "%s", entrada ? entrada : "");
    erro[0] = userCode[0] = url[0] = 0;
    comecouMs = 0;
    estado = FLP_PEDINDO;
    soltar(fioPedir);
  }
  pthread_mutex_unlock(&trava);
}

void floppy_passo(unsigned agoraMs) {
  pthread_mutex_lock(&trava);
  if (fioVivo && fioPronto) { fioVivo = 0; fioPronto = 0; }
  if (fioVivo) goto fim;
  if (estado == FLP_PEDINDO && pedEntrada[0]) { soltar(fioPedir); goto fim; }
  if (estado != FLP_AGUARDANDO) goto fim;
  ultimoAgora = agoraMs;
  if (!comecouMs) { comecouMs = agoraMs ? agoraMs : 1; proximoPoll = agoraMs + passoMs; }
  if (agoraMs - comecouMs > limiteMs) {
    snprintf(erro, sizeof erro, "%s", i18n("o código expirou"));
    estado = FLP_ERRO;
    goto fim;
  }
  if (agoraMs >= proximoPoll) {
    proximoPoll = agoraMs + passoMs;
    soltar(fioPoll);
  }
fim:
  pthread_mutex_unlock(&trava);
}

void floppy_cancelar(void) {
  pthread_mutex_lock(&trava);
  if (estado == FLP_PEDINDO || estado == FLP_AGUARDANDO || estado == FLP_ERRO) {
    geracao++;
    geracaoAnulada = geracao;
    userCode[0] = url[0] = devCode[0] = 0;
    memset(pedEntrada, 0, sizeof pedEntrada);
    estado = cred.acesso[0] ? FLP_LIGADO : FLP_PARADO;
  }
  pthread_mutex_unlock(&trava);
}

static void *fioRevogar(void *u) {
  FlpCred *c = (FlpCred *)u;
  char form[1400], t2[1000], c2[200], *r;
  int st;
  escapar(c->renova[0] ? c->renova : c->acesso, t2, sizeof t2);
  escapar(c->cliente, c2, sizeof c2);
  snprintf(form, sizeof form, "token=%s&client_id=%s", t2, c2);
  r = postarForm(c->base, "/oauth/revoke", form, &st);
  printf("[floppy] revoke: HTTP %d\n", st);
  fflush(stdout);
  free(r);
  memset(form, 0, sizeof form); memset(t2, 0, sizeof t2);
  memset(c, 0, sizeof *c);
  free(c);
  return NULL;
}

void floppy_desconectar(void) {
  FlpCred *velho = NULL;
  pthread_mutex_lock(&trava);
  geracao++;
  geracaoAnulada = geracao;
  credGer++;
  // Only OAuth clients can be revoked; an app token is managed in Floppy.
  if (cred.acesso[0] && cred.cliente[0] && (velho = malloc(sizeof *velho))) *velho = cred;
  { FlpCred so; memset(&so, 0, sizeof so);
    snprintf(so.base, sizeof so.base, "%s", cred.base);   // keep the address for next time
    memset(&cred, 0, sizeof cred);
    cred = so;
    gravarEm(perfil, &cred); }
  userCode[0] = url[0] = devCode[0] = erro[0] = 0;
  estado = FLP_PARADO;
  pthread_mutex_unlock(&trava);
  if (velho) {
    pthread_t t;
    if (pthread_create(&t, NULL, fioRevogar, velho) == 0) pthread_detach(t);
    else { memset(velho, 0, sizeof *velho); free(velho); }
  }
}

void floppy_esquecer(void) {
  int p;
  pthread_mutex_lock(&trava);
  geracao++;
  geracaoAnulada = geracao;
  credGer++;
  memset(&cred, 0, sizeof cred);
  for (p = 0; p <= FLP_PERFIS; p++) dados_apagar(arq(p).s);
  userCode[0] = url[0] = devCode[0] = erro[0] = 0;
  estado = FLP_PARADO;
  perfil = 1;
  pthread_mutex_unlock(&trava);
}

// ---------------------------------------------------------------- write queue

typedef struct {
  char corpo[FLP_CORPO];
  char rotulo[96];
  unsigned long long ger;
  int perfil;  // profile that produced the event
  char ligacao[32];   // sign-in it belongs to
  int marca;   // manual gesture or stop: one retry after 1 s on 0/429/5xx
} FlpPedido;

static pthread_mutex_t travaFila = PTHREAD_MUTEX_INITIALIZER;
static FlpPedido fila[FLP_FILA];
static int filaIni, filaN, filaFio, filaOcupado;
static FlpScrEstado scr;

static void eventoId(char *dst, size_t tam, const char *tipo) {
  unsigned char b[8] = {0};
  FILE *f = fopen("/dev/urandom", "rb");
  if (!f || fread(b, 1, sizeof b, f) != sizeof b) {
    unsigned long long x = (unsigned long long)time(NULL) ^ ((unsigned long long)clock() << 20) ^
                           (unsigned long long)(size_t)dst;
    for (int i = 0; i < 8; i++) { b[i] = (unsigned char)(x >> (i * 8)); }
  }
  if (f) fclose(f);
  snprintf(dst, tam, "nuviofy-%s-%02x%02x%02x%02x%02x%02x%02x%02x", tipo,
           b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
}

// *recusado = the answer is Floppy refusing the token itself (401, or 403 with
// its JSON "...token..." detail), not a proxy or a permission page.
static int enviarCom(const FlpCred *c, const char *corpo, int *st, int *recusado) {
  char u[320], aut[700], *r;
  const char *cab[4];
  snprintf(u, sizeof u, "%s/api/v1/scrobble/", c->base);
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", c->acesso);
  cab[0] = aut; cab[1] = "Accept: application/json"; cab[2] = FLP_UA; cab[3] = NULL;
  r = rede_postar_st(u, 20, cab, corpo, st);
  memset(aut, 0, sizeof aut);
  *recusado = *st == 401;
  if (*st >= 400 && r && r[0]) {
    char det[160] = "";
    js_texto(r, r + strlen(r), "detail", det, sizeof det);
    if (det[0]) printf("[floppy] server said: %s\n", det);
    for (char *k = det; *k; k++) *k = (char)tolower((unsigned char)*k);
    if (*st == 403 && strstr(det, "token")) *recusado = 1;
  }
  free(r);
  return *st >= 200 && *st < 300;
}

// Credentials for an event: the active ones when nothing changed since it was
// queued, otherwise those saved in the file of the profile that produced it
// (the user switched profile right after leaving the player). Sign-out and
// forget empty that file, so nothing is sent for them.
static int credCopiar(const FlpPedido *p, FlpCred *c) {
  int ok;
  pthread_mutex_lock(&trava);
  if (p->ger == credGer) { *c = cred; ok = cred.acesso[0] != 0; }
  else { lerDe(p->perfil, c); ok = c->acesso[0] && c->base[0] && !strcmp(c->ligacao, p->ligacao); }
  pthread_mutex_unlock(&trava);
  return ok;
}

// A renewed token goes where the old one was: the active state, or the file of
// a profile that is no longer active, when that file still holds the old token.
static void credPublicar(const FlpPedido *p, const char *renovaVelho, const FlpCred *c) {
  pthread_mutex_lock(&trava);
  if (p->ger == credGer) { cred = *c; gravarEm(perfil, &cred); }
  else {
    FlpCred f;
    lerDe(p->perfil, &f);
    if (f.acesso[0] && !strcmp(f.renova, renovaVelho)) gravarEm(p->perfil, c);
    memset(&f, 0, sizeof f);
  }
  pthread_mutex_unlock(&trava);
}

static void credRecusada(const FlpPedido *p, const char *acessoVelho) {
  FlpCred so, f;
  pthread_mutex_lock(&trava);
  memset(&so, 0, sizeof so);
  if (p->ger == credGer) {
    snprintf(so.base, sizeof so.base, "%s", cred.base);
    cred = so;
    credGer++;
    gravarEm(perfil, &cred);
    if (estado == FLP_LIGADO) estado = FLP_PARADO;   // a sign-in in progress keeps going
  } else {
    lerDe(p->perfil, &f);
    if (f.acesso[0] && !strcmp(f.acesso, acessoVelho)) {
      snprintf(so.base, sizeof so.base, "%s", f.base);
      gravarEm(p->perfil, &so);
    }
    memset(&f, 0, sizeof f);
  }
  printf("[floppy] Floppy refused the saved sign-in of profile %d; sign in again from Settings\n", p->perfil);
  fflush(stdout);
  pthread_mutex_unlock(&trava);
}

static void enviarPedido(const FlpPedido *p) {
  FlpCred c;
  char velho[600];
  int st = 0, ok, tentativa, recusado = 0;
  if (!credCopiar(p, &c)) return;   // signed out or forgotten
  if (c.renova[0] && c.expira && (long long)time(NULL) >= c.expira - FLP_RENOVA_MARGEM_S) {
    int rv;
    snprintf(velho, sizeof velho, "%s", c.renova);
    rv = renovar(&c);
    if (rv > 0) credPublicar(p, velho, &c);
    else if (rv < 0) { credRecusada(p, c.acesso); memset(&c, 0, sizeof c); memset(velho, 0, sizeof velho); return; }
  }
  ok = enviarCom(&c, p->corpo, &st, &recusado);
  if (!ok && (st == 401 || st == 403)) {
    if (c.renova[0]) {
      int rv;
      snprintf(velho, sizeof velho, "%s", c.renova);
      rv = renovar(&c);
      if (rv > 0) { credPublicar(p, velho, &c); ok = enviarCom(&c, p->corpo, &st, &recusado); }
      else if (rv < 0) credRecusada(p, c.acesso);
    } else if (recusado) credRecusada(p, c.acesso);   // app token revoked, or expired without refresh
  }
  memset(velho, 0, sizeof velho);
  for (tentativa = 0; !ok && p->marca && tentativa < 1 &&
       (st == 0 || st == 429 || st >= 500); tentativa++) {
    usleep(1000 * 1000);
    ok = enviarCom(&c, p->corpo, &st, &recusado);
  }
  printf("[floppy] %s: %s (HTTP %d)\n", p->rotulo, ok ? "ok" : "failed", st);
  fflush(stdout);
  memset(&c, 0, sizeof c);
}

static void *fioFila(void *u) {
  (void)u;
  for (;;) {
    FlpPedido p;
    pthread_mutex_lock(&travaFila);
    if (!filaN) { filaFio = 0; filaOcupado = 0; pthread_mutex_unlock(&travaFila); return NULL; }
    p = fila[filaIni];
    memset(&fila[filaIni], 0, sizeof fila[filaIni]);
    filaIni = (filaIni + 1) % FLP_FILA;
    filaN--;
    filaOcupado = 1;
    pthread_mutex_unlock(&travaFila);
    enviarPedido(&p);
    memset(&p, 0, sizeof p);
  }
}

static int enfileirar(const char *corpo, const char *rotulo, int marca) {
  FlpPedido *p;
  unsigned long long ger;
  int pf;
  char lig[32];
  pthread_mutex_lock(&trava);
  ger = cred.acesso[0] ? credGer : 0;
  pf = perfil;
  snprintf(lig, sizeof lig, "%s", cred.ligacao);
  pthread_mutex_unlock(&trava);
  if (!ger) return 0;
  pthread_mutex_lock(&travaFila);
  if (filaN == FLP_FILA) {
    // Full (server down for a long time): drop the oldest start or pause, which
    // only feed the Now Playing card; stops and marks go only when nothing else is left.
    int k, alvo = 0;
    for (k = 0; k < filaN; k++)
      if (!fila[(filaIni + k) % FLP_FILA].marca) { alvo = k; break; }
    for (; alvo > 0; alvo--) {
      int a = (filaIni + alvo) % FLP_FILA, b = (filaIni + alvo - 1) % FLP_FILA;
      fila[a] = fila[b];
    }
    memset(&fila[filaIni], 0, sizeof fila[filaIni]);
    filaIni = (filaIni + 1) % FLP_FILA;
    filaN--;
    printf("[floppy] queue full; one event dropped\n");
  }
  p = &fila[(filaIni + filaN) % FLP_FILA];
  snprintf(p->corpo, sizeof p->corpo, "%s", corpo);
  snprintf(p->rotulo, sizeof p->rotulo, "%s", rotulo);
  p->ger = ger;
  p->perfil = pf;
  snprintf(p->ligacao, sizeof p->ligacao, "%s", lig);
  p->marca = marca;
  filaN++;
  if (!filaFio) {
    pthread_t t;
    filaFio = 1;
    if (pthread_create(&t, NULL, fioFila, NULL) == 0) pthread_detach(t);
    else { filaFio = 0; filaN--; pthread_mutex_unlock(&travaFila); return 0; }
  }
  pthread_mutex_unlock(&travaFila);
  return 1;
}

int floppy_scrobble(int evento, const char *id, long tmdb, const char *titulo,
                    double posSeg, double durSeg, double assistidoSeg, int assistiu) {
  char corpo[FLP_CORPO], ev[64], rot[96], imdb[32];
  int acao, t, e;
  double pct;
  (void)assistiu;
  if (!floppy_ativo() || !id || !idPartes(id, imdb, sizeof imdb, &t, &e) ||
      !isfinite(posSeg) || !isfinite(durSeg) || !isfinite(assistidoSeg) ||
      durSeg < 120.0 || assistidoSeg < 5.0) {
    if (evento == SCR_EV_SAIU) { pthread_mutex_lock(&travaFila); scr.ativo = 0; pthread_mutex_unlock(&travaFila); }
    return SCR_NADA;
  }
  pct = 100.0 * posSeg / durSeg;
  pthread_mutex_lock(&travaFila);
  acao = floppy_decidir(&scr, evento, id, pct);
  pthread_mutex_unlock(&travaFila);
  if (acao == SCR_NADA) return SCR_NADA;
  ev[0] = 0;
  if (acao == SCR_STOP) eventoId(ev, sizeof ev, "stop");
  if (!floppy_corpo(corpo, sizeof corpo, acao == SCR_START ? "start" : acao == SCR_PAUSE ? "pause" : "stop",
                    id, tmdb, titulo, pct, durSeg, 0, ev, NULL))
    return SCR_NADA;
  snprintf(rot, sizeof rot, "%s %s %.1f%%", scrobble_nome(acao), id, pct);
  return enfileirar(corpo, rot, acao == SCR_STOP) ? acao : SCR_NADA;
}

static void agoraIso(char *dst, size_t tam) {
  time_t t = time(NULL);
  struct tm g;
  gmtime_r(&t, &g);
  strftime(dst, tam, "%Y-%m-%dT%H:%M:%SZ", &g);
}

void floppy_visto_episodios(const char *imdb, const char *titulo, const VistoPar *pares,
                            int n, int visto) {
  char quando[32], id[64], ev[96], corpo[FLP_CORPO], rot[96];
  int i;
  if (!floppy_ativo() || !imdb || !pares) return;
  agoraIso(quando, sizeof quando);
  for (i = 0; i < n; i++) {
    snprintf(id, sizeof id, "%.*s:%d:%d", (int)strcspn(imdb, ":"), imdb,
             pares[i].temporada, pares[i].episodio);
    eventoId(ev, sizeof ev, visto ? "mark" : "unmark");
    if (!floppy_corpo(corpo, sizeof corpo, visto ? "stop" : "unwatch", id, 0, titulo,
                      100.0, 0.0, visto, ev, quando))
      continue;
    snprintf(rot, sizeof rot, "%s %s", visto ? "mark" : "unmark", id);
    enfileirar(corpo, rot, 1);
  }
}

void floppy_visto_titulo(const char *imdb, const char *tipo, const char *titulo, int visto) {
  char quando[32], ev[96], corpo[FLP_CORPO], rot[96], id[64];
  if (!floppy_ativo() || !imdb) return;
  if (tipo && strcmp(tipo, "movie")) {
    // A whole series has no single Floppy event; episode marks go one by one.
    printf("[floppy] whole-series mark not sent (%s)\n", imdb);
    fflush(stdout);
    return;
  }
  snprintf(id, sizeof id, "%.*s", (int)strcspn(imdb, ":"), imdb);
  agoraIso(quando, sizeof quando);
  eventoId(ev, sizeof ev, visto ? "mark" : "unmark");
  if (!floppy_corpo(corpo, sizeof corpo, visto ? "stop" : "unwatch", id, 0, titulo,
                    100.0, 0.0, visto, ev, quando))
    return;
  snprintf(rot, sizeof rot, "%s %s", visto ? "mark" : "unmark", id);
  enfileirar(corpo, rot, 1);
}

void floppy_drenar(unsigned ms) {
  unsigned i;
  for (i = 0; i < ms / 20; i++) {
    int livre;
    pthread_mutex_lock(&travaFila);
    livre = !filaN && !filaOcupado;
    pthread_mutex_unlock(&travaFila);
    if (livre) return;
    usleep(20 * 1000);
  }
}

// ---------------------------------------------------------------- reads
// Casa (2026-12-12): Floppy as a read source. Same credentials, same renewal and
// same refusal handling as the write queue; nothing here writes to the server.

// GET with the bearer token. *recusado = Floppy refusing the token itself.
static char *pegarCom(const FlpCred *c, const char *caminho, int *st, int *recusado) {
  char u[460], aut[700], *r;
  const char *cab[4];
  snprintf(u, sizeof u, "%s%s", c->base, caminho);
  snprintf(aut, sizeof aut, "Authorization: Bearer %s", c->acesso);
  cab[0] = aut; cab[1] = "Accept: application/json"; cab[2] = FLP_UA; cab[3] = NULL;
  r = rede_baixar_st(u, 20, cab, st);
  memset(aut, 0, sizeof aut);
  *recusado = *st == 401;
  if (*st == 403 && r) {
    char det[160] = "";
    js_texto(r, r + strlen(r), "detail", det, sizeof det);
    for (char *k = det; *k; k++) *k = (char)tolower((unsigned char)*k);
    if (strstr(det, "token")) *recusado = 1;
  }
  return r;
}

char *floppy_pegar(const char *caminho, int *st) {
  FlpPedido p;
  FlpCred c;
  char velho[600], *r;
  int recusado = 0, mudou, rv;
  *st = 0;
  if (!caminho || caminho[0] != '/') return NULL;
  memset(&p, 0, sizeof p);
  pthread_mutex_lock(&trava);
  p.ger = credGer; p.perfil = perfil;
  snprintf(p.ligacao, sizeof p.ligacao, "%s", cred.ligacao);
  pthread_mutex_unlock(&trava);
  if (!credCopiar(&p, &c) || !c.base[0]) return NULL;   // not linked: no request at all
  if (c.renova[0] && c.expira && (long long)time(NULL) >= c.expira - FLP_RENOVA_MARGEM_S) {
    snprintf(velho, sizeof velho, "%s", c.renova);
    rv = renovar(&c);
    if (rv > 0) credPublicar(&p, velho, &c);
    else if (rv < 0) { credRecusada(&p, c.acesso); memset(&c, 0, sizeof c); memset(velho, 0, sizeof velho); return NULL; }
  }
  r = pegarCom(&c, caminho, st, &recusado);
  if ((*st == 401 || *st == 403) && (c.renova[0] || recusado)) {
    free(r); r = NULL;
    if (c.renova[0]) {
      snprintf(velho, sizeof velho, "%s", c.renova);
      rv = renovar(&c);
      if (rv > 0) { credPublicar(&p, velho, &c); r = pegarCom(&c, caminho, st, &recusado); }
      else if (rv < 0) credRecusada(&p, c.acesso);
    } else credRecusada(&p, c.acesso);
  }
  memset(velho, 0, sizeof velho);
  memset(&c, 0, sizeof c);
  // A profile switch, sign-out or refusal bumped credGer: that answer is not ours any more.
  pthread_mutex_lock(&trava);
  mudou = p.ger != credGer;
  pthread_mutex_unlock(&trava);
  if (mudou || *st < 200 || *st >= 300 || !r || strlen(r) > FLP_LER_MAX) {
    free(r);
    if (mudou) *st = 0;
    return NULL;
  }
  return r;
}

// Depth-1 object value of `chave` inside the object [ini,fim).
static int objeto(const char *ini, const char *fim, const char *chave, const char **oi, const char **of) {
  size_t n = strlen(chave);
  int prof = 0;
  for (const char *p = ini; p && p < fim && *p; p++) {
    if (*p == '"') {
      const char *a = ++p;
      while (p < fim && *p && *p != '"') p += (*p == '\\' && p[1]) ? 2 : 1;
      if (prof == 1 && (size_t)(p - a) == n && !strncmp(a, chave, n)) {
        const char *v = p + 1;
        while (v < fim && (unsigned char)*v <= ' ') v++;
        if (v < fim && *v == ':') {
          for (v++; v < fim && (unsigned char)*v <= ' '; v++) ;
          if (v < fim && *v == '{') { *oi = v; *of = js_fim(v); return 1; }
        }
      }
    } else if (*p == '{' || *p == '[') prof++;
    else if (*p == '}' || *p == ']') prof--;
  }
  return 0;
}

// Floppy writes ids as strings ("tmdb":"1399"); accept numbers too.
static long idNum(const char *i, const char *f, const char *chave) {
  char t[24] = "";
  if (js_texto(i, f, chave, t, sizeof t)) return atol(t);
  return (long)js_num(i, f, chave, 0.0);
}

// imdb ("tt...") and tmdb of the ids object inside [i,f); 1 when something identifies the title.
static int lerIds(const char *i, const char *f, CatItem *d, char *imdb, size_t tam) {
  const char *ii, *ife;
  imdb[0] = 0;
  if (!objeto(i, f, "ids", &ii, &ife)) return 0;
  js_texto(ii, ife, "imdb", imdb, tam);
  if (imdb[0] != 't' || imdb[1] != 't' || !imdb[2]) imdb[0] = 0;
  d->tmdb = idNum(ii, ife, "tmdb");
  return imdb[0] || d->tmdb > 0;
}

// One title in "Floppy" form: id "tt1" or "tt1:S:E"; with no imdb the id stays empty.
static void montarId(CatItem *d, const char *imdb, int ep) {
  if (!imdb[0]) { d->imdb[0] = 0; return; }
  if (ep) snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, d->temporada, d->episodio);
  else snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
}

int floppy_ler_progresso(const char *json, CatItem *dst, int max) {
  int n = 0;
  if (!json || !dst) return 0;
  for (const char *p = js_array(json, NULL, "results"); p && *p == '{' && n < max; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    CatItem *d = &dst[n];
    char tipo[16] = "", imdb[24], quando[40] = "", tit[160] = "", serie[160] = "";
    double pos = js_num(p, f, "position_seconds", 0.0), dur = js_num(p, f, "duration_seconds", 0.0);
    int ep;
    memset(d, 0, sizeof *d);
    js_texto_raiz_em(p, f, "media_type", tipo, sizeof tipo);
    ep = !strcmp(tipo, "episode");
    if (!ep && strcmp(tipo, "movie")) continue;   // anime and the rest: not supported here
    // Casa (2026-12-12): for an episode "ids" names the EPISODE, not the show; read as the show it never
    // matched the account's record and the series appeared twice in Continue watching. The show is
    // media_id (TMDB), which resolverTmdb turns into its imdb.
    { char mid[24] = "", src[16] = "";
      js_texto_raiz_em(p, f, "media_id", mid, sizeof mid);
      js_texto_raiz_em(p, f, "source", src, sizeof src);
      if (ep && mid[0]) {
        imdb[0] = 0;
        d->tmdb = !strcmp(src, "tmdb") ? atol(mid) : 0;
        if (d->tmdb <= 0) continue;
      } else if (!lerIds(p, f, d, imdb, sizeof imdb)) continue; }
    if (dur < 60.0 || pos <= 0.0) continue;       // same floor as the local records
    d->progresso = (int)(100.0 * pos / dur);
    js_texto_raiz_em(p, f, "title", tit, sizeof tit);
    js_texto_raiz_em(p, f, "series_title", serie, sizeof serie);
    if (ep) {
      d->temporada = (int)js_num(p, f, "season_number", -1.0);
      d->episodio = (int)js_num(p, f, "episode_number", 0.0);
      if (d->temporada < 0 || d->episodio <= 0) continue;
      snprintf(d->titulo, sizeof d->titulo, "%s", serie[0] ? serie : tit);
      if (serie[0]) snprintf(d->nomeEpisodio, sizeof d->nomeEpisodio, "%s", tit);
      snprintf(d->tipo, sizeof d->tipo, "series");
      snprintf(d->genero, sizeof d->genero, "%s", i18n("Programa de TV"));
    } else {
      snprintf(d->titulo, sizeof d->titulo, "%s", tit);
      snprintf(d->tipo, sizeof d->tipo, "movie");
      snprintf(d->genero, sizeof d->genero, "%s", i18n("Filme"));
    }
    montarId(d, imdb, ep);
    if (js_texto_raiz_em(p, f, "updated_at", quando, sizeof quando)) d->retomadoMs = js_ms_iso(quando);
    n++;
  }
  return n;
}

int floppy_ler_midia(const char *json, int serie, int proximo, CatItem *dst, int max) {
  int n = 0;
  if (!json || !dst) return 0;
  for (const char *p = js_array(json, NULL, "results"); p && *p == '{' && n < max; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p), *ii, *ife, *ei, *efe;
    CatItem *d = &dst[n];
    char imdb[24], quando[40] = "";
    memset(d, 0, sizeof *d);
    if (!objeto(p, f, "item", &ii, &ife) || !lerIds(ii, ife, d, imdb, sizeof imdb)) continue;
    js_texto_raiz_em(ii, ife, "title", d->titulo, sizeof d->titulo);
    if (!d->titulo[0]) continue;
    snprintf(d->tipo, sizeof d->tipo, "%s", serie ? "series" : "movie");
    snprintf(d->genero, sizeof d->genero, "%s", i18n(serie ? "Programa de TV" : "Filme"));
    if (proximo) {
      if (!serie || !objeto(p, f, "next_episode", &ei, &efe)) continue;
      d->temporada = (int)js_num(ei, efe, "season_number", -1.0);
      d->episodio = (int)js_num(ei, efe, "episode_number", 0.0);
      if (d->temporada < 0 || d->episodio <= 0) continue;
      js_texto_raiz_em(ei, efe, "title", d->nomeEpisodio, sizeof d->nomeEpisodio);
      montarId(d, imdb, 1);
      // progress 0 = "up next"; the order in the row comes from the last activity.
      if (!js_texto_raiz_em(p, f, "progressed_at", quando, sizeof quando))
        js_texto_raiz_em(p, f, "updated_at", quando, sizeof quando);
      d->retomadoMs = js_ms_iso(quando);
    } else {
      montarId(d, imdb, 0);
      d->naLista = 1;
      d->listaFontes = 1u << AJ_SALVOS_FLOPPY;
    }
    n++;
  }
  return n;
}
