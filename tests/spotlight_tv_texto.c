// SPOTLIGHT WITH THE TV KEYBOARD (entrada_texto.h, LG's SDL path), without a TV:
// compiled with -DNV_TEXTO_SDL_TESTE, which makes texto_sistema_disponivel() say TS_TECLADO
// on the Mac. It proves the coordinator's rule and what imetv MEASURED on the C9:
//   - opening does NOT call the keyboard by itself (only on Android); OK on the field calls
//     the TV's instead of the app's keyboard;
//   - the text arrives as ONE SDL_TEXTINPUT with the whole word (ASCII), and the field becomes
//     a mirror of the whole value;
//   - Backspace with the TV keyboard open deletes from the value and does NOT close
//     Spotlight (on the C9 it closed by itself, with the field "empty" to it);
//   - the keyboard disappearing (end without confirming) returns the focus to the field, with the text.
#include "spotlight.h"
#include "entrada_texto.h"
#include "sistexto.h"
#include "dados.h"
#include "ajustes.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Like main.c: observe BEFORE the app, then the app.
static void entregar(SDL_Event *e) { texto_sistema_observar(e); spot_evento(e); }
static void bombear(void) {
  SDL_Event e;
  texto_sistema_quadro();
  while (SDL_PollEvent(&e)) entregar(&e);
  spot_atualizar(1.0f / 60.0f, SDL_GetTicks());
}
static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k; entregar(&e);
  e.type = SDL_KEYUP; entregar(&e);
  bombear();
}
static void textinput(const char *t) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_TEXTINPUT;
  snprintf(e.text.text, sizeof e.text.text, "%s", t);
  entregar(&e);
  bombear();
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  if (!dir || !*dir) return 2;
  assert(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_TIMER) == 0);
  dados_iniciar(dir);
  ajustes_iniciar();
  assert(texto_sistema_disponivel() & TS_TECLADO);
  assert(st_ime_disponivel() && !st_abre_sozinho());

  spot_abrir(0);
  bombear();
  assert(!texto_sistema_aberto() && spot_foco_campo() == 1);
  tecla(SDLK_RETURN);                       // OK on the field: the TV keyboard
  assert(texto_sistema_aberto() && !spot_teclado_app_aberto());
  textinput("matrix");                      // a palavra inteira, de uma vez
  assert(!strcmp(spot_consulta(), "matrix"));
  tecla(SDLK_BACKSPACE);                    // deletes from the value, does not close
  assert(spot_aberto() && !strcmp(spot_consulta(), "matri"));
  tecla(SDLK_BACKSPACE); tecla(SDLK_BACKSPACE); tecla(SDLK_BACKSPACE);
  tecla(SDLK_BACKSPACE); tecla(SDLK_BACKSPACE); tecla(SDLK_BACKSPACE);
  assert(spot_aberto() && !spot_consulta()[0]);   // vazio E aberto
  textinput("dark");
  assert(!strcmp(spot_consulta(), "dark"));
  // The keyboard disappears (Back on the TV keyboard): end without confirming.
  texto_sistema_fechar();
  bombear();
  assert(spot_aberto() && spot_foco_campo() == 1 && !strcmp(spot_consulta(), "dark"));
  // Without the TV keyboard, Backspace is the app's again.
  tecla(SDLK_BACKSPACE);
  assert(!strcmp(spot_consulta(), "dar"));
  spot_fechar();
  puts("PASS: Spotlight usa o teclado da TV (valor inteiro, Backspace nao fecha).");
  return 0;
}
