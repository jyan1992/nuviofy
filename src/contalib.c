#include "contalib.h"
#define NV_DUBLE_SESSAO
#define NV_DUBLE_CONTAPEND
#include "perfisessao.h"
#include "vistoep.h"
#include <time.h>
#include "catalogo.h"
#include "js.h"
#include "idioma.h"
#include "ajustes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

extern void salvos_remover_remoto(const char *) NV_PERFIL_OPCIONAL;
// Mach-O: an undefined weak_import does not resolve in a static link (see perfisessao.h). Weak dummy for the fixtures that do not link salvos.c; the strong definition in salvos.c overrides it in the app.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((weak)) void salvos_remover_remoto(const char *id) { (void)id; }
#endif

// It is not in catalogo.h: ctxmenu.c and trakt.c already declare it this way. Repeating the declaration instead of touching the header keeps the change inside this fix's files; its right place is catalogo.h, and that is in the report.
extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

static int (*listaOculta)(const char *id, long long ms);
static int (*vistoOculto)(const char *id, int t, int e, long long ms);
void contalib_filtros(int (*lista)(const char *id, long long ms),
                      int (*visto)(const char *id, int t, int e, long long ms)) {
  listaOculta = lista;
  vistoOculto = visto;
}

static ContaLibItem *itens;
static int nItens;
static ContaVisto *vistos;
static int nVistos;
// Only the SWAP of the watched vector and the copy of the seeds (discovery thread) go through here. The rest of this module belongs to the main thread.
static pthread_mutex_t vistosTrava = PTHREAD_MUTEX_INITIALIZER;
static unsigned vistosRev;
// When (s, wall clock) the watched items were last pulled SUCCESSFULLY. 0 = never in this session: the watched items live only in memory.
static time_t vistosPuxadoEm;
static int temConta;

// Reconciliation mark. `marcaCatN` starts at -1 on purpose: a catalogue with zero items is a real state (startup without cache), and -1 guarantees that the first check against the already published catalogue is not mistaken for "equal".
static int aplicado, marcaIdx = -1, marcaCatN = -1;
static char marcaId[24];

// ---------------------------------------------------------------- leitura

static const char *tipoBase(const char *t) {
  if (t && (!strcmp(t, "series") || !strcmp(t, "show") || !strcmp(t, "tv")))
    return "series";
  return "movie";
}

static int contarLinhas(const char *json) {
  const char *p;
  int k = 0;
  for (p = js_raiz_array(json); p; p = js_prox(js_fim(p))) k++;
  return k;
}

// `added_at` arrives in two forms. The web does `Number(row.added_at)` and falls back to Date.now() when it is not finite, so it expects a NUMBER; but the same column comes out of Postgres as an ISO timestamp in several RPCs of this server (the `watched_at` and the progress's `updated_at` already forced js_ms_iso to exist). Reading both costs one comparison and avoids a silently scrambled order.
static long long instante(const char *ini, const char *fim, const char *chave) {
  char t[48];
  double d;
  if (js_texto(ini, fim, chave, t, sizeof t)) {
    // QUOTED VALUE: the order of these two tests matters. js_num skips the opening quote and calls atof, so for "2026-09-01T10:00:00+00:00" it returns 2026: an instant from 1970 disguised as success, which would come out as a scrambled order with no error. Asking first whether the value is text, and only then what it looks like, is what separates the two cases.
    if (strchr(t, '-') || strchr(t, 'T') || strchr(t, ' ')) return js_ms_iso(t);
    d = atof(t);
  } else {
    d = js_num(ini, fim, chave, 0.0);
  }
  if (d <= 0.0) return 0;
  // Less than 1e12 is SECONDS, not milliseconds: the same rule that syncprog.c applies to `last_watched`, and for the same reason: 1e12 ms is September 2001, so any value below that only makes sense in seconds.
  return (long long)(d < 1e12 ? d * 1000.0 : d);
}

