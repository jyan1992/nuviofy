// Casa (2026-12-12): Floppy as a READ source for "Continue watching" and the
// library, beside Trakt and Simkl. The transport and the pure readers are in
// floppy.c; this file puts them together the way simkl_continuar and
// simkl_plantowatch do. Everything here runs on the discovery worker thread,
// never on the UI thread, and does nothing (zero requests) while Floppy is not
// linked on the active profile.
#include "floppy.h"
#include "perfisessao.h"
#include "ajustes.h"
#include "descoberta.h"
#include "rede.h"
#include "js.h"
#include "idbase.h"
#include "trakt.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLP_CONT_MAX 64     // like SMK_PLAY_MAX
#define FLP_PROX_MAX 40     // "next up" candidates read per cycle
#define FLP_LISTA_MAX 150   // per type; the caller caps the total (300 as for Simkl)
#define FLP_TMDB_BUSCAS 8   // TMDB conversions per read of "continue": the row cannot wait
#define FLP_TMDB_BUSCAS_LISTA 40   // per library read; the rest comes with the next cycles
#define FLP_TMDB_CACHE 400
#define FLP_LISTA_IDS 400

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static char proxIds[FLP_PROX_MAX][64];
static int nProx;
static char listaIds[FLP_LISTA_IDS][24];
static int nListaIds;
// tmdb -> imdb, kept for the session; an empty imdb says "TMDB has no imdb for it".
static struct { long tmdb; int serie; char imdb[24]; } cacheId[FLP_TMDB_CACHE];
static int nCacheId, giroCacheId;
// Casa (2026-12-12): what the last reads could not tell for sure, see floppy_lista_parcial and
// floppy_continuar_falhou. Written and read by the discovery worker, hence under the lock.
static int listaParcial, continuarFalhou;

// Gives an item that Floppy only knew by tmdb its imdb id, using the external_ids
// call the app already makes elsewhere; at most FLP_TMDB_BUSCAS network calls per
// read. What cannot be converted is dropped (an id nobody else here understands).
// Returns how many items remain; *pulados counts the ones left out only because of the limit or the network.
static int resolverTmdb(CatItem *v, int n, int *buscas, int *pulados) {
  int w = 0;
  for (int i = 0; i < n; i++) {
    CatItem *d = &v[i];
    int serie = !strcmp(d->tipo, "series"), c, achou = 0;
    char imdb[24] = "";
    if (d->imdb[0]) { if (w != i) v[w] = v[i]; w++; continue; }
    if (d->tmdb <= 0) continue;
    pthread_mutex_lock(&trava);
    for (c = 0; c < nCacheId && !achou; c++)
      if (cacheId[c].tmdb == d->tmdb && cacheId[c].serie == serie) {
        snprintf(imdb, sizeof imdb, "%s", cacheId[c].imdb);
        achou = 1;
      }
    pthread_mutex_unlock(&trava);
    if (!achou) {
      const char *chave = desc_chave_tmdb()[0] ? desc_chave_tmdb() : desc_chave_tmdb_reserva();
      char url[220], *corpo;
      if (*buscas <= 0 || !chave || !chave[0]) { ++*pulados; continue; }   // over the limit: next cycle
      --*buscas;
      snprintf(url, sizeof url, "https://api.themoviedb.org/3/%s/%ld/external_ids?api_key=%s",
               serie ? "tv" : "movie", d->tmdb, chave);
      corpo = rede_baixar(url, 15);
      if (!corpo) { ++*pulados; continue; }   // no network: not cached, tried again next time
      js_texto(corpo, NULL, "imdb_id", imdb, sizeof imdb);
      free(corpo);
      pthread_mutex_lock(&trava);
      c = nCacheId < FLP_TMDB_CACHE ? nCacheId++ : (giroCacheId++ % FLP_TMDB_CACHE);
      cacheId[c].tmdb = d->tmdb; cacheId[c].serie = serie;
      snprintf(cacheId[c].imdb, sizeof cacheId[c].imdb, "%s", imdb);
      pthread_mutex_unlock(&trava);
    }
    if (!idbase_e_imdb(imdb)) continue;
    if (d->episodio > 0) snprintf(d->imdb, sizeof d->imdb, "%s:%d:%d", imdb, d->temporada, d->episodio);
    else snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    if (w != i) v[w] = v[i];
    w++;
  }
  return w;
}

static int mesmaSerie(const char *a, const char *b) {
  size_t la = idbase_len(a), lb = idbase_len(b);
  return la == lb && !strncmp(a, b, la);
}

int floppy_e_a_seguir(const char *id) {
  int i, sim = 0;
  if (!id) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < nProx && !sim; i++) sim = !strcmp(proxIds[i], id);
  pthread_mutex_unlock(&trava);
  return sim && floppy_ativo();   // unlinked: the last read no longer speaks for the row
}

int floppy_continuar_falhou(void) {
  int r;
  pthread_mutex_lock(&trava); r = continuarFalhou; pthread_mutex_unlock(&trava);
  return r && floppy_ativo();
}

int floppy_lista_parcial(void) {
  int r;
  pthread_mutex_lock(&trava); r = listaParcial; pthread_mutex_unlock(&trava);
  return r;
}

