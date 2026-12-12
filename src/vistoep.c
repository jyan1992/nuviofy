#include "vistoep.h"
#define NV_DUBLE_SESSAO
#define NV_DUBLE_CONTAPEND
#include "perfisessao.h"
#include "contapend.h"

#include "js.h"
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// CEILING. A person who follows 100 series with 50 episodes each has 5000 entries; at 24 bytes
// that is 120 KB, which fits comfortably even in the FIXED 256 MiB heap of the Tizen target
// (tools/tizen.sh). The ceiling exists so that an absurd response does not become unlimited
// consumption, and not because 8000 is a special number. When exceeded, the map STOPS GROWING
// and says so in the log - what already got in stays valid, because half a map is better than
// none.
#define VE_LOTE VE_LOTE_MAX

typedef struct { char id[16]; short temp, ep; unsigned char visto; } Marca;
static Marca *mapa;
static int n, cap, avisouTeto;
// Goes up on each state change in the map (vistoep_revisao).
static unsigned revisao;
// MAP LOCK. The extras thread (extras.c, part 0, when opening a series' page) and the main
// thread (sync_passo, player, episodes, agenda, logout) write to it; the detail drawing reads
// it. Without it, the realloc in definir() on one thread freed the vector the other was reading
// or writing - ASAN caught it on the Mac (heap-use-after-free in achar, read by the detail
// drawing while the extras thread was growing the map). Every public function takes the lock;
// the static ones (achar, definir) assume the lock is already taken.
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

// Only the title's id. "tt123:2:8" and "tt123" must match: the first is the format that
// CatItem.imdb carries in a "Continuar assistindo" item, and the caller here does not always
// know which of the two it has in hand.
static void base(const char *origem, char *dst, size_t tam) {
  size_t k = 0;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!origem) return;
  while (origem[k] && origem[k] != ':' && k + 1 < tam) { dst[k] = origem[k]; k++; }
  dst[k] = 0;
}

static int achar(const char *id, int t, int e) {
  int i;
  for (i = 0; i < n; i++)
    if (mapa[i].temp == t && mapa[i].ep == e && !strcmp(mapa[i].id, id)) return i;
  return -1;
}

static int definir(const char *imdb, int temporada, int episodio, int visto) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0] || temporada < 0 || temporada > SHRT_MAX ||
      episodio < 1 || episodio > SHRT_MAX) return 0;
  i = achar(id, temporada, episodio);
  if (i >= 0) {
    if (mapa[i].visto != (visto ? 1 : 0)) revisao++;
    mapa[i].visto = visto ? 1 : 0;
    return 1;
  }
  if (n >= VE_MAX) {
    if (!avisouTeto) {
      avisouTeto = 1;
      printf("[vistoep] teto de %d episodios; o mapa para de crescer\n", VE_MAX);
      fflush(stdout);
    }
    return 0;
  }
  if (n == cap) {
    int novo = cap ? cap * 2 : 256;
    Marca *m;
    if (novo > VE_MAX) novo = VE_MAX;
    m = (Marca *)realloc(mapa, (size_t)novo * sizeof *m);
    if (!m) return 0;
    mapa = m; cap = novo;
  }
  memset(&mapa[n], 0, sizeof mapa[n]);
  snprintf(mapa[n].id, sizeof mapa[n].id, "%s", id);
  mapa[n].temp = (short)temporada;
  mapa[n].ep = (short)episodio;
  mapa[n].visto = visto ? 1 : 0;
  n++;
  revisao++;
  return 1;
}

// THE JUDGE OF THE UNMARKINGS (vistonao.c), injected by app.c. Pointers and not an include:
// this file gets pulled into a dozen tests on its own, and the judge needs the profile, session
// and disk. With no judge connected nothing is blocked - the behavior from before. ALWAYS called
// OUTSIDE the map lock: they have their own lock and write to disk, and the drawing reads the
// map on every frame.
static int  (*lapBarra)(const char *imdb, int temporada, int episodio, long long remotoMs);
static void (*lapGesto)(const char *imdb, const VistoPar *pares, int n, int visto);

