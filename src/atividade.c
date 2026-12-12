#include "arteurl.h"
// See atividade.h. The discipline is that of recomenda.c: the state behind a mutex,
// the network on a thread, and whoever calls from the draw loop never waits for any network.
#include "atividade.h"
#include "recresp.h"
#include "recomenda.h"
#include "dados.h"
#include "perfis.h"
#include "plugins.h"
#include "rede.h"
#include "sessao.h"
#include "trakt.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

#define ATIV_TEMPO_REDE 12

static SDL_mutex *mtx;
static int  permitido;            // 0 = nothing goes out (default)
static char fila[ATIV_FILA_MAX][NV_ARTE_URL_MAX * 2 + 1600];
static int  nFila;
static int  fioVivo;
static int  perfilLido = -1;      // de que perfil a fila em memoria veio
static unsigned contaLida, filaGeracao;

// O trecho de reproducao em curso. So o fio principal toca nisto.
static struct {
  int    ativo;                   // houve "inicio"
  char   imdb[24];
  int    t, e;
  AtivEvento base;                // title, media, poster, rec already resolved
  double seg;                     // assistido desde o ultimo evento
  double desdeProg;               // tocando desde o ultimo "progresso"
  int    fimEnviado;
  double pos, dur;                // os ultimos vistos, para a parada implicita
} trecho;

// A origem marcada pelo painel Social (atividade_marcar_origem).
static long long origemRec;
static char      origemImdb[24];
static char      origemNome[64];

static void travar(void)   { if (!mtx) mtx = SDL_CreateMutex(); SDL_LockMutex(mtx); }
static void destravar(void){ SDL_UnlockMutex(mtx); }

// --- puro ---------------------------------------------------------------------

void atividade_id_puro(char *dst, size_t tam, const char *src) {
  size_t k = 0;
  if (!tam) return;
  if (!src) src = "";
  while (src[k] && src[k] != ':' && k + 1 < tam) { dst[k] = src[k]; k++; }
  dst[k] = 0;
}

// Escapes for inside a JSON string: quotes, slash and controls (the same
// three cases as recomenda.c). UTF-8 passes as it is: JSON accepts it.
static size_t esc(char *dst, size_t tam, const char *s) {
  size_t k = 0;
  if (!tam) return 0;
  if (!s) s = "";
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') {
      if (k + 2 >= tam) return 0;
      dst[k++] = '\\'; dst[k++] = (char)c;
    } else if (c < 0x20) {
      if (k + 6 >= tam) return 0;
      k += (size_t)snprintf(dst + k, tam - k, "\\u%04x", c);
    } else {
      if (k + 1 >= tam) return 0;
      dst[k++] = (char)c;
    }
  }
  dst[k] = 0;
  return k;
}

static int pct100(int p) { return p < 0 ? 0 : p > 100 ? 100 : p; }

size_t atividade_json(const AtivEvento *e, char *dst, size_t tam) {
  char ev[32], im[64], md[24], ti[480], po[NV_ARTE_URL_MAX * 2];
  int n;
  if (!e || !dst || tam < 2) return 0;
  // A field that did not fit becomes empty, and not a string cut in the middle of an
  // escape: a "\\" cut after the first slash would break the whole JSON.
  if (!esc(ev, sizeof ev, e->ev) && e->ev[0]) return 0;
  if (!esc(im, sizeof im, e->imdb)) im[0] = 0;
  if (!esc(md, sizeof md, e->midia)) md[0] = 0;
  if (!esc(ti, sizeof ti, e->titulo)) ti[0] = 0;
  if (!esc(po, sizeof po, e->poster)) po[0] = 0;
  n = snprintf(dst, tam,
               "{\"ev\":\"%s\",\"imdb\":\"%s\",\"midia\":\"%s\",\"titulo\":\"%s\","
               "\"poster\":\"%s\",\"temporada\":%d,\"episodio\":%d,\"pct\":%d,"
               "\"seg\":%d,\"reacao\":%d,\"rec\":%lld%s}",
               ev, im, md, ti, po,
               e->temporada > 0 ? e->temporada : 0,
               e->episodio > 0 ? e->episodio : 0,
               pct100(e->pct), e->seg > 0 ? e->seg : 0,
               e->reacao > 0 ? 1 : e->reacao < 0 ? -1 : 0,
               e->rec > 0 ? e->rec : 0LL,
               e->parou ? ",\"parou\":1" : "");
  if (n < 0 || (size_t)n >= tam) { dst[0] = 0; return 0; }
  return (size_t)n;
}

// --- disco --------------------------------------------------------------------

static const char *arquivo(void) {
  static char nome[48];
  int p = perfis_ativo();
  if (p <= 0) snprintf(nome, sizeof nome, "atividade-fila.txt");
  else snprintf(nome, sizeof nome, "atividade-fila-p%d.txt", p);
  return nome;
}

