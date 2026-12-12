// Series audience. See serieaud.h for WHAT each panel says; here is HOW it is
// obtained and what it costs.
//
// --- THE NETWORK BUDGET, stated in full -------------------------------------
//
// This is a TV, not a browser. The cost of a panel that requests /stats per episode
// is the part that could break the whole page, so it is written down here and not
// hidden in the code:
//
//   WHEN: only in serieaud_abrir(), which the detail page calls when the person
//     ENTERS the section. Opening a series' page triggers nothing. Most visits
//     never scroll this far, and those pay ZERO.
//
//   HOW MUCH: 1 request to /shows/<id>/stats (the series' revisit index) +
//     1 request per episode, UP TO SA_EP_MAX (24). A 10-episode season:
//     11 requests. An anime season with 26: 25 requests, and the 26th episode has
//     no data and the chart SAYS so, instead of pretending the season ends at 24
//     (see `truncada`).
//
//   IN WHAT ORDER: E1 FIRST, always, then in episode order. This is not arbitrary:
//     E1 is the DENOMINATOR of retention, so without it no point of the other two
//     panels can be drawn; and episode order is exactly the left-to-right order on
//     the chart, so what arrives first is what the eye looks for first. Each
//     response is published as it arrives, under the lock: the curve GROWS on
//     screen instead of appearing whole at the end.
//
//   WHERE: on its own thread (pthread), never in the drawing loop. rede_baixar_com
//     blocks.
//
//   UNTIL WHEN: serieaud_fechar() raises `abandonar`, checked BEFORE each request.
//     Leaving the page in the middle of a 24-episode season stops at the next
//     episode boundary, instead of spending the remaining 20 trips on a screen
//     nobody is looking at.
//
//   AND ON THE SECOND VISIT: zero. The result goes to disk in
//     `serieaud-<imdb>-t<N>.txt` (~40 bytes per episode, ~1 KB per season), and a
//     cached season is read without touching the network. The file is valid for
//     SA_VALIDADE_DIAS; after that the season is fetched again, because watchers of
//     a new series still climb fast.
//
// --- MEMORY ------------------------------------------------------------------
//
// STATIC vectors of fixed size (SA_EP_MAX), like the rest of this codebase. The
// Tizen target is a 256 MiB WebAssembly heap that has overflowed before
// (TIZEN-MEMORIA.md); a chart panel is no place for a malloc per episode. The only
// dynamic block is the response body, which rede.c returns and this file frees in
// the same function.
//
// --- DRAWING -----------------------------------------------------------------
//
// Only gfx_* and text. No texture: the image budget (NV_TEX_ORCAMENTO_MB = 96) is
// already close to its ceiling on the reporter's TV, and a rasterized chart in a
// texture would be one more large screen art competing for the same space to draw
// something that is pure geometry.
#include "serieaud.h"
#include "trakt.h"
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "text.h"
#include "layout.h"
#include "idioma.h"
#include "ajustes.h"
#include "textogate.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#define SA_VALIDADE_DIAS 14
#define SA_ARQ_V "# nuvio serieaud v1"

// --- ESTADO ------------------------------------------------------------------

typedef struct {
  int  ep;          // numero do episodio
  int  nota;        // decimos, 0 = sem nota
  int  tem;         // 1 quando o /stats respondeu
  long watchers;
  long plays;
  int  comentarios;
  int  votos;
} SaEp;

static SaEp eps[SA_EP_MAX];
static int  nEps;
static int  temporadaAtual;
static char imdbAtual[24];
static long playsSerie = -1, watchersSerie = -1;
static int  selecionado;
// 1 when the season has MORE episodes than the request cap. The panel's footer says
// so; without the mark, a 26-episode season would look like it has 24.
static int  truncada;

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static char imdbPedido[24], imdbEmCurso[24];
static int  tempPedida, tempEmCurso;
static int  fioVivo, abandonar;
static pthread_t fio;

// --- UTIL --------------------------------------------------------------------

// "tt1234567:2:4" -> "tt1234567". A lista de episodios usa a chave composta, e
// o Trakt nao resolve ela.
static void soImdb(char *dst, unsigned tam, const char *s) {
  unsigned k = 0;
  if (!s) { if (tam) dst[0] = 0; return; }
  while (s[k] && s[k] != ':' && k + 1 < tam) { dst[k] = s[k]; k++; }
  dst[k] = 0;
}

static void nomeArquivo(char *dst, unsigned tam, const char *imdb, int temp) {
  char limpo[24];
  unsigned k = 0, j = 0;
  // Alphanumeric only in the name: the imdb comes from outside, and a '/' there would
  // write into another folder.
  while (imdb[k] && j + 1 < sizeof limpo) {
    char c = imdb[k++];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
      limpo[j++] = c;
  }
  limpo[j] = 0;
  snprintf(dst, tam, "serieaud-%s-t%d.txt", limpo, temp);
}

// --- CACHE EM DISCO ----------------------------------------------------------

static void gravarCache(void) {
  char nome[80];
  char buf[SA_EP_MAX * 48 + 160];
  size_t k = 0;
  int i;
  if (!imdbAtual[0]) return;
  nomeArquivo(nome, sizeof nome, imdbAtual, temporadaAtual);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\n", SA_ARQ_V);
  k += (size_t)snprintf(buf + k, sizeof buf - k, "%s\t%d\t%lld\t%ld\t%ld\n",
                        imdbAtual, temporadaAtual, (long long)time(NULL),
                        playsSerie, watchersSerie);
  for (i = 0; i < nEps && k + 1 < sizeof buf; i++) {
    if (!eps[i].tem) continue;
    k += (size_t)snprintf(buf + k, sizeof buf - k, "%d\t%ld\t%ld\t%d\t%d\n",
                          eps[i].ep, eps[i].watchers, eps[i].plays,
                          eps[i].comentarios, eps[i].votos);
  }
  // LIGHT, not dados_gravar: this is content that can be RE-OBTAINED (dados.h). Losing
  // the cache costs one season of requests; paying a synchronous IndexedDB flush
  // because of it, on the TV, costs a stutter on screen.
  dados_gravar_leve(nome, buf);
}

