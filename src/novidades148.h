// Card of NEW IN 1.4.8: the live color preview (three titles of the pack
// changing color) and the changes of the version in five short groups.
#ifndef NV_NOVIDADES148_H
#define NV_NOVIDADES148_H
#include <SDL2/SDL.h>

// Art folder of the pack (the same one as app_iniciar): the preview uses the background and logo
// of three of its titles, without network.
void novidades148_dir(const char *dirArte);
void novidades148_primeira_vez(void);
int  novidades148_aberto(void);
int  novidades148_teste_foco(void);   // testes do ponteiro (#99): o botao em foco
void novidades148_evento(const SDL_Event *e);
void novidades148_atualizar(float dt, Uint32 agora);
void novidades148_desenhar(Uint32 agora);
void novidades148_abrir(void);

// What the card asked for on close, only once: whoever calls it opens the screen.
#define N148_PEDIU_NADA        0
#define N148_PEDIU_COR         1   // Ajustes, na linha "Cor de destaque"
#define N148_PEDIU_VELOCIDADE  2   // Diagnostico, direto no teste de velocidade
int  novidades148_pedido(void);

// For the test: 1 when the palettes of the three titles have already arrived.
int  novidades148_previa_pronta(void);

#endif
