// Casa (06/12/2026): src/floppy.c against a scripted fake Floppy server.
// Only floppy.c, js.c, jsw.c and traktscrobble.c are linked; network, data
// dir and translations are stubs below. No SDL, no real network.
#include "floppy.h"
#include "traktscrobble.h"
#include "ajustes.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int falhas;
#define OK(c, ...) do { if (!(c)) { falhas++; printf("FALHA %s:%d: ", __FILE__, __LINE__); \
  printf(__VA_ARGS__); printf("\n"); } } while (0)

// ---------------------------------------------------------------- stubs
const char *i18n(const char *s) { return s; }

static char arqNome[20][40], arqConteudo[20][2400];
static pthread_mutex_t travaArq = PTHREAD_MUTEX_INITIALIZER;
static int arqAchar(const char *n) {
  for (int i = 0; i < 20; i++) if (!strcmp(arqNome[i], n)) return i;
  return -1;
}
int dados_gravar(const char *nome, const char *buf) {
  pthread_mutex_lock(&travaArq);
  int i = arqAchar(nome);
  if (i < 0) for (i = 0; i < 20 && arqNome[i][0]; i++) {}
  if (i < 20) { snprintf(arqNome[i], sizeof arqNome[i], "%s", nome); snprintf(arqConteudo[i], sizeof arqConteudo[i], "%s", buf); }
  pthread_mutex_unlock(&travaArq);
  return 1;
}
char *dados_ler(const char *nome) {
  char *r = NULL;
  pthread_mutex_lock(&travaArq);
  int i = arqAchar(nome);
  if (i >= 0) r = strdup(arqConteudo[i]);
  pthread_mutex_unlock(&travaArq);
  return r;
}
int dados_apagar(const char *nome) {
  pthread_mutex_lock(&travaArq);
  int i = arqAchar(nome);
  if (i >= 0) arqNome[i][0] = arqConteudo[i][0] = 0;
  pthread_mutex_unlock(&travaArq);
  return 1;
}
void nuvem_url_escapar(const char *v, char *dst, unsigned tam) {
  unsigned o = 0;
  for (; *v && o + 4 < tam; v++) {
    unsigned char c = (unsigned char)*v;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-_.~", c)) dst[o++] = (char)c;
    else o += (unsigned)snprintf(dst + o, tam - o, "%%%02X", c);
  }
  dst[o] = 0;
}

// Fake server: every request is logged; the answer comes from a script of
// (path suffix, status, body) consumed in order for that path.
typedef struct { char caminho[96]; int st; char *corpo; int usado; int atrasoMs; } Resp;
static Resp roteiro[96];
static int nRoteiro;
typedef struct { char url[320], corpo[1500], aut[700]; int get; } Pedido;
static Pedido log_[128];
static int nLog;
static pthread_mutex_t travaRede = PTHREAD_MUTEX_INITIALIZER;

static void responder(const char *caminho, int st, const char *corpo) {
  pthread_mutex_lock(&travaRede);
  Resp *r = &roteiro[nRoteiro++];
  snprintf(r->caminho, sizeof r->caminho, "%s", caminho);
  r->st = st; r->corpo = strdup(corpo); r->usado = 0; r->atrasoMs = 0;
  pthread_mutex_unlock(&travaRede);
}
// Same, answered only after `ms` (the request is logged at once).
static void responderLento(const char *caminho, int st, const char *corpo, int ms) {
  responder(caminho, st, corpo);
  pthread_mutex_lock(&travaRede);
  roteiro[nRoteiro - 1].atrasoMs = ms;
  pthread_mutex_unlock(&travaRede);
}
static char *atender(const char *url, const char *const *cab, const char *corpo, int *st, int get) {
  char *r = NULL;
  int atraso = 0;
  pthread_mutex_lock(&travaRede);
  Pedido *p = &log_[nLog < 128 ? nLog++ : 127];
  snprintf(p->url, sizeof p->url, "%s", url);
  snprintf(p->corpo, sizeof p->corpo, "%s", corpo ? corpo : "");
  p->aut[0] = 0; p->get = get;
  for (int i = 0; cab && cab[i]; i++) if (!strncmp(cab[i], "Authorization:", 14)) snprintf(p->aut, sizeof p->aut, "%s", cab[i]);
  *st = 0;
  for (int i = 0; i < nRoteiro; i++) {
    size_t a = strlen(url), b = strlen(roteiro[i].caminho);
    if (!roteiro[i].usado && a >= b && !strcmp(url + a - b, roteiro[i].caminho)) {
      roteiro[i].usado = 1; *st = roteiro[i].st; r = strdup(roteiro[i].corpo); atraso = roteiro[i].atrasoMs; break;
    }
  }
  pthread_mutex_unlock(&travaRede);
  if (atraso) usleep((useconds_t)atraso * 1000);
  return r;
}
// Stubs of what floppylido.c calls (Casa 2026-12-12). rede_baixar is the TMDB
// external_ids call; it goes through the same fake server and request log.
char *rede_baixar(const char *url, int s) { int st; (void)s; return atender(url, NULL, NULL, &st, 1); }
const char *desc_chave_tmdb(void) { return "KEY"; }
const char *desc_chave_tmdb_reserva(void) { return "KEY"; }
int ajustes_cw_proximo(void) { return 1; }
int ajustes_cw_minimo(void) { return 1; }
int ajustes_cw_concluido(void) { return 90; }
int trakt_enfeitar_lote_sessao(CatItem *v, int n, uint64_t sessao) { (void)v; (void)sessao; return n; }
char *rede_postar_st(const char *url, int s, const char *const *cab, const char *corpo, int *st) { (void)s; return atender(url, cab, corpo, st, 0); }
char *rede_baixar_st(const char *url, int s, const char *const *cab, int *st) { (void)s; return atender(url, cab, NULL, st, 1); }

static void limparRede(void) {
  pthread_mutex_lock(&travaRede);
  nRoteiro = 0; nLog = 0;
  pthread_mutex_unlock(&travaRede);
}
static int nPedidos(void) { pthread_mutex_lock(&travaRede); int n = nLog; pthread_mutex_unlock(&travaRede); return n; }
static Pedido pedido(int i) { pthread_mutex_lock(&travaRede); Pedido p = log_[i]; pthread_mutex_unlock(&travaRede); return p; }

// Drives floppy_passo with a fake clock until estado == alvo (or gives up).
static unsigned relogio = 1000;
static int esperarEstado(FlpEstado alvo, unsigned passoMs) {
  for (int i = 0; i < 4000; i++) {
    floppy_passo(relogio);
    if (floppy_estado() == alvo) return 1;
    relogio += passoMs;
    usleep(1000);
  }
  return 0;
}
static void esperarFila(void) { floppy_drenar(4000); }

