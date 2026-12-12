// Casa (05/12/2026): Scout, "picked for you" titles for the hero.
//
// Same idea as Scout in Nuvio Arc (ysosrs123/NuvioTV-Fork, core/scout),
// rewritten in C on top of what this file already has (TMDB key, language,
// deMetaTmdb). Included by descoberta.c, so it sees its static helpers.
//
// Casa (2026-12-12): reworked for the Discover page.
//   seeds: what she answered (Discover, credits, title page) and what she watched here, newest first:
//          up to 14 titles that count in favor and 6 against. Loved 6, liked 3, saved 2, watched 1,
//          "not for me" -2, disliked -3, given up -4; each older seed is worth 0.97x the previous one.
//   taste: the genres and the keywords of those titles, each with the weight of its seeds.
//   score: position in TMDB /recommendations of every seed, plus genres, keywords (only for the best
//          40, one request each) and a vote average that trusts the titles with many votes.
//   pick:  24 titles, one at a time, each new one losing a little for every title already picked from
//          the same seed or the same main genre. Every title remembers the seed that brought it.
//   skip:  the seeds, anything already answered, started or watched, and unreleased titles.
//
// The hero of the home only uses the first ten, and only with three seeds in favor: with fewer it keeps
// its automatic source, which is already the popular catalogue.
//
// The result lives in a small cache shared with montar(): the thread fills it,
// montar() copies it into the published catalogue as the hidden row "scout".
// It is recomputed at most every 6 hours, or when the profile changes.

#ifndef SCOUT_MAX
#define SCOUT_MAX 10
#endif
#define SCOUT_LISTA 24      // what the Discover page gets
#define SCOUT_POS 14
#define SCOUT_NEG 6
#define SCOUT_SEMENTES (SCOUT_POS + SCOUT_NEG)
#define SCOUT_CAND 360
#define SCOUT_FINAL 40      // candidates read in full
#define SCOUT_GEN 64
#define SCOUT_KW 900
#define SCOUT_OP 900
#define SCOUT_VALIDADE (6 * 3600)

static pthread_mutex_t scoutTrava = PTHREAD_MUTEX_INITIALIZER;
static int scoutRodando, scoutPerfil = -1, scoutN, scoutPoucos;
static unsigned scoutVersao;
static time_t scoutQuando;
static CatItem scoutItens[SCOUT_LISTA];
static DescScoutMotivo scoutMotivos[SCOUT_LISTA];

typedef struct { char id[48], titulo[120]; long tmdb; int serie; double peso; } ScoutSemente;
typedef struct {
  long tmdb, gen[6];
  int serie, nGen, sem, usado;         // sem = the seed that helped it most
  double rec, pontos, melhor;
  char *bruto, imdb[24];
} ScoutCand;
// A map id -> weight, small enough for a plain scan.
typedef struct { long id; double v; } ScoutPar;
// One opinion: from the notes, or from the answers of the Discover page.
typedef struct { char id[24]; double peso; long long quando; } ScoutOp;

// "tt123" through /find; "tmdb:t1399", "tmdb:m603" or "tmdb:603" directly.
static long scoutTmdbDe(const char *id, int serie, const char *chave) {
  char url[512], *corpo;
  long r = 0;
  if (!strncmp(id, "tmdb:", 5)) {
    const char *p = id + 5;
    if (*p == 't' || *p == 'm') p++;
    return strtol(p, NULL, 10);
  }
  if (strncmp(id, "tt", 2)) return 0;
  snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id", TMDB, id, chave);
  corpo = rede_baixar(url, 10);
  if (!corpo) return 0;
  { const char *p = js_array(corpo, NULL, serie ? "tv_results" : "movie_results");
    if (p) r = (long)js_num(p, js_fim(p), "id", 0); }
  free(corpo);
  return r;
}

