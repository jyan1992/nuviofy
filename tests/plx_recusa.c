// ITEM 4 OF THE PLX SURVEY: refusal at the request point.
//
// WHY THIS TEST EXISTS. The survey (docs/pesquisa/plx-native.md, section 4) measured
// on the device that refusing AT THE REQUEST drops the drops from 90/97 to 21/23 and
// raises the median from 55 to 60 fps; "rate-limit after the decode" and "one in
// flight" were WORSE than nothing, because the request is the last point where it is
// still possible to refuse for free. The refusal can only apply to a NEW request:
// known artwork passes (a fixed refusal left dark tiles, measured by them). Two levels:
//   2 = artwork TOTALLY off the screen -> always refuse (there is no tile to darken)
//   1 = card on the EDGE (fade)        -> refuse only while MOVING
//
// Here the cache is exercised with no network and no GPU: only the request path.
#include "../src/sdlcompat.h"
#ifdef NV_PLX_BEFORE
#include "/Volumes/ExternalSSD/tmp/jobtmp/plx-recusa-before.c"
#else
#include "../src/tex_cache.c"
#endif
#include <assert.h>
#ifdef NV_PLX_BEFORE
// Without item 4 in the tree: nothing refuses, and the test has to FAIL.
int tex_n_recusa = 0;
void tex_grade_movendo(int m) { (void)m; }
void tex_pedido_fora(int n) { (void)n; }
#endif

static void prepararApi(void) {
  memset(itens, 0, sizeof itens);
  nMax = 8;
  filaIni = filaFim = 0;
  decIni = decFim = 0;
  mtx = SDL_CreateMutex();
  cond = SDL_CreateCond();
  condDec = SDL_CreateCond();
  condLivre = SDL_CreateCond();
  rodando = 1;
  orcamento = 512L * 1024 * 1024;
  assert(mtx && cond && condDec && condLivre);
}

static int ocupados(void) {
  int n = 0;
  for (int i = 0; i < nMax; i++) if (itens[i].estado != VAZIO) n++;
  return n;
}

static int naFila(void) { return filaIni != filaFim; }

// A NEW request for artwork `p`, with the grid's current state; returns the refusal.
static int pedir(const char *p) {
  tex_n_recusa = 0;
  int r = tex_obter(p);
  assert(r == 0);
  return tex_n_recusa;
}

int main(void) {
  prepararApi();
  assert(ocupados() == 0 && !naFila());

  // 1) TOTALLY OFF THE SCREEN: refused BEFORE the fetch, with the grid STILL.
  //    Nothing enters the cache or the network queue.
  tex_grade_movendo(0);
  tex_pedido_fora(2);
  assert(pedir("https://x/fora-parado.jpg") == 1);
  assert(ocupados() == 0 && !naFila());
  tex_pedido_fora(0);

  // 2) TOTALLY OFF THE SCREEN while moving: likewise.
  tex_grade_movendo(1);
  tex_pedido_fora(2);
  assert(pedir("https://x/fora-movendo.jpg") == 1);
  assert(ocupados() == 0 && !naFila());
  tex_pedido_fora(0);

  // 3) ON THE EDGE (fade) + grid STILL: does NOT refuse: refusing here would leave the
  //    neighbor dark forever, because a still grid does not scroll again.
  tex_grade_movendo(0);
  tex_pedido_fora(1);
  assert(pedir("https://x/borda-parado.jpg") == 0);
  assert(ocupados() == 1 && naFila());
  tex_pedido_fora(0);

  // 4) NA BORDA + MOVIMENTO: recusa.
  tex_grade_movendo(1);
  tex_pedido_fora(1);
  assert(pedir("https://x/borda-movendo.jpg") == 1);
  assert(ocupados() == 1);
  tex_pedido_fora(0);

  // 5) CARTAO VISIVEL em movimento: admitido.
  tex_grade_movendo(1);
  tex_pedido_fora(0);
  assert(pedir("https://x/visivel.jpg") == 0);
  assert(ocupados() == 2);

  // 6) KNOWN ARTWORK is never refused: it is what serves the window. Even totally off
  //    and while moving, the request for an existing item passes.
  tex_grade_movendo(1);
  tex_pedido_fora(2);
  assert(pedir("https://x/visivel.jpg") == 0);
  assert(ocupados() == 2);
  tex_pedido_fora(0);

  puts("recusa: fora-da-tela sempre; borda so em movimento; arte conhecida passa");
  puts("plx_recusa: PASS");
  return 0;
}
