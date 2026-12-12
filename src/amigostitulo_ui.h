// The "WHAT FRIENDS THOUGHT" LIST on the title page (owner, 06/10/2026): OK on the friends island
// opens, over the page, a glass sheet with one line per friend, the opinion (liked / so-so /
// did not like / rating), the progress in a series (watched up to T2E5, finished the series,
// stopped at T1E3), the recommendation they sent me and the reply to one of mine. Before, OK sent
// the person to the Activity tab, which only showed "watched" again.
//
// It only shows what amigostitulo.h already has, what the server delivered within each person's
// reach. Nothing is requested from here.
//
// The title page (detail.c) owns the timing: it opens with OK on the island, hands over the keys
// while `amtui_aberta()` and draws on top of everything.
#ifndef NV_AMIGOSTITULO_UI_H
#define NV_AMIGOSTITULO_UI_H
#include "amigostitulo.h"
#include <SDL2/SDL.h>

// Copies `t` (the list does not change under the focus). `ultT/ultE` = the series' last episode,
// 0 = not known. `titulo` goes at the top of the sheet.
void amtui_abrir(const AmigosTitulo *t, int ultT, int ultE, const char *titulo);
int  amtui_aberta(void);
void amtui_fechar(void);
// UP/DOWN move; BACK and OK close. It eats every key while open.
void amtui_evento(const SDL_Event *e);
void amtui_desenhar(Uint32 agora);
// TESTE (#99): a linha em foco; -1 com a folha fechada.
int  amtui_teste_foco(void);
#endif
