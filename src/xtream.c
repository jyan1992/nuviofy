#include "xtream.h"
#include "iptvid.h"
int ajustes_livetv_formato(void);  // ajustes.h pulls in SDL; the xtream test does not
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "perfis.h"
#include "perfisessao.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <strings.h>
#include <time.h>
#include <limits.h>

#define XT_ARQ_FMT   "xtream-p%d.txt"
#define XT_PRAZO_S   20
#define XT_PRAZO_LISTA_S 60

#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif
// Xtream proxy only on Tizen (see chamar). NV_XTREAM_PROXY_TESTE turns the branch on
// in a native build so tests/xtream.sh can check the assembled url without emcc.
#if defined(__EMSCRIPTEN__) || defined(NV_XTREAM_PROXY_TESTE)
#define XT_PROXY 1
#else
#define XT_PROXY 0
#endif

// --- registration -------------------------------------------------------------
// The same design as stalker.c: a lock for the registration, read by the guide
// thread and the drawing thread (Ajustes shows the server), reloaded when the
// active profile changes.
typedef struct FonteContexto {
  unsigned sid; struct FonteContexto *proximo;
  char servidor_[256];
  char usuario_[96];
  char senha_[96];
  int perfilLido_;
  int lido_;
  NvPerfilSessao sessaoLida_;
  XtreamConta conta_;
  int formatoOk_;
  int conexoesModo_; // 0 Auto, 1 On, 2 Off; belongs to this account.
  int autoLimitada_; // Keep the login decision until this account/profile changes.
  int ultimaFalha_, ultimoHttp_, ultimoTotal_;
  int retryAfterUltimo_;
  pthread_mutex_t trava_;
} FonteContexto;
#define IPTV_CTX_INICIALIZAR(c) do { (c)->perfilLido_ = -1; (c)->formatoOk_ = -1; pthread_mutex_init(&(c)->trava_, NULL); } while (0)
#define IPTV_CTX_EMERGENCIA { .sid = UINT_MAX, .perfilLido_ = -1, .formatoOk_ = -1, .trava_ = PTHREAD_MUTEX_INITIALIZER }
// NV_TPK40: rebuild this unit with pthread storage (tools/tpk.sh).
#include "iptvcontexto.inc"
#define ultimoHttp (contexto()->ultimoHttp_)
#define ultimoTotal (contexto()->ultimoTotal_)
#define ultimaFalha (contexto()->ultimaFalha_)
#define retryAfterUltimo (contexto()->retryAfterUltimo_)
#define servidor (contexto()->servidor_ )
#define usuario (contexto()->usuario_ )
#define senha (contexto()->senha_ )
#define perfilLido (contexto()->perfilLido_ )
#define lido (contexto()->lido_ )
#define sessaoLida (contexto()->sessaoLida_ )
#define conta (contexto()->conta_ )
#define formatoOk (contexto()->formatoOk_ )
#define conexoesModo (contexto()->conexoesModo_ )
#define autoLimitada (contexto()->autoLimitada_ )
#define trava (contexto()->trava_ )

static const char *arquivo(void) {
  FonteFio *f = fonteFio();
  if (contexto()->sid) snprintf(f->nome, sizeof f->nome, "xtream-p%d-s%u.txt", perfis_ativo(), contexto()->sid);
  else snprintf(f->nome, sizeof f->nome, XT_ARQ_FMT, perfis_ativo());
  return f->nome;
}

// Casa (2026-12-11): channels with catch-up of this source, one "stream_id<TAB>days" per line.
static void arquivoCatchup(char *nome, size_t n) {
  if (contexto()->sid) snprintf(nome, n, "xtream-arq-p%d-s%u.txt", perfis_ativo(), contexto()->sid);
  else snprintf(nome, n, "xtream-arq-p%d.txt", perfis_ativo());
}

// "meu.servidor.tv:8080", "http://meu.servidor.tv:8080/", "https://x/y" all
// become "<esquema>://<host[:porta]>". Without a scheme, http: is what the vast
// majority of Xtream providers deliver, and port 8080 has no TLS behind it.
static void normalizarServidor(const char *entrada, char *dst, unsigned tam) {
  const char *p = entrada ? entrada : "";
  const char *esquema = "http://";
  const char *barra;
  char host[256];
  unsigned n;
  while (*p == ' ') p++;
  if (!strncmp(p, "http://", 7)) p += 7;
  else if (!strncmp(p, "https://", 8)) { p += 8; esquema = "https://"; }
  barra = strchr(p, '/');
  n = barra ? (unsigned)(barra - p) : (unsigned)strlen(p);
  if (n >= sizeof host) n = sizeof host - 1;
  memcpy(host, p, n); host[n] = 0;
  while (n > 0 && (host[n - 1] == '/' || host[n - 1] == ' ')) host[--n] = 0;
  if (!n) { dst[0] = 0; return; }
  snprintf(dst, tam, "%s%s", esquema, host);
}

static void carregarTravado(void) {
  int p = perfis_ativo();
  char *b, *linha, *fim;
  NvPerfilSessao sessao = nv_perfil_sessao_ler();
  if (lido && p == perfilLido && sessao == sessaoLida) return;
  perfilLido = p; sessaoLida = sessao; lido = 1;
  servidor[0] = usuario[0] = senha[0] = 0;
  memset(&conta, 0, sizeof conta); formatoOk = -1; conexoesModo = autoLimitada = 0;
  b = dados_ler(arquivo());
  if (!b) return;
  for (linha = b; *linha; linha = fim) {
    char *sep;
    fim = strchr(linha, '\n');
    if (fim) *fim++ = 0; else fim = linha + strlen(linha);
    if (linha[0] == '#' || !linha[0]) continue;
    sep = strchr(linha, '\t');
    if (!sep) continue;
    *sep++ = 0;
    if (!strcmp(linha, "servidor")) snprintf(servidor, sizeof servidor, "%s", sep);
    else if (!strcmp(linha, "usuario")) snprintf(usuario, sizeof usuario, "%s", sep);
    else if (!strcmp(linha, "senha")) snprintf(senha, sizeof senha, "%s", sep);
    else if (!strcmp(linha, "conexoesModo")) {
      int m = atoi(sep); conexoesModo = m >= 0 && m <= 2 ? m : 0;
    }
  }
  free(b);
}

void xtream_carregar(void) {
  pthread_mutex_lock(&trava);
  carregarTravado();
  pthread_mutex_unlock(&trava);
}

static int gravar(void) {
  char txt[640];
  snprintf(txt, sizeof txt,
           "# CREDENCIAL. Usuario e senha do Xtream vao dentro de toda URL de\n"
           "# canal: valem como a assinatura. Nao versionar, nao empacotar, nao\n"
           "# colar em issue nem em log.\n"
           "servidor\t%s\nusuario\t%s\nsenha\t%s\nconexoesModo\t%d\n", servidor, usuario, senha, conexoesModo);
  return dados_gravar(arquivo(), txt);
}

