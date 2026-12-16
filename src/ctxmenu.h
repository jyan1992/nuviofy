// CONTEXT MENU of the poster, opened by HOLDING OK on a card on the home.
//
// It was born from the `posterHoldMenu` of the web app (getPosterHoldMenuOptions, bundle
// 1.0.4): "Save/Remove from Saved" and, only for film and series, "Mark as
// watched/unwatched". "See details" WAS REMOVED (owner, 06/10/2026): tapping the poster
// already opens the title, and in its place the menu gained the info EXTENSION on the side (ctxinfo.h): ratings, synopsis, where you stopped, friends.
//
// It exists because the two library actions only had a path INSIDE the title screen:
// to mark a film as watched you had to open the detail, wait for the network
// and scroll down to the button. Holding OK on the poster is two presses.
#ifndef NV_CTXMENU_H
#define NV_CTXMENU_H
#include <SDL2/SDL.h>
#include "catalogo.h"
#include "listas.h"
#include "gfx.h"

// `indice` is the position in the global catalog.
// The long-press integration lives in home.c: it measures NV_HOLD_MS on KEYUP and
// calls ctx_abrir only when the threshold has been reached. This module does not measure the
// key nor open on KEYDOWN; so the short tap keeps opening the detail and
// the modal only receives the D-pad focus once it is visible.
void ctx_abrir(int indice);
// Closes the UI and discards copies/requests of the previous profile. Writes already
// dispatched keep going on their own workers, with the original owner.
void ctx_abrir_sessao(void);
int  ctx_aberto(void);
void ctx_evento(const SDL_Event *e);
void ctx_atualizar(float dt, Uint32 agora);
void ctx_desenhar(Uint32 agora);
// THE INFO CARD on the last drawn frame (the enlarged poster, or the information
// island when there is no poster): 1 and the boxes (virtual screen) of the card
// and of the menu, and the side. With a poster, side +1 = the menu on the RIGHT of the card,
// -1 = on the left (the same applies without a poster: side is where the MENU goes). 0 = not
// drawn. For the layout tests.
int  ctx_info_caixa(GfxRect *info, GfxRect *menu, int *lado);
// The title of the open menu (NULL on the list/style menu or when closed).
const CatItem *ctx_titulo(void);

