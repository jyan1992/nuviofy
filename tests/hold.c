// THE LONG PRESS ON THE POSTER, from the threshold to the modal not clicking by itself.
//
// Owner report: "the hold button on the cards is too fast and I end up clicking twice
// when I hold it... it clicks automatically when the modal opens and I'm still holding".
//
// These are two defects in the same gesture:
//   - the home opened the menu at NV_HOLD_FEEDBACK_MS (110 ms) instead of
//     NV_HOLD_MS, that is, in less than an ordinary tap;
//   - the modal opens WITH THE FINGER STILL ON THE BUTTON (home.c fires at the threshold,
//     not at KEYUP), and the control's auto-repeat turned into an immediate choice.
#include "ctxmenu.h"
#include "catalogo.h"
#include "layout.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void tecla(int tipo, int k, int repeticao) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = tipo;
  e.key.keysym.sym = k;
  e.key.repeat = repeticao;
  ctx_evento(&e);
}

int main(void) {
  CatItem c = { 0 };

  // The threshold is a single one for the whole app, and it must not become short again.
  assert(NV_HOLD_MS >= 700);

  snprintf(c.tipo, sizeof c.tipo, "movie");
  snprintf(c.titulo, sizeof c.titulo, "Sinners");
  snprintf(c.imdb, sizeof c.imdb, "tt31193180");
  // With progress: the last option is "Tirar de Continuar assistindo", which ONLY
  // OPENS THE CONFIRMATION (nothing is saved). It is through it that the test sees
  // whether an OK chose: with the confirmation open Back returns to the menu; without it, it closes.
  c.progresso = 42; c.restanteMin = 51;
  cat_definir(&c, 1);

  // 1. THE OK THAT OPENED DOES NOT CHOOSE. While the finger does not come up, the modal
  //    stays up and no option is triggered.
  ctx_abrir(0);
  assert(ctx_aberto());
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 1);   // repeticao do controle
  assert(ctx_aberto());
  tecla(SDL_KEYDOWN, SDLK_ESCAPE, 0);   // without the confirmation open, Back closes
  assert(!ctx_aberto() && cat_item(0)->progresso == 42);
  puts("ok  o OK que abriu o modal nao escolhe nada");

  // 2. AFTER RELEASING, a new tap chooses: the confirmation opens, and its
  //    Back returns to the menu (which stays open).
  ctx_abrir(0);
  tecla(SDL_KEYUP, SDLK_RETURN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);
  tecla(SDL_KEYDOWN, SDLK_ESCAPE, 0);
  assert(ctx_aberto() && cat_item(0)->progresso == 42);
  tecla(SDL_KEYDOWN, SDLK_ESCAPE, 0);
  assert(!ctx_aberto());
  puts("ok  um toque novo escolhe");

  // 3. REPEAT IS NEVER A CHOICE, not even once the modal is released.
  ctx_abrir(0);
  tecla(SDL_KEYUP, SDLK_RETURN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 1);
  tecla(SDL_KEYDOWN, SDLK_ESCAPE, 0);
  assert(!ctx_aberto());
  puts("ok  repeticao automatica nao escolhe");

  // 4. THE LAST OPTION RESPONDS. "On the LG it doesn't select, it skips and does nothing" :
  //    "Tirar de Continuar assistindo" is the last in the list, and it is the one that
  //    disappears when montar() shrinks. Here the focus goes down to it and the OK must act:
  //    the resume position disappears and the modal closes.
  ctx_abrir(0);
  tecla(SDL_KEYUP, SDLK_RETURN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);
  tecla(SDL_KEYDOWN, SDLK_DOWN, 0);   // save -> watched -> resume (focus stops on the last one)
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);
  // 5. REMOVE ONLY AFTER THE CONFIRMATION (owner, 02/10). The OK on the option opens
  //    the question and nothing is erased; Back and "Cancelar" return to the menu without
  //    touching the resume position; only the OK on "Tirar da fileira" (the initial focus) removes it.
  assert(ctx_aberto() && cat_item(0)->progresso == 42);
  tecla(SDL_KEYDOWN, SDLK_ESCAPE, 0);                  // Voltar = cancelar
  assert(ctx_aberto() && cat_item(0)->progresso == 42);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);                  // de volta a pergunta
  tecla(SDL_KEYDOWN, SDLK_RIGHT, 0);                   // "Cancelar"
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);
  assert(ctx_aberto() && cat_item(0)->progresso == 42);
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);                  // pergunta de novo
  tecla(SDL_KEYDOWN, SDLK_RETURN, 1);                  // repeticao nao confirma
  assert(ctx_aberto() && cat_item(0)->progresso == 42);
  tecla(SDL_KEYDOWN, SDLK_RIGHT, 0);
  tecla(SDL_KEYDOWN, SDLK_LEFT, 0);                    // "Tirar da fileira"
  tecla(SDL_KEYDOWN, SDLK_RETURN, 0);
  assert(!ctx_aberto());
  assert(cat_item(0)->progresso == 0);
  puts("ok  tirar de Continuar so depois do OK em \"Tirar da fileira\"");
  puts("ok  a ultima opcao do modal responde ao OK");

  puts("hold: tudo ok");
  return 0;
}