// Casa (2026-12-18): the file is "key<TAB>value" lines, and the one-field setters took the keyboard text as is: a
// pasted value with a newline (phone keyboard, remote app) wrote extra lines into it. Tabs and line breaks are dropped
// here, as xtream_conta_definir already refuses them.
static void semControle(char *dst, size_t n, const char *src) {
  size_t k = 0;
  if (!n) return;
  for (; src && *src && k + 1 < n; src++)
    if (*src != '\r' && *src != '\n' && *src != '\t') dst[k++] = *src;
  dst[k] = 0;
}

// Three setters, not one: the screen edits one field at a time, and a single setter
// would force it to read the password in clear just to rewrite it when the server
// changes.
int xtream_definir_servidor(const char *s) {
  pthread_mutex_lock(&trava);
  carregarTravado();
  char anterior[sizeof servidor];memcpy(anterior,servidor,sizeof anterior);
  { char limpo[sizeof servidor]; semControle(limpo, sizeof limpo, s); normalizarServidor(limpo, servidor, sizeof servidor); }
  int ok=gravar();
  if(!ok)memcpy(servidor,anterior,sizeof anterior);
  else { autoLimitada = 0; memset(&conta, 0, sizeof conta); }
  pthread_mutex_unlock(&trava);
  return ok;
}
int xtream_conta_definir(const char *s,const char *u,const char *p) {
  if(!s || strlen(s)>=sizeof servidor || strpbrk(s,"\r\n\t") || !u || !*u || !p || !*p || strlen(u)>=sizeof usuario || strlen(p)>=sizeof senha ||
     strpbrk(u,"\r\n\t") || strpbrk(p,"\r\n\t"))return 0;
  char normal[sizeof servidor];normalizarServidor(s,normal,sizeof normal);if(!normal[0])return 0;
  pthread_mutex_lock(&trava);carregarTravado();
  char antigoS[sizeof servidor],antigoU[sizeof usuario],antigoP[sizeof senha];
  memcpy(antigoS,servidor,sizeof antigoS);memcpy(antigoU,usuario,sizeof antigoU);memcpy(antigoP,senha,sizeof antigoP);
  snprintf(servidor,sizeof servidor,"%s",normal);snprintf(usuario,sizeof usuario,"%s",u);snprintf(senha,sizeof senha,"%s",p);
  int atual=nv_perfil_sessao_travar(sessaoLida),ok=atual && gravar();
  if(atual)nv_perfil_sessao_destravar();
  if(!ok) { memcpy(servidor,antigoS,sizeof antigoS);memcpy(usuario,antigoU,sizeof antigoU);memcpy(senha,antigoP,sizeof antigoP); }
  else { autoLimitada=0; memset(&conta,0,sizeof conta);formatoOk=-1; }
  memset(antigoP,0,sizeof antigoP);pthread_mutex_unlock(&trava);return ok;
}
void xtream_definir_usuario(const char *u) {
  pthread_mutex_lock(&trava);
  carregarTravado();
  autoLimitada = 0; memset(&conta, 0, sizeof conta);
  semControle(usuario, sizeof usuario, u);
  gravar();
  pthread_mutex_unlock(&trava);
}
void xtream_definir_senha(const char *s) {
  pthread_mutex_lock(&trava);
  carregarTravado();
  autoLimitada = 0; memset(&conta, 0, sizeof conta);
  semControle(senha, sizeof senha, s);
  gravar();
  pthread_mutex_unlock(&trava);
}

void xtream_esquecer(void) {
  pthread_mutex_lock(&trava);
  dados_apagar(arquivo());
  conexoesModo = autoLimitada = 0; memset(&conta, 0, sizeof conta); formatoOk = -1;
  servidor[0] = usuario[0] = senha[0] = 0;
  lido = 1; perfilLido = perfis_ativo();
  pthread_mutex_unlock(&trava);
}

int xtream_configurado(void) {
  int ok;
  pthread_mutex_lock(&trava);
  carregarTravado();
  ok = servidor[0] && usuario[0] && senha[0];
  pthread_mutex_unlock(&trava);
  return ok;
}

const char *xtream_servidor_curto(void) {
  static char curto[128];
  const char *p;
  pthread_mutex_lock(&trava);
  carregarTravado();
  p = servidor;
  if (!strncmp(p, "http://", 7)) p += 7;
  else if (!strncmp(p, "https://", 8)) p += 8;
  snprintf(curto, sizeof curto, "%s", p[0] ? p : "-");
  pthread_mutex_unlock(&trava);
  return curto;
}

const char *xtream_usuario(void) {
  static char u[96];
  pthread_mutex_lock(&trava);
  carregarTravado();
  snprintf(u, sizeof u, "%s", usuario[0] ? usuario : "-");
  pthread_mutex_unlock(&trava);
  return u;
}

const char *xtream_senha_mascarada(void) {
  static char m[64];
  size_t n, k = 0;
  pthread_mutex_lock(&trava);
  carregarTravado();
  n = strlen(senha);
  if (!n) snprintf(m, sizeof m, "-");
  else {
    // "•" is 3 bytes in UTF-8; up to 12 dots, which is what fits on the line and already
    // says "there is a password" without saying how long it is.
    if (n > 12) n = 12;
    for (; n; n--) { m[k++] = (char)0xe2; m[k++] = (char)0x80; m[k++] = (char)0xa2; }
    m[k] = 0;
  }
  pthread_mutex_unlock(&trava);
  return m;
}

int xtream_conexoes_modo(void) {
  int m;
  pthread_mutex_lock(&trava); carregarTravado(); m = conexoesModo;
  pthread_mutex_unlock(&trava); return m;
}
void xtream_definir_conexoes_modo(int m) {
  if (m < 0 || m > 2) return;
  pthread_mutex_lock(&trava); carregarTravado(); conexoesModo = m; gravar();
  pthread_mutex_unlock(&trava);
}
static int limitadaTravado(void) {
  return conexoesModo == 1 || (conexoesModo == 0 && autoLimitada);
}
int xtream_conexoes_limitadas(void) {
  int on;
  pthread_mutex_lock(&trava); carregarTravado(); on = limitadaTravado();
  pthread_mutex_unlock(&trava); return on;
}
int xtream_url_limitada(const char *url) {
  int on = 0;
  pthread_mutex_lock(&trava); carregarTravado();
  if (url && servidor[0] && limitadaTravado()) {
    size_t n = strlen(servidor);
    if (!strncmp(url, servidor, n) && (!strncmp(url + n, "/live/", 6) ||
        !strncmp(url + n, "/movie/", 7) || !strncmp(url + n, "/series/", 8) ||
        !strncmp(url + n, "/timeshift/", 11))) on = 1;
  }
  pthread_mutex_unlock(&trava); return on;
}

// --- rede ---------------------------------------------------------------
static void urlenc(const char *s, char *dst, unsigned tam) {
  static const char *HEX = "0123456789ABCDEF";
  unsigned k = 0;
  if (!tam) return;
  for (; s && *s && k + 4 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
      dst[k++] = (char)c;
    else { dst[k++] = '%'; dst[k++] = HEX[c >> 4]; dst[k++] = HEX[c & 15]; }
  }
  dst[k] = 0;
}

