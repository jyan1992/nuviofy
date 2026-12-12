// NEWS CARD OF 2.0.1, in the approved 1.4.8 pattern (novidades148.c): on the left a LIVE
// PREVIEW of what changed most (Control Centre, Settings, speed), changing every ~4 s;
// on the right the changes in groups, one struck-through line per item. The last page is
// "Support the project", with the Patreon and Ko-fi QRs (apoio.h): optional, never on the
// path of whoever closes it.
//
// WHEN IT OPENS: once, on home, for those who ALREADY saw the 2.0 guide. Those who are
// still going to see the guide (new install or coming from 1.x) get the guide, and this
// mark is recorded: two cards in a row on the first opening and onward.
#ifndef NV_NOVIDADES201_H
#define NV_NOVIDADES201_H
#include <SDL2/SDL.h>

#define N201_VERSAO "2.0.1"
#define N201_ARQ    "novidades-201.txt"

// Folder of the package artwork (the same as app_iniciar): preview background, no network.
void novidades201_dir(const char *dirArte);
// Call BEFORE novidades20_primeira_vez in the same frame: the decision looks at the 2.0
// guide's mark before that one records its own.
void novidades201_primeira_vez(void);
int  novidades201_aberto(void);
void novidades201_abrir(void);
void novidades201_evento(const SDL_Event *e);
void novidades201_atualizar(float dt, Uint32 agora);
void novidades201_desenhar(Uint32 agora);

#define N201_PEDIU_NADA    0
#define N201_PEDIU_CENTRAL 1   // abrir a Central de controle
int  novidades201_pedido(void);

// ---- Para a captura e os testes.
int  novidades201_pagina(void);        // 0 = novidades, 1 = apoie o projeto
int  novidades201_foco(void);
int  novidades201_previa_pronta(void); // the preview's background artwork has loaded
// Skips the preview clock to `seg` seconds (its scene and moment).
void novidades201_teste_relogio(float seg);
void novidades201_teste_esquecer(void);
float novidades201_teste_folga(void);   // rodape - fim da lista, ultimo quadro
int  novidades201_teste_cortadas(void);  // phrases with ellipses, last frame   // tests: the decision applies again
#endif
