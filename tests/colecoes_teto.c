// #255: the account has 7 collections and ~300 folders (the reporter's Xperience: "Rows 20,
// Collections 7, Folders 296, Sources 598" in the configurator photo) and a row
// order of more than 768 items, almost all switched off. His 2.0.0 log said
// "1 alem do teto de 256", "256 pastas vindas da conta" and
// "768 na ordem da conta, 700 desligadas": both caps hit.
//
// Builds the real Home (home.c through the cwordem_home.c harness), without network.
#define main cwordem_home_fixture_main
#include "cwordem_home.c"
#undef main
#include "../src/colfileiras.h"
#include <stdarg.h>

Uint32 SDL_GetTicks(void) { return 1000; }
int addons_n(void) { return 0; }
int addons_base_desligada(const char *b) { (void)b; return 0; }   // 203-desligados
const char *addons_base(int i) { (void)i; return ""; }
const char *addons_id_manifesto(int i) { (void)i; return ""; }
const char *sessao_usuario(void) { return "account-255"; }

#define ADDON "app.xperience.t"
// Base with the size of the Xperience's (~370 characters, JWT in the path).
static char base[400];

static char *buf; static size_t nBuf, capBuf;
static void put(const char *fmt, ...) {
  va_list ap; va_start(ap, fmt);
  char tmp[1024]; int n = vsnprintf(tmp, sizeof tmp, fmt, ap); va_end(ap);
  assert(n > 0 && (size_t)n < sizeof tmp);
  if (nBuf + (size_t)n + 1 > capBuf) {
    capBuf = (capBuf + (size_t)n + 1) * 2; buf = realloc(buf, capBuf); assert(buf);
  }
  memcpy(buf + nBuf, tmp, (size_t)n + 1); nBuf += (size_t)n;
}

// Collections in the account order. The last one is "Directors", with Wes Anderson and
// Tim Burton: the loose rows in the reporter's TV photo.
static const char *NOMES[] = { "Streaming", "Genres", "Awards", "Decades", "Studios", "Moods", "Directors" };
static const int PASTAS[] = { 40, 60, 40, 50, 50, 26, 30 };   // 296
#define NCOL 7
static const char *DIRETORES[] = { "Wes Anderson", "Tim Burton", "Quentin Tarantino", "Christopher Nolan" };

static void catId(char *d, size_t n, int c, int p, const char *tipo) {
  snprintf(d, n, "c%d_f%d_%s", c + 1, p, tipo);
}

static int fontesDa(int c, int p) { return (c == 1 && p < 6) ? 3 : 2; }   // 598

static void montarColecoes(int nCol) {
  nBuf = 0; put("{\"collections\":[");
  for (int c = 0; c < nCol; c++) {
    put("%s{\"id\":\"c%d\",\"title\":\"%s\",\"folders\":[", c ? "," : "", c + 1, NOMES[c]);
    for (int p = 0; p < PASTAS[c]; p++) {
      char titulo[64];
      if (c == 6 && p < 4) snprintf(titulo, sizeof titulo, "%s", DIRETORES[p]);
      else snprintf(titulo, sizeof titulo, "%s %d", NOMES[c], p + 1);
      put("%s{\"id\":\"c%d_f%d\",\"title\":\"%s\",\"coverImageUrl\":\"https://cdn.invalid/c%d/f%d.webp\",\"sources\":[",
          p ? "," : "", c + 1, p, titulo, c + 1, p);
      static const char *TIPOS[] = { "movie", "series", "anime" };
      for (int s = 0; s < fontesDa(c, p); s++) {
        char id[64]; catId(id, sizeof id, c, p, TIPOS[s]);
        put("%s{\"provider\":\"addon\",\"addonId\":\"" ADDON "\",\"addonBaseUrl\":\"%s\",\"type\":\"%s\",\"catalogId\":\"%s\",\"title\":\"%s - %s\"}",
            s ? "," : "", base, s == 1 ? "series" : "movie", id, titulo, TIPOS[s]);
      }
      put("]}");
    }
    put("]}");
  }
  put("]}");
}

// The account order: the 20 rows and the 7 collections switched on first (the
// "Arrange home 27 items"), then the folder catalogs and others, all
// SWITCHED OFF: 830 items, above the 768 that 2.0.0 read. The "Directors" ones
// come at the end, after item 768.
static int nItens;
static void montarOrdem(void) {
  int ordem = 0;
  nBuf = 0; put("{\"items\":[");
  for (int r = 0; r < 20; r++)
    put("%s{\"addon_id\":\"" ADDON "\",\"type\":\"movie\",\"catalog_id\":\"row%d\",\"enabled\":true,\"order\":%d}",
        ordem ? "," : "", r, ordem), ordem++;
  // Collections in a DIFFERENT order from the account's array: the Home must follow this one.
  for (int c = NCOL - 1; c >= 0; c--)
    put(",{\"is_collection\":true,\"collection_id\":\"c%d\",\"enabled\":true,\"order\":%d}", c + 1, ordem), ordem++;
  for (int k = 0; k < 205; k++)
    put(",{\"addon_id\":\"" ADDON "\",\"type\":\"movie\",\"catalog_id\":\"extra%d\",\"enabled\":false,\"order\":%d}", k, ordem), ordem++;
  for (int c = 0; c < NCOL; c++)
    for (int p = 0; p < PASTAS[c]; p++)
      for (int s = 0; s < fontesDa(c, p); s++) {
        static const char *TIPOS[] = { "movie", "series", "anime" };
        char id[64]; catId(id, sizeof id, c, p, TIPOS[s]);
        put(",{\"addon_id\":\"" ADDON "\",\"type\":\"%s\",\"catalog_id\":\"%s\",\"enabled\":false,\"order\":%d}",
            s == 1 ? "series" : "movie", id, ordem), ordem++;
      }
  put("]}");
  nItens = ordem;
}