// Copy of the registration under the lock and the call outside it: a 2 MB answer
// (a server with 20 thousand channels) must not hold the Ajustes screen.
//
// WITH THE HTTP STATUS (#158). The first version returned only the body: 401, 403,
// 458, 429, Cloudflare HTML pages and timeouts all arrived as NULL, and the log said
// "nao respondeu" for any of them. Now the call returns the body even on 4xx/5xx and
// the code in *status (0 = there was no answer at all); the caller decides what is
// an error.
//
// IN SERIES. The Xtream panels answer 429 to bursts (the #158 research cites 7
// parallel calls knocking over an XUI panel), and now there are two threads that
// talk to it: the guide's (list) and the short grid (xtream_epg_curto). A single lock
// for the Xtream network makes the two of them wait their turn.
static pthread_mutex_t travaRede = PTHREAD_MUTEX_INITIALIZER;
// Retry-After of the last request to the panel (s; 0 = none came). xtepg.c reads it
// after a 429.

static char *chamarSt(const char *acao, int prazo, int *status, NvPerfilSessao sessao) {
  char srv[256], u[300], s[300], url[1100];
  char *r;
  int st = 0;
  if (status) *status = 0;
  pthread_mutex_lock(&trava);
  if (!nv_perfil_sessao_travar(sessao)) { pthread_mutex_unlock(&trava); return NULL; }
  carregarTravado();
  snprintf(srv, sizeof srv, "%s", servidor);
  urlenc(usuario, u, sizeof u);
  urlenc(senha, s, sizeof s);
  nv_perfil_sessao_destravar();
  pthread_mutex_unlock(&trava);
  if (!srv[0] || !u[0] || !s[0]) return NULL;
  if (acao && acao[0])
    snprintf(url, sizeof url, "%s/player_api.php?username=%s&password=%s&action=%s",
             srv, u, s, acao);
  else
    snprintf(url, sizeof url, "%s/player_api.php?username=%s&password=%s", srv, u, s);
  pthread_mutex_lock(&travaRede);
  if (!nv_perfil_sessao_atual(sessao)) { pthread_mutex_unlock(&travaRede); return NULL; }
#if XT_PROXY
  // SAMSUNG (#112): Tizen's Chromium blocks EVERY `http://` that leaves the app (log
  // D1 1647, 1.4.1: the list died here with the panel answering CORS), and almost every
  // Xtream panel is http. The recommendations service (https) relays only the
  // player_api.php, see servidor/recomendacoes/src/xtream.js, which also says what it
  // sees (the credential in transit, never stored or logged). https:// stays direct:
  // it has no block and needs no third party in the middle. The VIDEO does NOT go
  // through there: xtream_url goes straight to AVPlay. Without NV_REC_URL in the build
  // it stays as before (direct, and it fails).
  //
  // POST WITH THE URL IN THE BODY, not GET ?u=: with GET, `wrangler tail` printed the
  // entry url with user and password (measured on deploy 748f61f7). text/plain is a
  // "simple" CORS type: no preflight.
  if (NV_REC_URL[0] && !strncmp(srv, "http://", 7)) {
    static const char *const cab[] = { "Content-Type: text/plain", NULL };
    char via[300];
    snprintf(via, sizeof via, "%s/v1/xtream", NV_REC_URL);
    r = rede_postar_st(via, prazo, cab, url, &st);
    pthread_mutex_unlock(&travaRede);
    if (!nv_perfil_sessao_atual(sessao)) { free(r); return NULL; }
    if (status) *status = st;
    return r;
  }
#endif
  r = rede_baixar_st_retry(url, prazo, NULL, &st, &retryAfterUltimo);
  pthread_mutex_unlock(&travaRede);
  if (!nv_perfil_sessao_atual(sessao)) { free(r); return NULL; }
  if (status) *status = st;
  return r;
}
#define retryCanal (fonteFio()->retry)
int xtream_ultimo_retry_after(void) { return retryCanal; }

// What came in the body, for the log and for the screen: JSON (starts with { or [),
// HTML page (Cloudflare, error panel, captive portal) or nothing.
enum { XC_VAZIO, XC_JSON, XC_HTML, XC_OUTRO };
static int classificar(const char *c) {
  if (!c) return XC_VAZIO;
  if ((unsigned char)c[0] == 0xEF && (unsigned char)c[1] == 0xBB && (unsigned char)c[2] == 0xBF) c += 3;
  while (*c && (unsigned char)*c <= ' ') c++;
  if (!*c) return XC_VAZIO;
  if (*c == '{' || *c == '[') return XC_JSON;
  if (*c == '<') return XC_HTML;
  return XC_OUTRO;
}
static const char *nomeClasse(int k) {
  return k == XC_JSON ? "JSON" : k == XC_HTML ? "pagina HTML" : k == XC_VAZIO ? "vazio" : "texto";
}
static const char *pulaBom(const char *c) {
  if (c && (unsigned char)c[0] == 0xEF && (unsigned char)c[1] == 0xBB && (unsigned char)c[2] == 0xBF) c += 3;
  while (c && *c && (unsigned char)*c <= ' ') c++;
  return c;
}

// The old contract (body only on 2xx), for callers that do not need the code.
static char *chamar(const char *acao, NvPerfilSessao sessao) {
  int st = 0;
  char *r = chamarSt(acao, XT_PRAZO_S, &st, sessao);
  if (r && st >= 400) { free(r); r = NULL; }
  return r;
}

// --- canais -------------------------------------------------------------
typedef struct { char id[24]; char nome[64]; int ordem; } XtCat;

// A field the server sends sometimes as text ("5") and sometimes as a number (5):
// try both. This is the case of category_id and stream_id, depending on the panel.
static int campoTextoOuNumero(const char *ini, const char *fim, const char *chave,
                              char *dst, unsigned tam) {
  double v;
  if (js_texto(ini, fim, chave, dst, tam) && dst[0]) return 1;
  v = js_num(ini, fim, chave, -1.0);
  if (v < 0.0) { dst[0] = 0; return 0; }
  snprintf(dst, tam, "%.0f", v);
  return 1;
}

