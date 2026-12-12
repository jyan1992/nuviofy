#ifndef NV_SEGURAR_H
#define NV_SEGURAR_H
#include <SDL2/SDL.h>

// HOLD OK: the screen arms with the time of the KEYDOWN and asks, every frame, whether
// NV_HOLD_MS have passed without a KEYUP. Before, each screen did the arithmetic with the
// clock at the moment of asking (`SDL_GetTicks() - desde`), and a frame that took long
// (decoding on the main thread, texture upload, the .NET side busy delivering the key on the
// .tpk) made the threshold win BEFORE the KEYUP already in the queue was read: a short tap
// became the poster menu (#387).
//
// Now the hold is measured at the moment of the LAST EVENT READ of the loop
// (segurar_quadro, called by app_atualizar with the `agora` that main.c takes right after
// SDL_PollEvent). Everything that arrived up to that instant has already been read: if the
// finger had lifted, the KEYUP would already have disarmed it. Consecutive slow frames do
// not stop the hold from being real, they only delay it until the next read.
//
// `agora` is the screen clock (used only when nobody called segurar_quadro, as in the tests
// that call the screen directly); `desde` the KEYDOWN time (0 = not armed). `tela` only
// serves the log, which comes out once per press.
void segurar_quadro(Uint32 agora);
int segurar_venceu(Uint32 agora, Uint32 desde, const char *tela);

#endif