// ---------------------------------------------------------------- tests
static void testeBase(void) {
  struct { const char *in, *out; } c[] = {
    { "192.168.1.5:8010", "http://192.168.1.5:8010" },
    { "  192.168.1.5:8010/api/v1/ ", "http://192.168.1.5:8010" },
    { "floppy.example.org", "https://floppy.example.org" },
    { "floppy.example.org/api/", "https://floppy.example.org" },
    { "HTTP://Floppy.Example.org/Sub/api/v1", "http://Floppy.Example.org/Sub" },
    { "mybox:8010", "http://mybox:8010" },
    { "nas.local:8010", "http://nas.local:8010" },
    { "10.0.0.5", "http://10.0.0.5" },
    { "172.20.1.1:8010", "http://172.20.1.1:8010" },
    { "172.32.1.1", "https://172.32.1.1" },
    { "8.8.8.8", "https://8.8.8.8" },
    { "https://192.168.1.5:8010", "https://192.168.1.5:8010" },
    { "ftp://floppy.example.org", NULL },
    { "user@floppy.example.org", NULL },
    { "floppy.example.org:80a", NULL },
    { "", NULL }, { "   ", NULL }, { "/", NULL },
  };
  char d[200];
  for (unsigned i = 0; i < sizeof c / sizeof *c; i++) {
    int ok = floppy_base_normalizar(c[i].in, d, sizeof d);
    if (c[i].out) OK(ok && !strcmp(d, c[i].out), "base '%s' -> '%s' (esperado '%s')", c[i].in, d, c[i].out);
    else OK(!ok && !d[0], "base '%s' devia falhar, deu '%s'", c[i].in, d);
  }
}

static void testeCorpo(void) {
  char d[1400];
  OK(floppy_corpo(d, sizeof d, "start", "tt0111161", 278, "The Shawshank Redemption", 12.345, 8520, 0, NULL, NULL), "corpo filme");
  OK(strstr(d, "\"action\":\"start\"") && strstr(d, "\"media_type\":\"movie\"") &&
     strstr(d, "\"imdb\":\"tt0111161\"") && strstr(d, "\"tmdb\":\"278\"") &&
     strstr(d, "\"title\":\"The Shawshank Redemption\"") && strstr(d, "\"progress_percent\":12.35") &&
     strstr(d, "\"duration_seconds\":8520") && strstr(d, "\"position_seconds\":1052") &&
     !strstr(d, "completed") && !strstr(d, "client_event_id"), "corpo filme: %s", d);
  OK(floppy_corpo(d, sizeof d, "stop", "tt0944947:2:5", 0, "Game of Thrones", 85, 3200, 0, "nuviofy-stop-ab", NULL), "corpo ep");
  OK(strstr(d, "\"media_type\":\"episode\"") && strstr(d, "\"series_title\":\"Game of Thrones\"") &&
     strstr(d, "\"season_number\":2") && strstr(d, "\"episode_number\":5") &&
     strstr(d, "\"completed\":true") && strstr(d, "\"client_event_id\":\"nuviofy-stop-ab\"") &&
     !strstr(d, "tmdb"), "corpo ep: %s", d);
  OK(floppy_corpo(d, sizeof d, "stop", "tt0944947:2:5", 0, NULL, 40, 3200, 0, "x", NULL) &&
     strstr(d, "\"completed\":false") && !strstr(d, "series_title"), "stop 40%%: %s", d);
  OK(floppy_corpo(d, sizeof d, "stop", "tt1", 0, NULL, 100, 0, 1, "m", "2026-12-06T10:00:00Z") &&
     strstr(d, "\"completed\":true") && strstr(d, "\"manual\":true") &&
     strstr(d, "\"played_at\":\"2026-12-06T10:00:00Z\"") && !strstr(d, "progress_percent"), "manual: %s", d);
  OK(floppy_corpo(d, sizeof d, "unwatch", "tt1:1:2", 0, NULL, 100, 0, 0, "u", NULL) &&
     strstr(d, "\"action\":\"unwatch\"") && !strstr(d, "progress") && !strstr(d, "completed"), "unwatch: %s", d);
  OK(floppy_corpo(d, sizeof d, "start", "tt1", 0, "aspas \"e\" barra \\", 5, 100, 0, NULL, NULL) &&
     strstr(d, "aspas \\\"e\\\" barra \\\\"), "escape: %s", d);
  OK(!floppy_corpo(d, sizeof d, "start", "tmdb:123", 0, NULL, 5, 100, 0, NULL, NULL), "id sem imdb");
  OK(!floppy_corpo(d, sizeof d, "start", "tt1:0", 0, NULL, 5, 100, 0, NULL, NULL), "id meio episodio");
  OK(!floppy_corpo(d, 20, "start", "tt0111161", 0, NULL, 5, 100, 0, NULL, NULL) && !d[0], "corpo nao cabe");
}

static void testeDecidir(void) {
  FlpScrEstado s; memset(&s, 0, sizeof s);
  OK(floppy_decidir(&s, SCR_EV_TOCANDO, "tt1", 0) == SCR_START, "start");
  OK(floppy_decidir(&s, SCR_EV_TOCANDO, "tt1", 3) == SCR_NADA, "start repetido");
  OK(floppy_decidir(&s, SCR_EV_PONTO, "tt1", 0.5) == SCR_NADA, "ponto <1%%");
  OK(floppy_decidir(&s, SCR_EV_PONTO, "tt1", 30) == SCR_START, "ponto 30%%");
  OK(floppy_decidir(&s, SCR_EV_PONTO, "tt1", 85) == SCR_NADA, "ponto 85%%");
  OK(floppy_decidir(&s, SCR_EV_PAUSOU, "tt1", 40) == SCR_PAUSE, "pausa");
  OK(floppy_decidir(&s, SCR_EV_PAUSOU, "tt1", 40) == SCR_NADA, "pausa repetida");
  OK(floppy_decidir(&s, SCR_EV_PONTO, "tt1", 41) == SCR_NADA, "ponto em pausa");
  OK(floppy_decidir(&s, SCR_EV_TOCANDO, "tt1", 40) == SCR_START, "retoma");
  OK(floppy_decidir(&s, SCR_EV_SAIU, "tt1", 90) == SCR_STOP, "stop");
  OK(floppy_decidir(&s, SCR_EV_SAIU, "tt1", 90) == SCR_NADA, "stop repetido");
  OK(floppy_decidir(&s, SCR_EV_TOCANDO, "tt1", 0) == SCR_START, "mesmo titulo de novo");
  OK(floppy_decidir(&s, SCR_EV_SAIU, "tt1", 0.4) == SCR_NADA, "saida <1%%");
  OK(floppy_decidir(&s, SCR_EV_TOCANDO, "tt2:1:1", 0) == SCR_START, "outro titulo");
  OK(floppy_decidir(&s, SCR_EV_PAUSOU, "tt1", 50) == SCR_NADA, "pausa de outro id");
  OK(floppy_decidir(&s, SCR_EV_SAIU, "tt2:1:1", 20) == SCR_STOP, "stop apos pausa ignorada");
}

