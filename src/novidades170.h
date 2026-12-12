// News card of 1.7: the clock island (the film halved, the modal and the Saved panel that are
// born from it), Spotlight and the Apple TV layout. A live preview on the left (three scenes with
// the real component measurements), the short list on the right and two pills.
#ifndef NV_NOVIDADES170_H
#define NV_NOVIDADES170_H
#include <SDL2/SDL.h>

// The version number lives ONLY here: changing the release name is one line.
#define N170_VERSAO "1.7"

void novidades170_dir(const char *dirArte);   // package artwork folder
void novidades170_primeira_vez(void);
int  novidades170_aberto(void);
void novidades170_abrir(void);
void novidades170_evento(const SDL_Event *e);
void novidades170_atualizar(float dt, Uint32 agora);
void novidades170_desenhar(Uint32 agora);

#define N170_PEDIU_NADA 0
#define N170_PEDIU_SPOT 1   // abrir o Spotlight por cima da home
int novidades170_pedido(void);

// For the capture (tests/novidades170_shot.c): how many scenes, which one is on screen, and jump
// straight to one of them with the internal clock at `t` seconds.
int  novidades170_cenas(void);
int  novidades170_cena(void);
void novidades170_ir(int cena, float t);
// The list: how many lines, and the width of line `i`'s description in the current language
// against the column's `limite` (the capture checks all 30 languages).
int  novidades170_itens(void);
int  novidades170_item_largura(int i, int *limite, const char **nome);
// 1 = the preview has the focus (top), 0 = the buttons.
int  novidades170_foco_na_previa(void);
// A preview scene outside the card (the "See example" of the Usage Guide): scene `c` with the
// corner at (x, y), at the preview's size (N170_PREVIA_W x N170_PREVIA_H), at the instant `t`.
#define N170_PREVIA_W 760.0f
#define N170_PREVIA_H novidades170_previa_altura()
float novidades170_previa_altura(void);
void  novidades170_cena_desenhar(int c, float x, float y, float t);

#endif