// The question descoberta.c asks of each declared catalog (desligada() and
// dentroDeColecaoVisivelBase, which is static there): swallowed by a visible collection
// or switched off by the account. Neither one = loose row on the Home.
static int solta(int c, int p, int s) {
  static const char *TIPOS[] = { "movie", "series", "anime" };
  char id[64], chave[192];
  const char *tipo = s == 1 ? "series" : "movie";
  catId(id, sizeof id, c, p, TIPOS[s]);
  snprintf(chave, sizeof chave, ADDON "_%s_%s", tipo, id);
  const ColFolder *f = col_por_catalogo(base, tipo, id);
  if (f) {
    char g[192]; col_chave_pasta(f, g, sizeof g);
    if (!fil_oculta(g) && !catordem_oculta(g, g)) return 0;
  }
  return !catordem_oculta(chave, chave);
}

int main(void) {
  memset(base, 'x', sizeof base - 1);
  memcpy(base, "https://xp.invalid/", 19);
  base[370] = 0;
  fil_definir_limite(40);
  ajustes_aplicar_blob("{\"continueWatchingEnabled\":true}");

  montarOrdem();
  catordem_ler(buf);
  int lidos = catordem_n();
  printf("[teste] ordem: %d itens na conta, %d lidos\n", nItens, lidos);

  montarColecoes(NCOL);
  printf("[teste] colecoes: %zu bytes de JSON\n", nBuf);
  int recebidas = colfileiras_receber(buf);
  colfileiras_sincronizar();

  // Every folder of the account, of every collection, with the sources whole.
  int fontes = 0, diretores, idx[64];
  for (int i = 0; i < col_n(); i++) fontes += col_folder(i)->nSources;
  diretores = col_grupo_chave("collection_c7", idx, 64);
  printf("[teste] pastas=%d fontes=%d pastas de Directors=%d\n", col_n(), fontes, diretores);

  // No folder catalog becomes a loose row (Wes Anderson / Tim Burton).
  int soltas = 0;
  for (int c = 0; c < NCOL; c++)
    for (int p = 0; p < PASTAS[c]; p++)
      for (int s = 0; s < fontesDa(c, p); s++)
        if (solta(c, p, s)) {
          if (!soltas) printf("[teste] primeira fonte solta: colecao %s, pasta %d\n", NOMES[c], p);
          soltas++;
        }
  printf("[teste] catalogos de pasta soltos na Home: %d\n", soltas);

  // The 7 collections on the Home, in the ACCOUNT's order (c7 first), none missing.
  sincronizarFileiras();
  int naTela = 0, emOrdem = 1;
  for (int c = 0; c < NCOL; c++) {
    char k[32]; snprintf(k, sizeof k, "collection_c%d", c + 1);
    if (naHome(k)) naTela++;
    if (c && naHome(k)) { char a[32]; snprintf(a, sizeof a, "collection_c%d", c);
      if (naHome(a) && posicao(k) > posicao(a)) emOrdem = 0; }
  }
  printf("[teste] colecoes na Home: %d de %d, ordem da conta %s\n", naTela, NCOL, emOrdem ? "sim" : "nao");

  assert(nItens == 830 && lidos == nItens);
  assert(recebidas == 296 && col_n() == 296 && fontes == 598 && diretores == 30);
  assert(!strcmp(col_folder(idx[0])->title, "Wes Anderson"));
  assert(soltas == 0);
  assert(naTela == NCOL && emOrdem);
  // A second identical pull changes nothing (does not even rebuild the Home).
  { unsigned rev = col_revisao();
    assert(colfileiras_receber(buf) == 296 && col_revisao() == rev); }
  // A SAVED FOLDER (vertudo keeps the address) survives a smaller pull: it points to
  // zeroed sources, not to the freed block (ASan complains if not).
  { const ColFolder *guardada = col_folder(290);
    montarColecoes(3);
    assert(colfileiras_receber(buf) == 140 && col_n() == 140);
    assert(guardada->nSources == 0 && !guardada->sources[COL_SOURCE_MAX - 1].catId[0]); }

  // SAFETY CAP: a collection that does not fit comes out WHOLE, the next one comes in.
  { nBuf = 0; put("{\"collections\":[{\"id\":\"big\",\"title\":\"Gigante\",\"folders\":[");
    for (int p = 0; p < 140; p++) {
      put("%s{\"id\":\"g%d\",\"title\":\"G %d\",\"sources\":[", p ? "," : "", p, p);
      for (int k = 0; k < COL_SOURCE_MAX; k++)
        put("%s{\"addonId\":\"" ADDON "\",\"addonBaseUrl\":\"https://g.invalid\",\"type\":\"movie\",\"catalogId\":\"g%d_%d\"}",
            k ? "," : "", p, k);
      put("]}");
    }
    put("]},{\"id\":\"small\",\"title\":\"Pequena\",\"folders\":[{\"id\":\"s1\",\"title\":\"S\",\"sources\":["
        "{\"addonId\":\"" ADDON "\",\"addonBaseUrl\":\"https://g.invalid\",\"type\":\"movie\",\"catalogId\":\"s\"}]}]}]}");
    assert(colfileiras_receber(buf) == 1 && col_n() == 1);
    assert(!strcmp(col_folder(0)->group, "Pequena"));
    int idx[4]; assert(col_grupo_chave("collection_big", idx, 4) == 0); }

  puts("ok #255: 7 colecoes, 296 pastas e 598 fontes inteiras; ordem de 830 itens; nenhuma fonte de pasta solta");
  free(buf);
  return 0;
}
