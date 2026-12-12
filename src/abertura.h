// APP OPENING (#213): the Nuvio mark over the first frames.
//
// The report from the G5 (webOS 10.3): "it opens a grey screen with still dots, looks like a demo app". The grey is the system's DEFAULT splash (splashColor "gray" in the appinfo.json reference) and the dots its spinner, still while the app compiles the shaders, in the record, 1.3 s between gfx_iniciar and the fonts.
//
// Two pieces, one image:
//   1. BEFORE the app: the system shows deploy/app/splash.png (appinfo
//      splashBackground). Android: windowBackground (res/drawable/abertura.xml).
//      Tizen: the #abertura of tools/tizen-shell.html.
//   2. IN THE APP: the first frame is already born with the SAME image (1.7.2: the full art,
//      art/marcas/abertura.jpg; without it, the 780 px mark in the centre
//      over #0E0F12), no jump from the system image to the app, breathes
//      lightly and opens into the home with a spring.
//      One color quad and one texture quad per frame, and only until the exit ends.
//
// The app does not wait for it: the home is built underneath from the first frame, and the exit starts when the requested arts arrive (or at the ceiling, ABERTURA_TETO_MS).
// A key press during the opening brings the exit forward.
#ifndef NV_ABERTURA_H
#define NV_ABERTURA_H
#include <SDL2/SDL.h>
#include "gfx.h"

// Loads art/marcas/abertura.jpg, or the mark (nuvio_wordmark.png). Without both, the opening
// becomes just the background fading out. After gfx_iniciar (needs a GL context).
void abertura_iniciar(const char *dirArte);
// Draws over the frame; 0 when it has already finished (and the texture was released).
// `pendentes` = arts in flight in the cache (tex_estatisticas).
int  abertura_desenhar(Uint32 agora, float dt, int pendentes);
// 1 = the lower screen is the login, whose background is of the same family as the splash: the exit does not grow, it only dissolves, and what disappears is the logo, the stripes stay.
void abertura_fundo_fica(int sim);
// A key arrived: the exit starts now.
void abertura_tecla(void);
// 1 while it still covers the screen.
int  abertura_ativa(void);

// Live preview for Ajustes: one pass of the opening looped at `r` (style 0..2 =
// Padrao/So esmaece/Direto; logo = LOGO_NOVO/LOGO_CLASSICO), `agora` in ms. It draws only the veil and the mark: what is underneath belongs to the caller.
// `raio` = corner radius as a fraction of the height (as gfx_cor).
void abertura_previa(GfxRect r, float raio, int estilo, int logo, Uint32 agora, float alfa);

#endif
