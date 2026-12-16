// Casa (2026-12-15): "Filmes em breve", the movies coming out in the next months, as a Home row.
//
// Asked on Reddit: the TV only had "coming soon" for series (Calendar page, "Proximos episodios" row). Nuvio Arc
// has an "upcoming" row with movies that looks months ahead; this is the same idea on top of what this file
// already has (TMDB key, language, deMetaTmdb). Included by descoberta.c, so it sees its static helpers.
//
// SOURCE: TMDB /discover/movie, not /movie/upcoming. /movie/upcoming only covers a window of a few weeks and
// mixes in titles already out (its dates.minimum is in the past), so the row would be short and half of it
// already playing. Discover takes the window we choose (today .. +180 days) on the REGIONAL release date
// (`region` + `release_date.gte/lte`), sorted by popularity, with release types 2|3|4 (limited, theatrical,
// digital: a Netflix film counts too). The region is the country of the TMDB language ("it-IT" -> IT).
//
// A film released elsewhere and coming here later is "upcoming" here, and one already in cinemas here that only
// has its digital date ahead is not: that is why each candidate is read once more (/movie/<id> with
// release_dates), which also gives the IMDb id the title page and the sources need. The date shown is the
// earliest public release (type 2, 3 or 4) in the region; without regional dates, the primary release date.
//
// Network only in its own short thread, started with the discovery cycle; the list lives in memory and in
// dados_dir()/embreve-filmes.txt (the raw TMDB objects, so a cold start paints the row without network) and is
// fetched again at most every 12 hours, or when the language changes. No TMDB key: no thread, no row.

#define EMBREVE_VALIDADE (12 * 3600)
#define EMBREVE_FALHA_RETRY 900            // failed run (no network): try again in 15 minutes
#define EMBREVE_DIAS 180
#define EMBREVE_PAGINAS 3
#define EMBREVE_ARQ "embreve-filmes.txt"

static pthread_mutex_t ebTrava = PTHREAD_MUTEX_INITIALIZER;
static int ebRodando, ebDiscoLido, ebN;
static time_t ebQuando;                    // when the list in memory was fetched (0 = never)
static char ebIdent[32];                   // "<language>|<region>" the list belongs to
// Casa (2026-12-15): last attempt, kept apart from the list, so a failure with no list yet (first run offline,
// TMDB down) still waits 15 minutes instead of starting a new thread and a 3 s wait at every discovery cycle.
static time_t ebProva;
static char ebProvaIdent[32];
static CatItem ebItens[EMBREVE_MAX];
static long long ebEstreia[EMBREVE_MAX];   // regional release date, ms (UTC midnight)

static void ebIdentAtual(char *lingua, size_t nl, char *reg, size_t nr, char *ident, size_t ni) {
  const char *h;
  snprintf(lingua, nl, "%s", desc_tmdb_idioma());
  h = strchr(lingua, '-');
  if (h && strlen(h + 1) == 2) snprintf(reg, nr, "%s", h + 1);
  else snprintf(reg, nr, "US");
  snprintf(ident, ni, "%s|%s", lingua, reg);
}

static long long ebHojeMs(void) {
  time_t t = time(NULL);
  return (long long)(t - t % 86400) * 1000LL;
}

// Earliest public release (types 2, 3, 4) in `reg`, in ms; CWO_SEM_DATA when the region has none.
static long long ebDataRegional(const char *corpo, const char *reg) {
  const char *rd = strstr(corpo, "\"release_dates\""), *p;
  long long melhor = CWO_SEM_DATA;
  if (!rd) return melhor;
  for (p = js_array(rd, NULL, "results"); p; p = js_prox(js_fim(p))) {
    const char *fp = js_fim(p), *e;
    char pais[8] = "";
    if (!fp) break;
    if (!js_texto(p, fp, "iso_3166_1", pais, sizeof pais) || strcmp(pais, reg)) continue;
    for (e = js_array(p, fp, "release_dates"); e && e < fp; e = js_prox(js_fim(e))) {
      const char *fe = js_fim(e);
      char dt[40] = "";
      int tipo;
      long long ms;
      if (!fe) break;
      tipo = (int)js_num(e, fe, "type", 0);
      if (tipo < 2 || tipo > 4 || !js_texto(e, fe, "release_date", dt, sizeof dt)) continue;
      ms = js_ms_iso(dt);
      if (ms > 0) {
        ms -= ms % 86400000LL;
        if (melhor == CWO_SEM_DATA || ms < melhor) melhor = ms;
      }
    }
    break;
  }
  return melhor;
}

