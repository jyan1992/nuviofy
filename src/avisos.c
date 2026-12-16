#include "arranque.h"
#include "avisos.h"
#include "queda.h"
#include "saidaandroid.h"
#include "ilha.h"
#include "ilhasalvar.h"
#define AV_ILHA_CHAVE "avisos"   // the "N avisos novos" entry from the central on the island (ilha.c groups them)
#include "dados.h"
#include "rede.h"
#include "js.h"
#include "gfx.h"
#include "botoes.h"
#include "seguro.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "segurar.h"
#include "idioma.h"
#include "ajustes.h"
#include "recomenda.h"
#include "atualizacao.h"
#include "salvosintro.h"
#include "registro.h"
#include "regcodigo.h"
#include "redesaude.h"
#include <math.h>
#include "agenda.h"
#include "perfis.h"
#include "catalogo.h"
#include "salvos.h"
#include "sessao.h"
#include "trakt.h"
#include "marco.h"
#include "avisodisp.h"
#define NV_ESCALA_TELA   // the whole screen is measured by the virtual screen (escala.h)
#include "escala.h"
#include "ponteiro.h"
#include "rolagemtoque.h"
#include "telefonecartao.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif
#ifdef NV_NUVIOFY
// Casa (2026-12-12): Nuviofy has no log-collection server. Whatever the build line
// says, no log is ever uploaded: the automatic and the manual send both see an empty URL.
#undef NV_REC_URL
#define NV_REC_URL ""
#endif

// The owner's channel: a file in its own repository. No new server and no
// secret: anyone can read it, and that is the point of a notice.
// -DAV_CANAL_HOST=192.168.1.181:8793 at build time points to another channel
// (http://<host>/avisos.json): this is how a notice is previewed before it is
// published to everyone, on the owner's Mac or TV. Host and not URL because the
// full URL does not get through the docker of tools/arm.sh (the quotes do not
// arrive), and a "//" in a -D becomes a comment for the preprocessor.
#define NV_STR2(x) #x
#define NV_STR(x) NV_STR2(x)
#ifdef AV_CANAL_HOST
#define AV_CANAL_URL "http://" NV_STR(AV_CANAL_HOST) "/avisos.json"
#elif defined(NV_NUVIOFY)
// Casa (2026-12-12): no remote channel in Nuviofy (the loop below never starts); keep the
// original author's address out of the binary.
#define AV_CANAL_URL ""
#else
#define AV_CANAL_URL "https://raw.githubusercontent.com/iqui27/nuvio-native-legacy/master/avisos.json"
#endif
#define AV_CANAL_INTERVALO_MS (30u * 60u * 1000u)
#define AV_MAX        40
#define AV_VISTOS_ARQ "avisos-vistos.txt"
#define AV_MARCA_ARQ  "sessao-viva.txt"
#if defined(NV_TPK) || defined(NV_ANDROID)
// On the .tpk (and on Android) /tmp does not belong to the app: the previous one is
// kept in the data folder (tpk.c).
#define AV_LOG_ANTERIOR (getenv("NUVIO_LOG_ANTERIOR"))
#else
#define AV_LOG_ANTERIOR "/tmp/nuvio-anterior.log"
#endif
#define AV_REGISTRO_MAX (200 * 1024)
// Envio AUTOMATICO (sessao anterior): no maximo 64 KB, cabeca + cauda (#203).
#define AV_REGISTRO_AUTO_MAX (64 * 1024)
// 20 s, not 6 (owner, 20/09/2026: "it should stay longer"). Someone looking at a
// card on the other side of the screen takes a while to notice the corner.
#define AV_TOAST_MS   20000.0f

enum { AV_REC, AV_AGENDA, AV_UPDATE, AV_CANAL, AV_CRASH, AV_PEDIDO };
typedef struct {
  char id[72];
  int  tipo;
  char titulo[160];
  char texto[420];
  char alvo[24];        // imdb (agenda) ou versao (update)
  int  visto;
  int  anunciar;        // new: the island has not yet announced the topic (anunciarNaIlha)
} Aviso;

static Aviso itens[AV_MAX];
static int   n;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

// Ids already seen, one per line in avisos-vistos.txt. An id that was already seen
// does not trigger a toast again: this is what stops the owner's notice from
// appearing at every startup during the two weeks it is live.
static char vistos[120][72];
static int  nVistos, vistosLidos;

// Painel e toast.
static int   aberto, foco;
static Uint32 okDesde;              // OK afundado numa linha da central (soltarOk)
static void soltarOk(int longo);
static float entrada, rol;
#ifdef NV_TOUCH_UI
static ToqueRolagem toqueAvisos;
static int toqueAvisosRolar(const PonteiroRolagem *e);
#endif
static int   toastN;
static long long recAnunciada = -1;   // id of the last recommendation announced on the island
static int   vistosSujos;

// Acoes entregues a app.c.
static char pediuAbrir[24];
static int  pediuCodigo;

// Crash of the previous session and sending of the log.
static int   crashDetectado;
static char  crashQuando[40];
#ifdef __EMSCRIPTEN__
// THE PREVIOUS SESSION'S LOG ON TIZEN. There is no file: tools/tizen-shell.html
// keeps the lines of Module.print in localStorage (nv-log) and, on the next
// startup, rotates them to nv-log-anterior. It is read HERE, on the main thread
// (the only one with localStorage), in avisos_iniciar. enviarRegistro runs in a
// pthread and can only use what is already in memory. Up to 1.3.3 the Samsung
// crash arrived with 0 bytes of text: the 5 from #72 said nothing.
static char *logAnterior;
#include <emscripten.h>
static void lerLogAnterior(void) {
  char *js = (char *)EM_ASM_PTR({
    try {
      var t = localStorage.getItem('nv-log-anterior') || '';
      if (t.length > $0) t = t.slice(t.length - $0);
      // TextEncoder and not stringToUTF8: the runtime helpers are not exported in this
      // build (only PThread), and with ASSERTIONS calling one of them aborts.
      var b = new TextEncoder().encode(t);
      var p = _malloc(b.length + 1);
      if (!p) return 0;
      HEAPU8.set(b, p);
      HEAPU8[p + b.length] = 0;
      return p;
    } catch (e) { return 0; }
  }, AV_REGISTRO_MAX);
  logAnterior = js;
  if (logAnterior && !logAnterior[0]) { free(logAnterior); logAnterior = NULL; }
  printf("[avisos] log da sessao anterior: %u bytes\n",
         logAnterior ? (unsigned)strlen(logAnterior) : 0u);
}
#endif
static int   envioEstado;       // 0 nada, 1 enviando, 2 ok, 3 falhou
// THE RECEIPT AND THE REASON for the last MANUAL send (the automatic one only
// updates envAuto*): the log-sending panel (registro.c) shows the code, the HTTP
// status, the size and, on failure, why it failed: server, TV without internet or
// timeout. Written by the sending thread, read by the drawing thread; integers and
// short strings are behind `trava`.
static int    envMotivo, envHttp, envLinhas, envPendenteRede;
static long   envBytes;
static time_t envQuando, envAutoQuando;
static int    envAutoHttp;
static char   envCodigo[8];
static Uint32 envAutoProximo;
static pthread_t fioEnvio;

// THE CRASH CARD, on reopening: one question, two buttons. It opens once per crash
// (the mark and the item id, saved in vistos when closed) when the home screen is
// up and no other card is in front, as in agendaviso.c.
static int   cartao;            // 1 = aberto
#ifdef NV_TOUCH_UI
static void crashPhoneReiniciar(void);
#endif
static int   cartaoFoco;        // 0 = Enviar, 1 = Agora nao
static float cartaoA;
static int   cartaoPendente;    // ha crash nao perguntado nesta sessao
static char  cartaoId[72];

// Canal do dono.
static pthread_t fioCanal;
static int   canalVivo;
static Uint32 canalProximo;
static char  canalEtag[80];

// --- vistos ---------------------------------------------------------------------
static void vistosLer(void) {
  char *t, *p;
  if (vistosLidos) return;
  vistosLidos = 1;
  t = dados_ler(AV_VISTOS_ARQ);
  if (!t) return;
  p = t;
  while (*p && nVistos < 120) {
    char *fim = strchr(p, '\n');
    size_t len = fim ? (size_t)(fim - p) : strlen(p);
    if (len > 0 && len < sizeof vistos[0]) { memcpy(vistos[nVistos], p, len); vistos[nVistos][len] = 0; nVistos++; }
    if (!fim) break;
    p = fim + 1;
  }
  free(t);
}
static int foiVisto(const char *id) {
  char chave[72];
  int i;
  int privado = !strcmp(id, "rec") || !strncmp(id, "agenda:", 7) ||
                !strncmp(id, "pedidos:", 8);
  if (privado) {
    snprintf(chave, sizeof chave, "p%d:%s", perfis_ativo(), id);
    for (i = 0; i < nVistos; i++) if (!strcmp(vistos[i], chave)) return 1;
    // As marcas antigas pertenciam ao perfil principal.
    if (perfis_ativo() != 1) return 0;
  }
  for (i = 0; i < nVistos; i++) if (!strcmp(vistos[i], id)) return 1;
  return 0;
}
static void marcarVisto(const char *id) {
  if (foiVisto(id)) return;
  if (nVistos >= 120) { memmove(vistos[0], vistos[1], sizeof vistos[0] * 119); nVistos = 119; }
  if (!strcmp(id, "rec") || !strncmp(id, "agenda:", 7) || !strncmp(id, "pedidos:", 8))
    snprintf(vistos[nVistos++], sizeof vistos[0], "p%d:%s", perfis_ativo(), id);
  else snprintf(vistos[nVistos++], sizeof vistos[0], "%s", id);
  vistosSujos = 1;
}
static void vistosGravar(void) {
  char buf[120 * 72 + 8];
  size_t u = 0;
  int i;
  if (!vistosSujos) return;
  vistosSujos = 0;
  buf[0] = 0;
  for (i = 0; i < nVistos && u + 74 < sizeof buf; i++)
    u += (size_t)snprintf(buf + u, sizeof buf - u, "%s\n", vistos[i]);
  dados_gravar(AV_VISTOS_ARQ, buf);
}

// --- items ------------------------------------------------------------------------
// Keeps one item per id, updating title/text when it already exists. Returns 1 if
// it is NEW (for the toast).
static int por(const char *id, int tipo, const char *titulo, const char *texto, const char *alvo) {
  int i;
  // DISMISSED DOES NOT COME BACK (avisodisp.h): not in the list, not on the island,
  // and not after a restart. The key is the event; a new event has another key.
  if (avisodisp_tem(id)) return 0;
  for (i = 0; i < n; i++) if (!strcmp(itens[i].id, id)) {
    snprintf(itens[i].titulo, sizeof itens[i].titulo, "%s", titulo);
    snprintf(itens[i].texto, sizeof itens[i].texto, "%s", texto);
    return 0;
  }
  if (n >= AV_MAX) { memmove(&itens[0], &itens[1], sizeof itens[0] * (AV_MAX - 1)); n = AV_MAX - 1; }
  memset(&itens[n], 0, sizeof itens[n]);
  snprintf(itens[n].id, sizeof itens[n].id, "%s", id);
  itens[n].tipo = tipo;
  snprintf(itens[n].titulo, sizeof itens[n].titulo, "%s", titulo);
  snprintf(itens[n].texto, sizeof itens[n].texto, "%s", texto);
  if (alvo) snprintf(itens[n].alvo, sizeof itens[n].alvo, "%s", alvo);
  itens[n].visto = foiVisto(id);
  itens[n].anunciar = !itens[n].visto;
  n++;
  return !itens[n - 1].visto;
}
static void tirar(const char *id) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(itens[i].id, id)) {
    memmove(&itens[i], &itens[i + 1], sizeof itens[0] * (size_t)(n - i - 1));
    n--; return;
  }
}
// THE TOAST CLOCK STARTS ON THE FIRST FRAME IN WHICH IT CAN BE SEEN, not when the
// notice arrives: the crash one is born at startup, with the profile screen in
// front, and with the clock running from there it had already expired by the time
// the home screen appeared (measured in the Mac preview: 32 s of startup, 6 s toast).
static int toastPendente;
static int demoAviso(const char *id, int tipo, const char *t, const char *x, const char *alvo) { return por(id, tipo, t, x, alvo); }
static void toast(int novos) {
  if (novos <= 0) return;
  toastN += novos;
  toastPendente = 1;
}

void avisos_idioma_definido(const char *codigo, const char *texto) {
  char id[72];
  int novo;
  snprintf(id, sizeof id, "idioma:%s", codigo ? codigo : "");
  pthread_mutex_lock(&trava);
  novo = por(id, AV_CANAL, i18n("Idioma"), texto ? texto : "", NULL);
  pthread_mutex_unlock(&trava);
  toast(novo);
}

int avisos_sessao_anterior_caiu(void) { return crashDetectado; }

void avisos_modo_seguro(const char *id, const char *titulo, const char *texto) {
  int novo;
  pthread_mutex_lock(&trava);
  novo = por(id, AV_CANAL, titulo ? titulo : "", texto ? texto : "", NULL);
  pthread_mutex_unlock(&trava);
  toast(novo);
}

int avisos_n_novos(void) {
  int i, k = 0;
  for (i = 0; i < n; i++) if (!itens[i].visto) k++;
  return k;
}

