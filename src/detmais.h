// "MORE OPTIONS" ON THE TITLE PAGE (owner, 06/10/2026: "too many buttons on the
// title page. Let's put Trailer, Explore and Change background somewhere else,
// but easy to reach").
//
// The detail's action row came to TEN pieces on a movie (Play, +, eye, sources,
// recommend, change art, trailer, explore...). Now it keeps only what is used on
// each visit: play/resume, save, watched, sources (and the series reminder), and the
// rest lives in a round "..." at the end of it. OK on it OPENS THIS ISLAND anchored to
// its own button: the round grows until it becomes the card (same material and same line
// as the poster menu, ctxmenu.c and plrui.h), with icon + name on each line.
//
// WHY A POPOVER AND NOT "HOLD OK ON PLAY". The hold on the primary is already the
// sources sheet, and a hidden gesture cannot be discovered. The "..." is two keys
// away (RIGHT to it, OK) and the third chooses; the name "Mais opcoes" rises in a
// hint when it receives focus, as "Assistir trailer" used to do.
//
// This module only knows the list, the focus, the animation and the drawing. WHO EXECUTES the
// action is detail.c: detmais_evento returns which one was chosen.
#ifndef NV_DETMAIS_H
#define NV_DETMAIS_H
#include <SDL2/SDL.h>
#include "gfx.h"

// FIXED order of the lines (the order of use: the trailer is what is searched for most).
// Casa (2026-12-15): item 50, DMAIS_ESTRELAS = the big half-star rating card, which no longer opens from the thumbs button
// (that one opens the Netflix-style chooser). Added last so the stored DMAIS_* values of the other lines do not move.
enum { DMAIS_TRAILER = 0, DMAIS_EXPLORAR, DMAIS_ARTE, DMAIS_RECOMENDAR, DMAIS_SINOPSE, DMAIS_ESTRELAS, DMAIS_N };

// Opens with the actions that exist for this title (`disp[i]` != 0), focus on the
// first. If none is available, it does not open.
void detmais_abrir(const int disp[DMAIS_N]);
void detmais_fechar(void);
// Closes without animating (the page opened another title).
void detmais_zerar(void);
int  detmais_aberto(void);      // tem o teclado
float detmais_visivel(void);    // 0..1, segue animando depois de fechar
int  detmais_n(void);
int  detmais_acao(int linha);   // DMAIS_* da linha, -1 fora
int  detmais_foco(void);

// Eats EVERY event while open. UP/DOWN move, BACK/LEFT close,
// OK (press and release) closes and returns the chosen action. -1 = nothing to do.
int  detmais_evento(const SDL_Event *e);

// Draws anchored to the round `ancora` (its rectangle on screen): below
// when it fits, otherwise above. Registers the pointer targets (a new layer).
void detmais_desenhar(GfxRect ancora, float a);

// Nome (chave i18n em portugues) e icone de cada acao.
const char *detmais_rotulo(int acao);
const char *detmais_icone(int acao);

// Final rectangle of the island for the anchor (the test and the drawing use the same calculation).
GfxRect detmais_caixa(GfxRect ancora);

#endif