// Opinions are read from the files of the profile. reacao_nota() has no lock and belongs to the UI
// thread, so this thread never touches its static table.
//   notas[-p<N>].txt       "imdb TAB rating TAB epoch"           (reacao.c)
//   scout-gosto-p<N>.txt   "imdb TAB weight TAB epoch TAB title" (scoutpag.inc)
static int scoutLerOpinioes(const char *nome, int notas, ScoutOp *out, int n, int max) {
  char *b = dados_ler(nome), *p;
  if (!b) return n;
  for (p = b; *p;) {
    char *fim = strchr(p, '\n'), *tab;
    if (fim) *fim = 0;
    tab = strchr(p, '\t');
    if (!strncmp(p, "tt", 2) && tab && (size_t)(tab - p) < sizeof out[0].id && !memchr(p, ':', (size_t)(tab - p))) {
      char *t2 = strchr(tab + 1, '\t');
      double v = strtol(tab + 1, NULL, 10);
      int k = 0;
      *tab = 0;
      if (notas) v = v >= 9 ? 6.0 : v >= 7 ? 3.0 : v >= 1 && v <= 3 ? -3.0 : 0.0;
      while (k < n && strcmp(out[k].id, p)) k++;
      // The same title twice: the clearer opinion wins (a 9 over a plain "liked").
      if (k < n) { if (fabs(v) > fabs(out[k].peso)) out[k].peso = v; }
      else if (n < max) {
        snprintf(out[n].id, sizeof out[n].id, "%s", p);
        out[n].peso = v;
        out[n].quando = t2 ? strtoll(t2 + 1, NULL, 10) : 0;
        n++;
      }
    }
    if (!fim) break;
    p = fim + 1;
  }
  free(b);
  return n;
}

// Casa (2026-12-12): a note does not say whether the title is a movie or a series, so both answers of
// /find are read. *serie receives the type.
static long scoutTmdbSemTipo(const char *id, int *serie, const char *chave) {
  char url[512], *corpo;
  const char *p;
  long r = 0;
  snprintf(url, sizeof url, "%s/find/%s?api_key=%s&external_source=imdb_id", TMDB, id, chave);
  corpo = rede_baixar(url, 10);
  if (!corpo) return 0;
  if ((p = js_array(corpo, NULL, "movie_results"))) { r = (long)js_num(p, js_fim(p), "id", 0); *serie = 0; }
  if (r <= 0 && (p = js_array(corpo, NULL, "tv_results"))) { r = (long)js_num(p, js_fim(p), "id", 0); *serie = 1; }
  free(corpo);
  return r;
}

static int scoutOpCmp(const void *a, const void *b) {
  long long x = ((const ScoutOp *)a)->quando, y = ((const ScoutOp *)b)->quando;
  return x < y ? 1 : x > y ? -1 : 0;
}

static int scoutCandCmp(const void *a, const void *b) {
  double x = ((const ScoutCand *)a)->pontos, y = ((const ScoutCand *)b)->pontos;
  return x < y ? 1 : x > y ? -1 : 0;
}

static int scoutTem(const char *id, char (*v)[48], int n) {
  for (int i = 0; i < n; i++) if (!strcmp(v[i], id)) return 1;
  return 0;
}

static void scoutSomar(ScoutPar *m, int *n, int max, long id, double v) {
  int i = 0;
  if (id <= 0) return;
  while (i < *n && m[i].id != id) i++;
  if (i == *n) { if (*n == max) return; m[(*n)++] = (ScoutPar){ id, 0.0 }; }
  m[i].v += v;
}

static double scoutValor(const ScoutPar *m, int n, long id) {
  for (int i = 0; i < n; i++) if (m[i].id == id) return m[i].v;
  return 0.0;
}

// The keywords of a title read with append_to_response: "keywords" for a movie, "results" for a series.
static int scoutPalavras(const char *corpo, long *ids, int max) {
  char *b = malloc(16384);
  const char *p;
  int n = 0;
  if (b && js_bruto(corpo, NULL, "keywords", b, 16384) && b[0] == '{') {
    p = js_array(b + 1, NULL, "keywords");
    if (!p) p = js_array(b + 1, NULL, "results");
    for (; p && n < max; p = js_prox(js_fim(p))) ids[n++] = (long)js_num(p, js_fim(p), "id", 0);
  }
  free(b);
  return n;
}

// Votes weigh: 8.5 from twenty people is worth less than 7.8 from five thousand.
static double scoutQualidade(const char *b) {
  double v = js_num(b, NULL, "vote_count", 0.0), r = js_num(b, NULL, "vote_average", 0.0);
  return (v * r + 150.0 * 6.5) / (v + 150.0) - 6.5;
}