// One cached/fetched entry becomes the CatItem of the row. `bruto` is the TMDB list object.
static int ebItem(const char *bruto, size_t n, const char *imdb, long long estreia, CatItem *d) {
  time_t t;
  struct tm tm;
  if (!deMetaTmdb(bruto, bruto + n, "movie", d)) return 0;
  snprintf(d->tipo, sizeof d->tipo, "movie");
  snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
  // The year of the date shown on the card, not the primary one (a 2026 US film may open here in 2027).
  t = (time_t)(estreia / 1000LL);
  if (gmtime_r(&t, &tm)) snprintf(d->meta, sizeof d->meta, "%d", tm.tm_year + 1900);
  return 1;
}

// Once per process: the list of the last run, if it is of this language and region. Titles already out are left out.
static void ebLerDisco(void) {
  char lingua[16], reg[8], ident[32], *b, *linha, *prox;
  long long hoje = ebHojeMs();
  long quando = 0;
  int n = 0;
  if (ebDiscoLido) return;
  ebDiscoLido = 1;
  b = dados_ler(EMBREVE_ARQ);
  if (!b) return;
  ebIdentAtual(lingua, sizeof lingua, reg, sizeof reg, ident, sizeof ident);
  linha = b;
  prox = strchr(linha, '\n');
  if (prox) *prox++ = 0;
  { char id[32] = "";
    if (sscanf(linha, "1\t%31s\t%ld", id, &quando) != 2 || strcmp(id, ident)) { free(b); return; } }
  for (linha = prox; linha && *linha && n < EMBREVE_MAX; linha = prox) {
    char imdb[24] = "", *t1, *t2;
    long long ms;
    prox = strchr(linha, '\n');
    if (prox) *prox++ = 0;
    t1 = strchr(linha, '\t');
    if (!t1) continue;
    t2 = strchr(t1 + 1, '\t');
    if (!t2) continue;
    snprintf(imdb, sizeof imdb, "%.*s", (int)(t1 - linha), linha);
    ms = strtoll(t1 + 1, NULL, 10);
    if (strncmp(imdb, "tt", 2) || ms < hoje) continue;
    if (!ebItem(t2 + 1, strlen(t2 + 1), imdb, ms, &ebItens[n])) continue;
    ebEstreia[n++] = ms;
  }
  free(b);
  ebN = n;
  ebQuando = (time_t)quando;
  snprintf(ebIdent, sizeof ebIdent, "%s", ident);
  printf("[embreve] %d filme(s) do disco\n", n);
  fflush(stdout);
}

typedef struct { char lingua[16], reg[8], ident[32]; } EbPedido;