// Com o mutex TOMADO.
static void gravar(void) {
  // STATIC, not on the stack: ~51 KB, and the send thread also writes to it (a thread's stack
  // on webOS is no place for that: the note in recomenda.c).
  static char buf[ATIV_FILA_MAX * (sizeof fila[0] + 1) + 1];
  size_t k = 0;
  int i;
  if (!nFila) { dados_apagar(arquivo()); return; }
  for (i = 0; i < nFila; i++) {
    size_t l = strlen(fila[i]);
    memcpy(buf + k, fila[i], l); k += l;
    buf[k++] = '\n';
  }
  buf[k] = 0;
  dados_gravar(arquivo(), buf);
}

// Com o mutex TOMADO.
static void ler(void) {
  char *b, *p;
  nFila = 0;
  perfilLido = perfis_ativo();
  contaLida = plugins_geracao();
  filaGeracao++;
  b = dados_ler(arquivo());
  if (!b) return;
  for (p = b; *p && nFila < ATIV_FILA_MAX;) {
    char *fim = strchr(p, '\n');
    size_t l = fim ? (size_t)(fim - p) : strlen(p);
    // Only a line that looks like a whole object: a file cut in the middle of a
    // write does not become a POST with broken JSON.
    if (l > 2 && l < sizeof fila[0] && p[0] == '{' && p[l - 1] == '}') {
      memcpy(fila[nFila], p, l); fila[nFila][l] = 0; nFila++;
    }
    if (!fim) break;
    p = fim + 1;
  }
  free(b);
}

// --- envio --------------------------------------------------------------------

int atividade_permitido(void) { return permitido; }
int atividade_envia(void) { return recomenda_ativo() && permitido > 0; }

// The headers are those of recomenda.c (recomenda_cabecalhos): Authorization,
// X-Nuvio-Auth and, on a profile that is not the main one, X-Nuvio-Perfil; without this the
// event would fall on the main profile's person. 0 = no identity yet.
static char fioAut[3200], fioVia[32], fioPerfil[48], fioUrl[600];
static int identidade(const char **cab) {
  return recomenda_cabecalhos(cab, fioAut, sizeof fioAut, fioVia, sizeof fioVia,
                              fioPerfil, sizeof fioPerfil);
}

static int fioEnviar(void *u) {
  const char *cab[4];
  static char corpo[sizeof fila[0]];   // only this thread uses it; one live thread at a time
  (void)u;
  snprintf(fioUrl, sizeof fioUrl, "%s/v1/atividade", NV_REC_URL);
  for (;;) {
    int st = 0, manter;
    unsigned geracao;
    char *r;
    travar();
    if (nFila < 1 || !atividade_envia() || perfilLido != perfis_ativo() ||
        contaLida != plugins_geracao()) { fioVivo = 0; destravar(); return 0; }
    geracao = filaGeracao;
    snprintf(corpo, sizeof corpo, "%s", fila[0]);
    destravar();
    // Outside the lock: the identity may renew the token (network), and the draw loop takes
    // this same lock to queue.
    if (!identidade(cab)) { travar(); fioVivo = 0; destravar(); return 0; }
    // The renewal may wait on the network: consent, queue and account/profile may
    // have changed. Not even an identical body from a new queue validates the old send.
    travar();
    if (!atividade_envia() || nFila < 1 || geracao != filaGeracao ||
        perfilLido != perfis_ativo() || contaLida != plugins_geracao() ||
        strcmp(fila[0], corpo)) { fioVivo = 0; destravar(); return 0; }
    destravar();
    r = rede_postar_st(fioUrl, ATIV_TEMPO_REDE, cab, corpo, &st);
    free(r);
    // 401 with the Nuvio account: the token expired or was refused. Renews ONCE; the
    // event stays in the queue and goes out with the new token, instead of repeating the same
    // token every minute.
    if (st == 401 && !strcmp(fioVia, "X-Nuvio-Auth: nuvio")) sessao_token_recusado(fioAut + 22);
    // TRANSPORT FAILURE, 5xx, 429 and 401 (identity not yet recognised)
    // stay in the queue for next time. Any other status (2xx, and also
    // 400/404 from a server that does not know the event yet) leaves the queue:
    // resending forever an event that the server refuses would only waste network.
    manter = st == 0 || st >= 500 || st == 429 || st == 401;
    printf("[atividade] envio HTTP %d%s\n", st, manter ? " (fica na fila)" : "");
    fflush(stdout);
    travar();
    if (manter) { fioVivo = 0; destravar(); return 0; }
    // The first one is still the one that left: only this thread removes, and queuing appends
    // at the end (or drops the OLDEST when full: see enfileirar).
    if (geracao == filaGeracao && perfilLido == perfis_ativo() &&
        contaLida == plugins_geracao() && nFila > 0 && !strcmp(fila[0], corpo)) {
      memmove(fila, fila + 1, sizeof fila[0] * (size_t)(nFila - 1));
      nFila--;
      gravar();
    }
    destravar();
  }
}