static int scoutCalcular(CatItem *saida, DescScoutMotivo *mot, int perfil, int *completo, int *poucos) {
  const char *chave = desc_chave_tmdb();
  char lingua[16], nome[40], *fora = NULL, *recs = NULL;
  ScoutOp *ops = NULL;
  ProgRegistro *regs = NULL;
  ScoutSemente *sem = NULL;
  ScoutCand *cand = NULL;
  ScoutPar *gen = NULL, *kw = NULL;
  char (*vistos)[48] = NULL;
  int nr, i, k, nOps = 0, nSem = 0, nPos = 0, nNeg = 0, nVistos = 0, nCand = 0, nFim, nOut = 0, nGen = 0, nKw = 0, lidos = 0;
  double f = 1.0, soma = 0.0;
  *completo = 0;
  if (!chave[0]) return 0;
  snprintf(lingua, sizeof lingua, "%s", desc_tmdb_idioma());
  regs = malloc(sizeof *regs * PROG_MAX);
  ops = malloc(sizeof *ops * SCOUT_OP);
  vistos = malloc(sizeof *vistos * (PROG_MAX + SCOUT_OP));
  sem = calloc(SCOUT_SEMENTES, sizeof *sem);
  cand = calloc(SCOUT_CAND, sizeof *cand);
  gen = malloc(sizeof *gen * SCOUT_GEN);
  kw = malloc(sizeof *kw * SCOUT_KW);
  recs = malloc(96 * 1024);
  if (!regs || !ops || !vistos || !sem || !cand || !gen || !kw || !recs) goto fim;
  nr = prog_ler(regs, PROG_MAX);
  snprintf(nome, sizeof nome, "scout-gosto-p%d.txt", perfil);
  nOps = scoutLerOpinioes(nome, 0, ops, 0, SCOUT_OP);
  if (perfil <= 0) snprintf(nome, sizeof nome, "notas.txt");
  else snprintf(nome, sizeof nome, "notas-p%d.txt", perfil);
  nOps = scoutLerOpinioes(nome, 1, ops, nOps, SCOUT_OP);
  qsort(ops, (size_t)nOps, sizeof *ops, scoutOpCmp);
  // The titles answered on the page, also by TMDB number ("m603", "s1399"): no request is spent on them.
  snprintf(nome, sizeof nome, "scout-fora-p%d.txt", perfil);
  fora = dados_ler(nome);

  // Seeds: what she said leads, what she only watched here fills the rest.
  for (i = 0; i < nOps; i++) {
    ScoutSemente *s = &sem[nSem];
    snprintf(vistos[nVistos++], 48, "%s", ops[i].id);
    if (ops[i].peso == 0.0 || (ops[i].peso > 0 ? nPos >= SCOUT_POS - 4 : nNeg >= SCOUT_NEG) || nSem >= SCOUT_SEMENTES) continue;
    s->tmdb = scoutTmdbSemTipo(ops[i].id, &s->serie, chave);
    if (s->tmdb <= 0) continue;
    snprintf(s->id, sizeof s->id, "%s", ops[i].id);
    s->peso = ops[i].peso * f;
    f *= 0.97;
    if (ops[i].peso > 0) nPos++; else nNeg++;
    nSem++;
  }
  f = 1.0;
  for (i = k = 0; i < nr; i++) {
    ScoutSemente *s = &sem[nSem];
    if (!regs[i].contentId[0] || scoutTem(regs[i].contentId, vistos, nVistos)) continue;
    snprintf(vistos[nVistos++], 48, "%s", regs[i].contentId);
    // A movie closed in the first minutes says nothing in favor of it.
    if (strcmp(regs[i].tipo, "series") && regs[i].durSeg > 0 && regs[i].posSeg < regs[i].durSeg * 0.1) continue;
    if (nPos >= SCOUT_POS || nSem >= SCOUT_SEMENTES || k >= SCOUT_POS * 2) continue;
    k++;
    s->serie = !strcmp(regs[i].tipo, "series");
    s->tmdb = scoutTmdbDe(regs[i].contentId, s->serie, chave);
    if (s->tmdb <= 0) continue;
    snprintf(s->id, sizeof s->id, "%s", regs[i].contentId);
    s->peso = f;
    f *= 0.97;
    nPos++;
    nSem++;
  }
  printf("[scout] %d seeds (%d in favor) from %d opinions and %d titles\n", nSem, nPos, nOps, nVistos);
  *poucos = nPos < 3;
  if (!nPos) { *completo = 1; goto fim; }

  for (i = 0; i < nSem; i++) {
    char url[512], *corpo;
    const char *p;
    long ids[40];
    int pos = 0, n;
    if (!descSessaoAtual()) goto fim;
    snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&language=%s&append_to_response=recommendations,keywords",
             TMDB, sem[i].serie ? "tv" : "movie", sem[i].tmdb, chave, lingua);
    corpo = rede_baixar(url, 10);
    if (!corpo) continue;
    lidos++;
    js_texto_raiz(corpo, sem[i].serie ? "name" : "title", sem[i].titulo, sizeof sem[i].titulo);
    soma += fabs(sem[i].peso);
    for (n = 0, p = js_array(corpo, NULL, "genres"); p; p = js_prox(js_fim(p))) n++;
    for (p = js_array(corpo, NULL, "genres"); p; p = js_prox(js_fim(p)))
      scoutSomar(gen, &nGen, SCOUT_GEN, (long)js_num(p, js_fim(p), "id", 0), sem[i].peso / sqrt((double)n));
    n = scoutPalavras(corpo, ids, 40);
    for (k = 0; k < n; k++) scoutSomar(kw, &nKw, SCOUT_KW, ids[k], sem[i].peso);
    // Next to a title she turned down the push is halved (see `ganho`): not everything there is bad.
    if (!js_bruto(corpo, NULL, "recommendations", recs, 96 * 1024)) recs[0] = 0;
    free(corpo);
    for (p = recs[0] ? js_array(recs, NULL, "results") : NULL; p; p = js_prox(js_fim(p)), pos++) {
      const char *fp = js_fim(p);
      long id = (long)js_num(p, fp, "id", 0);
      char mt[12] = "", g[128], marca[32];
      int serie, s = 0;
      double peso = 1.0 - pos / 40.0, ganho = sem[i].peso * (sem[i].peso < 0 ? 0.5 : 1.0) * (peso > 0.05 ? peso : 0.05);
      if (id <= 0) continue;
      js_texto(p, fp, "media_type", mt, sizeof mt);
      serie = mt[0] ? !strcmp(mt, "tv") : sem[i].serie;
      while (s < nSem && !(sem[s].tmdb == id && sem[s].serie == serie)) s++;
      if (s < nSem) continue;
      for (k = 0; k < nCand && !(cand[k].tmdb == id && cand[k].serie == serie); k++) {}
      if (k == nCand) {
        if (nCand == SCOUT_CAND) continue;
        snprintf(marca, sizeof marca, "%c%ld\n", serie ? 's' : 'm', id);
        { const char *q = fora;
          while (q && (q = strstr(q, marca)) && q != fora && q[-1] != '\n') q++;
          if (q) continue; }
        cand[k].bruto = strndup(p, (size_t)(fp - p));
        if (!cand[k].bruto) continue;
        cand[k].tmdb = id; cand[k].serie = serie; cand[k].sem = i;
        if (!js_bruto(p, fp, "genre_ids", g, sizeof g)) g[0] = 0;
        for (char *q = g; *q && cand[k].nGen < 6;) {
          if (*q >= '0' && *q <= '9') cand[k].gen[cand[k].nGen++] = strtol(q, &q, 10);
          else q++;
        }
        nCand++;
      }
      cand[k].rec += ganho;
      if (ganho > cand[k].melhor) { cand[k].melhor = ganho; cand[k].sem = i; }
    }
  }
  if (!lidos) goto fim;   // no network: tried again soon
  for (i = 0; i < nCand; i++) {
    ScoutCand *c = &cand[i];
    double g = 0.0;
    for (k = 0; k < c->nGen; k++) g += scoutValor(gen, nGen, c->gen[k]);
    c->pontos = c->rec <= 0.0 ? -100.0
              : 2.0 * log1p(c->rec) + (c->nGen && soma > 0 ? 4.0 * g / (soma * sqrt((double)c->nGen)) : 0.0)
                + 0.8 * scoutQualidade(c->bruto);
  }
  qsort(cand, (size_t)nCand, sizeof *cand, scoutCandCmp);

  // The best ones are read in full: keywords, and the IMDb id that says what was already watched.
  for (i = nFim = 0; i < nCand && nFim < SCOUT_FINAL && i < SCOUT_FINAL * 2; i++) {
    ScoutCand *c = &cand[i];
    char url[512], *corpo;
    long ids[40];
    double s = 0.0;
    int n;
    if (c->pontos <= -100.0) break;
    if (!descSessaoAtual()) goto fim;
    if (!deMetaTmdb(c->bruto, c->bruto + strlen(c->bruto), c->serie ? "series" : "movie", &saida[0]) ||
        descOcultaNaoLancado(&saida[0])) continue;
    snprintf(url, sizeof url, "%s/%s/%ld?api_key=%s&append_to_response=external_ids,keywords", TMDB,
             c->serie ? "tv" : "movie", c->tmdb, chave);
    corpo = rede_baixar(url, 10);
    if (!corpo) continue;
    js_texto(corpo, NULL, "imdb_id", c->imdb, sizeof c->imdb);
    n = scoutPalavras(corpo, ids, 40);
    free(corpo);
    if (strncmp(c->imdb, "tt", 2) || scoutTem(c->imdb, vistos, nVistos) ||
        cat_historico_estado_id(c->imdb, c->serie ? "series" : "movie") == 1) { c->imdb[0] = 0; continue; }
    for (k = 0; k < n; k++) s += scoutValor(kw, nKw, ids[k]);
    if (soma > 0) c->pontos += fmax(-2.0, fmin(3.0, 8.0 * s / soma));
    nFim++;
  }

  // One at a time, so the same seed or the same genre does not fill the deck.
  memset(&saida[0], 0, sizeof saida[0]);
  while (nOut < SCOUT_LISTA) {
    ScoutCand *m = NULL;
    double topo = 0.0;
    for (i = 0; i < nCand; i++) {
      double v = cand[i].pontos;
      if (!cand[i].imdb[0] || cand[i].usado) continue;
      for (k = 0; k < nCand; k++) if (cand[k].usado) {
        if (cand[k].sem == cand[i].sem) v -= 0.45;
        if (cand[k].nGen && cand[i].nGen && cand[k].gen[0] == cand[i].gen[0]) v -= 0.2;
      }
      if (!m || v > topo) { m = &cand[i]; topo = v; }
    }
    if (!m) break;
    m->usado = 1;
    if (!deMetaTmdb(m->bruto, m->bruto + strlen(m->bruto), m->serie ? "series" : "movie", &saida[nOut])) continue;
    snprintf(saida[nOut].tipo, sizeof saida[nOut].tipo, "%s", m->serie ? "series" : "movie");
    snprintf(saida[nOut].imdb, sizeof saida[nOut].imdb, "%s", m->imdb);
    saida[nOut].ranking = nOut + 1;
    snprintf(mot[nOut].de, sizeof mot[nOut].de, "%s", sem[m->sem].titulo);
    mot[nOut].tipo = 0;
    if (sem[m->sem].titulo[0]) {
      for (k = 0; k < nOps && strcmp(ops[k].id, sem[m->sem].id); k++) {}
      // Saved for later (weight 2) is neither liked nor watched: no title to name.
      mot[nOut].tipo = k == nOps ? 2 : ops[k].peso >= 3.0 ? 1 : 0;
    }
    nOut++;
  }
  *completo = 1;
  printf("[scout] %d candidates, %d read, %d picked, %d genres, %d keywords\n", nCand, nFim, nOut, nGen, nKw);