static int compararCategorias(const void *aa, const void *bb) {
  const XtCat *a = aa, *b = bb;
  int c = strcmp(a->id, b->id);
  return c ? c : (a->ordem > b->ordem) - (a->ordem < b->ordem);
}
static XtCat *lerCategorias(int *quantos, NvPerfilSessao sessao) {
  char *corpo = chamar("get_live_categories", sessao);
  const char *p = corpo ? js_raiz_array(corpo) : NULL;
  XtCat *cats = NULL;
  int n = 0, cap = 0;
  *quantos = 0;
  while (p && *p) {
    const char *fim = js_fim(p);
    XtCat c = {0};
    if (!fim) break;
    if (campoTextoOuNumero(p, fim, "category_id", c.id, sizeof c.id) &&
        js_texto(p, fim, "category_name", c.nome, sizeof c.nome)) {
      if (n == cap) {
        if (cap > INT_MAX / 2) break;
        int nova = cap ? cap * 2 : 64;
        if ((size_t)nova > SIZE_MAX / sizeof *cats) break;
        XtCat *tmp = realloc(cats, (size_t)nova * sizeof *cats);
        if (!tmp) { printf("[xtream] memoria insuficiente para categorias\n"); break; }
        cats = tmp; cap = nova;
      }
      c.ordem = n; cats[n++] = c;
    }
    p = js_prox(fim);
  }
  free(corpo);
  if (n > 1) qsort(cats, (size_t)n, sizeof *cats, compararCategorias);
  *quantos = n;
  return cats;
}

// Written only by the guide thread (the only one that calls xtream_canais) and read
// by the same thread before publishing: no lock needed.

int xtream_ultimo_total(void) { return ultimoTotal; }
int xtream_ultima_falha(void) { return ultimaFalha; }
int xtream_ultimo_http(void) { return ultimoHttp; }

static int contaLerSessao(XtreamConta *out, NvPerfilSessao sessao);

static int catIndice(const XtCat *cats, int n, const char *id) {
  // Categories are sorted by ID; preserve the first panel definition.
  int lo = 0, hi = n;
  while (lo < hi) {
    int m = lo + (hi - lo) / 2;
    if (strcmp(cats[m].id, id) < 0) lo = m + 1;
    else hi = m;
  }
  return lo < n && !strcmp(cats[lo].id, id) ? lo : -1;
}

// Stream channels without a full XtreamCanal vector. Each call owns its
// category/count buffers so different accounts can load concurrently.
int xtream_canais_cb_sessao(void (*cat)(const char *nome, int ordem, int n, void *u),
                     XtreamCb cb, void *u, int *totalOut, uint64_t sessao) {
  XtCat *cats;
  int *contagens, *ordem;
  int nCat, n = 0, total = 0, st = 0, classe, i, passo;
  char *corpo;
  const char *p, *ini;
  char *arqBuf = NULL; size_t arqLen = 0, arqCap = 0;
  int cortada = 0;   // Casa (2026-12-11): the callback stopped early: the catch-up file would be partial
  ultimaFalha = XT_OK; ultimoHttp = 0; ultimoTotal = 0;
  if (totalOut) *totalOut = 0;
  if (!nv_perfil_sessao_atual(sessao) || !xtream_configurado() || !cb) return 0;
  // The account BEFORE the list: it is small, and what it says (expired, screens in
  // use, formats) is what the screen needs when the list fails. With no answer here
  // the list is still tried: the login may have dropped due to a timeout.
  { XtreamConta c; contaLerSessao(&c, sessao); }
  cats = lerCategorias(&nCat, sessao);
  // LONGER TIMEOUT ONLY FOR THE LIST. get_live_streams from a European provider goes
  // past 7 MB (#158 research); 20 s on a slow panel runs out before the end.
  corpo = chamarSt("get_live_streams", XT_PRAZO_LISTA_S, &st, sessao);
  ultimoHttp = st;
  classe = classificar(corpo);
  if (!corpo || st == 0) {
    printf("[xtream] servidor nao respondeu a lista de canais\n");
    ultimaFalha = XT_SEM_RESPOSTA;
    free(corpo); free(cats);
    return 0;
  }
  if (st >= 400) {
    // 401/403 with the right credential means the provider is blocking (IP, UA, account);
    // 458 is the screen limit; 429 is a burst. The number goes to the screen.
    printf("[xtream] lista de canais: HTTP %d (%s, %ld B)\n", st, nomeClasse(classe),
           (long)strlen(corpo));
    ultimaFalha = (strstr(corpo, "\"auth\":0") || st == 401) ? XT_RECUSOU
                : (st == 502 || st == 504) ? XT_SEM_RESPOSTA : XT_HTTP;
    free(corpo); free(cats);
    return 0;
  }
  // A wrong credential is not "[]": the server answers {"user_info":{"auth":0}} or an
  // error page. An HTML page (WAF, Cloudflare, captive portal) is NOT "wrong password".
  p = pulaBom(corpo);
  if (*p != '[') {
    if (strstr(corpo, "\"auth\":0")) {
      printf("[xtream] servidor recusou a credencial (auth 0)\n");
      ultimaFalha = XT_RECUSOU;
    } else {
      printf("[xtream] lista de canais: HTTP %d mas %s em vez da lista (%ld B)\n",
             st, nomeClasse(classe), (long)strlen(corpo));
      ultimaFalha = classe == XC_HTML ? XT_PAGINA : XT_SEM_RESPOSTA;
    }
    free(corpo); free(cats);
    return 0;
  }
  contagens = calloc((size_t)nCat + 1, sizeof *contagens);
  ordem = malloc((size_t)(nCat ? nCat : 1) * sizeof *ordem);
  if (!contagens || !ordem) { free(contagens); free(ordem); free(corpo); free(cats); return 0; }
  for (i = 0; i < nCat; i++) ordem[cats[i].ordem] = i;
  ini = p + 1;
  // Step 0 counts per category (the guide decides before receiving a channel); step 1
  // delivers. Reading the JSON twice costs less than keeping the whole list.
  for (passo = 0; passo < 2; passo++) {
    int parar = 0;
    if (passo == 1 && cat) {
      for (i = 0; i < nCat; i++) { int j = ordem[i]; cat(cats[j].nome, i, contagens[j], u); }
      if (contagens[nCat]) cat("Outros", nCat, contagens[nCat], u);
    }
    p = ini;
    while (nv_perfil_sessao_atual(sessao) && p && *p && !parar) {
      const char *fim;
      char sid[24], cid[24], num[16];
      XtreamCanal c;
      while (*p && (unsigned char)*p <= ' ') p++;
      if (*p == ',') { p++; continue; }
      if (*p != '{') break;
      fim = js_fim(p);
      if (!fim) break;
      if (campoTextoOuNumero(p, fim, "stream_id", sid, sizeof sid) &&
          js_texto(p, fim, "name", c.nome, sizeof c.nome) && c.nome[0]) {
        int ci;
        if (!campoTextoOuNumero(p, fim, "category_id", cid, sizeof cid)) cid[0] = 0;
        ci = catIndice(cats, nCat, cid);
        if (passo == 0) { contagens[ci >= 0 ? ci : nCat]++; total++; }
        else {
          XtreamItem it;
          char arq[8];
          memset(&it, 0, sizeof it);
          snprintf(c.id, sizeof c.id, "xtream:%s", sid);
          c.logo[0] = c.epgId[0] = 0;
          js_texto(p, fim, "stream_icon", c.logo, sizeof c.logo);
          // Trim panel whitespace; invalid URLs must allow guide fallbacks.
          { char *s = c.logo, *e;
            while (*s && (unsigned char)*s <= ' ') s++;
            e = s + strlen(s);
            while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
            if (strncmp(s, "http://", 7) && strncmp(s, "https://", 8)) *s = 0;
            memmove(c.logo, s, strlen(s) + 1); }
          js_texto(p, fim, "epg_channel_id", c.epgId, sizeof c.epgId);
          it.id = c.id; it.nome = c.nome; it.logo = c.logo; it.epgId = c.epgId;
          it.categoria = ci >= 0 ? cats[ci].nome : "Outros";
          it.catOrdem = ci >= 0 ? cats[ci].ordem : nCat;
          it.semCategoria = ci < 0;
          it.num = campoTextoOuNumero(p, fim, "num", num, sizeof num) ? atoi(num) : 0;
          it.arquivo = campoTextoOuNumero(p, fim, "tv_archive", arq, sizeof arq) && atoi(arq) > 0;
          it.arquivoDias = campoTextoOuNumero(p, fim, "tv_archive_duration", arq, sizeof arq) ? atoi(arq) : 0;
          if (it.arquivo) {   // Casa (2026-12-11): remember catch-up channels (see arquivoCatchup)
            if (arqLen + 40 > arqCap) {
              char *no = realloc(arqBuf, arqCap ? arqCap * 2 : 1024);
              if (no) { arqBuf = no; arqCap = arqCap ? arqCap * 2 : 1024; }
            }
            if (arqLen + 40 <= arqCap)
              arqLen += (size_t)snprintf(arqBuf + arqLen, arqCap - arqLen, "%s\t%d\n", sid,
                                         it.arquivoDias > 0 ? it.arquivoDias : 1);
          }
          if (it.epgId[0]) n++;
          if (!cb(&it, u)) parar = cortada = 1;
        }
      }
      p = js_prox(fim);
    }
  }
  free(ordem); free(contagens); free(corpo); free(cats);
  if (nv_perfil_sessao_atual(sessao) && !cortada) {
    char nome[64];
    arquivoCatchup(nome, sizeof nome);
    if (arqLen) {
      // The panel's clock offset goes with it: a guide opened from cache never reads the account.
      char *txt = malloc(arqLen + 32);
      XtreamConta c;
      pthread_mutex_lock(&trava); c = conta; pthread_mutex_unlock(&trava);
      if (txt) {
        if (c.valido && c.fusoConhecido) snprintf(txt, arqLen + 32, "#fuso\t%ld\n%s", c.fusoSeg, arqBuf);
        else snprintf(txt, arqLen + 32, "%s", arqBuf);
        dados_gravar(nome, txt); free(txt);
      }
    } else dados_apagar(nome);
  }
  free(arqBuf);
  ultimoTotal = total;
  // Counts only: server, user and password do not go into the log (registro.c draws
  // the stdout on screen).
  printf("[xtream] %d canal(is) em %d categoria(s), %d com epg_channel_id\n", total, nCat, n);
  if (totalOut) *totalOut = total;
  return total;
}