void vistoep_lapides(int (*barra)(const char *, int, int, long long),
                     void (*gesto)(const char *, const VistoPar *, int, int)) {
  lapBarra = barra;
  lapGesto = gesto;
}

void vistoep_definir(const char *imdb, int temporada, int episodio, int visto) {
  pthread_mutex_lock(&trava);
  definir(imdb, temporada, episodio, visto);
  pthread_mutex_unlock(&trava);
  // MARKING HERE IS THE PERSON (the player, on finishing the episode): watching again undoes the
  // unmarking. The 0 here does not create one - whoever unmarks is the screen's gesture
  // (vistoep_aplicar / vistoep_marcar_lote), and a network reader does not go through this
  // function (vistoep_fonte).
  if (visto && lapGesto && episodio >= 1 && episodio <= SHRT_MAX &&
      temporada >= 0 && temporada <= SHRT_MAX) {
    VistoPar par;
    par.temporada = (short)temporada;
    par.episodio = (short)episodio;
    lapGesto(imdb, &par, 1, 1);
  }
}

static int estado(const char *imdb, int temporada, int episodio) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0]) return -1;
  i = achar(id, temporada, episodio);
  return i < 0 ? -1 : (int)mapa[i].visto;
}
int vistoep_estado(const char *imdb, int temporada, int episodio) {
  int r;
  pthread_mutex_lock(&trava);
  r = estado(imdb, temporada, episodio);
  pthread_mutex_unlock(&trava);
  return r;
}

// ------------------------------------------------------------------ fontes

int vistoep_fonte(const char *imdb, int temporada, int episodio, int visto,
                  long long remotoMs, VistoFonte *c) {
  int ok, juiz = 0;
  // Both remote states must respect persisted gestures, including restored marks.
  if (contapend_estado)
    visto = contapend_estado(imdb, "series", temporada, episodio, remotoMs, visto);
  if (visto && lapBarra) juiz = lapBarra(imdb, temporada, episodio, remotoMs);
  if (juiz > 0) visto = 0;
  pthread_mutex_lock(&trava);
  ok = definir(imdb, temporada, episodio, visto);
  pthread_mutex_unlock(&trava);
  if (!c) return ok;
  if (juiz > 0) {
    if (c->bloqueados < VE_FONTE_PARES) {
      c->par[c->bloqueados].temporada = (short)temporada;
      c->par[c->bloqueados].episodio = (short)episodio;
    }
    c->bloqueados++;
  } else if (ok && visto) {
    c->vistos++;
    if (juiz < 0) c->venceu++;
  }
  return ok;
}

int vistoep_fonte_se_sessao(const char *imdb, int temporada, int episodio,
                          int visto, long long remotoMs, VistoFonte *c,
                          uint64_t sessao) {
  int ok;
  if (!nv_perfil_sessao_travar(sessao)) return 0;
  ok = vistoep_fonte(imdb, temporada, episodio, visto, remotoMs, c);
  nv_perfil_sessao_destravar();
  return ok;
}

void vistoep_fonte_log(const char *imdb, const char *fonte, const VistoFonte *c) {
  char quais[VE_FONTE_PARES * 10 + 8];
  size_t u = 0;
  int i, k;
  if (!imdb || !fonte || !c) return;
  quais[0] = 0;
  k = c->bloqueados < VE_FONTE_PARES ? c->bloqueados : VE_FONTE_PARES;
  for (i = 0; i < k && u + 12 < sizeof quais; i++)
    u += (size_t)snprintf(quais + u, sizeof quais - u, "%sT%dE%d", i ? " " : ": ",
                          c->par[i].temporada, c->par[i].episodio);
  if (c->bloqueados > k && u + 5 < sizeof quais) snprintf(quais + u, sizeof quais - u, " ...");
  if (c->vistos)
    printf("[visto] marcado por %s-importacao pos=0 dur=0 assistido=0s id=%s n=%d (sem reproducao local)\n",
           fonte, imdb, c->vistos);
  printf("[vistoep] %s: %s +%d (bloqueados %d%s; remoto mais novo %d)\n", imdb, fonte,
         c->vistos, c->bloqueados, quais, c->venceu);
  fflush(stdout);
}