// --- crash and log -------------------------------------------------------------
// THE MARK HAS TWO LINES. The first ("1.4.1 2026-09-22 18:40") is the usual one:
// its existence at the next opening means the session did not go through
// avisos_encerrar. The second is the LAST SIGN OF LIFE (window event, session
// seconds and rss), and it exists because "did not say goodbye" alone separated
// nothing: 17 logs from 6 people on 1.4.0 and no line saying whether the TV killed
// the app in the background (last=hidden), whether it fell in the middle of use
// (last=alive with high rss), or whether the TV was switched off. Report 22b asked
// for exactly this.
static char marcaCab[64];
static char marcaSinal[96];
static void marcaEscrever(int leve) {
  char buf[180];
  snprintf(buf, sizeof buf, "%s\n%s\n", marcaCab, marcaSinal);
  if (leve) dados_gravar_leve(AV_MARCA_ARQ, buf);
  else      dados_gravar(AV_MARCA_ARQ, buf);
}
static void marcaGravar(void) {
  time_t t = time(NULL);
  struct tm tmv;
  localtime_r(&t, &tmv);
  snprintf(marcaCab, sizeof marcaCab, "%s %04d-%02d-%02d %02d:%02d", NV_VERSAO,
           tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
  snprintf(marcaSinal, sizeof marcaSinal, "ultimo=arranque t=0s");
  marcaEscrever(0);
}
// `evento` NULL = periodic heartbeat: it only rewrites every 60 s, and through the
// LIGHT write (on Tizen, the 15 s IDBFS clock instead of the 700 ms one). A window
// event is written right away and through the normal write: it is the signal that
// matters most and the one with the least time to reach disk before the TV kills
// the process.
void avisos_sinal(const char *evento, float rssMb) {
  static Uint32 ultBatida;
  Uint32 agora = SDL_GetTicks();
  if (!marcaCab[0]) return;                    // antes de avisos_iniciar
  if (!evento) {
    if (ultBatida && agora - ultBatida < 60000) return;
    ultBatida = agora;
  }
  snprintf(marcaSinal, sizeof marcaSinal, "ultimo=%s t=%us rss=%.0fMB",
           evento ? evento : "vivo", (unsigned)(agora / 1000), rssMb);
  marcaEscrever(evento == NULL);
}

static int idHead(const char **cab, char *aut, size_t nAut, char *via, size_t nVia, char *chave, size_t nChave) {
  const char *tcab[4];
  char tok[3000];
  if (trakt_ativo() && trakt_cabecalhos(tcab, aut, nAut, chave, nChave)) {
    snprintf(via, nVia, "X-Nuvio-Auth: trakt");
  } else if (sessao_token_copiar(tok, sizeof tok)) {
    // Pela COPIA (#203): a renovacao reescreve o token em outro fio.
    snprintf(aut, nAut, "Authorization: Bearer %s", tok);
    memset(tok, 0, sizeof tok);
    snprintf(via, nVia, "X-Nuvio-Auth: nuvio");
  } else return 0;
  cab[0] = aut; cab[1] = via; cab[2] = "Content-Type: application/json"; cab[3] = NULL;
  return 1;
}

static void jsonEsc(char *dst, size_t tam, const char *s) {
  size_t u = 0;
  for (; *s && u + 7 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { dst[u++] = '\\'; dst[u++] = (char)c; }
    else if (c == '\n') { dst[u++] = '\\'; dst[u++] = 'n'; }
    else if (c == '\r') continue;
    else if (c < 0x20) { u += (size_t)snprintf(dst + u, tam - u, "\\u%04x", c); }
    else dst[u++] = (char)c;
  }
  dst[u] = 0;
}

static int extrairRegistroId(const char *json, char *dst, unsigned tam) {
  const char *p, *q;
  size_t n;
  if (!dst || tam < 2) return 0;
  dst[0] = 0;
  if (!json) return 0;
  p = strstr(json, "registro_id");
  if (!p) p = strstr(json, "registroId");
  if (!p) p = strstr(json, "\\\"id\\\"");
  if (!p) return 0;
  p = strchr(p, ':');
  if (!p) return 0;
  p++;
  while (*p == ' ' || *p == '\t' || *p == '"') p++;
  q = p;
  while (*q && *q != '"' && *q != ',' && *q != '}' &&
         (unsigned char)*q > 0x20) q++;
  n = (size_t)(q - p);
  if (!n || n >= tam) return 0;
  // `"registro_id": null` is NOT a receipt: it is the Worker saying it did not
  // write. Without this, "null" was copied as the id and the diagnosis showed "sent".
  if (n == 4 && !strncmp(p, "null", 4)) return 0;
  memcpy(dst, p, n);
  dst[n] = 0;
  return 1;
}

int avisos_enviar_diagnostico(const char *execucao_id, const char *relatorio,
                              char *registro_id, unsigned tam_registro_id) {
  char aut[2200], via[40], chave[160], *esc = NULL, *corpo = NULL, *resp = NULL;
  const char *cab[5];
  char url[300];
  int status = 0, ok = 0;
  size_t n;
  if (registro_id && tam_registro_id) registro_id[0] = 0;
  if (!execucao_id || !*execucao_id || !relatorio || !NV_REC_URL[0]) return 0;
  if (!idHead(cab, aut, sizeof aut, via, sizeof via, chave, sizeof chave)) return 0;
  n = strlen(relatorio);
  esc = malloc(n * 2 + 8);
  corpo = malloc(n * 2 + 640);
  if (!esc || !corpo) goto fim;
  jsonEsc(esc, n * 2 + 8, relatorio);
  snprintf(corpo, n * 2 + 640,
           "{\"versao\":\"%s\",\"plataforma\":\"%s\",\"execucao_id\":\"%s\",\"texto\":\"%s\"}",
           NV_VERSAO,
#ifdef __EMSCRIPTEN__
#ifdef NV_VIDAA
           "vidaa",
#else
           "tizen",
#endif
#elif defined(NV_TPK)
           "tizen-tpk",
#elif defined(NV_ANDROID)
           "android",
#elif defined(NV_LINUX_DESKTOP)
           "linux-desktop",
#elif defined(__APPLE__)
           "mac",
#else
           "webos",
#endif
           execucao_id, esc);
  snprintf(url, sizeof url, "%s/v1/registro", NV_REC_URL);
  resp = rede_postar_st(url, 30, cab, corpo, &status);
  if (status >= 200 && status < 300 && resp &&
      extrairRegistroId(resp, registro_id, tam_registro_id)) ok = 1;
  printf("[diagnostico] envio %s: HTTP %d%s\n", ok ? "confirmado" : "falhou", status,
         ok ? "" : " (sem recibo desta execucao)");
  fflush(stdout);
fim:
  free(resp);
  free(corpo);
  free(esc);
  return ok;
}

// MANUAL SEND, from Settings (owner, 20/09/2026): the same path as the crash, with
// THIS session's log. `u` == &ATUAL chooses the source. On Tizen the current log is
// read from localStorage on the main thread before the send thread is born
// (avisos_enviar_registro_atual). On LG the file is the usual one.
static const int ATUAL = 1;
// AUTOMATIC SEND ("Enviar registros sozinho" setting, 20/09/2026): the same two
// sends, without a button. They do not touch envioEstado when they finish, so the
// "Enviar registro" line in Settings does not say "sent" for something the person
// did not press.
static const int AUTO_ATUAL = 2, AUTO_ANTERIOR = 3;
static const char *agoraTexto(void) {
  static char buf[40];
  time_t t = time(NULL);
  struct tm tmv;
  localtime_r(&t, &tmv);
  snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d (manual)", tmv.tm_year + 1900, tmv.tm_mon + 1,
           tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
  return buf;
}
static const char *agoraTextoAuto(const char *marca) {
  static char buf[48];
  time_t t = time(NULL);
  struct tm tmv;
#ifdef _WIN32
  localtime_s(&tmv, &t);
#else
  localtime_r(&t, &tmv);
#endif
  snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d (%s)", tmv.tm_year + 1900,
           tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min, marca);
  return buf;
}
#ifdef __EMSCRIPTEN__
static char *logAtual;
#endif
#include "avisos_corte.inc"
static unsigned ultimoHashAuto;   // changes only after a send that the server accepted
static void *enviarRegistro(void *u) {
  unsigned hAuto = 0;
  static char aut[2200], via[40], chave[160];
  const char *cab[5];
  char *texto = NULL, *corpo, *resp;
  size_t nTexto = 0;
  int status = 0;
  int manual = (u == &ATUAL || u == &AUTO_ATUAL);
  int automatico = (u == &AUTO_ATUAL || u == &AUTO_ANTERIOR);
  int comAnterior = (u == &ATUAL);
#ifdef __EMSCRIPTEN__
  { const char *fonte = manual ? logAtual : logAnterior;
    if (fonte) { texto = strdup(fonte); if (texto) nTexto = strlen(texto); } }
#else
  { const char *arq = manual ? registro_arquivo() : (AV_LOG_ANTERIOR && AV_LOG_ANTERIOR[0] ? AV_LOG_ANTERIOR : "");
    FILE *f = (arq && arq[0]) ? fopen(arq, "rb") : NULL;
    if (f) {
      size_t max = automatico ? AV_REGISTRO_AUTO_MAX : AV_REGISTRO_MAX;
      FILE *ant = NULL;
      char *cauda = NULL;
      size_t nCauda = 0;
      if (comAnterior) ant = fopen(AV_LOG_ANTERIOR, "rb");
      if (ant) {
        cauda = malloc(max / 4 + 1);
        if (cauda) nCauda = lerRegistroCabecaCauda(ant, cauda, max / 4);
        fclose(ant);
        if (nCauda && !strstr(cauda, "[player]") && !strstr(cauda, "[video]") &&
            !strstr(cauda, "[queda]")) { free(cauda); cauda = NULL; nCauda = 0; }
      }
      texto = malloc(max + nCauda + 64);
      if (texto) nTexto = lerRegistroCabecaCauda(f, texto, max);
      if (texto && nCauda && nTexto + 32 + nCauda < max + nCauda + 64) {
        int m = snprintf(texto + nTexto, 48, "\n--- sessao anterior ---\n");
        if (m > 0) {
          memcpy(texto + nTexto + m, cauda, nCauda);
          nTexto += (size_t)m + nCauda;
          texto[nTexto] = 0;
        }
      }
      free(cauda);
      fclose(f);
    } }
#endif
  if (automatico && texto) nTexto = cortarCabecaCauda(texto, nTexto, AV_REGISTRO_AUTO_MAX);
  // AUTOMATIC SEND WITH NOTHING NEW DOES NOT UPLOAD (#203). When idle on the menu the
  // log does not grow, and the TV resent the same 200 KB every 5 min: D1 received
  // ~2 GB/day and the writes delayed the other routes. Same text as the last
  // successful upload = nothing to do.
  if (automatico && texto) {
    size_t k;
    hAuto = 2166136261u;
    for (k = 0; k < nTexto; k++) hAuto = (hAuto ^ (unsigned char)texto[k]) * 16777619u;
    if (hAuto == ultimoHashAuto) { free(texto); envioEstado = 0; return NULL; }
  }
  if (!idHead(cab, aut, sizeof aut, via, sizeof via, chave, sizeof chave)) {
    if (!automatico) { pthread_mutex_lock(&trava); envMotivo = AVISOS_ENVIO_CONTA; envHttp = 0; pthread_mutex_unlock(&trava); }
    free(texto); envioEstado = automatico ? 0 : 3; return NULL;
  }
  corpo = malloc(nTexto * 2 + 512);
  if (!corpo) { free(texto); envioEstado = 3; return NULL; }
  { char *esc = malloc(nTexto * 2 + 8);
    if (!esc) { free(corpo); free(texto); envioEstado = 3; return NULL; }
    jsonEsc(esc, nTexto * 2 + 8, texto ? texto : "");
    snprintf(corpo, nTexto * 2 + 512,
             "{\"versao\":\"%s\",\"plataforma\":\"%s\",\"quando\":\"%s\",\"texto\":\"%s\"}",
             NV_VERSAO,
#ifdef __EMSCRIPTEN__
#ifdef NV_VIDAA
             "vidaa",
#else
             "tizen",
#endif
#elif defined(NV_TPK)
             "tizen-tpk",
#elif defined(NV_ANDROID)
             "android",
#elif defined(NV_LINUX_DESKTOP)
           "linux-desktop",
#elif defined(__APPLE__)
             "mac",
#else
             "webos",
#endif
             u == &AUTO_ATUAL ? agoraTextoAuto("auto") :
             u == &AUTO_ANTERIOR ? agoraTextoAuto("anterior") :
             manual ? agoraTexto() : crashQuando, esc);
    free(esc); }
  { long linhas = 0; size_t k;
    for (k = 0; texto && k < nTexto; k++) if (texto[k] == '\n') linhas++;
    if (!automatico) { pthread_mutex_lock(&trava); envBytes = (long)nTexto; envLinhas = (int)linhas; pthread_mutex_unlock(&trava); } }
  free(texto);
  { char url[300];
    Uint32 t0 = SDL_GetTicks();
    snprintf(url, sizeof url, "%s/v1/registro", NV_REC_URL);
    resp = rede_postar_repetindo(url, 30, cab, corpo, &status, 3);
    if (automatico && status >= 200 && status < 300) ultimoHashAuto = hAuto;
    if (!automatico) {
      char id[32], cod[8] = "";
      int ok = status >= 200 && status < 300;
      // The code: the one from the receipt when the server already sends it ("codigo"),
      // otherwise the one derived from registro_id (regcodigo.h). Both give the same result.
      if (ok && resp) {
        const char *c = strstr(resp, "\"codigo\"");
        if (c && (c = strchr(c, ':')) != NULL) {
          int j = 0;
          c++;
          while (*c == ' ' || *c == '"') c++;
          while (j < 6 && ((*c >= '0' && *c <= '9') || (*c >= 'A' && *c <= 'Z'))) cod[j++] = *c++;
          cod[j] = 0;
          if (j != 6) cod[0] = 0;
        }
        if (!cod[0] && extrairRegistroId(resp, id, sizeof id)) regcodigo_de_id(id, cod);
      }
      pthread_mutex_lock(&trava);
      envHttp = status;
      snprintf(envCodigo, sizeof envCodigo, "%s", cod);
      envMotivo = ok ? AVISOS_ENVIO_OK
                : status > 0 ? AVISOS_ENVIO_SERVIDOR
                : rede_saude_offline() ? AVISOS_ENVIO_OFFLINE
                : SDL_GetTicks() - t0 >= 29000u ? AVISOS_ENVIO_PRAZO : AVISOS_ENVIO_CONEXAO;
      envPendenteRede = envMotivo == AVISOS_ENVIO_OFFLINE;
      pthread_mutex_unlock(&trava);
      if (cod[0]) {
        char linha[48];
        snprintf(linha, sizeof linha, "%s %ld\n", cod, (long)time(NULL));
        dados_gravar("registro-codigo.txt", linha);
      }
    } else {
      pthread_mutex_lock(&trava); envAutoQuando = time(NULL); envAutoHttp = status; pthread_mutex_unlock(&trava);
    } }
  free(corpo);
  free(resp);
  envioEstado = automatico ? 0 : (status >= 200 && status < 300) ? 2 : 3;
  printf("[avisos] registro enviado%s: HTTP %d\n", automatico ? " (sozinho)" : "", status);
  fflush(stdout);
  return NULL;
}

