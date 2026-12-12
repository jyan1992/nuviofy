// Card of NEW IN 1.2: three pages. See novidades12.c for the reason.
#ifndef NV_NOVIDADES12_H
#define NV_NOVIDADES12_H
#include <SDL2/SDL.h>

// Called once per frame; it decides on its own (marker file in the data folder).
// It only really opens on the first run in which the home is ready.
void novidades12_primeira_vez(void);
int  novidades12_aberto(void);
void novidades12_evento(const SDL_Event *e);
void novidades12_atualizar(float dt, Uint32 agora);
void novidades12_desenhar(Uint32 agora);

// Opens the card without checking the marker. It exists for the capture in tests/ and for
// a future "see again" option in Ajustes; the app does not call this.
void novidades12_abrir(int pagina);

#endif
