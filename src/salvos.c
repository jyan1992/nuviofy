// Local "Saved" list. See the long note in salvos.h, in particular why
// it exists (without Trakt, the "+" saved nothing) and why it is not a
// fourth library surface.
#include "salvos.h"
#include "ajustes.h"
#include "dados.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// ONE FILE PER PROFILE (salvos-p<N>.txt), like the account. There was a single one
// (salvos.txt) for the whole TV: profile 2 saw and edited the list of 1. The old
// file is LEGACY: on the first reading of this version it becomes the list of the
// active profile at that moment, and only theirs (see adotarLegado).
#define SALVOS_LEGADO   "salvos.txt"
// "<profile>\t<0|1>": who received the legacy, and whether it has already gone to the account.
#define SALVOS_MIGRACAO "salvos-migracao.txt"
#define SALVOS_PERFIS_MAX 32

static int perfilSalvos = 1;
static void nomeArquivo(char *d, size_t tam, int perfil) {
  snprintf(d, tam, "salvos-p%d.txt", perfil);
}

static SalvoItem *itens;
static int nItens, capItens;

// Garante vaga para `n` itens. Cresce em blocos, dobrando, ate SALVOS_MAX.
static int garantir(int n) {
  SalvoItem *novo;
  int cap;
  if (n <= capItens) return 1;
  if (n > SALVOS_MAX) return 0;
  cap = capItens ? capItens * 2 : 64;
  while (cap < n) cap *= 2;
  if (cap > SALVOS_MAX) cap = SALVOS_MAX;
  novo = (SalvoItem *)realloc(itens, sizeof *itens * (size_t)cap);
  if (!novo) return 0;
  itens = novo;
  capItens = cap;
  return 1;
}
static int carregado;
// Goes up on every change of the list (file reading, saving, removing, forgetting).
// The Saved panel rebuilds by it, and not by count: removing one and saving another in the same frame
// would leave the count the same.
static unsigned revisao;
unsigned salvos_revisao(void) { return revisao; }

// Reconciliation mark, the same as contalib.c: how many items the catalog had and
// WHICH was the last item we touched. The same count does not prove the same
// catalog: discovery republishes the same number of titles with different content.
static int  marcaCatN = -1;
static int  marcaIdx  = -1;
static char marcaId[24];

// ":<digits>:<digits>" and nothing more. A copy of ehSufixoEp in catalogo.c: linking
// catalogo.c here would drag discovery and the network into tests/salvos.sh.
static int sufixoEp(const char *r) {
  int k = 0;
  if (*r != ':') return 0;
  r++;
  while (*r >= '0' && *r <= '9') { r++; k++; }
  if (!k || *r != ':') return 0;
  r++; k = 0;
  while (*r >= '0' && *r <= '9') { r++; k++; }
  return k && !*r;
}

int salvos_mesmo_titulo(const char *a, const char *b) {
  char ka[64], kb[64];
  if (!a || !b || !a[0] || !b[0]) return 0;
  if (!strcmp(a, b)) return 1;
  salvos_id_titulo(a, ka, sizeof ka);
  salvos_id_titulo(b, kb, sizeof kb);
  return !strcmp(ka, kb);
}

void salvos_id_titulo(const char *id, char *out, size_t tam) {
  const char *c;
  size_t k;
  if (!out || tam < 1) return;
  out[0] = 0;
  if (!id) return;
  k = strlen(id);
  // The suffix is the LAST TWO ':' characters: it looks for the second-to-last one from the back forward.
  c = strrchr(id, ':');
  if (c && c > id) {
    const char *d = c - 1;
    while (d > id && *d != ':') d--;
    // What is left has to be a title id: "tt..." or "<source>:<id>".
    // "kitsu:12:1" is episode 1 of anime 12, and "kitsu" is not a title at all.
    if (*d == ':' && d > id && sufixoEp(d) &&
        (!strncmp(id, "tt", 2) || memchr(id, ':', (size_t)(d - id))))
      k = (size_t)(d - id);
  }
  if (k >= tam) k = tam - 1;
  memcpy(out, id, k);
  out[k] = 0;
}

static int acharLocal(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return -1;
  for (i = 0; i < nItens; i++)
    if (salvos_mesmo_titulo(itens[i].id, imdb)) return i;
  return -1;
}

int salvos_n(void) { return nItens; }
const SalvoItem *salvos_item(int i) {
  return (i >= 0 && i < nItens) ? &itens[i] : NULL;
}
int salvos_tem(const char *imdb) { return acharLocal(imdb) >= 0; }

