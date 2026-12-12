// #204: ON WEBOS, 484 FAR FROM THE ARROW DOES NOT ERASE THE SYSTEM ARROW.
//
//   bash tests/ponteiro_webos.sh
//
// The log from the 50NANO75 (PowerVR BXE-4-32) on 1.6.5: after navigating by arrow, each
// time the hand picked up the remote webOS sent 484 (cursor shown) and ponteiro.c answered
// by erasing the system arrow (485 ~40 ms later). With the arrow erased, that webOS sends no
// movement: the arrow's threshold never wins and the pointer does not come back. 12 times in
// one session, 3 movements, 0 clicks.
//
// Compiles src/ponteiro.c with -DNV_PONT_WEBOS_TESTE (the webOS branch) and a fake
// SDL_webOSCursorVisibility that stores the last request.
#include "ponteiro.h"
#include "gfx.h"
#include <stdio.h>
#include <string.h>

float gfx_opacidade_grupo = 1.0f;
void gfx_sem_recorte(void) {}
float gfx_escala(void) { return 1.0f; }   // layer scale (a8392eaa): identity here
void gfx_cor(GfxRect r, float raio, float cr, float cg, float cb, float ca) {
  (void)r; (void)raio; (void)cr; (void)cg; (void)cb; (void)ca;
}

static int falhas;
#define CONFERE(c, msg) do { if (!(c)) { printf("FALHA: %s (linha %d)\n", msg, __LINE__); falhas++; } } while (0)

static Uint32 relogio = 1000;
static Uint32 agora(void) { return relogio; }
static void entregar(const SDL_Event *e) { (void)e; }

// -1 = never requested; 0/1 = the last request to the compositor.
static int sistema = -1, nApagar;
static SDL_bool cursorSistema(SDL_bool v) { sistema = v ? 1 : 0; if (!v) nApagar++; return SDL_TRUE; }

static int focoA = -1, nFocar;
static void focar(int a, int b) { (void)b; focoA = a; nFocar++; }
static void home(void) {
  for (int c = 0; c < 3; c++) ponteiro_alvo(100 + c * 220.0f, 100, 200, 100, focar, NULL, c, 0);
}
static void quadro(void) { ponteiro_quadro(relogio); home(); ponteiro_desenhar(); relogio += 16; }
static void mover(int x, int y) {
  SDL_Event e; SDL_zero(e);
  e.type = SDL_MOUSEMOTION; e.motion.x = x; e.motion.y = y;
  ponteiro_evento(&e, entregar);
}
static int tecla(SDL_Keycode k, int sc) {
  SDL_Event e; SDL_zero(e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k; e.key.keysym.scancode = (SDL_Scancode)sc;
  return ponteiro_evento(&e, entregar);
}

int main(void) {
  ponteiro_teste_relogio(agora);
  ponteiro_teste_janela(1920, 1080);
  ponteiro_teste_cursor_sistema(cursorSistema);

  mover(110, 110); quadro(); quadro();
  CONFERE(ponteiro_ativo(), "movimento mostra");

  // Seta: o nosso e o do sistema somem.
  CONFERE(tecla(SDLK_RIGHT, 0) == 0, "a seta segue para a tela");
  CONFERE(!ponteiro_ativo() && sistema == 0, "seta apaga a seta do sistema");

  // Tremor colado na seta: 484 em 100 ms -> apaga de novo (9cf3351, mantido).
  relogio += 100; nApagar = 0;
  CONFERE(tecla(0, 484) == 1, "484 consumido");
  CONFERE(!ponteiro_ativo() && sistema == 0 && nApagar == 1, "484 do tremor da seta reapaga");

  // The sequence from the log: seconds later, 484 (hand on the remote) and webOS puts the
  // cursor in the centre (MOUSEMOTION 960,540 rel=0,0).
  relogio += 16000; nApagar = 0;
  CONFERE(tecla(0, 484) == 1, "484 consumido");
  CONFERE(nApagar == 0, "484 longe da seta nao apaga a seta do sistema");
  CONFERE(sistema == 1, "e devolve a que nos apagamos");
  mover(960, 540);
  CONFERE(!ponteiro_ativo(), "o centro sozinho ainda nao reacende o hover");
  // With the system arrow on screen, the movement arrives and beats the threshold.
  relogio += 16; mover(940, 560);
  relogio += 16; mover(900, 600);
  CONFERE(ponteiro_ativo(), "gesto de verdade reacende");
  quadro(); quadro();
  relogio += 200; nFocar = 0;
  mover(340, 150);
  CONFERE(nFocar == 1 && focoA == 1, "e o hover volta a focar");

  // Still: sleeps and erases the system one; the next 484 (no arrow) gives it back.
  relogio += 5000; quadro();
  CONFERE(!ponteiro_ativo() && sistema == 0, "parado 5 s, dorme junto com a do sistema");
  CONFERE(tecla(0, 484) == 1 && ponteiro_ativo() && sistema == 1, "484 depois do sono acorda");

  if (falhas) { printf("%d falha(s)\n", falhas); return 1; }
  printf("ponteiro_webos: ok\n");
  return 0;
}
