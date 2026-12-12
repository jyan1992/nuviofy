// Card of news for 1.6.0: the largest version so far, and the native app's one on
// Samsung too. Live preview on the left (seven scenes with the real components), the
// grouped list on the right and three pills in the footer.
#ifndef NV_NOVIDADES160_H
#define NV_NOVIDADES160_H
#include <SDL2/SDL.h>

// The version number lives ONLY here: changing the release name is one line.
#define N160_VERSAO "1.6.0"

void novidades160_dir(const char *dirArte);   // folder of the package artwork
void novidades160_primeira_vez(void);
int  novidades160_aberto(void);
void novidades160_abrir(void);
void novidades160_evento(const SDL_Event *e);
void novidades160_atualizar(float dt, Uint32 agora);
void novidades160_desenhar(Uint32 agora);

#define N160_PEDIU_NADA   0
#define N160_PEDIU_VIDRO  1   // Ajustes › Aparência, on the glass line (Settings › Appearance)
#define N160_PEDIU_LAYOUT 2   // Ajustes › Layout, on the home layout line (Settings › Layout)
int novidades160_pedido(void);

// For the capture (tests/novidades160_shot.c): how many scenes, which one is on
// screen, and jump straight to one of them with the internal clock at `t` seconds.
int  novidades160_cenas(void);
int  novidades160_cena(void);
void novidades160_ir(int cena, float t);
// The list: how many lines, and the width of the description of line `i` in the
// current language against the column's `limite` (the capture checks all 30 languages).
int  novidades160_itens(void);
int  novidades160_item_largura(int i, int *limite, const char **nome);
// 1 = the preview has focus (up), 0 = the buttons.
int  novidades160_foco_na_previa(void);

#endif
