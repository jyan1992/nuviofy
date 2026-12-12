// Library screen: tabs at the top and a grid of posters below.
//
// It is the only screen in the app where the content is a SET of the user, not an editorial
// showcase. That is why the tabs are not decoration: "My List" and "Purchased" exist on the
// device as account state and change during use, and the screen has to remain readable when
// that set is empty.
#ifndef NV_BIBLIOTECA_H
#define NV_BIBLIOTECA_H
#include <SDL2/SDL.h>

int  biblioteca_iniciar(void);
void biblioteca_abrir_sessao(void); // foco/fonte transitorios; conserva preferencias
void biblioteca_evento(const SDL_Event *e);
void biblioteca_atualizar(float dt, Uint32 agora);
void biblioteca_desenhar(Uint32 agora);
int  biblioteca_quer_sair(void);   // 1 when Back should close the screen
void biblioteca_encerrar(void);
// Headless navigation checks: actual row/column and selected action.
void biblioteca_teste_foco(int *fileira, int *coluna, int *acao);

// OK pressed on a poster: consumes the request and returns 1, writing into *indiceCatalogo the
// index of the item IN THE CATALOGUE (not the position in the grid: the grid is filtered, and
// whoever opens the detail needs the real item).
int  biblioteca_pediu_abrir(int *indiceCatalogo);

// Account state, in memory. Exposed because whoever marks a title is the detail screen (the "+"
// button), not the library: without this, the "My List" tab could only be fed from inside this
// module, and the detail's "+" would have nowhere to write.
int  biblioteca_na_lista(int indiceCatalogo);
void biblioteca_alternar_lista(int indiceCatalogo);
int  biblioteca_comprado(int indiceCatalogo);

#endif