// "Filme · Drama · Crime". The genres are translated through the pointer set by contalib_definir_genero (desc_genero_pt lives in descoberta.c, and calling it directly would drag the whole discovery into this module and the test). Whoever draws the line (the detail) already receives ready text from several sources in English.
static ContaLibGeneroFn generoFn;
void contalib_definir_genero(ContaLibGeneroFn f) { generoFn = f; }

static void comporGenero(char *dst, size_t tam, const char *tipo,
                         const char *ini, const char *fim) {
  char cru[600];
  const char *p;
  int k;
  // GOES THROUGH i18n() LIKE EVERY TYPE LABEL. This field goes straight to the screen (CatItem.genero, the line "Programa de TV · Drama"), and the translation that exists in catalogo.c only runs on the PACKAGE catalogue, when reading extra.txt: an item coming from the ACCOUNT does not pass through there. With the app in English the line said "TV Show" for package titles and "Programa de TV" for account ones, on the same home. It is the half of #23 that the 1.0.28 fix did not reach.
  k = snprintf(dst, tam, "%s",
               i18n(strcmp(tipo, "series") ? "Filme" : "Programa de TV"));
  if (k < 0 || (size_t)k + 1 >= tam) return;
  if (!js_bruto(ini, fim, "genres", cru, sizeof cru)) return;
  for (p = cru; *p;) {
    const char *a;
    int q;
    while (*p && *p != '"') p++;
    if (!*p) break;
    a = ++p;
    while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
    if (p > a) {
      // Casa (2026-12-15): each genre in the interface language, like the package catalogue (catalogo.c).
      char g[64];
      // Casa (2026-12-19): decoded, not copied raw: an escaped genre ("Variet\u00e0") showed its escape on screen.
      // An element cut by the 600-byte raw buffer decodes to nothing: skip it instead of writing an empty " · ".
      if (!js_cadeia_curta(a - 1, g, sizeof g) || !g[0]) { if (*p) p++; continue; }
      q = snprintf(dst + k, tam - (size_t)k, " · %s", generoFn ? generoFn(g) : g);
      if (q < 0 || (size_t)(k + q) + 1 >= tam) { dst[tam - 1] = 0; return; }
      k += q;
    }
    if (*p) p++;
  }
}

// Where the line `v` enters a vector that already has `k` of `cap` slots: -2 when the title is already there and the stored copy is as new as it; the index of the slot to overwrite when the title repeats (a page overlapping the previous one) or when the vector is full and `v` is newer than the OLDEST stored one; -1 when there is no room for it.
//
// THE OLD ONE LEAVES, NEVER THE NEW ONE. This was the defect in the Owlphibia29 issue ("the counter never went past 205; what I just added does not appear"): the cap cut the reply in THE ORDER IN WHICH THE SERVER ANSWERS, which is no contract at all, and the newly saved title was exactly the one left out.
static int vagaPara(const ContaLibItem *novo, int k, int cap,
                    const ContaLibItem *v) {
  int i, velho = -1;
  for (i = 0; i < k; i++)
    if (!strcmp(novo[i].id, v->id))
      return novo[i].addedMs >= v->addedMs ? -2 : i;
  if (k < cap) return k;
  for (i = 0; i < k; i++)
    if (velho < 0 || novo[i].addedMs < novo[velho].addedMs) velho = i;
  return (velho >= 0 && v->addedMs > novo[velho].addedMs) ? velho : -1;
}

// Full art URL or none (#361): a prefix cut by js_texto is a silent 404. Without it, montarItem falls back to metahub by id; the log says which.
static void urlInteira(const char *p, const char *f, const char *chave,
                       char *dst, size_t tam, const char *id) {
  char v[NV_ARTE_URL_MAX + 1];
  size_t n;
  dst[0] = 0;
  if (!js_texto(p, f, chave, v, sizeof v)) return;
  n = strlen(v);
  if (n >= tam) {
    printf("[contalib] %s de %s tem %s%zu bytes e o campo guarda %zu: descartada, "
           "nao cortada (#361)\n", chave, id, n + 1 >= sizeof v ? ">=" : "", n, tam - 1);
    fflush(stdout);
    return;
  }
  memcpy(dst, v, n + 1);
}

