#include "parental.h"
#include "rede.h"
#include "js.h"
#include <pthread.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// Endereco em js/config.js do app web: PARENTAL_GUIDE_API_URL.
#define PG_URL "https://api.tiffara.com/titles/%s/parentsGuide"

// The ORDER matters: it is the same in which the web lists the categories
// (parentalGuideRepository.js:86), and so the same in which they appear on screen.
static const struct { const char *chave, *rotulo; } CATS[PG_MAX] = {
  { "SEXUAL_CONTENT",              "Nudez" },
  { "VIOLENCE",                    "Viol\xc3\xaa" "ncia" },
  { "PROFANITY",                   "Linguagem Impr\xc3\xb3" "pria" },
  { "ALCOHOL_DRUGS",               "Drogas/\xc3\x81" "lcool" },
  { "FRIGHTENING_INTENSE_SCENES",  "Conte\xc3\xba" "do Assustador" },
};

static const struct { const char *nivel, *rotulo; } NIVEIS[] = {
  { "mild",     "Leve" },
  { "moderate", "Moderado" },
  { "severe",   "Severo" },
  { NULL, NULL }
};

static struct { const char *rotulo, *gravidade; } linhas[PG_MAX];
static int  nLinhas;
// Casa (2026-12-18): 24 like the callers' buffers; at 16 a longer id never matched itself, so every frame reset
// the lines and started a new search.
static char idPedido[24];
static char idEmCurso[24];
static int  fioVivo;
static pthread_t fio;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

static const char *rotuloNivel(const char *nivel) {
  int i;
  for (i = 0; NIVEIS[i].nivel; i++)
    if (!strcmp(NIVEIS[i].nivel, nivel)) return NIVEIS[i].rotulo;
  return NULL;
}

// DOMINANT severity of a category, by the web's rule (resolveSeverity): the most voted
// level among those other than "none"; discarded when "none" has as many votes as it or
// more. Without this second half, every film would show the five rows, because there is
// always some vote on everything.
static const char *dominante(const char *ini, const char *fim) {
  const char *bq = js_array(ini, fim, "severityBreakdowns");
  char melhor[16] = "";
  double vMelhor = 0.0, vNone = 0.0;
  while (bq) {
    const char *bf = js_fim(bq);
    char nivel[16] = "";
    double votos;
    js_texto(bq, bf, "severityLevel", nivel, sizeof nivel);
    votos = js_num(bq, bf, "voteCount", 0.0);
    if (!strcmp(nivel, "none")) {
      vNone = votos;
    } else if (nivel[0] && votos > vMelhor) {
      vMelhor = votos;
      snprintf(melhor, sizeof melhor, "%s", nivel);
    }
    bq = js_prox(bf);
  }
  if (!melhor[0] || vMelhor <= vNone) return NULL;
  return rotuloNivel(melhor);
}

// THE THREAD SERVES THE LAST REQUEST, not only the first.
//
// It was: `parental_pedir` stored the new id in `idPedido` and, if a thread was already
// running, RETURNED WITHOUT DOING ANYTHING. The running thread was fetching the OLD id and,
// at the end, only publishes if `id == idPedido`, which no longer matches. So the new
// request was recorded and never served, and the result of the old one was discarded.
// Nobody retried.
//
// On screen this is rawldon's report (#31): "sometimes the badges appear correctly, but
// most of the time they are missing". Opening a title while the query for the previous one
// was still in flight, which is the common case because the query takes up to 8 s, left
// that title without a badge forever.
//
// The fix is the same pattern as desc_episodios/desc_episodios_pendente: instead of giving
// up, the thread looks again before dying and restarts if the target changed.
static void *buscar(void *arg) {
  char url[160], id[24];
  char *corpo;
  (void)arg;
  for (;;) {
  pthread_mutex_lock(&trava);
  snprintf(id, sizeof id, "%s", idEmCurso);
  pthread_mutex_unlock(&trava);

  snprintf(url, sizeof url, PG_URL, id);
  corpo = rede_baixar(url, 8);
  if (corpo) {
    struct { const char *r, *g; } achado[PG_MAX];
    int n = 0, k;
    // One pass per category and not one over the array: this way the order on screen is that
    // of CATS, and not the order in which the API returned them.
    for (k = 0; k < PG_MAX; k++) {
      const char *q = js_array(corpo, NULL, "parentsGuide");
      while (q) {
        const char *f = js_fim(q);
        char cat[48] = "";
        js_texto(q, f, "category", cat, sizeof cat);
        if (!strcmp(cat, CATS[k].chave)) {
          const char *g = dominante(q, f);
          if (g) { achado[n].r = CATS[k].rotulo; achado[n].g = g; n++; }
          break;
        }
        q = js_prox(f);
      }
    }
    free(corpo);
    pthread_mutex_lock(&trava);
    // Publishes only if the title is still this one: switching film during the search would
    // leave the warning of the previous film on the next one's screen.
    if (!strcmp(id, idPedido)) {
      for (k = 0; k < n; k++) {
        linhas[k].rotulo = achado[k].r;
        linhas[k].gravidade = achado[k].g;
      }
      nLinhas = n;
    }
    pthread_mutex_unlock(&trava);
    printf("[parental] %s -> %d linhas\n", id, n); fflush(stdout);
  } else { printf("[parental] %s: sem resposta\n", id); fflush(stdout); }
  // DID THE TARGET CHANGE WHILE I WAS SEARCHING? Then there is a pending request that nobody
  // else will serve: `parental_pedir` does not create a thread when one already exists.
  pthread_mutex_lock(&trava);
  if (strcmp(idPedido, id)) {
    snprintf(idEmCurso, sizeof idEmCurso, "%s", idPedido);
    pthread_mutex_unlock(&trava);
    continue;
  }
  fioVivo = 0;
  pthread_mutex_unlock(&trava);
  return NULL;
  }
}

