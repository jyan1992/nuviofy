// Casa (2026-12-15): issue #6 (BetterPosters). A custom poster template written with {imdb} showed the
// custom posters on the Home but plain TMDB posters inside collection folders: the catalogs behind many
// folders (TMDB collections and lists) give "tmdb:123" ids, the template had no IMDb id to fill, and
// posterprov fell back to the catalog poster. This resolves the IMDb id from TMDB's external_ids (the
// same call floppylido.c and descoberta.c already make), off the drawing thread, and remembers it.
#include "ppimdb.h"
#include "descoberta.h"
#include "rede.h"
#include "js.h"
#include "idbase.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PPI_CACHE 512
#define PPI_FILA  48

typedef struct { long tmdb; int serie; int pronto; time_t retry; char tt[16]; } PpiEnt;
static PpiEnt cache[PPI_CACHE];
static int nCache, giro;
static struct { long tmdb; int serie; } fila[PPI_FILA];
static int nFila, fioVivo;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sinal = PTHREAD_COND_INITIALIZER;

static PpiEnt *achar(long tmdb, int serie) {
  for (int i = 0; i < nCache; i++)
    if (cache[i].tmdb == tmdb && cache[i].serie == serie) return &cache[i];
  return NULL;
}

static void *trabalhador(void *arg) {
  (void)arg;
  for (;;) {
    long tm; int se;
    char tt[16] = "";
    int transitorio = 1;
    pthread_mutex_lock(&trava);
    while (!nFila) pthread_cond_wait(&sinal, &trava);
    tm = fila[0].tmdb; se = fila[0].serie;
    nFila--;
    memmove(fila, fila + 1, (size_t)nFila * sizeof fila[0]);
    pthread_mutex_unlock(&trava);
    { const char *chave = desc_chave_tmdb()[0] ? desc_chave_tmdb() : desc_chave_tmdb_reserva();
      if (chave && chave[0]) {
        char url[220], v[24] = "", *corpo;
        snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld/external_ids?api_key=%s",
                 se ? "tv" : "movie", tm, chave);
        corpo = rede_baixar(url, 15);
        if (corpo) {
          transitorio = 0;
          js_texto(corpo, NULL, "imdb_id", v, sizeof v);
          free(corpo);
          if (idbase_e_imdb(v) && strlen(v) < sizeof tt) snprintf(tt, sizeof tt, "%s", v);
        }
      } }
    // A valid answer without an IMDb id is final. No key or no answer (network not up yet, timeout,
    // host backoff) is retried after a minute; meanwhile the catalog poster stays and nothing is
    // asked again every frame.
    pthread_mutex_lock(&trava);
    { PpiEnt *e = achar(tm, se);
      if (e) {
        snprintf(e->tt, sizeof e->tt, "%s", tt); e->pronto = 1;
        e->retry = (!tt[0] && transitorio) ? time(NULL) + 60 : 0;
      } }
    pthread_mutex_unlock(&trava);
  }
  return NULL;
}

int ppimdb_obter(long tmdb, int serie, char *out, size_t n) {
  int r = 0;
  if (out && n) out[0] = 0;
  if (tmdb <= 0 || !out || n < 2) return -1;
  serie = serie ? 1 : 0;
  pthread_mutex_lock(&trava);
  { PpiEnt *e = achar(tmdb, serie);
    if (e) {
      if (e->pronto && e->retry && time(NULL) >= e->retry && nFila < PPI_FILA) {
        e->pronto = 0; e->retry = 0;
        fila[nFila].tmdb = tmdb; fila[nFila].serie = serie; nFila++;
        pthread_cond_signal(&sinal);
        r = -1;
      } else if (e->pronto) { r = e->tt[0] ? 1 : -1; if (r > 0) snprintf(out, n, "%s", e->tt); }
    } else if (nFila < PPI_FILA) {
      int c = nCache < PPI_CACHE ? nCache++ : (giro++ % PPI_CACHE);
      memset(&cache[c], 0, sizeof cache[c]);
      cache[c].tmdb = tmdb; cache[c].serie = serie;
      fila[nFila].tmdb = tmdb; fila[nFila].serie = serie; nFila++;
      if (!fioVivo) {
        pthread_t t;
        if (!pthread_create(&t, NULL, trabalhador, NULL)) { pthread_detach(t); fioVivo = 1; }
      }
      pthread_cond_signal(&sinal);
    } }
  pthread_mutex_unlock(&trava);
  return r;
}