int contalib_ler_biblioteca(const char *json) {
  ContaLibItem *novo;
  ContaLibItem linha;
  const char *p;
  int *seq;
  int total, cap, k = 0, lidas = 0, fora = 0, i, j;

  total = contarLinhas(json);
  // RULE 1 OF SECTION 1.6, and it is the reason this function returns -1 instead of 0. An empty reply with a stored list replaces NOTHING: it may be the wrong profile, a badly handled 401 or the server being down, and swapping a good list for nothing is the only failure in this area the person cannot undo.
  if (total < 1) return nItens > 0 ? -1 : 0;
  // READS ALL THE LINES and keeps the CONTALIB_MAX most recent. The vector is the size of the cap, not of the reply: memory stays bounded by CONTALIB_MAX, and the whole reply is already in the body that sync.c downloaded (limited by CONTALIB_PAGINAS pages).
  cap = total > CONTALIB_MAX ? CONTALIB_MAX : total;
  novo = (ContaLibItem *)calloc((size_t)cap, sizeof *novo);
  seq = (int *)calloc((size_t)cap, sizeof *seq);
  if (!novo || !seq) { free(novo); free(seq); return -1; }

  for (p = js_raiz_array(json); p; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    ContaLibItem *d = &linha;
    char t[24];
    int vaga;
    // CLEARS THE LINE on each pass. The next line must not inherit the fields it does not bring itself. The real case is a poster: a line with no content_id but with a poster, followed by a line with content_id and no poster, and the title appeared with its neighbour's art.
    memset(d, 0, sizeof *d);
    if (!js_texto(p, f, "content_id", d->id, sizeof d->id)) continue;
    snprintf(d->tipo, sizeof d->tipo, "%s",
             tipoBase(js_texto(p, f, "content_type", t, sizeof t) ? t : NULL));
    if (!js_texto(p, f, "name", d->titulo, sizeof d->titulo))
      js_texto(p, f, "title", d->titulo, sizeof d->titulo);
    urlInteira(p, f, "poster", d->poster, sizeof d->poster, d->id);
    urlInteira(p, f, "background", d->backdrop, sizeof d->backdrop, d->id);
    js_texto(p, f, "release_info", d->meta, sizeof d->meta);
    comporGenero(d->genero, sizeof d->genero, d->tipo, p, f);
    // imdb_rating comes as 0..10 (and sometimes as a string; js_num accepts both). CatItem.nota is a percentage, which is what the detail's seal draws.
    d->nota = (int)(js_num(p, f, "imdb_rating", 0.0) * 10.0 + 0.5);
    if (d->nota < 0 || d->nota > 100) d->nota = 0;
    d->addedMs = instante(p, f, "added_at");
    // `poster_shape` and `addon_base_url` are READ by the web and have no place to live here: the library grid is fixed 2:3 (NV_BIB_POSTER_H) and the detail asks sources of all installed addons, not of just one. Recorded so the next person does not think they were forgotten.
    lidas++;
    vaga = vagaPara(novo, k, cap, d);
    if (vaga == -2) continue;                 // repetida, e a guardada vale
    if (vaga == -1) { fora++; continue; }     // older than all the stored ones
    if (vaga < k && strcmp(novo[vaga].id, d->id)) fora++;   // desalojou a mais velha
    novo[vaga] = *d;
    seq[vaga] = lidas;
    if (vaga == k) k++;
  }
  if (k < 1) { free(novo); free(seq); return nItens > 0 ? -1 : 0; }
  if (fora > 0)
    printf("[contalib] biblioteca da conta tem %d itens; guardando os %d mais "
           "recentes (teto %d)\n", k + fora, k, CONTALIB_MAX);

  // Order by `added_at` descending. The library's "Ordenar" selector has "Ordem da lista" as the default, and without this that order would be whatever the server happened to return, which is no contract at all. A tie (both without `added_at`) keeps the order in which the lines arrived.
  //
  // SORTS INDICES, not the items. With the cap at 500, an insertion over the vector of items would move up to ~90 MB of struct per sync cycle on this TV; over integers it is ~60 thousand swaps of 4 bytes, and the items are copied only once.
  {
    int *ord = (int *)malloc(sizeof(int) * (size_t)k);
    ContaLibItem *ordenado = (ContaLibItem *)malloc(sizeof *ordenado * (size_t)k);
    if (ord && ordenado) {
      for (i = 0; i < k; i++) ord[i] = i;
      for (i = 1; i < k; i++) {
        int v = ord[i];
        for (j = i - 1; j >= 0 && (novo[ord[j]].addedMs < novo[v].addedMs
                                   || (novo[ord[j]].addedMs == novo[v].addedMs
                                       && seq[ord[j]] > seq[v])); j--)
          ord[j + 1] = ord[j];
        ord[j + 1] = v;
      }
      for (i = 0; i < k; i++) ordenado[i] = novo[ord[i]];
      free(novo);
      novo = ordenado;
      ordenado = NULL;
    }
    free(ord);
    free(ordenado);
  }
  free(seq);

  // A complete replacement removes only titles previously supplied by this
  // account snapshot. Local-only saves and unrelated provider bits survive.
  if (ajustes_fonte_traz_conta(ajustes_fonte_biblioteca()))
    for (i = 0; i < nItens; i++) {
      for (j = 0; j < k; j++) if (!strcmp(itens[i].id, novo[j].id)) break;
      if (j == k) {
        // A PENDING '+' of the list on this TV wins over the removal from the local mirror until it goes up: without this the snapshot erased a saved item made here.
        if (contapend_lista_pendente && contapend_lista_pendente(itens[i].id)) continue;
        int idx = cat_indice_por_imdb(itens[i].id);
        if (idx >= 0) cat_definir_na_lista(idx, 0);
        if (salvos_remover_remoto) salvos_remover_remoto(itens[i].id);
      }
    }
  free(itens);
  itens = novo;
  nItens = k;
  temConta = 1;
  // Forces a new application: the list changed, and the old mark speaks of the catalogue as it was for the previous list.
  aplicado = 1;
  marcaCatN = -1;
  marcaIdx = -1;
  printf("[contalib] biblioteca da conta: %d itens\n", k);
  return k;
}

