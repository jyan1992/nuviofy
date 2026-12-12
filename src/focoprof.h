// COMMON FOCUS FOR THE CARDS (Home and Detail): the same rule, the same Ajustes.
//
//  - Ring on (Ajustes > Foco no cartaz, "Focus on the poster"): the card keeps its box and
//    takes the NV_ANEL_FOCO ring in the highlight (or the glass card). Off: no outline, and
//    what marks the focus is the growth (FOCO_ZOOM).
//  - Depth (AJ_PROF + AJ_PROF_BRILHO): the passing reflection and the brightening of the
//    focused card, in GFX_CARD itself (gfx.c), on every kind of card.
// `f` is the 0..1 focus animation each screen already has; nothing here keeps state.
#ifndef NV_FOCOPROF_H
#define NV_FOCOPROF_H
#include "gfx.h"
#include "ajustes.h"
#include "layout.h"

#define FOCO_ZOOM 0.06f   // the same 6 % as the Home with the ring off

// The focused card's box: grows around the centre only with the ring off.
static inline GfxRect foco_zoom(GfxRect r, float f) {
  float s;
  if (ajustes_borda_foco() || f <= 0.0f) return r;
  s = FOCO_ZOOM * f;
  return (GfxRect){ r.x - r.w * s * 0.5f, r.y - r.h * s * 0.5f,
                    r.w * (1.0f + s), r.h * (1.0f + s) };
}

// Focus ring. `raio` in the gfx_cor convention (fraction of the SMALLER side).
static inline void foco_anel(GfxRect r, float raio, float f, float a) {
  float menor = r.w < r.h ? r.w : r.h, ar, ag, ab;
  if (f <= 0.01f || !ajustes_borda_foco()) return;
  if (ajustes_vidro()) { gfx_vidro_cartao(r, raio, f, a); return; }
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor((GfxRect){ r.x - NV_ANEL_FOCO, r.y - NV_ANEL_FOCO,
                     r.w + 2 * NV_ANEL_FOCO, r.h + 2 * NV_ANEL_FOCO },
          (raio * menor + NV_ANEL_FOCO) / (menor + 2 * NV_ANEL_FOCO),
          ar, ag, ab, f * a);
}

#endif