int floppy_continuar(CatItem *saida, int max) {
  char *a, *b = NULL;
  CatItem *prox;
  char proxLocal[FLP_PROX_MAX][64];
  int st = 0, n, nP = 0, nProxLocal = 0, i, k, buscas = FLP_TMDB_BUSCAS, pulados = 0;
  uint64_t sessao;
  if (!saida || max <= 0 || !floppy_ativo()) return 0;
  if (max > FLP_CONT_MAX) max = FLP_CONT_MAX;
  sessao = nv_perfil_sessao_ler();
  // Interrupted titles (with their position) and the shows being followed (for "up next").
  a = floppy_pegar("/api/v1/playback/progress/?media_type=movie,episode&completed=false&limit=40", &st);
  if (ajustes_cw_proximo()) b = floppy_pegar("/api/v1/media/tv/?status=1&limit=40", &st);
  pthread_mutex_lock(&trava); continuarFalhou = a == NULL; pthread_mutex_unlock(&trava);
  n = a ? floppy_ler_progresso(a, saida, max) : 0;
  n = resolverTmdb(saida, n, &buscas, &pulados);
  prox = (b && n >= 0) ? malloc(sizeof(CatItem) * FLP_PROX_MAX) : NULL;
  if (prox) {
    nP = floppy_ler_midia(b, 1, 1, prox, FLP_PROX_MAX);
    buscas = FLP_TMDB_BUSCAS;
    nP = resolverTmdb(prox, nP, &buscas, &pulados);
  }
  for (k = 0; k < nP; k++) {
    int ja = 0;
    for (i = 0; i < n && !ja; i++) ja = mesmaSerie(saida[i].imdb, prox[k].imdb);
    if (ja || n >= max) continue;   // the paused episode of that show already represents it
    saida[n++] = prox[k];
    snprintf(proxLocal[nProxLocal++], sizeof proxLocal[0], "%s", prox[k].imdb);
  }
  free(prox); free(a); free(b);
  if (!nv_perfil_sessao_travar(sessao)) return 0;
  pthread_mutex_lock(&trava);
  nProx = nProxLocal;
  memcpy(proxIds, proxLocal, sizeof proxIds[0] * (size_t)nProxLocal);
  pthread_mutex_unlock(&trava);
  nv_perfil_sessao_destravar();
  for (i = 1; i < n; i++) {   // newest activity first
    CatItem t = saida[i];
    for (k = i - 1; k >= 0 && saida[k].retomadoMs < t.retomadoMs; k--) saida[k + 1] = saida[k];
    saida[k + 1] = t;
  }
  printf("[floppy] continue: %d item(s), %d up next\n", n, nProxLocal);
  fflush(stdout);
  if (n) n = trakt_enfeitar_lote_sessao(saida, n, sessao);
  return nv_perfil_sessao_atual(sessao) ? n : 0;
}

int floppy_na_lista(const char *imdb) {
  int i, sim = 0;
  size_t L;
  if (!imdb || !imdb[0]) return 0;
  L = idbase_len(imdb);
  pthread_mutex_lock(&trava);
  for (i = 0; i < nListaIds && !sim; i++) sim = strlen(listaIds[i]) == L && !strncmp(listaIds[i], imdb, L);
  pthread_mutex_unlock(&trava);
  return sim;
}

int floppy_lista(CatItem *saida, int max) {
  char *f, *s;
  int st = 0, n, nS, i, j, buscas = FLP_TMDB_BUSCAS_LISTA, pulados = 0;
  uint64_t sessao;
  if (!saida || max <= 0 || !floppy_ativo()) return 0;
  sessao = nv_perfil_sessao_ler();
  f = floppy_pegar("/api/v1/media/movie/?status=0&limit=150", &st);
  s = floppy_pegar("/api/v1/media/tv/?status=0&limit=150", &st);
  if (!f || !s) { free(f); free(s); return -1; }   // half a list would silently drop titles: keep the last one
  n = floppy_ler_midia(f, 0, 0, saida, max < FLP_LISTA_MAX ? max : FLP_LISTA_MAX);
  n = resolverTmdb(saida, n, &buscas, &pulados);
  nS = floppy_ler_midia(s, 1, 0, saida + n, max - n < FLP_LISTA_MAX ? max - n : FLP_LISTA_MAX);
  nS = resolverTmdb(saida + n, nS, &buscas, &pulados);
  free(f); free(s);
  for (i = n; i < n + nS; i++) {   // a title in both lists enters once
    for (j = 0; j < n; j++) if (!strcmp(saida[j].imdb, saida[i].imdb)) break;
    if (j < n) { memmove(saida + i, saida + i + 1, sizeof saida[0] * (size_t)(n + nS - i - 1)); nS--; i--; }
  }
  n += nS;
  if (!nv_perfil_sessao_travar(sessao)) return 0;
  pthread_mutex_lock(&trava);
  nListaIds = 0;
  listaParcial = pulados > 0;
  for (i = 0; i < n && nListaIds < FLP_LISTA_IDS; i++) snprintf(listaIds[nListaIds++], sizeof listaIds[0], "%s", saida[i].imdb);
  pthread_mutex_unlock(&trava);
  nv_perfil_sessao_destravar();
  printf("[floppy] library: %d (%d waiting for an id)\n", n, pulados);
  fflush(stdout);
  return nv_perfil_sessao_atual(sessao) ? n : 0;
}