int contalib_ler_vistos(const char *json) {
  ContaVisto *novo;
  const char *p;
  int total, k = 0;

  total = contarLinhas(json);
  if (total < 1) return nVistos > 0 ? -1 : 0;
  if (total > CONTALIB_VISTO_MAX) total = CONTALIB_VISTO_MAX;
  novo = (ContaVisto *)calloc((size_t)total, sizeof *novo);
  if (!novo) return -1;

  for (p = js_raiz_array(json); p && k < total; p = js_prox(js_fim(p))) {
    const char *f = js_fim(p);
    ContaVisto *d = &novo[k];
    char t[24];
    memset(d, 0, sizeof *d);   // mesma razao da leitura de biblioteca
    if (!js_texto(p, f, "content_id", d->id, sizeof d->id)) continue;
    snprintf(d->tipo, sizeof d->tipo, "%s",
             tipoBase(js_texto(p, f, "content_type", t, sizeof t) ? t : NULL));
    d->temporada = (int)js_num(p, f, "season", 0.0);
    d->episodio  = (int)js_num(p, f, "episode", 0.0);
    d->vistoMs   = instante(p, f, "watched_at");
    k++;
  }
  if (k < 1) { free(novo); return nVistos > 0 ? -1 : 0; }
  pthread_mutex_lock(&vistosTrava);
  if (k != nVistos || !vistos || memcmp(novo, vistos, sizeof *novo * (size_t)k))
    vistosRev++;
  free(vistos);
  vistos = novo;
  nVistos = k;
  vistosPuxadoEm = time(NULL);
  pthread_mutex_unlock(&vistosTrava);
  printf("[contalib] vistos da conta: %d linhas\n", k);
  return k;
}