static const char *TOKEN_CURTO = "{\"access_token\":\"A1\",\"token_type\":\"Bearer\",\"refresh_token\":\"R1\",\"expires_in\":30}";

static void testeDispositivo(void) {
  char *arq;
  Pedido p;
  limparRede();
  floppy_carregar_perfil(1);
  OK(!floppy_ativo() && floppy_estado() == FLP_PARADO, "comeca desligado");
  responder("/oauth/register", 201, "{\"client_id\":\"cli 1\",\"client_name\":\"Nuviofy\"}");
  responder("/oauth/device/authorization", 200,
            "{\"device_code\":\"DEV\",\"user_code\":\"ABCD-EFGH\",\"verification_uri\":\"http://192.168.1.5:8010/oauth/device\","
            "\"verification_uri_complete\":\"http://192.168.1.5:8010/oauth/device?user_code=ABCD-EFGH\",\"expires_in\":600,\"interval\":1}");
  responder("/oauth/token", 400, "{\"error\":\"authorization_pending\"}");
  responder("/oauth/token", 400, "{\"error\":\"slow_down\"}");
  responder("/oauth/token", 200, TOKEN_CURTO);
  floppy_comecar("192.168.1.5:8010/api/v1/");
  OK(esperarEstado(FLP_AGUARDANDO, 10), "chega ao codigo (estado %d, erro '%s')", floppy_estado(), floppy_erro());
  floppy_passo(relogio);   // starts the expiry clock
  OK(!strcmp(floppy_codigo(), "ABCD-EFGH"), "user_code '%s'", floppy_codigo());
  OK(strstr(floppy_url(), "user_code=ABCD-EFGH") != NULL, "url '%s'", floppy_url());
  OK(floppy_restante_s() > 590 && floppy_restante_s() <= 600, "restante %d", floppy_restante_s());
  p = pedido(0);
  OK(!strcmp(p.url, "http://192.168.1.5:8010/oauth/register") && !strcmp(p.corpo, "client_name=Nuviofy"), "register %s %s", p.url, p.corpo);
  p = pedido(1);
  OK(!strcmp(p.corpo, "client_id=cli%201"), "device auth corpo '%s'", p.corpo);
  OK(esperarEstado(FLP_LIGADO, 500), "aprovado (estado %d, erro '%s')", floppy_estado(), floppy_erro());
  OK(nPedidos() == 5, "3 polls (%d pedidos)", nPedidos());
  p = pedido(2);
  OK(strstr(p.corpo, "grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code") &&
     strstr(p.corpo, "device_code=DEV") && strstr(p.corpo, "client_id=cli%201"), "poll corpo '%s'", p.corpo);
  OK(floppy_ativo(), "ativo");
  OK(!strcmp(floppy_endereco(), "http://192.168.1.5:8010"), "endereco '%s'", floppy_endereco());
  arq = dados_ler("floppy-p1.txt");
  OK(arq && strstr(arq, "acesso A1") && strstr(arq, "renova R1") && strstr(arq, "cliente cli 1"), "arquivo: %s", arq ? arq : "(nulo)");
  free(arq);
}

