// CINEMA MODE OF THE TRAILER: the part that the title page and the home share.
//
// Owner, 21/09/2026 (details) and 29/09/2026 (home): "when the trailer starts in the hero, leave it the same as when it is in the title's details: only the title art (logo) below, and the trailer playing, and back to normal when it ends".
//
// With the trailer PLAYING, the text block goes down and fades, and only the logo stays, small, in the lower left corner. Any key brings the block back (the trailer keeps going); when the trailer stops, the block comes back by itself.
//
// Before, each screen had its own copy of the logic (rising edge + spring + the logo numbers), and the home would have diverged at the first change. Only what is PURE lives here: state, spring and measures, without GL or trailer.c. It can be tested without opening a window (tests/trailercinema.c).
#ifndef NV_TRAILERCINEMA_H
#define NV_TRAILERCINEMA_H

#include "anim.h"
#include "layout.h"

// O bloco desce isto enquanto apaga (detail.c: heroWeb(..., c * 220)).
#define NV_CINEMA_DESCE       220.0f
// Base of the small logo, measured from the bottom of the screen.
#define NV_CINEMA_LOGO_BASE    96.0f
// Height of the small logo: 0.62 of the hero's logo in the details (200 -> 124) and, at most, half of its maximum width.
#define NV_CINEMA_LOGO_ESC      0.62f

typedef struct {
  float v;            // the spring: 0 = block in place, 1 = only the logo below
  int   oculta;       // a intencao; `v` a persegue
  int   tocavaAntes;  // para a borda de subida
} TrailerCinema;

// One step per frame. `toca` = this screen's trailer IS playing (the `playing` signal, not "open": a trailer that is still preparing hides nothing). A rising edge hides the block; stopping playback brings it back. `reduzida` is the "Animacoes reduzidas" setting: without the spring, the state jumps.
static inline void trailercinema_passo(TrailerCinema *c, int toca, float dt, int reduzida) {
  if (toca && !c->tocavaAntes) c->oculta = 1;
  if (!toca) c->oculta = 0;
  c->tocavaAntes = toca;
  { float alvo = c->oculta ? 1.0f : 0.0f;
    c->v = reduzida ? alvo : anim_mola(c->v, alvo, dt, NV_MOLA_SCROLL); }
}

// A key brings the block back WITHOUT closing the trailer (it does not re-arm: only a new rising edge hides it again).
static inline void trailercinema_tecla(TrailerCinema *c) { c->oculta = 0; }

static inline void trailercinema_zerar(TrailerCinema *c) { c->v = 0.0f; c->oculta = 0; c->tocavaAntes = 0; }

// Progresso com a curva suave, 0..1.
static inline float trailercinema_t(const TrailerCinema *c) { return anim_suave(c->v); }

// Size of the small logo for a logo of ratio `asp` (width/height).
static inline void trailercinema_logo(float asp, float *w, float *h) {
  float hh, ww;
  if (asp <= 0.0f) asp = 2.5f;
  hh = NV_DETW_LOGO_H * NV_CINEMA_LOGO_ESC; ww = hh * asp;
  if (ww > NV_DETW_LOGO_MAXW * 0.5f) { ww = NV_DETW_LOGO_MAXW * 0.5f; hh = ww / asp; }
  *w = ww; *h = hh;
}

// Base (y) do logo pequeno.
static inline float trailercinema_base(void) { return NV_TELA_H - NV_CINEMA_LOGO_BASE; }

#endif