int contalib_n(void) { return nItens; }
const ContaLibItem *contalib_item(int i) {
  return (i >= 0 && i < nItens) ? &itens[i] : NULL;
}
int contalib_n_vistos(void) { return nVistos; }
unsigned contalib_vistos_revisao(void) { return vistosRev; }
const ContaVisto *contalib_visto(int i) {
  return (i >= 0 && i < nVistos) ? &vistos[i] : NULL;
}
int contalib_tem_conta(void) { return temConta && nItens > 0; }

// ---------------------------------------------------------------- catalogo

static void montarItem(CatItem *d, const ContaLibItem *s) {
  memset(d, 0, sizeof *d);
  // CatItem.imdb has 64 since #37 (channel id is long); ContaLibItem.id has 24, so it fits whole and the `%.15s` that cut here is gone.
  snprintf(d->imdb, sizeof d->imdb, "%s", s->id);
  snprintf(d->tipo, sizeof d->tipo, "%.7s", s->tipo);
  snprintf(d->titulo, sizeof d->titulo, "%s", s->titulo);
  snprintf(d->genero, sizeof d->genero, "%s", s->genero);
  snprintf(d->meta, sizeof d->meta, "%s", s->meta);
  d->nota = s->nota;
  d->naLista = 1;
  d->listaFontes = 1u << AJ_SALVOS_LOCAL;
  if (s->poster[0]) snprintf(d->poster, sizeof d->poster, "%s", s->poster);
  if (s->backdrop[0]) snprintf(d->backdrop, sizeof d->backdrop, "%s", s->backdrop);
  snprintf(d->backdropCatalogo, sizeof d->backdropCatalogo, "%s", d->backdrop);
  if (strstr(d->backdrop, "image.tmdb.org/t/p/"))
    snprintf(d->backdropTmdb, sizeof d->backdropTmdb, "%s", d->backdrop);
  // Fallback art by IMDb id, the same way trakt_lista does it, and for the same reason, with the same size: "medium" and not "small", because metahub serves poster/small as WEBP and this TV's libSDL2_image does not load libwebp. With "small" the card never decodes and the cache does not store the failure, so every frame retries.
  //
  // Only for an IMDb id: the account may store an addon item with its own id (kitsu, anime), and metahub does not answer for those. Building the URL that way would give a 404 per frame instead of a card with no art.
  if (!strncmp(s->id, "tt", 2)) {
    if (!d->poster[0])
      snprintf(d->poster, sizeof d->poster,
               "https://images.metahub.space/poster/medium/%.15s/img", s->id);
    if (!d->backdrop[0])
      snprintf(d->backdrop, sizeof d->backdrop,
               "https://images.metahub.space/background/medium/%.15s/img", s->id);
    snprintf(d->logo, sizeof d->logo,
             "https://images.metahub.space/logo/medium/%.15s/img", s->id);
  }
}