// Fills what is already in `eps` from the CONTENT of the file (which the caller read
// from disk). Returns how many episodes were filled; 0 when the cache is not valid.
//
// THE DISK READ IS LEFT OUT ON PURPOSE. It is done before, WITHOUT the module lock:
// `dados_ler` takes the file system lock (on the Tizen target it is not optional,
// see dados.h), and holding the lock from here during an I/O would make the DRAWING
// LOOP stop at serieaud_carregando() on the next frame, waiting for a file. Once
// per opened section is little, but it is a screen stutter for a reason that does
// not need to exist.
static int aplicarCache(char *b, const char *imdb, int temp) {
  char *p;
  char imdbArq[24];
  int tempArq = 0, achados = 0;
  long long quando = 0;
  if (!b) return 0;
  if (strncmp(b, SA_ARQ_V, strlen(SA_ARQ_V))) return 0;
  p = strchr(b, '\n');
  if (!p) return 0;
  p++;
  { long pl = -1, wt = -1;
    imdbArq[0] = 0;
    if (sscanf(p, "%23[^\t]\t%d\t%lld\t%ld\t%ld", imdbArq, &tempArq, &quando,
               &pl, &wt) < 3) return 0;
    // Checks the identity: a file from ANOTHER series in this one's place would be a
    // chart with the right look and another work's numbers.
    if (strcmp(imdbArq, imdb) || tempArq != temp) return 0;
    if ((long long)time(NULL) - quando > (long long)SA_VALIDADE_DIAS * 86400)
      return 0;
    playsSerie = pl; watchersSerie = wt;
  }
  p = strchr(p, '\n');
  while (p) {
    int ep = 0, com = 0, vot = 0, i;
    long wt = 0, pl = 0;
    p++;
    if (!*p) break;
    if (sscanf(p, "%d\t%ld\t%ld\t%d\t%d", &ep, &wt, &pl, &com, &vot) == 5) {
      for (i = 0; i < nEps; i++) if (eps[i].ep == ep) {
        eps[i].tem = 1; eps[i].watchers = wt; eps[i].plays = pl;
        eps[i].comentarios = com; eps[i].votos = vot;
        achados++;
        break;
      }
    }
    p = strchr(p, '\n');
  }
  return achados;
}

// --- READING A /stats ----------------------------------------------------------
//
// The body is shallow and known:
//   {"watchers":387823,"plays":460619,"collectors":621573,
//    "comments":29,"lists":867,"votes":4935}
// `collectors` and `lists` are deliberately ignored: a collector is someone who has
// the file, not someone who watched it, and using it as audience would be exactly
// the kind of generous label this module exists to avoid.
static int lerStats(const char *corpo, SaEp *d) {
  double w;
  if (!corpo) return 0;
  w = js_num(corpo, NULL, "watchers", -1.0);
  if (w < 0.0) return 0;
  d->watchers    = (long)w;
  d->plays       = (long)js_num(corpo, NULL, "plays", 0.0);
  d->comentarios = (int)js_num(corpo, NULL, "comments", 0.0);
  d->votos       = (int)js_num(corpo, NULL, "votes", 0.0);
  d->tem         = 1;
  return 1;
}

// --- O FIO -------------------------------------------------------------------

// Ends the thread and, if the person changed season WHILE it was running, starts the
// new request right away.
//
// WITHOUT THIS THE NEXT SCREEN STAYS EMPTY FOREVER. The search loop notices that
// `imdbPedido` changed and exits, which is right, but serieaud_abrir only creates a
// thread when `fioVivo` is 0, and at that moment it was still 1: the new request is
// never started. It is the same defect that extras.c had and documents in
// finalizarBusca().
static void *buscar(void *arg);
static void finalizar(const char *imdb, int temp) {
  int continuar = 0;
  pthread_mutex_lock(&trava);
  if (strcmp(imdbPedido, imdb) || tempPedida != temp) {
    snprintf(imdbEmCurso, sizeof imdbEmCurso, "%s", imdbPedido);
    tempEmCurso = tempPedida;
    abandonar = 0;
    continuar = 1;
  } else {
    fioVivo = 0;
  }
  pthread_mutex_unlock(&trava);
  if (continuar) {
    if (pthread_create(&fio, NULL, buscar, NULL) != 0) {
      pthread_mutex_lock(&trava); fioVivo = 0; pthread_mutex_unlock(&trava);
    } else pthread_detach(fio);
  }
}

static int deveParar(void) {
  int p;
  pthread_mutex_lock(&trava);
  p = abandonar;
  pthread_mutex_unlock(&trava);
  return p;
}

static void *buscar(void *arg) {
  const char *cab[4];
  char aut[200], chave[140], url[220], imdb[24];
  int temp, i;
  (void)arg;

  pthread_mutex_lock(&trava);
  snprintf(imdb, sizeof imdb, "%s", imdbEmCurso);
  temp = tempEmCurso;
  pthread_mutex_unlock(&trava);

  // 1. THE CACHE FIRST. A season already seen spends no request at all.
  //
  // PARTIAL COVERAGE DOES NOT END THE SEARCH. If the previous visit was interrupted
  // (the person left in the middle) or some /stats failed, the file has ONLY part of
  // the season. Stopping here would leave permanent holes for SA_VALIDADE_DIAS, looking
  // like "these episodes have no data" when what happened was a network drop. So what
  // already arrived is used (the curve appears right away), and the loop below SKIPS
  // what is already in hand.
  { int achados;
    char nomeC[80], *bruto;
    nomeArquivo(nomeC, sizeof nomeC, imdb, temp);
    bruto = dados_ler(nomeC);            /* I/O OUTSIDE the module lock */
    pthread_mutex_lock(&trava);
    achados = aplicarCache(bruto, imdb, temp);
    pthread_mutex_unlock(&trava);
    free(bruto);
    if (achados >= nEps && achados > 0) {
      printf("[serieaud] %s T%d: %d episodios do cache, 0 pedidos\n",
             imdb, temp, achados);
      fflush(stdout);
      finalizar(imdb, temp);
      return NULL;
    }
    if (achados > 0) {
      printf("[serieaud] %s T%d: %d de %d episodios do cache; buscando o resto\n",
             imdb, temp, achados, nEps);
      fflush(stdout);
    } }

  // 2. CREDENTIAL. MEASURED on 16/09/2026 against the api: /stats answers with ONLY
  // `trakt-api-key` + `trakt-api-version`, with no Authorization. Both /stats here and
  // the `seasons?extended=episodes,full` that gives the ratings return 200 without a
  // token, and 403 with no key at all.
  //
  // THE PREVIOUS NOTE HERE SAID the section depended on a linked Trakt account, because
  // the only path to the app key was trakt_cabecalhos(), which requires a token. That
  // is no longer true: trakt_cabecalhos_publicos() opens the package key by itself, and
  // extras.c now requests the per-episode ratings through the same path. So nothing in
  // these three panels needs an account anymore. With a token the full header still
  // applies: someone who is logged in has no reason to request anonymously.
  if (!trakt_cabecalhos(cab, aut, sizeof aut, chave, sizeof chave) &&
      !trakt_cabecalhos_publicos(cab, chave, sizeof chave)) {
    printf("[serieaud] sem chave do Trakt; a secao fica vazia\n");
    fflush(stdout);
    finalizar(imdb, temp);
    return NULL;
  }

  // 3. THE WHOLE SERIES: one request, for the revisit index in the footer. It is not
  // skipped when the cache has already brought the number.
  if (!deveParar() && watchersSerie <= 0) {
    char *corpo;
    snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/stats", imdb);
    corpo = rede_baixar_com(url, 15, cab);
    if (corpo) {
      long pl = (long)js_num(corpo, NULL, "plays", -1.0);
      long wt = (long)js_num(corpo, NULL, "watchers", -1.0);
      free(corpo);
      pthread_mutex_lock(&trava);
      if (!strcmp(imdb, imdbPedido) && temp == tempPedida) {
        playsSerie = pl; watchersSerie = wt;
      }
      pthread_mutex_unlock(&trava);
    }
  }

  // 4. EPISODE BY EPISODE, in the order the chart draws them.
  for (i = 0; i < nEps; i++) {
    char *corpo;
    SaEp d;
    int ep;
    if (deveParar()) break;
    pthread_mutex_lock(&trava);
    /* Already came from the cache: nothing to request. */
    ep = eps[i].tem ? -1 : eps[i].ep;
    // Another title was opened while this one was running: the result no longer belongs
    // to the screen that is up now.
    if (strcmp(imdb, imdbPedido) || temp != tempPedida) ep = -2;
    pthread_mutex_unlock(&trava);
    if (ep == -2) break;      /* switched title: the result is no longer useful */
    if (ep < 0) continue;     /* this episode was already in the cache */
    memset(&d, 0, sizeof d);
    snprintf(url, sizeof url,
             "https://api.trakt.tv/shows/%s/seasons/%d/episodes/%d/stats",
             imdb, temp, ep);
    corpo = rede_baixar_com(url, 12, cab);
    if (corpo) { lerStats(corpo, &d); free(corpo); }
    pthread_mutex_lock(&trava);
    // Publishes AS SOON AS it arrives: the curve grows on screen instead of appearing all at once.
    if (!strcmp(imdb, imdbPedido) && temp == tempPedida && i < nEps && d.tem) {
      eps[i].tem = 1;
      eps[i].watchers = d.watchers;
      eps[i].plays = d.plays;
      eps[i].comentarios = d.comentarios;
      eps[i].votos = d.votos;
    }
    pthread_mutex_unlock(&trava);
  }

  // 5. WRITES WHAT IT MANAGED TO GET. Even an interrupted season is worth caching: on the
  // next visit, the episodes that already arrived are not requested again.
  pthread_mutex_lock(&trava);
  if (!strcmp(imdb, imdbPedido) && temp == tempPedida) gravarCache();
  pthread_mutex_unlock(&trava);
  finalizar(imdb, temp);
  return NULL;
}