static void testeEnvio(void) {
  Pedido p;
  int n;
  // Token expires in 30 s (< 60 s margin): refresh first, then the start.
  limparRede();
  responder("/oauth/token", 200, "{\"access_token\":\"A2\",\"token_type\":\"bearer\",\"expires_in\":3600}");
  responder("/api/v1/scrobble/", 201, "{}");
  OK(floppy_scrobble(SCR_EV_TOCANDO, "tt0944947:1:1", 1399, "Game of Thrones", 600, 3600, 30, 0) == SCR_START, "scrobble start");
  esperarFila();
  OK(nPedidos() == 2, "refresh + start (%d)", nPedidos());
  p = pedido(0);
  OK(strstr(p.corpo, "grant_type=refresh_token") && strstr(p.corpo, "refresh_token=R1") && strstr(p.corpo, "client_id=cli%201"), "refresh corpo '%s'", p.corpo);
  p = pedido(1);
  OK(!strcmp(p.url, "http://192.168.1.5:8010/api/v1/scrobble/") && !strcmp(p.aut, "Authorization: Bearer A2"), "start com A2: %s %s", p.url, p.aut);
  OK(strstr(p.corpo, "\"action\":\"start\"") && strstr(p.corpo, "\"season_number\":1"), "start corpo %s", p.corpo);
  { char *arq = dados_ler("floppy-p1.txt");
    OK(arq && strstr(arq, "acesso A2") && strstr(arq, "renova R1"), "refresh sem refresh_token mantem R1: %s", arq ? arq : "");
    free(arq); }

  // Too short or barely watched: nothing is sent.
  limparRede();
  OK(floppy_scrobble(SCR_EV_PONTO, "tt0944947:1:1", 0, NULL, 30, 100, 30, 0) == SCR_NADA, "trailer curto");
  OK(floppy_scrobble(SCR_EV_PONTO, "tt0944947:1:1", 0, NULL, 30, 3600, 2, 0) == SCR_NADA, "assistiu 2 s");

  // 401 -> refresh -> one retry.
  limparRede();
  responder("/api/v1/scrobble/", 401, "{\"detail\":\"expired\"}");
  responder("/oauth/token", 200, "{\"access_token\":\"A3\",\"refresh_token\":\"R3\",\"expires_in\":3600}");
  responder("/api/v1/scrobble/", 201, "{}");
  OK(floppy_scrobble(SCR_EV_PAUSOU, "tt0944947:1:1", 0, NULL, 900, 3600, 300, 0) == SCR_PAUSE, "pause");
  esperarFila();
  n = nPedidos();
  OK(n == 3, "401, refresh, retry (%d)", n);
  p = pedido(2);
  OK(!strcmp(p.aut, "Authorization: Bearer A3") && strstr(p.corpo, "\"action\":\"pause\""), "retry com A3: %s", p.aut);

  // Exit at 90%: stop with completed:true and an event id.
  limparRede();
  responder("/api/v1/scrobble/", 201, "{}");
  OK(floppy_scrobble(SCR_EV_SAIU, "tt0944947:1:1", 0, NULL, 3240, 3600, 2000, 1) == SCR_STOP, "stop");
  OK(floppy_scrobble(SCR_EV_SAIU, "tt0944947:1:1", 0, NULL, 3240, 3600, 2000, 1) == SCR_NADA, "stop repetido");
  esperarFila();
  p = pedido(0);
  OK(strstr(p.corpo, "\"completed\":true") && strstr(p.corpo, "\"client_event_id\":\"nuviofy-stop-"), "stop corpo %s", p.corpo);

  // Manual marks: one per episode, a movie, a whole series skipped.
  limparRede();
  for (int i = 0; i < 4; i++) responder("/api/v1/scrobble/", 201, "{}");
  { VistoPar pares[2] = { { 1, 2 }, { 1, 3 } };
    floppy_visto_episodios("tt0944947", NULL, pares, 2, 1); }
  floppy_visto_titulo("tt0111161", "movie", NULL, 0);
  floppy_visto_titulo("tt0944947", "series", NULL, 1);
  esperarFila();
  OK(nPedidos() == 3, "2 episodios + 1 filme (%d)", nPedidos());
  p = pedido(0);
  OK(strstr(p.corpo, "\"episode_number\":2") && strstr(p.corpo, "\"manual\":true") && strstr(p.corpo, "\"played_at\":\"") &&
     strstr(p.corpo, "nuviofy-mark-"), "marca ep %s", p.corpo);
  p = pedido(2);
  OK(strstr(p.corpo, "\"action\":\"unwatch\"") && strstr(p.corpo, "\"media_type\":\"movie\"") && strstr(p.corpo, "nuviofy-unmark-"), "desmarca filme %s", p.corpo);

  // Manual mark with a 503: one retry after 1 s.
  limparRede();
  responder("/api/v1/scrobble/", 503, "");
  responder("/api/v1/scrobble/", 201, "{}");
  floppy_visto_titulo("tt0111161", "movie", NULL, 1);
  esperarFila();
  OK(nPedidos() == 2, "marca com nova tentativa (%d)", nPedidos());

  // A malformed refresh (invalid_request) is not a reason to drop the sign-in.
  limparRede();
  responder("/api/v1/scrobble/", 401, "{}");
  responder("/oauth/token", 400, "{\"error\":\"invalid_request\"}");
  floppy_scrobble(SCR_EV_TOCANDO, "tt0110912", 0, NULL, 60, 8000, 60, 0);
  esperarFila();
  OK(floppy_ativo(), "invalid_request mantem o login");

  // Refresh refused: sign-in dropped, address kept.
  limparRede();
  responder("/api/v1/scrobble/", 401, "{}");
  responder("/oauth/token", 400, "{\"error\":\"invalid_grant\"}");
  floppy_scrobble(SCR_EV_TOCANDO, "tt0111161", 0, NULL, 60, 8000, 60, 0);
  esperarFila();
  OK(!floppy_ativo() && floppy_estado() == FLP_PARADO, "refresh recusado desliga");
  OK(!strcmp(floppy_endereco(), "http://192.168.1.5:8010"), "endereco mantido '%s'", floppy_endereco());
}

static void testeToken(void) {
  Pedido p;
  limparRede();
  floppy_carregar_perfil(2);
  responder("/api/v1/sync/connections/", 401, "{}");
  floppy_comecar("floppy.example.org   tokErrado");
  OK(esperarEstado(FLP_ERRO, 10) && !strcmp(floppy_erro(), "o Floppy recusou o token"), "token recusado: '%s'", floppy_erro());
  floppy_cancelar();
  OK(floppy_estado() == FLP_PARADO, "cancelar volta ao parado");
  responder("/api/v1/sync/connections/", 200, "<html>login</html>");
  floppy_comecar("floppy.example.org tok123");
  OK(esperarEstado(FLP_ERRO, 10), "pagina html de proxy nao e o Floppy");
  floppy_cancelar();
  limparRede();
  responder("/api/v1/sync/connections/", 200, " [ ]");
  floppy_comecar("floppy.example.org tok123");
  OK(esperarEstado(FLP_LIGADO, 10), "token aceito (estado %d)", floppy_estado());
  p = pedido(0);
  OK(p.get && !strcmp(p.url, "https://floppy.example.org/api/v1/sync/connections/") && !strcmp(p.aut, "Authorization: Bearer tok123"), "GET %s %s", p.url, p.aut);
  // Static token: no refresh before sending, no revoke on sign-out.
  limparRede();
  responder("/api/v1/scrobble/", 201, "{}");
  OK(floppy_scrobble(SCR_EV_TOCANDO, "tt0068646", 0, NULL, 60, 8000, 60, 0) == SCR_START, "start com token fixo");
  esperarFila();
  OK(nPedidos() == 1, "token fixo nao renova (%d)", nPedidos());
  // Revoked app token: 403 with no refresh token signs out.
  limparRede();
  responder("/api/v1/scrobble/", 403, "{\"detail\":\"Invalid token\"}");
  OK(floppy_scrobble(SCR_EV_PAUSOU, "tt0068646", 0, NULL, 900, 8000, 800, 0) == SCR_PAUSE, "pause token fixo");
  esperarFila();
  OK(!floppy_ativo(), "token fixo revogado desliga");
  limparRede();
  responder("/api/v1/sync/connections/", 200, "{}");
  floppy_comecar("floppy.example.org tok123");
  OK(esperarEstado(FLP_LIGADO, 10), "religado com token");
  limparRede();
  floppy_desconectar();
  usleep(200 * 1000);
  OK(nPedidos() == 0 && !floppy_ativo(), "token fixo: sem revoke (%d)", nPedidos());
  // Profile 1 is untouched by profile 2.
  floppy_trocar_perfil(1);
  { char *a = dados_ler("floppy-p1.txt");
    OK(a && strstr(a, "base http://192.168.1.5:8010") && !strstr(a, "tok123"), "perfil 1 separado: %s", a ? a : "");
    free(a); }
}

