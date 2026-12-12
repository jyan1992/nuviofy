// SOCIAL DRAWING PIECES, shared by the home row (amigosfil.c), the panel
// (salvospainel.c, Atividade and Amigos tabs) and the profile (amigoperfil.c).
//
// EVERYTHING HERE IS CHEAP PER FRAME: fixed text colour (the colour is part of
// the cache key of text.c, see the note in salvospainel.c, desenhaAbas), and the
// focus crossfades the alpha between two lines already rasterised. The only
// movement of its own is the live dot, which pulses only the alpha of a disc.
#ifndef NV_SVDESENHO_H
#define NV_SVDESENHO_H
#include "gfx.h"
#include "text.h"
#include "socialvis.h"
#include "amigostitulo.h"
#include <SDL2/SDL.h>

// The state colours. New is FIXED ORANGE and live is FIXED GREEN, not the
// highlight colour: the highlight is the FOCUS, and with the default theme (white)
// a new-item ring in the highlight colour would be the focus ring.
#define SVD_NOVO_R 0.949f
#define SVD_NOVO_G 0.635f
#define SVD_NOVO_B 0.361f
#define SVD_VIVO_R 0.314f
#define SVD_VIVO_G 0.827f
#define SVD_VIVO_B 0.490f

// The line/card surface of the panel: neutral at rest, full highlight on focus
// (the dynamic theme's gradient comes by itself from gfx_rect), glass when glass
// is on. The same recipe as salvospainel.c (superficieItem).
void  svd_superficie(GfxRect r, float raio, float f, float a);
float svd_foco_visual(float f);
// How much the TEXT inverts to the highlight's ink (0 on glass: it does not invert).
float svd_foco_texto(float f);
void  svd_txt_foco(TxtLinha repouso, TxtLinha foco, float x, float y, float f, float a);

// The green dot of "watching now", pulsing in the alpha (still with reduced
// animations). `borda` > 0 draws the dark ring outside it.
void  svd_ponto_vivo(float cx, float cy, float d, float borda, float a, Uint32 t);

// THE FACE: photo (or initial on the coloured disc), a state ring (orange = new,
// green = live, grey = nothing) and, on focus, the focus ring in the highlight
// colour. `r` is the square of the PHOTO; the rings sit outside it.
void  svd_rosto(GfxRect r, const SvAmigo *am, float foco, float a, Uint32 t);
// An action face ("+ Adicionar"): neutral disc with the icon.
void  svd_rosto_acao(GfxRect r, const char *icone, float foco, float a);

// PHOTO ONLY (or the initial on the coloured disc), without a state ring. `r` is
// the square/disc. The same drawing as the faces of the "Amigos assistindo" row.
void  svd_avatar(GfxRect r, const char *url, const char *nome, const char *id, float a);
// FRIENDS OF A TITLE (amigostitulo.h). A stack of up to `n` faces of diameter `d`,
// overlapping, starting at (x, y) top; `anel` is the colour of the ring that
// separates one face from the next (the colour of the background the stack sits
// on). `selos` = 1 puts the heart (liked) or the check (watched) on the bottom
// corner of each face. Returns the width used.
float svd_amigos_pilha(float x, float y, float d, const AmigosTitulo *t, int n,
                       int selos, const float anel[3], float a);
// The glass chip on the top corner of the poster: up to 2 faces + "+N". `maxW`
// limits the width (the "Assistido" badge sits on the other side): if it does not
// fit, 1 face, or just the number. Returns the width used (0 = did not fit even so).
float svd_amigos_chip(float x, float y, float h, float maxW, const AmigosTitulo *t, float a);

// Barra fina de progresso: trilho e preenchimento na cor de realce.
void  svd_barra(GfxRect r, int pct, float a);

// THE LANDSCAPE CARD (E1): 16:9 art, veil underneath, title, status and bar.
// `foco` lights the home's focus ring outside it.
// Home card focus ring (accent outline / glass), shared by every home-style card.
void  svd_aro_foco(GfxRect r, float raio, float f, float a);
void  svd_cartao(GfxRect r, const SvEvento *ev, float foco, float a, Uint32 t);
// 2:3 poster (or art) with the skeleton until it arrives.
void  svd_poster(GfxRect r, const char *url, float raio, float a);
int   svd_arte_card(GfxRect r, const char *url, float raio, float a);

// ONE PILL OF THE CHAIN ("Voce mandou" = you sent, "viu" = watched, "gostou" =
// liked) and the separator. Returns the width used. style: 0 neutral, 1 done
// (green), 2 liked (warm highlight).
float svd_chip(float x, float y, const char *texto, int estilo, int escuro, float a);
float svd_seta(float x, float y, int escuro, float a);
#define SVD_CHIP_H 30.0f

#endif
