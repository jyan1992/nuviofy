// #205: "collection rows also have to have all the styles".
// The collection row offers the SAME set of styles as the catalog row (fil_estilos), each choice counts (fil_definir_tipo) and the Home draws the card
// OF THE STYLE, the same measure as the catalog, with the folder in place of the poster.
// Base: tests/colfileiras_home.c (same Home assembly without a renderer).
#define main cwordem_home_fixture_main
#include "cwordem_home.c"
#undef main
#include "../src/colfileiras.h"

static Uint32 ticks = 1000;
Uint32 SDL_GetTicks(void) { return ticks; }

int addons_n(void) { return 0; }
int addons_base_desligada(const char *b) { (void)b; return 0; }   // 203-desligados
const char *addons_base(int i) { (void)i; return ""; }
const char *addons_id_manifesto(int i) { (void)i; return ""; }
const char *sessao_usuario(void) { return "account-colestilos"; }
// Stub of the same gatekeeper as tests/home_layout.c: the rule lives in descoberta.c,
// which does not enter this assembly without network.
void desc_ocultar_vistos_atualizar(void) {}

#define GRUPO(id,pasta) "{\"id\":\"" id "\",\"title\":\"Same title\",\"folders\":[{\"id\":\"" pasta "\",\"title\":\"Folder\",\"sources\":[{\"addonBaseUrl\":\"https://collection.invalid\",\"type\":\"movie\",\"catalogId\":\"" pasta "\"}]}]}"
static const char *duas = "{\"collections\":[" GRUPO("c1","f1") "," GRUPO("c2","f2") "]}";

// THE SAME STYLE LIST as the catalog: same types, same order.
static void assertMesmosEstilos(const char *chaveCol, const char *chaveCat) {
  int tCol[FIL_TIPO_N], tCat[FIL_TIPO_N], k;
  const char *rCol[FIL_TIPO_N], *rCat[FIL_TIPO_N];
  int nCol = fil_estilos(chaveCol, tCol, rCol, FIL_TIPO_N);
  int nCat = fil_estilos(chaveCat, tCat, rCat, FIL_TIPO_N);
  assert(nCol == nCat && nCol > 4);
  for (k = 0; k < nCol; k++) {
    assert(tCol[k] == tCat[k] && !strcmp(rCol[k], rCat[k]));
    // Each style in the list is SELECTABLE for the collection and is recorded in it.
    assert(fil_definir_tipo(chaveCol, tCol[k]));
    assert(fil_tipo(chaveCol) == tCol[k]);
  }
}