// --- API ---------------------------------------------------------------------

void serieaud_abrir(const char *imdb, int temporada, const int *epNum,
                    const int *notaDecimos, int n) {
  char id[24];
  int i, precisa = 0;
  soImdb(id, sizeof id, imdb);
  if (!id[0] || n <= 0) return;

  pthread_mutex_lock(&trava);
  if (!strcmp(id, imdbAtual) && temporada == temporadaAtual) {
    // Same season: does not redo anything (neither the request nor the selection).
    pthread_mutex_unlock(&trava);
    return;
  }
  truncada = n > SA_EP_MAX;
  if (n > SA_EP_MAX) n = SA_EP_MAX;
  memset(eps, 0, sizeof eps);
  for (i = 0; i < n; i++) {
    eps[i].ep   = epNum ? epNum[i] : i + 1;
    eps[i].nota = notaDecimos ? notaDecimos[i] : 0;
  }
  nEps = n;
  selecionado = 0;
  playsSerie = watchersSerie = -1;
  snprintf(imdbAtual, sizeof imdbAtual, "%s", id);
  temporadaAtual = temporada;
  snprintf(imdbPedido, sizeof imdbPedido, "%s", id);
  tempPedida = temporada;
  abandonar = 0;
  if (!fioVivo) {
    snprintf(imdbEmCurso, sizeof imdbEmCurso, "%s", id);
    tempEmCurso = temporada;
    fioVivo = 1;
    precisa = 1;
  }
  pthread_mutex_unlock(&trava);

  if (precisa) {
    if (pthread_create(&fio, NULL, buscar, NULL) != 0) {
      pthread_mutex_lock(&trava); fioVivo = 0; pthread_mutex_unlock(&trava);
    } else pthread_detach(fio);
  }
}

void serieaud_fechar(void) {
  pthread_mutex_lock(&trava);
  abandonar = 1;
  pthread_mutex_unlock(&trava);
}

int serieaud_carregando(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = fioVivo;
  pthread_mutex_unlock(&trava);
  return v;
}

int serieaud_pronto(void) {
  int v;
  pthread_mutex_lock(&trava);
  v = nEps > 0 && eps[0].tem && eps[0].watchers > 0;
  pthread_mutex_unlock(&trava);
  return v;
}

int  serieaud_n(void)          { return nEps; }
int  serieaud_temporada(void)  { return temporadaAtual; }
static int dentro(int i) { return i >= 0 && i < nEps; }
int  serieaud_ep(int i)        { return dentro(i) ? eps[i].ep : 0; }
int  serieaud_nota(int i)      { return dentro(i) ? eps[i].nota : 0; }
int  serieaud_tem_stats(int i) { return dentro(i) ? eps[i].tem : 0; }
long serieaud_watchers(int i)  { return dentro(i) ? eps[i].watchers : 0; }
long serieaud_plays(int i)     { return dentro(i) ? eps[i].plays : 0; }
int  serieaud_comentarios(int i){ return dentro(i) ? eps[i].comentarios : 0; }
int  serieaud_votos(int i)     { return dentro(i) ? eps[i].votos : 0; }

int serieaud_retencao(int i) {
  if (!dentro(i) || !eps[i].tem) return -1;
  if (!eps[0].tem || eps[0].watchers <= 0) return -1;
  // NO CAP AT 1000. See the note in serieaud.h: E2 with more watchers than E1 is a real
  // case, and it is exactly what is worth looking at.
  return (int)((eps[i].watchers * 1000 + eps[0].watchers / 2) / eps[0].watchers);
}

int serieaud_rever(int i) {
  if (!dentro(i) || !eps[i].tem || eps[i].watchers <= 0) return -1;
  return (int)((eps[i].plays * 100 + eps[i].watchers / 2) / eps[i].watchers);
}

int serieaud_rever_serie(void) {
  if (playsSerie < 0 || watchersSerie <= 0) return -1;
  return (int)((playsSerie * 100 + watchersSerie / 2) / watchersSerie);
}

int serieaud_nota_media(void) {
  long soma = 0;
  int i, n = 0;
  for (i = 0; i < nEps; i++) if (eps[i].nota > 0) { soma += eps[i].nota; n++; }
  return n ? (int)((soma + n / 2) / n) : 0;
}

int serieaud_melhor(void) {
  int i, m = -1;
  for (i = 0; i < nEps; i++)
    if (eps[i].nota > 0 && (m < 0 || eps[i].nota > eps[m].nota)) m = i;
  return m;
}