int contalib_aplicar_catalogo(void) {
  char faltam[CONTALIB_MAX];
  int i, marcados = 0, nFaltam = 0, ultimo = -1;

  if (nItens < 1) return 0;
  if (!ajustes_fonte_traz_conta(ajustes_fonte_biblioteca())) return 0;
  // An empty catalogue does not accept additions (cat_acrescentar_lote refuses with n<1) and has nowhere to mark. Leaving here, without touching the mark, makes the reconciliation try again as soon as the catalogue exists.
  if (cat_n() < 1) return 0;

  memset(faltam, 0, sizeof faltam);
  for (i = 0; i < nItens && i < CONTALIB_MAX; i++) {
    int k;
    // REMOVED ON THIS TV and not yet reflected in the account (contapend.h): the remote line does not re-mark. Without this the title came back in the next cycle.
    if (listaOculta && listaOculta(itens[i].id, itens[i].addedMs)) continue;
    k = cat_indice_por_imdb(itens[i].id);
    if (k >= 0) { cat_definir_na_lista(k, 1); marcados++; ultimo = k; }
    else { faltam[i] = 1; nFaltam++; }
  }

  if (nFaltam > 0) {
    CatItem *novos = (CatItem *)malloc(sizeof(CatItem) * (size_t)nFaltam);
    int *idx = (int *)malloc(sizeof(int) * (size_t)nFaltam);
    if (novos && idx) {
      int q = 0, entraram;
      for (i = 0; i < nItens && i < CONTALIB_MAX; i++)
        if (faltam[i]) montarItem(&novos[q++], &itens[i]);
      entraram = cat_acrescentar_lote(novos, q, idx);
      if (entraram > 0) { marcados += entraram; ultimo = idx[entraram - 1]; }
      if (entraram < q)
        printf("[contalib] %d itens da conta nao couberam no catalogo\n",
               q - entraram);
    }
    free(novos);
    free(idx);
  }

  aplicado = 1;
  marcaCatN = cat_n();
  marcaIdx = ultimo;
  marcaId[0] = 0;
  if (ultimo >= 0 && ultimo < cat_n()) {
    const CatItem *c = cat_item(ultimo);
    if (c) snprintf(marcaId, sizeof marcaId, "%s", c->imdb);
  }
  printf("[contalib] biblioteca da conta aplicada: %d no catalogo (%d novos)\n",
         marcados, nFaltam);
  return marcados;
}

void contalib_reconciliar(void) {
  const CatItem *c;
  if (!aplicado || nItens < 1) return;
  if (cat_n() < 1) return;
  if (cat_n() != marcaCatN) { contalib_aplicar_catalogo(); return; }
  // Equal count does not prove equal catalogue: discovery may republish the same number of titles with different content. The mark is the LAST item this function touched, which is the quickest to stop matching on a change, because the added ones stay at the end of the vector.
  if (marcaIdx < 0 || marcaIdx >= cat_n()) return;
  c = cat_item(marcaIdx);
  if (c && !strcmp(c->imdb, marcaId) && (c->listaFontes & (1u << AJ_SALVOS_LOCAL))) return;
  contalib_aplicar_catalogo();
}

int contalib_vistos_do_titulo(const char *id, int *desmarcados) {
  int i, k = 0, d = 0;
  if (desmarcados) *desmarcados = 0;
  if (!id || !id[0]) return 0;
  pthread_mutex_lock(&vistosTrava);
  for (i = 0; i < nVistos; i++) {
    if (vistos[i].episodio <= 0 || strcmp(vistos[i].id, id)) continue;
    k++;
    if (vistoep_estado(id, vistos[i].temporada, vistos[i].episodio) == 0) d++;
  }
  pthread_mutex_unlock(&vistosTrava);
  if (desmarcados) *desmarcados = d;
  return k;
}

// Titles with a struck-through line in the same pull get their own line in the log. The rest goes only into the total: it is diagnostic log, not a report.
#define CL_BARRADOS_LOG 6