fim:
  fflush(stdout);
  for (i = 0; i < nCand; i++) free(cand[i].bruto);
  free(fora); free(recs); free(regs); free(ops); free(sem); free(cand); free(gen); free(kw); free(vistos);
  return nOut;
}

typedef struct { NvPerfilSessao sessao; int perfil; } ScoutPedido;

static void *fioScout(void *u) {
  ScoutPedido *pd = u;
  CatItem *tmp = calloc(SCOUT_LISTA, sizeof *tmp);
  DescScoutMotivo *mot = calloc(SCOUT_LISTA, sizeof *mot);
  int n = 0, completo = 0, poucos = 0;
  if (tmp && mot && descSessaoVincular(pd->sessao)) n = scoutCalcular(tmp, mot, pd->perfil, &completo, &poucos);
  // A profile switch in the middle makes the result belong to nobody.
  if (!descSessaoAtual()) { n = 0; completo = 0; }
  pthread_mutex_lock(&scoutTrava);
  if (tmp && mot && n > 0) {
    memcpy(scoutItens, tmp, sizeof *tmp * (size_t)n);
    memcpy(scoutMotivos, mot, sizeof *mot * (size_t)n);
    scoutN = n;
    scoutPoucos = poucos;
    scoutVersao++;
  } else if (scoutPerfil != pd->perfil || completo) scoutN = 0;
  scoutPerfil = pd->perfil;
  // A finished run (even with too few seeds) is valid for 6 hours; a failed
  // one (no network, session dropped) retries in 10 minutes.
  scoutQuando = completo ? time(NULL) : time(NULL) - SCOUT_VALIDADE + 600;
  scoutRodando = 0;
  pthread_mutex_unlock(&scoutTrava);
  free(tmp);
  free(mot);
  free(pd);
  return NULL;
}

