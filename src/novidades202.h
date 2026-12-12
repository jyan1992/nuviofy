// NEWS CARD OF 2.0.2, in the approved 1.4.8 pattern (novidades148.c): on the left a LIVE
// PREVIEW of what changed most (context menu, home highlight, clock island), changing
// every ~4 s; on the right the changes in groups, one struck-through line per item. The
// last page is "Support the project", with the Patreon and Ko-fi QRs (apoio.h): optional,
// never on the path of whoever closes it.
//
// WHEN IT OPENS: once, on home, for those who ALREADY saw the 2.0 guide. Those who are
// still going to see the guide (new install or coming from 1.x) get the guide, and this
// mark is recorded: two cards in a row on the first opening and onward. Those who have
// not yet seen the 2.0.1 one do NOT see it: this one replaces it (novidades201_primeira_vez).
#ifndef NV_NOVIDADES202_H
#define NV_NOVIDADES202_H
#include <SDL2/SDL.h>

#define N202_VERSAO "2.0.2"
#define N202_ARQ    "novidades-202.txt"

// Folder of the package artwork (the same as app_iniciar): preview background, no network.
void novidades202_dir(const char *dirArte);
// Call BEFORE novidades20_primeira_vez in the same frame: the decision looks at the 2.0
// guide's mark before that one records its own.
void novidades202_primeira_vez(void);
int  novidades202_aberto(void);
void novidades202_abrir(void);
void novidades202_evento(const SDL_Event *e);
void novidades202_atualizar(float dt, Uint32 agora);
void novidades202_desenhar(Uint32 agora);

#define N202_PEDIU_NADA    0
int  novidades202_pedido(void);

// ---- Para a captura e os testes.
int  novidades202_pagina(void);        // 0 = novidades, 1 = apoie o projeto
int  novidades202_foco(void);
int  novidades202_previa_pronta(void); // the preview's background artwork has loaded
// Skips the preview clock to `seg` seconds (its scene and moment).
void novidades202_teste_relogio(float seg);
void novidades202_teste_esquecer(void);
float novidades202_teste_folga(void);   // rodape - fim da lista, ultimo quadro
int  novidades202_teste_cortadas(void);  // phrases with ellipses, last frame   // tests: the decision applies again
#endif