int serieaud_pior(void) {
  int i, m = -1;
  for (i = 0; i < nEps; i++)
    if (eps[i].nota > 0 && (m < 0 || eps[i].nota < eps[m].nota)) m = i;
  return m;
}

void serieaud_selecionar(int i) {
  if (i < 0) i = 0;
  if (i >= nEps) i = nEps - 1;
  selecionado = i < 0 ? 0 : i;
}
int serieaud_selecionado(void) { return selecionado; }

// --- CHART PRIMITIVES ----------------------------------------------------------
//
// gfx only draws AXIS-ALIGNED QUADS: there is no rotation in the shader. So a tilted
// polyline is a sequence of vertical rectangles, and all the drawing of these three
// panels comes out of that.
//
// THE DRAWING BUDGET, because it decides the shape. gfx.h records the whole home
// frame at 123 draws and 1.9 ms of CPU, about 0.015 ms per draw. Sampling a curve per
// pixel column would give ~500 draws for it alone, 7.7 ms, and that alone blows a
// 16 ms frame. MEASURED in this codebase before this pass: the screen with arc + radar
// cost 580 draws, almost all of them from the arc (fixed step of 4 px, one rectangle
// per sample).
//
// The answer was not to sample less: sparse sampling brings back the stair steps. It
// was to separate SAMPLING from DRAWING: the curve is evaluated finely (3 px, zero cost
// in GL) and then neighboring samples are MERGED into a single rectangle as long as
// they fit within a band of SA_TOL px. A nearly horizontal stretch becomes one wide
// rectangle; a steep stretch still spends one per step. The retention curve, which is
// nearly straight, drops from hundreds of draws to tens.

// CORNER RADIUS IN PIXELS: this is the trap it hides.
//
// gfx_cor takes the radius as a FRACTION OF THE RECTANGLE'S HEIGHT, not of its shorter
// side. This is in the fragment math (FS_SDF in gfx.c): it normalizes with
// `p = (uv - 0.5) * vec2(w/h, 1.0)`, so the VERTICAL half-extent is always 0.5 and the
// radius in pixels is `raio * h`, whatever the width.
//
// That is why the "px / min(w,h)" idiom does NOT give a constant pixel radius. On a bar
// 34 px wide by 76 tall, 6/34 asks for 0.18 OF THE HEIGHT, which is 13 px; on the short
// bar next to it, the same calculation gives about 6. Same row of bars, two shapes: a
// capsule at one end, nearly square at the other. It is the defect the owner photographed
// in the novidades11.c miniature chart, and panel 3 here had its version (fixed radius
// 0.18 on bars of variable height).
//
// The two caps: 0.5 is the vertical capsule, above it the SDF degenerates; and 0.5*w/h
// keeps a rectangle wider than it is tall from having a square horizontal corner while
// the vertical one is already rounded.
static float raioPx(float w, float h, float px) {
  float t;
  if (h <= 0.0f) return 0.0f;
  t = px / h;
  if (t > 0.5f) t = 0.5f;
  if (w > 0.0f && t > 0.5f * w / h) t = 0.5f * w / h;
  return t;
}

// The straight `linha` that used to exist here is GONE. It was only used as a special
// case for two points of the curve; the monotone Hermite already handles n = 2 (with
// m0 = m1 = the secant, which is exactly the straight line), so keeping both meant
// keeping two paths that had to agree. The gap between segments, the other possible
// use, is now dotted on purpose: see `pontilhada`.

// THE SMOOTH CURVE: why it stopped being Catmull-Rom.
//
// Uniform Catmull-Rom passes exactly through the points, which is why it was used here.
// But it OVERSHOOTS between them: with the breaking-bad season 2 ratings (8.4 at E2, 7.9
// at E3, 7.8 at E4), the spline dips, between E3 and E4, BELOW 7.8, deeper than any
// published rating for the season. This is in the capture /tmp/nuvio-serieaud-bb.bmp of
// this codebase as a wave that the data does not have, and it is exactly what serieaud.h
// forbids: invented metadata. Only invented by spline, which is harder to spot than
// invented by text.
//
// The replacement is MONOTONE CUBIC HERMITE (Fritsch-Carlson, 1980). The same two
// guarantees that held before: it passes through the points and arrives at them with a
// tangent given by the neighbors. One more, which is the one that matters: between two
// episodes the curve NEVER leaves the interval [rating_i, rating_i+1]. Where the data
// rises, it rises; where the data falls, it falls; and where it turns, the tangent is
// zero. The price is a curve that is a little less "drawn" in the valleys, which is the
// right price.
//
// The algorithm: initial slope = average of the neighboring secants; then each pair
// (m_i, m_i+1) is projected inside the circle of radius 3 around the secant. Outside
// that circle is where the overshoot is born.
//
// THE HOLE STAYS A HOLE: the caller passes a CONTIGUOUS RUN of episodes with data. An
// episode without data cuts the run, and the gap between two runs is joined by a DOTTED
// LINE, never by a curve: see `pontilhada`.
#define SA_PASSO 3.0f
#define SA_TOL   1.5f
#define SA_AMOSTRAS 768

// Sample buffer. Static for the same reason as the rest of the file (the Tizen target has
// already overflowed the heap once), and because only the drawing loop uses it, one panel
// at a time.
static float saY[SA_AMOSTRAS];

static void inclinacoes(const float *ys, int n, float *m) {
  float d[SA_EP_MAX];
  int i;
  for (i = 0; i < n - 1; i++) d[i] = ys[i + 1] - ys[i];
  m[0] = d[0];
  m[n - 1] = d[n - 2];
  for (i = 1; i < n - 1; i++) m[i] = (d[i - 1] + d[i]) * 0.5f;
  for (i = 0; i < n - 1; i++) {
    float a, b, s;
    // Zero secant: the segment is flat, and both ends have to be flat too. Without this the
    // curve makes an S between two episodes with the same rating.
    if (d[i] == 0.0f) { m[i] = 0.0f; m[i + 1] = 0.0f; continue; }
    a = m[i] / d[i];
    b = m[i + 1] / d[i];
    if (a < 0.0f) { m[i] = 0.0f; a = 0.0f; }     // extremo local: tangente 0
    if (b < 0.0f) { m[i + 1] = 0.0f; b = 0.0f; }
    s = a * a + b * b;
    if (s > 9.0f) {
      float f = 3.0f / sqrtf(s);
      m[i]     = f * a * d[i];
      m[i + 1] = f * b * d[i];
    }
  }
}

static float hermite(float y0, float y1, float m0, float m1, float t) {
  float t2 = t * t, t3 = t2 * t;
  return (2.0f * t3 - 3.0f * t2 + 1.0f) * y0 + (t3 - 2.0f * t2 + t) * m0 +
         (-2.0f * t3 + 3.0f * t2) * y1 + (t3 - t2) * m1;
}

