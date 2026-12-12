// Search screen, in the format of the Apple TV app: on-screen keyboard on the left,
// a grid of posters on the right, filtering while you type.
//
// The screen exists because a TV device has no physical keyboard: ALL text input goes
// through the D-pad, and so the choice of the keyboard's shape (grid versus the single
// tvOS line) changes the experience more than any visual detail. The reasoning behind
// the choice is at the top of busca.c.
#ifndef NV_BUSCA_H
#define NV_BUSCA_H
#include <SDL2/SDL.h>
#include "home.h"
#include "spotlight.h"

int  busca_iniciar(void);
void busca_evento(const SDL_Event *e);
void busca_atualizar(float dt, Uint32 agora);
void busca_desenhar(Uint32 agora);
// 1 when Back should close the screen. Back only gets here after exhausting what it
// can undo INSIDE the search (leaving the results back to the keyboard); closing
// straight from the middle of the results would lose the typed text without the
// user having asked for it.
int  busca_quer_sair(void);
void busca_encerrar(void);

// OK pressed on a poster: returns 1 ONCE and writes into `indiceCatalogo` the index
// in cat_item(). Consumes the request, like home_pediu_abrir.
int  busca_pediu_abrir(int *indiceCatalogo);

// OK on a PERSON in the People row: returns 1 ONCE and writes the same request that
// the Spotlight returns (SPOT_PESSOA), so the app opens the filmography through the
// same path.
int  busca_pediu_pessoa(SpotPedido *p);

// Focused poster with the rectangle it occupies on the screen in THIS frame, in the
// same format the home delivers: this is what detail_abrir needs for the card to fly
// from there instead of appearing out of nowhere. 0 if no frame with focus on the
// results has been drawn yet.
int  busca_item_focado(HomeItem *out);

// Preenche o campo e busca (deeplink nuvio-legacy://search?q=).
void busca_definir_consulta(const char *t);

// The field text (UTF-8), as the person typed it. For tests.
const char *busca_consulta(void);
// Focus on the bar: 0 keyboard, 1 field, 2 Speak, 3 phone. For tests.
int  busca_foco_campo(void);
#ifdef NV_TESTE
void busca_teste_layout_recentes(void);
#endif

#endif