// Starts a recomputation when the cache is old or from another profile.
static void scoutLargar(void) {
  int perfil = perfis_ativo();
  ScoutPedido *pd;
  pthread_t fio;
  pthread_mutex_lock(&scoutTrava);
  if (scoutRodando || !desc_chave_tmdb()[0] ||
      (scoutPerfil == perfil && time(NULL) - scoutQuando < SCOUT_VALIDADE)) {
    pthread_mutex_unlock(&scoutTrava);
    return;
  }
  pd = malloc(sizeof *pd);
  if (!pd) { pthread_mutex_unlock(&scoutTrava); return; }
  pd->sessao = descSessao();
  pd->perfil = perfil;
  scoutRodando = 1;
  pthread_mutex_unlock(&scoutTrava);
  if (pthread_create(&fio, NULL, fioScout, pd) == 0) pthread_detach(fio);
  else {
    pthread_mutex_lock(&scoutTrava);
    scoutRodando = 0;
    pthread_mutex_unlock(&scoutTrava);
    free(pd);
  }
}

static int scoutOcupado(void) {
  int r;
  pthread_mutex_lock(&scoutTrava);
  r = scoutRodando;
  pthread_mutex_unlock(&scoutTrava);
  return r;
}

static int scoutCopiar(CatItem *dst, int max) {
  int n = 0;
  pthread_mutex_lock(&scoutTrava);
  if (scoutPerfil == perfis_ativo() && !scoutPoucos) {
    n = scoutN < max ? scoutN : max;
    if (n > 0) memcpy(dst, scoutItens, sizeof *dst * (size_t)n);
  }
  pthread_mutex_unlock(&scoutTrava);
  return n;
}