int xtream_canais_cb(void (*cat)(const char *, int, int, void *),
                     XtreamCb cb, void *u, int *totalOut) {
  return xtream_canais_cb_sessao(cat, cb, u, totalOut, nv_perfil_sessao_ler());
}

typedef struct { XtreamCanal *v; int n, max, total; } XtVetor;
static int xtNoVetor(const XtreamItem *c, void *u) {
  XtVetor *x = u;
  x->total++;
  if (x->n >= x->max) return 1;
  memset(&x->v[x->n], 0, sizeof x->v[0]);
  snprintf(x->v[x->n].id, sizeof x->v[0].id, "%s", c->id);
  snprintf(x->v[x->n].nome, sizeof x->v[0].nome, "%s", c->nome);
  snprintf(x->v[x->n].logo, sizeof x->v[0].logo, "%s", c->logo);
  snprintf(x->v[x->n].categoria, sizeof x->v[0].categoria, "%s", c->categoria);
  snprintf(x->v[x->n].epgId, sizeof x->v[0].epgId, "%s", c->epgId);
  x->n++;
  return 1;
}
int xtream_canais_sessao(XtreamCanal *saida, int max, uint64_t sessao) {
  XtVetor x;
  if (!nv_perfil_sessao_atual(sessao)) return 0;
  if (!saida || max < 1) return 0;
  x.v = saida; x.n = 0; x.max = max; x.total = 0;
  xtream_canais_cb_sessao(NULL, xtNoVetor, &x, NULL, sessao);
  if (x.total > x.n)
    printf("[xtream] lista cortada: %d de %d canais cabem no guia\n", x.n, x.total);
  return nv_perfil_sessao_atual(sessao) ? x.n : 0;
}
int xtream_canais(XtreamCanal *saida, int max) {
  return xtream_canais_sessao(saida, max, nv_perfil_sessao_ler());
}

// --- reproducao ---------------------------------------------------------
int xtream_e_id(const char *id) {
  return iptvid_ler("xtream:", id, NULL, NULL, 0);
}

int xtream_url_xmltv(char *url, unsigned n) {
  char u[300], s[300];
  if (!url || n < 2) return 0;
  url[0] = 0;
  pthread_mutex_lock(&trava);
  carregarTravado();
  if (!servidor[0] || !usuario[0] || !senha[0]) { pthread_mutex_unlock(&trava); return 0; }
#ifdef __EMSCRIPTEN__
  // Tizen's Chromium blocks http:// (see chamar), and the recommendations service proxy
  // only relays player_api.php: the provider's grid only comes when the panel is https.
  if (strncmp(servidor, "https://", 8)) { pthread_mutex_unlock(&trava); return 0; }
#endif
  urlenc(usuario, u, sizeof u);
  urlenc(senha, s, sizeof s);
  // Casa (11/12/2026): prev_days=1 asks for the programmes that already ended in the last
  // 24 h, the most the guide scrolls back for catch-up. Dispatcharr exports none by default
  // (its prev_days is 0); other XC panels ignore the parameter.
  snprintf(url, n, "%s/xmltv.php?username=%s&password=%s&prev_days=1", servidor, u, s);
  pthread_mutex_unlock(&trava);
  return 1;
}

// --- account (#158) -----------------------------------------------------------
// player_api.php WITHOUT an action returns user_info (auth, status, exp_date,
// active_cons, max_connections, allowed_output_formats) and server_info. That is what
// lets the screen say "account expired", "2 of 2 screens in use" or "this server only
// delivers .ts" instead of "the channel did not open". The panels send almost
// everything as TEXT ("active_cons":"2"), some as a number: read both.
// `conta`, declared with the registration, belongs to the session that produced it.

static int intDe(const char *ini, const char *fim, const char *chave, int padrao) {
  char b[32];
  if (!campoTextoOuNumero(ini, fim, chave, b, sizeof b) || !b[0]) return padrao;
  if (b[0] < '0' || b[0] > '9') return padrao;
  return atoi(b);
}