static void testeErros(void) {
  limparRede();
  floppy_carregar_perfil(3);
  floppy_comecar("ftp://x");
  OK(esperarEstado(FLP_ERRO, 10) && !strcmp(floppy_erro(), "endereço inválido"), "endereco invalido '%s'", floppy_erro());
  floppy_cancelar();
  responder("/oauth/register", 201, "{\"client_id\":\"c3\"}");
  responder("/oauth/device/authorization", 404, "{\"detail\":\"Not Found\"}");
  floppy_comecar("10.0.0.9:8010");
  OK(esperarEstado(FLP_ERRO, 10) && !strcmp(floppy_erro(), "este Floppy não aceita login por código"), "sem device '%s'", floppy_erro());
  floppy_cancelar();
  // Denied on the phone.
  limparRede();
  responder("/oauth/register", 201, "{\"client_id\":\"c3\"}");
  responder("/oauth/device/authorization", 200, "{\"device_code\":\"D\",\"user_code\":\"U\",\"interval\":1}");
  responder("/oauth/token", 400, "{\"error\":\"access_denied\"}");
  floppy_comecar("10.0.0.9:8010");
  OK(esperarEstado(FLP_AGUARDANDO, 10), "aguardando");
  OK(!strcmp(floppy_url(), "http://10.0.0.9:8010/oauth/device?user_code=U"), "url montada '%s'", floppy_url());
  OK(esperarEstado(FLP_ERRO, 500) && !strcmp(floppy_erro(), "acesso negado no Floppy"), "negado '%s'", floppy_erro());
  floppy_cancelar();
  // Code expires on the client clock even if the server never answers.
  limparRede();
  responder("/oauth/register", 201, "{\"client_id\":\"c3\"}");
  responder("/oauth/device/authorization", 200, "{\"device_code\":\"D\",\"user_code\":\"U\",\"expires_in\":60,\"interval\":5}");
  floppy_comecar("10.0.0.9:8010");
  OK(esperarEstado(FLP_AGUARDANDO, 10), "aguardando 2");
  OK(esperarEstado(FLP_ERRO, 2000) && !strcmp(floppy_erro(), "o código expirou"), "expirou '%s'", floppy_erro());
  floppy_cancelar();
  // Approval that lands after a profile switch goes to the profile that asked.
  limparRede();
  dados_apagar("floppy-p3.txt");
  responder("/oauth/register", 201, "{\"client_id\":\"c4\"}");
  responder("/oauth/device/authorization", 200, "{\"device_code\":\"D\",\"user_code\":\"U\",\"interval\":1}");
  floppy_comecar("10.0.0.9:8010");
  OK(esperarEstado(FLP_AGUARDANDO, 10), "aguardando 3");
  responderLento("/oauth/token", 200, "{\"access_token\":\"P3\",\"refresh_token\":\"RP3\",\"expires_in\":3600}", 300);
  // Start the poll, then switch profile before it is processed.
  for (int i = 0; i < 4000 && nPedidos() < 3; i++) { floppy_passo(relogio); relogio += 500; usleep(500); }
  floppy_trocar_perfil(4);
  usleep(500 * 1000);
  floppy_passo(relogio);
  OK(!floppy_ativo(), "perfil 4 continua desligado");
  { char *a = dados_ler("floppy-p3.txt");
    OK(a && strstr(a, "acesso P3") && strstr(a, "cliente c4"), "aprovacao foi para o perfil 3: %s", a ? a : "(nulo)");
    free(a); }
  floppy_trocar_perfil(3);
  OK(floppy_ativo(), "perfil 3 ligado ao voltar");
  // Sign-out of an OAuth client revokes with the refresh token.
  limparRede();
  responder("/oauth/revoke", 200, "{}");
  floppy_desconectar();
  for (int i = 0; i < 200 && nPedidos() < 1; i++) usleep(5000);
  { Pedido p = pedido(0);
    OK(nPedidos() == 1 && !strcmp(p.url, "http://10.0.0.9:8010/oauth/revoke") && strstr(p.corpo, "token=RP3") && strstr(p.corpo, "client_id=c4"), "revoke %s %s", p.url, p.corpo); }
  { char *a = dados_ler("floppy-p3.txt");
    OK(a && strstr(a, "base http://10.0.0.9:8010") && !strstr(a, "P3"), "endereco mantido sem token: %s", a ? a : "");
    free(a); }
  floppy_esquecer();
  OK(dados_ler("floppy-p3.txt") == NULL && dados_ler("floppy-p1.txt") == NULL, "esquecer apaga tudo");
}