static void *fioEmBreve(void *u) {
  EbPedido *pd = u;
  const char *chave = desc_chave_tmdb();
  CatItem *tmp = calloc(EMBREVE_MAX, sizeof *tmp);
  long long est[EMBREVE_MAX];
  char *bruto[EMBREVE_MAX];
  long vistos[EMBREVE_PAGINAS * 20];
  int ord[EMBREVE_MAX];
  int nVistos = 0, n = 0, lidas = 0, falhas = 0, pag, i;
  time_t agora = time(NULL), ate = agora + (time_t)EMBREVE_DIAS * 86400;
  long long hoje = ebHojeMs();
  struct tm th, ta;
  char dHoje[16] = "", dAte[16] = "";
  memset(bruto, 0, sizeof bruto);
  if (gmtime_r(&agora, &th)) strftime(dHoje, sizeof dHoje, "%Y-%m-%d", &th);
  if (gmtime_r(&ate, &ta)) strftime(dAte, sizeof dAte, "%Y-%m-%d", &ta);
  for (pag = 1; tmp && chave[0] && dHoje[0] && dAte[0] && pag <= EMBREVE_PAGINAS && n < EMBREVE_MAX; pag++) {
    char url[640], *corpo;
    const char *p;
    snprintf(url, sizeof url,
             "%s/discover/movie?api_key=%s&language=%s&region=%s&sort_by=popularity.desc"
             "&include_adult=false&include_video=false&with_release_type=2%%7C3%%7C4"
             "&release_date.gte=%s&release_date.lte=%s&page=%d",
             TMDB, chave, pd->lingua, pd->reg, dHoje, dAte, pag);
    corpo = rede_baixar(url, 10);
    if (!corpo) break;
    lidas++;
    for (p = js_array(corpo, NULL, "results"); p && n < EMBREVE_MAX; p = js_prox(js_fim(p))) {
      const char *fp = js_fim(p);
      char url2[512], imdb[24] = "", *det;
      long id;
      long long quando;
      int k;
      if (!fp) break;
      id = (long)js_num(p, fp, "id", 0);
      if (id <= 0) continue;
      for (k = 0; k < nVistos && vistos[k] != id; k++) {}
      if (k < nVistos) continue;
      if (nVistos < (int)(sizeof vistos / sizeof *vistos)) vistos[nVistos++] = id;
      // No poster or no title: out before paying for the second request.
      if (!deMetaTmdb(p, fp, "movie", &tmp[n])) continue;
      snprintf(url2, sizeof url2, "%s/movie/%ld?api_key=%s&append_to_response=release_dates", TMDB, id, chave);
      det = rede_baixar(url2, 10);
      if (!det) { falhas++; continue; }
      js_texto_raiz(det, "imdb_id", imdb, sizeof imdb);
      quando = ebDataRegional(det, pd->reg);
      free(det);
      if (strncmp(imdb, "tt", 2)) continue;   // no IMDb id: the title page could not open it
      if (quando == CWO_SEM_DATA) {
        char dt[16] = "";
        js_texto(p, fp, "release_date", dt, sizeof dt);
        quando = dt[0] ? js_ms_iso(dt) : 0;
        if (quando <= 0) continue;
      }
      if (quando < hoje) continue;            // already out here
      bruto[n] = strndup(p, (size_t)(fp - p));
      if (!bruto[n] || !ebItem(bruto[n], strlen(bruto[n]), imdb, quando, &tmp[n])) {
        free(bruto[n]); bruto[n] = NULL; continue;
      }
      est[n++] = quando;
    }
    free(corpo);
  }
  // Soonest first: it is a "what is coming" row, and the order of dates reads at a glance. Popularity already
  // chose WHICH films; a stable insertion keeps the more popular one first on the same day. Indices, not
  // CatItem copies: one CatItem is ~16 KB and this is a worker stack.
  for (i = 0; i < n; i++) ord[i] = i;
  for (i = 1; i < n; i++) {
    int v = ord[i], j = i;
    while (j > 0 && est[ord[j - 1]] > est[v]) { ord[j] = ord[j - 1]; j--; }
    ord[j] = v;
  }
  pthread_mutex_lock(&ebTrava);
  if (n > 0) {
    for (i = 0; i < n; i++) {
      ebItens[i] = tmp[ord[i]];
      ebItens[i].ranking = i + 1;
      ebEstreia[i] = est[ord[i]];
    }
    ebN = n;
    snprintf(ebIdent, sizeof ebIdent, "%s", pd->ident);
  } else if (lidas && !falhas) {
    ebN = 0;                                  // TMDB answered with nothing coming: no row
    snprintf(ebIdent, sizeof ebIdent, "%s", pd->ident);
  }
  // An empty result made of failed requests is a network failure, not "nothing coming": the old list stays.
  // Casa (2026-12-15): a partial list (some detail requests failed) is shown but retried in 15 minutes, not kept 12 hours.
  if (n > 0 || (lidas && !falhas))
    ebQuando = (lidas && !falhas) ? agora : agora - EMBREVE_VALIDADE + EMBREVE_FALHA_RETRY;
  ebProva = agora;
  snprintf(ebProvaIdent, sizeof ebProvaIdent, "%s", pd->ident);
  ebRodando = 0;
  pthread_mutex_unlock(&ebTrava);
  if (n > 0) {
    size_t tam = 64, u = 0;
    char *arq;
    for (i = 0; i < n; i++) tam += strlen(bruto[i]) + 64;
    arq = malloc(tam);
    if (arq) {
      u += (size_t)snprintf(arq + u, tam - u, "1\t%s\t%ld\n", pd->ident, (long)ebQuando);
      for (i = 0; i < n; i++)
        u += (size_t)snprintf(arq + u, tam - u, "%s\t%lld\t%s\n", tmp[ord[i]].imdb, est[ord[i]], bruto[ord[i]]);
      dados_gravar_leve(EMBREVE_ARQ, arq);
      free(arq);
    }
  }
  printf("[embreve] %d filme(s) em breve (%s, %d pagina(s))\n", n, pd->ident, lidas);
  fflush(stdout);
  for (i = 0; i < n; i++) free(bruto[i]);
  free(tmp);
  free(pd);
  return NULL;
}