// --- canal do dono ------------------------------------------------------------
static int versaoMaior(const char *a, const char *b) {   // a > b ?
  int ma = 0, na = 0, pa = 0, mb = 0, nb = 0, pb = 0;
  sscanf(a, "%d.%d.%d", &ma, &na, &pa);
  sscanf(b, "%d.%d.%d", &mb, &nb, &pb);
  if (ma != mb) return ma > mb;
  if (na != nb) return na > nb;
  return pa > pb;
}
static void hojeIso(char *dst, size_t tam) {
  time_t t = time(NULL);
  struct tm tmv;
  localtime_r(&t, &tmv);
  snprintf(dst, tam, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
}
static void *fioCanalFn(void *u) {
  const char *cab[3];
  char cabEtag[100];
  char *corpo;
  (void)u;
  cab[0] = NULL;
  if (canalEtag[0]) { snprintf(cabEtag, sizeof cabEtag, "If-None-Match: %s", canalEtag); cab[0] = cabEtag; cab[1] = NULL; }
  corpo = rede_baixar_com(AV_CANAL_URL, 15, cab);
  if (corpo && strchr(corpo, '[')) {
    const char *p = js_raiz_array(corpo);
    char hoje[12];
    int novos = 0;
    hojeIso(hoje, sizeof hoje);
    pthread_mutex_lock(&trava);
    while (p) {
      const char *f = js_fim(p);
      char id[72] = "", desde[12] = "", ate[12] = "", plat[12] = "", ateV[16] = "";
      char tit[160] = "", titEn[160] = "", txt[420] = "", txtEn[420] = "";
      // Every language other than Portuguese reads the text in English: the channel only
      // has pt and en, and English is the one most people understand. Only Portuguese
      // (Brazilian and European) reads Portuguese.
      int ingles = ajustes_idioma() != IDIOMA_PT && ajustes_idioma() != IDIOMA_PTPT, ok = 1;
      js_texto(p, f, "id", id, sizeof id);
      js_texto(p, f, "desde", desde, sizeof desde);
      js_texto(p, f, "ate", ate, sizeof ate);
      js_texto(p, f, "plataforma", plat, sizeof plat);
      js_texto(p, f, "ate_versao", ateV, sizeof ateV);
      js_texto(p, f, "titulo", tit, sizeof tit);
      js_texto(p, f, "titulo_en", titEn, sizeof titEn);
      js_texto(p, f, "texto", txt, sizeof txt);
      js_texto(p, f, "texto_en", txtEn, sizeof txtEn);
      if (!id[0] || !tit[0]) ok = 0;
      if (desde[0] && strcmp(hoje, desde) < 0) ok = 0;
      if (ate[0] && strcmp(hoje, ate) > 0) ok = 0;
      if (ateV[0] && versaoMaior(NV_VERSAO, ateV)) ok = 0;
#ifdef __EMSCRIPTEN__
#ifdef NV_VIDAA
      if (plat[0] && strcmp(plat, "todas") && strcmp(plat, "vidaa")) ok = 0;
#else
      if (plat[0] && strcmp(plat, "todas") && strcmp(plat, "tizen")) ok = 0;
#endif
#elif defined(NV_TPK)
      // The .tpk is also Samsung: the usual "tizen" applies, plus "tizen-tpk" only for
      // it. The app's own preview announcement (id with "tpk-preview") makes no sense
      // inside it.
      if (plat[0] && strcmp(plat, "todas") && strcmp(plat, "tizen") && strcmp(plat, "tizen-tpk")) ok = 0;
      if (strstr(id, "tpk-preview")) ok = 0;
#elif defined(NV_ANDROID)
      if (plat[0] && strcmp(plat, "todas") && strcmp(plat, "android")) ok = 0;
#else
      if (plat[0] && strcmp(plat, "todas") && strcmp(plat, "lg")) ok = 0;
#endif
      { char cid[72];
        snprintf(cid, sizeof cid, "canal:%s", id);
        if (ok) novos += por(cid, AV_CANAL, ingles && titEn[0] ? titEn : tit,
                             ingles && txtEn[0] ? txtEn : txt, NULL);
        else tirar(cid); }
      p = js_prox(f);
    }
    pthread_mutex_unlock(&trava);
    toast(novos);
    printf("[avisos] canal lido: %d aviso(s) novo(s)\n", novos);
    fflush(stdout);
  }
  free(corpo);
  canalVivo = 0;
  return NULL;
}

// --- ciclo ---------------------------------------------------------------------------
#ifdef NV_WEBOS
// "chave":"valor" from a flat JSON of nyx, without depending on js.c: 1 if found.
static int nyxCampo(const char *txt, const char *chave, char *out, size_t cap) {
  char alvo[64];
  const char *p, *f;
  snprintf(alvo, sizeof alvo, "\"%s\"", chave);
  out[0] = 0;
  if (!txt || !(p = strstr(txt, alvo))) return 0;
  p = strchr(p + strlen(alvo), '"');
  if (!p || !(f = strchr(++p, '"')) || (size_t)(f - p) >= cap) return 0;
  memcpy(out, p, (size_t)(f - p)); out[f - p] = 0;
  return 1;
}
// THE [tv] LINE OF webOS. Android and .tpk already send model and system; LG did not
// send anything, and issue #265 (50NANO80ASA, freezes and drops on 2.0.0) could not
// be matched to any log. Both files are from nyx; if the app's jail does not allow
// reading them, the line says so instead of disappearing.
static int tvWebosLinha(char *linha, size_t cap, char *modeloOut, size_t capModelo) {
  static const char *const arqs[] = { "/var/run/nyx/device_info.json", "/var/run/nyx/os_info.json" };
  char buf[2][4096] = { "", "" }, modelo[64], placa[64], versao[48], build[64];
  for (int i = 0; i < 2; i++) {
    FILE *f = fopen(arqs[i], "rb");
    if (!f) continue;
    buf[i][fread(buf[i], 1, sizeof buf[i] - 1, f)] = 0;
    fclose(f);
  }
  if (!buf[0][0] && !buf[1][0]) { snprintf(linha, cap, "[tv] webos: /var/run/nyx ilegivel"); if (modeloOut) snprintf(modeloOut, capModelo, "webos"); return 0; }
  if (!nyxCampo(buf[0], "product_id", modelo, sizeof modelo)) nyxCampo(buf[0], "device_name", modelo, sizeof modelo);
  nyxCampo(buf[0], "hardware_id", placa, sizeof placa);
  nyxCampo(buf[1], "webos_release", versao, sizeof versao);
  nyxCampo(buf[1], "webos_manufacturing_version", build, sizeof build);
  snprintf(linha, cap, "[tv] modelo=%s host=webos-%s placa=%s fw=%s app=%s", modelo[0] ? modelo : "?",
           versao[0] ? versao : "?", placa[0] ? placa : "?", build[0] ? build : "?", NV_VERSAO);
  if (modeloOut) snprintf(modeloOut, capModelo, "%s", modelo[0] ? modelo : "webos");
  return 1;
}
static void tvWebos(void) {
  char linha[256];
  tvWebosLinha(linha, sizeof linha, NULL, 0);
  printf("%s\n", linha);
}
// For the startup report (arranque.c), which runs before avisos_iniciar.
void avisos_tv_linha(char *linha, size_t cap, char *modelo, size_t capModelo) {
  tvWebosLinha(linha, cap, modelo, capModelo);
}
// STARTUP FAILURE REPORT (#317). A TV that falls before the home screen exists does
// not live long enough for the automatic send (and may not even have an account). On
// the next opening, startup sends the trace and the drop report ONCE, via
// /v1/registro/arranque (no account, with caps on the server; the same one the
// Android watchdog uses). SYNCHRONOUS and short: `segundos` as the cap, no loop.
// Whether it SENDS is decided by arranque.c (the "Enviar registros sozinho"
// setting). Returns 1 if the server confirmed.
int avisos_enviar_arranque(const char *relato, const char *tv, int segundos) {
  char url[300], *esc, *corpo, *resp;
  const char *cab[2] = { "Content-Type: application/json", NULL };
  int status = 0, ok = 0;
  size_t n;
  if (!relato || !*relato || !NV_REC_URL[0]) return 0;
  n = strlen(relato);
  esc = malloc(n * 2 + 8);
  corpo = malloc(n * 2 + 512);
  if (!esc || !corpo) { free(esc); free(corpo); return 0; }
  jsonEsc(esc, n * 2 + 8, relato);
  snprintf(corpo, n * 2 + 512,
           "{\"versao\":\"%s\",\"plataforma\":\"webos\",\"quando\":\"arranque queda\",\"tv\":\"%s\",\"texto\":\"%s\"}",
           NV_VERSAO, tv ? tv : "webos", esc);
  snprintf(url, sizeof url, "%s/v1/registro/arranque", NV_REC_URL);
  resp = rede_postar_st(url, segundos, cab, corpo, &status);
  ok = status >= 200 && status < 300;
  printf("[arranque] relato de falha de arranque: HTTP %d\n", status);
  fflush(stdout);
  free(resp); free(corpo); free(esc);
  return ok;
}
#endif

void avisos_iniciar(void) {
  char *m;
#ifdef NV_WEBOS
  tvWebos();
  // First of all: the report of the previous drop goes into this session's log (and is
  // what the automatic send carries), and the logger is armed again.
  { char qd[700];
    if (dados_caminho(qd, sizeof qd, "queda.txt")) { queda_relatar(qd); queda_armar(qd);
#ifdef NV_WEBOS
      arranque_espelhar_queda();   // o relato continua tambem em /tmp (#317)
#endif
    } }
#endif
  vistosLer();
  m = dados_ler(AV_MARCA_ARQ);
  // A PRESENT MARK IS NOT A CRASH when the previous session said goodbye outside IDBFS
  // (issue #120; see dados_despedida_ler). On Tizen, removing the mark may not reach
  // IndexedDB before the process dies, and the TV closing the app while hidden (Home,
  // Exit, power off) is not the app falling.
  { int desp = dados_despedida_ler();
    if (m && desp) {
      printf("[avisos] marca da sessao anterior presente, mas ela se despediu (%s): nao e crash\n",
             desp == 1 ? "saida pelo app" : "pagina escondida, a TV fechou em segundo plano");
      fflush(stdout);
      free(m); m = NULL;
    } }
#ifdef NV_ANDROID
  // A PRESENT MARK IS NOT A CRASH when Android itself says it killed the process for an
  // update, a forced stop, or the app being swiped out of recents (saidaandroid.h).
  // Without this, those exits lit the drop warning and, under 60 s, pushed safe mode.
  if (m && saida_android_nao_foi_queda(getenv("NUVIO_SAIDA_ANTERIOR"))) {
    printf("[avisos] marca da sessao anterior presente, mas o Android a encerrou sem queda: nao e crash\n");
    fflush(stdout);
    free(m); m = NULL;
  }
#endif
  if (m) {
    char v[24] = "", sinal[96] = "";
    const char *nl;
    // The mark looks like "1.3.1 2026-09-19 18:40"; since 1.4.1 it has a second line
    // with the last sign of life (see marcaGravar). An old mark does not have the second one.
    sscanf(m, "%23s %39[^\n]", v, crashQuando);
    nl = strchr(m, '\n');
    if (nl && nl[1]) sscanf(nl + 1, "%95[^\n]", sinal);
    crashDetectado = 1;
    free(m);
    printf("[avisos] a sessao anterior (%s, %s) nao se despediu: marca presente; %s\n",
           v, crashQuando, sinal[0] ? sinal : "no last signal (old mark)");
    fflush(stdout);
#ifdef __EMSCRIPTEN__
    lerLogAnterior();
#endif
    { char id[72], tit[160], txt[420];
      snprintf(id, sizeof id, "crash:%s", crashQuando);
      snprintf(tit, sizeof tit, "%s", i18n("O app fechou sozinho"));
      snprintf(txt, sizeof txt, i18n("Em %s o Nuvio parou sem avisar. Se quiser, envie o registro daquela sessão para ajudar a encontrar a causa."), crashQuando);
      // NO CARD AND NO TOAST AT STARTUP (owner, 23/09/2026: "remove the message to send
      // the log when entering the app, we already have the logs"). The drop only stays in
      // the Notices list, silently. Whoever turned on automatic sending keeps sending the
      // previous log (avisos_envio_auto_passo).
      pthread_mutex_lock(&trava);
      (void)por(id, AV_CRASH, tit, txt, NULL);
      pthread_mutex_unlock(&trava); }
  }
  marcaGravar();
  canalProximo = SDL_GetTicks() + 8000;   // after the home screen, not together with it
  // DEMO: NUVIO_AVISOS_DEMO=1 puts one item of each type in the list, to look at the
  // panel without waiting for a friend, a premiere, a new version or a real crash. Only
  // in the preview; the TV has no such environment.
  { const char *demo = getenv("NUVIO_AVISOS_DEMO");
    if (demo && demo[0] == '1') {
      int novos = 0;
      pthread_mutex_lock(&trava);
      // FAKE DATA, not a label: the texts below imitate what the network would bring (a
      // friend's name, a title, an owner notice), so they go through demoAviso and not
      // i18n: the i18n sweep knows this.
      novos += demoAviso("demo:rec", AV_REC, i18n("Recomendação de amigo"),
                   "Gustavo recomendou \"The Gentlemen\": \"vale cada minuto\". Abra Salvos para ver.", NULL);
      novos += demoAviso("demo:agenda", AV_AGENDA, i18n("Episódio novo"),
                   "Outlander — T7E9 · Unfinished Business", "tt3006802");
      novos += demoAviso("demo:update", AV_UPDATE, i18n("Atualização disponível"),
                   "Versão 1.3.2 disponível. Você está na 1.3.1.", "1.3.2");
      novos += demoAviso("demo:canal", AV_CANAL, "Guia de TV demorando",
                   "Na 1.3.1 o guia espera a rede a cada abertura. A 1.3.2 corrige. — Henrique", NULL);
      novos += demoAviso("demo:crash", AV_CRASH, i18n("O app fechou sozinho"),
                   "Em 2026-09-19 18:57 o Nuvio parou sem avisar. Se quiser, envie o registro daquela sessão para ajudar a encontrar a causa.", NULL);
      pthread_mutex_unlock(&trava);
      toast(novos);
      cartaoPendente = 1; snprintf(cartaoId, sizeof cartaoId, "demo:crash");
      if (!crashQuando[0]) snprintf(crashQuando, sizeof crashQuando, "2026-09-19 18:57");
    } }
}

void avisos_mostrar_se_houver(void) {
  if (!cartaoPendente || cartao || aberto) return;
  cartaoPendente = 0;
  cartao = 1; cartaoFoco = 0;
#ifdef NV_TOUCH_UI
  crashPhoneReiniciar();
#endif
}
int avisos_cartao_aberto(void) { return cartao; }

static void cartaoFechar(void) {
  cartao = 0;
#ifdef NV_TOUCH_UI
  crashPhoneReiniciar();
#endif
  pthread_mutex_lock(&trava);
  marcarVisto(cartaoId);
  { int i; for (i = 0; i < n; i++) if (!strcmp(itens[i].id, cartaoId)) itens[i].visto = 1; }
  pthread_mutex_unlock(&trava);
  vistosSujos = 1;
}

static void enviarAgora(void) {
  if (envioEstado == 1) return;
  if (!NV_REC_URL[0]) { envioEstado = 3; return; }
  envioEstado = 1;
  if (pthread_create(&fioEnvio, NULL, enviarRegistro, NULL) == 0) pthread_detach(fioEnvio);
  else envioEstado = 3;
}

static int cartaoEvento(const SDL_Event *e) {
  SDL_Keycode k = e->key.keysym.sym;
  int sc = e->key.keysym.scancode;
  if (e->type != SDL_KEYDOWN) return 1;
  if (e->key.repeat) return 1;
  if (k == SDLK_LEFT)  { cartaoFoco = 0; return 1; }
  if (k == SDLK_RIGHT) { cartaoFoco = 1; return 1; }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || sc == NV_SCANCODE_BACK) { cartaoFechar(); return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (envioEstado == 2 || envioEstado == 3) { cartaoFechar(); return 1; }   // only "Fechar" after sending
    if (cartaoFoco == 0) enviarAgora();
    else cartaoFechar();
    return 1;
  }
  return 1;
}

