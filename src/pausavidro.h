#pragma once
// Casa (2026-12-18): THE PAUSED FRAME BEHIND THE GLASS. The video plays on a hardware plane behind the GL
// surface, so the glass of the player bar (plrui_vidro_liquido) cannot blur it while it moves. Paused, the
// picture stands still: one small copy of it (PixelCopy on Android, ~192 px wide) is taken once, laid on a
// black screen-sized thumbnail where the video sits, blurred by gfx_desfocado and drawn inside each glass
// shape at its own screen position. Any failure (protected or HDR surface that copies black, noise, no FBO)
// simply leaves the plain glass: nothing is drawn and nothing flashes.
#include "gfx.h"

// Once per frame from player_desenhar. `ativo` = paused with the liquid glass on; `video` = where the WHOLE
// frame sits on the screen (NV_TELA units); `pos` = playback position in seconds (a seek while paused takes a
// new copy).
void pausavidro_quadro(int ativo, GfxRect video, double pos);
// The blurred still frame inside the glass `r` (coordinates of the current layer, corners `raio` as a
// fraction of the height). Draws nothing when there is no frame.
void pausavidro_desenhar(GfxRect r, float raio, float a);
// Frees everything (player closed, session changed).
void pausavidro_soltar(void);

#ifdef NV_SHOT_HOOKS
// Photo tests: the RGBA picture the "copy" returns on desktop builds (NULL = none).
void pausavidro_shot_quadro(const unsigned char *rgba, int w, int h);
#endif