// --- FILE ----------------------------------------------------------------
//
// One line per title, fields separated by TAB. It is not JSON on purpose: the
// app already has a reader (js.c) but it is for NETWORK RESPONSES, and writing a
// generator just for this file would cost more than the whole format. TAB rather than
// ";" or "|" because film titles have both and do not have tabs.
//
// A field missing when reading becomes empty, and the line stays valid: a
// future version that adds a column must not invalidate the file of whoever already uses the
// app. That is how ajustes.c protected itself (see the KEY note there).

static void gravar(void) {
  // ~1330 bytes of fields per item + margin, sized to the CURRENT list. On the
  // heap and not on the stack: the main thread's stack on webOS does not have hundreds of
  // KB to spare for a temporary buffer. It tracks sizeof(SalvoItem): with the
  // 1024 poster (#361) the old 900 would cut off the end of the list.
  size_t cap = (size_t)nItens * (sizeof(SalvoItem) + 64u) + 64u;
  char *buf = (char *)malloc(cap);
  size_t k = 0;
  int i;
  if (!buf) return;
  k += (size_t)snprintf(buf + k, cap - k, "# nuvio salvos v1\n");
  for (i = 0; i < nItens && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k, "%s\t%s\t%lld\t%d\t%s\t%s\t%s\n",
                          itens[i].id, itens[i].tipo, itens[i].quandoS,
                          itens[i].nota, itens[i].meta, itens[i].poster,
                          itens[i].titulo);
  { char nome[32];
    nomeArquivo(nome, sizeof nome, perfilSalvos);
    dados_gravar(nome, buf); }
  free(buf);
}

// Cuts the next field up to the TAB, advances `p` and returns the start. Writes NUL
// at the separator: the buffer is ours and dies at the end of salvos_iniciar.
static char *campo(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else { *p = NULL; }
  return ini;
}

static void lerBuffer(char *b);

// THE OLD LIST (salvos.txt, one file for the whole TV) GOES TO THE ACTIVE PROFILE,
// and only to it, once: it writes salvos-p<N>.txt, records who received it and
// deletes the legacy. The migration mark also says the list still needs to go up
// to the account (salvos_migracao_conta).
static int adotarLegado(void) {
  char *b, *m, marca[32];
  m = dados_ler(SALVOS_MIGRACAO);
  if (m) { free(m); return 0; }   // ja aconteceu nesta TV
  b = dados_ler(SALVOS_LEGADO);
  if (!b) return 0;
  lerBuffer(b);
  free(b);
  gravar();
  snprintf(marca, sizeof marca, "%d\t0\n", perfilSalvos);
  dados_gravar(SALVOS_MIGRACAO, marca);
  dados_apagar(SALVOS_LEGADO);
  printf("[salvos] lista antiga (%d titulos) movida para o perfil %d\n",
         nItens, perfilSalvos);
  fflush(stdout);
  return 1;
}

void salvos_iniciar(void) {
  char *b, nome[32];
  if (carregado) return;
  carregado = 1;
  nItens = 0;
  nomeArquivo(nome, sizeof nome, perfilSalvos);
  b = dados_ler(nome);
  if (!b) {
    if (adotarLegado()) revisao++;
    return;
  }
  lerBuffer(b);
  free(b);
  revisao++;
  printf("[salvos] %d titulos na lista local do perfil %d\n", nItens, perfilSalvos);
  fflush(stdout);
}

static void lerBuffer(char *b) {
  char *linha, *prox;
  for (linha = b; linha && *linha && nItens < SALVOS_MAX; linha = prox) {
    char *p, *id, *tipo, *quando, *nota, *meta, *poster, *titulo;
    char *fim = strchr(linha, '\n');
    prox = fim ? fim + 1 : NULL;
    if (fim) *fim = 0;
    if (linha[0] == '#' || !linha[0]) continue;
    p = linha;
    id     = campo(&p);
    tipo   = campo(&p);
    quando = campo(&p);
    nota   = campo(&p);
    meta   = campo(&p);
    poster = campo(&p);
    // THE TITLE IS THE LAST FIELD on purpose: it is the only one that can contain
    // anything, and being last it needs no separator after it.
    titulo = p ? p : (char *)"";
    if (strncmp(id, "tt", 2)) continue;   // a line without IMDb is no use at all
    // A FILE WRITTEN BY AN EARLIER VERSION can have the same title twice:
    // saving from the "Continue watching" card stored "tt123:1:2", and the
    // same title saved from the detail came in again as "tt123". The first one
    // (the oldest) stays; the other does not go in, and the next gravar() cleans it up.
    if (acharLocal(id) >= 0) continue;
    if (!garantir(nItens + 1)) break;
    { SalvoItem *s = &itens[nItens++];
      memset(s, 0, sizeof *s);
      salvos_id_titulo(id, s->id, sizeof s->id);
      snprintf(s->tipo, sizeof s->tipo, "%s", tipo[0] ? tipo : "movie");
      snprintf(s->meta, sizeof s->meta, "%s", meta);
      snprintf(s->poster, sizeof s->poster, "%s", poster);
      snprintf(s->titulo, sizeof s->titulo, "%s", titulo);
      s->quandoS = atoll(quando);
      s->nota = atoi(nota); }
  }
}

