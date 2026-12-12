// Ver xtepg.h.
#include "xtepg.h"
#include "xtream.h"
#include "perfisessao.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>
#include <stdatomic.h>

#define XE_N      192     // canais guardados (LRU)
#define XE_PROG   12      // programas por canal (o limit do pedido)
#define XE_FILA   XE_N      // pedidos em espera
#define XE_VALE_S (30 * 60)
#define XE_FALHA_S (10 * 60)
// REQUEST RATE (owner, 01/10/2026, TCL: "50 pedido(s), 7 com programa, 37
// sem, 6 falha(s) (ultimo HTTP 429)"). One request at a time (the thread is single), with XE_GAP_MS between them. A 429 sends the channel back to the END of the queue (the visible ones, requested last, go out first: the queue is a stack) and to the thread after the Retry-After of the panel or, without it, 2, 4, 8... up to XE_RECUO_MAX_S. The spacing doubles on each 429 and returns to normal after XE_CALMA good requests in a row.
#define XE_GAP_MS      400
#define XE_GAP_MAX_MS  3000
#define XE_RECUO_MAX_S 60
#define XE_CALMA       10

enum { XE_VAZIO, XE_PEDIDO, XE_OK, XE_FALHOU };

typedef struct {
  char id[80];
  XtreamProg p[XE_PROG];
  int n, estado;
  time_t quando;
  unsigned uso, pedido;
} XeEnt;

// So o fio de desenho toca `ent`.
static XeEnt ent[XE_N];
static unsigned relogio, proximoPedido;

// Between the threads: the request queue (a stack: the last request is served first, since whoever scrolls the guide wants the channels on screen NOW, not the ones that already scrolled past) and the ready results.
typedef struct { char id[80]; XtreamProg p[XE_PROG]; int n, st; unsigned pedido; NvPerfilSessao sessao; } XeResp;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  sinal = PTHREAD_COND_INITIALIZER;
static char   fila[XE_FILA][80];
static unsigned filaPedido[XE_FILA];
static time_t filaDesde[XE_FILA];
static unsigned char filaTentativas[XE_FILA];
static int    nFila;
static XeResp prontos[8];
static int    nProntos;
static int    fioVivo;
static unsigned geracao;              // xtepg_limpar invalidates what is in flight
static NvPerfilSessao sessaoFila;

// The back-off of an old panel does not hold the channels of the new profile for a minute. The same condition that wakes the queue wakes it at once when the session is cleared.
static void pausar(unsigned ms, unsigned g, NvPerfilSessao sessao) {
  struct timespec ate;
  clock_gettime(CLOCK_REALTIME, &ate);
  ate.tv_sec += ms / 1000; ate.tv_nsec += (long)(ms % 1000) * 1000000L;
  if (ate.tv_nsec >= 1000000000L) { ate.tv_sec++; ate.tv_nsec -= 1000000000L; }
  pthread_mutex_lock(&trava);
  while (g == geracao && nv_perfil_sessao_atual(sessao))
    if (pthread_cond_timedwait(&sinal, &trava, &ate) != 0) break;
  pthread_mutex_unlock(&trava);
}

// Summary in the log every so often, with nothing about the person (only counts and HTTP).
static int logPedidos, logComGrade, logSem, logFalhas, logUltimoHttp;
static atomic_int log429;   // only the thread writes; the step reads it for the summary

