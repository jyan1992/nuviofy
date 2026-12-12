// THE TITLE LOGO IN THE HEADER OF A MODAL, in place of the written name.
//
// Owner's request (01/10/2026): "in the modals that have the movie's name, replace it
// with the movie's logo". The poster's options menu, the recommend modal, the received
// recommendation card and the season menu drew the name as text, with the same logo art
// already downloaded by the highlight and the detail page.
//
// WHICH LOGO: the same as the hero/detail: the hand-picked one (#142) first, then the one
// from the open session, then the item's `logo` (which already respects "Add-on logo",
// descoberta.c), at the TMDB size that covers `maxW` (artehero_logo_sessao_larg).
//
// THE BOX IS RESERVED: the logo sits on the left and is centered vertically in `maxH`, and
// without a logo (absent, still loading or failed) the written name fills the SAME box:
// the header does not jump when the file arrives.
//
// A DARK LOGO TURNS WHITE by its measured luminance (tex_marca_escura), the same rule as the
// hero, the open card and the detail page.
#ifndef NV_LOGOTITULO_H
#define NV_LOGOTITULO_H

#include "catalogo.h"
#include "text.h"

// Draws the logo or the name in the box (x, y, maxW, maxH). `estilo` is the style of the
// fallback text, cut at `largTexto` (0 = maxW): the name may use the card's full width,
// the logo may not. 1 = drew the logo, 0 = the name.
int logotitulo_desenhar(const CatItem *ci, const char *nome, TxtEstilo estilo,
                        float x, float y, float maxW, float maxH,
                        float largTexto, float a);

// Only the url (or NULL), for whoever needs to know whether there is a logo before drawing.
const char *logotitulo_url(const CatItem *ci, float maxW);

#endif