void salvos_perfil(int perfil) {
  if (perfil < 1) return;
  if (perfil == perfilSalvos && carregado) return;
  free(itens);
  itens = NULL;
  capItens = 0;
  nItens = 0;
  marcaCatN = marcaIdx = -1;
  marcaId[0] = 0;
  perfilSalvos = perfil;
  carregado = 0;
  revisao++;
  salvos_iniciar();
}

int salvos_perfil_atual(void) { return perfilSalvos; }

int salvos_migracao_conta(int *perfil) {
  char *m = dados_ler(SALVOS_MIGRACAO);
  int p = 0, feito = 1;
  if (!m) return 0;
  if (sscanf(m, "%d\t%d", &p, &feito) < 1) feito = 1;
  free(m);
  if (feito || p < 1) return 0;
  if (perfil) *perfil = p;
  return 1;
}

void salvos_migracao_conta_feita(void) {
  int p = 0;
  char marca[32];
  if (!salvos_migracao_conta(&p)) return;
  snprintf(marca, sizeof marca, "%d\t1\n", p);
  dados_gravar(SALVOS_MIGRACAO, marca);
}

static void (*aoDefinir)(const CatItem *ci, int salvo);
void salvos_ao_definir(void (*f)(const CatItem *ci, int salvo)) { aoDefinir = f; }

static int definir(const CatItem *ci, int salvo, int gesto) {
  int k;
  if (!ci || !ci->imdb[0]) return 0;
  // THE GESTURE GOES TO THE ACCOUNT even when the LOCAL list does not change: removing a
  // title that only the account had does not touch salvos.txt and must get there.
  if (gesto && aoDefinir) aoDefinir(ci, salvo);
  // Load on demand: if someone saves before salvos_iniciar (they should not, but the router has many
  // paths), writing over an unread list would ERASE the whole file. Reading first costs once.
  if (!carregado) salvos_iniciar();
  k = acharLocal(ci->imdb);
  if (salvo) {
    if (k >= 0) return 0;
    // FULL: the OLDEST one leaves (the first, the list is in insertion order) and
    // the new one comes in. Refusing the new one was the defect: the "+" lit up and the title
    // went nowhere.
    if (nItens >= SALVOS_MAX || !garantir(nItens + 1)) {
      if (nItens < 1) return 0;
      printf("[salvos] lista cheia (%d); saiu o mais antigo \"%s\" para "
             "\"%s\" entrar\n", nItens, itens[0].titulo, ci->titulo);
      fflush(stdout);
      memmove(&itens[0], &itens[1], sizeof(SalvoItem) * (size_t)(nItens - 1));
      nItens--;
    }
    { SalvoItem *s = &itens[nItens++];
      memset(s, 0, sizeof *s);
      // THE TITLE ID, never the episode's: the "+" on the "Continue
      // watching" card arrives with "tt123:1:2", and saved like that it did not match
      // the "tt123" of the account or of the watchlist.
      salvos_id_titulo(ci->imdb, s->id, sizeof s->id);
      snprintf(s->tipo, sizeof s->tipo, "%s", ci->tipo[0] ? ci->tipo : "movie");
      snprintf(s->titulo, sizeof s->titulo, "%s", ci->titulo);
      snprintf(s->poster, sizeof s->poster, "%s", ci->poster);
      snprintf(s->meta, sizeof s->meta, "%s", ci->meta);
      s->nota = ci->nota;
      s->quandoS = (long long)time(NULL); }
  } else {
    if (k < 0) return 0;
    // Order preserved on removal: the list is drawn in insertion order and
    // swapping the removed one with the last would reorder the panel under the finger of
    // whoever just pressed OK.
    memmove(&itens[k], &itens[k + 1],
            sizeof(SalvoItem) * (size_t)(nItens - k - 1));
    nItens--;
  }
  revisao++;
  gravar();
  return 1;
}