int vistoep_contar(const char *imdb) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) if (mapa[i].visto && !strcmp(mapa[i].id, id)) k++;
  pthread_mutex_unlock(&trava);
  return k;
}

int vistoep_total(const char *imdb) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) if (!strcmp(mapa[i].id, id)) k++;
  pthread_mutex_unlock(&trava);
  return k;
}

int vistoep_conhecido(const char *imdb) {
  char id[16];
  int i;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) if (!strcmp(mapa[i].id, id)) break;
  i = i < n;
  pthread_mutex_unlock(&trava);
  return i;
}

int vistoep_marcar_lote(const char *imdb, const VistoPar *pares, int qtd, int visto) {
  int i, mudou = 0;
  if (!pares) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < qtd; i++) {
    if (estado(imdb, pares[i].temporada, pares[i].episodio) == (visto ? 1 : 0))
      continue;
    mudou += definir(imdb, pares[i].temporada, pares[i].episodio, visto);
  }
  pthread_mutex_unlock(&trava);
  // The WHOLE BATCH, and not just what changed state: the gesture speaks for all of them (see
  // vistoep_aplicar).
  if (lapGesto && qtd > 0) lapGesto(imdb, pares, qtd, visto);
  return mudou;
}

int vistoep_ajustar_vistos(int baseTrakt, int contarBase, int contarAgora, int exibidos) {
  int v = baseTrakt + (contarAgora - contarBase);
  if (v > exibidos) v = exibidos;
  return v < 0 ? 0 : v;
}

int vistoep_primeiro_nao_visto(const char *imdb, int *temporada, int *episodio) {
  char id[16];
  int i, bt = 0, be = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) {
    if (mapa[i].visto || mapa[i].temp < 1 || strcmp(mapa[i].id, id)) continue;
    if (!bt || mapa[i].temp < bt || (mapa[i].temp == bt && mapa[i].ep < be)) {
      bt = mapa[i].temp; be = mapa[i].ep;
    }
  }
  pthread_mutex_unlock(&trava);
  if (!bt) return 0;
  if (temporada) *temporada = bt;
  if (episodio) *episodio = be;
  return 1;
}

int vistoep_aplicar(const char *imdb, const VistoPar *lote, int n, int visto,
                    VistoPar *envio, int *ja) {
  int i, k = 0;
  if (ja) *ja = 0;
  if (!lote || !envio || n < 1) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) {
    if (estado(imdb, lote[i].temporada, lote[i].episodio) == (visto ? 1 : 0)) {
      if (ja) (*ja)++;
      continue;
    }
    if (definir(imdb, lote[i].temporada, lote[i].episodio, visto)) envio[k++] = lote[i];
  }
  pthread_mutex_unlock(&trava);
  // THE GESTURE GOES TO THE JUDGE WITH THE WHOLE BATCH, and not just with `envio`. An episode that
  // was already 0 here (Trakt does not have it) may be "seen" in another source that this map did
  // not read; "unmark the season" speaks for all of them. Marking releases the unmarking of all of
  // them for the same reason.
  if (lapGesto) lapGesto(imdb, lote, n, visto);
  return k;
}

// THE GESTURE ON THE WHOLE TITLE ("mark/unmark the series", visto.c). It does not change the map's
// state - that keeps coming from the next read, as before -, it only tells the judge: marking the
// series RELEASES every unmarking of it (otherwise an episode unmarked yesterday would be left out
// of "marked everything"); unmarking the series keeps the unmarking of each episode the map has as
// seen (otherwise a source that does not apply it brings the whole series back).
void vistoep_titulo_gesto(const char *imdb, int visto) {
  char id[16];
  VistoPar *pares;
  int i, k = 0;
  if (!lapGesto) return;
  base(imdb, id, sizeof id);
  if (!id[0]) return;
  if (visto) { lapGesto(id, NULL, 0, 1); return; }
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) if (mapa[i].visto && !strcmp(mapa[i].id, id)) k++;
  pares = k ? (VistoPar *)malloc(sizeof *pares * (size_t)k) : NULL;
  k = 0;
  if (pares)
    for (i = 0; i < n; i++)
      if (mapa[i].visto && !strcmp(mapa[i].id, id)) {
        pares[k].temporada = mapa[i].temp;
        pares[k].episodio = mapa[i].ep;
        k++;
      }
  pthread_mutex_unlock(&trava);
  if (pares && k) lapGesto(id, pares, k, 0);
  free(pares);
}