// Evaluates the curve into saY[]. Returns the number of samples and writes their spacing in
// pixels to *dx. NOTHING is drawn here: sampling is free, drawing is what costs.
static int amostrar(float passoX, const float *ys, int n, float *dx) {
  float m[SA_EP_MAX];
  float largura = passoX * (float)(n - 1);
  int amostras, k;
  if (n < 2 || largura <= 0.0f) return 0;
  amostras = (int)(largura / SA_PASSO) + 1;
  if (amostras < 2) amostras = 2;
  if (amostras > SA_AMOSTRAS) amostras = SA_AMOSTRAS;
  inclinacoes(ys, n, m);
  for (k = 0; k < amostras; k++) {
    float u = (float)k / (float)(amostras - 1) * (float)(n - 1);
    int i = (int)u;
    float t;
    if (i > n - 2) { i = n - 2; t = 1.0f; } else t = u - (float)i;
    saY[k] = hermite(ys[i], ys[i + 1], m[i], m[i + 1], t);
  }
  *dx = largura / (float)(amostras - 1);
  return amostras;
}

// Draws saY[0..n-1] as a stroke, merging neighboring samples as long as they fit within a band
// of SA_TOL px. The `j > i` guarantees that every rectangle advances at least one sample, so a
// vertical stretch does not stall the loop or open a hole: it becomes a tall rectangle, as in
// `linha`.
static void traco(float x0, float dx, int n, float esp,
                  float r, float g, float b, float a) {
  int i = 0;
  if (n < 2) return;
  while (i < n - 1) {
    float lo = saY[i], hi = saY[i];
    int j = i;
    while (j < n - 1) {
      float l = saY[j + 1] < lo ? saY[j + 1] : lo;
      float h = saY[j + 1] > hi ? saY[j + 1] : hi;
      if (j > i && h - l > SA_TOL) break;
      lo = l; hi = h; j++;
    }
    { GfxRect s = { x0 + dx * (float)i, lo - esp * 0.5f,
                    dx * (float)(j - i) + 1.0f, (hi - lo) + esp };
      gfx_cor(s, 0.0f, r, g, b, a); }
    i = j;
  }
}

static void ponto(float x, float y, float d, float r, float g, float b, float a) {
  GfxRect p = { x - d * 0.5f, y - d * 0.5f, d, d };
  gfx_cor(p, 0.5f, r, g, b, a);
}

// DOTTED CONNECTION between two runs of the curve.
//
// The gap between episodes without data was left EMPTY, and in the capture the result did not
// read as "not published": it read as a drawing failure, two loose pieces of curve in the box.
// Dotted is the opposite of that: a deliberate mark, with its own vocabulary (thin, faded,
// round), that anyone reads as "unknown here". And it claims no value at all, because there is
// no continuous stroke at any height: just spaced dots.
//
// The column of the episode without data still gets its own veil in the panel, to say WHICH
// episode is missing, and not only that one is missing.
static void pontilhada(float x0, float y0, float x1, float y1, float d,
                       float r, float g, float b, float a) {
  float dx = x1 - x0, dy = y1 - y0;
  float comp = sqrtf(dx * dx + dy * dy);
  int n = (int)(comp / 20.0f), k;
  if (n < 2) n = 2;
  if (n > 40) n = 40;
  for (k = 1; k < n; k++) {
    float t = (float)k / (float)n;
    ponto(x0 + dx * t, y0 + dy * t, d, r, g, b, a);
  }
}

// Dashed horizontal line: the reference (average, 100%) cannot be read

// Numero grande em forma curta. "388 mil", "24.1 mi".
static void curto(char *dst, unsigned tam, long v) {
  if (v >= 1000000L) { snprintf(dst, tam, i18n("%.1f mi"), v / 1000000.0); idioma_decimal_texto(dst, ajustes_idioma()); }
  else if (v >= 10000L) snprintf(dst, tam, i18n("%ld mil"), (v + 500) / 1000);
  else snprintf(dst, tam, "%ld", v);
}

enum { SA_NOTA, SA_RET, SA_REVER, SA_CONV, SA_NEIXOS };

static const struct { float r, g, b; const char *nome; } EIXO[SA_NEIXOS] = {
  { 0.88f, 0.89f, 0.93f, "Nota" },       // a celula usa a rampa das notas
  { 0.263f, 0.827f, 0.620f, "Retenção" }, // #43d39e
  { 0.941f, 0.541f, 0.294f, "Rever" },    // #f08a4b
  { 0.486f, 0.769f, 1.0f, "Conversa" }    // #7cc4ff
};

// Raw axis value for one episode; -1 when there is no data.
static int eixoBruto(int i, int eixo) {
  switch (eixo) {
    case SA_NOTA:  return eps[i].nota > 0 ? eps[i].nota : -1;
    case SA_RET:   return serieaud_retencao(i);
    case SA_REVER: return serieaud_rever(i);
    case SA_CONV:  return eps[i].tem ? eps[i].comentarios + eps[i].votos : -1;
  }
  return -1;
}


// --- "SEASON NUMBERS" BLOCK (Glass UI 1.8) -------------------------------------
//
// The three charts on one screen, right below the Series ratings (the "Notas e graficos"
// mockup approved by the owner): RETENTION and FINGERPRINT on the left, RATINGS PER EPISODE
// (notasui_mapa_card) on the right. Each card has a number or a sentence that explains it, and
// the focused episode (left/right within the block) is highlighted in all three at once.
//
// The "Arco de qualidade" was taken out as its own panel: the Trakt rating per episode stays in
// the "Nota" row of the fingerprint and in the ratings map.
//
// THE SOURCES HAVE NOT CHANGED: retention = watchers/watchers(E1) from /stats, rewatch =
// plays/watchers, conversation = comments+votes, rating = Trakt rating. A card without data says
// so (or that it is still coming), and never draws an invented number.
#define BL_CAB      104.0f    // titulo + linha de apoio
#define BL_GAP       24.0f
#include "telefoneui.h"
static int blocoEmpilhado(void) { return telefoneui_ativo() && NV_TELA_W < 1500; }
#define BL_ESQ_W    (blocoEmpilhado() ? NV_TELA_W - 192.0f : 884.0f)
#define BL_RET_H    396.0f
#define BL_DIG_H    380.0f
#define BL_PAD       34.0f
#define BL_RAIO      30.0f
#define BL_CEL_H     36.0f
#define BL_CEL_GAP    6.0f

static TextoGate gateBloco;
void serieaud_bloco_reiniciar(void) { textogate_reiniciar(&gateBloco); }
float serieaud_bloco_altura(void) {
  return BL_CAB + BL_RET_H + BL_GAP + BL_DIG_H + (blocoEmpilhado() ? BL_GAP + 480 : 0);
}

