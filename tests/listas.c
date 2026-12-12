// LISTS: reading the answers, what gets saved and what reaches the Home.
//
// WHERE THIS TEST WRITES, and why that is the FIRST thing it checks. A test in this repository
// has already overwritten the owner's real data. Here the script exports NUVIO_DADOS to a
// temporary folder, and this program REFUSES to run if dados_dir() is not exactly that folder:
// without the guard, a dados.c that changed the order of the candidates would send the writes
// back to ~/.
//
// NO NETWORK. Everything that involves HTTP comes in through a file in tests/fixtures: what is
// under test is the READING of the answers and their effect, not curl.
#include "listas.h"
#include "musica.h"
#include "colecoes.h"
#include "dados.h"
#include "perfis.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int falhas;
#define CONFERE(cond, ...) do { \
  if (!(cond)) { falhas++; printf("  FALHOU: "); printf(__VA_ARGS__); printf("\n"); } \
  else { printf("  ok: "); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static char *ler(const char *caminho) {
  FILE *f = fopen(caminho, "rb");
  long n;
  char *b;
  if (!f) { printf("nao abri %s\n", caminho); exit(2); }
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
  b = malloc((size_t)n + 1);
  assert(b);
  assert(fread(b, 1, (size_t)n, f) == (size_t)n);
  b[n] = 0;
  fclose(f);
  return b;
}

// ---------------------------------------------------------------- 1. leitura

static void testeTraktMinhas(void) {
  char *j = ler("tests/fixtures/trakt_minhas_listas.json");
  int n = lst_ler_trakt(j, 0);
  const LstLista *a, *b;
  printf("\n[1] /users/me/lists\n");
  CONFERE(n == 2, "duas listas lidas (veio %d)", n);
  a = lst_lista(0); b = lst_lista(1);
  CONFERE(a && !strcmp(a->titulo, "Clássicos do terror"), "titulo da primeira");
  CONFERE(a && a->traktId == 1049904, "id 1049904 (veio %ld)", a ? a->traktId : -1);
  // The `user` OBJECT ALSO HAS `ids`. If the reading matched the first occurrence of the name in
  // the text, an answer with `user` before `ids` would return the owner's slug as the list's id,
  // and the list would open empty, with no error at all.
  CONFERE(a && !strcmp(a->autor, "iqui27"), "autor da raiz, nao do ids aninhado");
  CONFERE(a && a->itens == 42, "item_count 42 (veio %d)", a ? a->itens : -1);
  CONFERE(a && a->curtidas == 3, "likes 3 (veio %d)", a ? a->curtidas : -1);
  CONFERE(b && b->traktId == 2200311, "id da segunda");
  free(j);
}

static void testeTraktBusca(void) {
  char *j = ler("tests/fixtures/trakt_busca_listas.json");
  int n = lst_ler_trakt(j, 1);
  const LstLista *a;
  printf("\n[2] /search/list (envelope)\n");
  // The third element is a MOVIE result. Trakt's search returns mixed types when the caller does
  // not filter, and a film turning into a "list" would be a card that opens nothing.
  CONFERE(n == 2, "duas listas, o resultado de filme fora (veio %d)", n);
  a = lst_lista(0);
  CONFERE(a && !strcmp(a->titulo, "A24 — tudo"), "titulo de dentro do envelope");
  CONFERE(a && a->traktId == 8842211, "id 8842211 (veio %ld)", a ? a->traktId : -1);
  CONFERE(a && !strcmp(a->autor, "cinefilo_br"), "autor publico");
  CONFERE(a && a->curtidas == 901, "curtidas 901 (veio %d)", a ? a->curtidas : -1);
  free(j);
}

static void testeSimkl(void) {
  char *j = ler("tests/fixtures/simkl_plantowatch_movies.json");
  CatItem v[16];
  int n = lst_ler_simkl_itens(j, 0, v, 16);
  printf("\n[3] /sync/all-items/movies/plantowatch\n");
  // Missing external metadata must not hide an account title.
  CONFERE(n == 3, "all three movies, including missing IMDb (got %d)", n);
  CONFERE(!strcmp(v[0].titulo, "Aftersun"), "titulo do primeiro");
  CONFERE(!strcmp(v[0].imdb, "tt19770238"), "imdb de dentro de ids (veio %s)", v[0].imdb);
  CONFERE(!strcmp(v[0].tipo, "movie"), "tipo movie");
  CONFERE(!strcmp(v[0].meta, "2022"), "ano em meta (veio %s)", v[0].meta);
  CONFERE(!strcmp(v[1].imdb, "tt6710474"), "imdb do segundo");
  free(j);

  // Simkl anime movies belong to Movies, including the usual show envelope.
  j = ler("tests/fixtures/simkl_plantowatch_series_anime.json");
  n = lst_ler_simkl_itens(j, 1, v, 16);
  CONFERE(n == 3, "show + anime, including missing IMDb (got %d)", n);
  CONFERE(!strcmp(v[0].titulo, "Shogun") && !strcmp(v[0].tipo, "series"),
          "a serie primeiro (veio %s)", v[0].titulo);
  CONFERE(!strcmp(v[1].imdb, "tt22248376") && !strcmp(v[1].tipo, "series"),
          "o anime vira series (veio %s)", v[1].imdb);
  CONFERE(!strcmp(v[1].meta, "2023"), "ano do anime em meta (veio %s)", v[1].meta);
  n = lst_ler_simkl_itens(j, 0, v, 16);
  CONFERE(n == 1, "only the anime movie belongs to Movies (got %d)", n);
  CONFERE(!strcmp(v[0].imdb, "tt4788602") && !strcmp(v[0].tipo, "movie"),
          "anime movie keeps movie metadata lookup type (got %s / %s)", v[0].imdb, v[0].tipo);
  free(j);
}

// ------------------------------------------------- 2. fixar sobrevive ao boot

static LstLista listaTrakt(long id, const char *nome) {
  LstLista l;
  memset(&l, 0, sizeof l);
  l.fonte = LST_TRAKT;
  l.traktId = id;
  l.itens = -1;
  l.curtidas = -1;
  snprintf(l.titulo, sizeof l.titulo, "%s", nome);
  snprintf(l.autor, sizeof l.autor, "iqui27");
  snprintf(l.midia, sizeof l.midia, "MOVIE");
  return l;
}

static void testeFixarSobrevive(void) {
  LstLista l = listaTrakt(1049904, "Clássicos do terror");
  printf("\n[4] fixar sobrevive a um reinicio\n");
  perfis_definir_ativo(1);
  lst_iniciar();
  CONFERE(!lst_fixada(&l), "comeca sem nada fixado");
  CONFERE(lst_alternar_fixada(&l) == 1, "fixa e devolve 1");
  CONFERE(lst_fixada(&l), "fica fixada na mesma sessao");

  // THE RESTART, the way the app does it: the process dies with the state in memory, and the next
  // session reads from the profile's file. lst_esquecer + lst_iniciar is exactly that pair.
  lst_esquecer();
  lst_iniciar();
  CONFERE(lst_fixada(&l), "continua fixada depois do reinicio");

  lst_pedir_fixadas();
  CONFERE(lst_n() == 1, "a aba Fixadas mostra uma (veio %d)", lst_n());
  CONFERE(lst_lista(0) && lst_lista(0)->traktId == 1049904, "e a certa");
}

// --------------------------------------------------- 3. isolamento por perfil

static void testeIsolamentoPerfil(void) {
  LstLista a = listaTrakt(1049904, "Clássicos do terror");
  LstLista b = listaTrakt(8842211, "A24 — tudo");
  printf("\n[5] cada perfil tem as suas\n");
  perfis_definir_ativo(2);
  lst_esquecer();
  lst_iniciar();
  CONFERE(!lst_fixada(&a), "o perfil 2 nao herda a fixada do perfil 1");
  CONFERE(lst_alternar_fixada(&b) == 1, "o perfil 2 fixa a sua");
  CONFERE(lst_fixada(&b) && !lst_fixada(&a), "o perfil 2 ve so a dele");

  perfis_definir_ativo(1);
  lst_esquecer();
  lst_iniciar();
  CONFERE(lst_fixada(&a), "o perfil 1 continua com a dele");
  CONFERE(!lst_fixada(&b), "e nao ve a do perfil 2");
  { char esperado[64];
    snprintf(esperado, sizeof esperado, "listas-p1.txt");
    CONFERE(!strcmp(lst_arquivo(), esperado),
            "o arquivo do perfil 1 e %s (veio %s)", esperado, lst_arquivo()); }
}

// ----------------------------------------------- 4. the Home receives a row

// WHAT THE HOME DRAWS for a collection group: it sweeps col_folder(i), groups by `group` and
// builds a row with the key col_chave_grupo(group) (see the `if (col_n())` block in home.c).
// So "the Home would have a row" means exactly: there is a folder with this group, with a usable
// source.
static int pastaDaLista(long id, ColFolder *saida) {
  char alvo[96];
  int i;
  snprintf(alvo, sizeof alvo, "lista_trakt_%ld", id);
  for (i = 0; i < col_n(); i++) {
    const ColFolder *f = col_folder(i);
    if (f && !strcmp(f->id, alvo)) { if (saida) *saida = *f; return 1; }
  }
  return 0;
}

static void testeAdicionarNaHome(void) {
  LstLista l = listaTrakt(1049904, "Clássicos do terror");
  ColFolder f;
  char chave[192];
  printf("\n[6] adicionar a Home produz a fileira\n");
  perfis_definir_ativo(1);
  lst_esquecer();
  lst_iniciar();
  lst_alternar_fixada(&l);
  CONFERE(!pastaDaLista(1049904, NULL), "antes da acao nao ha pasta");
  CONFERE(lst_alternar_home(&l) == 1, "a acao devolve 1 (ligada)");
  CONFERE(pastaDaLista(1049904, &f), "a pasta existe em col_folder()");
  CONFERE(f.nSources == 1, "com uma fonte (veio %d)", f.nSources);
  // REUSE, not a new mechanism: it is the SAME ColSource that colecoes.c builds for the "trakt"
  // provider of the site's editor, and the same that desc_vertudo_fonte fetches from
  // /lists/<id>/items.
  CONFERE(!strcmp(f.sources[0].prov, "trakt"), "provedor trakt (veio %s)", f.sources[0].prov);
  CONFERE(f.sources[0].traktLista == 1049904, "id da lista na fonte (veio %ld)",
          f.sources[0].traktLista);
  CONFERE(!strcmp(f.group, "Minhas listas"), "grupo da fileira (veio %s)", f.group);
  col_chave_grupo(f.group, chave, sizeof chave);
  CONFERE(!strncmp(chave, "collection_", 11),
          "a chave de fileira e de colecao: %s", chave);

  // THE ACCOUNT SYNC MUST NOT DELETE THE ROW. col_definir_json rebuilds folders[] from scratch on
  // every pull; without the re-injection by col_extra_definir the row would vanish on its own a few
  // seconds after startup.
  { const char *json =
      "[{\"id\":\"c1\",\"title\":\"A24\",\"folders\":[{\"id\":\"f1\",\"title\":\"Dramas\","
      "\"sources\":[{\"provider\":\"addon\",\"addonBaseUrl\":\"https://x.tv\","
      "\"type\":\"movie\",\"catalogId\":\"top\"}]}]}]";
    int novas = col_definir_json(json);
    CONFERE(novas == 1, "o pull da conta trouxe 1 pasta (veio %d)", novas);
    CONFERE(pastaDaLista(1049904, NULL), "a pasta da lista sobreviveu ao pull"); }

  CONFERE(lst_alternar_home(&l) == 0, "desligar devolve 0");
  CONFERE(!pastaDaLista(1049904, NULL), "e a pasta sai de col_folder()");

  // Unpinning also removes it from the Home: a row that no screen knows how to turn off would be a
  // dead end.
  lst_alternar_home(&l);
  CONFERE(pastaDaLista(1049904, NULL), "religada");
  lst_alternar_fixada(&l);
  CONFERE(!lst_fixada(&l) && !pastaDaLista(1049904, NULL),
          "desfixar leva a fileira junto");
}

// --------------------------------------------- 5. o logout leva tudo junto

static void testeLogout(void) {
  LstLista l = listaTrakt(1049904, "Clássicos do terror");
  printf("\n[7] o logout esquece as fixadas\n");
  perfis_definir_ativo(1);
  lst_esquecer();
  lst_iniciar();
  lst_alternar_fixada(&l);
  lst_alternar_home(&l);
  CONFERE(lst_fixada(&l) && pastaDaLista(1049904, NULL), "fixada e na Home");
  // LOGOUT calls this (see the note in listas.h about the line missing from ajustes.c). The test
  // calls the function directly because it is the function under test.
  lst_esquecer_conta();
  CONFERE(!pastaDaLista(1049904, NULL), "a pasta sai da Home no logout");
  lst_iniciar();
  CONFERE(!lst_fixada(&l), "e o arquivo do perfil nao a devolve");
}

// ---------------------------------------------------------------------- main

int main(void) {
  const char *quero = getenv("NUVIO_DADOS");
  if (!quero || !*quero) {
    printf("RECUSADO: rode por tests/listas.sh — NUVIO_DADOS nao esta definido.\n");
    return 2;
  }
  dados_iniciar(quero);
  if (strcmp(dados_dir(), quero)) {
    printf("RECUSADO: dados_dir()=\"%s\" nao e a pasta do teste \"%s\".\n",
           dados_dir(), quero);
    return 2;
  }
  printf("gravando em %s\n", dados_dir());

  testeTraktMinhas();
  testeTraktBusca();
  testeSimkl();
  perfis_definir_ativo(1);
  CONFERE(mus_alternar_guardado("tt1160419", 0, "Dune OST", "Hans Zimmer"), "save soundtrack");
  lst_pedir(LST_NUVIO);
  LstLista music = {0};
  for (int i = 0; i < lst_n(); i++)
    if (!strcmp(lst_lista(i)->colId, "musicas")) music = *lst_lista(i);
  CONFERE(music.itens == 1, "saved music list visible in Library");
  lst_abrir(&music, "MOVIE");
  CatItem saved;
  CONFERE(lst_itens_n() == 1 && lst_item(0, &saved) && !strcmp(saved.imdb, "tt1160419"), "saved music retrievable");
  testeFixarSobrevive();
  testeIsolamentoPerfil();
  testeAdicionarNaHome();
  testeLogout();

  printf("\n%s (%d falha%s)\n", falhas ? "FALHOU" : "PASSOU", falhas,
         falhas == 1 ? "" : "s");
  return falhas ? 1 : 0;
}