int xtream_conta_parse(const char *json, XtreamConta *c) {
  const char *u, *fim;
  char b[32];
  if (!c) return 0;
  memset(c, 0, sizeof *c);
  c->conexoes = c->maxConexoes = -1;
  if (!json) return 0;
  u = strstr(json, "\"user_info\"");
  if (!u) return 0;
  u = strchr(u, '{');
  if (!u || !(fim = js_fim(u))) return 0;
  c->valido = 1;
  c->auth = intDe(u, fim, "auth", 0);
  js_texto(u, fim, "status", c->status, sizeof c->status);
  if (campoTextoOuNumero(u, fim, "exp_date", b, sizeof b) && b[0] >= '0' && b[0] <= '9')
    c->expira = atoll(b);
  c->conexoes = intDe(u, fim, "active_cons", -1);
  c->maxConexoes = intDe(u, fim, "max_connections", -1);
  c->teste = intDe(u, fim, "is_trial", 0);
  { const char *f = strstr(u, "\"allowed_output_formats\"");
    if (f && f < fim && (f = strchr(f, '[')) && f < fim) {
      const char *g = strchr(f, ']');
      if (g && g < fim) {
        char lista[128];
        size_t k = (size_t)(g - f);
        if (k >= sizeof lista) k = sizeof lista - 1;
        memcpy(lista, f, k); lista[k] = 0;
        c->formatosDeclarados = 1;
        c->temM3u8 = strstr(lista, "\"m3u8\"") != NULL;
        c->temTs = strstr(lista, "\"ts\"") != NULL;
      }
    } }
  // Casa (2026-12-11): the panel's clock. Timeshift URLs carry the start in the SERVER's
  // local time; time_now (local) minus timestamp_now (UTC) is that offset. Rounded to
  // the quarter hour: the two fields are read a moment apart on slow panels.
  { const char *s = strstr(json, "\"server_info\""), *sf;
    char tn[40], ts[32];
    if (s && (s = strchr(s, '{')) && (sf = js_fim(s)) &&
        js_texto(s, sf, "time_now", tn, sizeof tn) &&
        campoTextoOuNumero(s, sf, "timestamp_now", ts, sizeof ts) && ts[0] >= '0' && ts[0] <= '9') {
      struct tm t; memset(&t, 0, sizeof t);
      if (sscanf(tn, "%d-%d-%d %d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday,
                 &t.tm_hour, &t.tm_min, &t.tm_sec) == 6) {
        long d;
        t.tm_year -= 1900; t.tm_mon -= 1;
        d = (long)(timegm(&t) - (time_t)atoll(ts));
        d = (d >= 0 ? d + 450 : d - 450) / 900 * 900;
        if (d >= -14 * 3600 && d <= 14 * 3600) { c->fusoConhecido = 1; c->fusoSeg = d; }
      }
    } }
  return 1;
}

static int contaLerSessao(XtreamConta *out, NvPerfilSessao sessao) {
  XtreamConta c;
  int st = 0, classe;
  rede_limpar_erro();   // an early return in chamarSt must not show an older request's error
  char *corpo = chamarSt("", XT_PRAZO_S, &st, sessao);
  // Casa (2026-12-15): a Reddit user saw only "HTTP 0" for his panel; the transport error (DNS, refused, timeout,
  // TLS) is read right away, on this thread, before any other request overwrites it.
  const char *errTxt = rede_ultimo_erro();
  int curlErr = !st && errTxt && !strncmp(errTxt, "curl ", 5) ? atoi(errTxt + 5) : 0;
  if (!nv_perfil_sessao_atual(sessao)) {
    free(corpo); if (out) memset(out, 0, sizeof *out); return 0;
  }
  classe = classificar(corpo);
  if (!xtream_conta_parse(corpo, &c)) {
    memset(&c, 0, sizeof c);
    c.conexoes = c.maxConexoes = -1;
  }
  c.http = st;
  c.curl = curlErr;
  // One line, with nothing about the person: it is the first thing to look at in a
  // "does not play" log (expired account, full screens, .ts only).
  if (c.valido)
    printf("[xtream] conta: auth=%d status=%s vence=%lld telas=%d/%d formatos=%s%s%s\n",
           c.auth, c.status[0] ? c.status : "?", c.expira, c.conexoes, c.maxConexoes,
           !c.formatosDeclarados ? "?" : c.temM3u8 ? "m3u8" : "",
           c.formatosDeclarados && c.temM3u8 && c.temTs ? "," : "",
           c.formatosDeclarados && c.temTs ? "ts" : "");
  else
    printf("[xtream] conta: HTTP %d (curl %d), %s sem user_info\n", st, curlErr, nomeClasse(classe));
  fflush(stdout);
  free(corpo);
  pthread_mutex_lock(&trava);
  int atual = nv_perfil_sessao_travar(sessao);
  if (atual) {
    conta = c;
    if (c.valido && c.maxConexoes > 0 && (c.maxConexoes <= 1 || c.conexoes >= c.maxConexoes)) autoLimitada = 1;
    nv_perfil_sessao_destravar();
  }
  pthread_mutex_unlock(&trava);
  if (!atual) { if (out) memset(out, 0, sizeof *out); return 0; }
  if (out) *out = c;
  return c.valido;
}

int xtream_conta_ler(XtreamConta *out) {
  return contaLerSessao(out, nv_perfil_sessao_ler());
}

int xtream_conta(XtreamConta *out) {
  int v;
  pthread_mutex_lock(&trava);
  carregarTravado();
  if (out) *out = conta;
  v = conta.valido;
  pthread_mutex_unlock(&trava);
  return v;
}

int xtream_conta_aviso(const XtreamConta *c, long long agora) {
  if (!c || !c->valido) return XA_NADA;
  if (!c->auth) return XA_RECUSOU;
  if (!strcasecmp(c->status, "Expired") || (c->expira > 0 && c->expira < agora)) return XA_EXPIRADA;
  if (!strcasecmp(c->status, "Banned") || !strcasecmp(c->status, "Disabled")) return XA_DESATIVADA;
  if (c->maxConexoes > 0 && c->conexoes >= c->maxConexoes) return XA_TELAS_CHEIAS;
  if (c->expira > 0 && c->expira - agora < 7LL * 86400) return XA_VENCE_LOGO;
  return XA_NADA;
}

// --- stream format (#158) -----------------------------------------------------------
// .ts FIRST, .m3u8 AFTER (Casa 2026-12-15, was the reverse), and the channel's source list carries both: the channel
// watchdog (app.c) already jumps to the next source when one does not open. What the
// server declares in allowed_output_formats rules: a format it does not declare is
// not tried, unless it declares neither of the two (an old panel, or only "rtmp"), and
// then both are tried.
//
// The format that played stays in memory for the next channels of the session: a
// panel that really delivers only .ts should not cost the .m3u8 timeout on every
// channel switch.
// formatoOk also resets when the registration changes session.

