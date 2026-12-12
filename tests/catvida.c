// THE ART PATH THAT THE DRAWING HOLDS MUST NOT DIE IN THE MIDDLE OF THE FRAME.
//
// The field log (LG, 1.3.3, 1.4.1 and 1.4.3) showed the texture cache
// trying to open a "path" that was binary garbage:
//
//   [tex] decode falhou (Couldn't open ���̑C) tam=-1 magica=00000000: ���̑C
//
// right after the home was rebuilt with the add-on catalogs. The cache
// copies the string at request time (tex_obter_limite), so the garbage had already come from
// whoever asked. And whoever asks, on the home, passes `item->backdrop` raw, a pointer
// INTO the catalog's item block, obtained by cat_item() on the drawing thread, with no lock.
//
// The block was swapped on the discovery thread (cat_definir_tudo,
// cat_trocar_continuar, cat_acrescentar*) and the old one died in the NEXT
// swap. Two swaps within one frame, the per-row publication at startup, or the
// assembly publishing together with the "Continuar assistindo" thread, freed the block the
// frame was still reading. `backdrop` is the FIRST field of CatItem: the backdrop of item 0 is the first byte of the
// block, exactly where malloc writes the free-list pointer. That is why the garbage
// was only a few bytes and ended at a NUL.
//
// WHAT THIS TEST PROVES (run with SANITIZE=1 so ASan reports the use):
//   1. an art pointer taken at the start of the frame survives SEVERAL swaps
//      within the same frame;
//   2. the same holds mixing the three kinds of swap;
//   3. the retired block is freed after the next frame has started,
//      memory does not grow without limit.
//
//   SANITIZE=1 bash tests/catvida.sh
#include "../src/catalogo.h"
#include "../src/progresso.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// --- DUBLES (os mesmos de tests/catfileira.c) --------------------------------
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

#define N_ITENS 4
static CatItem lote[N_ITENS];
static CatFileira fil[1];

static void publicar(int geracao) {
  int i;
  memset(lote, 0, sizeof lote);
  memset(fil, 0, sizeof fil);
  for (i = 0; i < N_ITENS; i++) {
    snprintf(lote[i].backdrop, sizeof lote[i].backdrop,
             "https://images.metahub.space/background/medium/tt%07d/img", geracao * 10 + i);
    snprintf(lote[i].imdb, sizeof lote[i].imdb, "tt%07d", geracao * 10 + i);
    snprintf(lote[i].titulo, sizeof lote[i].titulo, "G%d-%d", geracao, i);
  }
  snprintf(fil[0].chave, sizeof fil[0].chave, "continue_watching");
  fil[0].ini = 0; fil[0].n = N_ITENS;
  cat_definir_tudo(lote, N_ITENS, fil, 1);
}

// What tex_obter_limite does with the path right at entry: walks the whole
// string (hashCaminho) and copies it into the slot.
static void pedirTextura(const char *caminho, char *slot, size_t n) {
  unsigned long h = 2166136261UL;
  const char *s;
  for (s = caminho; *s; s++) { h ^= (unsigned char)*s; h *= 16777619UL; }
  (void)h;
  strncpy(slot, caminho, n - 1);
  slot[n - 1] = 0;
}

int main(void) {
  char slot[512];

  // 1. Two discovery publications within ONE home frame.
  publicar(1);
  cat_quadro();
  {
    const CatItem *ci = cat_item(0);          // home: arte_por_identidade(0)
    const char *arte = ci->backdrop;           // artehero_url_card: cru
    publicar(2);                               // fio da descoberta
    publicar(3);                               // again, in the same frame
    pedirTextura(arte, slot, sizeof slot);     // desenhaArteHero -> tex_obter_hero
    assert(!strcmp(slot, "https://images.metahub.space/background/medium/tt0000010/img"));
    printf("ok  arte pega no quadro sobrevive a duas trocas no mesmo quadro\n");
  }

  // 2. The three kinds of swap, each with its garbage before: mixing them freed through
  //    the "other kind" of swap a block the frame was still reading.
  cat_quadro();
  {
    const char *arte = cat_item(0)->backdrop;
    CatItem extra;
    memset(&extra, 0, sizeof extra);
    snprintf(extra.backdrop, sizeof extra.backdrop, "https://x.invalid/extra");
    snprintf(extra.imdb, sizeof extra.imdb, "tt9999999");
    cat_acrescentar(&extra);                   // detail/vertudo/biblioteca
    cat_acrescentar_lote(&extra, 1, NULL);     // busca/contalib
    cat_trocar_continuar(lote, 2);             // fioContinuar
    publicar(4);
    cat_acrescentar(&extra);
    cat_acrescentar_lote(&extra, 1, NULL);
    cat_trocar_continuar(lote, 3);
    pedirTextura(arte, slot, sizeof slot);
    assert(!strncmp(slot, "https://images.metahub.space/background/medium/", 47));
    printf("ok  sete trocas misturadas no mesmo quadro nao matam a arte em uso\n");
  }

  // 3. After the frames, what was retired is actually freed.
  cat_quadro();
  cat_quadro();
  assert(cat_blocos_aposentados() <= 1);
  printf("ok  blocos aposentados sao liberados na virada do quadro (%d restando)\n",
         cat_blocos_aposentados());

  // 4. With no frame at all (drawing thread stopped), the ceiling holds the memory.
  {
    int k;
    for (k = 0; k < 50; k++) publicar(10 + k);
    assert(cat_blocos_aposentados() <= 16);
    printf("ok  sem virada de quadro o numero de blocos aposentados tem teto (%d)\n",
           cat_blocos_aposentados());
  }

  printf("catvida: tudo ok\n");
  return 0;
}
