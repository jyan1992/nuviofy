// FLUID POSTER: art that ENTERS the window during scrolling must not be refused nor wait for rest.
//
// WHY THIS TEST EXISTS. The owner's report on the TCL (Android TV):
// "the posters are still loading when I move". The refusal of item 4 marked
// EVERY card off screen as level 2, including the cut strip on the side the scroll ENTERS from, and the lookahead only fired after two still frames. With the D-pad held there is no rest: each card only asked for its art when it appeared, and the screen showed a skeleton. This test simulates sustained scrolling:
// the art of the entering side has to be in the cache or in flight BEFORE it becomes
// visible, and the opposite side stays refused.
//
// The cache is exercised with no network and no GPU: only the request path.
#include "../src/sdlcompat.h"
#include "../src/tex_cache.c"
#include <assert.h>

#ifdef NV_POSTER_BEFORE
// The previous tree does not have the scroll direction nor the lookahead in motion: the stubs keep the test compiling so that IT FAILS on the behavior assertions (level 3 does not exist -> refused; the speculation request requires an idle cache -> does not go in).
void tex_grade_velocidade(float p) { (void)p; }
int tex_lookahead_mover(TexLookahead *s) { (void)s; return 0; }
#endif

static void prepararApi(void) {
  memset(itens, 0, sizeof itens);
  nMax = 16;   // emVoo < nMax/3 - 2 = 3: espaco para a pre-busca rolar
  filaIni = filaFim = 0;
  decIni = decFim = 0;
  mtx = SDL_CreateMutex();
  cond = SDL_CreateCond();
  condDec = SDL_CreateCond();
  condLivre = SDL_CreateCond();
  rodando = 1;
  orcamento = 512L * 1024 * 1024;
#ifndef NV_POSTER_BEFORE
  gradeRolDir = 0.0f;
#endif
  pedidoFora = 0;
  assert(mtx && cond && condDec && condLivre);
}

static int ocupados(void) {
  int n = 0;
  for (int i = 0; i < nMax; i++) if (itens[i].estado != VAZIO) n++;
  return n;
}

static int naFila(void) { return filaIni != filaFim; }

static int indice(const char *p) {
  return acharIndice(p, hashCaminho(p));
}

static int pedir(const char *p) {
  tex_n_recusa = 0;
  int r = tex_obter(p);
  assert(r == 0);
  return tex_n_recusa;
}

int main(void) {
  prepararApi();
  assert(ocupados() == 0 && !naFila());

  // Sustained scroll to the right: the grid says it is moving and the speed says which side receives the new art.
  tex_grade_movendo(1);
#ifndef NV_POSTER_BEFORE
  tex_grade_velocidade(2.0f);
#endif

  // 1) OFF SCREEN ON THE ENTERING SIDE (level 3): NEVER refused, the request goes out
  //    at once and the item is in flight before the card is visible.
  tex_pedido_fora(3);
  assert(pedir("https://x/entrando.jpg") == 0);
  assert(ocupados() == 1 && naFila());
#ifndef NV_POSTER_BEFORE
  { int i = indice("https://x/entrando.jpg");
    assert(i >= 0 && itens[i].passageiro == 1); }
#endif
  tex_pedido_fora(0);

  // 2) OFF SCREEN ON THE LEAVING SIDE (level 2), while moving: refused.
  tex_pedido_fora(2);
  assert(pedir("https://x/saindo.jpg") == 1);
  assert(ocupados() == 1);
  tex_pedido_fora(0);

  // 3) THE SAME request as level 3 when the card IS ALREADY on screen (level 0):
  //    known art is never refused, nothing here changes.
  assert(pedir("https://x/entrando.jpg") == 0);

  // 4) LOOKAHEAD IN MOTION: one direction per frame per caller, and the request goes through EVEN with the queue busy, demand scrolling never empties.
#ifdef NV_POSTER_BEFORE
  // Without the fix, neither the function nor the level exists: the test stops here.
  assert(0);
#endif
  { TexLookahead s; memset(&s, 0, sizeof s);
    assert(tex_lookahead_mover(&s) == 1);
    assert(tex_lookahead_mover(&s) == 0); }
  assert(tex_lookahead_pedir("https://x/proximo.jpg", 300) == 1);
  { int i = indice("https://x/proximo.jpg");
    assert(i >= 0 && itens[i].lookahead == 1); }
  // Asking again on the next frame (every 2 while moving): before that, denied.
  assert(tex_lookahead_pedir("https://x/cedo.jpg", 300) == 0);
  quadroAtual += 2;
  assert(tex_lookahead_pedir("https://x/cedo.jpg", 300) == 1);

  // 5) GRID STILL again: the lookahead goes back to requiring an idle cache, with
  //    items in flight, speculation waits, as it always did.
  tex_grade_movendo(0);
#ifndef NV_POSTER_BEFORE
  tex_grade_velocidade(0.0f);
#endif
  assert(tex_lookahead_pedir("https://x/parado.jpg", 300) == 0);
  // And the rest refusal continues: off screen at rest (level 2) is refused.
  tex_pedido_fora(2);
  assert(pedir("https://x/fora-parado.jpg") == 1);
  tex_pedido_fora(0);

  puts("posterfluido: lado que entra nunca recusa; lookahead rola junto");
  puts("posterfluido: PASS");
  return 0;
}
