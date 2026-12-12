// REMOVE AN ITEM FROM A ROW WITHOUT BREAKING THE OTHERS. Issue #22.
//
// The rows have no vector of their own: each one is a window (ini, n) over the
// single vector of items (see CatFileira in catalogo.h). So the obvious operation,
// compacting the vector, would be the wrong one: it would change the `ini` of all the
// following rows at once. What this test guards is exactly that.
//
// WHAT IT PROVES:
//   1. the item leaves the right row and the ORDER of those that stay does not change;
//   2. the other rows keep pointing to the SAME titles, and the assertion is about the title, not the
//      index, because the title is what the person sees on screen;
//   3. the row that empties LEAVES the list, otherwise the home draws a header
//      with nothing under it;
//   4. an index that is not in any row changes nothing.
//
//   bash tests/catfileira.sh
#include "../src/catalogo.h"
#include "../src/progresso.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// --- DOUBLES ------------------------------------------------------------------
// None of them takes part in the rule: they are here only so catalogo.c links
// without dragging in SDL, network and discovery.
int         ajustes_idioma_ingles(void) { return 0; }
int ajustes_idioma(void) { return 0; }
const char *i18n(const char *s)         { return s; }
const char *idioma_mes_data(int mes, const char *nomePt) { (void)mes; return nomePt; }
const char *dados_dir(void)             { return ""; }
const char *sessao_usuario(void)        { return ""; }
int         perfis_ativo(void)          { return 1; }
const char *desc_genero_pt(const char *g) { return g; }
int prog_ler(ProgRegistro *saida, int max) { (void)saida; (void)max; return 0; }
int prog_gravar_local(const char *imdb, int t, int e, double p, double d, int tocou) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; (void)tocou; return 0;
}

// --- APOIO -------------------------------------------------------------------
#define N_ITENS 9

static CatItem itens[N_ITENS];
static CatFileira fils[3];

// Tres fileiras encostadas, como a montagem as produz:
//   [0..2] retomada   [3..5] populares   [6..8] series
static void montar(void) {
  int i;
  memset(itens, 0, sizeof itens);
  memset(fils, 0, sizeof fils);
  for (i = 0; i < N_ITENS; i++)
    snprintf(itens[i].titulo, sizeof itens[i].titulo, "T%d", i);
  snprintf(fils[0].chave, sizeof fils[0].chave, "retomada");
  fils[0].ini = 0; fils[0].n = 3;
  snprintf(fils[1].chave, sizeof fils[1].chave, "populares");
  fils[1].ini = 3; fils[1].n = 3;
  snprintf(fils[2].chave, sizeof fils[2].chave, "series");
  fils[2].ini = 6; fils[2].n = 3;
  cat_definir_tudo(itens, N_ITENS, fils, 3);
}

// The title that row `r` shows at position `k`, which is what the person sees.
static const char *na_tela(int r, int k) {
  const CatFileira *f = cat_fileira(r);
  assert(f && k < f->n);
  return cat_item(f->ini + k)->titulo;
}

static const CatFileira *porChave(const char *chave) {
  int r;
  for (r = 0; r < cat_n_fileiras(); r++)
    if (!strcmp(cat_fileira(r)->chave, chave)) return cat_fileira(r);
  return NULL;
}

int main(void) {
  // A) FROM THE MIDDLE OF THE FIRST ROW. This is the #22 case: the person removes the second
  //    card from "Continuar assistindo".
  montar();
  assert(cat_tirar_item_da_fileira(1) == 1);
  assert(porChave("retomada")->n == 2);
  assert(!strcmp(na_tela(0, 0), "T0"));
  assert(!strcmp(na_tela(0, 1), "T2"));   // ordem preservada, T1 sumiu
  // The other two keep showing the SAME titles. If the removal had compacted the item
  // vector, T4 and T7 would appear here.
  assert(porChave("populares")->n == 3 && !strcmp(na_tela(1, 0), "T3"));
  assert(porChave("series")->n == 3    && !strcmp(na_tela(2, 0), "T6"));
  puts("ok  tira do meio, mantem a ordem e nao desloca as outras fileiras");

  // B) THE LAST OF THE ROW. Nothing to shift; only the window shrinks.
  montar();
  assert(cat_tirar_item_da_fileira(2) == 1);
  assert(porChave("retomada")->n == 2);
  assert(!strcmp(na_tela(0, 0), "T0") && !strcmp(na_tela(0, 1), "T1"));
  assert(porChave("populares")->n == 3 && !strcmp(na_tela(1, 0), "T3"));
  puts("ok  tira o ultimo da fileira");

  // C) FROM A MIDDLE ROW, which is where an index error would show up: if the shift
  //    went past the end of the window, it would eat the first item of the
  //    next row.
  montar();
  assert(cat_tirar_item_da_fileira(3) == 1);
  assert(porChave("populares")->n == 2);
  assert(!strcmp(na_tela(1, 0), "T4") && !strcmp(na_tela(1, 1), "T5"));
  assert(porChave("series")->n == 3 && !strcmp(na_tela(2, 0), "T6"));
  puts("ok  tira da fileira do meio sem comer a seguinte");

  // D) EMPTYING THE ROW removes it from the list. A row with zero items draws
  //    a header with nothing under it.
  montar();
  assert(cat_tirar_item_da_fileira(0) == 1);
  assert(cat_tirar_item_da_fileira(0) == 1);
  assert(cat_tirar_item_da_fileira(0) == 1);
  assert(cat_n_fileiras() == 2);
  assert(porChave("retomada") == NULL);
  assert(porChave("populares") && !strcmp(porChave("populares")->chave, "populares"));
  puts("ok  fileira que esvazia sai da lista");

  // E) INDEX OUTSIDE ANY WINDOW changes nothing. After D) slot 0
  //    is orphaned, no row references it, and asking to remove it
  //    again has to be a non-event, not damage.
  { int antes = cat_n_fileiras();
    assert(cat_tirar_item_da_fileira(0) == 0);
    assert(cat_n_fileiras() == antes);
    assert(cat_tirar_item_da_fileira(-1) == 0);
    assert(cat_tirar_item_da_fileira(9999) == 0); }
  puts("ok  indice fora de fileira nao mexe em nada");

  puts("catfileira: tudo ok");
  // #319: THE LAST ROW THAT EMPTIES THE SCREEN. cat_republicar_fileiras
  // ignored nNovas == 0, and the row of a removed addon stayed published when it was the only one left.
  montar();
  cat_republicar_fileiras(fils, 0);
  assert(cat_n_fileiras() == 0);
  montar();
  { CatFileira so = fils[1];
    cat_republicar_fileiras(&so, 1);
    assert(cat_n_fileiras() == 1 && !strcmp(cat_fileira(0)->chave, "populares")); }
  puts("ok  republicar sem fileiras esvazia a lista publicada");

  return 0;
}
