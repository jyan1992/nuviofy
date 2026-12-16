// THE ORDER OF THE HOME ROWS, from registration to the first move.
//
// Report: "quando mexe na reordenacao da home ele caga, ele joga pra baixo o do
// topo e nao ta salvando direito" (when he touches the home reordering it messes up,
// it pushes down the one at the top and does not save properly). The cause was not the
// move: it was what happens AT THE FIRST MOVE. `linhas[]` was born in REGISTRATION order,
// which is the order in which each row appeared, and the fixed ones ("Continuar assistindo",
// "Amigos assistindo") are registered by home.c after the catalog ones. While nobody reorders,
// fil_unir returns the identity and this does not show; on the first fil_mover the local order
// becomes the authority and the whole home jumps to the registration order, dropping the fixed
// ones to the end.
#include "fileiras.h"
#include "nvtmp.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Doubles: the test does not load dados.c nor touch the disk. The path returns NULL on purpose,
// so carregar() exits early and the list starts empty, which is the state of whoever never opened the app.
// The account is not part of this registration test. Without an addon snapshot, the boundary postpones
// linked cleanup; the cases below supply explicit lists.
unsigned addons_versao(void) { return 0; }
int addons_travar_lista(unsigned versao, int perfil) { (void)versao; (void)perfil; return 0; }
void addons_destravar_lista(void) {}

static int usaArquivo;
int dados_gravar(const char *nome, const char *conteudo) {
  // WITH THE FILE ON, IT REALLY WRITES. Without this it is not possible to test the save/load pair: the write
  // turned into a no-op and the reload always returned the previous file, a test that would pass with the
  // write broken.
  if (usaArquivo) {
    char caminho[600];
    FILE *f;
    snprintf(caminho, sizeof caminho, "%s/%s", nvt_dir(), nome);
    f = fopen(caminho, "w");
    if (!f) return 0;
    fputs(conteudo, f);
    fclose(f);
    return 1;
  }
  (void)nome; (void)conteudo; return 1;
}
// NULL until the full-table test writes the file for real: a line read from disk is born with vista=0, which
// is what separates "dead" from "not built yet" in the row rescue of fileiras.c. Registering through the API
// would mark vista=1 and the test would measure something else.
char *dados_caminho(char *dst, unsigned tam, const char *nome) {
  if (!usaArquivo) { (void)dst; (void)tam; (void)nome; return NULL; }
  snprintf(dst, tam, "%s/%s", nvt_dir(), nome);
  return dst;
}
void fil_teste_recarregar(void);
void fil_teste_esquecer_vista(int i);
int  fil_teste_achar(const char *chave);

// The order the HOME draws: fixed rows first, catalog after.
static const char *DA_HOME[] = { "continuar", "amigos", "catA", "catB", "catC" };
#define N_HOME 5

static void conferir(const char *quando, const char *const *esperado, int n) {
  int i;
  for (i = 0; i < n; i++)
    if (strcmp(fil_chave(i), esperado[i])) {
      printf("FALHOU (%s): posicao %d e \"%s\", esperava \"%s\"\n",
             quando, i, fil_chave(i), esperado[i]);
      assert(0);
    }
}

// The home asks fil_unir what order to draw in; it returns the keys already ordered, which is what the person sees on screen.
static void ordemDaHome(const char **saida) {
  int ord[16], q, k;
  q = fil_unir(DA_HOME, N_HOME, ord, 16);
  assert(q == N_HOME);
  for (k = 0; k < q; k++) saida[k] = DA_HOME[ord[k]];
}