// EPISODE ORDER IS (season, number), in this order - not the number alone. Season 0 of the specials
// comes BEFORE season 1, which is where Trakt also puts it; marking "up to here" at episode 3 of
// season 2 must not drag season 3 along just because its number is smaller.
static int antesOuIgual(int t, int e, int tAlvo, int eAlvo) {
  if (t != tAlvo) return t < tAlvo;
  return e <= eAlvo;
}

static int intervalo(const char *imdb, int temporada, int episodio, int frente,
                     int agT, int agE, VistoPar *saida, int max) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  // `saida` NULL IS COUNT MODE, and `max` is ignored in it. The screen needs the NUMBER before
  // deciding whether the action fits ("Ate aqui (7 episodios)"), and without this it would have to
  // allocate a vector just to find the size - or, worse, pass max=0 and always get 0, which was the
  // first mistake here.
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) {
    if (strcmp(mapa[i].id, id)) continue;
    int t = mapa[i].temp, e = mapa[i].ep;
    if (frente ? !antesOuIgual(temporada, episodio, t, e)
               : !antesOuIgual(t, e, temporada, episodio)) continue;
    if (agT > 0 && agE > 0 && antesOuIgual(agT, agE, t, e)) continue;
    if (saida) {
      if (k >= max) break;
      saida[k].temporada = mapa[i].temp;
      saida[k].episodio = mapa[i].ep;
    }
    k++;
  }
  pthread_mutex_unlock(&trava);
  return k;
}

int vistoep_ate_aqui(const char *imdb, int temporada, int episodio,
                     VistoPar *saida, int max) {
  return intervalo(imdb, temporada, episodio, 0, 0, 0, saida, max);
}

int vistoep_temporada(const char *imdb, int temporada, VistoPar *saida, int max) {
  char id[16];
  int i, k = 0;
  base(imdb, id, sizeof id);
  if (!id[0]) return 0;
  pthread_mutex_lock(&trava);
  for (i = 0; i < n; i++) {                 // saida nula = contagem, ver acima
    if (mapa[i].temp != temporada || strcmp(mapa[i].id, id)) continue;
    if (saida) {
      if (k >= max) break;
      saida[k].temporada = mapa[i].temp;
      saida[k].episodio = mapa[i].ep;
    }
    k++;
  }
  pthread_mutex_unlock(&trava);
  return k;
}

int vistoep_lote(const char *imdb, int modo, int temporada, int episodio,
                 const VistoPar *cat, int nCat, int agT, int agE,
                 VistoPar *saida, int max) {
  static VistoPar buf[VE_LOTE];
  int k, i, j;
  if (saida && max < 1) return 0;
  if (modo == VE_LOTE_DAQUI)
    k = intervalo(imdb, temporada, episodio, 1, agT, agE, buf, VE_LOTE);
  else
    k = modo == VE_LOTE_ATE ? vistoep_ate_aqui(imdb, temporada, episodio, buf, VE_LOTE)
                           : vistoep_temporada(imdb, temporada, buf, VE_LOTE);
  for (i = 0; cat && i < nCat && k < VE_LOTE; i++) {
    int t = cat[i].temporada, e = cat[i].episodio, dentro;
    if (e < 1) continue;
    // Did not air: from (agT, agE), the agenda's next episode.
    if (agT > 0 && agE > 0 && (t != agT ? t > agT : e >= agE)) continue;
    dentro = modo == VE_LOTE_DAQUI ? t >= 0 && antesOuIgual(temporada, episodio, t, e)
           : modo == VE_LOTE_ATE ? t > 0 && antesOuIgual(t, e, temporada, episodio)
                                : t == temporada;
    if (!dentro) continue;
    for (j = 0; j < k; j++) if (buf[j].temporada == t && buf[j].episodio == e) break;
    if (j < k) continue;
    buf[k].temporada = (short)t;
    buf[k].episodio = (short)e;
    k++;
  }
  if (saida) {
    if (k > max) k = max;
    memcpy(saida, buf, sizeof(VistoPar) * (size_t)(k > 0 ? k : 0));
  }
  return k;
}

