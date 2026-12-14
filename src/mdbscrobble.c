// Casa (2026-12-14): see mdbscrobble.h.
#include "mdbscrobble.h"
#include "traktscrobble.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

int mdb_scrobble_corpo(char *dst, size_t n, const char *id, double pct) {
  char imdb[32];
  size_t d;
  int t = -1, e = 0;
  if (!dst || !n || !id || strncmp(id, "tt", 2)) return 0;
  d = strspn(id + 2, "0123456789");
  if (d < 1 || d + 2 >= sizeof imdb) return 0;
  memcpy(imdb, id, d + 2); imdb[d + 2] = 0;
  if (id[d + 2] && (sscanf(id + d + 2, ":%d:%d", &t, &e) != 2 || t < 0 || e < 1)) return 0;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  if (t < 0) snprintf(dst, n, "{\"movie\":{\"ids\":{\"imdb\":\"%s\"}},\"progress\":%.2f}", imdb, pct);
  else snprintf(dst, n, "{\"show\":{\"ids\":{\"imdb\":\"%s\"},\"season\":%d,\"episode\":%d},\"progress\":%.2f}",
                imdb, t, e, pct);
  return 1;
}

#ifndef NV_MDBSCROBBLE_SO_CORPO
#include "ajustes.h"
#include "extras.h"
#include "rede.h"
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

typedef struct { int tem, acao; double pct; char id[64]; } MdbPedido;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static ScrobbleEstado estado;
static MdbPedido pend;
// Casa (2026-12-14): the start of the NEXT title, kept while a stop still waits (slow network): without it the
// next episode never became "playing", and its periodic points need an active state to do anything.
static MdbPedido prox;
static int fioVivo;
static int recusada;   // the key was refused (401/403): quiet until the app restarts or the key changes
static char chaveRecusada[80];

static void enviar(const MdbPedido *p) {
  char chave[80], url[200], corpo[200], *r;
  const char *cab[3];
  int st = 0;
  extras_mdblist_chave_copiar(chave, sizeof chave);
  if (!chave[0] || !mdb_scrobble_corpo(corpo, sizeof corpo, p->id, p->pct)) { memset(chave, 0, sizeof chave); return; }
  snprintf(url, sizeof url, "https://api.mdblist.com/scrobble/%s?apikey=%s", scrobble_nome(p->acao), chave);
  cab[0] = "Content-Type: application/json"; cab[1] = "Accept: application/json"; cab[2] = NULL;
  r = rede_postar_st(url, 20, cab, corpo, &st);
  memset(url, 0, sizeof url);
  free(r);
  // The log never carries the key: only the call, the title and the status.
  printf("[mdblist] scrobble %s %s %.1f%% -> HTTP %d\n", scrobble_nome(p->acao), p->id, p->pct, st);
  fflush(stdout);
  if (st == 401 || st == 403) {
    pthread_mutex_lock(&trava);
    recusada = 1;
    snprintf(chaveRecusada, sizeof chaveRecusada, "%s", chave);
    pthread_mutex_unlock(&trava);
  }
  memset(chave, 0, sizeof chave);
}

static void *fio(void *u) {
  (void)u;
  for (;;) {
    MdbPedido p;
    pthread_mutex_lock(&trava);
    if (!pend.tem && prox.tem) { pend = prox; memset(&prox, 0, sizeof prox); }
    if (!pend.tem) { fioVivo = 0; pthread_mutex_unlock(&trava); return NULL; }
    p = pend;
    memset(&pend, 0, sizeof pend);
    pthread_mutex_unlock(&trava);
    enviar(&p);
  }
}

int mdb_scrobble(int evento, const char *id, double posSeg, double durSeg, double assistidoSeg) {
  char chave[80];
  double pct;
  int acao, mesma;
  pthread_t th;
  extras_mdblist_chave_copiar(chave, sizeof chave);
  pthread_mutex_lock(&trava);
  mesma = recusada && !strcmp(chave, chaveRecusada);
  if (recusada && !mesma) { recusada = 0; memset(chaveRecusada, 0, sizeof chaveRecusada); }
  memset(chave, 0, sizeof chave);
  if (!ajustes_mdb_visto() || !extras_mdblist_tem_chave() || mesma || !id || strncmp(id, "tt", 2) ||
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
      if (acao != SCR_NADA) {
        prox.tem = 1; prox.acao = acao; prox.pct = pct;
        snprintf(prox.id, sizeof prox.id, "%s", id);
      }
    }
    pthread_mutex_unlock(&trava);
    return acao;
  }
  acao = scrobble_decidir(&estado, evento, id, pct);
  if (acao != SCR_NADA) {
    pend.tem = 1; pend.acao = acao; pend.pct = pct;
    snprintf(pend.id, sizeof pend.id, "%s", id);
    if (!fioVivo) {
      fioVivo = 1;
      if (pthread_create(&th, NULL, fio, NULL) != 0) { fioVivo = 0; memset(&pend, 0, sizeof pend); acao = SCR_NADA; }
      else pthread_detach(th);
    }
  }
  pthread_mutex_unlock(&trava);
  return acao;
}

void mdb_scrobble_drenar(unsigned ms) {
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