int main(void) {
  static CatItem items[4];
  static CatFileira rows[2];
  int k;

  fil_definir_limite(10);
  ajustes_aplicar_blob("{\"continueWatchingEnabled\":true,\"homeLayout\":\"classic\"}");
  for (k = 0; k < 4; k++) {
    snprintf(items[k].imdb, sizeof items[k].imdb, "tt%d", k);
    snprintf(items[k].tipo, sizeof items[k].tipo, "movie");
    snprintf(items[k].titulo, sizeof items[k].titulo, "Title %d", k);
  }
  snprintf(rows[0].chave, sizeof rows[0].chave, "continue_watching");
  snprintf(rows[0].titulo, sizeof rows[0].titulo, "Continue");
  rows[0].ini = 0; rows[0].n = 2;
  snprintf(rows[1].chave, sizeof rows[1].chave, "addon_movie_a");
  snprintf(rows[1].titulo, sizeof rows[1].titulo, "Addon A");
  snprintf(rows[1].base, sizeof rows[1].base, "https://addon.invalid");
  snprintf(rows[1].catId, sizeof rows[1].catId, "a");
  snprintf(rows[1].tipo, sizeof rows[1].tipo, "movie");
  rows[1].ini = 2; rows[1].n = 2;
  cat_definir_tudo(items, 4, rows, 2);
  assert(colfileiras_receber(duas) == 2);
  colfileiras_sincronizar();
  sincronizarFileiras();
  assert(naHome("collection_c1") && naHome("collection_c2") && naHome("addon_movie_a"));

  // 1. The collection offers ALL the catalog styles, and each one is recorded.
  assertMesmosEstilos("collection_c1", "addon_movie_a");

  // 2. Each style RENDERS with its measure on the Home: the collection card is the
  //    one of the style (larguraDe/alturaDe of tipoDaEscolha), identical to that of the catalog row dressed in the same style. The type stays FILEIRA_CATALOGOS
  // it is that which opens the folders.
  {
    int tCol[FIL_TIPO_N];
    const char *r[FIL_TIPO_N];
    int nCol = fil_estilos("collection_c1", tCol, r, FIL_TIPO_N);
    for (k = 0; k < nCol; k++) {
      int t = tCol[k], rCol, rCat;
      const Fileira *col, *cat;
      assert(fil_definir_tipo("collection_c1", t));
      assert(fil_definir_tipo("addon_movie_a", t));
      sincronizarFileiras();
      col = naHome("collection_c1"); cat = naHome("addon_movie_a");
      assert(col && cat);
      rCol = (int)(col - fileiras); rCat = (int)(cat - fileiras);
      assert(col->tipo == FILEIRA_CATALOGOS);
      assert(col->estiloCol == (t == FIL_TIPO_AUTO ? FILEIRA_CATALOGOS : tipoDaEscolha(t)));
      if (t != FIL_TIPO_AUTO) assert(cat->tipo == tipoDaEscolha(t));
      if (t == FIL_TIPO_AUTO) {
        // On Automatico nothing changes: the shape is the account's, the measure is its own.
        float w, h;
        assert(col->forma == col->formaAuto);
        medidaColecao(col->forma, &w, &h);
        assert(larguraFil(rCol) == w * escalaFil(rCol) && alturaFil(rCol) == h * escalaFil(rCol));
        continue;
      }
      // The Top 10 stack is an ornament of the catalog (title ranking): the
      // folder renders in the style's card, without the stack.
      if (t == FIL_TIPO_TOP10) {
        assert(larguraFil(rCol) == larguraDe(FILEIRA_TOP10) * escalaFil(rCol));
        assert(alturaFil(rCol) == alturaDe(FILEIRA_TOP10) * escalaFil(rCol));
        continue;
      }
      assert(larguraFil(rCol) == larguraFil(rCat));
      assert(alturaFil(rCol) == alturaFil(rCat));
      assert(alturaFil(rCol) == alturaDe(tipoDaEscolha(t)) * escalaFil(rCol));
      assert(larguraFil(rCol) == larguraDe(tipoDaEscolha(t)) * escalaFil(rCol));
    }
  }

  // 2b. THE GAP IS THE RANKING NUMERAL: its strip (xOffTipo, the 138 px) stays
  //     in the gap of the TITLES row as always, without the guard it vanished for
  //     EVERYONE. The folder does not draw a numeral: the collection's gap is the style's
  //     gap WITHOUT the strip (the modal preview follows the same gap).
  {
    const Fileira *col, *cat;
    int rCol, rCat;
    assert(fil_definir_tipo("collection_c1", FIL_TIPO_RANKING));
    assert(fil_definir_tipo("addon_movie_a", FIL_TIPO_RANKING));
    sincronizarFileiras();
    col = naHome("collection_c1"); cat = naHome("addon_movie_a");
    assert(col && cat);
    rCol = (int)(col - fileiras); rCat = (int)(cat - fileiras);
    assert(cat->tipo == FILEIRA_TOP10_NUM);
    assert(col->estiloCol == FILEIRA_TOP10_NUM);
    // Title: the gap brings the numeral strip (gapDe already includes it).
    assert(passoFil(rCat) == larguraFil(rCat) + gapDe(FILEIRA_TOP10_NUM));
    // Folder: the same gap, minus the strip it does not draw.
    assert(passoFil(rCol) ==
           larguraFil(rCol) + gapDe(FILEIRA_TOP10_NUM) - xOffTipo(FILEIRA_TOP10_NUM));
    // With no numeral in the middle, the gap is full for both (Cartaz).
    assert(fil_definir_tipo("collection_c1", FIL_TIPO_CARTAZ));
    assert(fil_definir_tipo("addon_movie_a", FIL_TIPO_CARTAZ));
    sincronizarFileiras();
    col = naHome("collection_c1"); cat = naHome("addon_movie_a");
    assert(col && cat);
    rCol = (int)(col - fileiras); rCat = (int)(cat - fileiras);
    assert(passoFil(rCat) == larguraFil(rCat) + gapDe(cat->tipo));
    assert(passoFil(rCol) == larguraFil(rCol) + gapDe(col->estiloCol));
  }

  // 3. The choice PERSISTS through fileirasui.txt as the catalog's does: same file,
  //    same field, and the Home rebuild returns the chosen style.
  {
    int tCol[FIL_TIPO_N];
    const char *r[FIL_TIPO_N];
    int nCol = fil_estilos("collection_c1", tCol, r, FIL_TIPO_N);
    for (k = 0; k < nCol; k++) {
      assert(fil_definir_tipo("collection_c1", tCol[k]));
      sincronizarFileiras();
      assert(naHome("collection_c1")->estiloCol ==
             (tCol[k] == FIL_TIPO_AUTO ? FILEIRA_CATALOGOS : tipoDaEscolha(tCol[k])));
    }
  }

  // 4. The account still decides the shape on Automatico: with no choice, the card is
  //    the folder's (here without tileShape, which the web reads as square).
  assert(fil_definir_tipo("collection_c1", FIL_TIPO_AUTO));
  sincronizarFileiras();
  assert(naHome("collection_c1")->forma == COL_FORMA_QUADRADO);

  printf("colestilos: ok\n");
  return 0;
}
