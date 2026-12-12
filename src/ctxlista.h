// HOLDING OK ON A TITLE IN A LIST/GRID = THE POSTER MENU (ctxmenu.h).
//
// On Home the gesture already existed (home.c). It was missing on every screen that opens a list of
// titles: "Ver tudo", collection page, filmography, saga list, detail recommendations, Search and
// Spotlight results (owner, 06/10: "nao tem o menu contextual quando abre uma lista"). Having each
// screen repeat the KEYDOWN/KEYUP/threshold mechanics would be the fourth copy of the same defect, so
// it lives here: the screen only says (1) whether the focused cell accepts the menu and (2) which
// title/rectangle to open.
//
// PROTOCOL (the same as Home, Saved and Library):
//   KEYDOWN of OK arms the clock and does NOT act; a short KEYUP = tap (the screen does what OK did on
//   KEYDOWN); holding NV_HOLD_MS opens the menu with the finger still on the button (ctxmenu.c ignores
//   the pressed OK), and the next KEYUP goes to the menu. Any other key cancels. While the finger holds
//   (after 150 ms, which is a tap) the ISLAND shows "Segure para opcoes" with the bar filling, as on the
//   detail page.
//
// USE IN THE SCREEN:
//   static CtxHold hold;
//   evento:     switch (ctxhold_evento(&hold, e, celulaAceita)) {
//                 case CTXH_CONSUMIDO: return;
//                 case CTXH_TOQUE:     <OK action>; return;
//                 default: break; }
//   atualizar:  if (ctxhold_passo(&hold, agora, 1)) { if (abrir()) ctxhold_cancelar(&hold); }
// If `abrir` fails (title with no index in the catalog) the mark stays and the KEYUP becomes a tap:
// the gesture never disappears without a response.
#ifndef NV_CTXLISTA_H
#define NV_CTXLISTA_H
#include <SDL2/SDL.h>
#include "gfx.h"

typedef struct {
  Uint32 desde;   // SDL_GetTicks() do KEYDOWN
  int armado;     // OK afundado numa celula que aceita o menu
  int longo;      // threshold already crossed (the screen tried to open)
} CtxHold;

enum { CTXH_NADA = 0, CTXH_CONSUMIDO = 1, CTXH_TOQUE = 2, CTXH_LONGO = 3 };

// Feed it EVERY keyboard event of the screen. `celulaAceita` = the cell in focus can open the menu now.
// Non-OK and KEYDOWN cancel. Returns
//   CTXH_CONSUMIDO  the event belonged to the gesture (arming, repeat, release after the menu): the
//                   screen does nothing else with it;
//   CTXH_TOQUE      OK released before the threshold: do the normal OK action;
//   CTXH_LONGO      the finger confirmed a long press: open the cell's menu;
//   CTXH_NADA       it is not part of the gesture (or the cell does not accept the menu: the screen
//                   follows the old path, including OK on KEYDOWN).
int  ctxhold_evento(CtxHold *h, const SDL_Event *e, int celulaAceita);
// Per frame. 1 ONCE when it crosses NV_HOLD_MS (the screen opens the menu). With `feedback`, it shows
// the bar in the island while the finger holds.
int  ctxhold_passo(CtxHold *h, Uint32 agora, int feedback);
void ctxhold_cancelar(CtxHold *h);
// 0..1, for tests and for whoever draws their own bar.
float ctxhold_progresso(const CtxHold *h, Uint32 agora);

// Index in the global catalog of the title by IMDb (with or without ":temp:ep") or by TMDB id; -1 if the
// catalog does not have it yet.
int  ctxlista_indice(const char *imdb, long tmdb);
// Opens the poster menu for `idx` next to the rectangle `r` (virtual screen 1920x1080) with its `arte`.
// 1 if the menu opened.
int  ctxlista_abrir(int idx, GfxRect r, const char *arte);

// TITLE OUTSIDE THE CATALOG (actor credit, part of a saga, recommendation): it requests the meta by the
// same path as opening a title (desc_pedir_titulo_semente) and, when it arrives, the router (app.c)
// hands it to ctxlista_tomar, which opens the MENU instead of the page. 1 if the request went out (the
// menu comes later); 0 if discovery is busy or there is no way to request it: the screen does the
// normal tap.
int  ctxlista_pedir(const char *imdb, long tmdb, const char *tipo,
                    const char *titulo, const char *ano, const char *poster,
                    GfxRect r, const char *arte);
// app.c, when desc_titulo_pronto() returns `idx`: 1 if the request was for a menu (it opened; do not open
// the page), 0 if there is no live request.
int  ctxlista_tomar(int idx);
#endif