static void *fio(void *u) {
  int gap = XE_GAP_MS, seguidos429 = 0, bons = 0;
  unsigned ultimaGeracao = 0;
  (void)u;
  for (;;) {
    char id[80];
    unsigned g;
    XeResp r;
    pthread_mutex_lock(&trava);
    // THE THREAD DOES NOT STAY ALIVE FOR NOTHING: on Tizen each active thread holds 8 MiB of stack in a fixed 256 MiB heap (tools/tizen.sh). With no request for 20 s it exits; the next xtepg_querer creates another.
    while (!nFila) {
      struct timespec ate;
      clock_gettime(CLOCK_REALTIME, &ate);
      ate.tv_sec += 20;
      if (pthread_cond_timedwait(&sinal, &trava, &ate) != 0 && !nFila) {
        fioVivo = 0;
        pthread_mutex_unlock(&trava);
        return NULL;
      }
    }
    snprintf(id, sizeof id, "%s", fila[--nFila]);
    unsigned pedido = filaPedido[nFila];
    unsigned tentativas = filaTentativas[nFila];
    time_t desde = filaDesde[nFila];
    g = geracao;
    NvPerfilSessao sessao = sessaoFila;
    pthread_mutex_unlock(&trava);
    if (!nv_perfil_sessao_atual(sessao) || time(NULL)-desde>45) continue;
    if (ultimaGeracao != g) { gap = XE_GAP_MS; seguidos429 = bons = 0; ultimaGeracao = g; }
    memset(&r, 0, sizeof r);
    r.sessao = sessao; r.pedido = pedido;
    snprintf(r.id, sizeof r.id, "%s", id);
    r.n = xtream_epg_curto(id, r.p, XE_PROG, &r.st);
    int transiente = r.n < 0 && (r.st == 0 || r.st == 408 || r.st >= 500);
    if ((r.st == 429 && tentativas < 2) || (transiente && tentativas < 1)) {
      // THE PANEL ASKED FOR CALM: the channel goes back to the bottom of the queue (it does not become a failure), and the thread waits for what the panel said or for the exponential back-off.
      int ra = xtream_ultimo_retry_after(), espera;
      seguidos429++; bons = 0; if(r.st==429)log429++;
      espera = r.st!=429 ? 1 : ra > 0 ? (ra > 120 ? 120 : ra)
                      : (1 << (seguidos429 < 6 ? seguidos429 : 6));
      if (espera > XE_RECUO_MAX_S && ra <= 0) espera = XE_RECUO_MAX_S;
      gap = gap * 2 > XE_GAP_MAX_MS ? XE_GAP_MAX_MS : gap * 2;
      pthread_mutex_lock(&trava);
      if (g == geracao && nv_perfil_sessao_atual(sessao) && nFila < XE_FILA) {
        memmove(fila[1], fila[0], sizeof fila[0] * (size_t)nFila);
        memmove(filaDesde+1,filaDesde,sizeof filaDesde[0]*(size_t)nFila);
        memmove(filaPedido+1, filaPedido, sizeof filaPedido[0] * (size_t)nFila);
        memmove(filaTentativas+1, filaTentativas, sizeof filaTentativas[0] * (size_t)nFila);
        snprintf(fila[0], sizeof fila[0], "%s", id);
        filaDesde[0] = desde; filaPedido[0] = pedido; filaTentativas[0] = (unsigned char)(tentativas+1);
        nFila++;
      }
      pthread_mutex_unlock(&trava);
      printf("[xtepg] HTTP %d do painel: pausa de %d s%s, intervalo %d ms\n", r.st, espera,
             ra > 0 ? " (Retry-After)" : "", gap);
      fflush(stdout);
      pausar((unsigned)espera * 1000, g, sessao);
      continue;
    }
    seguidos429 = 0;
    if (++bons >= XE_CALMA && gap > XE_GAP_MS) { gap = gap / 2 < XE_GAP_MS ? XE_GAP_MS : gap / 2; bons = 0; }
    pthread_mutex_lock(&trava);
    while (g == geracao && nv_perfil_sessao_atual(sessao) && nProntos == (int)(sizeof prontos / sizeof prontos[0]))
      pthread_cond_wait(&sinal,&trava);
    if (g == geracao && nv_perfil_sessao_atual(sessao)) prontos[nProntos++] = r;
    pthread_mutex_unlock(&trava);
    pausar((unsigned)gap, g, sessao);
  }
  return NULL;
}

static XeEnt *achar(const char *id) {
  int i;
  for (i = 0; i < XE_N; i++) if (ent[i].estado != XE_VAZIO && !strcmp(ent[i].id, id)) return &ent[i];
  return NULL;
}

static int velho(const XeEnt *e, time_t agora) {
  if (e->estado == XE_PEDIDO) return 0;
  if (e->estado == XE_FALHOU) return agora - e->quando > XE_FALHA_S;
  if (agora - e->quando > XE_VALE_S) return 1;
  // What was stored has already gone through all of it: asks for the continuation.
  // Casa (11/12/2026): at most once a minute. A panel that answers with programmes already over would otherwise make the
  // entry stale again right after each answer and re-queue it every 400 ms per channel on screen, up to a 429.
  return e->n > 0 && e->p[e->n - 1].fim <= agora && agora - e->quando > 60;
}