int vistoep_n(void) {
  int r;
  pthread_mutex_lock(&trava); r = n; pthread_mutex_unlock(&trava);
  return r;
}
unsigned vistoep_revisao(void) {
  unsigned r;
  pthread_mutex_lock(&trava); r = revisao; pthread_mutex_unlock(&trava);
  return r;
}

void vistoep_esquecer(void) {
  pthread_mutex_lock(&trava);
  free(mapa); mapa = NULL; n = 0; cap = 0; avisouTeto = 0;
  revisao++;
  pthread_mutex_unlock(&trava);
}

// ------------------------------------------------------------------- Trakt

// /shows/<id>/progress/watched:
//   { aired, completed, seasons: [ { number, aired, completed,
//       episodes: [ { number, completed, last_watched_at } ] } ] }
//
// HERE `completed` IS EXPLICIT, and that is why this reader writes 0 TOO. That is the difference
// from a map built from "what was watched": there the absence of an episode proves nothing, here
// the response enumerates the whole series and says yes or no for each line. After this reading,
// vistoep_estado only returns -1 for a series that was never queried - and the screen can trust the 0.
int vistoep_ler_progresso(const char *imdb, const char *json) {
  const char *temps;
  const char *fim;
  VistoFonte conta;
  int total = 0;
  if (!imdb || !imdb[0] || !json) return -1;
  memset(&conta, 0, sizeof conta);
  fim = json + strlen(json);
  temps = js_array(json, fim, "seasons");
  if (!temps) { printf("[vistoep] %s: resposta sem \"seasons\"\n", imdb); fflush(stdout); return -1; }
  for (; temps && *temps == '{'; temps = js_prox(js_fim(temps))) {
    const char *ft = js_fim(temps), *eps;
    double temporada;
    int nt;
    if (!ft || ft > fim || ft[-1] != '}') return -1;
    temporada = js_num(temps, ft, "number", -1.0);
    if (!isfinite(temporada) || temporada < 0 || temporada > SHRT_MAX) continue;
    nt = (int)temporada;
    if (temporada != nt) continue;
    eps = js_array(temps, ft, "episodes");
    for (; eps && *eps == '{'; eps = js_prox(js_fim(eps))) {
      const char *fe = js_fim(eps);
      double episodio;
      char concluido[16], quando[40];
      int ne, feito;
      if (!fe || fe > ft || fe[-1] != '}') return -1;
      episodio = js_num(eps, fe, "number", -1.0);
      if (!isfinite(episodio) || episodio < 1 || episodio > SHRT_MAX) continue;
      ne = (int)episodio;
      if (episodio != ne) continue;
      // Only the explicit true/false assertion sets the state. Searching for "true" near the key read
      // strings as bool and failed with spaces.
      if (!js_bruto(eps, fe, "completed", concluido, sizeof concluido)) continue;
      if (!strcmp(concluido, "true")) feito = 1;
      else if (!strcmp(concluido, "false")) feito = 0;
      else continue;
      // WHEN Trakt says it was watched: this is what lets a real watch, made on another device AFTER the
      // person unmarked it here, win.
      quando[0] = 0;
      if (feito) js_texto(eps, fe, "last_watched_at", quando, sizeof quando);
      total += vistoep_fonte(imdb, nt, ne, feito, quando[0] ? js_ms_iso(quando) : 0, &conta);
      if (fe >= ft) break;
    }
    if (ft >= fim) break;
  }
  printf("[vistoep] %s: %d episodios no mapa (%d vistos)\n",
         imdb, total, vistoep_contar(imdb));
  vistoep_fonte_log(imdb, "trakt", &conta);
  return total;
}