// Status sentence for a card without data: three different situations, and saying one in place of
// another makes the section look broken.
static const char *estadoVazio(int aberto) {
  if (!aberto) return "Uma consulta por episódio: carrega quando você desce até aqui";
  return serieaud_carregando() ? "Carregando…" : "Sem dados desta temporada";
}
static void mensagem(float x, float y, float w, const char *s, float a) {
  txt_bloco_corta(TXT_BODY, i18n(s), 150, 153, 162, x, y, w, 34.0f, a, 2);
}

// Area under the curve down to `base`, or only `prof` px below it (prof > 0). On whole pixel columns,
// with no overlap (the double painting used to scratch the veil). Merges samples within a 6 px gap: at
// 5.5% alpha the step is not visible, and the cost drops from ~50 to ~12 rectangles per layer.
// Five such layers (base, 90, 56, 32, 14 px) make the mockup's gradient: gfx has no colored gradient that
// starts opaque at the top.
static void areaSob(float x0, float dx, int n, float base, float prof,
                    float r, float g, float b, float a) {
  int i = 0;
  while (i < n - 1) {
    float lo = saY[i], hi = saY[i], xa, xb, top, bot;
    int j = i;
    while (j < n - 1) {
      float l = saY[j + 1] < lo ? saY[j + 1] : lo;
      float h = saY[j + 1] > hi ? saY[j + 1] : hi;
      if (j > i && h - l > 6.0f) break;
      lo = l; hi = h; j++;
    }
    xa = floorf(x0 + dx * (float)i + 0.5f);
    xb = floorf(x0 + dx * (float)j + 0.5f);
    top = (lo + hi) * 0.5f;     // +-3 px, escondido sob o traco de 4 px
    bot = prof > 0.0f ? top + prof : base;
    if (bot > base) bot = base;
    if (xb > xa && bot > top) gfx_cor((GfxRect){ xa, top, xb - xa, bot - top }, 0.0f, r, g, b, a);
    i = j;
  }
}

#define VERDE_R 0.263f
#define VERDE_G 0.827f
#define VERDE_B 0.620f