// Card button: the TABLE PILL (botoes.h). "Enviar registro" is the primary (72 px,
// filled surface), "Agora nao" the secondary (56 px, outline only). Hierarchy is size
// and weight, not a second colour. They align on the BASELINE. `ar/ag/ab` are left
// over from the old signature; the table reads the highlight by itself.
static float botao(float x, float y, const char *rot, int foco, float a, float ar, float ag, float ab, int primario) {
  float h = primario ? BOTAO_H_PRIMARIO : BOTAO_H_SECUNDARIO;
  GfxRect r = { x, y + (BOTAO_H_PRIMARIO - h), botao_largura(rot, NULL, primario), h };
  (void)ar; (void)ag; (void)ab;
  botao_pilula(r, rot, NULL, foco ? 1.0f : 0.0f, primario, 0, a);
  return r.w;
}

// POINTER (#99). The card is a layer; the buttons set focus through the SAME variable
// as the arrows (cartaoFoco), and the OK click does the rest. After sending there is
// only "Fechar", which any OK triggers: focusing has nothing to move.
static void ponteiroCartao(int i, int b) {
  (void)b;
  if (!cartao || envioEstado != 0 || i < 0 || i > 1 || cartaoFoco == i) return;
  cartaoFoco = i;
}

#ifdef NV_TOUCH_UI
static TelefoneCartao crashPhone;
static void crashPhoneReiniciar(void) { telefonecartao_limpar(&crashPhone); }
static int crashPhoneRolar(const PonteiroRolagem *e) {
  return cartao ? toquerol_evento(&crashPhone.rolagem, e) : 0;
}
static void crashPhoneAcao(int i, int b) {
  (void)b;
  if (!cartao || cartaoA <= .99f) return;
  if (envioEstado == 0 && i == 0) { cartaoFoco = 0; enviarAgora(); }
  else { cartaoFoco = 1; cartaoFechar(); }
}
static float crashPhoneCorpo(float x, float y, float w, float a) {
  float ini = y; char txt[300];
  y += telefonecartao_titulo("O app fechou sozinho", x, y, w, a);
  snprintf(txt, sizeof txt, i18n("Em %s o Nuvio parou sem avisar. O registro daquela sessão (os últimos 200 KB do log, sem senhas nem chaves) ajuda a achar a causa. Quer enviar?"), crashQuando);
  y += txt_bloco_corta(TXT_BODY, txt, 200, 203, 210, x, y, w, 34, a, 0) + 24;
  if (envioEstado > 0) y += telefonecartao_texto(TXT_BODY, envioEstado == 1 ? "Enviando…"
                                     : envioEstado == 2 ? "Registro enviado. Obrigado." : "Não foi possível enviar agora.", x, y, w, 34, a);
  return y - ini;
}
static void cartaoPhoneDesenhar(float a) {
  telefonecartao_medir(&crashPhone, NV_TELA_W, NV_TELA_H, envioEstado == 0 ? 2 : 1);
  GfxRect r = crashPhone.corpo;
  float h = crashPhoneCorpo(r.x, r.y, r.w, 0);
  telefonecartao_comecar(&crashPhone, h, envioEstado, cartao && a > .99f, crashPhoneRolar, a);
  crashPhoneCorpo(r.x, r.y - crashPhone.offset, r.w, a);
  gfx_sem_recorte();
  if (envioEstado == 0) {
    telefonecartao_botao(&crashPhone, 0, "Enviar registro", cartaoFoco == 0, NULL, crashPhoneAcao, 0, a);
    telefonecartao_botao(&crashPhone, 1, "Agora não", cartaoFoco == 1, NULL, crashPhoneAcao, 0, a);
  } else telefonecartao_botao(&crashPhone, 0, "Fechar", 1, NULL, crashPhoneAcao, 1, a);
}
#endif

static void cartaoDesenhar(void) {
  const float W = 980.0f, H = 336.0f;
  float a = cartaoA, x = (NV_TELA_W - W) * 0.5f, y = (NV_TELA_H - H) * 0.5f + (1.0f - a) * 30.0f;
  float ar, ag, ab, bx;
  int alvos = cartao && a > 0.99f;
  char txt[300];
  if (cartao) ponteiro_camada();
  if (a < 0.01f) return;
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo()) { cartaoPhoneDesenhar(a); return; }
#endif
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.70f * a);
  // Keeps the card's ambient light to give depth without making the action's focus
  // state a saturated block.
  gfx_vidro_ou_solido((GfxRect){ x, y, W, H }, 28.0f / H, GFX_VIDRO_DENS_MODAL, a, 0.055f, 0.058f, 0.068f, 0.94f);
  if (!ajustes_vidro()) gfx_luz_canto((GfxRect){ x, y, W, H }, 28.0f / H, W * 0.05f, -W * 0.15f, W * 0.5f, ar, ag, ab, 0.22f * a);
  gfx_cor((GfxRect){ x + 56.0f, y + 56.0f, 56.0f, 56.0f }, 0.5f, 0.16f, 0.17f, 0.20f, a);
  gfx_icone((GfxRect){ x + 69.0f, y + 69.0f, 30.0f, 30.0f }, "fluxo", 0.62f, 0.80f, 0.96f, a);
  { TxtLinha t = txt_linha(TXT_TITULO3, i18n("O app fechou sozinho"), 246, 247, 252, 255);
    txt_desenhar_alpha(t, x + 136.0f, y + 52.0f, a); }
  snprintf(txt, sizeof txt, i18n("Em %s o Nuvio parou sem avisar. O registro daquela sessão (os últimos 200 KB do log, sem senhas nem chaves) ajuda a achar a causa. Quer enviar?"), crashQuando);
  txt_bloco(TXT_BODY, txt, 200, 203, 210, x + 56.0f, y + 132.0f, W - 112.0f, 34.0f, a, 3);
  bx = x + 56.0f;
  if (envioEstado == 1) {
    TxtLinha t = txt_linha(TXT_BODY, i18n("Enviando…"), 200, 203, 210, 255);
    txt_desenhar_alpha(t, bx, y + H - 56.0f - BOTAO_H_PRIMARIO + 22.0f, a);
  } else if (envioEstado == 2 || envioEstado == 3) {
    TxtLinha t = txt_linha(TXT_BODY, envioEstado == 2 ? i18n("Registro enviado. Obrigado.") : i18n("Não foi possível enviar agora."),
                           envioEstado == 2 ? 120 : 237, envioEstado == 2 ? 200 : 77, envioEstado == 2 ? 140 : 77, 255);
    txt_desenhar_alpha(t, bx, y + H - 56.0f - BOTAO_H_PRIMARIO + 22.0f, a);
    { float bw = botao_largura(i18n("Fechar"), NULL, 1), by = y + H - 56.0f - BOTAO_H_PRIMARIO;
      if (alvos) ponteiro_alvo(x + W - 56.0f - bw, by, bw, BOTAO_H_PRIMARIO, ponteiroCartao, NULL, 0, 0);
      botao(x + W - 56.0f - bw, by, i18n("Fechar"), 1, a, ar, ag, ab, 1); }
  } else {
    float by = y + H - 56.0f - BOTAO_H_PRIMARIO, bw;
    if (alvos) ponteiro_alvo(bx, by, botao_largura(i18n("Enviar registro"), NULL, 1), BOTAO_H_PRIMARIO,
                             ponteiroCartao, NULL, 0, 0);
    bx += botao(bx, by, i18n("Enviar registro"), cartaoFoco == 0, a, ar, ag, ab, 1) + BOTAO_GAP;
    bw = botao_largura(i18n("Agora não"), NULL, 0);
    // The secondary is lower and aligns by the baseline (see button).
    if (alvos) ponteiro_alvo(bx, by + BOTAO_H_PRIMARIO - BOTAO_H_SECUNDARIO, bw, BOTAO_H_SECUNDARIO,
                             ponteiroCartao, NULL, 1, 0);
    botao(bx, by, i18n("Agora não"), cartaoFoco == 1, a, ar, ag, ab, 0);
  }
}

void avisos_encerrar(void) {
  dados_despedida_fim();   // on Tizen: synchronous, valid even if the delete below does not reach disk
  dados_apagar(AV_MARCA_ARQ);
  vistosGravar();
  seguro_encerrar();   // confirms what was under test and closes the session in the journal
}