// Com o mutex TOMADO.
static void acordarFio(void) {
#ifndef ATIV_SEM_FIO
  SDL_Thread *f;
  if (fioVivo || nFila < 1 || !atividade_envia()) return;
  fioVivo = 1;
  f = SDL_CreateThread(fioEnviar, "atividade", NULL);
  if (!f) { fioVivo = 0; return; }
  SDL_DetachThread(f);
#endif
}

static void enfileirar(const AtivEvento *e) {
  char linha[sizeof fila[0]];
  if (!atividade_envia()) return;
  if (!atividade_json(e, linha, sizeof linha)) return;
  travar();
  if (perfilLido != perfis_ativo() || contaLida != plugins_geracao()) ler();
  // Full: the OLDEST goes out. The new event describes the now; the old one, if it has not
  // left by now, probably will not leave any more.
  if (nFila >= ATIV_FILA_MAX) {
    memmove(fila, fila + 1, sizeof fila[0] * (size_t)(ATIV_FILA_MAX - 1));
    nFila = ATIV_FILA_MAX - 1;
    filaGeracao++;
  }
  snprintf(fila[nFila++], sizeof fila[0], "%s", linha);
  gravar();
  acordarFio();
  destravar();
  printf("[atividade] %s %s T%dE%d %d%% %ds\n", e->ev, e->imdb, e->temporada,
         e->episodio, e->pct, e->seg);
  fflush(stdout);
}

void atividade_iniciar(void) {
  travar();
  ler();
  acordarFio();
  destravar();
}

void atividade_definir_permitido(int nivel) {
  travar();
  permitido = nivel > 0 ? nivel : 0;
  // TURNING OFF ERASES WHAT HAS NOT GONE OUT: the same promise as recomenda.c.
  if (!permitido) { filaGeracao++; nFila = 0; gravar(); }
  else acordarFio();
  destravar();
}

int atividade_fila_n(void) {
  int n;
  travar(); n = nFila; destravar();
  return n;
}

int atividade_fila_linha(int i, char *dst, size_t tam) {
  int ok = 0;
  travar();
  if (i >= 0 && i < nFila && dst && tam) { snprintf(dst, tam, "%s", fila[i]); ok = 1; }
  destravar();
  return ok;
}

// --- origem ---------------------------------------------------------------------

void atividade_marcar_origem(long long rec, const char *imdb, const char *nome) {
  origemRec = rec > 0 ? rec : 0;
  atividade_id_puro(origemImdb, sizeof origemImdb, imdb);
  snprintf(origemNome, sizeof origemNome, "%s", nome ? nome : "");
}

long long atividade_origem(const char *imdb, char *nome, size_t tamNome) {
  char id[24];
  long long melhor = 0, criado = -1;
  int i, n;
  if (nome && tamNome) nome[0] = 0;
  atividade_id_puro(id, sizeof id, imdb);
  if (!id[0]) return 0;
  if (origemRec > 0 && !strcmp(origemImdb, id)) {
    if (nome && tamNome) snprintf(nome, tamNome, "%s", origemNome);
    return origemRec;
  }
  // The NEWEST recommendation received for this title. The stored list is already
  // what the server keeps (90 days), so "came from someone" does not age beyond
  // that. Without a service, recomenda_n is 0.
  n = recomenda_ativo() ? recomenda_n() : 0;
  for (i = 0; i < n; i++) {
    RecItem r;
    char ri[24];
    if (!recomenda_item(i, &r)) continue;
    atividade_id_puro(ri, sizeof ri, r.imdb);
    if (strcmp(ri, id) || r.criado <= criado) continue;
    criado = r.criado; melhor = r.id;
    if (nome && tamNome) snprintf(nome, tamNome, "%s", r.deNome);
  }
  return melhor;
}

// --- ganchos ----------------------------------------------------------------------

static void baseDe(AtivEvento *e, const CatItem *ci) {
  memset(e, 0, sizeof *e);
  atividade_id_puro(e->imdb, sizeof e->imdb, ci->imdb);
  snprintf(e->midia, sizeof e->midia, "%s", !strcmp(ci->tipo, "series") ? "series" : "movie");
  snprintf(e->titulo, sizeof e->titulo, "%s", ci->titulo);
  snprintf(e->poster, sizeof e->poster, "%s", ci->poster);
}

static int pctDe(double pos, double dur) {
  if (dur <= 1.0 || pos <= 0.0) return 0;
  return pct100((int)(pos * 100.0 / dur));
}