unsigned desc_scout_versao(void) {
  unsigned v;
  pthread_mutex_lock(&scoutTrava);
  v = scoutPerfil == perfis_ativo() ? scoutVersao : 0;
  pthread_mutex_unlock(&scoutTrava);
  return v;
}

int desc_scout_lista(CatItem *dst, DescScoutMotivo *mot, int max) {
  int n = 0;
  pthread_mutex_lock(&scoutTrava);
  if (scoutPerfil == perfis_ativo()) {
    n = scoutN < max ? scoutN : max;
    if (n > 0) {
      memcpy(dst, scoutItens, sizeof *dst * (size_t)n);
      memcpy(mot, scoutMotivos, sizeof *mot * (size_t)n);
    }
  }
  pthread_mutex_unlock(&scoutTrava);
  return n;
}

int desc_scout_refazer(void) {
  if (scoutOcupado() || !desc_chave_tmdb()[0]) return 0;
  pthread_mutex_lock(&scoutTrava);
  scoutQuando = 0;
  pthread_mutex_unlock(&scoutTrava);
  scoutLargar();
  return 1;
}

// --- one title at a time, for the Discover page ---------------------------------------
//
// Casa (2026-12-12): the mood cards come from TMDB without an IMDb id, and the library, the
// watched mark and the ratings all need one; and "I have seen it, I liked it" has to bring
// similar titles now, not at the next assembly. One short worker per request; the page polls.

#define SCOUT_IDS 12
#define SCOUT_SIM 5
static struct { long tmdb; int serie; char imdb[24]; NvPerfilSessao sessao; } scoutIds[SCOUT_IDS];
static int nScoutIds;
static CatItem scoutSim[SCOUT_SIM];
static int nScoutSim;
static char scoutSimDe[120];
static NvPerfilSessao scoutSimSessao;

typedef struct { NvPerfilSessao sessao; long tmdb; int serie, simili; unsigned bilhete; char imdb[24], titulo[120]; } ScoutTitulo;

static void scoutImdbDe(long tmdb, int serie, const char *chave, char *imdb, size_t n) {
  char url[512], *corpo;
  imdb[0] = 0;
  snprintf(url, sizeof url, "%s/%s/%ld/external_ids?api_key=%s", TMDB, serie ? "tv" : "movie", tmdb, chave);
  corpo = rede_baixar(url, 10);
  if (corpo) { js_texto(corpo, NULL, "imdb_id", imdb, n); free(corpo); }
  if (strncmp(imdb, "tt", 2)) imdb[0] = 0;
}