// Sources the app already has: one item per state, updated on each pass.
static void colherLocais(void) {
  int novos = 0;
  pthread_mutex_lock(&trava);
  // Recomendacoes
  { int k = recomenda_ativo() ? recomenda_n_novas() : 0;
    if (k > 0) {
      char txt[200];
      RecItem r;
      snprintf(txt, sizeof txt, k == 1 ? i18n("%d recomendação nova de um amigo. Abra Salvos para ver.")
                                       : i18n("%d recomendações novas de amigos. Abra Salvos para ver."), k);
      novos += por("rec", AV_REC, i18n("Recomendação de amigo"), txt, NULL);
      // ONCE PER RECOMMENDATION, not per list item: the "rec" item is single (the count is
      // swapped in place), but each new recommendation that arrives is a new topic for the
      // island ("Ana recommended Fallout"). It stores the id of the last announced one; the
      // newest one, different from it and not yet seen, is announced.
      if (recomenda_item(0, &r) && !r.visto && r.id != recAnunciada) {
        int i;
        recAnunciada = r.id;
        for (i = 0; i < n; i++) if (!strcmp(itens[i].id, "rec")) {
          if (!itens[i].anunciar) { itens[i].anunciar = 1; novos++; }
        }
      }
    } else tirar("rec"); }
  // FRIEND REQUESTS: a single line, with the count, which leads to the Friends tab.
  // The key is the newest request: a new request lights the "new" dot again, the same
  // request read again does not. The island already announced the topic
  // (ilhasinais.c), so the line does not go to the island (anunciar = 0).
  { int k = recomenda_ativo() ? recomenda_n_pedidos() : 0, i;
    char id[40] = "";
    RecPessoa p;
    if (k > 0 && recomenda_pedido(0, &p) && p.pub[0]) snprintf(id, sizeof id, "pedidos:%s", p.pub);
    for (i = n - 1; i >= 0; i--)
      if (!strncmp(itens[i].id, "pedidos:", 8) && strcmp(itens[i].id, id)) tirar(itens[i].id);
    if (id[0]) {
      char txt[200];
      snprintf(txt, sizeof txt, k == 1 ? i18n("%d pessoa quer ser sua amiga.")
                                       : i18n("%d pessoas querem ser suas amigas."), k);
      (void)por(id, AV_PEDIDO, i18n("Pedidos de amizade"), txt, NULL);
      for (i = 0; i < n; i++) if (!strcmp(itens[i].id, id)) itens[i].anunciar = 0;
    } }
  // Atualizacao
  { const char *v = atualizacao_nova();
    if (v && v[0]) {
      char id[72], txt[200];
      snprintf(id, sizeof id, "update:%s", v);
      snprintf(txt, sizeof txt, i18n("Versão %s disponível. Você está na %s."), v, NV_VERSAO);
      novos += por(id, AV_UPDATE, i18n("Atualização disponível"), txt, v);
    } }
  // Schedule: overdue reminders (agendaviso.c keeps opening its own card; here is the
  // trace in the list for those who closed the card without reading it).
  { const AgItem *dev[8];
    int q = agenda_devidos(dev, 8), i;
    for (i = 0; i < q; i++) {
      char id[72], txt[300];
      snprintf(id, sizeof id, "agenda:%s:%s", dev[i]->imdb, dev[i]->dataProx);
      if (dev[i]->temporada > 0 && dev[i]->episodio > 0)
        snprintf(txt, sizeof txt, i18n("%s — T%dE%d%s%s"), dev[i]->titulo, dev[i]->temporada, dev[i]->episodio,
                 dev[i]->nomeEp[0] ? " · " : "", dev[i]->nomeEp);
      else snprintf(txt, sizeof txt, "%s", dev[i]->titulo);
      novos += por(id, AV_AGENDA, i18n("Episódio novo"), txt, dev[i]->imdb);
    } }
  pthread_mutex_unlock(&trava);
  toast(novos);
}

void avisos_atualizar(float dt, Uint32 agora) {
  static Uint32 ultColheita;
  entrada = anim_mola(entrada, aberto ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  cartaoA = anim_mola(cartaoA, cartao ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  if (agora - ultColheita > 2000) { ultColheita = agora; colherLocais(); }
#ifdef NV_LEVE
  canalProximo = agora + AV_CANAL_INTERVALO_MS;   // build de diagnostico: sem canal
#endif
#ifdef NV_NUVIOFY
  // Casa (2026-12-12): the original author's remote channel (avisos.json) is never
  // downloaded in Nuviofy. Local notices (new episodes, etc.) are collected above.
  canalProximo = agora + AV_CANAL_INTERVALO_MS;
#endif
  if (agora >= canalProximo && !canalVivo) {
    canalVivo = 1;
    canalProximo = agora + AV_CANAL_INTERVALO_MS;
    if (pthread_create(&fioCanal, NULL, fioCanalFn, NULL) == 0) pthread_detach(fioCanal);
    else canalVivo = 0;
  }

  // The threshold for the long OK on the central, with the finger still on the button.
  if (aberto && segurar_venceu(SDL_GetTicks(), okDesde, "avisos")) soltarOk(1);
  if (!aberto) okDesde = 0;
  if (vistosSujos && !aberto) vistosGravar();
  avisos_envio_auto_passo(agora);
}

int  avisos_aberto(void) { return aberto; }
// THE OPEN CENTRAL READS EVERYTHING: its notices leave the island (the ones that said
// the topic, and the "N avisos novos" that grouped the rest).
void avisos_abrir(void)  {
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueAvisos);
#endif
  aberto = 1; foco = 0; rol = 0.0f; toastN = 0; ilha_retirar_grupo();
}
const char *avisos_pediu_abrir(void) {
  static char saida[24];
  if (!pediuAbrir[0]) return NULL;
  snprintf(saida, sizeof saida, "%s", pediuAbrir);
  pediuAbrir[0] = 0;
  return saida;
}
int avisos_pediu(void) { int c = pediuCodigo; pediuCodigo = 0; return c; }

void avisos_abrir_sessao(void) {
  pthread_mutex_lock(&trava);
  // The marks already have the owner in their id; saving does not transfer them to the
  // new profile.
  vistosGravar();
  for (int i = n - 1; i >= 0; i--)
    if (itens[i].tipo == AV_REC || itens[i].tipo == AV_AGENDA || itens[i].tipo == AV_PEDIDO)
      tirar(itens[i].id);
  aberto = foco = 0; entrada = rol = 0.0f; okDesde = 0;
  toastN = toastPendente = 0; recAnunciada = -1;
  pediuAbrir[0] = 0; pediuCodigo = 0;
#ifdef NV_TOUCH_UI
  toquerol_limpar(&toqueAvisos);
#endif
  pthread_mutex_unlock(&trava);
}

// POINTER (#99): the line under the cursor becomes the focus, through the SAME
// variable as the arrows. Moving to another line releases a pressed OK, as the arrow does.
static void ponteiroLinha(int i, int b) {
  (void)b;
  if (!aberto || cartao || i == foco || i < 0 || i >= avisos_lista_linhas()) return;
  foco = i; okDesde = 0;
}
#ifdef NV_TOUCH_UI
static int toqueAvisosRolar(const PonteiroRolagem *e) {
  int r;
  if (!aberto || cartao) return 0;
  r = toquerol_evento(&toqueAvisos, e);
  if (r) okDesde = 0;
  return r;
}
#endif
int avisos_teste_foco(void) { return aberto ? foco : -1; }

static void fechar(void) {
  avisos_marcar_lidos();
  aberto = 0;
}

// HOLDING OK ON A CENTRAL LINE DISMISSES (06/10). The panel itself is above everything
// and does not host the poster menu (ctxmenu.c is only drawn over the Saved panel).
// Here the long gesture is the direct action, and the hint on the focused line says
// so. The short tap is still the usual OK, decided on release. NV_HOLD_MS is the same
// measure as the home and Saved.
static void soltarOk(int longo) {
  okDesde = 0;
  if (longo) {
    avisos_lista_dispensar(foco);
    if (foco >= avisos_lista_linhas()) foco = avisos_lista_linhas() > 0 ? avisos_lista_linhas() - 1 : 0;
  } else if (avisos_lista_ok(foco)) fechar();
  else if (foco >= avisos_lista_linhas()) foco = 0;
}

int avisos_evento(const SDL_Event *e) {
#ifdef NV_TOUCH_UI
  if (toquerol_navegacao(e)) toquerol_limpar(&toqueAvisos);
#endif
  SDL_Keycode k;
  int sc;
  if (cartao) return cartaoEvento(e);
  if (e->type == SDL_KEYUP && aberto && okDesde) {
    k = e->key.keysym.sym;
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)
      soltarOk(ponteiro_ok_longo() || SDL_GetTicks() - okDesde >= NV_HOLD_MS);
    return 1;
  }
  if (e->type != SDL_KEYDOWN) return aberto;
  k = e->key.keysym.sym; sc = e->key.keysym.scancode;
  if (!aberto) {
    // THE CENTRAL NOTICE ON THE ISLAND is the only time BLUE/CH+ comes here: outside it,
    // the two keys keep doing what they always did (Saved, guide section). A notice with
    // its own modal (recommendation, new version) was already handled before, in
    // ilha_evento: the pill grows for it.
    if (ilha_tecla_central() && !e->key.repeat &&
        (k == SDLK_s || sc == NV_SCANCODE_BLUE || sc == NV_SCANCODE_CH_UP || k == SDLK_PAGEUP)) {
      avisos_abrir();
      return 1;
    }
    return 0;
  }
  if (e->key.repeat && k != SDLK_UP && k != SDLK_DOWN) return 1;
  if (k != SDLK_RETURN && k != SDLK_KP_ENTER && k != SDLK_SPACE) okDesde = 0;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE || sc == NV_SCANCODE_BACK ||
      k == SDLK_s || sc == NV_SCANCODE_BLUE) { fechar(); return 1; }
  if (k == SDLK_UP)   { if (foco > 0) foco--; return 1; }
  if (k == SDLK_DOWN) { if (foco + 1 < avisos_lista_linhas()) foco++; return 1; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    // Notice line: decided on release (a short press opens, a long press dismisses). The
    // last one, "Dispensar todos", has nothing to hold.
    if (foco < avisos_lista_n()) { okDesde = SDL_GetTicks(); if (!okDesde) okDesde = 1; }
    else soltarOk(0);
    return 1;
  }
  return 1;
}

// --- desenho -----------------------------------------------------------------------
#include "telefoneui.h"
#define AVP_W    telefoneui_largura(760.0f, NV_TELA_W, 24.0f)
#define AVP_X    (NV_TELA_W - AVP_W - (telefoneui_ativo() ? 24.0f : 0.0f))
#define AVP_MARG  48.0f
#define AVP_TOPO 176.0f

static const char *icone(int tipo) {
  switch (tipo) {
    case AV_REC:    return "recomendar";
    case AV_AGENDA: return "lembrete";
    case AV_UPDATE: return "avancar";
    case AV_CRASH:  return "fluxo";
    case AV_PEDIDO: return "aj_users";
    default:        return "menu_settings";
  }
}

