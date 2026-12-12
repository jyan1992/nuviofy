// Row 22 (mapa-erros-logs): Cinemeta was queried again on every sync for the SAME missing
// episodes (329 lines in 14 records). The 24 h negative cache per series has to hold the
// GET from the second round onward.
// The item still falls out (there is no S9E19), it just is not asked about any more.
#include "trakt.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static time_t agora = 1800000000;
time_t time(time_t *out) { if (out) *out = agora; return agora; }

unsigned int SDL_GetTicks(void) { return 0; }
void marco(const char *m) { (void)m; }
// Mach-O: simkl_e_a_seguir comes in as weak_import in trakt.c and a static link does not
// resolve it; the strong producer (simkl.c) is not here.
int simkl_e_a_seguir(const char *id) { (void)id; return 0; }

static int nuvioGets, cineGets, cineMissing, cineFailOnce;
static const char *cineBadOnce;
static long long estreiaMs;
static char estreiaId[48];

static char *ler(const char *nome) {
  char path[200]; FILE *f; char *b; long n;
  snprintf(path, sizeof path, "tests/fixtures/%s", nome);
  f = fopen(path, "rb"); assert(f);
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  b = malloc((size_t)n + 1); assert(fread(b, 1, (size_t)n, f) == (size_t)n);
  b[n] = 0; fclose(f); return b;
}
char *rede_baixar(const char *url, int s) {
  (void)s;
  if (strstr(url, "catalog.nuvio.tv") && strstr(url, "tt7587890")) {
    nuvioGets++; return ler("nuvio_the_rookie.json");
  }
  if (strstr(url, "cinemeta") && strstr(url, "tt7587890")) {
    cineGets++;
    if (cineFailOnce && cineGets == 1) return NULL; // Timeout/offline/HTTP error.
    if (cineBadOnce && cineGets == 1) return strdup(cineBadOnce);
    return cineMissing ? strdup("{\"meta\":{}}") : ler("cinemeta_the_rookie.json");
  }
  return NULL;
}
char *rede_baixar_com(const char *u, int s, const char *const *c) { (void)u; (void)s; (void)c; return NULL; }
char *rede_apagar(const char *u, int s, const char *const *c, int *st) { (void)u; (void)s; (void)c; if (st) *st = 0; return NULL; }
void rede_avisar_401(void (*cb)(const char *)) { (void)cb; }
char *rede_baixar_st(const char *u, int s, const char *const *c, int *st) {
  (void)u; (void)s; (void)c; if (st) *st = 0; return NULL;
}
int cwo_conta_a_seguir(const char *id) { (void)id; return 1; }   // everything here is "next"
void cwo_conta_trocar(const char *a, const char *b) { (void)a; (void)b; }
void cwo_marcar_estreia(const char *id, long long ms) { snprintf(estreiaId, sizeof estreiaId, "%s", id); estreiaMs = ms; }
int cwo_virada_aceita(long long e, long long a) { (void)e; (void)a; return 1; }
int ajustes_tmdb_cw(void) { return 0; }
const char *ajustes_tmdb_idioma(void) { return "en-US"; }
const char *desc_chave_tmdb(void) { return ""; }
const char *desc_tmdb_idioma(void) { return "en"; }
const char *i18n(const char *s) { return s; }
unsigned long long cat_historico_geracao(void) { return 1; }
int cat_historico_definir_se_geracao(const char *a, const char *b, int c, unsigned long long g) {
  (void)a; (void)b; (void)c; (void)g; return 1;
}

static int contarPadrao(const char *cam, const char *padrao) {
  FILE *f = fopen(cam, "r");
  int n = 0;
  char l[512];
  if (!f) return -1;
  while (fgets(l, sizeof l, f))
    if (strstr(l, padrao)) n++;
  fclose(f);
  return n;
}

// tt7587890 = The Rookie: Nuvio lists S9E1; Cinemeta lists S9E1..E3.
// The item tested, S9E19, exists in neither of them.
static int um(const char *id, int t, int e, CatItem *o) {
  static CatItem v[1];
  memset(v, 0, sizeof v);
  snprintf(v[0].tipo, sizeof v[0].tipo, "series");
  snprintf(v[0].titulo, sizeof v[0].titulo, "Serie ficticia");
  snprintf(v[0].imdb, sizeof v[0].imdb, "%s:%d:%d", id, t, e);
  v[0].temporada = t; v[0].episodio = e;
  int n = trakt_enfeitar_lote(v, 1);
  *o = v[0];
  return n;
}