// THE SAME MENU, opened from the Saved panel (salvospainel.c). The long press
// there is also measured by whoever knows the row, with the same NV_HOLD_MS, and the panel
// calls this at the threshold. `titulo` is COPIED: the panel's row may not
// have an index in the catalog (it came only from the local list). Options: "Remove from
// Saved" (the same OP_LISTA as the poster: local list + Trakt or Simkl +
// mirror), "Move to category" and, when there is one, "Mark as watched". The
// tap on the row opens the title, as before.
void ctx_abrir_salvo(const CatItem *titulo);
// THE SAME MENU ON THE ACTIVITY AND FRIENDS TABS of the panel (social mode). With IMDb
// they are the title actions of the panel mode (without "Move to category") and, at the
// end, the `extras` of the row; without IMDb (a friend's row: `titulo` is the
// name, `meta` the support line, `poster` the photo) they are ONLY the extras. The chosen extra goes out once in
// ctx_pediu_extra() (the index in `extras`); whoever opened it does the rest.
// `confirmar` = goes first through the confirmation page
// (question with %s = title/name, text, kicker; the button is the label itself).
// Labels are i18n keys; the pointers must live until the menu closes.
#define CTX_EXTRAS_MAX 3
typedef struct {
  const char *rot, *icone;
  int confirmar;
  const char *kicker, *pergunta, *texto;
  // 1 = this extra TAKES THE PLACE of "Mark as watched" and also does it (it only
  // marks, never unmarks; already marked in the history just passes it on). The extra
  // only goes out in ctx_pediu_extra() after the history confirms: if it fails, the menu
  // stays with the error and the same OK tries again. Without a possible history
  // (series outside the catalog, no IMDb) it is just the extra itself.
  int juntaAssistido;
} CtxExtra;
void ctx_abrir_social(const CatItem *titulo, const CtxExtra *extras, int n);
int  ctx_pediu_extra(void);
// THE EXPANDED ROW OF THE SAVED PANEL (owner, 06/10): the menu of the Saved list
// does not float: the focused row opens INSIDE the panel (accordion). ctx_inline_t
// is the spring 0..1 (0 = not the inline mode); ctx_inline_altura the height of the
// open row (width w); ctx_inline_desenhar draws, inside the row at (x, y), the
// logo over the art band (of height faixaH, which belongs to the caller) and below
// the meta, ratings, synopsis and the action pills, all with the alpha `a`.
// ctx_inline_pedir(1) BEFORE ctx_abrir_salvo turns on the mode (only the list in rows).
void  ctx_inline_pedir(int on);
float ctx_inline_t(void);
float ctx_estilo_t(void);   // 0..1: abertura da pagina de estilos
float ctx_inline_altura(float w, float faixaH);
void  ctx_inline_desenhar(float x, float y, float w, float faixaH, float a);
#ifdef NV_TOUCH_UI
int ctx_inline_painel_ativo(void);
// Relative focused action rectangle; returns its index + 1, or zero.
int ctx_inline_foco_rect(float w, float faixaH, GfxRect *r);
// Caller supplies the current drawing layer's visible list bounds.
void ctx_inline_recorte(GfxRect r);
#endif
// 1 while the open menu is the panel's: app.c draws it OVER the panel and hands it
// the keys that would reach the panel.
int  ctx_do_painel(void);
// The IMDb of "Move to category" requested in panel mode, or NULL. Consumed once;
// the Saved panel opens its category choice.
const char *ctx_pediu_categoria(void);
// ROW STYLE. The home says which row the card is from BEFORE ctx_abrir;
// with a key that accepts a form (fil_estilos), the menu gains "Row style". NULL/"" = no
// option (highlight, Continue watching).
void ctx_fileira(const char *chave, const char *titulo);
// The next ctx_abrir is the "Resume now" card's: it gains "Dismiss" (releases the
// title from the strip, home_retomar_dispensar). Consumed by ctx_abrir; the home
// passes 0 for the other cards.
void ctx_dispensar_retomar(int on);
// Row-ONLY menu, for a card that is not a title (collection folder, closed ranking stack): it opens straight into the style menu, beside the row (the row itself is the
// preview). It opens nothing if the key does not accept a form.
void ctx_abrir_fileira(const char *chave, const char *titulo);
// The rectangle (virtual screen) of the open style menu; 0 when it is closed.
int ctx_estilo_rect(GfxRect *out);
// THE SAME MENU, opened from the LIBRARY (biblioteca.c) by holding OK on a poster.
// `r` is the box of the poster on the virtual screen (1920x1080) and `arte` its poster: the
// menu is born beside it and the poster comes back on top of the veil, as on the home. Without art
// or a valid box, the menu opens in the middle, as ctx_abrir does when there is no poster.
void ctx_abrir_cartaz(int indice, GfxRect r, const char *arte);
// THE MENU OF A LIST (Library > Lists, holding OK on a card): the summary
// of what is in it (name, how many titles, the mix of films and series, who
// made it, the covers of the first items and the folder art when the source has it) and the
// actions that really exist: open, pin to the Library and take to the Home.
// `l` is COPIED. It starts downloading the items (lst_abrir) to have something to show.
void ctx_abrir_lista(const LstLista *l);
// 1 ONCE when the person chose "Open list"; whoever opened it does the rest.
int  ctx_pediu_lista(void);
// Casa (2026-12-15): "Ver detalhes" or "Ver o trailer em tela cheia" chosen in the title's menu: the catalogue
// index, once (-1 = nothing asked). `trailer` 1 = the page must start the trailer full screen.
int  ctx_pediu_titulo(int *trailer);
// 1 ONCE when the menu pinned/unpinned or turned on/off the Home, so that the
// list grid rebuilds (the Pinned tab loses the list that left).
int  ctx_lista_alterou(void);
// THE ISLAND OF THE MENU FOR WHOEVER IS NOT A POSTER (the episode's watched menu, the
// season panel). Whoever opens it keeps its own state (focus, springs, keys) and hands over
// what to write; the drawing, the measures and the material are this file's, so the menus cannot
// diverge.
// `rot` already translated (or an i18n key); `icone` is a gfx_icone name.
typedef struct { const char *rot, *icone; } CtxLinha;
// Width: that of the poster menu, or the one the longest label asks for (with a cap).
// Measured without rasterizing: serves to call once, on opening.
float ctx_menu_largura(const CtxLinha *l, int n);
float ctx_menu_altura(int n);
// The x of the island of width `w` BESIDE `cartaz` (right; if no room, left).
float ctx_menu_ao_lado(GfxRect cartaz, float w);
// The full-screen veil of the poster menu.
void  ctx_menu_veu(float a);
// The island at `m` with the header (name and, below, `meta` with the alpha `metaA`) and the
// `n` lines; `focoL[i]` is the focus spring 0..1 of each one and `linhasA` their alpha
// (faded while the confirmation is on screen). `focar` (may be
// NULL) becomes the pointer target of each line: focar(i, 0).
void  ctx_menu_desenhar(GfxRect m, const char *nome, const char *meta, float metaA,
                        const CtxLinha *l, int n, const float *focoL, float linhasA,
                        float a, void (*focar)(int, int));
// The two loose pieces, for the shape that is not a rectangular menu (the panel in
// which the season tab opens): the island surface is an option row.
void  ctx_menu_ilha(GfxRect p, float raioPx, float a);
// `tinta` < 0: the island's line (light text). 0..1: the line over a
// full color surface, with text, icon and focus in that ink.
void  ctx_menu_linha(GfxRect r, const char *rot, const char *icone, float f, float a,
                     float tinta);
float ctx_menu_passo(void);   // altura de uma linha + o vao
// Horizontal center of the bar "Hold OK for options"; negative = center of the screen.
void ctx_centro_dica(float cx);
#endif