static void testeCorridas(void) {
  Pedido p;
  // Approval that lands after Back (cancel) is thrown away.
  limparRede();
  floppy_carregar_perfil(5);
  responder("/oauth/register", 201, "{\"client_id\":\"c5\"}");
  responder("/oauth/device/authorization", 200, "{\"device_code\":\"D\",\"user_code\":\"U\",\"interval\":1}");
  floppy_comecar("10.0.0.9:8010");
  OK(esperarEstado(FLP_AGUARDANDO, 10), "aguardando 5");
  responderLento("/oauth/token", 200, "{\"access_token\":\"P5\",\"refresh_token\":\"RP5\",\"expires_in\":3600}", 300);
  for (int i = 0; i < 4000 && nPedidos() < 3; i++) { floppy_passo(relogio); relogio += 500; usleep(500); }
  floppy_cancelar();
  usleep(500 * 1000);
  floppy_passo(relogio);
  { char *a = dados_ler("floppy-p5.txt");
    OK(!a || !strstr(a, "P5"), "aprovacao apos cancelar descartada: %s", a ? a : "(nulo)");
    free(a); }
  OK(!floppy_ativo() && floppy_estado() == FLP_PARADO, "perfil 5 desligado");

  // A stop queued right before a profile switch still goes, with the token of
  // the profile that watched.
  limparRede();
  floppy_carregar_perfil(6);
  responder("/api/v1/sync/connections/", 200, "{}");
  floppy_comecar("10.0.0.9:8010 tokSeis");
  OK(esperarEstado(FLP_LIGADO, 10), "perfil 6 ligado");
  limparRede();
  responderLento("/api/v1/scrobble/", 201, "{}", 300);
  responder("/api/v1/scrobble/", 201, "{}");
  OK(floppy_scrobble(SCR_EV_TOCANDO, "tt0167260", 0, NULL, 600, 7200, 60, 0) == SCR_START, "start 6");
  OK(floppy_scrobble(SCR_EV_SAIU, "tt0167260", 0, NULL, 7000, 7200, 6000, 1) == SCR_STOP, "stop 6");
  floppy_trocar_perfil(7);
  esperarFila();
  OK(nPedidos() == 2, "start e stop enviados (%d)", nPedidos());
  p = pedido(1);
  OK(strstr(p.corpo, "\"action\":\"stop\"") && !strcmp(p.aut, "Authorization: Bearer tokSeis"), "stop com o token do perfil 6: %s", p.aut);
  // After sign-out nothing queued for that profile is sent.
  floppy_trocar_perfil(6);
  limparRede();
  responderLento("/api/v1/scrobble/", 201, "{}", 300);
  responder("/api/v1/scrobble/", 201, "{}");
  floppy_scrobble(SCR_EV_TOCANDO, "tt0120737", 0, NULL, 600, 7200, 60, 0);
  floppy_scrobble(SCR_EV_SAIU, "tt0120737", 0, NULL, 7000, 7200, 6000, 1);
  floppy_desconectar();
  esperarFila();
  // The start may or may not be in flight already; the queued stop must not go.
  OK(nPedidos() <= 1, "depois de sair so o que ja estava em voo (%d)", nPedidos());
  for (int i = 0; i < nPedidos(); i++) { p = pedido(i); OK(!strstr(p.corpo, "\"stop\""), "stop enviado depois de sair"); }

  // Sign out and in again while an event waits: it belongs to the old sign-in.
  limparRede();
  responder("/api/v1/sync/connections/", 200, "{}");
  floppy_comecar("10.0.0.9:8010 tokSeis");
  OK(esperarEstado(FLP_LIGADO, 10), "perfil 6 religado");
  limparRede();
  responderLento("/api/v1/scrobble/", 201, "{}", 300);
  responder("/api/v1/scrobble/", 201, "{}");
  responder("/api/v1/sync/connections/", 200, "{}");
  floppy_scrobble(SCR_EV_TOCANDO, "tt0120738", 0, NULL, 600, 7200, 60, 0);
  floppy_scrobble(SCR_EV_SAIU, "tt0120738", 0, NULL, 7000, 7200, 6000, 1);
  floppy_desconectar();
  floppy_comecar("10.0.0.9:8010 tokNovo");
  OK(esperarEstado(FLP_LIGADO, 10), "novo login");
  esperarFila();
  for (int i = 0; i < nPedidos(); i++) {
    p = pedido(i);
    OK(!strstr(p.corpo, "\"stop\""), "stop do login antigo enviado com %s", p.aut);
  }

  // A 403 that is not Floppy refusing the token (proxy page) keeps the sign-in.
  limparRede();
  responder("/api/v1/scrobble/", 403, "<html>Forbidden</html>");
  floppy_scrobble(SCR_EV_TOCANDO, "tt0120739", 0, NULL, 600, 7200, 60, 0);
  esperarFila();
  OK(floppy_ativo(), "403 de proxy mantem o login");
}

// ---------------------------------------------------------------- reads (Casa 2026-12-12)
static const char *PROGRESSO =
  "{\"pagination\":{\"total\":5,\"limit\":40,\"offset\":0,\"next\":null,\"previous\":null},\"results\":["
  "{\"media_type\":\"movie\",\"source\":\"tmdb\",\"media_id\":\"278\",\"season_number\":null,\"episode_number\":null,"
  "\"ids\":{\"tmdb\":\"278\",\"imdb\":\"tt0111161\"},\"title\":\"Um Sonho de Liberdade\",\"series_title\":null,"
  "\"position_seconds\":2000,\"duration_seconds\":8000,\"completed\":false,\"updated_at\":\"2026-12-10T20:00:00Z\"},"
  "{\"media_type\":\"episode\",\"season_number\":2,\"episode_number\":5,\"ids\":{\"tmdb\":\"1399\",\"imdb\":\"tt0944947\"},"
  "\"title\":\"The Wolf\",\"series_title\":\"Game of Thrones\",\"position_seconds\":600,\"duration_seconds\":3000,"
  "\"completed\":false,\"updated_at\":\"2026-12-11T20:00:00Z\"},"
  // Real shape of an episode: ids.imdb is the EPISODE, media_id is the show.
  "{\"media_type\":\"episode\",\"source\":\"tmdb\",\"media_id\":\"555\",\"season_number\":1,\"episode_number\":2,\"ids\":{\"imdb\":\"tt7777777\"},"
  "\"title\":\"Pilot\",\"series_title\":\"Show X\",\"position_seconds\":300,\"duration_seconds\":3000,"
  "\"completed\":false,\"updated_at\":\"2026-12-09T20:00:00Z\"},"
  "{\"media_type\":\"anime\",\"ids\":{\"imdb\":\"tt1\"},\"position_seconds\":300,\"duration_seconds\":3000},"
  "{\"media_type\":\"movie\",\"ids\":{\"imdb\":\"tt2\"},\"title\":\"curto\",\"position_seconds\":5,\"duration_seconds\":30}]}";
static const char *PROXIMOS =
  "{\"pagination\":{},\"results\":["
  "{\"item\":{\"media_id\":\"1399\",\"media_type\":\"tv\",\"title\":\"Game of Thrones\",\"ids\":{\"tmdb\":\"1399\",\"imdb\":\"tt0944947\"}},"
  "\"status\":\"In progress\",\"progressed_at\":\"2026-12-11T10:00:00Z\",\"next_episode\":{\"season_number\":2,\"episode_number\":6,\"title\":\"A\"}},"
  "{\"item\":{\"title\":\"Severance\",\"ids\":{\"tmdb\":\"95396\",\"imdb\":\"tt11280740\"}},\"progressed_at\":null,"
  "\"updated_at\":\"2026-12-09T10:00:00Z\",\"next_episode\":{\"season_number\":1,\"episode_number\":3,\"title\":\"Ep3\"}},"
  "{\"item\":{\"title\":\"Dark\",\"ids\":{\"tmdb\":\"70523\"}},\"progressed_at\":\"2026-12-08T10:00:00Z\","
  "\"next_episode\":{\"season_number\":1,\"episode_number\":1}},"
  "{\"item\":{\"title\":\"Sem episodio\",\"ids\":{\"imdb\":\"tt3\"}},\"next_episode\":null},"
  "{\"item\":{\"title\":\"Sem id\",\"ids\":{}},\"next_episode\":{\"season_number\":1,\"episode_number\":1}}]}";
#define URL_PROGRESSO "media_type=movie,episode&completed=false&limit=40"
#define URL_TV_ANDANDO "/api/v1/media/tv/?status=1&limit=40"
#define URL_FILMES_VER "/api/v1/media/movie/?status=0&limit=150"
#define URL_SERIES_VER "/api/v1/media/tv/?status=0&limit=150"

