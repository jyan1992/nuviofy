// BACKGROUND BEHIND THE PANELS (Ajustes › Aparência › Fundo, Ajustes v2).
//
// A module only for whoever paints the background of a whole screen with the title's art:
// Ajustes (and the screens that use ajustes_ui_fundo) and, after the merge, the title
// page (detail.c). The mode is the LOCAL choice of this TV:
//   FUNDO_ARTE    (0, default) the sharp art in "cover" with the dark veil of the
//                 mockup (linear 90deg: 62%, 40% in the middle, 50%), graded
//                 by nv_dither;
//   FUNDO_BORRADA (1) the BLURRED art: the 96x54 copy from gfx_desfocado
//                 baked in "cover" on a 320x180 frame and enlarged, with a
//                 28% veil. No blur per frame; the bake is only redone when the art
//                 changes. Without the art yet, the plain background;
//   FUNDO_FROST   (2) no art: cold grey with three wide lights in the colour of
//                 ajustes_acento() (58%, 38%, 14%), all through GFX_VEU_CSS and
//                 GFX_LUZ (nv_dither: an 8-bit panel does not band).
#ifndef NV_FUNDO_H
#define NV_FUNDO_H
#include "gfx.h"

#define FUNDO_ARTE    0
#define FUNDO_BORRADA 1
#define FUNDO_FROST   2

// O modo escolhido nesta TV (ajustes_fundo).
int  fundo_modo(void);
// Paints the background in the chosen mode in `area` (layout coordinates; the full
// screen is the normal case), with the art `arteUrl` (the same key as the texture
// cache; NULL or "" = no art, only the background colour and the veil) and alpha `a`.
void fundo_desenhar(GfxRect area, const char *arteUrl, float a);
// The same, in a requested mode (the previews of Ajustes › Fundo). `raioPx` rounds the
// corners (0 on full screen); outside full screen Borrada stretches the blurred copy
// over the rectangle, without the bake, which is full-screen only.
void fundo_desenhar_modo(int modo, GfxRect area, float raioPx, const char *arteUrl, float a);


// The dark veil of the full-screen Borrada for the next draws (0..1; < 0 returns to the
// usual 28%). The title page uses more: the text sits on top of it.
void fundo_borrada_veu(float forca);

// The one-time check of the full-screen background `modo` (FUNDO_BORRADA or
// FUNDO_FROST, fundo.c): -1 not yet, 1 the screen pixel matched the CPU calculation,
// 0 it was wrong (the background stays on direct drawing for the session).
int fundo_conferencia(int modo);

#endif