void parental_pedir(const char *imdbPedido) {
  // AN EPISODE ASKS FOR THE SERIES' GUIDE (Casa, 01/12/2026). The player passes
  // "tt17491088:1:6" and the API answers 400 to that id: the guide never appeared in any
  // series, and with no log (rede_baixar returns NULL). The ARC uses the series' one.
  char imdb[24];
  // Casa (2026-12-18): only IMDb ids ("tt..."): "tmdb:123" also starts with 't' and asked the API for "tmdb".
  if (!imdbPedido || imdbPedido[0] != 't' || imdbPedido[1] != 't') return;
  snprintf(imdb, sizeof imdb, "%s", imdbPedido);
  { char *dp = strchr(imdb, ':'); if (dp) *dp = 0; }
  pthread_mutex_lock(&trava);
  if (!strcmp(idPedido, imdb)) { pthread_mutex_unlock(&trava); return; }
  snprintf(idPedido, sizeof idPedido, "%s", imdb);
  nLinhas = 0;
  if (fioVivo) { pthread_mutex_unlock(&trava); return; }
  snprintf(idEmCurso, sizeof idEmCurso, "%s", imdb);
  fioVivo = 1;
  pthread_mutex_unlock(&trava);
  if (pthread_create(&fio, NULL, buscar, NULL) != 0) {
    // Casa (2026-12-18): under the lock, and the id forgotten so the next request tries again.
    pthread_mutex_lock(&trava);
    fioVivo = 0; idPedido[0] = 0;
    pthread_mutex_unlock(&trava);
  } else pthread_detach(fio);
}

int parental_e_de(const char *imdb) {
  char id[24];
  int r;
  if (!imdb || imdb[0] != 't' || imdb[1] != 't') return 0;
  snprintf(id, sizeof id, "%s", imdb);
  { char *dp = strchr(id, ':'); if (dp) *dp = 0; }
  pthread_mutex_lock(&trava);
  r = !strcmp(idPedido, id);
  pthread_mutex_unlock(&trava);
  return r;
}

int parental_n(void) {
  int n;
  pthread_mutex_lock(&trava);
  n = nLinhas;
  pthread_mutex_unlock(&trava);
  return n;
}
// UNDER THE LOCK, like parental_n. These two read `nLinhas` and `linhas` while the search
// thread rewrote them while holding the mutex: the drawing could see the new count with
// the old row. They are ~10 calls per frame; the mutex costs nothing here, and the returned
// pointer points to a literal (CATS/NIVEIS), which does not change after release.
const char *parental_rotulo(int i) {
  const char *r = "";
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) r = linhas[i].rotulo;
  pthread_mutex_unlock(&trava);
  return r;
}
const char *parental_gravidade(int i) {
  const char *r = "";
  pthread_mutex_lock(&trava);
  if (i >= 0 && i < nLinhas) r = linhas[i].gravidade;
  pthread_mutex_unlock(&trava);
  return r;
}

#ifdef NV_SHOT_HOOKS
// Captures: fixed rows (label and severity already in Portuguese, as the real ones).
void parental_shot(const char *const *rot, const char *const *grav, int n) {
  int i;
  pthread_mutex_lock(&trava);
  nLinhas = n < PG_MAX ? n : PG_MAX;
  for (i = 0; i < nLinhas; i++) { linhas[i].rotulo = rot[i]; linhas[i].gravidade = grav[i]; }
  pthread_mutex_unlock(&trava);
}
#endif