static void ligarLeitura(int p, const char *base, const char *acesso, const char *renova, long long expira) {
  char buf[600];
  snprintf(buf, sizeof buf, "base %s\ncliente cli\nacesso %s\nrenova %s\nexpira %lld\nligacao L%d\n", base, acesso, renova, expira, p);
  dados_gravar(p == 1 ? "floppy-p1.txt" : p == 8 ? "floppy-p8.txt" : p == 9 ? "floppy-p9.txt" : "floppy-p10.txt", buf);
  floppy_carregar_perfil(p);
}

static void testeLeitores(void) {
  static CatItem v[8];
  int n;
  n = floppy_ler_progresso(PROGRESSO, v, 8);
  OK(n == 3, "progresso: 3 itens validos (%d)", n);
  OK(!strcmp(v[0].imdb, "tt0111161") && !strcmp(v[0].tipo, "movie") && v[0].progresso == 25 &&
     !strcmp(v[0].titulo, "Um Sonho de Liberdade") && v[0].retomadoMs > 0, "filme: %s %d%%", v[0].imdb, v[0].progresso);
  OK(!strcmp(v[1].imdb, "tt0944947:2:5") && !strcmp(v[1].tipo, "series") && v[1].progresso == 20 &&
     !strcmp(v[1].titulo, "Game of Thrones") && !strcmp(v[1].nomeEpisodio, "The Wolf") &&
     v[1].temporada == 2 && v[1].episodio == 5 && v[1].tmdb == 1399, "episodio: %s '%s' '%s'", v[1].imdb, v[1].titulo, v[1].nomeEpisodio);
  OK(!v[2].imdb[0] && v[2].tmdb == 555 && v[2].temporada == 1 && v[2].episodio == 2, "so tmdb: imdb vazio, tmdb %ld", v[2].tmdb);
  OK(v[1].retomadoMs > v[0].retomadoMs, "retomadoMs lido de updated_at");
  OK(floppy_ler_progresso(PROGRESSO, v, 1) == 1, "respeita o maximo");
  n = floppy_ler_midia(PROXIMOS, 1, 1, v, 8);
  OK(n == 3, "a seguir: 3 (sem episodio e sem id ficam de fora) (%d)", n);
  OK(!strcmp(v[1].imdb, "tt11280740:1:3") && v[1].progresso == 0 && !strcmp(v[1].nomeEpisodio, "Ep3") && v[1].retomadoMs > 0,
     "a seguir cai em updated_at quando progressed_at e null: %s", v[1].imdb);
  OK(!v[2].imdb[0] && v[2].tmdb == 70523 && v[2].episodio == 1, "a seguir so com tmdb");
  n = floppy_ler_midia(PROXIMOS, 1, 0, v, 8);
  OK(n == 4 && v[1].naLista == 1 && v[1].listaFontes == (1u << AJ_SALVOS_FLOPPY) && !strcmp(v[1].imdb, "tt11280740") &&
     !strcmp(v[1].tipo, "series"), "biblioteca: id sem episodio, marca da fonte (%d)", n);
  OK(floppy_ler_midia(PROXIMOS, 0, 1, v, 8) == 0, "filme nunca e a seguir");
  // Empty, malformed or foreign JSON never crashes and yields nothing.
  OK(floppy_ler_progresso("", v, 8) == 0 && floppy_ler_progresso("{", v, 8) == 0 &&
     floppy_ler_progresso("{\"results\":\"x\"}", v, 8) == 0 && floppy_ler_progresso("{\"results\":[1,2,3]}", v, 8) == 0 &&
     floppy_ler_progresso("{\"results\":[{\"media_type\":\"movie\",\"ids\":", v, 8) == 0 &&
     floppy_ler_progresso(NULL, v, 8) == 0, "progresso: vazio e malformado");
  OK(floppy_ler_midia("", 1, 0, v, 8) == 0 && floppy_ler_midia("{\"results\":[]}", 1, 0, v, 8) == 0 &&
     floppy_ler_midia("{\"results\":[{\"item\":", 1, 0, v, 8) == 0 && floppy_ler_midia("[]", 0, 0, v, 8) == 0,
     "midia: vazio e malformado");
}

typedef struct { char *r; int st; } PegarArg;
static void *pegarFio(void *u) { PegarArg *a = u; a->r = floppy_pegar("/api/v1/media/tv/?status=0&limit=150", &a->st); return NULL; }