int contalib_aplicar_vistos(void) {
  struct { char id[24]; VistoFonte f; } barrado[CL_BARRADOS_LOG];
  VistoFonte total;
  int i, j, k = 0, ke = 0, nBarrado = 0, jornal = 0;
  memset(&total, 0, sizeof total);
  for (i = 0; i < nVistos; i++) {
    if (!vistos[i].id[0]) continue;
    // UNMARKED ON THIS TV after this line: it does not re-mark (contapend.h).
    if (vistoOculto && vistoOculto(vistos[i].id, vistos[i].temporada,
                                   vistos[i].episodio, vistos[i].vistoMs)) {
      jornal++;
      continue;
    }
    // EPISODE LINE GOES TO THE EPISODE MAP, not to the title history. `season` and `episode` have always come in this reply (PLANO-CONTA-SYNC.md section 1.5) and were read and discarded here: the `continue` below skipped the whole line. That is why the app never knew which episodes the person watched, only which SERIES.
    if (vistos[i].temporada > 0 || vistos[i].episodio > 0) {
      // Watched intent remains in the journal after confirmation and pruning.
      // Its gate above rejects stale rows; vistoep_fonte also checks the
      // separate unmark evidence when that gate is absent or has no entry.
      // Only a watched_at newer than the gesture can mark the episode again.
      VistoFonte um;
      memset(&um, 0, sizeof um);
      int estado = contapend_estado ?
          contapend_estado(vistos[i].id, vistos[i].tipo, vistos[i].temporada, vistos[i].episodio,
                           vistos[i].vistoMs, -1) : 1;
      if (estado < 0) estado = 1;
      vistoep_fonte(vistos[i].id, vistos[i].temporada, vistos[i].episodio,
                    estado, vistos[i].vistoMs, &um);
      if (!estado) um.bloqueados++;
      total.vistos += um.vistos;
      total.venceu += um.venceu;
      if (um.bloqueados) {
        total.bloqueados++;
        for (j = 0; j < nBarrado && strcmp(barrado[j].id, vistos[i].id); j++) {}
        if (j == nBarrado && nBarrado < CL_BARRADOS_LOG) {
          memset(&barrado[j], 0, sizeof barrado[j]);
          snprintf(barrado[j].id, sizeof barrado[j].id, "%s", vistos[i].id);
          nBarrado++;
        }
        if (j < nBarrado) {
          VistoFonte *f = &barrado[j].f;
          if (f->bloqueados < VE_FONTE_PARES) f->par[f->bloqueados] = um.par[0];
          f->bloqueados++;
        }
        continue;
      }
      ke++;
      continue;
    }
    cat_historico_definir_id(vistos[i].id, vistos[i].tipo, 1);
    k++;
  }
  if (k) printf("[visto] marcado por conta-importacao pos=0 dur=0 assistido=0s n=%d titulos (sem reproducao local)\n", k);
  if (ke) printf("[visto] marcado por conta-importacao pos=0 dur=0 assistido=0s n=%d episodios (sem reproducao local)\n", ke);
  // THE LOG PER SOURCE (vistoep.h). The account speaks of ALL titles in one pull, and this pull runs every cycle: one total line, and one per title ONLY where something was blocked. That is where you read "the account still thinks it was watched".
  if (ke || total.bloqueados || total.venceu || jornal) {
    printf("[vistoep] conta: +%d episodios (bloqueados %d; remoto mais novo %d)",
           total.vistos, total.bloqueados, total.venceu);
    if (jornal) printf(" | %d seguros pelo jornal (intencao de visto preservada)", jornal);
    printf("\n");
  }
  for (j = 0; j < nBarrado; j++) {
    char quais[VE_FONTE_PARES * 10 + 8];
    size_t u = 0;
    int q, lim = barrado[j].f.bloqueados < VE_FONTE_PARES ? barrado[j].f.bloqueados
                                                          : VE_FONTE_PARES;
    quais[0] = 0;
    for (q = 0; q < lim && u + 12 < sizeof quais; q++)
      u += (size_t)snprintf(quais + u, sizeof quais - u, " T%dE%d",
                            barrado[j].f.par[q].temporada, barrado[j].f.par[q].episodio);
    printf("[vistoep] %s: conta bloqueados %d:%s%s\n", barrado[j].id,
           barrado[j].f.bloqueados, quais, barrado[j].f.bloqueados > lim ? " ..." : "");
  }
  fflush(stdout);
  return k;
}

void contalib_esquecer(void) {
  free(itens);
  itens = NULL;
  nItens = 0;
  pthread_mutex_lock(&vistosTrava);
  free(vistos);
  vistos = NULL;
  nVistos = 0;
  vistosPuxadoEm = 0;
  vistosRev++;
  pthread_mutex_unlock(&vistosTrava);
  temConta = 0;
  aplicado = 0;
  marcaIdx = -1;
  marcaCatN = -1;
  marcaId[0] = 0;
}

// ------------------------------------------------- sementes do "a seguir"

static int porSerieEpisodio(const void *a, const void *b) {
  const ContaVisto *x = a, *y = b;
  int c = strcmp(x->id, y->id);
  if (c) return c;
  if (x->temporada != y->temporada) return x->temporada < y->temporada ? -1 : 1;
  if (x->episodio != y->episodio) return x->episodio < y->episodio ? -1 : 1;
  return 0;
}