static void cardRetencao(GfxRect c, const SaBloco *b, int usar, float a) {
  float px = c.x + BL_PAD, pw = c.w - BL_PAD * 2.0f, py = c.y + 30.0f;
  float gx, gw, top, bot, passo;
  int i, ult = -1, lo = 0x7fffffff, hi = -1, queda = 0, quedaI = -1;
  char txt[160], s1[32], s2[32];
  TxtLinha lt = txt_linha(TXT_G26B, "Retenção", 245, 245, 245, 255);
  notasui_painel(c, BL_RAIO, a);
  txt_desenhar_alpha(lt, px, py, a);
  py += (float)lt.h + 14.0f;
  if (!usar || !serieaud_pronto()) { mensagem(px, py, pw, estadoVazio(b->aberto), a); return; }
  for (i = nEps - 1; i >= 0; i--) if (eps[i].tem) { ult = i; break; }
  curto(s1, sizeof s1, eps[0].watchers);
  if (ult <= 0) {
    snprintf(txt, sizeof txt, i18n("%s pessoas no E%d"), s1, eps[0].ep);
    { TxtLinha l = txt_linha(TXT_BODY, txt, 200, 204, 212, 255);
      txt_desenhar_alpha(l, px, py, a); }
    return;
  }
  // THE HIGHLIGHT NUMBER and the two lines that say where it comes from.
  { TxtLinha big, l1, l2;
    float tx;
    snprintf(txt, sizeof txt, "%d%%", (serieaud_retencao(ult) + 5) / 10);
    big = txt_linha(TXT_AJ_NUM58, txt, 245, 245, 245, 255);
    txt_desenhar_alpha(big, px, py, a);
    tx = px + (float)big.w + 26.0f;
    snprintf(txt, sizeof txt, i18n("de quem marcou o E%d chegou ao E%d"), eps[0].ep, eps[ult].ep);
    l1 = txt_linha_corta(TXT_ILHA_SUB, txt, 200, 204, 212, 255, px + pw - tx);
    curto(s2, sizeof s2, eps[ult].watchers);
    snprintf(txt, sizeof txt, i18n("%s pessoas no E%d  ·  %s no E%d"), s1, eps[0].ep, s2, eps[ult].ep);
    l2 = txt_linha_corta(TXT_ILHA_SUB, txt, 150, 153, 162, 255, px + pw - tx);
    { float yc = py + (float)big.h * 0.5f, hh = (float)(l1.h + l2.h) + 4.0f;
      txt_desenhar_alpha(l1, tx, yc - hh * 0.5f, a);
      txt_desenhar_alpha(l2, tx, yc - hh * 0.5f + (float)l1.h + 4.0f, a); }
    py += (float)big.h + 12.0f; }

  // THE CURVE. Axis from the lowest to the highest retention, with margin: starting at zero flattens the
  // whole season into a straight line (the typical drop is a few points).
  for (i = 0; i < nEps; i++) {
    int v = serieaud_retencao(i);
    if (v < 0) continue;
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  { int folga = (hi - lo) / 8 + 6; lo -= folga; hi += folga; }
  gx = px + 12.0f; gw = pw - 24.0f;
  top = py + 30.0f; bot = c.y + c.h - 30.0f - 30.0f;
  passo = nEps > 1 ? gw / (float)(nEps - 1) : gw;
#define BL_RY(v) (top + (bot - top) * (float)(hi - (v)) / (float)(hi - lo))
  gfx_cor((GfxRect){ gx, bot, gw, 1.0f }, 0.0f, 1, 1, 1, 0.12f * a);
  // The focused episode: a light vertical thread, the same episode as on the other two cards.
  if (dentro(b->sel)) {
    float xs = gx + passo * (float)b->sel;
    gfx_cor((GfxRect){ xs - 1.0f, top - 10.0f, 2.0f, bot - top + 10.0f }, 0.0f, 1, 1, 1, 0.18f * a);
  }
  { float ys[SA_EP_MAX];
    int m = 0, inicio = 0, fimAnt = -1;
    for (i = 0; i <= nEps; i++) {
      int v = i < nEps ? serieaud_retencao(i) : -1;
      if (v >= 0) { if (!m) inicio = i; ys[m++] = BL_RY(v); continue; }
      if (m >= 1) {
        if (fimAnt >= 0)
          pontilhada(gx + passo * (float)fimAnt, BL_RY(serieaud_retencao(fimAnt)),
                     gx + passo * (float)inicio, ys[0], 5.0f, VERDE_R, VERDE_G, VERDE_B, 0.45f * a);
        if (m >= 2) {
          float dx, x0 = gx + passo * (float)inicio;
          int na = amostrar(passo, ys, m, &dx);
          { static const float PROF[5] = { 0.0f, 90.0f, 56.0f, 32.0f, 14.0f };
            int k;
            for (k = 0; k < 5; k++)
              areaSob(x0, dx, na, bot, PROF[k], VERDE_R, VERDE_G, VERDE_B,
                      (k ? 0.055f : 0.06f) * a); }
          traco(x0, dx, na, 4.0f, VERDE_R, VERDE_G, VERDE_B, a);
        }
        fimAnt = inicio + m - 1;
      }
      m = 0;
    } }
  ponto(gx, BL_RY(serieaud_retencao(0)), 12.0f, VERDE_R, VERDE_G, VERDE_B, a);
  ponto(gx + passo * (float)ult, BL_RY(serieaud_retencao(ult)), 12.0f, VERDE_R, VERDE_G, VERDE_B, a);
  if (dentro(b->sel) && serieaud_retencao(b->sel) >= 0)
    ponto(gx + passo * (float)b->sel, BL_RY(serieaud_retencao(b->sel)), 14.0f, 1, 1, 1, a);

  // THE BIGGEST DROP between neighboring episodes with data, annotated. Below 1 pp there is nothing to annotate.
  { int ant = -1;
    for (i = 0; i < nEps; i++) {
      int v = serieaud_retencao(i);
      if (v < 0) { ant = -1; continue; }
      if (ant >= 0 && serieaud_retencao(ant) - v > queda) { queda = serieaud_retencao(ant) - v; quedaI = i; }
      ant = i;
    } }
  if (quedaI > 0 && queda >= 10) {
    float xq = gx + passo * (float)quedaI, yq = BL_RY(serieaud_retencao(quedaI));
    TxtLinha l;
    float lx, ly;
    gfx_anel((GfxRect){ xq - 10.0f, yq - 10.0f, 20.0f, 20.0f }, 0.5f, 3.0f,
             0.941f, 0.541f, 0.294f, a);
    snprintf(txt, sizeof txt, i18n("maior queda: E%d → E%d, -%.1f pp"),
             eps[quedaI - 1].ep, eps[quedaI].ep, queda / 10.0);
    idioma_decimal_texto(txt, ajustes_idioma());
    l = txt_linha(TXT_LOG_18B, txt, 240, 138, 75, 255);
    lx = xq + 16.0f;
    if (lx + (float)l.w > px + pw) lx = xq - 16.0f - (float)l.w;
    if (lx < px) lx = px;
    ly = yq - 14.0f - (float)l.h;
    if (ly < top - 30.0f) ly = top - 30.0f;
    txt_desenhar_alpha(l, lx, ly, a);
  }
  // Episode axis: all of them when they fit, otherwise every k (the focused one always).
  { int k = 1;
    float larg = (float)txt_largura(TXT_ILHA_NUM, "E24") + 14.0f;
    while (passo * (float)k < larg && k < nEps) k++;
    for (i = 0; i < nEps; i++) {
      int sel = i == b->sel;
      TxtLinha l;
      if (!sel && i % k && i != nEps - 1) continue;
      if (!sel && dentro(b->sel) && i != b->sel &&
          fabsf((float)(i - b->sel)) * passo < larg) continue;
      snprintf(txt, sizeof txt, "E%d", eps[i].ep);
      l = sel ? txt_linha(TXT_LOG_18B, txt, 245, 245, 245, 255)
              : txt_linha(TXT_ILHA_NUM, txt, 130, 134, 142, 255);
      txt_desenhar_alpha(l, gx + passo * (float)i - (float)l.w * 0.5f, bot + 10.0f, a);
    } }
#undef BL_RY
}

// Minimum and maximum of each axis across the season (only episodes with data).
static void extremos(int *mini, int *maxi) {
  int i, e;
  for (e = 0; e < SA_NEIXOS; e++) { mini[e] = 0x7fffffff; maxi[e] = -1; }
  for (i = 0; i < nEps; i++)
    for (e = 0; e < SA_NEIXOS; e++) {
      int v = eixoBruto(i, e);
      if (v < 0) continue;
      if (v < mini[e]) mini[e] = v;
      if (v > maxi[e]) maxi[e] = v;
    }
}

// The 0..1 fraction that fills the square, in %: the rating is v/10, the other axes the position in the
// season. -1 without data.
static float celFracao(int i, int e, const int *mini, const int *maxi) {
  int v = eixoBruto(i, e);
  if (v < 0) return -1.0f;
  if (e == SA_NOTA) return (float)v / 100.0f;
  return maxi[e] > mini[e] ? (float)(v - mini[e]) / (float)(maxi[e] - mini[e]) : 1.0f;
}

static int celPct(int i, int e, const int *mini, const int *maxi) {
  float f = celFracao(i, e, mini, maxi);
  return f < 0.0f ? -1 : (int)(f * 100.0f + 0.5f);
}

static void cardDigital(GfxRect c, const SaBloco *b, int usar, float a) {
  float px = c.x + BL_PAD, pw = c.w - BL_PAD * 2.0f, py = c.y + 30.0f;
  float labW = 130.0f, gx = px + labW, gw = pw - labW, cw;
  int mini[SA_NEIXOS], maxi[SA_NEIXOS];
  int i, e, n = 0, passoNum = 1;
  char txt[160];
  TxtLinha lt;
  snprintf(txt, sizeof txt, i18n("Impressão digital · E%d"), b->selEp);
  lt = txt_linha(TXT_G26B, txt, 245, 245, 245, 255);
  notasui_painel(c, BL_RAIO, a);
  txt_desenhar_alpha(lt, px, py, a);
  py += (float)lt.h + 14.0f;
  if (usar)
    for (i = 0; i < nEps; i++)
      for (e = 0; e < SA_NEIXOS; e++) if (eixoBruto(i, e) >= 0) { n++; e = SA_NEIXOS; }
  if (!usar || n < 1) { mensagem(px, py, pw, estadoVazio(b->aberto), a); return; }
  extremos(mini, maxi);
  cw = (gw - BL_CEL_GAP * (float)(nEps - 1)) / (float)nEps;
  if (cw > 90.0f) cw = 90.0f;
  while (cw * (float)passoNum < 26.0f && passoNum < nEps) passoNum++;
  // Cabecalho: o numero de cada episodio, o em foco em branco forte.
  for (i = 0; i < nEps; i++) {
    float cx = gx + (cw + BL_CEL_GAP) * (float)i + cw * 0.5f;
    int sel = i == b->sel;
    TxtLinha l;
    if (!sel && i % passoNum) continue;
    snprintf(txt, sizeof txt, "%d", eps[i].ep);
    l = sel ? txt_linha(TXT_LOG_18B, txt, 245, 245, 245, 255)
            : txt_linha(TXT_V2_18, txt, 115, 120, 130, 255);
    txt_desenhar_alpha(l, cx - (float)l.w * 0.5f, py, a);
  }
  py += 30.0f;
  // One row per measure. The color (or the opacity) is the episode's position WITHIN THE SEASON on that
  // measure: four different units cannot be compared any other way without misleading about one of them.
  for (e = 0; e < SA_NEIXOS; e++) {
    float ry = py + (BL_CEL_H + BL_CEL_GAP) * (float)e;
    TxtLinha l = txt_linha(TXT_V2_18, EIXO[e].nome, 180, 184, 192, 255);
    txt_desenhar_alpha(l, px, ry + (BL_CEL_H - (float)l.h) * 0.5f, a);
    for (i = 0; i < nEps; i++) {
      GfxRect q = { gx + (cw + BL_CEL_GAP) * (float)i, ry, cw, BL_CEL_H };
      float rr = raioPx(q.w, q.h, 9.0f);
      int v = eixoBruto(i, e), pct = celPct(i, e, mini, maxi);
      int claro = 0;
      if (v < 0) gfx_cor(q, rr, 1, 1, 1, 0.06f * a);
      else if (e == SA_NOTA) {
        float cr, cg, cb;
        notasui_cor_rampa(v, &cr, &cg, &cb);
        gfx_cor(q, rr, cr, cg, cb, a);
      } else {
        float t = celFracao(i, e, mini, maxi);
        gfx_cor(q, rr, EIXO[e].r, EIXO[e].g, EIXO[e].b, (0.30f + 0.70f * t) * a);
        claro = t < 0.6f;   // quadrado quase transparente: texto escuro some
      }
      // The percentage inside the square, as in the ratings map (same font, dark text; hidden when the cell is
      // small).
      if (pct >= 0 && cw >= 40.0f && BL_CEL_H >= 28.0f) {
        char pv[8];
        TxtLinha pl;
        snprintf(pv, sizeof pv, "%d%%", pct);
        pl = claro ? txt_linha(TXT_LOG_19B, pv, 245, 245, 245, 255)
                   : txt_linha(TXT_LOG_19B, pv, 13, 18, 16, 255);
        txt_desenhar_alpha(pl, q.x + (cw - (float)pl.w) * 0.5f, q.y + (BL_CEL_H - (float)pl.h) * 0.5f, a);
      }
      if (i == b->sel) gfx_anel_fora(q, rr, 2.0f, 2.0f, 1, 1, 1, 0.85f * a);
    }
  }
  py += (BL_CEL_H + BL_CEL_GAP) * (float)SA_NEIXOS - BL_CEL_GAP + 18.0f;
  // The focused episode in one sentence: how many people, and what sets it apart.
  if (dentro(b->sel)) {
    int s = b->sel, mr = -1, mc = -1, com = 0;
    const char *sup = NULL;
    TxtLinha l;
    if (eps[s].tem) {
      char q[32];
      curto(q, sizeof q, eps[s].watchers);
      snprintf(txt, sizeof txt, i18n("E%d · %s pessoas marcaram no Trakt"), eps[s].ep, q);
    } else snprintf(txt, sizeof txt, i18n("E%d · sem dados de audiência"), eps[s].ep);
    l = txt_linha_corta(TXT_ILHA_SUB, txt, 210, 214, 222, 255, pw);
    txt_desenhar_alpha(l, px, py, a);
    py += (float)l.h + 4.0f;
    for (i = 0; i < nEps; i++) {
      if (!eps[i].tem) continue;
      com++;
      if (mr < 0 || serieaud_rever(i) > serieaud_rever(mr)) mr = i;
      if (mc < 0 || eixoBruto(i, SA_CONV) > eixoBruto(mc, SA_CONV)) mc = i;
    }
    // Only with three episodes or more: "o mais revisto" with two says nothing.
    if (com >= 3 && eps[s].tem) {
      if (mr == s && mc == s) sup = "O mais revisto e o mais comentado da temporada.";
      else if (mr == s) sup = "O mais revisto da temporada.";
      else if (mc == s) sup = "O mais comentado da temporada.";
    }
    if (!sup && serieaud_melhor() == s) {
      int comNota = 0;
      for (i = 0; i < nEps; i++) if (eps[i].nota > 0) comNota++;
      if (comNota >= 3) sup = "A maior nota da temporada.";
    }
    if (sup) {
      l = txt_linha_corta(TXT_ILHA_SUB, sup, 150, 153, 162, 255, pw);
      txt_desenhar_alpha(l, px, py, a);
    }
  }
}

float serieaud_bloco(float x, float y, const SaBloco *b, float a) {
  float alt = serieaud_bloco_altura(), aa, y0 = y + BL_CAB;
  int pend0 = txt_pendentes, aberto, usar;
  char txt[200];
  if (y >= NV_TELA_H || y + alt <= 0.0f) return alt;
  aberto = textogate_aberto(&gateBloco);
  aa = aberto ? a * textogate_passo(&gateBloco, 0, SDL_GetTicks()) : NV_TXTGATE_AQUECER;
  usar = b->aberto && nEps > 0 && serieaud_temporada() == b->temporada;
  { TxtLinha l;
    snprintf(txt, sizeof txt, i18n("Números da temporada %d"), b->temporada);
    l = txt_linha(TXT_HEADLINE, txt, 245, 248, 255, 255);
    txt_desenhar_alpha(l, x, y, aa);
    // The support line is the index of the WHOLE SERIES, stated for what it is: Trakt does not publish plays
    // per season.
    if (usar && serieaud_rever_serie() > 0) {
      char s1[32], s2[32];
      TxtLinha ls;
      curto(s1, sizeof s1, playsSerie);
      curto(s2, sizeof s2, watchersSerie);
      snprintf(txt, sizeof txt,
               i18n("Série inteira: %s reproduções para %s pessoas — %.1f por espectador, somando todos os episódios"),
               s1, s2, serieaud_rever_serie() / 100.0);
      idioma_decimal_texto(txt, ajustes_idioma());
      ls = txt_linha_corta(TXT_DET_META2, txt, 180, 184, 192, 255, NV_TELA_W - 2.0f * x);
      txt_desenhar_alpha(ls, x, y + (float)l.h + 8.0f, aa);
    } }
  cardRetencao((GfxRect){ x, y0, BL_ESQ_W, BL_RET_H }, b, usar, aa);
  cardDigital((GfxRect){ x, y0 + BL_RET_H + BL_GAP, BL_ESQ_W, BL_DIG_H }, b, usar, aa);
  notasui_mapa_card(b->notas,
                    (GfxRect){ blocoEmpilhado() ? x : x + BL_ESQ_W + BL_GAP,
                               y0 + (blocoEmpilhado() ? BL_RET_H + BL_GAP + BL_DIG_H + BL_GAP : 0),
                               blocoEmpilhado() ? BL_ESQ_W : NV_TELA_W - 2.0f * x - BL_ESQ_W - BL_GAP,
                               blocoEmpilhado() ? 480 : BL_RET_H + BL_GAP + BL_DIG_H },
                    b->tempIdx, b->sel, a);
  if (!aberto) textogate_passo(&gateBloco, txt_pendentes - pend0, SDL_GetTicks());
  return alt;
}