static void scoutBuscarSimili(ScoutTitulo *pd, const char *chave) {
  char url[512], *corpo;
  const char *p;
  CatItem *v = calloc(SCOUT_SIM, sizeof *v);
  int n = 0, tentados = 0;
  if (!v) return;
  if (pd->tmdb <= 0) pd->tmdb = scoutTmdbDe(pd->imdb, pd->serie, chave);
  snprintf(url, sizeof url, "%s/%s/%ld/recommendations?api_key=%s&language=%s&page=1", TMDB,
           pd->serie ? "tv" : "movie", pd->tmdb, chave, desc_tmdb_idioma());
  corpo = pd->tmdb > 0 ? rede_baixar(url, 10) : NULL;
  for (p = corpo ? js_array(corpo, NULL, "results") : NULL; p && n < SCOUT_SIM && tentados < 12; p = js_prox(js_fim(p))) {
    CatItem *d = &v[n];
    char imdb[24];
    if (!deMetaTmdb(p, js_fim(p), pd->serie ? "series" : "movie", d) || descOcultaNaoLancado(d)) continue;
    tentados++;
    scoutImdbDe(d->tmdb, !strcmp(d->tipo, "series"), chave, imdb, sizeof imdb);
    if (!imdb[0] || cat_historico_estado_id(imdb, d->tipo) == 1) continue;
    snprintf(d->imdb, sizeof d->imdb, "%s", imdb);
    n++;
  }
  free(corpo);
  if (nv_perfil_sessao_atual(pd->sessao)) {
    pthread_mutex_lock(&scoutTrava);
    memcpy(scoutSim, v, sizeof *v * (size_t)n);
    nScoutSim = n;
    scoutSimSessao = pd->sessao;
    snprintf(scoutSimDe, sizeof scoutSimDe, "%s", pd->titulo);
    scoutQuando = 0;   // the row of the hero is worked out again at the next assembly
    pthread_mutex_unlock(&scoutTrava);
  }
  printf("[scout] %d similar title(s)\n", n);
  fflush(stdout);
  free(v);
}

// How many episodes each season has, up to the last one aired; specials stay out.
static struct { unsigned bilhete; int n; DescScoutTemp t[SCOUT_TEMPS]; } scoutTemps;
static unsigned scoutBilhete;

static void scoutBuscarTemporadas(const ScoutTitulo *pd, const char *chave) {
  DescScoutTemp t[SCOUT_TEMPS];
  char url[512], ult[2048], *corpo = NULL;
  const char *p;
  long id = pd->tmdb > 0 ? pd->tmdb : scoutTmdbDe(pd->imdb, 1, chave);
  int n = 0, ut = 0, ue = 0;
  if (id > 0) {
    snprintf(url, sizeof url, "%s/tv/%ld?api_key=%s", TMDB, id, chave);
    corpo = rede_baixar(url, 10);
  }
  if (corpo && js_bruto(corpo, NULL, "last_episode_to_air", ult, sizeof ult) && ult[0] == '{') {
    ut = (int)js_num(ult, NULL, "season_number", 0);
    ue = (int)js_num(ult, NULL, "episode_number", 0);
  }
  for (p = corpo ? js_array(corpo, NULL, "seasons") : NULL; p && n < SCOUT_TEMPS; p = js_prox(js_fim(p))) {
    int num = (int)js_num(p, js_fim(p), "season_number", 0), eps = (int)js_num(p, js_fim(p), "episode_count", 0);
    if (num < 1 || eps < 1 || (ut > 0 && num > ut)) continue;
    if (num == ut && ue > 0 && ue < eps) eps = ue;
    t[n].num = (short)num; t[n].eps = (short)eps;
    n++;
  }
  free(corpo);
  pthread_mutex_lock(&scoutTrava);
  if (pd->bilhete == scoutBilhete) {   // a newer question is not answered with an older series
    memcpy(scoutTemps.t, t, sizeof t[0] * (size_t)n);
    scoutTemps.n = n;
    scoutTemps.bilhete = pd->bilhete;
  }
  pthread_mutex_unlock(&scoutTrava);
}

