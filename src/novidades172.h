// Card of news for 1.7.2: the new look (Nuvio Legacy), signing in with e-mail
// and the sources that arrive as each addon answers. The template of 1.4.8 and
// 1.7 (live preview on the left, short list on the right, two pills), with the
// palette of the new logo: plum, cream, orange, yellow and red.
#ifndef NV_NOVIDADES172_H
#define NV_NOVIDADES172_H
#include <SDL2/SDL.h>

// The version number lives ONLY here.
#define N172_VERSAO "1.7.2"

void novidades172_dir(const char *dirArte);   // art folder of the pack
void novidades172_primeira_vez(void);
int  novidades172_aberto(void);
void novidades172_abrir(void);
void novidades172_evento(const SDL_Event *e);
void novidades172_atualizar(float dt, Uint32 agora);
void novidades172_desenhar(Uint32 agora);

// Para a captura (tests/novidades172_shot.c).
int  novidades172_cenas(void);
void novidades172_ir(int cena, float t);
int  novidades172_itens(void);
int  novidades172_item_largura(int i, int *limite, const char **nome);

#endif