static void testeLeitura(void) {
  static CatItem v[80];
  Pedido p;
  char *r;
  int st, n;
  // Not linked: no request at all, nothing returned.
  limparRede();
  floppy_carregar_perfil(10);
  OK(!floppy_ativo(), "perfil 10 desligado");
  OK(floppy_continuar(v, 80) == 0 && floppy_lista(v, 80) == 0 && !floppy_pegar("/api/v1/media/tv/", &st) && nPedidos() == 0,
     "desligado: zero pedidos (%d)", nPedidos());

  // "Continue watching": interrupted + next up, tmdb converted once, order by recency.
  ligarLeitura(8, "http://10.0.0.9:8010", "tokOito", "", 0);
  limparRede();
  responder(URL_PROGRESSO, 200, PROGRESSO);
  responder(URL_TV_ANDANDO, 200, PROXIMOS);
  responder("/tv/555/external_ids?api_key=KEY", 200, "{\"id\":555,\"imdb_id\":\"tt9999999\"}");
  responder("/tv/70523/external_ids?api_key=KEY", 200, "{\"id\":70523,\"imdb_id\":null}");
  n = floppy_continuar(v, 80);
  OK(nPedidos() == 4, "2 leituras + 2 conversoes (%d)", nPedidos());
  p = pedido(0);
  OK(p.get && !strcmp(p.aut, "Authorization: Bearer tokOito") && strstr(p.url, "http://10.0.0.9:8010/api/v1/playback/progress/?"),
     "leitura autenticada: %s %s", p.url, p.aut);
  OK(n == 4, "4 cards: filme, GoT, Show X e Severance; Dark sem imdb sai (%d)", n);
  OK(n == 4 && !strcmp(v[0].imdb, "tt0944947:2:5") && !strcmp(v[1].imdb, "tt0111161") &&
     !strcmp(v[2].imdb, "tt9999999:1:2") && !strcmp(v[3].imdb, "tt11280740:1:3"),
     "ordem por atividade: %s %s %s %s", v[0].imdb, v[1].imdb, v[2].imdb, v[3].imdb);
  OK(floppy_e_a_seguir("tt11280740:1:3") && !floppy_e_a_seguir("tt0944947:2:5") && !floppy_e_a_seguir("tt0111161"),
     "so o episodio sem progresso e 'a seguir'; a serie pausada nao e duplicada");
  // Second cycle: the tmdb answers are cached, only the two reads go out.
  limparRede();
  responder(URL_PROGRESSO, 200, PROGRESSO);
  responder(URL_TV_ANDANDO, 200, PROXIMOS);
  n = floppy_continuar(v, 80);
  OK(nPedidos() == 2 && n == 4, "segundo ciclo: so 2 leituras (%d pedidos, %d itens)", nPedidos(), n);
  // A failed read does not invent anything.
  limparRede();
  responder(URL_PROGRESSO, 500, "oops");
  responder(URL_TV_ANDANDO, 200, "");
  OK(floppy_continuar(v, 80) == 0 && floppy_ativo(), "erro 500 e corpo vazio: nada, login mantido");

  // Library: movies + shows "to watch", dedup, marks, last-read table.
  limparRede();
  responder(URL_FILMES_VER, 200, "{\"results\":[{\"item\":{\"title\":\"Filme A\",\"ids\":{\"imdb\":\"tt0000001\",\"tmdb\":\"1\"}}},"
            "{\"item\":{\"title\":\"Filme B\",\"ids\":{\"imdb\":\"tt0000002\"}}}]}");
  responder(URL_SERIES_VER, 200, "{\"results\":[{\"item\":{\"title\":\"Serie C\",\"ids\":{\"imdb\":\"tt0000003\"}}},"
            "{\"item\":{\"title\":\"Filme A de novo\",\"ids\":{\"imdb\":\"tt0000001\"}}}]}");
  n = floppy_lista(v, 80);
  OK(n == 3 && nPedidos() == 2, "biblioteca: 3 titulos, 2 pedidos (%d, %d)", n, nPedidos());
  OK(!strcmp(v[0].tipo, "movie") && !strcmp(v[2].tipo, "series") && !strcmp(v[2].imdb, "tt0000003") &&
     v[0].naLista && v[0].listaFontes == (1u << AJ_SALVOS_FLOPPY), "marcas da biblioteca");
  OK(floppy_na_lista("tt0000002") && floppy_na_lista("tt0000003:1:2") && !floppy_na_lista("tt0000009"), "floppy_na_lista");
  // Half a list is never published: the table of the last good read stays.
  limparRede();
  responder(URL_FILMES_VER, 200, "{\"results\":[]}");
  responder(URL_SERIES_VER, 503, "");
  OK(floppy_lista(v, 80) == -1 && floppy_na_lista("tt0000002"), "uma metade falhou: -1 e a tabela anterior fica");

  // 401 -> refresh -> retry once, with the new token.
  ligarLeitura(9, "http://10.0.0.9:8010", "velho", "R9", 4000000000LL);
  limparRede();
  responder(URL_SERIES_VER, 401, "{\"detail\":\"expired\"}");
  responder("/oauth/token", 200, "{\"access_token\":\"novo\",\"refresh_token\":\"R9b\",\"expires_in\":3600}");
  responder(URL_SERIES_VER, 200, "{\"results\":[]}");
  r = floppy_pegar("/api/v1/media/tv/?status=0&limit=150", &st);
  OK(r && st == 200 && nPedidos() == 3, "401, renova, repete (%d pedidos, st %d)", nPedidos(), st);
  OK(!strcmp(pedido(0).aut, "Authorization: Bearer velho") && strstr(pedido(1).corpo, "refresh_token=R9") &&
     !strcmp(pedido(2).aut, "Authorization: Bearer novo"), "a repeticao usa o token novo: %s", pedido(2).aut);
  free(r);
  { char *a = dados_ler("floppy-p9.txt"); OK(a && strstr(a, "acesso novo") && strstr(a, "renova R9b"), "token novo gravado"); free(a); }
  // Refresh refused for good: the sign-in is dropped, like the write queue does.
  limparRede();
  responder(URL_SERIES_VER, 401, "{}");
  responder("/oauth/token", 400, "{\"error\":\"invalid_grant\"}");
  OK(!floppy_pegar("/api/v1/media/tv/?status=0&limit=150", &st) && !floppy_ativo(), "renovacao recusada: desliga (st %d)", st);
  // Static token, no refresh: a 401 with no way to renew is a refusal.
  ligarLeitura(9, "http://10.0.0.9:8010", "fixo", "", 0);
  limparRede();
  responder(URL_SERIES_VER, 401, "{\"detail\":\"Invalid token.\"}");
  OK(!floppy_pegar("/api/v1/media/tv/?status=0&limit=150", &st) && !floppy_ativo() && nPedidos() == 1, "token fixo recusado: sem repetir");
  // A 403 that is not the token (permission page) keeps the sign-in.
  ligarLeitura(9, "http://10.0.0.9:8010", "fixo", "", 0);
  limparRede();
  responder(URL_SERIES_VER, 403, "<html>Forbidden</html>");
  OK(!floppy_pegar("/api/v1/media/tv/?status=0&limit=150", &st) && floppy_ativo() && st == 403, "403 de proxy mantem o login");
  // A body over the cap is refused.
  { char *grande = malloc(FLP_LER_MAX + 100);
    memset(grande, ' ', FLP_LER_MAX + 99); grande[FLP_LER_MAX + 99] = 0;
    limparRede();
    responder(URL_SERIES_VER, 200, grande);
    OK(!floppy_pegar("/api/v1/media/tv/?status=0&limit=150", &st), "corpo acima do teto descartado");
    free(grande); }

  // Profile switch while the read is in flight: the answer is discarded.
  ligarLeitura(9, "http://10.0.0.9:8010", "fixo", "", 0);
  limparRede();
  responderLento(URL_SERIES_VER, 200, "{\"results\":[]}", 300);
  { pthread_t t; PegarArg a = {0, 0};
    pthread_create(&t, NULL, pegarFio, &a);
    for (int i = 0; i < 200 && nPedidos() < 1; i++) usleep(5000);
    floppy_trocar_perfil(10);
    pthread_join(t, NULL);
    OK(!a.r && a.st == 0, "troca de perfil no meio: resultado descartado (st %d)", a.st);
    free(a.r); }
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  testeBase();
  testeCorpo();
  testeDecidir();
  testeDispositivo();
  testeEnvio();
  testeToken();
  testeErros();
  testeCorridas();
  testeLeitores();
  testeLeitura();
  if (falhas) { printf("floppy: %d falha(s)\n", falhas); return 1; }
  printf("ok  floppy: endereco, corpos, maquina de estados, login por codigo e por token, renovacao, fila, perfis, leituras\n");
  return 0;
}
