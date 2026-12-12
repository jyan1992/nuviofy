// TEXT GATE: the screen opens with the WHOLE text or shows no text yet.
//
// #172 ("it looks like the text is loading") and the owner ("open with the correct
// text, or a skeleton of what a text is and then swap it"): the rasteriser has a budget per frame (text.c), and a page with 20-40 new lines came in
// in steps: word by word, line by line. The gate hides the block while
// any line of the FIRST viewport does not yet exist as a texture and reveals it
// together, in a single fade. While it hides, whoever calls keeps DRAWING
// the block at almost zero opacity: that is what rasterises the lines during the
// opening animation, so they are ready when it ends.
//
// Pure function (no GL, no SDL beyond the type), so it can be tested without a
// window: tests/textogate.c.
#ifndef NV_TEXTOGATE_H
#define NV_TEXTOGATE_H
#include "anim.h"
#include "revela.h"
#include <SDL2/SDL.h>

// Wait ceiling: past this the text appears even if incomplete (the lines that are
// missing come in as they always did). Text hidden forever is worse than
// text in steps.
#define NV_TXTGATE_TIMEOUT_MS 400u
// Esvanecimento unico do bloco todo.
#define NV_TXTGATE_FADE_MS    180.0f
// Opacity at which the block is drawn while the gate is closed: above the
// drawing cut of heroWeb (0.005), below what 8 bits can see.
#define NV_TXTGATE_AQUECER    0.006f

typedef struct {
  Uint32 inicio;   // first frame in which the gate was consulted (0 = not yet)
  Uint32 pronto;   // when the block became complete, or the ceiling blew (0 = no)
} TextoGate;

static inline void textogate_reiniciar(TextoGate *g) { g->inicio = g->pronto = 0; }

// Once per frame, AFTER drawing the block. `pendentes` = lines that the block's drawing
// asked for and the budget refused (difference from txt_pendentes).
// Returns the opacity 0..1 to apply to the block IN THE NEXT frame.
static inline float textogate_passo(TextoGate *g, int pendentes, Uint32 agora) {
  if (!g->inicio) g->inicio = agora ? agora : 1u;
  if (!g->pronto) {
    if (pendentes <= 0 || (Uint32)(agora - g->inicio) >= NV_TXTGATE_TIMEOUT_MS)
      g->pronto = agora ? agora : 1u;
    else return 0.0f;
  }
  if (anim_politica_reduzida) return 1.0f;
  return revela_saida((float)(Uint32)(agora - g->pronto) / NV_TXTGATE_FADE_MS);
}

// Has the block already been revealed (final opacity)? After that nothing is hidden
// again, even if a line is evicted from the cache.
static inline int textogate_aberto(const TextoGate *g) { return g->pronto != 0; }

#endif
