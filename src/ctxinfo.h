// THE INFORMATION EXTENSION OF THE POSTER MENU (owner, 06/10/2026: "ao inves de abrir a pagina de detalhes, vamos fazer uma extensao com informacoes
// uteis, notas etc, bem bonito ao lado" - instead of opening the details page, let's make an extension with useful information, ratings etc, nicely
// placed beside it). The "Ver detalhes" left the menu - a tap already opens the title - and in its place, attached to the menu, a second island of the
// same glass with what you want to know before deciding:
//
//   - the title's art with the logo (or the name), year · type · duration, genres
//     and the age rating;
//   - the ratings line of the title page (notasui.c: IMDb, Rotten Tomatoes,
//     Trakt... the sources the person chose in Ajustes);
//   - the synopsis in up to four lines;
//   - where the person stopped (series: "T2E5 · 24 min restantes"), the friends who
//     watched/liked it (amigostitulo.h), the series schedule (agenda.h) and the
//     "Salvo"/"Assistido" badges.
//
// NOTHING BLOCKS THE MENU: what the title already brings appears on the first frame; what
// is missing (ratings, duration, synopsis) comes from the extras summary of extras.h, requested
// in the background, and enters when it arrives. Without data, the line disappears - no placeholder.
//
// COST: no new blur pass (the glass reads the already baked texture), the text is txt_linha's
// (cached) and the synopsis is broken ONCE per title and width, not on every frame.
#ifndef NV_CTXINFO_H
#define NV_CTXINFO_H
#include <stddef.h>
#include "catalogo.h"
#include "gfx.h"

#define CTXI_W      500.0f   // largura de sempre
#define CTXI_W_MIN  380.0f   // less than this, attached to the menu, does not fit
#define CTXI_W_SOLTA 320.0f  // separated from the menu (on the other side of the poster)
#define CTXI_GAP     12.0f   // entre o menu e a extensao

// WHERE THE MENU AND THE EXTENSION GO. Pure function (tested in tests/ctxinfo.c).
//   `cartaz`      the box of the focused poster (virtual screen) or NULL;
//   `menuXPadrao` where the menu would go alone (ctxXCartaz, or centered);
//   `centroX`     without a poster: the requested center (screen or Salvos panel).
// With a poster: menu and extension together to the RIGHT of the poster when they fit, otherwise together to the LEFT; tight, the extension shrinks to
// CTXI_W_MIN; without room even so, the menu stays where it would be and the extension goes to the other side of the poster (`separada`). Without a poster:
// the group centered on the screen, or the menu at the requested center and the extension on the side with more space. `lado` +1 = the extension to the right
// of the menu, -1 = to the left; infoW 0 = there is no room for it.
typedef struct { float menuX, infoX, infoW; int lado, separada; } CtxInfoGeo;
void ctxinfo_geometria(const GfxRect *cartaz, float menuXPadrao, float centroX,
                       float menuW, CtxInfoGeo *g);

// THE POSTER BECOMES THE CARD (owner, 06/10/2026, second round): with a poster in focus there is no second island or loose panel - the poster ITSELF grows in
// place into the information card (CTXI_CARTAO_W x content height) and the menu sits attached to the side. Pure function (tested in tests/ctxinfo_shot.c).
//   `poster`  the poster box (virtual screen); `h` the card's height (never less than the poster's); `menuW` the menu's width.
// The card grows from the LEFT edge of the poster and the menu goes to the right (lado = +1); without room on the right, it grows from the RIGHT edge and the
// menu goes to the left (lado = -1); if neither fits, the group is pinned to the screen. Vertically the card starts at the top of the poster and is pinned
// between the margins.
#define CTXI_CARTAO_W 500.0f
typedef struct { GfxRect cartao; float menuX; int lado; } CtxCartaoGeo;
void ctxinfo_cartao_geo(const GfxRect *poster, float h, float menuW, CtxCartaoGeo *g);
// The same, with the requested card width (large card: the poster's own).
void ctxinfo_cartao_geo_w(const GfxRect *poster, float w, float h, float menuW, CtxCartaoGeo *g);

// The menu's title changed (or opened): requests the summary in the background when something is missing.
void ctxinfo_abrir(const CatItem *ci);

// The state of what the menu knows (saved / history) enters here.
typedef struct { int salvo, visto; } CtxInfoEstado;

// Content height for the width `w` (without drawing).
float ctxinfo_altura(const CatItem *ci, const CtxInfoEstado *st, float w);
// Draws the content in the box (x, y, w): `a` is the surface alpha, `ca` the content's (it comes in a little later). The surface (island) belongs to the
// caller. Returns the height used.
float ctxinfo_desenhar(const CatItem *ci, const CtxInfoEstado *st,
                       float x, float y, float w, float a, float ca);

// WHAT THE EXTENSION SHOWS, as text, one line per block ("meta: ...", "notes: 1=84 0=780" (ExFonte=cru), "synopsis: ...", "progress: ...",
// "friends: ...", "schedule: ...", "badges: saved watched"). For the tests; the labels are in English so they do not look like screen text.
void ctxinfo_texto(const CatItem *ci, const CtxInfoEstado *st, char *dst, size_t cap);
// Compact version (expanded line of the Salvos panel): meta, ratings and synopsis in two lines, at (x, y) with width w. Returns the height; `desenhar` 0 only measures.
float ctxinfo_compacto(const CatItem *ci, const CtxInfoEstado *st, float x, float y,
                       float w, float ca, int desenhar);
// LARGE CARDS (landscape): no new card - the information goes ON TOP of the card's art (gradient at the base, logo, meta, ratings, synopsis in 2 lines). `r` is the
// card's rectangle; ctxinfo_sobre_altura is the height that this requires.
float ctxinfo_sobre_altura(const CatItem *ci, const CtxInfoEstado *st, float w);
void  ctxinfo_sobre_arte(const CatItem *ci, const CtxInfoEstado *st, GfxRect r, float raioPx, float ca);
#endif