static void emitirP(const char *ev, int pct, int parou) {
  AtivEvento e = trecho.base;
  snprintf(e.ev, sizeof e.ev, "%s", ev);
  e.parou = parou;
  // FINISHED WHAT A FRIEND SENT: the rec goes to "Assistidas" on THIS
  // device and on the server (recresp.h), with or without the sending of activity
  // allowed: it is the same "end" that applies to the rest of the app, and the
  // direct answer to whoever sent it is not automatic activity.
  if (!strcmp(ev, "fim") && e.rec > 0) recresp_marcar_assistida(e.rec);
  e.pct = pct;
  e.seg = (int)(trecho.seg + 0.5);
  trecho.seg = 0.0;
  enfileirar(&e);
}

static void emitir(const char *ev, int pct) { emitirP(ev, pct, 0); }

// Closes the stretch: the stop. `concluiu` = credits/end by the player's rule.
// LEAVING BEFORE THE END IS NOT NEWS for friends (neither at 5% nor at 60%): a
// "progress" goes with parou=1, which only closes the "now" and adds up the time watched.
static void fecharTrecho(double pos, double dur, int concluiu) {
  int pct = pctDe(pos, dur);
  if (trecho.ativo && !trecho.fimEnviado) {
    if (concluiu || pct >= ATIV_FIM_PCT) emitir("fim", concluiu ? 100 : pct);
    else                                  emitirP("progresso", pct, 1);
  }
  memset(&trecho, 0, sizeof trecho);
}

void atividade_player_passo(const CatItem *ci, int t, int e, double pos, double dur,
                            int tocando, int concluiu, float dt) {
  char id[24];
  int pct;
  if (!ci || !ci->imdb[0]) return;
  atividade_id_puro(id, sizeof id, ci->imdb);
  if (strcmp(ci->tipo, "series")) t = e = 0;
  // ANOTHER TITLE (or another episode) without the player's exit in between: the
  // previous stretch ends here, with the last position seen of it.
  if (trecho.ativo && (strcmp(trecho.imdb, id) || trecho.t != t || trecho.e != e))
    fecharTrecho(trecho.pos, trecho.dur, 0);
  trecho.pos = pos; trecho.dur = dur;
  if (!tocando) return;
  pct = pctDe(pos, dur);
  if (!trecho.ativo) {
    memset(&trecho, 0, sizeof trecho);
    trecho.ativo = 1;
    snprintf(trecho.imdb, sizeof trecho.imdb, "%s", id);
    trecho.t = t; trecho.e = e;
    trecho.pos = pos; trecho.dur = dur;
    baseDe(&trecho.base, ci);
    trecho.base.temporada = t; trecho.base.episodio = e;
    trecho.base.rec = atividade_origem(id, NULL, 0);
    emitir("inicio", pct);
  }
  if (dt > 0.0f && dt < 2.0f) { trecho.seg += dt; trecho.desdeProg += dt; }
  if (!trecho.fimEnviado && (concluiu || pct >= ATIV_FIM_PCT)) {
    trecho.fimEnviado = 1;
    emitir("fim", concluiu ? 100 : pct);
    return;
  }
  if (trecho.desdeProg >= ATIV_PROGRESSO_S) {
    trecho.desdeProg = 0.0;
    // After the end there is no longer any "progress": the rolling credits are not
    // film time, and the server already knows it is over.
    if (!trecho.fimEnviado) emitir("progresso", pct);
  }
}

void atividade_player_saiu(double pos, double dur, int concluiu) {
  if (!trecho.ativo) { memset(&trecho, 0, sizeof trecho); return; }
  fecharTrecho(pos > 0.0 ? pos : trecho.pos, dur > 1.0 ? dur : trecho.dur, concluiu);
}

void atividade_salvo(const CatItem *ci, int salvar) {
  AtivEvento e;
  if (!ci || !ci->imdb[0] || !salvar) return;
  baseDe(&e, ci);
  if (strncmp(e.imdb, "tt", 2)) return;
  snprintf(e.ev, sizeof e.ev, "salvo");
  e.rec = atividade_origem(e.imdb, NULL, 0);
  enfileirar(&e);
}

void atividade_reacao(const char *imdb, const char *midia, const char *titulo,
                      const char *poster, int reacao, long long rec) {
  AtivEvento e;
  memset(&e, 0, sizeof e);
  atividade_id_puro(e.imdb, sizeof e.imdb, imdb);
  if (strncmp(e.imdb, "tt", 2)) return;
  snprintf(e.ev, sizeof e.ev, "reacao");
  snprintf(e.midia, sizeof e.midia, "%s", midia && !strcmp(midia, "series") ? "series" : "movie");
  snprintf(e.titulo, sizeof e.titulo, "%s", titulo ? titulo : "");
  snprintf(e.poster, sizeof e.poster, "%s", poster ? poster : "");
  e.reacao = reacao;
  e.rec = rec;
  enfileirar(&e);
}
