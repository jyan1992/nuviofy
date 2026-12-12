// Review 2.0.3 on #371: LEFT on the edge of the Profile only ASKS for the bar (sair = 1)
// and leaves `aberto` = 1, because the router opens the bar OVER the page. But with the bar
// forbidden (mini player / PiP: sidebar_permitida() returns false) the router goes to the Home
// with trocarTela(TELA_HOME), and nobody closed the Profile: perfil_atualizar/socialvis_atualizar
// kept running every frame on a screen that no longer exists. The same held for leaving the
// Profile through the bar.
//
// Includes the real app.c and exercises trocarTela, which is where EVERY exit from the Profile passes.
#define SDL_MAIN_HANDLED
#include "../src/app.c"
#include "dados.h"
#include <assert.h>

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  perfil_evento(&e);
}

int main(void) {
  dados_iniciar("deploy/app/art");
  ajustes_dir(dados_dir());
  perfil_iniciar();

  // Profile opened by the router with data; LEFT on the first day and at the edge.
  PerfilDados d;
  memset(&d, 0, sizeof d);
  snprintf(d.nome, sizeof d.nome, "Test");
  d.plays = 5; d.nDias = 30;
  tela = TELA_PERFIL;
  perfil_abrir();
  perfil_definir_dados(&d);
  tecla(SDLK_LEFT);
  assert(perfil_quer_sair());
  assert(perfil_aberto());           // #371: still alive, the bar may open over it
  // Barra proibida (PiP): o roteador manda para a Home.
  trocarTela(TELA_HOME);
  assert(tela == TELA_HOME);
  assert(!perfil_aberto());          // o Perfil tem de parar de atualizar

  // Going back to the Profile reopens normally.
  trocarTela(TELA_PERFIL);
  assert(perfil_aberto());
  assert(!perfil_quer_sair());       // sem pedido de saida velho

  puts("PASS: perfil_sair_roteador");
  return 0;
}
