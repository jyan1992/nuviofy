// THE "DIGITAR PELO CELULAR" BUTTON, the same in every text field of the app.
//
// WHY IT EXISTS (owner, 02/10/2026, after using the QR panel on the Seekr key): "a little button in all
// the text places, really nice, from the phone". The fixed panel beside the keyboard modal (agente/celular)
// only existed there; Spotlight and Search, where most typing happens, had nothing.
//
// WHAT IT IS:
//   - a small disc with the phone icon (Lucide "smartphone"), in the same family as the Speak button that
//     lives beside it: resting state in dark glass with a light edge, FOCUS filled in the highlight colour
//     (white in the default theme) with the dark icon. It always sits on the RIGHT of the field: RIGHT from
//     the field reaches it (passing through Speak, where there is voice);
//   - OK on it opens a small CARD on top, anchored to the button, with the QR, the short address (without
//     http://) and "Aponte a camera...", nothing on the screen moves;
//   - the text the phone sends goes into the FIELD the card was opened from (the owner, CELB_*), and the card
//     closes by itself.
//
// THE SERVER (celular.h) only exists while the card is open: opening the field opens no port on the network,
// only OK on the button. Closing the card (Back, click outside, the owner's screen closing, text received)
// brings the server down and invalidates the token. The security rules are those of celular.h.
//
// WITHOUT A SERVER (.wgt, Emscripten): celb_disponivel() = 0 and the button is neither drawn nor part of the
// navigation.
//
// Layer: celb_evento() comes early in the app's event loop (an open card swallows the whole keyboard),
// celb_desenhar() last in the frame (app.c).
#ifndef NV_CELBOTAO_H
#define NV_CELBOTAO_H
#include <stddef.h>
#include <SDL2/SDL.h>
#include "gfx.h"
#include "ponteiro.h"

enum { CELB_NENHUM = 0, CELB_SPOT, CELB_BUSCA, CELB_TECLADO, CELB_AMIGO, CELB_XTREAM, CELB_WETRAKR, CELB_N };

int  celb_disponivel(void);
// Draws the button in `r` (square) and registers the pointer target: hovering calls focar(a, b) of the owner;
// the click delivers OK, which the owner treats as OK on the button (celb_abrir). `focado` = the owner's focus
// is on the button now.
void celb_botao(int dono, GfxRect r, int focado, PonteiroFn focar, int a, int b, float alpha);
// OK on the button: brings up the server and shows the card. `titulo` goes to the phone page (it goes through
// i18n). 1 = card open.
int  celb_abrir(int dono, const char *titulo);
// Casa (2026-12-14): the same card, but the phone page has `n` one-line fields (celular_campos)
// and celb_pegar delivers them joined by '\n'. `rotulos` must be literals.
int  celb_abrir_campos(int dono, const char *titulo, const char *const *rotulos, int n);
// Casa (2026-12-14): the same, and the phone page also carries a link to `url` labelled
// `rotuloLink` (celular_ligacao): a sign-in made on another site that ends with a code to paste.
int  celb_abrir_ligacao(int dono, const char *titulo, const char *const *rotulos, int n,
                        const char *url, const char *rotuloLink);
void celb_fechar(void);
// Closes only if the card belongs to this owner (their screen closed).
void celb_fechar_dono(int dono);
int  celb_aberto(void);
int  celb_dono(void);
// 1 ONCE, when the text arrived for this owner; the card has already closed.
int  celb_pegar(int dono, char *dst, size_t n);
// With the card open, every keyboard event is its own (Back closes; OK with the expired address generates
// another). 1 = consumed.
int  celb_evento(const SDL_Event *e);
// Once per frame (app.c): the springs of the button and the card.
void celb_atualizar(float dt);
// The card, on top of everything. Without a card (or with the QR hosted), it does nothing.
void celb_desenhar(void);

// --- HOSTED: the QR inside the owner's surface ---
// WHY IT EXISTS (owner, 05/10/2026, keyboard modal): the card anchors to a button, and the keyboard modal has
// no button: it has a segment "Digitar pelo celular" in a column. The card opened in a corner of the screen,
// with no link to the gesture. Whoever is already a surface of its own (a modal) asks for the hosted QR and
// draws it where the gesture happened; Spotlight and Search stay with the card.
//
// The server, the token, the owner and celb_pegar are the SAME: only the drawing and the keyboard change. Hosted,
// celb_evento only consumes Back (it closes the QR, not the owner's screen) and the rest goes on to the owner,
// which stays navigable.
int   celb_abrir_embutido(int dono, const char *titulo);
// 1 = aberto E hospedado por esse dono.
int   celb_embutido(int dono);
// Height the block asks for in a column of width `w`, with at most `hMax` available: picks the arrangement that
// fits (QR + phrase beside it, stacked, or only QR and address). The QR never shrinks. 0 if it is not hosted by
// this owner.
float celb_embutido_altura(int dono, float w, float hMax);
// Draws the block with the corner at (r.x, r.y), width r.w and up to r.h of height, in the caller's coordinate
// system. No background nor layer: it is the owner's content.
void  celb_desenhar_em(int dono, GfxRect r, float alpha);
// Compact QR for the friends invitation; uses the same hosted token.
void  celb_desenhar_qr_em(int dono, GfxRect r, float alpha);

// --- tests ---
// Where the card (or the hosted block) ended up in the last draw (0 if closed).
GfxRect celb_cartao_rect(void);
#endif
