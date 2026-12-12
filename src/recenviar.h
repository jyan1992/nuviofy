// RECOMMEND TO A FRIEND: the shared surface for sending and for friends.
//
// WHY IT LEFT ctxmenu.c. The flow "I choose the friend, I choose the phrase" was born
// inside the poster's context menu because it was the only door that existed. When the
// round button on the detail screen asked for the SAME flow, the options were two:
// call ctxmenu from inside detail.c (and the poster's menu is not the detail's menu:
// it speaks of a home index, has "See details" and opens on a long press), or duplicate
// the two screens. The third way out is this one: the screens became a module, and
// ctxmenu.c and detail.c both open the SAME modal. There are not two contact lists, nor
// two "Sent to X" notices, nor two ways of going back one step.
//
// WITHOUT A COMPILED URL IT DOES NOT OPEN. recenviar_abrir returns 0 when
// recomenda_ativo() is 0, and whoever draws the button already hides it before that:
// the same rule as everything else in this function.
#ifndef NV_RECENVIAR_H
#define NV_RECENVIAR_H

#include "catalogo.h"
#include <SDL2/SDL.h>

// Opens on "For whom?" with the title to recommend. The CatItem is COPIED: the catalog.c
// vector changes block at every republication of discovery, and keeping the pointer for
// several seconds is exactly the defect that brought down salvospainel.c on the TV (see
// the long note there). 1 when it opened.
int  recenviar_abrir(const CatItem *ci);

// Opens straight on the friends screen, with no title to send. It is the door of the
// Social tab and of the empty state: "I have no friends" is not solved by choosing a
// film first.
int  recenviar_abrir_amigos(void);

int  recenviar_aberto(void);
void recenviar_evento(const SDL_Event *e);
void recenviar_atualizar(float dt, Uint32 agora);
void recenviar_desenhar(Uint32 agora);
// Teste do ponteiro (#99): a linha em foco; em `pag` o passo (0 contatos, 1 frases, 2 amigos, 3 envio).
int  recenviar_teste_foco(int *pag);

#endif