// THE TOAST LIVES ON THE ISLAND (01/10/2026, owner's request), and since 02/10 it
// STATES THE TOPIC (approved mockup): instead of "1 aviso novo", it says "Ana recomendou
// Fallout", "Saiu T2E5 de The Bear", "Versão 1.7.2 chegou". Each new item enters the
// island as a CENTRAL notice (group = 1, key "av:<id>"). When several arrive together,
// ilha.c lets the first say its own and groups the waiting ones into a "N avisos novos"
// that opens this list: the same toast as before, just for the rest. The "when" rule
// stays here: only with the central closed and without the crash card in front
// (avisos_desenhar).
//
// Those that have somewhere to go get the island MODAL (the pill grows, BLUE/CH+):
// recommendation (Ver / Salvar / Dispensar), new version (Atualizar / Depois), drop
// (Enviar registro / Agora não / Dispensar) and the owner notice (the full text;
// Fechar / Dispensar). Voltar collapses without changing anything; "Dispensar" removes
// the item from the list for good (avisos_dispensar, avisodisp.h). The new episode
// opens the premiere card's modal (ilhacart.c), when it is on the pill. Whoever runs
// the button is avisos_ilha_acao.
static RecItem recDaIlha;              // the recommendation the modal shows
static void anunciarItem(const Aviso *it) {
  char chave[96], txt[240], f1[200], f2[200];
  IlhaAvisoEx e;
  static IlhaModal m;
  memset(&e, 0, sizeof e);
  memset(&m, 0, sizeof m);
  snprintf(chave, sizeof chave, "av:%s", it->id);
  e.chave = chave; e.grupo = 1; e.texto = txt;
  switch (it->tipo) {
    case AV_REC: {
      RecItem *r = &recDaIlha;
      int idx;
      if (!recomenda_item(0, r) || !r->titulo[0]) { snprintf(txt, sizeof txt, "%s", it->texto); e.tipo = ILHA_ACENTO; e.icone = "recomendar"; e.tecla = 1; e.ms = 8000u; break; }
      snprintf(txt, sizeof txt, i18n("%s recomendou %s"),
               ilha_forte(f1, sizeof f1, r->deNome[0] ? r->deNome : "?"), ilha_forte(f2, sizeof f2, r->titulo));
      e.tipo = ILHA_ACENTO; e.ms = 8000u;
      e.rosto = r->deAvatar; e.rostoNome = r->deNome[0] ? r->deNome : "?"; e.capa = r->poster;
      snprintf(m.kicker, sizeof m.kicker, i18n("Recomendação de %s"), r->deNome[0] ? r->deNome : "?");
      snprintf(m.titulo, sizeof m.titulo, "%s", r->titulo);
      { char nota[24] = "";
        if (r->nota > 0) snprintf(nota, sizeof nota, " · IMDb %d,%d", r->nota / 10, r->nota % 10);
        snprintf(m.linha, sizeof m.linha, "%s%s%s%s", i18n(!strncmp(r->tipo, "series", 6) ? "Série" : "Filme"),
                 r->ano[0] ? " · " : "", r->ano, nota); }
      { const char *fr = rec_frase(r);
        if (fr && fr[0]) snprintf(m.fala, sizeof m.fala, "\xe2\x80\x9c%s\xe2\x80\x9d", fr); }
      if (r->criado > 0) rec_quando_texto(m.estado, sizeof m.estado, r->criado);
      // The 16:9 ART of the title when it is in the catalogue; otherwise the poster.
      idx = r->imdb[0] ? cat_indice_por_imdb(r->imdb) : -1;
      { const CatItem *ci = idx >= 0 ? cat_item(idx) : NULL;
        snprintf(m.arte, sizeof m.arte, "%s", ci && ci->backdrop[0] ? ci->backdrop : r->poster); }
      snprintf(m.rosto, sizeof m.rosto, "%s", r->deAvatar);
      snprintf(m.rostoNome, sizeof m.rostoNome, "%s", r->deNome[0] ? r->deNome : "?");
      m.salvos = 1; m.nBotoes = 3;
      snprintf(m.botao[0], sizeof m.botao[0], "%s", i18n("Ver"));
      snprintf(m.botaoIcone[0], sizeof m.botaoIcone[0], "play");
      snprintf(m.botao[1], sizeof m.botao[1], "%s", i18n("Salvar"));
      snprintf(m.botaoIcone[1], sizeof m.botaoIcone[1], "aj_bookmark");
      snprintf(m.botao[2], sizeof m.botao[2], "%s", i18n("Dispensar"));
      e.modal = &m;
      break; }
    case AV_AGENDA: {
      const AgItem *ag = it->alvo[0] ? agenda_registro(it->alvo) : NULL;
      const char *tit = ag && ag->titulo[0] ? ag->titulo : it->texto;
      e.tipo = ILHA_ACENTO;
      // PREMIERE TODAY (the episode airs today) and OUT (it already aired): the same
      // schedule notice, with the day's phrase. The one for today is shorter and has no
      // button: there is nothing to watch yet.
      if (ag && agenda_dias(ag->dataProx) == 0) {
        snprintf(txt, sizeof txt, i18n("%s estreia hoje"), ilha_forte(f1, sizeof f1, tit));
        e.icone = "aj_calendar"; e.ms = 6000u;
      } else {
        if (ag && ag->temporada > 0 && ag->episodio > 0)
          snprintf(txt, sizeof txt, i18n("Saiu T%dE%d de %s"), ag->temporada, ag->episodio, ilha_forte(f1, sizeof f1, tit));
        else snprintf(txt, sizeof txt, i18n("Episódio novo de %s"), ilha_forte(f1, sizeof f1, tit));
        e.icone = "aj_tv-minimal-play"; e.ms = 8000u;
        e.cartao = ILHA_ESTREIA + 1;
        e.tecla = 1;
      }
      break; }
    case AV_UPDATE:
      // GLASS UI v2 (mockup ajustes-v2 "v2-upd-aviso", 03/10): the two-line notice, and the
      // button no longer opens an island modal. The UPDATE CARD itself grows out of the
      // pill (atualizacao.c), through the notice's action.
      snprintf(txt, sizeof txt, "%s", it->texto);
      e.titulo = it->titulo;
      e.tipo = ILHA_ACENTO; e.icone = "aj_download"; e.ms = 10000u;
      e.acao = 1; e.dica = i18n("Ver o que mudou");
      // Casa (2026-12-15): on a remote with no CH+/BLUE (Mi Box, Shield) the key that opens the card does not
      // exist, so the notice names the Settings path that works with the arrows and OK instead. Built from
      // strings that are already translated, so no new text.
      { static char via[192];
        snprintf(via, sizeof via, "%s \xe2\x80\xba %s \xe2\x80\xba %s", i18n("Ajustes"), i18n("Sobre e ajuda"),
                 i18n("Atualizar o aplicativo"));
        e.dicaSemTecla = via; }
      break;
    case AV_CRASH:
      // THE OWNER REMOVED THE STARTUP CARD on 23/09 ("remove the message to send the log
      // when entering the app, we already have the logs") and approved this notice on
      // 02/10. Both fit together like this: with automatic sending on, the log has already
      // gone (or will go) on its own and the island asks nothing; with it off, the island
      // says so once, with no card, and BLUE leads to the sending.
      if (ajustes_envio_auto()) return;
      snprintf(txt, sizeof txt, "%s", i18n("O app fechou sozinho da última vez"));
      e.tipo = ILHA_ERRO; e.prior = ILHA_P2; e.icone = "aj_triangle-alert"; e.ms = 9000u;
      // The modal's title is the whole sentence (log mockup, frame 14).
      snprintf(m.titulo, sizeof m.titulo, "%s", txt);
      snprintf(m.texto, sizeof m.texto, "%s", it->texto);
      snprintf(m.icone, sizeof m.icone, "aj_triangle-alert");
      m.tipo = ILHA_ERRO; m.nBotoes = 2;
      snprintf(m.botao[0], sizeof m.botao[0], "%s", i18n("Enviar registro"));
      snprintf(m.botaoIcone[0], sizeof m.botaoIcone[0], "aj_send");
      snprintf(m.kicker, sizeof m.kicker, "%s", i18n("Aviso"));
      m.cabecalho = 1;
      snprintf(m.botao[1], sizeof m.botao[1], "%s", i18n("Agora não"));
      m.nBotoes = 3;
      snprintf(m.botao[2], sizeof m.botao[2], "%s", i18n("Dispensar"));
      snprintf(m.botaoIcone[2], sizeof m.botaoIcone[2], "aj_x");
      e.modal = &m;
      break;
    default:
      // AV_CANAL: the owner's notice (and the language and safe mode ones, which use the
      // same type). The pill shows the title; the full text stays in the modal.
      snprintf(txt, sizeof txt, "%s", it->titulo);
      e.tipo = ILHA_INFO; e.icone = "aj_megaphone"; e.ms = 10000u;
      if (it->texto[0]) {
        snprintf(m.kicker, sizeof m.kicker, "%s", i18n("Aviso"));
        snprintf(m.titulo, sizeof m.titulo, "%s", it->titulo);
        snprintf(m.texto, sizeof m.texto, "%s", it->texto);
        snprintf(m.icone, sizeof m.icone, "aj_megaphone");
        // "Fechar" = read (the line stays); "Dispensar" = gone and does not come back
        // (avisodisp.h).
        m.nBotoes = 2;
        snprintf(m.botao[0], sizeof m.botao[0], "%s", i18n("Fechar"));
        snprintf(m.botao[1], sizeof m.botao[1], "%s", i18n("Dispensar"));
        snprintf(m.botaoIcone[1], sizeof m.botaoIcone[1], "aj_x");
        e.modal = &m;
      }
      break;
  }
  ilha_avisar_ex(&e);
}

// Items with `anunciar` go to the island, each one once. With none marked and with a
// count (the toast(N) of the tests), the "N avisos novos" from before.
//
// NOISE LIMIT (06/10): ONCE PER SESSION PER KEY. An item that leaves and returns to the
// list (the "rec" when the count drops to zero and rises again, the new version after
// a full list) came back with `anunciar` and went through the pill again. One already
// said in this session (avisodisp_sessao_*) does not go through again; a new event is
// another key and does go through. The new recommendation is the exception: the item
// is a single one ("rec"), and each recommendation is a new topic (recAnunciada).
static void anunciarNaIlha(void) {
  static Aviso copia[AV_MAX];
  int i, k = 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) if (itens[i].anunciar) {
    char ch[96];
    itens[i].anunciar = 0;
    snprintf(ch, sizeof ch, "av:%s", itens[i].id);
    if (strcmp(itens[i].id, "rec") && avisodisp_sessao_tem(ch)) continue;
    avisodisp_sessao_por(ch);
    copia[k++] = itens[i];
  }
  pthread_mutex_unlock(&trava);
  for (i = 0; i < k; i++) anunciarItem(&copia[i]);
  if (!k && toastN > 0) {
    char txt[120];
    snprintf(txt, sizeof txt, toastN == 1 ? i18n("%d aviso novo") : i18n("%d avisos novos"), toastN);
    { IlhaAvisoEx e;
      memset(&e, 0, sizeof e);
      e.chave = AV_ILHA_CHAVE; e.tipo = ILHA_ACENTO; e.icone = "sino"; e.texto = txt;
      e.ms = (unsigned)AV_TOAST_MS; e.tecla = 1; e.grupo = 1;
      ilha_avisar_ex(&e); }
  }
  toastN = 0;
}

void avisos_ilha_acao(const char *chave, int botao) {
  const char *id;
  if (!chave || strncmp(chave, "av:", 3)) return;
  id = chave + 3;
  if (!strcmp(id, "rec")) {
    if (botao == 1 && recDaIlha.imdb[0]) snprintf(pediuAbrir, sizeof pediuAbrir, "%s", recDaIlha.imdb);
    else if (botao == 2 && recDaIlha.imdb[0]) {
      // SAVE: the catalogue title when it exists, otherwise what the recommendation brought
      // (the same minimum that salvos.c stores).
      int idx = cat_indice_por_imdb(recDaIlha.imdb);
      const CatItem *ci = idx >= 0 ? cat_item(idx) : NULL;
      static CatItem tmp;
      if (!ci) {
        memset(&tmp, 0, sizeof tmp);
        snprintf(tmp.imdb, sizeof tmp.imdb, "%s", recDaIlha.imdb);
        snprintf(tmp.tipo, sizeof tmp.tipo, "%s", recDaIlha.tipo);
        snprintf(tmp.titulo, sizeof tmp.titulo, "%s", recDaIlha.titulo);
        snprintf(tmp.poster, sizeof tmp.poster, "%s", recDaIlha.poster);
        ci = &tmp;
      }
      // First time: the island asks where the "+" saves, and records it afterwards
      // (ilhasalvar.c).
      if (!ilhasalvar_perguntar(ci, 1)) {
        salvos_definir(ci, 1);
        // Trakt only if the person asked for it (the same criterion as the "+", app.c).
        if (ajustes_salvos_no_trakt()) trakt_watchlist(ci->imdb, 1);
        ilhasalvar_aviso(ci, 1);
      }
    }
    // All three answer the recommendation: the badge clears (the same as opening Saved).
    recomenda_marcar_vistas();
    if (botao == 3) { avisos_dispensar(id); return; }
  } else if (!strncmp(id, "update:", 7)) {
    if (botao == 1) pediuCodigo = AVISOS_ABRIR_ATUALIZACAO;
  } else if (!strncmp(id, "crash:", 6)) {
    if (botao == 1) enviarAgora();
    else if (botao == 3) { avisos_dispensar(id); return; }
  } else if (botao == 2) {
    // O aviso do dono (e idioma, modo seguro): Fechar | Dispensar.
    avisos_dispensar(id);
    return;
  }
  avisos_marcar_visto(id);
}