static int maisRecente(const void *a, const void *b) {
  const ContaSemente *x = a, *y = b;
  if (x->vistoMs != y->vistoMs) return x->vistoMs > y->vistoMs ? -1 : 1;
  return strcmp(x->id, y->id);
}

int contalib_sementes_de(const ContaVisto *v, int n, ContaSemente *saida, int max,
                         int doMaisAlto) {
  ContaVisto *ep;
  ContaSemente *todas;
  int i, nEp = 0, nS = 0;
  if (!v || n < 1 || !saida || max < 1) return 0;
  ep = (ContaVisto *)malloc(sizeof *ep * (size_t)n);
  todas = (ContaSemente *)malloc(sizeof *todas * (size_t)n);
  if (!ep || !todas) { free(ep); free(todas); return 0; }
  // EPISODE LINES ONLY. The whole-title line (season/episode 0) says "the work was watched", not where the person stopped. The content_type does not count: a line with season and episode is an episode, however it is labelled.
  for (i = 0; i < n; i++)
    if (v[i].id[0] && v[i].temporada > 0 && v[i].episodio > 0)
      ep[nEp++] = v[i];
  qsort(ep, (size_t)nEp, sizeof *ep, porSerieEpisodio);
  for (i = 0; i < nEp; ) {
    int j = i, a, prox, k;
    while (j < nEp && !strcmp(ep[j].id, ep[i].id)) j++;
    // [i, j) is one series, in season/episode order. The anchor: the highest (the last of the group), or the most recent watched one; on a tie, the highest.
    a = j - 1;
    if (!doMaisAlto)
      for (k = i; k < j; k++) if (ep[k].vistoMs >= ep[a].vistoMs) a = k;
    prox = ep[a].episodio + 1;
    // Skips what was already watched in the same season, after the anchor.
    for (k = a + 1; k < j && ep[k].temporada == ep[a].temporada; k++)
      if (ep[k].episodio == prox) prox++;
    snprintf(todas[nS].id, sizeof todas[nS].id, "%s", ep[a].id);
    todas[nS].temporada = ep[a].temporada;
    todas[nS].episodio = prox;
    todas[nS].vistoMs = ep[a].vistoMs;
    nS++;
    i = j;
  }
  qsort(todas, (size_t)nS, sizeof *todas, maisRecente);
  if (nS > max) nS = max;
  memcpy(saida, todas, sizeof *todas * (size_t)nS);
  free(ep);
  free(todas);
  return nS;
}

int contalib_visto_supera(const char *id, int temporada, int episodio, long long ms, int doMaisAlto) {
  int i, sim = 0;
  if (!id || !id[0]) return 0;
  pthread_mutex_lock(&vistosTrava);
  for (i = 0; vistos && i < nVistos && !sim; i++) {
    const ContaVisto *v = &vistos[i];
    if (v->temporada <= 0 || v->episodio <= 0 || v->vistoMs <= ms || strcmp(v->id, id)) continue;
    sim = !doMaisAlto || v->temporada > temporada ||
          (v->temporada == temporada && v->episodio >= episodio);
  }
  pthread_mutex_unlock(&vistosTrava);
  return sim;
}

int contalib_sementes_a_seguir(ContaSemente *saida, int max, int doMaisAlto) {
  int n;
  pthread_mutex_lock(&vistosTrava);
  // -1: watched items never pulled in this session, or the last good pull is old. "No seed" (0) and "don't know" (-1) are different things: with another source linked, seeding from an old snapshot revives what was already watched.
  if (!vistos || !vistosPuxadoEm ||
      time(NULL) - vistosPuxadoEm > CONTALIB_VISTOS_VALIDADE_S) {
    pthread_mutex_unlock(&vistosTrava);
    return -1;
  }
  n = contalib_sementes_de(vistos, nVistos, saida, max, doMaisAlto);
  pthread_mutex_unlock(&vistosTrava);
  return n;
}