int xtream_formatos(const char *ext[2]) {
  XtreamConta c;
  int m = 1, t = 1, n = 0;
  xtream_conta(&c);
  if (c.valido && c.formatosDeclarados && (c.temM3u8 || c.temTs)) { m = c.temM3u8; t = c.temTs; }
  // AJUSTES CHOICE (Live TV > Formato do Xtream). Asking for a format puts it first EVEN
  // IF the account only declares the other one: many panels serve .m3u8 with
  // allowed_output_formats=["ts"] (#158, a hypothesis to measure in the Live TV
  // diagnostic). The declared one remains as the second source.
  { int pref = ajustes_livetv_formato();
    if (pref == 1) { ext[n++] = "m3u8"; if (t) ext[n++] = "ts"; return n; }
    if (pref == 2) { ext[n++] = "ts"; if (m) ext[n++] = "m3u8"; return n; } }
  // Casa (2026-12-15): Automatic now tries .ts FIRST, like TiviMate and the other IPTV players: a raw TS stream starts
  // as soon as the first keyframe arrives, while HLS waits for the server's first playlist (on Dispatcharr ~1.2-1.4 s of
  // the 1.4-1.6 s channel switch). The .m3u8 stays as the second source, so a panel without .ts still plays (the channel
  // watchdog moves on), and once the .m3u8 is the one that played it goes first for the rest of the session.
  if (formatoOk == 0 && m) { ext[n++] = "m3u8"; if (t) ext[n++] = "ts"; }
  else { if (t) ext[n++] = "ts"; if (m) ext[n++] = "m3u8"; }
  return n;
}

void xtream_formato_funcionou(const char *url) {
  const char *q;
  size_t n;
  if (!url) return;
  q = strchr(url, '?');
  n = q ? (size_t)(q - url) : strlen(url);
  if (n > 3 && !strncmp(url + n - 3, ".ts", 3)) formatoOk = 1;
  else if (n > 5 && !strncmp(url + n - 5, ".m3u8", 5)) formatoOk = 0;
}

static int urlFormato(const char *id, const char *ext, char *url, unsigned n) {
  char u[300], s[300];
  if (!xtream_e_id(id) || !url || n < 2 || !ext || !ext[0]) return 0;
  pthread_mutex_lock(&trava);
  carregarTravado();
  if (!servidor[0] || !usuario[0] || !senha[0]) { pthread_mutex_unlock(&trava); return 0; }
  urlenc(usuario, u, sizeof u);
  urlenc(senha, s, sizeof s);
  snprintf(url, n, "%s/live/%s/%s/%s.%s", servidor, u, s, id + 7, ext);
  pthread_mutex_unlock(&trava);
  return 1;
}

// --- short grid per channel (#158) --------------------------------------------------
// get_short_epg returns the next N programs of ONE channel, without downloading the
// provider's whole XMLTV, which on registration 6311 went past the 32 MB cap and was
// ignored ("grade do provedor: maior que o teto"). Title and description come in
// BASE64; the time is taken from start_timestamp/stop_timestamp (epoch UTC). The
// "start":"2026-09-29 20:00:00" that comes with them is the server's LOCAL time and is
// left out: without the provider's time zone, reading it would get everyone's time wrong.
static int b64v(int c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+' || c == '-') return 62;
  if (c == '/' || c == '_') return 63;
  return -1;
}
static void b64dec(const char *s, char *dst, unsigned tam) {
  unsigned k = 0, bits = 0, acc = 0;
  if (!tam) return;
  for (; *s && k + 1 < tam; s++) {
    int v;
    if (*s == '\\' && s[1] == '/') { s++; v = 63; }    // "\/" do json_encode
    else v = b64v((unsigned char)*s);
    if (v < 0) { if (*s == '=') break; continue; }
    acc = (acc << 6) | (unsigned)v; bits += 6;
    if (bits >= 8) { bits -= 8; dst[k++] = (char)((acc >> bits) & 0xFF); }
  }
  dst[k] = 0;
  // Control becomes space: the title goes straight to the text drawing.
  for (k = 0; dst[k]; k++) if ((unsigned char)dst[k] < ' ') dst[k] = ' ';
}

int xtream_epg_parse(const char *json, XtreamProg *out, int cap) {
  const char *p, *lista;
  int n = 0;
  if (!json || !out || cap < 1) return 0;
  lista = strstr(json, "\"epg_listings\"");
  if (!lista) return 0;
  p = strchr(lista, '[');
  if (!p) return 0;
  p++;
  while (p && *p && n < cap) {
    const char *fim;
    char b[40], tit[400];
    long long ini = 0, fimT = 0;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    fim = js_fim(p);
    if (!fim) break;
    if (campoTextoOuNumero(p, fim, "start_timestamp", b, sizeof b)) ini = atoll(b);
    if (campoTextoOuNumero(p, fim, "stop_timestamp", b, sizeof b)) fimT = atoll(b);
    else if (campoTextoOuNumero(p, fim, "end_timestamp", b, sizeof b)) fimT = atoll(b);
    if (ini > 0 && fimT > ini && js_texto(p, fim, "title", tit, sizeof tit)) {
      out[n].ini = (time_t)ini;
      out[n].fim = (time_t)fimT;
      b64dec(tit, out[n].titulo, sizeof out[n].titulo);
      if (out[n].titulo[0]) n++;
    }
    p = js_prox(fim);
  }
  return n;
}

static int epgCurto(const char *id, XtreamProg *out, int cap, int *status) {
  char acao[128];
  const char *d;
  char *corpo;
  int st = 0, n;
  NvPerfilSessao sessao = nv_perfil_sessao_ler();
  if (status) *status = 0;
  if (!xtream_e_id(id) || !out || cap < 1) return -1;
  // Digits only: the id goes straight into the query.
  for (d = id + 7; *d; d++) if (*d < '0' || *d > '9') return -1;
  if (!id[7]) return -1;
  snprintf(acao, sizeof acao, "get_short_epg&stream_id=%s&limit=%d", id + 7, cap);
  corpo = chamarSt(acao, 6, &st, sessao);
  if (status) *status = st;
  if (!corpo || st == 0 || st >= 400) { free(corpo); return -1; }
  n = xtream_epg_parse(corpo, out, cap);
  free(corpo);
  return nv_perfil_sessao_atual(sessao) ? n : -1;
}

int xtream_url(const char *id, char *url, unsigned n) {
  const char *ext[2];
  // The first format of the order (see xtream_formatos). It was always .m3u8.
  int k = xtream_formatos_canal(id, ext);
  return xtream_url_formato(id, k > 0 ? ext[0] : "m3u8", url, n);
}