int salvos_definir(const CatItem *ci, int salvo) { return definir(ci, salvo, 1); }
void salvos_remover_remoto(const char *id) {
  CatItem ci = {0};
  snprintf(ci.imdb, sizeof ci.imdb, "%s", id);
  definir(&ci, 0, 0);
}

int salvos_aplicar_catalogo(void) {
  int i, marcados = 0, ultimo = -1;
  if (nItens < 1) return 0;
  // The local list is the Nuvio feed: only the LOCAL source may point its items
  // into the catalog. With Trakt/Simkl effective, the mark would come with a wrong
  // remote badge (see the note on the local list in biblioteca.c).
  if (!ajustes_fonte_traz_locais(ajustes_fonte_biblioteca())) return 0;
  // An empty catalog has nowhere to mark. Leaving without touching the mark makes the
  // reconciliation try again as soon as the catalog exists.
  if (cat_n() < 1) return 0;
  for (i = 0; i < nItens; i++) {
    int k = cat_indice_por_imdb(itens[i].id);
    if (k < 0) continue;
    cat_definir_na_lista(k, 1);
    marcados++;
    ultimo = k;
  }
  // DOES NOT ADD TO THE CATALOG, and the difference from contalib_aplicar_catalogo is
  // deliberate. There the account's items NEED to enter the catalog, otherwise the Library
  // screen would have nothing to show. Here the Saved panel draws from its OWN
  // list (title and poster are stored in the file), so inflating the catalog with 300 titles just to mark them would cost memory on this TV
  // for nothing in return. Whoever is in the catalog gets marked; whoever is not
  // appears in the panel all the same.
  marcaCatN = cat_n();
  marcaIdx = ultimo;
  marcaId[0] = 0;
  if (ultimo >= 0 && ultimo < cat_n()) {
    const CatItem *c = cat_item(ultimo);
    if (c) snprintf(marcaId, sizeof marcaId, "%s", c->imdb);
  }
  return marcados;
}

void salvos_reconciliar(void) {
  const CatItem *c;
  if (!ajustes_fonte_traz_locais(ajustes_fonte_biblioteca())) return;
  if (nItens < 1 || cat_n() < 1) return;
  if (cat_n() != marcaCatN) { salvos_aplicar_catalogo(); return; }
  if (marcaIdx < 0 || marcaIdx >= cat_n()) return;
  c = cat_item(marcaIdx);
  if (c && !strcmp(c->imdb, marcaId) && (c->listaFontes & (1u << AJ_SALVOS_LOCAL))) return;
  salvos_aplicar_catalogo();
}

// THE UNION IN A SINGLE PASS OVER THE CATALOG, with a hash table keyed by title id.
//
// The previous version was quadratic and, worse, walked the catalog again for
// each local saved item (melhorCopia) and the union already built for each marked copy
// (uniaoAchar), rereading the CatItem each time. A CatItem is over
// 15 KB: with 2000 in the catalog, each read of `imdb` is a cache and TLB miss on the
// TV's ARM, and the account reached tens of thousands per rebuild of the Saved panel (0.5 ms on the Mac, several ms on the C9). Here each
// catalog item is read ONCE and each id becomes a key once.
//
// THE RESULT IS THE SAME, in the same order, and tests/salvos.sh checks the cases:
//   - local saved: points to the FIRST copy with progress, otherwise the
//     first copy of any row (marked or not);
//   - catalog only: one entry per title, in the order of the first marked
//     copy; another marked copy only takes the place if ONLY IT has progress.
typedef struct { unsigned h; int ent; } UniaoSlot;
static UniaoSlot *tabU;
static unsigned   capTabU;
static unsigned char *progU;   // entry already points to a copy with progress
static int        capProgU;

static unsigned hashTitulo(const char *id, char *chave, size_t tam) {
  const unsigned char *p;
  unsigned h = 2166136261u;
  salvos_id_titulo(id, chave, tam);
  for (p = (const unsigned char *)chave; *p; p++) { h ^= *p; h *= 16777619u; }
  return h ? h : 1u;   // 0 marca vaga livre
}

// Title id of the union entry `e`, to check for hash collision.
static const char *idDaEntrada(const SalvosEntrada *out, int e) {
  const CatItem *c;
  if (out[e].local >= 0) return itens[out[e].local].id;
  c = cat_item(out[e].cat);
  return c ? c->imdb : "";
}