int main(int argc, char **argv) {
  CatItem r;
  if (argc > 1 && strstr(argv[1], "-retry")) {
    cineFailOnce = !strcmp(argv[1], "transient-retry");
    if (!strcmp(argv[1], "html-retry"))
      cineBadOnce = "<html><body>Temporary error</body></html>";
    if (!strcmp(argv[1], "malformed-retry"))
      cineBadOnce = "{\"meta\":{}, broken}";
    if (!strcmp(argv[1], "truncated-retry"))
      cineBadOnce = "{\"meta\":{\"name\":\"The Rookie\",\"videos\":[";
    if (!strcmp(argv[1], "error-retry"))
      cineBadOnce = "{\"error\":\"temporary backend failure\"}";
    if (!strcmp(argv[1], "no-meta-retry"))
      cineBadOnce = "{}";
    if (!strcmp(argv[1], "null-meta-retry"))
      cineBadOnce = "{\"meta\":null}";
    if (!strcmp(argv[1], "error-meta-retry"))
      cineBadOnce = "{\"error\":\"temporary backend failure\",\"meta\":{}}";
    assert(um("tt7587890", 9, 2, &r) == 0);
    assert(cineGets == 1);
    agora += 60;
    if (um("tt7587890", 9, 2, &r) != 1 || cineGets != 2) {
      fprintf(stderr, "trakt_cine_neg: FAIL %s on next sync\n", argv[1]);
      return 1;
    }
    assert(!strcmp(r.imdb, "tt7587890:9:2"));
    assert(r.nomeEpisodio[0]);
    fprintf(stderr, "trakt_cine_neg: PASS %s\n", argv[1]);
    return 0;
  }
  if (argc > 1) {
    cineMissing = !strcmp(argv[1], "missing-expiry");
    int expected = cineMissing ? 0 : 1;
    assert(um("tt7587890", 9, 2, &r) == expected);
    assert(cineGets == 1);
    agora += 901; // Expire the production positive cache (15 minutes).
    if (um("tt7587890", 9, 2, &r) != expected ||
        cineGets != (cineMissing ? 1 : 2)) {
      fprintf(stderr, "trakt_cine_neg: FAIL %s after positive-cache expiry\n", argv[1]);
      return 1;
    }
    if (!cineMissing) {
      assert(!strcmp(r.imdb, "tt7587890:9:2"));
      assert(r.nomeEpisodio[0]);
    } else {
      agora += 24 * 3600 - 902; // Negative entry is still valid at 23:59:59.
      assert(um("tt7587890", 9, 2, &r) == 0);
      assert(cineGets == 1);
      agora++;
      assert(um("tt7587890", 9, 2, &r) == 0);
      assert(cineGets == 2); // Retry at the 24-hour boundary.
    }
    fprintf(stderr, "trakt_cine_neg: PASS %s\n", argv[1]);
    return 0;
  }
  FILE *out = freopen("/tmp/trakt-cine-neg.log", "w", stdout);
  int linhas;
  assert(out);

  // MAP SCENARIO: the Nuvio record does not cover S9E19 and Cinemeta does not either. The line
  // was reprinted on every sync: 155 times in one record.
  cineGets = 0; nuvioGets = 0;
  assert(um("tt7587890", 9, 19, &r) == 0);
  assert(cineGets == 1);   // the first round asks Cinemeta

  // Second round (next sync): the SAME missing episode does NOT repeat.
  cineGets = 0;
  assert(um("tt7587890", 9, 19, &r) == 0);
  assert(cineGets == 0);
  fflush(stdout);
  linhas = contarPadrao("/tmp/trakt-cine-neg.log", "Cinemeta tambem nao tem");
  if (linhas != 1) {
    fprintf(stderr, "FAIL: %d linhas 'Cinemeta tambem nao tem' em 2 voltas (esperado 1)\n", linhas);
    return 1;  }

  // A DIFFERENT episode of the same series is still checked (#356): the negative is per
  // episode ("tt:SxEy"), not per series.
  cineGets = 0;
  assert(um("tt7587890", 9, 2, &r) == 1);
  assert(!strcmp(r.imdb, "tt7587890:9:2"));
  assert(r.nomeEpisodio[0]);
  assert(cineGets == 0);   // the positive Cinemeta record was already cached

  fprintf(stderr, "trakt_cine_neg: PASS\n");
  fclose(out);
  return 0;
}