void xtream_fonte_selecionar(unsigned id) { atomic_store(&contaEditada, id); }
int xtream_fonte_configurado(unsigned id) {
  unsigned a = usarFonte(id); int r = xtream_configurado(); usarFonte(a); return r;
}
int xtream_fonte_canais(unsigned id, XtreamCanal *out, int max, uint64_t sessao) {
  unsigned a = usarFonte(id); int n = xtream_canais_sessao(out, max, sessao);
  for (int i = 0; i < n; i++) { char original[80]; snprintf(original, sizeof original, "%s", out[i].id);
    if (!iptvid_montar("xtream:", id, original, out[i].id, sizeof out[i].id)) { n = i; break; } }
  usarFonte(a); return n;
}
typedef struct {
  unsigned id;
  void (*cat)(const char *, int, int, void *);
  XtreamCb cb;
  void *u;
} XtFonteFluxo;
static void fonteCategoria(const char *nome, int ordem, int n, void *u) {
  XtFonteFluxo *f = u;
  if (f->cat) f->cat(nome, ordem, n, f->u);
}
static int fonteCanal(const XtreamItem *item, void *u) {
  XtFonteFluxo *f = u;
  XtreamItem c = *item;
  char id[80];
  if (!iptvid_montar("xtream:", f->id, item->id, id, sizeof id)) return 0;
  c.id = id;
  return f->cb(&c, f->u);
}
int xtream_fonte_canais_cb(unsigned id, void (*cat)(const char *, int, int, void *),
                         XtreamCb cb, void *u, int *total, uint64_t sessao) {
  if (!cb) { if (total) *total = 0; return 0; }
  XtFonteFluxo f = {id, cat, cb, u};
  unsigned a = usarFonte(id);
  int n = xtream_canais_cb_sessao(fonteCategoria, fonteCanal, &f, total, sessao);
  usarFonte(a);
  return n;
}
int xtream_fonte_xmltv(unsigned id, char *out, unsigned n) {
  unsigned a = usarFonte(id); int r = xtream_url_xmltv(out, n); usarFonte(a); return r;
}
int xtream_fonte_total(unsigned id) {
  unsigned a = usarFonte(id); int r = xtream_ultimo_total(); usarFonte(a); return r;
}
int xtream_url_formato(const char *id, const char *ext, char *url, unsigned n) {
  unsigned f; char original[80]; if (!iptvid_ler("xtream:", id, &f, original, sizeof original)) return 0;
  unsigned a = usarFonte(f); int r = urlFormato(original, ext, url, n); usarFonte(a); return r;
}
int xtream_epg_curto(const char *id, XtreamProg *out, int max, int *status) {
  unsigned f; char original[80]; if (status) *status = 0;
  if (!iptvid_ler("xtream:", id, &f, original, sizeof original)) return -1;
  unsigned a = usarFonte(f); int r = epgCurto(original, out, max, status); retryCanal = retryAfterUltimo; usarFonte(a); return r;
}
int xtream_formatos_canal(const char *id, const char *ext[2]) {
  unsigned f; if (!iptvid_ler("xtream:", id, &f, NULL, 0)) return 0;
  unsigned a = usarFonte(f); int r = xtream_formatos(ext); usarFonte(a); return r;
}
// Value of the line "<chave>\t<n>" in the catch-up file; 0 = absent.
static int arquivoLinha(const char *chave, long *valor) {
  char nome[64], *b, *q;
  size_t k = strlen(chave);
  int achou = 0;
  arquivoCatchup(nome, sizeof nome);
  if (!k || !(b = dados_ler(nome))) return 0;
  for (q = b; q && *q; q = strchr(q, '\n') ? strchr(q, '\n') + 1 : NULL)
    if (!strncmp(q, chave, k) && q[k] == '\t') { *valor = atol(q + k + 1); achou = 1; break; }
  free(b);
  return achou;
}
static int arquivoDiasTravado(const char *original) {
  long dias = 0;
  if (!xtream_e_id(original) || !arquivoLinha(original + 7, &dias)) return 0;
  return dias > 0 ? (int)dias : 0;
}
int xtream_arquivo_dias(const char *id) {
  unsigned f; char original[80]; int r;
  if (!iptvid_ler("xtream:", id, &f, original, sizeof original)) return 0;
  unsigned a = usarFonte(f);
  pthread_mutex_lock(&trava); carregarTravado(); r = arquivoDiasTravado(original);
  pthread_mutex_unlock(&trava);
  usarFonte(a); return r;
}
// /timeshift/<user>/<pass>/<minutes>/<YYYY-MM-DD:HH-MM>/<stream_id>.ts, the form every
// Xtream panel (and Dispatcharr) answers. The start is in the panel's local time: the
// offset from server_info, or the device's own zone when the panel did not say.
int xtream_url_arquivo(const char *id, time_t ini, int minutos, char *url, unsigned n) {
  unsigned f; char original[80], u[300], s[300], quando[32];
  struct tm t;
  int ok = 0;
  if (!url || n < 2 || minutos < 1 || !iptvid_ler("xtream:", id, &f, original, sizeof original) ||
      !xtream_e_id(original)) return 0;
  unsigned a = usarFonte(f);
  pthread_mutex_lock(&trava);
  carregarTravado();
  if (servidor[0] && usuario[0] && senha[0]) {
    time_t local = ini;
    long fuso = 0;
    if (conta.valido && conta.fusoConhecido) { local += conta.fusoSeg; gmtime_r(&local, &t); }
    else if (arquivoLinha("#fuso", &fuso)) { local += fuso; gmtime_r(&local, &t); }
    else localtime_r(&local, &t);
    strftime(quando, sizeof quando, "%Y-%m-%d:%H-%M", &t);
    urlenc(usuario, u, sizeof u);
    urlenc(senha, s, sizeof s);
    snprintf(url, n, "%s/timeshift/%s/%s/%d/%s/%s.ts", servidor, u, s, minutos, quando, original + 7);
    ok = 1;
  }
  pthread_mutex_unlock(&trava);
  usarFonte(a);
  return ok;
}
int xtream_conta_canal(const char *id, XtreamConta *out) {
  unsigned f; if (!iptvid_ler("xtream:", id, &f, NULL, 0)) return 0;
  unsigned a = usarFonte(f); int r = xtream_conta(out); usarFonte(a); return r;
}
void xtream_formato_canal_funcionou(const char *id, const char *url) {
  unsigned f; if (!iptvid_ler("xtream:", id, &f, NULL, 0)) return;
  unsigned a = usarFonte(f); xtream_formato_funcionou(url); usarFonte(a);
}
void xtream_fonte_esquecer(unsigned id) {
  unsigned a = usarFonte(id); xtream_esquecer(); usarFonte(a);
}
int xtream_fonte_estado(unsigned id, int *http) {
  unsigned a = usarFonte(id); int r = xtream_ultima_falha(); if (http) *http = xtream_ultimo_http(); usarFonte(a); return r;
}

void xtream_fontes_invalidar(void) {
  pthread_mutex_lock(&fontesTrava);
  for(FonteContexto *c=fontesContextos;c;c=c->proximo){ pthread_mutex_lock(&c->trava_); c->lido_=0;
    c->servidor_[0]=c->usuario_[0]=c->senha_[0]=0;memset(&c->conta_,0,sizeof c->conta_);c->formatoOk_=-1;
    c->conexoesModo_=c->autoLimitada_=0;
    pthread_mutex_unlock(&c->trava_); }
  pthread_mutex_unlock(&fontesTrava);
}
