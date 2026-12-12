// Android "Keyboard" setting: 0 automatic (the usual one), 1 only the app's grid, 2 the system
// keyboard opens straight away on every field. st_teste_ligar(1) makes the test play Android's
// role.
#include "ajustes.h"
#include "dados.h"
#include "sistexto.h"
#include "teclado.h"
#include "spotlight.h"
#include <string.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "nvtmp.h"

static char dir[NVT_MAX], caminho[700];
static void modo(int v) {
  FILE *f = fopen(caminho, "w"); assert(f);
  fprintf(f, "tecladoAndroidLocal %d\n", v); fclose(f);
  ajustes_dir(dir);
  assert(ajustes_teclado_android() == v);
}
static int imeAberto(void) { return st_estado() == ST_DIGITANDO && st_dono() == ST_TECLADO; }
static void abrir(int tipo) {
  st_fechar(ST_TECLADO);
  teclado_abrir("Titulo", "dica", 40);
  if (tipo >= 0) teclado_tipo(tipo);
  // "From Android" mode delays the opening by one frame (teclado_tipo can change the type right
  // after opening).
  teclado_atualizar(0, 0);
}

int main(void) {
  assert(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_TIMER) == 0);
  nvt_set(dir, sizeof dir, "/nuvio-teclado-ime-XXXXXX"); assert(mkdtemp(dir));
  assert(setenv("NUVIO_DADOS", dir, 1) == 0);
  dados_iniciar(dir);
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
  st_teste_ligar(1);

  // Automatico: campo de texto abre a grade; e-mail e senha abrem o sistema.
  modo(0);
  abrir(TECLADO_TIPO_TEXTO); assert(!imeAberto() && teclado_foco_campo() == 0);
  abrir(TECLADO_TIPO_EMAIL); assert(imeAberto());
  abrir(TECLADO_TIPO_SENHA); assert(imeAberto());

  // From the app: the system never opens by itself, not even on email/password; the grid has focus.
  modo(1);
  abrir(TECLADO_TIPO_TEXTO); assert(!imeAberto() && teclado_foco_campo() == 0);
  abrir(TECLADO_TIPO_EMAIL); assert(!imeAberto() && teclado_foco_campo() == 0);
  abrir(TECLADO_TIPO_SENHA); assert(!imeAberto() && teclado_foco_campo() == 0);

  // From Android: opens straight away on every field, with the TV's Keyboard button in focus (the
  // way back to the grid, which Back also shows).
  modo(2);
  abrir(-1); assert(imeAberto() && teclado_foco_campo() != 0);
  abrir(TECLADO_TIPO_TEXTO); assert(imeAberto());
  abrir(TECLADO_TIPO_EMAIL); assert(imeAberto());

  st_fechar(ST_TECLADO);
  // Busca: "Do app" deixa OK abrir e usar a grade; os outros modos usam IME.
  for (int v = 0; v <= 2; v++) {
    SDL_Event e;
    modo(v);
    spot_abrir(0);
    assert(spot_foco_campo() == 1);
    assert((st_estado() == ST_DIGITANDO && st_dono() == ST_SPOT) == (v != 1));
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
    spot_evento(&e);
    assert(spot_teclado_app_aberto() == (v == 1));
    assert((st_estado() == ST_DIGITANDO && st_dono() == ST_SPOT) == (v != 1));
    if (v == 1) {
      assert(spot_foco_campo() == 0);
      spot_evento(&e); // OK on the first key really writes into the search.
      assert(spot_consulta()[0]);
      e.key.keysym.sym = SDLK_ESCAPE;
      spot_evento(&e);
      assert(!spot_teclado_app_aberto() && spot_foco_campo() == 1);
    }
    spot_fechar();
  }

  // Outside Android the setting changes nothing. st_teste_ligar(0) turns off "opens by itself", and
  // teclado_teste_modos(1, ...) plays the role of the system keyboard AVAILABLE (Samsung TV .tpk,
  // web): email/password has to keep opening the GRID with focus, not the IME over the modal.
  st_teste_ligar(0);
  teclado_teste_modos(1, -1, -1);
  abrir(TECLADO_TIPO_TEXTO); assert(!imeAberto() && teclado_foco_campo() == 0);
  abrir(TECLADO_TIPO_EMAIL); assert(!imeAberto() && teclado_foco_campo() == 0);
  abrir(TECLADO_TIPO_SENHA); assert(!imeAberto() && teclado_foco_campo() == 0);
  teclado_teste_modos(-1, -1, -1);
  puts("teclado_ime_modo: ok");
  return 0;
}