// THE LIST, drawn inside any box: the own panel uses it, and the AVISOS tab of the
// Saved panel too (the owner asked: open it whenever you want, without depending on
// the toast). `foco` belongs to the caller; -1 = no line in focus.
// GLASS UI (mockup "ilha" screen 3, 02/10): the notice line is the ISLAND LINE of the
// Social panel (salvospainel.c): no box at rest, a surface one step lighter only on
// focus, radius 22, indents 18/22, the 52 icon disc, title 24 semibold, text 19 at 62%
// (two lines of 25) and the action at 15 to 38%. 18 + 29 + 4 + 50 + 4 + 18 + 18 = 141.
// It used to be a dark card per line and a full accent block on focus: in the Avisos
// tab, next to the other three, it read like another app.
#define AVL_ROW 142.0f
#define AVL_PADX 22.0f
// THE FOCUSED LINE OF A CHANNEL NOTICE GROWS to the full text (20/09/2026, seen in the
// preview of the 1.3.4-rc1 notice: two lines cut off exactly the "where to download").
// The others stay in AVL_ROW. The expanded height is measured at drawing (txt_bloco
// returns what it occupied) and applies from the next frame: the host's spring
// swallows the difference frame.
#define AVL_LINHAS_CANAL 8
static float alturaCanalFoco = AVL_ROW + 4.0f * 27.0f;
static int ehCanalExpansivel(int i) { return i >= 0 && i < n && itens[i].tipo == AV_CANAL; }
// EACH LINE'S HEIGHT COMES FROM WHAT IT HAS: one- or two-line text, and the action line
// only when the notice has an action. With a fixed AVL_ROW, a "safe mode" notice (one
// sentence, no action) gained 40 px of empty surface below on focus: the Avisos tab
// capture showed it. The text width is that of the last drawing (every host draws
// before scrolling); before the first one, that of the Social panel's Avisos tab.
static float larguraTextoAviso = 610.0f;
static int temAcaoAviso(const Aviso *av) {
  return av->tipo == AV_REC || av->tipo == AV_AGENDA || av->tipo == AV_UPDATE || av->tipo == AV_CRASH ||
         av->tipo == AV_PEDIDO;
}
// THE FOCUSED LINE ALWAYS HAS THE ACTION LINE (06/10): this is where "Segure OK para
// dispensar" lives. Out of focus, only what has an action draws it.
static float alturaAvisoF(int i, int focado) {
  const Aviso *av = &itens[i];
  float h = 18.0f + 29.0f + 18.0f;
  if (av->texto[0])
    h += 4.0f + ((float)txt_largura(TXT_ILHA_SUB, av->texto) > larguraTextoAviso ? 50.0f : 25.0f);
  if (temAcaoAviso(av) || focado) h += 4.0f + 18.0f;
  return h < 92.0f ? 92.0f : h;
}
static float alturaAviso(int i) { return alturaAvisoF(i, 0); }
// "DISPENSAR TODOS": the last line of the list, only when there is something to dismiss.
#define AVL_TODOS_H 84.0f
int avisos_lista_linhas(void) { int k; pthread_mutex_lock(&trava); k = n ? n + 1 : 0; pthread_mutex_unlock(&trava); return k; }
float avisos_lista_altura_linha(int linha, int focoLinha) {
  float h = AVL_ROW;
  pthread_mutex_lock(&trava);
  if (linha == focoLinha && ehCanalExpansivel(linha)) h = alturaCanalFoco;
  else if (linha >= 0 && linha < n) h = alturaAvisoF(linha, linha == focoLinha);
  else if (linha == n && n > 0) h = AVL_TODOS_H;
  pthread_mutex_unlock(&trava);
  return h;
}
float avisos_lista_y(int linha, int focoLinha) {
  float y = 0.0f;
  int i;
  for (i = 0; i < linha; i++) y += avisos_lista_altura_linha(i, focoLinha);
  return y;
}
float avisos_lista_altura(void) {
  pthread_mutex_lock(&trava);
  { float h = 0.0f;
    int i;
    for (i = 0; i < n; i++) h += alturaAviso(i);
    if (n == 0) h = 60.0f;
    else h += AVL_TODOS_H;
    pthread_mutex_unlock(&trava); return h; }
}
int avisos_lista_n(void) { int k; pthread_mutex_lock(&trava); k = n; pthread_mutex_unlock(&trava); return k; }

void avisos_lista_desenhar(float x, float y0, float w, float a, int focoLinha) {
  avisos_lista_desenhar_ptr(x, y0, w, a, focoLinha, NULL, 0.0f, 0.0f);
}
// POINTER (#99): with `focar`, each line (and "Dispensar todos", index n) becomes a
// target clipped to [clipY0, clipY1). The focus belongs to the HOST of the list, so
// the central or the Avisos tab of Saved decides it.
void avisos_lista_desenhar_ptr(float x, float y0, float w, float a, int focoLinha,
                               void (*focar)(int, int), float clipY0, float clipY1) {
  float ar, ag, ab;
  int i;
  const float fr = 243.0f / 255.0f, fg = 242.0f / 255.0f, fb = 239.0f / 255.0f;
  ajustes_acento(&ar, &ag, &ab);
  pthread_mutex_lock(&trava);
  if (n == 0) {
    TxtLinha t = txt_linha(TXT_ILHA_SUB, i18n("Nada por enquanto."), 243, 242, 239, 255);
    txt_desenhar_alpha(t, x + AVL_PADX, y0, a * 0.5f);
  }
  { float y = y0;
  for (i = 0; i < n; i++) {
    const Aviso *av = &itens[i];
    int f = (i == focoLinha);
    int expande = f && av->tipo == AV_CANAL;
    float tx = x + AVL_PADX + 52.0f + 18.0f, tw = w - (tx - x) - AVL_PADX;
    float rowH;
    larguraTextoAviso = tw;
    rowH = expande ? alturaCanalFoco : alturaAvisoF(i, f);
    GfxRect row = { x, y, w, rowH };
    const char *acao = NULL;
    if (focar) ponteiro_alvo_faixa(x, y, w, rowH, clipY0, clipY1, focar, NULL, i, 0);
    if (f) {
      if (gfx_foco_placa(row, 22.0f / row.h, 1.0f, a)) { /* Shared accent plate. */ }
      else if (ajustes_vidro()) gfx_cor(row, 22.0f / row.h, 1, 1, 1, .12f * a);
      else {
        gfx_rect((GfxRect){ row.x - 14.0f, row.y - 2.0f, row.w + 28.0f, row.h + 30.0f }, 0,
                 GFX_SOMBRA, 1.0f, 0, 0, 0.5f, 0, 0, 0, .30f * a);
        gfx_cor(row, 22.0f / row.h, .169f, .176f, .204f, a);
      }
    }
    // The icon disc: white at 8% (the mockup's ".dsc"), the icon at 85%.
    if (ajustes_vidro()) gfx_cor((GfxRect){ x + AVL_PADX, y + 18.0f, 52.0f, 52.0f }, 0.5f, 1, 1, 1, .08f * a);
    else gfx_cor((GfxRect){ x + AVL_PADX, y + 18.0f, 52.0f, 52.0f }, 0.5f, .141f, .149f, .173f, a);
    gfx_icone((GfxRect){ x + AVL_PADX + 13.0f, y + 31.0f, 26.0f, 26.0f }, icone(av->tipo),
              fr * .85f, fg * .85f, fb * .85f, a);
    // NEW = a dot in the accent colour stuck to the icon, not a pill with a word: the word
    // competed with the title, and the dot is the vocabulary the Social tab already uses
    // for "which one is new". Now also on focus: the focus surface is no longer the
    // accent, so the dot does not vanish into it.
    if (!av->visto) gfx_cor((GfxRect){ x + AVL_PADX + 40.0f, y + 16.0f, 14.0f, 14.0f }, 0.5f, ar, ag, ab, a);
    { TxtLinha t = txt_linha_corta(TXT_ILHA_NOME, av->titulo, f ? 255 : 243, f ? 255 : 242,
                                   f ? 255 : 239, 255, tw);
      txt_desenhar_alpha(t, tx, y + 18.0f, a * (f ? 1.0f : 0.88f)); }
    if (expande) {
      float h = txt_bloco(TXT_ILHA_SUB, av->texto, 243, 242, 239, tx, y + 51.0f, tw, 25.0f, a * 0.62f,
                          AVL_LINHAS_CANAL);
      float nova = 51.0f + h + 4.0f + 18.0f + 18.0f;   // em foco: sempre a linha de acao
      if (nova < alturaAviso(i)) nova = alturaAviso(i);
      alturaCanalFoco = nova;
    }
    else txt_bloco(TXT_ILHA_SUB, av->texto, 243, 242, 239, tx, y + 51.0f, tw, 25.0f, a * 0.62f, 2);
    switch (av->tipo) {
      case AV_REC:    acao = i18n("OK abre Salvos"); break;
      case AV_PEDIDO: acao = i18n("OK abre Amigos para aceitar"); break;
      case AV_AGENDA: acao = i18n("OK abre o título"); break;
      case AV_UPDATE: acao = i18n("OK abre a atualização"); break;
      case AV_CRASH:  acao = envioEstado == 1 ? i18n("Enviando…") : envioEstado == 2 ? i18n("Registro enviado. Obrigado.")
                           : envioEstado == 3 ? i18n("Não foi possível enviar. OK tenta de novo.") : i18n("OK envia o registro"); break;
      default: break;
    }
    // On focus, the action gets the second gesture: holding OK dismisses (the menu on the
    // Avisos tab of Saved, directly in the central's own panel).
    { char linhaAcao[200];
      if (f) snprintf(linhaAcao, sizeof linhaAcao, acao ? "%s  ·  %s" : "%s%s",
                      acao ? acao : "", i18n("Segure OK para dispensar"));
      else snprintf(linhaAcao, sizeof linhaAcao, "%s", acao ? acao : "");
      if (linhaAcao[0]) {
        TxtLinha t = txt_linha_corta(TXT_ILHA_HORA, linhaAcao, 243, 242, 239, 255, tw);
        txt_desenhar_alpha(t, tx, y + rowH - 18.0f - 18.0f, a * (f ? 0.62f : 0.38f));
      } }
    y += rowH;
  }
  // DISMISS ALL: the same line as the island, lower, with the X on the disc.
  if (n > 0) {
    int f = focoLinha == n;
    GfxRect row = { x, y, w, AVL_TODOS_H };
    if (focar) ponteiro_alvo_faixa(x, y, w, AVL_TODOS_H, clipY0, clipY1, focar, NULL, n, 0);
    if (f) {
      if (gfx_foco_placa(row, 22.0f / row.h, 1.0f, a)) { /* Shared accent plate. */ }
      else if (ajustes_vidro()) gfx_cor(row, 22.0f / row.h, 1, 1, 1, .12f * a);
      else gfx_cor(row, 22.0f / row.h, .169f, .176f, .204f, a);
    }
    if (ajustes_vidro()) gfx_cor((GfxRect){ x + AVL_PADX, y + 16.0f, 52.0f, 52.0f }, 0.5f, 1, 1, 1, .08f * a);
    else gfx_cor((GfxRect){ x + AVL_PADX, y + 16.0f, 52.0f, 52.0f }, 0.5f, .141f, .149f, .173f, a);
    gfx_icone((GfxRect){ x + AVL_PADX + 13.0f, y + 29.0f, 26.0f, 26.0f }, "aj_x",
              fr * .85f, fg * .85f, fb * .85f, a);
    { TxtLinha t = txt_linha_corta(TXT_ILHA_NOME, i18n("Dispensar todos"), 243, 242, 239, 255,
                                   w - 2.0f * AVL_PADX - 70.0f);
      txt_desenhar_alpha(t, x + AVL_PADX + 70.0f, y + (AVL_TODOS_H - (float)t.h) * 0.5f, a * (f ? 1.0f : 0.72f)); }
  } }
  pthread_mutex_unlock(&trava);
}

// OK on a line, for whoever hosts the list (the own panel or the Saved tab). Returns 1
// when the line asked the host to CLOSE (the action opens something else), and 0 when
// the list stays (channel, log sending).
int avisos_lista_ok(int linha) {
  Aviso a;
  int ha = 0;
  pthread_mutex_lock(&trava);
  if (linha >= 0 && linha < n) { a = itens[linha]; ha = 1; }
  pthread_mutex_unlock(&trava);
  if (!ha) {
    // The last line: "Dispensar todos". The list stays (empty) in the host.
    if (linha == avisos_lista_n() && linha > 0) avisos_dispensar_todos();
    return 0;
  }
  switch (a.tipo) {
    case AV_REC:    pediuCodigo = AVISOS_ABRIR_SALVOS; return 1;
    // 2 = the panel stays open (it only switches tab); the central closes as usual.
    case AV_PEDIDO: pediuCodigo = AVISOS_ABRIR_AMIGOS; return 2;
    case AV_UPDATE: pediuCodigo = AVISOS_ABRIR_ATUALIZACAO; return 1;
    case AV_AGENDA: snprintf(pediuAbrir, sizeof pediuAbrir, "%s", a.alvo); return 1;
    case AV_CRASH:
      if (envioEstado == 0 || envioEstado == 3) {
        if (!NV_REC_URL[0]) { envioEstado = 3; return 0; }
        envioEstado = 1;
        if (pthread_create(&fioEnvio, NULL, enviarRegistro, NULL) == 0) pthread_detach(fioEnvio);
        else envioEstado = 3;
      }
      return 0;
    default: return 0;
  }
}

// The newest UNREAD PREMIERE (ilhacart.c puts it on the island). Items enter at the end
// of the list, so the newest is the one with the higher index.
int avisos_estreia_pendente(char *id, size_t tamId, char *imdb, size_t tamImdb) {
  int i, achou = 0;
  pthread_mutex_lock(&trava);
  for (i = n - 1; i >= 0; i--)
    if (itens[i].tipo == AV_AGENDA && !itens[i].visto && itens[i].alvo[0] &&
        !avisodisp_sessao_tem(itens[i].id)) {   // "Depois" in the modal: only in the next session
      snprintf(id, tamId, "%s", itens[i].id);
      snprintf(imdb, tamImdb, "%s", itens[i].alvo);
      achou = 1;
      break;
    }
  pthread_mutex_unlock(&trava);
  return achou;
}

void avisos_marcar_visto(const char *id) {
  int i;
  if (!id || !id[0]) return;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) if (!strcmp(itens[i].id, id)) itens[i].visto = 1;
  marcarVisto(id);
  pthread_mutex_unlock(&trava);
}

// Everything read: the host calls this on closing (the own panel and the tab).
void avisos_marcar_lidos(void) {
  int i;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) { itens[i].visto = 1; marcarVisto(itens[i].id); }
  pthread_mutex_unlock(&trava);
}

