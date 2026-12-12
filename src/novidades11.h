// Card of NEW IN 1.1: seven pages. See novidades11.c for the reason.
#ifndef NV_NOVIDADES11_H
#define NV_NOVIDADES11_H
#include <SDL2/SDL.h>

// Called once per frame; it decides on its own (marker file in the data folder).
// It only really opens on the first run in which the home is ready.
void novidades11_primeira_vez(void);
int  novidades11_aberto(void);
void novidades11_evento(const SDL_Event *e);
void novidades11_atualizar(float dt, Uint32 agora);
void novidades11_desenhar(Uint32 agora);

// Opens the card without checking the marker. It exists for the capture in tests/ and for
// a future "see again" option in Ajustes; the app does not call this.
void novidades11_abrir(int pagina);

#endif
