// DRAW COST OF THE TV GUIDE, per state. Complement to tests/fluidez_perf.c and
// tests/fluidez_perf_player.c: the guide gained Glass UI in 1.8.0 (chips, island grid, cells
// in alpha, glass) and no measurement covered it.
//
// Runs the assembly of tests/guia_shot.c (which includes src/guia.c and seeds channels and grid
// without network) and prints, on each frame changed, the frame's drawing counters. The .sh
// groups by the "captura:" markers that guia_shot already prints and summarises the last frames
// of each state.
//
// The number that counts is the filling and the count, which are deterministic; the Mac's GPU
// time is not the Mali's. It also compiles in an old tree (the full-screen blending counter
// exists only with -DNV_FLUIDEZ_PERF).
#include "gfx.h"
#include "tex_cache.h"
#include "text.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#ifdef NV_PERF_BASE
static int gfx_n_cheio_mistura = -1;
#endif
static void perf_quadro(void) {
  printf("Q fill=%.3f vis=%.3f rects=%d progs=%d binds=%d cheios=%d mist=%d\n",
         gfx_fill, gfx_fill_vis, gfx_n_rect, gfx_n_prog, gfx_n_bind, gfx_n_cheio,
         gfx_n_cheio_mistura);
}
// Each guia_shot frame ends in SDL_GL_SwapWindow, after gfx_novo_quadro has zeroed the counters
// at its start: here they add up the whole frame.
#define SDL_GL_SwapWindow(w) (perf_quadro(), SDL_GL_SwapWindow(w))
#include "guia_shot.c"