// --- dismiss (06/10) ---------------------------------------------------------------
// See avisodisp.h. The recommendation is the exception: the "rec" item is the COUNT of
// new ones, and recording "rec" would silence every future recommendation. Dismissing
// answers the recommendation (what the modal's "Dispensar" always did): the count
// drops to zero and the item leaves by itself on the next collection. A new
// recommendation brings it back. The premiere also marks that episode's reminder as
// notified (agenda.c), so the "Estreou hoje" card does not open for it. The reminder
// stays on, and the next episode will notify.
void avisos_dispensar(const char *id) {
  char ch[96], imdb[24] = "";
  int i, tipo = -1;
  if (!id || !id[0]) return;
  snprintf(ch, sizeof ch, "%s", id);   // id may point into itens[]
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) if (!strcmp(itens[i].id, ch)) {
    tipo = itens[i].tipo;
    snprintf(imdb, sizeof imdb, "%s", itens[i].alvo);
    break;
  }
  pthread_mutex_unlock(&trava);
  if (!strcmp(ch, "rec")) recomenda_marcar_vistas();
  else avisodisp_por(ch);
  if ((tipo == AV_AGENDA || (tipo < 0 && !strncmp(ch, "agenda:", 7))) && imdb[0]) agenda_marcar_avisado(imdb);
  pthread_mutex_lock(&trava);
  marcarVisto(ch);
  tirar(ch);
  pthread_mutex_unlock(&trava);
  { char chIlha[100];
    snprintf(chIlha, sizeof chIlha, "av:%s", ch);
    ilha_retirar(chIlha); }
  printf("[avisos] dispensado: %s\n", ch);
}

void avisos_dispensar_todos(void) {
  char ids[AV_MAX][72];
  int i, k;
  pthread_mutex_lock(&trava);
  for (k = 0; k < n; k++) snprintf(ids[k], sizeof ids[k], "%s", itens[k].id);
  pthread_mutex_unlock(&trava);
  for (i = 0; i < k; i++) avisos_dispensar(ids[i]);
  ilha_retirar(AV_ILHA_CHAVE);
}

int avisos_lista_dispensar(int linha) {
  char id[72] = "";
  pthread_mutex_lock(&trava);
  if (linha >= 0 && linha < n) snprintf(id, sizeof id, "%s", itens[linha].id);
  pthread_mutex_unlock(&trava);
  if (!id[0]) return 0;
  avisos_dispensar(id);
  return 1;
}

int avisos_lista_item(int linha, char *id, size_t tamId, char *titulo, size_t tamTit,
                      char *imdbLembrete, size_t tamImdb) {
  int ok = 0;
  if (imdbLembrete && tamImdb) imdbLembrete[0] = 0;
  pthread_mutex_lock(&trava);
  if (linha >= 0 && linha < n) {
    const Aviso *a = &itens[linha];
    if (id && tamId) snprintf(id, tamId, "%s", a->id);
    if (titulo && tamTit) snprintf(titulo, tamTit, "%s", a->tipo == AV_AGENDA && a->texto[0] ? a->texto : a->titulo);
    if (imdbLembrete && tamImdb && a->tipo == AV_AGENDA && a->alvo[0])
      snprintf(imdbLembrete, tamImdb, "%s", a->alvo);
    ok = 1;
  }
  pthread_mutex_unlock(&trava);
  // It only offers "Remover lembrete" while the reminder is still on.
  if (ok && imdbLembrete && imdbLembrete[0] && agenda_lembrete(imdbLembrete) != 1) imdbLembrete[0] = 0;
  return ok;
}

static void avisos_desenharCorpo_(Uint32 agora);
// Scaled layer (escala.h): the body draws on the virtual screen.
void avisos_desenhar(Uint32 agora) {
  ESCALA_INI();
  avisos_desenharCorpo_(agora);
  ESCALA_FIM();
}
static void avisos_desenharCorpo_(Uint32 agora) {
  (void)agora;
  float a = anim_clamp(entrada, 0.0f, 1.0f), dx;
  if (toastPendente && !aberto && !cartao) {
    toastPendente = 0;
    anunciarNaIlha();
  }
  // THE OPEN CENTRAL IS A LAYER (app.c does not call layer for it): what is behind it does
  // not receive the pointer, not even during the entrance.
  if (aberto) ponteiro_camada();
  if (a < 0.01f) { cartaoDesenhar(); return; }
  dx = (1.0f - a) * 80.0f;
  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0, 0.45f * a);
  // The panel keeps the soft ambient light; the cards and controls adopt the new tonal
  // surface without removing the approved depth of the layer.
  { float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    GfxRect p = { AVP_X + dx, 24.0f, AVP_W, NV_TELA_H - 48.0f };
    gfx_vidro_ou_solido(p, 28.0f / AVP_W, GFX_VIDRO_DENS_MODAL, a, 0.055f, 0.058f, 0.068f, 0.94f);
    if (!ajustes_vidro()) gfx_luz_canto(p, 28.0f / AVP_W, AVP_W * 0.9f, -AVP_W * 0.1f, AVP_W * 0.65f, ar, ag, ab, 0.22f * a); }
  { TxtLinha t = txt_linha(TXT_HEADLINE, i18n("Avisos"), 240, 242, 248, 255);
    txt_desenhar_alpha(t, AVP_X + dx + AVP_MARG, 64.0f, a); }
  txt_bloco(TXT_CAPTION, i18n("Recomendações, estreias, versões novas, avisos de quem faz o app e o que aconteceu com ele."),
            150, 153, 162, AVP_X + dx + AVP_MARG, 118.0f, AVP_W - 2 * AVP_MARG, 28.0f, a, 2);
  gfx_recorte(AVP_X + dx, AVP_TOPO - 8.0f, AVP_W, NV_TELA_H - 80.0f - AVP_TOPO + 8.0f);
  { float areaH = NV_TELA_H - 80.0f - AVP_TOPO;
    float fim = avisos_lista_y(foco, foco) + avisos_lista_altura_linha(foco, foco);
    float alvo = fim > areaH ? fim - areaH : 0.0f;
#ifdef NV_TOUCH_UI
    int nl = avisos_lista_linhas();
    float total = nl > 0 ? avisos_lista_y(nl - 1, foco) + avisos_lista_altura_linha(nl - 1, foco) : 0;
    toquerol_vincular(&toqueAvisos, (GfxRect){AVP_X + dx, AVP_TOPO, AVP_W, areaH}, gfx_escala(),
                     0, total - areaH, 1, &rol);
    if (aberto && !cartao && a > .99f) ponteiro_rolagem(toqueAvisosRolar);
    if (!toquerol_livre(&toqueAvisos))
#endif
    { static unsigned ult;
      rol = anim_mola(rol, alvo, anim_dt(&ult, SDL_GetTicks()), 17.0f); } }
  // The island line has its own 22 indent: its box sticks out 22, and the text stays in
  // line with the panel title.
  // POINTER (#99): the lines only once the panel has settled, clipped to the list
  // window, with the central's focus.
  avisos_lista_desenhar_ptr(AVP_X + dx + AVP_MARG - 22.0f, AVP_TOPO - rol, AVP_W - 2 * AVP_MARG + 44.0f, a, foco,
                            aberto && !cartao && a > 0.99f ? ponteiroLinha : NULL,
                            AVP_TOPO - 8.0f, NV_TELA_H - 80.0f);
  gfx_sem_recorte();
  { TxtLinha t = txt_linha_corta(TXT_CAPTION2, i18n("↑ ↓ escolher · OK agir · Voltar fecha e marca tudo como lido"),
                                 140, 144, 154, 255, AVP_W - 2 * AVP_MARG);
    txt_desenhar_alpha(t, AVP_X + dx + AVP_MARG, NV_TELA_H - 62.0f, a * 0.85f); }
  cartaoDesenhar();
}

// --- envio manual (Ajustes) ---------------------------------------------------
int avisos_envio_estado(void) { return envioEstado; }
// AUTOMATIC SENDING STEP, from the main loop. With the setting on: once per session,
// the log of the PREVIOUS session (the one that ended, including the one that fell),
// with at most 64 KB. Never two sends at the same time, and never over a manual send
// in progress.
void avisos_envio_auto_passo(Uint32 agora) {
  static int anteriorFeito;
  // "O registro fica guardado e sai assim que a rede voltar" (sending panel, TV without
  // internet): a manual send that failed for lack of network goes out by itself on the
  // first frame after the network returns, with or without automatic sending.
  if (envPendenteRede && envioEstado != 1 && !rede_saude_offline()) {
    envPendenteRede = 0;
    avisos_enviar_registro_atual();
    return;
  }
  if (!ajustes_envio_auto() || !NV_REC_URL[0] || envioEstado == 1) return;
  if (!anteriorFeito) {
    anteriorFeito = 1;
    (void)agora;
    { int tem;
#ifdef __EMSCRIPTEN__
      if (!logAnterior) lerLogAnterior();
      tem = logAnterior && logAnterior[0];
#else
      { FILE *f = fopen(AV_LOG_ANTERIOR, "rb"); tem = f != NULL; if (f) fclose(f); }
#endif
    if (tem) {
      envioEstado = 1;
      if (pthread_create(&fioEnvio, NULL, enviarRegistro, (void *)&AUTO_ANTERIOR) == 0) pthread_detach(fioEnvio);
      else envioEstado = 0;
    } }
    return;
  }
  // ONCE PER SESSION (#203, owner). This session's log NO LONGER uploads every few
  // minutes: the log of the session that ended is what uploads, once, at the next
  // startup (above). A clean exit, a drop and a TV switched off all fall into this path.
  // "Enviar registro" (Settings) and the drop receipt still work.
}

void avisos_enviar_registro_atual(void) {
  if (envioEstado == 1) return;
  envQuando = time(NULL);
  envCodigo[0] = 0; envHttp = 0;
  if (!NV_REC_URL[0]) { envMotivo = AVISOS_ENVIO_INDISPONIVEL; envioEstado = 3; return; }
  // Without internet (redesaude.h) it does not even try: it says why and waits for the
  // network to return.
  if (rede_saude_offline()) {
    envMotivo = AVISOS_ENVIO_OFFLINE; envPendenteRede = 1; envioEstado = 3;
    { FILE *f; const char *arq = registro_arquivo();
      envBytes = 0; envLinhas = 0;
      if (arq && (f = fopen(arq, "rb")) != NULL) {
        fseek(f, 0, SEEK_END); envBytes = ftell(f); fclose(f);
        if (envBytes > AV_REGISTRO_MAX) envBytes = AV_REGISTRO_MAX;
      } }
    return;
  }
  envMotivo = 0; envPendenteRede = 0;
#ifdef __EMSCRIPTEN__
  // Main thread: it is the only one with localStorage. The shell writes nv-log every
  // 10 s, so what goes up is the log up to the last write.
  free(logAtual);
  logAtual = (char *)EM_ASM_PTR({
    try {
      var t = localStorage.getItem('nv-log') || '';
      if (t.length > $0) t = t.slice(t.length - $0);
      var b = new TextEncoder().encode(t);
      var p = _malloc(b.length + 1);
      if (!p) return 0;
      HEAPU8.set(b, p);
      HEAPU8[p + b.length] = 0;
      return p;
    } catch (e) { return 0; }
  }, AV_REGISTRO_MAX);
#endif
  fflush(stdout);   // what this thread has already printed goes into the file before the read
  envioEstado = 1;
  if (pthread_create(&fioEnvio, NULL, enviarRegistro, (void *)&ATUAL) == 0) pthread_detach(fioEnvio);
  else envioEstado = 3;
}

int avisos_envio_info(AvisosEnvio *o) {
  char *s;
  memset(o, 0, sizeof *o);
  o->disponivel = NV_REC_URL[0] != 0;
  pthread_mutex_lock(&trava);
  o->estado = envioEstado; o->motivo = envMotivo; o->http = envHttp;
  o->bytes = envBytes; o->linhas = envLinhas; o->quando = envQuando;
  o->autoQuando = envAutoQuando; o->autoHttp = envAutoHttp;
  o->pendenteRede = envPendenteRede;
  snprintf(o->codigo, sizeof o->codigo, "%s", envCodigo);
  pthread_mutex_unlock(&trava);
  o->autoProximoMs = envAutoProximo;
  s = dados_ler("registro-codigo.txt");
  if (s) {
    long t = 0;
    char c[8] = "";
    if (sscanf(s, "%7s %ld", c, &t) == 2 && strlen(c) == 6) {
      snprintf(o->ultimoCodigo, sizeof o->ultimoCodigo, "%s", c);
      o->ultimoCodigoQuando = (time_t)t;
    }
    free(s);
  }
  return o->estado;
}

#ifdef AVISOS_TESTE_ENVIO
// The previous session's drop, on the island, as startup would announce it.
void avisos_teste_queda(const char *texto) {
  Aviso a;
  memset(&a, 0, sizeof a);
  snprintf(a.id, sizeof a.id, "teste:crash");
  a.tipo = AV_CRASH;
  snprintf(a.titulo, sizeof a.titulo, "%s", i18n("O app fechou sozinho"));
  snprintf(a.texto, sizeof a.texto, "%s", texto);
  anunciarItem(&a);
}
void avisos_teste_envio(int estado, int motivo, int http, const char *codigo, long bytes, int linhas) {
  envioEstado = estado; envMotivo = motivo; envHttp = http; envBytes = bytes; envLinhas = linhas;
  envQuando = time(NULL);
  snprintf(envCodigo, sizeof envCodigo, "%s", codigo ? codigo : "");
  envPendenteRede = motivo == AVISOS_ENVIO_OFFLINE;
}
void avisos_teste_envio_auto(long haSeg, int http) { envAutoQuando = time(NULL) - haSeg; envAutoHttp = http; envAutoProximo = SDL_GetTicks() + 240000u; }
#endif