void xtepg_querer(const char *id) {
  XeEnt *e;
  time_t agora = time(NULL);
  if (!xtream_e_id(id) || strlen(id) >= sizeof ent[0].id) return;
  e = achar(id);
  if (e) { e->uso = ++relogio; if (!velho(e, agora)) return; }
  else {
    int i, m = -1;
    for (i = 0; i < XE_N; i++) {
      if (ent[i].estado == XE_VAZIO) { m = i; break; }
      if (ent[i].estado != XE_PEDIDO && (m < 0 || ent[i].uso < ent[m].uso)) m = i;
    }
    if (m < 0) return;   // everything in flight: later
    e = &ent[m];
    memset(e, 0, sizeof *e);
    snprintf(e->id, sizeof e->id, "%s", id);
    e->uso = ++relogio;
  }
  e->estado = XE_PEDIDO;
  e->quando = agora;
  e->pedido = ++proximoPedido;
  pthread_mutex_lock(&trava);
  sessaoFila = nv_perfil_sessao_ler();
  if (nFila == XE_FILA) {
    e->estado = XE_FALHOU;
    pthread_mutex_unlock(&trava); return;
  }
  // A retry after a deadline replaces queued work for the same channel.
  for(int i=0;i<nFila;) {
    if(strcmp(fila[i],id)){i++;continue;}
    nFila--;
    memmove(fila[i],fila[i+1],sizeof fila[0]*(size_t)(nFila-i));
    memmove(filaPedido+i,filaPedido+i+1,sizeof filaPedido[0]*(size_t)(nFila-i));
    memmove(filaTentativas+i,filaTentativas+i+1,sizeof filaTentativas[0]*(size_t)(nFila-i));
    memmove(filaDesde+i,filaDesde+i+1,sizeof filaDesde[0]*(size_t)(nFila-i));
  }
  snprintf(fila[nFila], sizeof fila[0], "%s", id);
  filaDesde[nFila] = agora; filaPedido[nFila] = e->pedido; filaTentativas[nFila] = 0; nFila++;
  if (!fioVivo) {
    pthread_t t;
    if (pthread_create(&t, NULL, fio, NULL) == 0) { pthread_detach(t); fioVivo = 1; }
    else { nFila--; e->estado = XE_FALHOU; }
  }
  pthread_cond_signal(&sinal);
  pthread_mutex_unlock(&trava);
}

void xtepg_passo(void) {
  XeResp r[8];
  int n, i;
  time_t agora = time(NULL);
  pthread_mutex_lock(&trava);
  n = nProntos;
  memcpy(r, prontos, sizeof r[0] * (size_t)n);
  nProntos = 0;
  pthread_cond_broadcast(&sinal);
  pthread_mutex_unlock(&trava);
  for (i = 0; i < n; i++) {
    if (!nv_perfil_sessao_atual(r[i].sessao)) continue;
    XeEnt *e = achar(r[i].id);
    logPedidos++;
    if (r[i].n < 0) { logFalhas++; logUltimoHttp = r[i].st; }
    else if (r[i].n == 0) logSem++;
    else logComGrade++;
    if (!e || e->estado != XE_PEDIDO || e->pedido != r[i].pedido) continue;                          // left the LRU while in flight
    if (r[i].n < 0) { e->estado = XE_FALHOU; e->quando = agora; continue; }
    memcpy(e->p, r[i].p, sizeof e->p[0] * (size_t)r[i].n);
    e->n = r[i].n;
    e->estado = XE_OK;
    e->quando = agora;
  }
  // Pending work has a terminal deadline, including requests waiting in the queue.
  { static time_t ultimaVarredura;
    if (agora != ultimaVarredura) {
      ultimaVarredura = agora;
      for (i = 0; i < XE_N; i++)
        if (ent[i].estado == XE_PEDIDO && agora - ent[i].quando > 45) {
          ent[i].estado = XE_FALHOU; ent[i].quando = agora; }
    } }
  if (n && (logPedidos == 1 || logPedidos % 25 == 0)) {
    printf("[xtepg] grade curta: %d pedido(s), %d com programa, %d sem, %d falha(s), %d 429 recolocado(s)%s",
           logPedidos, logComGrade, logSem, logFalhas, log429, logFalhas ? "" : "\n");
    if (logFalhas) printf(" (ultimo HTTP %d)\n", logUltimoHttp);
    fflush(stdout);
  }
}