int main(void) {
  const char *vista[N_HOME];
  int i;

  // REGISTRATION IN THE WRONG ORDER on purpose: it is the app's real order, in which the catalog rows come in through
  // discovery and the fixed ones through home.c afterwards.
  fil_registrar("catA", "Popular - Filme", "Cinemeta", "movie", -1);
  fil_registrar("catB", "Em alta", "TMDB", "movie", -1);
  fil_registrar("catC", "For You", "Xperience", "series", -1);
  fil_registrar("continuar", "Continuar assistindo", "", "", 9);
  fil_registrar("amigos", "Amigos assistindo", "", "", 6);
  assert(fil_n() == N_HOME);

  // Without a local order, the home does not change: fil_unir returns the identity.
  ordemDaHome(vista);
  for (i = 0; i < N_HOME; i++) assert(!strcmp(vista[i], DA_HOME[i]));
  puts("ok  sem ordem local a home fica como a descoberta entregou");

  // 1. THE SETTINGS LIST NOW MIRRORS THE HOME. Before this it showed catA, catB, catC, continuar, amigos: a list nobody sees on the home.
  fil_espelhar_ordem(DA_HOME, NULL, N_HOME);
  conferir("depois de espelhar", DA_HOME, N_HOME);
  puts("ok  Ajustes mostra a mesma ordem da home");

  // 2. THE FIRST MOVE MOVES ONE ROW, it does not reshuffle everything. Moving "catA" (index 2) up one position swaps it with
  // "amigos" and nothing else changes. This is where "continuar" and "amigos" used to collapse to the end.
  assert(fil_mover(2, -1) == 1);
  { const char *esperado[] = { "continuar", "catA", "amigos", "catB", "catC" };
    conferir("depois de mover", esperado, N_HOME);
    ordemDaHome(vista);
    for (i = 0; i < N_HOME; i++)
      if (strcmp(vista[i], esperado[i])) {
        printf("FALHOU (home): posicao %d e \"%s\", esperava \"%s\"\n",
               i, vista[i], esperado[i]);
        assert(0);
      }
    assert(!strcmp(vista[0], "continuar")); }
  puts("ok  o primeiro movimento move uma fileira so");

  // 3. AFTER REORDERING, the person is in charge: mirroring becomes a no-op, otherwise the next rebuild of the home would undo her choice.
  fil_espelhar_ordem(DA_HOME, NULL, N_HOME);
  { const char *esperado[] = { "continuar", "catA", "amigos", "catB", "catC" };
    conferir("espelhar depois de mover", esperado, N_HOME); }
  puts("ok  espelhar nao desfaz a escolha da pessoa");

  // 4. A NEW ROW is not lost nor steals the top: it goes at the end.
  fil_registrar("catD", "Netflix", "AIOStreams", "series", 12);
  { const char *comD[] = { "continuar", "amigos", "catA", "catB", "catC", "catD" };
    int ord[16], q, k;
    q = fil_unir(comD, 6, ord, 16);
    assert(q == 6);
    assert(!strcmp(comD[ord[0]], "continuar"));
    for (k = 0; k < q; k++) if (!strcmp(comD[ord[k]], "catD")) assert(k == 5); }
  puts("ok  fileira nova entra no fim");

  // 5. WHERE THE ROW CAME FROM. The report: "mostre o que e lista e o que e catalogo" (show what is a list and what is a catalog).
  // The answer comes from the KEY, so it is tested without SDL, without network and without disk, and without depending on who registered first.
  assert(fil_origem_de("continue_watching") == FIL_ORIGEM_APP);
  assert(fil_origem_de("social_activity")   == FIL_ORIGEM_APP);
  assert(fil_origem_de("last_session")      == FIL_ORIGEM_APP);
  // Casa (2026-12-15): the upcoming movies row is an app row (fixed shape, outside the catalog limit).
  assert(fil_origem_de("upcoming_movies")   == FIL_ORIGEM_APP);
  assert(fil_origem_de("collection_a24")    == FIL_ORIGEM_COLECAO);
  // A key that only STARTS similar is not a collection: the prefix must match exactly.
  assert(fil_origem_de("collections_movie_x") == FIL_ORIGEM_CATALOGO);
  assert(fil_origem_de("com.linvo.cinemeta_movie_top") == FIL_ORIGEM_CATALOGO);
  // An empty key falls into the conservative treatment, the same that formaFixa already gave: with no key, the card shape is not a choice of this screen.
  assert(fil_origem_de("") == FIL_ORIGEM_APP);
  assert(fil_origem_de(NULL) == FIL_ORIGEM_APP);
  puts("ok  a origem sai da chave, e nao de um campo novo no arquivo");

  // 6. THE ORIGIN DECIDES THE CARD SHAPE. They are the same question and cannot have two key lists: whoever adds a new synthetic key would
  // have to remember both.
  for (i = 0; i < fil_n(); i++)
    assert(fil_aceita_tipo(i) == (fil_linha_origem(i) != FIL_ORIGEM_APP));
  puts("ok  catalogo e colecao escolhem a forma do card; fileira do app nao");

  // 6b. STYLE FROM THE POSTER MENU. The menu saves the SAME `tipo` as the Settings screen; the collection accepts the SAME set as the catalog (#205),
  // with the folder in place of the poster.
  { int tipos[FIL_TIPO_N], n, k, col = -1, cat = -1; const char *rot[FIL_TIPO_N];
    fil_registrar("collection_formas", "Formas", "", "", 3);
    fil_registrar("addon_movie_formas", "Formas cat", "Addon", "movie", 3);
    n = fil_estilos("addon_movie_formas", tipos, rot, FIL_TIPO_N);
    // ALL the FilTipo shapes, each one once (the style modal no longer has the seven-line cap of the menu that left the 4:3 and the strip out).
    // The modal's line order flattened: the three landscapes together (the "Paisagem" line), the strip, the three 4:3s together, the rankings.
    assert(n == FIL_TIPO_N && tipos[0] == FIL_TIPO_AUTO && tipos[1] == FIL_TIPO_CARTAZ &&
           tipos[2] == FIL_TIPO_SERVICO && tipos[3] == FIL_TIPO_COLECAO &&
           tipos[4] == FIL_TIPO_DESTAQUE && tipos[5] == FIL_TIPO_LARGA &&
           tipos[6] == FIL_TIPO_DESTAQUE_QUADRADO &&
           tipos[7] == FIL_TIPO_DESTAQUE_QUADRADO_M &&
           tipos[8] == FIL_TIPO_DESTAQUE_QUADRADO_G && !strcmp(rot[2], "Paisagem pequena"));
    { int visto[FIL_TIPO_N] = {0}, k;
      for (k = 0; k < n; k++) { assert(!visto[tipos[k]]); visto[tipos[k]] = 1; } }
    // Issue #201: os dois rankings no menu, o numerado (Dinamica) primeiro.
    assert(tipos[9] == FIL_TIPO_RANKING && tipos[10] == FIL_TIPO_TOP10 &&
           !strcmp(rot[9], "Ranking numerado"));
    // LARGE POSTER in 3 sizes (owner: "esse estilo de fileira pode ter 3 tamanhos tb", this row style can have 3 sizes too): ONE modal line, P / M / G.
    // The two new ones go at the END of the enum (the saved 16 is still the M), the M has factor 1, and each size applies to catalog and collection, with its own help text in both.
    { FilEstiloLinha pg[FIL_TIPO_N];
      int npg = fil_estilo_linhas("addon_movie_formas", pg, FIL_TIPO_N), kpg;
      assert(FIL_TIPO_POSTER_GRANDE == 16 && FIL_TIPO_HEROI_DIVIDIDO == 17 &&
             FIL_TIPO_POSTER_GRANDE_P == 18 && FIL_TIPO_POSTER_GRANDE_G == 19 &&
             FIL_TIPO_N == 20);
      for (kpg = 0; kpg < npg && pg[kpg].tipos[0] != FIL_TIPO_POSTER_GRANDE_P; kpg++);
      assert(kpg < npg && pg[kpg].n == 3 && pg[kpg].tipos[1] == FIL_TIPO_POSTER_GRANDE &&
             pg[kpg].tipos[2] == FIL_TIPO_POSTER_GRANDE_G);
      assert(fil_tipo_fator(FIL_TIPO_POSTER_GRANDE) == 1.0f &&
             fil_tipo_fator(FIL_TIPO_POSTER_GRANDE_P) < 1.0f &&
             fil_tipo_fator(FIL_TIPO_POSTER_GRANDE_G) > 1.0f);
      for (kpg = 0; kpg < 3; kpg++) {
        int tpg = kpg == 0 ? FIL_TIPO_POSTER_GRANDE_P : kpg == 1 ? FIL_TIPO_POSTER_GRANDE : FIL_TIPO_POSTER_GRANDE_G;
        assert(fil_estilo_ajuda("addon_movie_formas", tpg)[0]);
        assert(fil_estilo_ajuda("collection_formas", tpg)[0]);   // colecao: a frase da pasta
        assert(strcmp(fil_estilo_ajuda("collection_formas", tpg),
                      fil_estilo_ajuda("addon_movie_formas", tpg)));
        assert(fil_definir_tipo("addon_movie_formas", tpg) && fil_tipo("addon_movie_formas") == tpg);
        assert(fil_definir_tipo("collection_formas", tpg) && fil_tipo("collection_formas") == tpg);
      }
      assert(fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_POSTER_GRANDE_P) !=
             fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_POSTER_GRANDE_G) &&
             strcmp(fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_POSTER_GRANDE_P),
                    fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_POSTER_GRANDE_G)));
      assert(fil_escala_tipo("addon_movie_formas", FIL_TIPO_POSTER_GRANDE_P) <
             fil_escala_tipo("addon_movie_formas", FIL_TIPO_POSTER_GRANDE) &&
             fil_escala_tipo("addon_movie_formas", FIL_TIPO_POSTER_GRANDE) <
             fil_escala_tipo("addon_movie_formas", FIL_TIPO_POSTER_GRANDE_G));
      assert(fil_definir_tipo("addon_movie_formas", FIL_TIPO_AUTO)); }
    // THE LINES: what only changes size shares one line.
    { FilEstiloLinha l[FIL_TIPO_N];
      int nl = fil_estilo_linhas("addon_movie_formas", l, FIL_TIPO_N);
      // The 7 from before + Linha do tempo, Cartaz com ficha, Palco, Redonda, the Herói row (#205), the Pôster grande (14/10) and the Herói dividido (16/10).
      assert(nl == 14);
      assert(l[7].tipos[0] == FIL_TIPO_LINHA_TEMPO && l[8].tipos[0] == FIL_TIPO_FICHA &&
             l[9].tipos[0] == FIL_TIPO_PALCO && l[10].tipos[0] == FIL_TIPO_REDONDA);
      // #205: the Herói row, a single card the size of the row.
      assert(l[11].tipos[0] == FIL_TIPO_HEROI && !strcmp(l[11].rotulo, "Herói"));
      assert(l[12].n == 3 && l[12].tipos[1] == FIL_TIPO_POSTER_GRANDE &&
             !strcmp(l[12].rotulo, "Pôster grande"));
      assert(l[13].tipos[0] == FIL_TIPO_HEROI_DIVIDIDO &&
             !strcmp(l[13].rotulo, "Herói dividido"));
      assert(!strcmp(l[2].rotulo, "Paisagem") && l[2].n == 3 &&
             l[2].tipos[0] == FIL_TIPO_SERVICO && l[2].tipos[2] == FIL_TIPO_DESTAQUE &&
             !strcmp(l[2].nomes[2], "Paisagem grande"));
      assert(!strcmp(l[4].rotulo, "Destaque 4:3") && l[4].n == 3 &&
             l[4].tipos[0] == FIL_TIPO_DESTAQUE_QUADRADO &&
             l[4].tipos[2] == FIL_TIPO_DESTAQUE_QUADRADO_G);
      for (k = 0; k < nl; k++) if (k != 2 && k != 4 && k != 12) assert(l[k].n == 1);
      // A colecao oferece AS MESMAS LINHAS do catalogo.
      assert(fil_estilo_linhas("collection_formas", l, FIL_TIPO_N) == nl);
      assert(fil_estilo_linhas("continue_watching", l, FIL_TIPO_N) == 0); }
    // THE LARGER 4:3s: the same shape, with a factor. The 6 saved before is still the usual 4:3 (factor 1), and the Large Size does not go past the cap.
    assert(fil_definir_tipo("addon_movie_formas", FIL_TIPO_DESTAQUE_QUADRADO));
    assert(fil_escala("addon_movie_formas") == 1.0f);
    assert(fil_definir_tipo("addon_movie_formas", FIL_TIPO_DESTAQUE_QUADRADO_G));
    assert(fil_tipo("addon_movie_formas") == FIL_TIPO_DESTAQUE_QUADRADO_G);
    assert(fil_escala("addon_movie_formas") == 1.5f);
    assert(fil_escala_tipo("addon_movie_formas", FIL_TIPO_DESTAQUE_QUADRADO_M) == 1.25f);
    assert(fil_escala_tipo("addon_movie_formas", FIL_TIPO_CARTAZ) == 1.0f);
    assert(fil_definir_tipo("collection_formas", FIL_TIPO_DESTAQUE_QUADRADO_M));  // #205: colecao aceita
    assert(fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_DESTAQUE_QUADRADO_G)[0]);
    assert(!strcmp(fil_tipo_rotulo(FIL_TIPO_DESTAQUE_QUADRADO_G), "Destaque 4:3 grande"));
    for (k = 0; k < fil_n(); k++)
      if (!strcmp(fil_chave(k), "addon_movie_formas")) {
        while (fil_linha_tam(k) != FIL_TAM_GRANDE) fil_ciclar_tam(k);
        assert(fil_escala("addon_movie_formas") == 1.5f);              // teto
        assert(fil_escala_tipo("addon_movie_formas", FIL_TIPO_DESTAQUE_QUADRADO_M) == 1.5f);
        assert(fil_escala_tipo("addon_movie_formas", FIL_TIPO_DESTAQUE_QUADRADO) == 1.2f);
        while (fil_linha_tam(k) != FIL_TAM_PADRAO) fil_ciclar_tam(k);
      }
    assert(fil_definir_tipo("addon_movie_formas", FIL_TIPO_LARGA));
    assert(fil_tipo("addon_movie_formas") == FIL_TIPO_LARGA);
    assert(fil_definir_tipo("collection_formas", FIL_TIPO_LARGA));    // #205: colecao tambem
    assert(fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_LARGA)[0]);
    // #205: the collection's help describes the FOLDER in the style card (the collection's cover in the chosen format) and does not promise the catalog's
    // decorations (stack, numbers, timeline, details, stage, round cutout); only Automatico speaks of the shape the collection has on the account.
    { int tA[8], kA, nA = fil_estilos("collection_formas", tA, NULL, 8);
      for (kA = 0; kA < nA; kA++) {
        assert(fil_estilo_ajuda("collection_formas", tA[kA])[0]);
        assert(strcmp(fil_estilo_ajuda("collection_formas", tA[kA]),
                      fil_estilo_ajuda("addon_movie_formas", tA[kA]))); } }
    assert(strcmp(fil_estilo_ajuda("collection_formas", FIL_TIPO_AUTO),
                  fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_AUTO)));
    assert(fil_definir_tipo("addon_movie_formas", FIL_TIPO_RANKING));
    assert(fil_tipo("addon_movie_formas") == FIL_TIPO_RANKING);
    assert(fil_definir_tipo("collection_formas", FIL_TIPO_RANKING));   // #205: colecao tambem
    assert(fil_definir_tipo("addon_movie_formas", FIL_TIPO_LINHA_TEMPO));
    assert(fil_tipo("addon_movie_formas") == FIL_TIPO_LINHA_TEMPO);
    assert(fil_definir_tipo("collection_formas", FIL_TIPO_PALCO));     // #205: colecao tambem
    assert(fil_definir_tipo("collection_formas", FIL_TIPO_REDONDA));
    assert(fil_definir_tipo("collection_formas", FIL_TIPO_TOP10));    // #205: colecao tambem
    // 2.0.5: the catalog gained the large Poster; the collection accepts every FilTipo as well (tipoValido), with the folder in place of the poster.
    assert(fil_definir_tipo("addon_movie_formas", FIL_TIPO_POSTER_GRANDE));
    assert(fil_tipo("addon_movie_formas") == FIL_TIPO_POSTER_GRANDE);
    assert(fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_POSTER_GRANDE)[0]);
    assert(fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_REDONDA)[0]);
    assert(fil_estilo_ajuda("addon_movie_formas", FIL_TIPO_FICHA)[0]);
    { int t2[8]; const char *r2[8];
      n = fil_estilos("collection_formas", tipos, rot, 8);
      assert(n == 8 && fil_estilos("addon_movie_formas", t2, r2, 8) == n);
      for (k = 0; k < n; k++) assert(tipos[k] == t2[k] && !strcmp(rot[k], r2[k])); }
    assert(fil_estilos("continue_watching", tipos, rot, 8) == 0);
    assert(!fil_definir_tipo("continue_watching", FIL_TIPO_CARTAZ));
    assert(fil_definir_tipo("collection_formas", FIL_TIPO_CARTAZ));
    assert(fil_tipo("collection_formas") == FIL_TIPO_CARTAZ);
    assert(!strcmp(fil_estilo_rotulo("collection_formas", FIL_TIPO_CARTAZ), "Cartaz em pé"));
    assert(fil_definir_tipo("addon_movie_formas", FIL_TIPO_SERVICO));
    assert(fil_tipo("addon_movie_formas") == FIL_TIPO_SERVICO);
    for (k = 0; k < fil_n(); k++) {
      if (!strcmp(fil_chave(k), "collection_formas")) col = k;
      if (!strcmp(fil_chave(k), "addon_movie_formas")) cat = k;
    }
    assert(col >= 0 && cat >= 0);
    assert(!strcmp(fil_linha_tipo_rotulo(col), fil_tipo_rotulo(FIL_TIPO_CARTAZ)));
    assert(!strcmp(fil_linha_tipo_rotulo(cat), fil_tipo_rotulo(FIL_TIPO_SERVICO)));
    // #205: the Settings cycle on a collection is the SAME as on a catalog.
    fil_definir_tipo("collection_formas", FIL_TIPO_AUTO);
    fil_ciclar_tipo(col); assert(fil_linha_tipo(col) == FIL_TIPO_CARTAZ);
    fil_ciclar_tipo(col); assert(fil_linha_tipo(col) == FIL_TIPO_DESTAQUE);
    fil_ciclar_tipo(col); assert(fil_linha_tipo(col) == FIL_TIPO_COLECAO);
    fil_definir_tipo("addon_movie_formas", FIL_TIPO_AUTO);
    fil_ciclar_tipo(cat); assert(fil_linha_tipo(cat) == FIL_TIPO_CARTAZ);
    fil_definir_tipo("collection_formas", FIL_TIPO_AUTO);
    fil_definir_tipo("addon_movie_formas", FIL_TIPO_AUTO); }
  puts("ok  estilo da fileira: menu e Ajustes gravam o mesmo tipo");

  // 7. WHAT GOES WITH THE ORIGIN. Addon and type: the FIRST one that knows fills it in, because there are two registrars (discovery and home) and only one knows the
  // addon. Count: the LAST one wins, because it is a snapshot of now.
  { int cat = -1;
    for (i = 0; i < fil_n(); i++) if (!strcmp(fil_chave(i), "catA")) cat = i;
    assert(cat >= 0);
    assert(!strcmp(fil_linha_addon(cat), "Cinemeta"));
    assert(!strcmp(fil_linha_conteudo(cat), "Filmes"));
    // Not built yet in this session: -1 means "don't know", not "empty".
    assert(fil_linha_itens(cat) == -1);
    // The home registers the SAME key without knowing the addon and with the count.
    fil_registrar("catA", "Popular", "", "movie", 11);
    assert(!strcmp(fil_linha_addon(cat), "Cinemeta"));   // was not erased
    assert(fil_linha_itens(cat) == 11);
    fil_registrar("catA", "Popular", "OutroAddon", "movie", 12);
    assert(!strcmp(fil_linha_addon(cat), "Cinemeta"));   // o primeiro manda
    assert(fil_linha_itens(cat) == 12);                  // o ultimo manda
    // The app row has no addon and no type, and that is information, not something missing.
    for (i = 0; i < fil_n(); i++) if (!strcmp(fil_chave(i), "continuar")) cat = i;
    assert(!fil_linha_addon(cat)[0] && !fil_linha_conteudo(cat)[0]);
    assert(fil_linha_itens(cat) == 9); }
  puts("ok  addon e tipo: quem souber primeiro; contagem: quem souber por ultimo");

  // 8. REGISTERING AGAIN DOES NOT REWRITE THE FILE. Discovery registers the same keys on every sync cycle and the count changes in almost all of them.
  // If that bumped `revisao`, the home would rebuild forever, and the file would be rewritten to flash for nothing. It was the defect that the blinking
  // name had already caused; the count is much more likely to change than the name.
  { unsigned antes;
    // Flushes what stayed pending from the steps above (the new key of step 4), to measure ONLY the effect of registering again what already exists.
    fil_gravar_registro();
    antes = fil_revisao();
    for (i = 0; i < 5; i++) {
      fil_registrar("catA", "Popular", "Cinemeta", "movie", 10 + i);
      fil_gravar_registro();
    }
    assert(fil_revisao() == antes); }
  puts("ok  contagem nova nao reescreve o arquivo nem bumpa a revisao");


  // LAST, on purpose: this case calls fil_esquecer() and starts the list from scratch. In the middle of the file it broke the following tests,
  // which stay chained on the state left by the previous one.
  // HOME HALF-BUILT DOES NOT DEMOTE WHAT IT HAS NOT SEEN. Issue #30.
  //
  // At startup the home publishes in about 16 steps: the catalogs come in first and the account's collections arrive AFTER all of them. Each of those
  // steps called this function. The old version rebuilt the whole list (the screen's keys first, "everything else" behind), so every early step pushed the
  // collection to the end, the row limit cut it, and once cut it never came back to the screen to be promoted. The reporter could only bring it back by
  // turning it off and on by hand, and the next startup demoted it again.
  //
  // The assertion is about the POSITION of whoever is absent: "colecao" must stay at index 2 after a rebuild that only knows catB and catA.
  { const char *ordem[] = { "continuar", "amigos", "colecao", "catB", "catA" };
    const char *meiaHome[] = { "catB", "catA" };
    int j;
    fil_esquecer();
    for (j = 0; j < 5; j++) fil_registrar(ordem[j], ordem[j], "", "movie", 3);
    conferir("antes da meia home", ordem, 5);
    fil_espelhar_ordem(meiaHome, NULL, 2);
    // catB and catA occupied indices 3 and 4 and are the only ones the screen saw; they can swap with each other, and nobody else may leave its place.
    { const char *esperado[] = { "continuar", "amigos", "colecao", "catB", "catA" };
      conferir("meia home nao rebaixa o ausente", esperado, 5); }
    // And when the screen sees the two in INVERTED order, the swap happens, inside the same two slots. Without this half the test would pass with a function that
    // simply does nothing.
    { const char *invertida[] = { "catA", "catB" };
      const char *esperado[] = { "continuar", "amigos", "colecao", "catA", "catB" };
      fil_espelhar_ordem(invertida, NULL, 2);
      conferir("a tela permuta o que conhece", esperado, 5); }
    // A KEY THE LIST DOES NOT KNOW, in the first position. This is the most common REAL case and the only one that separates the right implementation from a plausibly
    // wrong one: "last_session" enters the list the home passes (home.c) but is NOT registered, so achar() returns -1 for it.
    //
    // A review changed `slots[k++]` to `slots[i]` and the whole suite passed, including the two cases above, because in them all keys were known and i coincided with k.
    // With the unknown one in front the two stop coinciding, and the wrong variant permutes nothing.
    { const char *comOrfa[] = { "last_session", "catB", "catA" };
      const char *esperado[] = { "continuar", "amigos", "colecao", "catB", "catA" };
      fil_espelhar_ordem(comOrfa, NULL, 3);
      conferir("chave desconhecida na frente nao desalinha", esperado, 5); }
    // NULL, repeated, and n larger than the list: none of them may write out of bounds.
    { const char *sujo[4]; const char *esperado[] = { "continuar", "amigos", "colecao", "catA", "catB" };
      sujo[0] = NULL; sujo[1] = "catA"; sujo[2] = "catA"; sujo[3] = "catB";
      fil_espelhar_ordem(sujo, NULL, 4);
      conferir("NULL e chave repetida nao quebram", esperado, 5); } }
  puts("ok  home pela metade nao empurra a colecao para o fim (#30)");

  // MOVING THE WHOLE ADDON BLOCK. The Settings sheet has two modes: row by row (fil_mover) and block (fil_mover_grupo), which swaps ALL the addon's lines with the
  // neighboring block at once. Without it, moving all of Xperience up was N moves, one per catalog of the addon.
  fil_esquecer();
  fil_registrar("continue_watching", "Continuar", "", "", 5);
  fil_registrar("cineA", "Top", "Cinemeta", "movie", 10);
  fil_registrar("cineB", "Popular", "Cinemeta", "series", 10);
  fil_registrar("xpA", "For You", "Xperience", "movie", 12);
  fil_registrar("xpB", "Trending", "Xperience", "series", 12);
  { const char *o0[] = { "continue_watching", "cineA", "cineB", "xpA", "xpB" };
    conferir("blocos antes de mover", o0, 5); }
  // Moves the WHOLE Xperience block up (starting from line xpB, on purpose: the function must find the block's extent by itself).
  { int novo = fil_mover_grupo(4, -1);
    const char *o1[] = { "continue_watching", "xpA", "xpB", "cineA", "cineB" };
    conferir("bloco Xperience subiu inteiro", o1, 5);
    assert(novo == 2);   // xpB: indice 4 -> 2 (pulou o bloco de 2 do Cinemeta)
  }
  // And moves it back down, swapping with the whole Cinemeta block at once.
  { int novo = fil_mover_grupo(2, 1);
    const char *o2[] = { "continue_watching", "cineA", "cineB", "xpA", "xpB" };
    conferir("bloco Xperience desceu inteiro", o2, 5);
    assert(novo == 4); }
  // Edge: the top does not move up because there is nothing above.
  { int novo = fil_mover_grupo(0, -1);
    assert(novo == 0);
    const char *o3[] = { "continue_watching", "cineA", "cineB", "xpA", "xpB" };
    conferir("topo nao sobe mais", o3, 5); }
  puts("ok  mover bloco troca o addon inteiro com o vizinho");

  // GROUPING BY ADDON. When the order came mixed from the account, the action gathers each addon's lines: fixed app rows first, collections after, catalogs
  // by addon in order of first appearance, and within an addon the relative order is preserved (the sort is stable).
  fil_esquecer();
  fil_registrar("xpA", "For You", "Xperience", "movie", 12);
  fil_registrar("continue_watching", "Continuar", "", "", 5);
  fil_registrar("cineA", "Top", "Cinemeta", "movie", 10);
  fil_registrar("xpB", "Trending", "Xperience", "series", 12);
  fil_registrar("collection_a24", "A24", "", "", 8);
  fil_registrar("cineB", "Popular", "Cinemeta", "series", 10);
  fil_ordenar_por_addon();
  { const char *o4[] = { "continue_watching", "collection_a24",
                         "xpA", "xpB", "cineA", "cineB" };
    conferir("ordenar por addon", o4, 6); }
  // Idempotent: sorting again changes nothing.
  fil_ordenar_por_addon();
  { const char *o5[] = { "continue_watching", "collection_a24",
                         "xpA", "xpB", "cineA", "cineB" };
    conferir("ordenar por addon (2a vez)", o5, 6); }
  puts("ok  agrupar por addon junta os catalogos sem embaralhar o addon");

  // A FULL TABLE DOES NOT SWALLOW A LIVE KEY. The owner's file filled FIL_MAX with dead keys from AICat (one new one on every cycle), and the FrostView collection
  // kept showing on the home without ever entering the sheet. The rescue takes the slot of a dead line with no choice; a line with a choice (turned off, shape, size)
  // is not a victim.
  fil_esquecer();
  { int j;
    // The dead ones come FROM THE FILE: that is how they really exist, loaded at startup, never declared in this session (vista=0). Through the registrar they would be
    // seen and the rescue would certainly not touch them.
    FILE *arq = fopen(nvt("/fileirasui.txt"), "w");
    assert(arq);
    // fields: key \t hidden \t type \t size \t title: 0/0/1 are the DEFAULTS of whoever was never chosen (type AUTO=0, size PADRAO=1).
    for (j = 0; j < FIL_MAX; j++)
      fprintf(arq, "linha morta_%d\t0\t0\t1\tMorta %d\n", j, j);
    fclose(arq);
    usaArquivo = 1;
    fil_teste_recarregar();
    assert(fil_n() == FIL_MAX);
    // Two with a choice: one turned off, one with its shape changed. Neither may be a victim of the rescue.
    fil_alternar(10);
    fil_ciclar_tipo(20);
    // The home shows only three keys: two dead ones and ONE NEW one.
    { const char *home[] = { "morta_5", "nova_frostview", "morta_7" };
      const char *tit[]  = { "Morta 5", "FrostView", "Morta 7" };
      fil_espelhar_ordem(home, tit, 3);
      assert(fil_n() == FIL_MAX);   // a tabela continua cheia, nao estoura
      { int v = -1;
        for (j = 0; j < fil_n(); j++)
          if (!strcmp(fil_chave(j), "nova_frostview")) v = j;
        assert(v >= 0);                          // a nova entrou
        assert(!strcmp(fil_titulo(v), "FrostView")); // and with the title, not the key
        assert(fil_linha_na_home(v)); }
      // As duas escolhidas seguem na lista.
      { int tem10 = 0, tem20 = 0;
        for (j = 0; j < fil_n(); j++) {
          if (!strcmp(fil_chave(j), "morta_10")) { tem10 = 1; assert(fil_linha_oculta(j)); }
          if (!strcmp(fil_chave(j), "morta_20")) { tem20 = 1; assert(fil_linha_tipo(j) == 1); }
        }
        assert(tem10 && tem20); } } }
  puts("ok  tabela cheia: chave viva toma a vaga de linha morta sem escolha");

  // TABLE FULL ONLY OF ROWS WITH A CHOSEN SHAPE (the owner's C9, 20/09/2026: 283 of Xperience with type 2/3/4, the rest hidden). Before: "nada
  // dispensavel" (nothing disposable), the new key stayed out, and worse, "Continuar assistindo" (AUTO/default, at startup neither naHome nor vista) had
  // been evicted and came back AT THE END. Now: (a) an app row never leaves; (b) the first `limite` turned-on ones do not leave; (c) without a pure disposable,
  // the last one out of the home leaves EVEN with a chosen shape.
  fil_esquecer();
  { int j;
    FILE *arq = fopen(nvt("/fileirasui.txt"), "w");
    assert(arq);
    fprintf(arq, "limite 7\nordem 1\n");
    fprintf(arq, "linha continue_watching\t0\t0\t1\tContinuar assistindo\n");
    fprintf(arq, "linha social_activity\t0\t0\t1\tAmigos assistindo\n");
    for (j = 2; j < FIL_MAX; j++)
      fprintf(arq, "linha xp_%d\t0\t2\t1\tXperience %d\n", j, j);
    fclose(arq);
    usaArquivo = 1;
    fil_teste_recarregar();
    assert(fil_n() == FIL_MAX);
    fil_registrar("canal_novo", "Canais", "addon", "tv", 12);
    assert(fil_n() == FIL_MAX);
    { int v = -1, cw = -1, so = -1, ult = -1;
      for (j = 0; j < fil_n(); j++) {
        if (!strcmp(fil_chave(j), "canal_novo")) v = j;
        if (!strcmp(fil_chave(j), "continue_watching")) cw = j;
        if (!strcmp(fil_chave(j), "social_activity")) so = j;
        { char u[16]; snprintf(u, sizeof u, "xp_%d", FIL_MAX - 1);
          if (!strcmp(fil_chave(j), u)) ult = j; }
      }
      assert(v == fil_n() - 1);        // a nova entrou, no fim
      assert(cw == 0 && so == 1);      // the app ones stayed where they were
      assert(ult < 0);                 // the LAST one with a shape left, not one from the top
      for (j = 2; j < 7; j++) {        // as primeiras `limite` ligadas ficaram
        char k[16]; snprintf(k, sizeof k, "xp_%d", j);
        assert(!strcmp(fil_chave(j), k));
      } } }
  puts("ok  tabela cheia so de escolhidas: fileira do app e topo da home nunca saem");

  // #294: with a full table, a collection read from disk (vista=0, out of the home) is NOT disposable: the new catalog takes the slot of a catalog.
  fil_esquecer();
  { int j, c = 0, n = 0;
    FILE *arq = fopen(nvt("/fileirasui.txt"), "w");
    assert(arq);
    fprintf(arq, "limite 7\nordem 1\n");
    for (j = 0; j < FIL_MAX; j++)
      fprintf(arq, "linha %s_%d\t0\t0\t1\tFileira %d\n",
              j >= FIL_MAX - 3 ? "collection_g" : "cat", j, j);
    fclose(arq);
    usaArquivo = 1;
    fil_teste_recarregar();
    assert(fil_n() == FIL_MAX);
    fil_registrar("addon_novo", "Novo", "addon", "movie", 5);
    for (j = 0; j < fil_n(); j++) {
      if (!strncmp(fil_chave(j), "collection_g_", 13)) c++;
      if (!strcmp(fil_chave(j), "addon_novo")) n = 1;
    }
    assert(n && c == 3); }
  puts("ok  tabela cheia: colecao nao e despejada na janela da troca de perfil");

  // MOVING SKIPS A LINE OUT OF THE HOME. The ghost in the middle does not eat the move: the row swaps with the next LIVE one, and the home changes along with it.
  fil_esquecer();
  fil_registrar("vivoA", "A", "Cinemeta", "movie", 4);
  fil_registrar("fantasma", "G", "AICat", "movie", 4);
  fil_registrar("vivoB", "B", "Cinemeta", "movie", 4);
  fil_remover(1);                   // the ghost is HIDDEN: it is the one that is transparent
  { const char *home[] = { "vivoA", "vivoB" };
    fil_espelhar_ordem(home, NULL, 2);
    assert(fil_mover(0, 1) == 2);   // A goes past the hidden one and stops after B
    { const char *ordem[] = { "vivoB", "fantasma", "vivoA" };
      conferir("vivo pulou a fantasma", ordem, 3); }
    // E a home reflete: A depois de B.
    { int ord[8], q = fil_unir(home, 2, ord, 8);
      assert(q == 2);
      assert(!strcmp(home[ord[0]], "vivoB") && !strcmp(home[ord[1]], "vivoA")); } }
  puts("ok  mover pula linha oculta");

  // MOVING BETWEEN TURNED-ON ROWS THE HOME HAS NOT BUILT YET (just added, in the queue): the neighbor is the next turned-on one, not "the next one the home already has".
  fil_esquecer();
  fil_registrar("h1", "H1", "X", "movie", 4);
  fil_registrar("h2", "H2", "X", "movie", 4);
  fil_registrar("nova", "Nova", "Y", "movie", 4);
  { const char *home[] = { "h1", "h2" };
    fil_espelhar_ordem(home, NULL, 2);         // nova: ligada, naHome=0
    assert(fil_mover(1, 1) == 2);              // h2 swaps with the new one, does not get stuck
    assert(!strcmp(fil_chave(1), "nova") && !strcmp(fil_chave(2), "h2"));
    assert(fil_mover(2, -1) == 1);             // e volta
    assert(fil_mover(1, -1) == 0);             // e sobe de novo, sem travar
  }
  puts("ok  mover entre ligadas que a home ainda nao montou");

  // ON THE HOME / IN THE QUEUE / OUT, AND THE QUEUE IS JUST THE ORDER. Limit 4 (the minimum is 3), six turned on: the first four are on the home, the next two in the queue,
  // and removing one from the home makes the first in the queue move up WITHOUT anyone touching it.
  fil_esquecer();
  fil_definir_limite(4);
  { int j;
    const char *n[] = { "a", "b", "c", "d", "e", "f", "g" };
    for (j = 0; j < 7; j++) fil_registrar(n[j], n[j], "X", "movie", 1);
    fil_remover(6);                       // g fora
    assert(fil_estado(0) == FIL_NA_HOME && fil_estado(3) == FIL_NA_HOME);
    assert(fil_estado(4) == FIL_NA_FILA && fil_estado(5) == FIL_NA_FILA);
    assert(fil_estado(6) == FIL_FORA);
    assert(fil_n_na_home() == 4 && fil_n_fila() == 2);
    fil_remover(1);                       // b sai da home
    assert(fil_estado(4) == FIL_NA_HOME); // e subiu sozinha
    assert(fil_estado(5) == FIL_NA_FILA);
    assert(fil_n_fila() == 1);
    // ADDING with the home full: it goes to the END of the turned-on block, in the queue, behind whoever was already waiting, and the caller finds out.
    { int est = -1, novo = fil_adicionar(1, &est);   // b volta
      int pf = -1, pb = -1;
      assert(est == FIL_NA_FILA);
      assert(!strcmp(fil_chave(novo), "b"));
      for (j = 0; j < fil_n(); j++) { if (!strcmp(fil_chave(j), "f")) pf = j; if (!strcmp(fil_chave(j), "b")) pb = j; }
      assert(pf < pb); }                  // f was waiting before: it stays in front
    assert(fil_n_fila() == 2);
    // A LIMIT THAT GOES DOWN: whoever ends up beyond it becomes OUT, not queue.
    fil_definir_limite(4);                // no change: nothing happens
    assert(fil_n_fila() == 2);
    fil_definir_limite(3);
    assert(fil_n_na_home() == 3 && fil_n_fila() == 0);
    { int ocultas = 0; for (j = 0; j < fil_n(); j++) if (fil_linha_oculta(j)) ocultas++;
      assert(ocultas == 4); } }           // g, e as tres empurradas
  puts("ok  fila: e a ordem; remover promove; limite menor manda para fora");

  // NORMALIZE: turned on beyond the limit WITHOUT the queue mark becomes out; the one the person put in the queue stays; the one the home draws (naHome) stays.
  fil_esquecer();
  fil_definir_limite(3);
  { int j, est = -1;
    const char *n[] = { "a", "b", "c", "d", "e", "f" };
    for (j = 0; j < 6; j++) fil_registrar(n[j], n[j], "X", "movie", 1);
    // e: the home drew it (guaranteed slot), it mirrors as on the home
    { const char *home[] = { "a", "b", "c", "e" }; fil_espelhar_ordem(home, NULL, 4); }
    // f: requested by the person with the home full
    { int pf = -1; for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "f")) pf = j;
      fil_adicionar(pf, &est); assert(est == FIL_NA_FILA); }
    fil_normalizar();
    for (j = 0; j < fil_n(); j++) {
      const char *k = fil_chave(j);
      // #358: d is a NEW catalog (registered in this session, untouched): it did not fit, so it waits in the queue instead of going to Out.
      if (!strcmp(k, "d")) assert(!fil_linha_oculta(j) && fil_estado(j) == FIL_NA_FILA);
      if (!strcmp(k, "e")) assert(!fil_linha_oculta(j));          // on the home: it stays
      if (!strcmp(k, "f")) assert(!fil_linha_oculta(j) && fil_estado(j) == FIL_NA_FILA);
    } }
  puts("ok  normalizar: catalogo novo que nao coube vai para a fila (#358)");

  // #358: a new addon with N catalogs. With free space all of them enter the Home; with the Home full the surplus becomes QUEUE (never OC_PESSOA / Out).
  fil_esquecer();
  fil_definir_limite(5);
  { int j, na_home = 0, na_fila = 0, fora = 0;
    char ch[32];
    for (j = 0; j < 3; j++) { snprintf(ch, sizeof ch, "n%d", j); fil_registrar(ch, ch, "Novo", "movie", 1); }
    fil_normalizar();
    for (j = 0; j < fil_n(); j++) assert(fil_estado(j) == FIL_NA_HOME);   // cabem: Home
    for (j = 3; j < 9; j++) { snprintf(ch, sizeof ch, "n%d", j); fil_registrar(ch, ch, "Novo", "movie", 1); }
    fil_normalizar();
    for (j = 0; j < fil_n(); j++) {
      if (fil_linha_oculta(j)) fora++;
      else if (fil_estado(j) == FIL_NA_FILA) na_fila++;
      else na_home++;
    }
    assert(na_home == 5 && na_fila == 4 && fora == 0);
    // O que o dono tirou de proposito continua Fora.
    { int pj = -1; for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "n1")) pj = j;
      fil_remover(pj); }
    fil_normalizar();
    for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "n1")) assert(fil_linha_oculta(j));
  }
  puts("ok  #358: addon novo cabe na Home; excedente na fila; Fora explicito fica");

  // #358: a line that WAS ALREADY in the file (without the "new" mark) beyond the limit follows the old rule: it goes to Out. The new one from the same file goes to the
  // queue, and the mark survives a reload before the sheet normalizes.
  fil_esquecer();
  { int j, achouVelha = 0, achouNova = 0;
    usaArquivo = 1;
    { FILE *f = fopen(nvt("/fileirasui-p1.txt"), "w");
      fprintf(f, "limite 3\nordem 0\n");
      fprintf(f, "linha v1\t0\t0\t1\t0\tV1\n");
      fprintf(f, "linha v2\t0\t0\t1\t0\tV2\n");
      fprintf(f, "linha v3\t0\t0\t1\t0\tV3\n");
      fprintf(f, "linha v4\t0\t0\t1\t0\tV4\n");
      fprintf(f, "linha nv\t0\t0\t1\t0\tNV\n");
      fprintf(f, "nova nv\n");
      fclose(f); }
    fil_definir_perfil(1);
    fil_teste_recarregar();      // persistence: the mark comes back from disk
    fil_normalizar();
    for (j = 0; j < fil_n(); j++) {
      if (!strcmp(fil_chave(j), "v4")) { achouVelha = 1; assert(fil_linha_oculta(j)); }
      if (!strcmp(fil_chave(j), "nv")) { achouNova = 1; assert(!fil_linha_oculta(j) && fil_estado(j) == FIL_NA_FILA); }
    }
    assert(achouVelha && achouNova);
    // the queue persists and the "new" mark has already been consumed
    fil_teste_recarregar();
    for (j = 0; j < fil_n(); j++)
      if (!strcmp(fil_chave(j), "nv")) assert(!fil_linha_oculta(j) && fil_estado(j) == FIL_NA_FILA);
    remove(nvt("/fileirasui-p1.txt"));
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  #358: linha antiga alem do limite segue Fora; marca e fila persistem");

  // PRUNING: a catalog of an addon that left the account goes; the rest stays. The list comes from the account of THIS choice's PROFILE (perfilDaLista == 1 == active profile).
  fil_esquecer();
  { int j;
    const char *ids[] = { "addonvivo" }; const char *bases[] = { "https://vivo.example" };
    // Nothing seen == everything is a candidate; but only a catalog of an absent addon falls. Before: simulates a line read from disk (vista=0) for the ghost.
    usaArquivo = 1;
    { FILE *f = fopen(nvt("/fileirasui-p1.txt"), "w");
      fprintf(f, "limite 7\nordem 0\n");
      fprintf(f, "linha addonvivo_movie_top\t0\t0\t1\tTop\n");
      fprintf(f, "linha addonmorto_movie_top\t0\t0\t1\tFantasma\n");
      fprintf(f, "linha continue_watching\t0\t0\t1\tContinuar\n");
      fprintf(f, "linha collection_x\t0\t0\t1\tColecao\n");
      fclose(f); }
    fil_definir_perfil(1);
    fil_teste_recarregar();
    assert(fil_n() == 4);
    // The live one was SEEN in this session; the ghost was not. Only the ghost falls.
    fil_registrar("addonvivo_movie_top", "Top", "Vivo", "movie", 5);
    assert(fil_podar_catalogos(ids, bases, 1, 1) == 1);
    assert(fil_n() == 3);
    for (j = 0; j < fil_n(); j++) assert(strcmp(fil_chave(j), "addonmorto_movie_top") != 0);
    // Calling it again no longer removes anything.
    assert(fil_podar_catalogos(ids, bases, 1, 1) == 0);
    remove(nvt("/fileirasui-p1.txt"));
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  poda: catalogo de addon removido sai, app e colecao ficam");

  // THE STARTUP PRUNING ON THE C9 (24/09). Profile 1 has Meu Futebol, Pluto TV and Bingecat on the account; the first round reads art/addons.txt from the PACKAGE, which
  // does not have them. The pruning ran with that list and erased its choices from fileirasui-p1.txt: Pluto "fora da home" came back on when the account arrived.
  fil_esquecer();
  { const char *ids[] = { "org.stremio.opensubtitlesv3", "app.xperience", "com.akashitv" };
    const char *bases[] = { "https://os.example", "https://xp.example", "https://ak.example" };
    int j, achouPluto = 0, achouBinge = 0, achouFut = 0;
    usaArquivo = 1;
    { FILE *f = fopen(nvt("/fileirasui-p1.txt"), "w");
      fprintf(f, "limite 16\nordem 1\n");
      fprintf(f, "linha app.xperience_movie_top\t0\t0\t1\t0\tTop\n");
      // Turned off on the TV: "Pluto TV - Channels" out of the home.
      fprintf(f, "linha org.plutotv_tv_pluto\t1\t0\t1\t0\tPluto TV - Channels\n");
      // Forma escolhida (destaque largo).
      fprintf(f, "linha com.aicat.x.nuvio_movie_list\t0\t2\t1\t0\tList for you\n");
      // Untouched: turned on, all at default.
      fprintf(f, "linha org.meufutebol_tv_canais\t0\t0\t1\t0\tMeu Futebol\n");
      fclose(f); }
    fil_definir_perfil(1);
    assert(fil_n() == 4);
    // List from the PACKAGE (it did not come from the account): nothing leaves.
    assert(fil_podar_catalogos(ids, bases, 3, 0) == 0);
    // List from the account of ANOTHER profile (profile 2, from the previous session): nothing leaves.
    assert(fil_podar_catalogos(ids, bases, 3, 2) == 0);
    assert(fil_n() == 4);
    // Really removed: custom choices also leave the file.
    assert(fil_podar_catalogos(ids, bases, 3, 1) == 3);
    assert(fil_n() == 1);
    for (j = 0; j < fil_n(); j++) {
      if (!strcmp(fil_chave(j), "org.plutotv_tv_pluto")) achouPluto = 1;
      if (!strcmp(fil_chave(j), "com.aicat.x.nuvio_movie_list")) achouBinge = 1;
      if (!strcmp(fil_chave(j), "org.meufutebol_tv_canais")) achouFut = 1;
    }
    assert(!achouPluto && !achouBinge && !achouFut);
    fil_teste_recarregar();
    fil_definir_perfil(0); fil_definir_perfil(1);
    assert(fil_n() == 1);
    remove(nvt("/fileirasui-p1.txt"));
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  poda: pacote e outro perfil preservam; remocao confirmada apaga escolhas");

  // NEW ADDON (guaranteed slot, cotacat.h): only what this profile never saw and has decided nothing about.
  fil_esquecer();
  { usaArquivo = 1;
    { FILE *f = fopen(nvt("/fileirasui-p1.txt"), "w");
      fprintf(f, "limite 7\nordem 0\n");
      fprintf(f, "linha org.visto_movie_a\t0\t0\t1\t0\tJa visto\n");
      fclose(f); }
    fil_definir_perfil(1);
    assert(fil_n() == 1);
    // It came from the file: the profile has already seen it.
    fil_registrar("org.visto_movie_a", "Ja visto", "Visto", "movie", -1);
    assert(!fil_addon_novo("org.visto", "https://visto.example"));
    // Only registered in this session, nothing chosen: new.
    fil_registrar("org.novo_movie_a", "Novo", "Novo", "movie", -1);
    fil_registrar("org.novo_movie_b", "Novo B", "Novo", "movie", -1);
    assert(fil_addon_novo("org.novo", "https://novo.example"));
    // Never registered: new (discovery has not declared it yet).
    assert(fil_addon_novo("org.nunca", "https://nunca.example"));
    // One of its rows was taken off the home: it stopped being new.
    { int j;
      for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "org.novo_movie_b")) fil_remover(j); }
    assert(!fil_addon_novo("org.novo", "https://novo.example"));
    // A similar prefix is not the same addon.
    assert(fil_addon_novo("org.nov", "https://nov.example"));
    remove(nvt("/fileirasui-p1.txt"));
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  addon novo: so o nunca visto e sem escolha");

  // FULL TABLE: what the home draws MUST fit in the list.
  //
  // The defect measured on the C9: 279 declared catalogs against a cap of 192, and six rows drawn on the home that did not exist on the rows screen,
  // with no way to move or turn them off. fil_registrar silently refused.
  fil_esquecer();
  { int j;
    char ch[32];
    for (j = 0; j < FIL_MAX; j++) {
      snprintf(ch, sizeof ch, "enche_%d", j);
      fil_registrar(ch, ch, "X", "movie", 1);
    }
    assert(fil_n() == FIL_MAX);
    // Nobody was seen or is on the home: the last one is disposable and leaves.
    for (j = 0; j < FIL_MAX; j++) fil_teste_esquecer_vista(j);
    fil_registrar("chegou_depois", "Chegou depois", "Y", "movie", 3);
    assert(fil_n() == FIL_MAX);
    assert(!strcmp(fil_chave(FIL_MAX - 1), "chegou_depois"));
    // THE ONE ABOVE DOES NOT MOVE: the eviction leaves from the end, not from the top.
    assert(!strcmp(fil_chave(0), "enche_0"));
    // Whoever is on the home cannot be evicted. Marks the last one as drawn and checks that the victim becomes the previous one.
    { const char *home[1];
      home[0] = fil_chave(FIL_MAX - 1);
      fil_espelhar_ordem(home, NULL, 1);
      for (j = 0; j < FIL_MAX - 1; j++) fil_teste_esquecer_vista(j);
      fil_registrar("mais_uma", "Mais uma", "Y", "movie", 3);
      assert(fil_n() == FIL_MAX);
      assert(!strcmp(fil_chave(FIL_MAX - 1), "mais_uma"));
      // "chegou_depois" stays in the list: it was on the home.
      { int achou = 0;
        for (j = 0; j < fil_n(); j++)
          if (!strcmp(fil_chave(j), "chegou_depois")) achou = 1;
        assert(achou); } } }
  puts("ok  tabela cheia despeja dispensavel e mantem o que esta na home");

  // THE PERSON'S SETUP IS NOT EVICTED FOR LACK OF SPACE: with all the lines turned off (which is her choice), the new one stays out, but the log
  // says so, which was what was missing.
  fil_esquecer();
  { int j;
    char ch[32];
    for (j = 0; j < FIL_MAX; j++) {
      snprintf(ch, sizeof ch, "cfg_%d", j);
      fil_registrar(ch, ch, "X", "movie", 1);
      fil_remover(j);                 // desliga: e escolha da pessoa
      fil_teste_esquecer_vista(j);
    }
    assert(fil_n() == FIL_MAX);
    fil_registrar("nao_cabe", "Nao cabe", "Y", "movie", 3);
    assert(fil_n() == FIL_MAX);
    for (j = 0; j < fil_n(); j++) assert(strcmp(fil_chave(j), "nao_cabe") != 0); }
  puts("ok  tabela cheia nao despeja o que a pessoa configurou");

  // OUTSIDE THE QUOTA, BUT CHOOSABLE (#126). The catalog the declaration quota did not read gets in through fil_registrar_se_couber: it appears in the list so it can
  // be turned on, never evicts anyone, and fil_escolhida only answers for it after the person puts it on the home.
  fil_esquecer();
  { int j, i, estado = -1;
    char ch[32];
    fil_definir_limite(3);
    for (j = 0; j < 5; j++) {
      snprintf(ch, sizeof ch, "cand_%d", j);
      fil_registrar(ch, ch, "Ultra MAX", "movie", -1);
    }
    fil_registrar_se_couber("ultra_150", "Ultra 150", "Ultra MAX", "movie");
    assert(fil_n() == 6);
    assert(!strcmp(fil_chave(5), "ultra_150"));         // at the end, after the candidates
    assert(fil_escolhida("cand_0") == 0);               // dentro do limite
    assert(fil_escolhida("cand_2") == 2);
    assert(fil_escolhida("cand_3") == -1);              // ligada so por ter entrado
    assert(fil_escolhida("ultra_150") == -1);           // listada, nao escolhida
    assert(fil_escolhida("nao_existe") == -1);
    // The sheet opens (normalizes; #358: the NEW candidates that did not fit go to the queue, not to "fora"), the person takes one off the home, cand_3 moves up,
    // and puts the one outside the quota in: now it is chosen (it stays in the queue, home full).
    fil_normalizar();
    assert(fil_escolhida("ultra_150") == -1);
    fil_remover(0);
    assert(fil_escolhida("cand_0") == -1);              // oculta nao e escolha
    i = fil_adicionar(5, &estado);
    assert(i >= 0 && estado == FIL_NA_FILA);
    assert(fil_escolhida("ultra_150") >= 0);
    // Full table: the registration of the one outside the quota stays out, silently, and does not evict a single disposable line.
    fil_esquecer();
    for (j = 0; j < FIL_MAX; j++) {
      snprintf(ch, sizeof ch, "cheia_%d", j);
      fil_registrar(ch, ch, "X", "movie", -1);
      fil_teste_esquecer_vista(j);
    }
    fil_registrar_se_couber("sem_lugar", "Sem lugar", "X", "movie");
    assert(fil_n() == FIL_MAX);
    for (j = 0; j < fil_n(); j++) assert(strcmp(fil_chave(j), "sem_lugar") != 0);
    assert(!strcmp(fil_chave(FIL_MAX - 1), "cheia_767") || FIL_MAX != 768);
    fil_definir_limite(FIL_LIMITE_PADRAO); }
  puts("ok  catalogo fora da cota e listado, escolhivel e nunca despeja");

  // THE HIGHLIGHT SOURCE: it survives the file, and a file written by a version that does not know it keeps working.
  fil_esquecer();
  usaArquivo = 1;
  remove(nvt("/fileirasui.txt"));
  fil_teste_recarregar();
  assert(!strcmp(fil_hero_fonte(), ""));          // padrao: automatico
  fil_registrar("continuar", "Continuar assistindo", "", "", 5);
  fil_definir_hero_fonte("*");
  assert(!strcmp(fil_hero_fonte(), "*"));
  fil_teste_recarregar();
  assert(!strcmp(fil_hero_fonte(), "*"));         // veio do arquivo
  fil_definir_hero_fonte("continuar");
  fil_teste_recarregar();
  assert(!strcmp(fil_hero_fonte(), "continuar"));
  // File from an EARLIER version (without the `hero` line): it reads without complaint and the highlight goes back to automatic, instead of inheriting garbage.
  { FILE *f = fopen(nvt("/fileirasui.txt"), "w");
    assert(f);
    fputs("limite 7\nordem 1\nlinha continuar\t0\t0\t1\t0\tContinuar assistindo\n", f);
    fclose(f); }
  fil_teste_recarregar();
  assert(!strcmp(fil_hero_fonte(), ""));
  puts("ok  fonte do destaque grava, le e tolera arquivo antigo");

  // SEED ONLY FOR PROFILE 1. The old fileirasui.txt is the choice of whoever used the app before profiles, which always synced profile 1. Owner's report on the C9:
  // profile 2 opened with profile 1's order, limit and highlight. A profile without its own file that is not 1 starts from the default.
  fil_esquecer();
  usaArquivo = 1;
  remove(nvt("/fileirasui-p1.txt"));
  remove(nvt("/fileirasui-p2.txt"));
  { FILE *f = fopen(nvt("/fileirasui.txt"), "w");
    assert(f);
    fputs("limite 11\nordem 1\nhero *\nlinha catDoUm\t0\t0\t1\t0\tDo perfil 1\n", f);
    fclose(f); }
  fil_definir_perfil(2);
  assert(fil_limite() == FIL_LIMITE_PADRAO);
  assert(fil_n() == 0);
  assert(!fil_tem_ordem());
  assert(!strcmp(fil_hero_fonte(), ""));
  fil_definir_perfil(1);
  assert(fil_limite() == 11);
  assert(fil_n() == 1 && !strcmp(fil_chave(0), "catDoUm"));
  assert(!strcmp(fil_hero_fonte(), "*"));
  // Going back to 2 still has nothing from 1 (and the highlight resets to zero, as before).
  fil_definir_perfil(2);
  assert(fil_n() == 0 && !strcmp(fil_hero_fonte(), "") && fil_limite() == FIL_LIMITE_PADRAO);
  remove(nvt("/fileirasui.txt"));
  remove(nvt("/fileirasui-p1.txt"));
  remove(nvt("/fileirasui-p2.txt"));
  fil_definir_perfil(0);
  usaArquivo = 0;
  puts("ok  fileirasui.txt antigo semeia so o perfil 1");

  // ISSUE #197 (UA55TU8200, Tizen 5.5): holding the arrow on the "limite de fileiras" passed through every value, and EACH step down sent to "Fora da Home"
  // whatever was beyond it. Log 12448: limit 15 -> 3 -> 20 and the home ended with "2 fileiras na tela (limite 20, 16 fileira(s) no catalogo)". Now the burst only
  // counts at the end of the edit, and only the final value.
  fil_esquecer();
  fil_definir_limite(10);
  { int j, ocultas;
    char n[12][8];
    for (j = 0; j < 12; j++) { snprintf(n[j], sizeof n[j], "r%d", j); fil_registrar(n[j], n[j], "X", "movie", 1); }
    for (j = 10; j >= 3; j--) fil_ajustar_limite(j);    // desce ate 3...
    for (j = 4; j <= 20; j++) fil_ajustar_limite(j);    // ...e sobe ate 20
    fil_confirmar_limite();
    for (ocultas = 0, j = 0; j < fil_n(); j++) if (fil_linha_oculta(j)) ocultas++;
    assert(ocultas == 0 && fil_limite() == 20 && fil_n_na_home() == 12);
    // A burst that ENDS lower: the owner's decision applies, out of the home.
    for (j = 19; j >= 5; j--) fil_ajustar_limite(j);
    assert(fil_n_na_home() == 5 && fil_n_fila() == 7);   // before confirming: nothing hidden
    fil_confirmar_limite();
    for (ocultas = 0, j = 0; j < fil_n(); j++) if (fil_linha_oculta(j)) ocultas++;
    assert(ocultas == 7 && fil_n_fila() == 0);
    fil_confirmar_limite();                              // no burst: nothing
    for (ocultas = 0, j = 0; j < fil_n(); j++) if (fil_linha_oculta(j)) ocultas++;
    assert(ocultas == 7); }
  puts("ok  #197: rajada no limite so esconde pelo valor final");

  // ISSUE #197, the other half: a catalog the quota left out enters the list for CHOICE (fil_registrar_se_couber) and came in TURNED ON. With free slots on the home
  // (the burst above had opened them), it stayed within the limit, fil_escolhida reported it as chosen on the TV, and the next round requested it: the Xperience actor
  // rows in manifest order (Mahershala Ali, Matthew McConaughey...) appeared on the home without anyone choosing them.
  fil_esquecer();
  fil_definir_limite(20);
  { int j, est = -1, pf = -1;
    fil_registrar("cw", "Continuar", "", "", 3);
    fil_registrar("cand", "Trending", "Xperience", "movie", 12);
    fil_registrar_se_couber("fora_a", "Mahershala Ali", "Xperience", "movie");
    fil_registrar_se_couber("fora_b", "Matthew McConaughey", "Xperience", "movie");
    assert(fil_escolhida("fora_a") < 0 && fil_escolhida("fora_b") < 0);
    assert(fil_escolhida("cand") == 1);
    for (j = 0; j < fil_n(); j++) {
      if (!strcmp(fil_chave(j), "fora_a")) { assert(fil_estado(j) == FIL_FORA); pf = j; }
      if (!strcmp(fil_chave(j), "fora_b")) assert(fil_estado(j) == FIL_FORA);
    }
    // It is not the person's choice: the quota does not treat it as turned off (the account's order may still request it) and it takes neither a slot nor the queue.
    assert(!fil_oculta("fora_a"));
    assert(fil_n_na_home() == 2 && fil_n_fila() == 0);
    // When discovery requests it (it becomes a candidate), it is then turned on.
    fil_registrar("fora_b", "Matthew McConaughey", "Xperience", "movie", 12);
    for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "fora_b")) assert(fil_estado(j) == FIL_NA_HOME);
    // The person ADDS it through the "Fora" tab: it enters the home, which has a slot.
    for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "fora_a")) pf = j;
    fil_adicionar(pf, &est);
    assert(est == FIL_NA_HOME && fil_escolhida("fora_a") >= 0);
    // E se ela a REMOVE, e escolha: fil_oculta passa a valer.
    for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "fora_a")) pf = j;
    fil_remover(pf);
    assert(fil_oculta("fora_a")); }
  puts("ok  #197: fora da cota entra fora da home, sem tomar vaga");

  // ONE-TIME CLEANUP OF #197 on a file IN THE REPORTER'S FORMAT, rebuilt from logs 12448/12454/12489 (UA55TU8200): limit 12, own order, 768 lines; the rows the home had
  // before the burst (Movies, Series, AI for you, IMDb Top 100...) hidden; the Xperience actor rows in manifest order (Mahershala Ali ... Paul Rudd) turned on; the rest of
  // Xperience hidden by the normalization; a catalog the person added on the TV (PenguPlay) and one she removed (HdHub): these two must not change.
  { static const char *XP = "app.xperience.7d740fc3-61dd-4b90-8bd6-6eded683626e";
    static const char *BC = "com.aicat.4shiv27.nuvio";
    static const char *ATORES[] = { "mahershala_ali", "matthew_mcconaughey", "melissa_mccarthy",
      "meryl_streep", "michael_b_jordan", "michael_herbig", "michelle_yeoh", "mila_kunis",
      "millie_bobby_brown", "natalie_portman", "nicolas_cage", "nicole_kidman", "oscar_isaac",
      "owen_wilson", "pascal", "paul_mescal", "paul_rudd" };
    #define N_ATORES 17
    char conta[9][160];
    const char *contaP[9];
    int j, total = 0, restantes;
    FILE *f;
    snprintf(conta[0], 160, "%s_movie_trending_movies", XP);
    snprintf(conta[1], 160, "%s_movie_bw_spiderman", XP);
    snprintf(conta[2], 160, "%s_movie_movies", XP);
    snprintf(conta[3], 160, "%s_series_series", XP);
    snprintf(conta[4], 160, "%s_series_bw_safed_sagar", XP);
    snprintf(conta[5], 160, "%s_movie_actor_ana_de_armas_movies", XP);
    snprintf(conta[6], 160, "%s_movie_ai_for_you", BC);
    snprintf(conta[7], 160, "%s_series_ai_for_you", BC);
    snprintf(conta[8], 160, "%s_movie_imdb_top_100", XP);
    for (j = 0; j < 9; j++) contaP[j] = conta[j];
    fil_esquecer();
    usaArquivo = 1;
    f = fopen(nvt("/fileirasui.txt"), "w");
    assert(f);
    fputs("# Fileiras da Home\nlimite 12\nordem 1\n", f);
    fputs("linha continue_watching\t0\t0\t1\t0\tContinuar assistindo\n", f); total++;
    fputs("linha social_activity\t0\t0\t1\t0\tEntre amigos\n", f); total++;
    fprintf(f, "linha %s\t0\t0\t1\t0\tTrending - Movie\n", conta[0]); total++;
    fprintf(f, "linha %s\t0\t0\t1\t0\tBecause you watched Spider-Man\n", conta[1]); total++;
    for (j = 2; j < 9; j++) { fprintf(f, "linha %s\t1\t0\t1\t0\tDa conta %d\n", conta[j], j); total++; }
    fputs("linha com.penguplay_movie_top\t0\t0\t1\t0\tPenguPlay Top\n", f); total++;
    fputs("linha com.stremio.HdHub_movie_latest\t1\t0\t1\t0\tHdHub Latest\n", f); total++;
    fputs("linha collection_streaming\t0\t0\t1\t0\tStreaming\n", f); total++;
    for (j = 0; j < N_ATORES; j++) { fprintf(f, "linha %s_movie_actor_%s_movies\t0\t0\t1\t0\tAtor %d - Movie\n", XP, ATORES[j], j); total++; }
    for (j = 0; total < FIL_MAX; j++, total++)
      fprintf(f, "linha %s_movie_outro_%d\t1\t0\t1\t0\tOutro %d\n", XP, j, j);
    fclose(f);
    fil_teste_recarregar();
    assert(fil_n() == FIL_MAX && fil_limite() == 12);
    assert(fil_migrar_197(contaP, 9) == 7 + N_ATORES);
    for (j = 2; j < 9; j++) assert(!fil_oculta(conta[j]));                 // (a) voltaram
    for (j = 0; j < fil_n(); j++) {
      const char *k = fil_chave(j);
      if (strstr(k, "_movie_actor_") && strstr(k, XP) && !strstr(k, "ana_de_armas"))
        assert(fil_estado(j) == FIL_FORA && !fil_oculta(k));              // (b) sugestao
      if (!strcmp(k, "com.penguplay_movie_top")) assert(fil_estado(j) != FIL_FORA);
      if (!strcmp(k, "com.stremio.HdHub_movie_latest")) assert(fil_oculta(k));
      if (strstr(k, "_movie_outro_")) assert(fil_oculta(k));
    }
    assert(fil_escolhida(conta[2]) >= 0 && fil_escolhida(conta[8]) >= 0);
    assert(fil_n_na_home() == 13 && fil_n_capacidade() == 10);
    assert(fil_n_fila() == 0); // CW/social/collection do not consume catalogue slots
    // ONCE ONLY: the mark was written to the file, and in memory it no longer runs.
    { static char buf[300000]; size_t n; FILE *g = fopen(nvt("/fileirasui.txt"), "r");
      assert(g); n = fread(buf, 1, sizeof buf - 1, g); buf[n] = 0; fclose(g);
      assert(strstr(buf, "\nmigracao 197\n")); }
    assert(fil_migrar_197(contaP, 9) == 0); }
  puts("ok  #197 limpeza: arquivo do relator volta a home dele, uma vez so");

  // The mark holds on disk: a file with "migracao 197" is not touched, and a file WITHOUT the defect's pattern only gets the mark.
  { FILE *f;
    const char *conta[] = { "xp_movie_a" };
    int j;
    fil_esquecer();
    f = fopen(nvt("/fileirasui.txt"), "w");
    fputs("limite 7\nordem 1\nmigracao 197\nlinha xp_movie_a\t1\t0\t1\t0\tA\n", f);
    for (j = 0; j < 300; j++) fprintf(f, "linha xp_movie_i%d\t%d\t0\t1\t0\tI%d\n", j, j < 150, j);
    fclose(f);
    fil_teste_recarregar();
    assert(fil_migrar_197(conta, 1) == 0 && fil_oculta("xp_movie_a"));
    fil_esquecer();
    f = fopen(nvt("/fileirasui.txt"), "w");
    fputs("limite 7\nordem 1\nlinha xp_movie_a\t1\t0\t1\t0\tA\nlinha xp_movie_b\t0\t0\t1\t0\tB\n", f);
    fclose(f);
    fil_teste_recarregar();
    assert(fil_migrar_197(conta, 1) == 0 && fil_oculta("xp_movie_a"));   // small: out of the pattern
    { char buf[256]; size_t n; f = fopen(nvt("/fileirasui.txt"), "r"); n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose(f);
      assert(strstr(buf, "migracao 197")); }
    assert(fil_migrar_197(conta, 1) == 0);
    fil_esquecer();
    remove(nvt("/fileirasui.txt"));
    usaArquivo = 0; }
  puts("ok  #197 limpeza: marca no arquivo; fora do padrao nao mexe");

  // THE HOME READS THE SAME STATE AS THE EDITOR (fil_estado_chave). Limit 3, four turned on: "d" is the queue and the home may not draw it; "z" turned off is out;
  // a key the table does not know returns -1 (the home does not bar it).
  fil_esquecer();
  fil_definir_limite(3);
  { const char *n[] = { "a", "b", "c", "d", "z" };
    int j;
    for (j = 0; j < 5; j++) fil_registrar(n[j], n[j], "X", "movie", 1);
    fil_remover(4);
    assert(fil_estado_chave("a") == FIL_NA_HOME && fil_estado_chave("c") == FIL_NA_HOME);
    assert(fil_estado_chave("d") == FIL_NA_FILA);
    assert(fil_estado_chave("z") == FIL_FORA);
    assert(fil_estado_chave("nunca") == -1 && fil_estado_chave("") == -1);
    fil_remover(0);                              // abre vaga: d entra sozinha
    assert(fil_estado_chave("d") == FIL_NA_HOME); }
  puts("ok  estado por chave: fila e fora nao entram na home");

  // #319: REMOVING (OR TURNING OFF) AN ADDON TAKES ITS ROWS OFF THE HOME. Log S3R7Q0: Pluto TV turned off on the account and the pruning "adiada: 1 addon(s) sem manifesto
  // lido" (postponed: 1 addon(s) without a manifest read) forever. The turned-off one has no id (it does not enter the round); only a TURNED-ON one without an id makes the round
  // incomplete, and that decision belongs to discovery. Here: (1) the pruning matches the removed one even with a turned-off one without an id in the list; (2) a row WITH a choice
  // from a removed/turned-off addon does not take a slot of the limit: the real ones after it stay on the home.
  fil_esquecer();
  { int j;
    const char *ids[]   = { "addonvivo", "" };               // 2o: desligado, sem id
    const char *bases[] = { "https://vivo.example", "https://off.example" };
    const int ativos[]  = { 1, 0 };
    usaArquivo = 1;
    { FILE *f = fopen(nvt("/fileirasui-p1.txt"), "w");
      fprintf(f, "limite 3\nordem 1\n");
      // a ghost with a choice (shape = 2) BEFORE the real ones: without the fix it spends one of the 2 slots and "real2" falls to the queue.
      fprintf(f, "linha addonmorto_movie_top\t0\t2\t1\tFantasma\n");
      fprintf(f, "linha addonvivo_movie_real1\t0\t0\t1\tReal1\n");
      fprintf(f, "linha addonvivo_movie_real2\t0\t0\t1\tReal2\n");
      fprintf(f, "linha addonvivo_movie_real3\t0\t0\t1\tReal3\n");
      fprintf(f, "linha addonmorto_movie_solto\t0\t0\t1\tSolto\n");  // sem escolha
      fclose(f); }
    fil_definir_perfil(1);
    fil_teste_recarregar();
    assert(fil_n() == 5);
    assert(fil_estado_chave("addonvivo_movie_real3") == FIL_NA_FILA);   // o defeito
    // discovery registers the two catalogs of the live addon in this round
    fil_registrar("addonvivo_movie_real1", "Real1", "Vivo", "movie", 5);
    fil_registrar("addonvivo_movie_real2", "Real2", "Vivo", "movie", 5);
    fil_registrar("addonvivo_movie_real3", "Real3", "Vivo", "movie", 5);
    // Unknown identity of the turned-off one: we do not yet know who was removed.
    assert(fil_podar_catalogos(ids, bases, 2, 1) == 0);
    assert(fil_n() == 5);
    assert(fil_marcar_sem_addon(ids, bases, ativos, 2, 1) == 2);
    assert(fil_estado_chave("addonmorto_movie_top") == FIL_FORA);
    assert(fil_estado_chave("addonvivo_movie_real1") == FIL_NA_HOME);
    assert(fil_estado_chave("addonvivo_movie_real3") == FIL_NA_HOME);
    assert(fil_marcar_sem_addon(ids, bases, ativos, 2, 2) == 0);
    assert(fil_marcar_sem_addon(ids, bases, ativos, 2, 0) == 0);
    { const char *ids2[] = { "addonvivo", "desligado" };
      assert(fil_podar_catalogos(ids2, bases, 2, 1) == 2);
      assert(fil_n() == 3);
      for (j = 0; j < fil_n(); j++) assert(strncmp(fil_chave(j), "addonmorto_", 11)); }
    // Reinstall and new discovery: a new default, not the shape that was erased.
    { const int todos[] = { 1, 1 };
      const char *ids2[] = { "addonvivo", "addonmorto" };
      const char *bases2[] = { "https://vivo.example", "https://off.example" };
      assert(fil_podar_catalogos(ids2, bases2, 2, 1) == 0);
      fil_registrar("addonmorto_movie_top", "Novo", "Novo", "movie", 5);
      fil_marcar_sem_addon(ids2, bases2, todos, 2, 1);
      for (j = 0; j < fil_n(); j++) if (!strcmp(fil_chave(j), "addonmorto_movie_top"))
        assert(fil_linha_tipo(j) == FIL_TIPO_AUTO); }
    remove(nvt("/fileirasui-p1.txt"));
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  #319: addon removido/desligado nao ocupa vaga da home e a poda nao fica adiada");

  // #545: A CATALOG NO MANIFEST DECLARES THIS SESSION (Bingecat's rotating
  // "because_watched_*" keys, Xperience catalogs pushed out by the per-addon
  // quota) kept a Home slot while its add-on stayed enabled. Discovery only
  // fetches declared catalogs, so it fetched rows past them; the Home then
  // dropped those as "queue" ("5 fileiras na tela ... 13 no catalogo").
  fil_esquecer();
  { const char *decl[] = { "vivo_movie_real1", "vivo_movie_real2", "vivo_movie_real3" };
    usaArquivo = 1;
    { FILE *f = fopen(nvt("/fileirasui-p1.txt"), "w");
      fprintf(f, "limite 3\nordem 1\n");
      fprintf(f, "linha vivo_movie_velha1\t0\t0\t1\tVelha1\n");
      fprintf(f, "linha vivo_movie_real1\t0\t0\t1\tReal1\n");
      fprintf(f, "linha vivo_movie_velha2\t0\t0\t1\tVelha2\n");
      fprintf(f, "linha vivo_movie_real2\t0\t0\t1\tReal2\n");
      fprintf(f, "linha vivo_movie_real3\t0\t0\t1\tReal3\n");
      fclose(f); }
    fil_definir_perfil(1);
    fil_teste_recarregar();
    fil_marcar_declaradas(decl, 3, 1);
    // Discovery registers candidates, then lists quota-excluded catalogs.
    { FilPassada passada = fil_passada_ler();
      int k;
      for (k = 0; k < 3; k++)
        fil_registrar_de(&passada, decl[k], "", "Vivo", "movie", -1);
      fil_registrar_se_couber_de(&passada, "vivo_movie_velha1", "Velha1", "Vivo", "movie");
      fil_registrar_se_couber("vivo_movie_velha2", "Velha2", "Vivo", "movie"); }
    assert(fil_estado_chave("vivo_movie_real2") == FIL_NA_HOME);
    assert(fil_estado_chave("vivo_movie_real3") == FIL_NA_HOME);
    assert(fil_estado_chave("vivo_movie_velha1") == FIL_FORA);
    assert(fil_estado_chave("vivo_movie_velha2") == FIL_FORA);
    assert(fil_n() == 5); /* Excluded rows remain available in Settings. */
    assert(fil_n_na_home() == 3 && fil_n_fila() == 0);
    // declared again: the row is back exactly where it was
    fil_registrar("vivo_movie_velha1", "Velha1", "Vivo", "movie", 5);
    assert(fil_estado_chave("vivo_movie_velha1") == FIL_NA_HOME);
    assert(fil_estado_chave("vivo_movie_real3") == FIL_NA_FILA);
    remove(nvt("/fileirasui-p1.txt"));
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  #545: catalogo que nenhum manifesto declara nao ocupa vaga da home");

  // #545: Explicit additions must regain quota priority while unavailable
  // catalogs still consume no Home or queue slots.
  for (int full = 0; full <= 1; full++) {
    const char *decl[] = { "vivo_movie_a", "vivo_movie_b", "vivo_movie_c" };
    const char *selected[] = { "vivo_movie_a", "vivo_movie_b", "vivo_movie_c", "vivo_movie_quota" };
    int count = full ? 3 : 2, state;
    fil_esquecer();
    fil_definir_perfil(1);
    fil_definir_limite(3);
    for (int k = 0; k < count; k++)
      fil_registrar(decl[k], "", "Vivo", "movie", 5);
    fil_registrar("vivo_movie_quota", "", "Vivo", "movie", 5);
    fil_marcar_declaradas(decl, count, 1);
    fil_registrar_se_couber("vivo_movie_quota", "", "Vivo", "movie");
    assert(fil_escolhida("vivo_movie_quota") == -1);
    fil_adicionar(fil_teste_achar("vivo_movie_quota"), &state);
    assert(state == (full ? FIL_NA_FILA : FIL_NA_HOME));
    assert(fil_escolhida("vivo_movie_quota") == count);
    // Refresh eligibility (ajustes.c fileirasReagir): the explicit add stays
    // chosen and seen even though fil_linha_oculta() excludes it by semDecl.
    { int qi = fil_teste_achar("vivo_movie_quota");
      assert(qi >= 0 && fil_linha_oculta(qi) && fil_linha_vista(qi));
      assert(fil_escolhida("vivo_movie_quota") < fil_limite() == !full); }
    fil_normalizar();
    assert(fil_escolhida("vivo_movie_quota") == count);
    assert(fil_estado_chave("vivo_movie_quota") == FIL_FORA);
    assert(fil_n_na_home() == count && fil_n_capacidade() == count && fil_n_fila() == 0);
    // The next discovery admits the explicitly selected catalog.
    if (!full) selected[2] = "vivo_movie_quota";
    fil_marcar_declaradas(selected, count + 1, 1);
    fil_registrar("vivo_movie_quota", "", "Vivo", "movie", 5);
    fil_normalizar();
    assert(fil_estado_chave("vivo_movie_quota") == state);
    assert(fil_n_na_home() == 3 && fil_n_fila() == full);
    fil_definir_perfil(0);
  }
  puts("ok  #545: explicit additions regain quota priority without consuming unavailable slots");

  // #365: GHOSTS IN "FORA DA HOME". Once the addon is removed, its "Fora da Home" rows (the automatic suggestion, hidden=2, and the unpunished hidden left over from an old file,
  // hidden=1, with no choice left) stayed in the "Fora da Home" tab forever: #204 only evicts the intruder via orfaDespejavel (which requires !vista of the CURRENT round) and only
  // above 25% of the table; the "on addon removal" cleanup goes into marcar_sem_addon, which is what knows the addon is gone, but only for the UNTOUCHED queue: a suggestion, or a
  // hidden-by-the-person with no saved visibility (old file), with default size/shape, with no queue and not the source of the highlight.
  fil_esquecer();
  { const char *vivos[] = { "addonvivo", "addonmorto" };
    const char *bases[] = { "https://vivo.example", "https://off.example" };
    int ativos[] = { 1, 0 };   // addonmorto removido da conta
    char nomeLixo[FIL_CHAVE], tituloLixo[FIL_TITULO];
    int k, lixo = 0;
    usaArquivo = 1;
    { FILE *f = fopen(nvt("/fileirasui-p1.txt"), "w");
      fprintf(f, "limite 16\n");
      fprintf(f, "linha addonvivo_movie_a\t0\t0\t1\tVivo A\n");
      // Hidden by the person one day, with nothing else chosen saved.
      fprintf(f, "linha addonmorto_movie_pessoa\t1\t0\t1\tMorto Pessoa\n");
      // Sugestao automatica de fora-da-cota (oculta=2).
      fprintf(f, "linha addonmorto_movie_auto\t2\t0\t1\tMorto Auto\n");
      // Out of the home with a REAL choice (visPessoal): it stays.
      fprintf(f, "linha addonmorto_movie_escolha\t1\t0\t1\tMorto Escolha\n");
      fprintf(f, "visibilidade addonmorto_movie_escolha\n");
      // Turned on and unwanted (#204 already handles it through orfaDespejavel when the volume goes past 25%; here they only stay marked out, but they must
      // gain the FIL_FORA state on the screen).
      for (k = 0; k < 100; k++) {
        snprintf(nomeLixo, sizeof nomeLixo, "addonmorto_movie_lixo%d", k);
        snprintf(tituloLixo, sizeof tituloLixo, "Lixo %d", k);
        fprintf(f, "linha %s\t0\t0\t1\t%s\n", nomeLixo, tituloLixo);
      }
      fclose(f); }
    fil_definir_perfil(1);
    assert(fil_n() == 4 + 100);
    assert(fil_teste_achar("addonmorto_movie_pessoa") >= 0);
    assert(fil_teste_achar("addonmorto_movie_auto") >= 0);
    assert(fil_teste_achar("addonmorto_movie_escolha") >= 0);
    // The discovery round: only the live one declares things; marcar records the state of the addon that left, and clears what has no reason left to stay.
    fil_registrar("addonvivo_movie_a", "Vivo A", "Vivo", "movie", 5);
    { int mudado = fil_marcar_sem_addon(vivos, bases, ativos, 2, 1);
      assert(mudado >= 102); }
    assert(fil_teste_achar("addonmorto_movie_pessoa") < 0);
    assert(fil_teste_achar("addonmorto_movie_auto") < 0);
    // The real choice (visPessoal) stays, as it always did.
    assert(fil_teste_achar("addonmorto_movie_escolha") >= 0);
    // O vivo e o lixo ligado (sem oculta) ficam; 100 + 1 escolha + 1 vivo.
    assert(fil_n() == 102);
    for (k = 0; k < fil_n(); k++)
      if (!strncmp(fil_chave(k), "addonmorto_movie_lixo", 21)) lixo++;
    assert(lixo == 100);
    assert(fil_teste_achar("addonvivo_movie_a") >= 0);
    remove(nvt("/fileirasui-p1.txt"));
    fil_definir_perfil(0);
    usaArquivo = 0; }
  puts("ok  #365: catalogo intocado de addon removido sai da aba Fora da Home");

  // #504 (Tizen 6.0, 2.0.5): the same line, but SEEN in this session (discovery registered it in the round in which the addon left) escapes both cleanups: fil_podar_catalogos and
  // the #365 block require !vista. semAddon marked, hidden=0, no choice: it becomes FIL_FORA and stays in the "Not on home" tab forever. The sheet (fil_normalizar, which runs on each
  // opening) has to drop it, together with any other untouched row from a removed addon.
  fil_esquecer();
  { const char *vivos[] = { "addonvivo" };
    const char *bases[] = { "https://vivo.example" };
    int ativos[] = { 1 };
    fil_definir_perfil(1);
    fil_definir_limite(16);
    // The live one occupies the home; of the two from the dead one: one turned on and seen (the gap), one with a real choice (visPessoal), which MUST NOT leave.
    fil_registrar("addonvivo_movie_a", "Vivo A", "Vivo", "movie", 5);
    fil_registrar("bingecat_movie_top", "Top - Filme", "BingCat", "movie", 5);
    { int i;
      fil_registrar("bingecat_movie_keep", "Keep", "BingCat", "movie", 5);
      i = fil_teste_achar("bingecat_movie_keep");
      fil_alternar(i);   // a pessoa desligou: escolha (visPessoal)
    }
    // the addon left the account: semAddon marks it, but the seen and the chosen ones stay
    fil_marcar_sem_addon(vivos, bases, ativos, 1, 1);
    assert(fil_teste_achar("bingecat_movie_top") >= 0);   // ainda la: vista
    assert(fil_estado_chave("bingecat_movie_top") == FIL_FORA);
    // abrir a folha: some o fantasma, fica a escolha
    fil_normalizar();
    assert(fil_teste_achar("bingecat_movie_top") < 0);
    assert(fil_teste_achar("bingecat_movie_keep") >= 0);
    assert(fil_teste_achar("addonvivo_movie_a") >= 0);
    assert(fil_estado_chave("addonvivo_movie_a") == FIL_NA_HOME);
    fil_definir_perfil(0); }
  puts("ok  #504: fileira vista de addon removido sai da lista ao abrir a folha");

  // #327: "Adicionada a Home" (added to Home) for a catalog swallowed by a collection folder changed nothing (emColecao stayed turned on). The local choice wins over the collection.
  { int est = -1, i, dentro[2] = { 1, 1 }, fora[2] = { 0, 0 };
    const char *chs[2] = { "x_movie_a", "x_movie_b" };
    fil_esquecer();
    fil_definir_limite(7);
    fil_registrar("x_movie_a", "A", "X", "movie", 5);
    fil_registrar("x_movie_b", "B", "X", "movie", 5);
    fil_conta_reconciliar(chs, fora, dentro, 2);
    assert(fil_estado_chave("x_movie_a") == FIL_FORA);
    assert(!fil_adicionada_na_tv("x_movie_a"));
    i = -1;
    { int k; for (k = 0; k < fil_n(); k++) if (!strcmp(fil_chave(k), "x_movie_a")) i = k; }
    assert(i >= 0);
    i = fil_adicionar(i, &est);
    assert(est == FIL_NA_HOME);
    assert(fil_estado_chave("x_movie_a") == FIL_NA_HOME);
    assert(fil_adicionada_na_tv("x_movie_a"));
    // the next reconciliation (the sync) returns the catalog to the folder, unless whoever reconciles respects the local choice: the contract is fil_adicionada_na_tv
    assert(fil_adicionada_na_tv("x_movie_a") && !fil_adicionada_na_tv("x_movie_b"));
    fil_remover(i);
    assert(!fil_adicionada_na_tv("x_movie_a")); }
  puts("ok  #327: adicionar um catalogo de pasta de colecao o traz para a Home");
  // 2.0.4 (Discord + owner): a catalog TURNED OFF by the account's order. OK in the editor said "Added to Home" and the line stayed in "Not on Home"; the next sync also
  // reapplied the turned-off state.
  { int est = -1, i = -1, k, contaOff[1] = { 1 }, nada[1] = { 0 };
    const char *chs[1] = { "cine_movie_top" };
    fil_esquecer();
    fil_definir_limite(7);
    fil_registrar("cine_movie_top", "Featured", "Cinemeta", "movie", 5);
    fil_conta_reconciliar(chs, contaOff, nada, 1);
    assert(fil_estado_chave("cine_movie_top") == FIL_FORA);
    for (k = 0; k < fil_n(); k++) if (!strcmp(fil_chave(k), "cine_movie_top")) i = k;
    i = fil_adicionar(i, &est);
    assert(est == FIL_NA_HOME);
    assert(fil_estado_chave("cine_movie_top") == FIL_NA_HOME);
    fil_conta_reconciliar(chs, contaOff, nada, 1);   // o sync seguinte
    assert(fil_estado_chave("cine_movie_top") == FIL_NA_HOME);
    fil_remover(i);
    fil_conta_reconciliar(chs, contaOff, nada, 1);
    assert(fil_estado_chave("cine_movie_top") == FIL_FORA); }
  puts("ok  adicionar vence o desligado da conta, e o sync nao desfaz");

  // #360: adding with the account TURNED ON does not freeze the row on this TV. The account owns the state (one-way sync): if it turns it off later, it hides here too.
  // Only an add MADE against the turned-off one already known is kept forever.
  { int est = -1, i = -1, k, contaOn[1] = { 0 }, contaOff[1] = { 1 }, nada[1] = { 0 };
    const char *chs[1] = { "cine_movie_top" };
    fil_esquecer();
    fil_definir_limite(7);
    fil_registrar("cine_movie_top", "Featured", "Cinemeta", "movie", 5);
    fil_conta_reconciliar(chs, contaOn, nada, 1);        // a conta diz LIGADA
    assert(fil_estado_chave("cine_movie_top") == FIL_NA_HOME);
    for (k = 0; k < fil_n(); k++) if (!strcmp(fil_chave(k), "cine_movie_top")) i = k;
    i = fil_adicionar(i, &est);                          // snapshot: conta ligada
    assert(est == FIL_NA_HOME);
    fil_conta_reconciliar(chs, contaOff, nada, 1);       // a conta desligou DEPOIS
    assert(fil_estado_chave("cine_movie_top") == FIL_FORA); }
  puts("ok  #360: add com conta ligada nao trava o sync; a conta desligando depois vence");

  // The "forever" of the add against the turned-off one survives a restart: the snapshot travels in the file (the "addvence" line).
  { int est = -1, i = -1, k, contaOff[1] = { 1 }, nada[1] = { 0 };
    const char *chs[1] = { "cine_movie_top" };
    fil_esquecer();
    fil_definir_limite(7);
    fil_registrar("cine_movie_top", "Featured", "Cinemeta", "movie", 5);
    fil_conta_reconciliar(chs, contaOff, nada, 1);
    for (k = 0; k < fil_n(); k++) if (!strcmp(fil_chave(k), "cine_movie_top")) i = k;
    usaArquivo = 1;
    i = fil_adicionar(i, &est);                          // contra o desligado
    assert(est == FIL_NA_HOME);
    // restart: a profile switch and a return re-read the file from disk
    fil_definir_perfil(1);
    fil_definir_perfil(0);
    fil_registrar("cine_movie_top", "Featured", "Cinemeta", "movie", 5);
    fil_conta_reconciliar(chs, contaOff, nada, 1);
    assert(fil_estado_chave("cine_movie_top") == FIL_NA_HOME);
    remove(nvt("/fileirasui.txt"));
    usaArquivo = 0; }
  puts("ok  #360: add contra o desligado sobrevive ao restart (addvence no arquivo)");
  // #204: A FULL TABLE OF CATALOGS NOBODY DECLARES. Log MD8G2R: 768 old lines (auto-"Fora", hidden=1 with no visibility) and 60 new BingeCat catalogs refused. Scenario A:
  // garbage > 25% (pruning already handles it). Scenario B: little garbage, the table fills, and the registration evicts the oldest.
  { int cen;
    for (cen = 0; cen < 2; cen++) {
      int j, nLixo = cen == 0 ? 700 : 100, nDecl = FIL_MAX - nLixo, nNovos = 60;
      const char *decl[FIL_MAX + 64];
      static char buf[FIL_MAX + 64][48];
      int nd = 0, achouEsc = 0, achouTipo = 0, achouDecl = 0, nNovosOk = 0;
      FILE *arq;
      fil_esquecer();
      usaArquivo = 1;
      fil_definir_perfil(0); fil_definir_perfil(1);
      arq = fopen(nvt("/fileirasui-p1.txt"), "w");
      assert(arq);
      for (j = 0; j < nLixo; j++)   // oculta=1: "Fora" automatico, sem escolha
        fprintf(arq, "linha binge_seed_%d\t1\t0\t1\tSeed %d\n", j, j);
      for (j = 0; j < nDecl; j++)
        fprintf(arq, "linha vivo_%d\t0\t0\t1\tVivo %d\n", j, j);
      fprintf(arq, "visibilidade binge_seed_3\n");        // pessoa mexeu: fica
      fprintf(arq, "visibilidade vivo_0\n");
      fclose(arq);
      fil_teste_recarregar();
      assert(fil_n() == FIL_MAX);
      for (j = 0; j < nDecl; j++) { snprintf(buf[nd], 48, "vivo_%d", j); decl[nd] = buf[nd]; nd++; }
      for (j = 0; j < nNovos; j++) { snprintf(buf[nd], 48, "binge_novo_%d", j); decl[nd] = buf[nd]; nd++; }
      // forma escolhida numa orfa tambem protege
      { int q; for (q = 0; q < fil_n(); q++)
          if (!strcmp(fil_chave(q), "binge_seed_7")) fil_ciclar_tipo(q); }
      fil_marcar_declaradas(decl, nd, 1);
      for (j = 0; j < nNovos; j++) fil_registrar(decl[nDecl + j], decl[nDecl + j], "BingeCat", "series", 1);
      fil_gravar_registro();
      for (j = 0; j < fil_n(); j++) {
        const char *c = fil_chave(j);
        if (!strncmp(c, "binge_novo_", 11)) nNovosOk++;
        if (!strcmp(c, "binge_seed_3")) achouEsc = 1;
        if (!strcmp(c, "binge_seed_7")) achouTipo = 1;
        if (!strcmp(c, "vivo_0")) achouDecl++;
      }
      assert(nNovosOk == nNovos);          // as 60 novas entraram
      assert(achouEsc && achouTipo);       // escolha da pessoa sobreviveu
      assert(achouDecl == 1);              // declaradas intocadas
      { int vivos = 0; for (j = 0; j < fil_n(); j++) if (!strncmp(fil_chave(j), "vivo_", 5)) vivos++;
        assert(vivos == nDecl); }
      assert(fil_n() <= FIL_MAX);
      if (cen == 0) assert(fil_n() < 400);   // o arquivo encolheu
      // persistence: reread and nothing comes back
      fil_teste_recarregar();
      fil_definir_perfil(0); fil_definir_perfil(1);
      { int vivos = 0, novos = 0, esc = 0;
        for (j = 0; j < fil_n(); j++) {
          const char *c = fil_chave(j);
          if (!strncmp(c, "vivo_", 5)) vivos++;
          if (!strncmp(c, "binge_novo_", 11)) novos++;
          if (!strcmp(c, "binge_seed_3") || !strcmp(c, "binge_seed_7")) esc++;
        }
        assert(vivos == nDecl && novos == nNovos && esc == 2); }
      remove(nvt("/fileirasui-p1.txt"));
      fil_definir_perfil(0);
      usaArquivo = 0;
    } }
  puts("ok  #204: catalogo que nenhum addon declara sai antes de recusar o novo; escolha explicita fica");

  puts("fileiras: tudo ok");
  return 0;
}