// Entry with the same key, or -1; `*vaga` receives where to insert.
static int tabAchar(const SalvosEntrada *out, unsigned h, const char *chave,
                    unsigned *vaga) {
  unsigned m = capTabU - 1, i = h & m;
  while (tabU[i].h) {
    if (tabU[i].h == h) {
      char k2[64];
      salvos_id_titulo(idDaEntrada(out, tabU[i].ent), k2, sizeof k2);
      if (!strcmp(k2, chave)) return tabU[i].ent;
    }
    i = (i + 1) & m;
  }
  *vaga = i;
  return -1;
}

int salvos_uniao(SalvosEntrada *out, int cap) {
  int i, k = 0, n = cat_n();
  int fonte = ajustes_fonte_biblioteca();
  unsigned precisa = 16;
  char chave[64];
  if (!out || cap < 1) return 0;
  // Table with at least twice the slots of the possible entries: the
  // linear probing stays short. It grows and stays (main thread only).
  while (precisa < (unsigned)(nItens + n) * 2u) precisa <<= 1;
  if (precisa > capTabU) {
    UniaoSlot *t = (UniaoSlot *)realloc(tabU, sizeof *tabU * precisa);
    if (!t) return 0;
    tabU = t; capTabU = precisa;
  }
  if (cap > capProgU) {
    unsigned char *pp = (unsigned char *)realloc(progU, (size_t)cap);
    if (!pp) return 0;
    progU = pp; capProgU = cap;
  }
  memset(tabU, 0, sizeof *tabU * capTabU);

  for (i = 0; ajustes_fonte_traz_locais(fonte) && i < nItens && k < cap; i++) {
    unsigned vaga, h = hashTitulo(itens[i].id, chave, sizeof chave);
    // An old file can have the same title twice; acharLocal finds the
    // first, and the first is the one that answers for the title.
    if (tabAchar(out, h, chave, &vaga) >= 0) {
      out[k].local = i; out[k].cat = -1; progU[k] = 0; k++;
      continue;
    }
    out[k].local = i; out[k].cat = -1; progU[k] = 0;
    tabU[vaga].h = h; tabU[vaga].ent = k;
    k++;
  }

  for (i = 0; i < n; i++) {
    const CatItem *c = cat_item(i);
    unsigned vaga, h;
    int j;
    if (!c || !c->imdb[0]) continue;
    // Local copies may supply metadata; remote rows must belong to this source.
    if (!ajustes_fonte_traz_locais(fonte) &&
        (!c->naLista || !(c->listaFontes & (1u << fonte)))) continue;
    h = hashTitulo(c->imdb, chave, sizeof chave);
    j = tabAchar(out, h, chave, &vaga);
    if (j >= 0) {
      if (out[j].local >= 0) {
        // Copy of a local saved item, marked or not: the first with progress,
        // otherwise the first.
        if (out[j].cat < 0) { out[j].cat = i; progU[j] = c->progresso > 0; }
        else if (!progU[j] && c->progresso > 0) { out[j].cat = i; progU[j] = 1; }
      } else if (c->naLista && c->progresso > 0 && !progU[j]) {
        // Second marked copy of the same title: does not become a row. If ONLY IT has
        // the progress, it becomes the copy of the row that already exists.
        out[j].cat = i; progU[j] = 1;
      }
      continue;
    }
    if (!c->naLista || !(c->listaFontes & (1u << fonte)) || k >= cap) continue;
    out[k].local = -1; out[k].cat = i; progU[k] = c->progresso > 0;
    tabU[vaga].h = h; tabU[vaga].ent = k;
    k++;
  }
  return k;
}

void salvos_esquecer(void) {
  free(itens);
  itens = NULL;
  capItens = 0;
  nItens = 0;
  marcaCatN = marcaIdx = -1;
  marcaId[0] = 0;
  revisao++;
  // ALL profiles, the legacy and the migration mark: signing out of the account on a living-room TV
  // erases the list of whoever signed out (what already went up stays in their account).
  { int p; char nome[32];
    for (p = 1; p <= SALVOS_PERFIS_MAX; p++) {
      nomeArquivo(nome, sizeof nome, p);
      dados_apagar(nome);
    } }
  dados_apagar(SALVOS_LEGADO);
  dados_apagar(SALVOS_MIGRACAO);
  // The file was deleted: reading again from empty, and lets salvos_iniciar apply
  // for the next user instead of staying stuck on "already loaded".
  carregado = 0;
}