static void *fioScoutTitulo(void *u) {
  ScoutTitulo *pd = u;
  char chave[80];
  snprintf(chave, sizeof chave, "%s", desc_chave_tmdb());
  if (descSessaoVincular(pd->sessao)) {
    if (pd->bilhete) scoutBuscarTemporadas(pd, chave);
    else if (pd->simili) { if (chave[0]) scoutBuscarSimili(pd, chave); }
    else {
      char imdb[24] = "";
      if (chave[0]) scoutImdbDe(pd->tmdb, pd->serie, chave, imdb, sizeof imdb);
      pthread_mutex_lock(&scoutTrava);
      if (nScoutIds < SCOUT_IDS) {   // the page never has more than this in flight
        scoutIds[nScoutIds].tmdb = pd->tmdb; scoutIds[nScoutIds].serie = pd->serie;
        scoutIds[nScoutIds].sessao = pd->sessao;
        snprintf(scoutIds[nScoutIds].imdb, sizeof scoutIds[0].imdb, "%s", imdb);
        nScoutIds++;
      }
      pthread_mutex_unlock(&scoutTrava);
    }
  }
  free(pd);
  return NULL;
}

static int scoutTituloLargar(const char *imdb, long tmdb, int serie, const char *titulo, int simili, unsigned bilhete) {
  ScoutTitulo *pd = calloc(1, sizeof *pd);
  pthread_t fio;
  if (!pd) return 0;
  pd->sessao = nv_perfil_sessao_ler();
  pd->tmdb = tmdb; pd->serie = serie; pd->simili = simili; pd->bilhete = bilhete;
  snprintf(pd->imdb, sizeof pd->imdb, "%s", imdb ? imdb : "");
  snprintf(pd->titulo, sizeof pd->titulo, "%s", titulo ? titulo : "");
  if (pthread_create(&fio, NULL, fioScoutTitulo, pd) != 0) { free(pd); return 0; }
  pthread_detach(fio);
  return 1;
}

int desc_scout_id_pedir(long tmdb, int serie) { return tmdb > 0 && scoutTituloLargar("", tmdb, serie, "", 0, 0); }
int desc_scout_similares_pedir(const char *imdb, long tmdb, int serie, const char *titulo) {
  return scoutTituloLargar(imdb, tmdb, serie, titulo, 1, 0);
}

int desc_scout_id_ler(long *tmdb, int *serie, char *imdb, size_t n) {
  int r = 0;
  pthread_mutex_lock(&scoutTrava);
  while (nScoutIds > 0 && !r) {
    r = nv_perfil_sessao_atual(scoutIds[0].sessao);
    *tmdb = scoutIds[0].tmdb; *serie = scoutIds[0].serie;
    snprintf(imdb, n, "%s", scoutIds[0].imdb);
    nScoutIds--;
    memmove(&scoutIds[0], &scoutIds[1], sizeof scoutIds[0] * (size_t)nScoutIds);
  }
  pthread_mutex_unlock(&scoutTrava);
  return r;
}

int desc_scout_similares_ler(CatItem *v, int max, char *de, size_t n) {
  int q = 0;
  pthread_mutex_lock(&scoutTrava);
  if (nScoutSim > 0 && nv_perfil_sessao_atual(scoutSimSessao)) {
    q = nScoutSim < max ? nScoutSim : max;
    memcpy(v, scoutSim, sizeof *v * (size_t)q);
    snprintf(de, n, "%s", scoutSimDe);
  }
  nScoutSim = 0;
  pthread_mutex_unlock(&scoutTrava);
  return q;
}

unsigned desc_scout_temporadas_pedir(const char *imdb, long tmdb) {
  unsigned b;
  if (!desc_chave_tmdb()[0]) return 0;
  pthread_mutex_lock(&scoutTrava);
  if (!++scoutBilhete) scoutBilhete = 1;
  b = scoutBilhete;
  pthread_mutex_unlock(&scoutTrava);
  return scoutTituloLargar(imdb, tmdb, 1, "", 0, b) ? b : 0;
}

int desc_scout_temporadas_ler(unsigned bilhete, DescScoutTemp *t, int max) {
  int n = -1;
  pthread_mutex_lock(&scoutTrava);
  if (scoutTemps.bilhete == bilhete) {
    n = scoutTemps.n < max ? scoutTemps.n : max;
    memcpy(t, scoutTemps.t, sizeof *t * (size_t)n);
  }
  pthread_mutex_unlock(&scoutTrava);
  return n;
}