// Called at the start of each discovery cycle (network thread). Reads the disk once, then starts a refresh when the
// list is older than 12 hours or of another language. A hidden row costs no requests.
static void emBreveLargar(void) {
  char lingua[16], reg[8], ident[32];
  EbPedido *pd;
  pthread_t fio;
  pthread_mutex_lock(&ebTrava);
  ebLerDisco();
  ebIdentAtual(lingua, sizeof lingua, reg, sizeof reg, ident, sizeof ident);
  if (ebRodando || !desc_chave_tmdb()[0] || fil_oculta(DESC_EM_BREVE_CHAVE) ||
      (!strcmp(ebIdent, ident) && time(NULL) - ebQuando < EMBREVE_VALIDADE) ||
      (!strcmp(ebProvaIdent, ident) && time(NULL) - ebProva < EMBREVE_FALHA_RETRY)) {
    pthread_mutex_unlock(&ebTrava);
    return;
  }
  pd = malloc(sizeof *pd);
  if (!pd) { pthread_mutex_unlock(&ebTrava); return; }
  snprintf(pd->lingua, sizeof pd->lingua, "%s", lingua);
  snprintf(pd->reg, sizeof pd->reg, "%s", reg);
  snprintf(pd->ident, sizeof pd->ident, "%s", ident);
  ebRodando = 1;
  pthread_mutex_unlock(&ebTrava);
  if (pthread_create(&fio, NULL, fioEmBreve, pd) == 0) pthread_detach(fio);
  else {
    pthread_mutex_lock(&ebTrava);
    ebRodando = 0;
    pthread_mutex_unlock(&ebTrava);
    free(pd);
  }
}

// 1 while the first list ever is still on its way (nothing in memory to show yet).
static int emBreveEsperando(void) {
  int r;
  pthread_mutex_lock(&ebTrava);
  r = ebRodando && ebN == 0;
  pthread_mutex_unlock(&ebTrava);
  return r;
}

// The row's titles for montar(); 0 without a key or when the list is of another language.
static int emBreveCopiar(CatItem *dst, int max) {
  char lingua[16], reg[8], ident[32];
  int n = 0;
  if (!desc_chave_tmdb()[0]) return 0;
  ebIdentAtual(lingua, sizeof lingua, reg, sizeof reg, ident, sizeof ident);
  pthread_mutex_lock(&ebTrava);
  if (!strcmp(ebIdent, ident)) {
    n = ebN < max ? ebN : max;
    if (n > 0) memcpy(dst, ebItens, sizeof *dst * (size_t)n);
  }
  pthread_mutex_unlock(&ebTrava);
  return n;
}

int desc_em_breve_data(const char *imdb, int maiusc, char *dst, size_t cap) {
  long long ms = CWO_SEM_DATA;
  int i;
  if (!dst || cap < 1) return 0;
  dst[0] = 0;
  if (!imdb || strncmp(imdb, "tt", 2)) return 0;
  pthread_mutex_lock(&ebTrava);
  for (i = 0; i < ebN; i++)
    if (!strcmp(ebItens[i].imdb, imdb)) { ms = ebEstreia[i]; break; }
  pthread_mutex_unlock(&ebTrava);
  if (ms == CWO_SEM_DATA) return 0;
  return cwo_data_curta(ms, (long long)time(NULL) * 1000LL, ajustes_idioma(), maiusc, dst, cap);
}