int xtepg_carregando(const char *id) {
  XeEnt *e = id ? achar(id) : NULL;
  return e && e->estado == XE_PEDIDO;
}

int xtepg_estado(const char *id) {
  XeEnt *e = id ? achar(id) : NULL;
  if (!e) return XTEPG_PARADO;
  if (e->estado == XE_PEDIDO) return XTEPG_CARREGANDO;
  if (e->estado == XE_FALHOU) return XTEPG_FALHOU;
  return e->n > 0 ? XTEPG_PRONTO : XTEPG_VAZIO;
}
void xtepg_priorizar(const char *id) {
  if (!id) return;
  pthread_mutex_lock(&trava);
  for (int i = 0; i < nFila-1; i++) if (!strcmp(fila[i],id)) {
    char ultimo[sizeof fila[0]]; memcpy(ultimo,fila[i],sizeof ultimo);
    unsigned p = filaPedido[i]; unsigned char t = filaTentativas[i]; time_t d=filaDesde[i];
    memmove(fila[i],fila[i+1],sizeof fila[0]*(size_t)(nFila-i-1));
    memmove(filaDesde+i,filaDesde+i+1,sizeof filaDesde[0]*(size_t)(nFila-i-1));
    memmove(filaPedido+i,filaPedido+i+1,sizeof filaPedido[0]*(size_t)(nFila-i-1));
    memmove(filaTentativas+i,filaTentativas+i+1,sizeof filaTentativas[0]*(size_t)(nFila-i-1));
    memcpy(fila[nFila-1],ultimo,sizeof ultimo); filaPedido[nFila-1]=p; filaTentativas[nFila-1]=t;filaDesde[nFila-1]=d;
    break;
  }
  pthread_mutex_unlock(&trava);
}

int xtepg_tem(const char *id) {
  XeEnt *e = id ? achar(id) : NULL;
  return e && e->n > 0 && e->p[e->n-1].fim > time(NULL);
}

static void copiar(const XtreamProg *x, EpgProg *p) {
  p->ini = x->ini; p->fim = x->fim; p->titulo = x->titulo;
}

// First programme with end > t, or -1 (the panel's ones already come in order).
static int primeiroVivo(const XeEnt *e, time_t t) {
  int i;
  for (i = 0; i < e->n; i++) if (e->p[i].fim > t) return i;
  return -1;
}

int xtepg_agora(const char *id, time_t t, EpgProg *p) {
  XeEnt *e = id ? achar(id) : NULL;
  int m;
  if (!e || !e->n) return 0;
  m = primeiroVivo(e, t);
  if (m < 0 || e->p[m].ini > t) return 0;
  if (p) copiar(&e->p[m], p);
  return 1;
}

int xtepg_proximo(const char *id, time_t t, int k, EpgProg *p) {
  XeEnt *e = id ? achar(id) : NULL;
  int m;
  if (!e || !e->n || k < 0) return 0;
  m = primeiroVivo(e, t);
  if (m < 0) return 0;
  if (e->p[m].ini <= t) m++;
  m += k;
  if (m >= e->n) return 0;
  if (p) copiar(&e->p[m], p);
  return 1;
}

int xtepg_faixa_desde(const char *id, time_t de, time_t ate, int pular, EpgProg *out, int cap) {
  XeEnt *e = id ? achar(id) : NULL;
  int i, n = 0, v = 0;
  if (!e || !e->n || ate <= de || (out && cap <= 0)) return 0;
  for (i = 0; i < e->n && (!out || n < cap); i++)
    if (e->p[i].fim > de && e->p[i].ini < ate) {
      if (v++ < pular) continue;
      if (out) copiar(&e->p[i], &out[n]);
      n++;
    }
  return n;
}

int xtepg_faixa(const char *id, time_t de, time_t ate, EpgProg *out, int cap) {
  return xtepg_faixa_desde(id, de, ate, 0, out, cap);
}

void xtepg_limpar(void) {
  memset(ent, 0, sizeof ent);
  relogio = 0;
  pthread_mutex_lock(&trava);
  nFila = 0; nProntos = 0; geracao++;
  pthread_cond_broadcast(&sinal);
  pthread_mutex_unlock(&trava);
}
