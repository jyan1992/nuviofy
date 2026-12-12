// REFUSAL IN THE REQUEST MUST NOT HOLD THE MUTEX (C9/TCL, 14/10/2026).
//
// Report from the owner in integration 2e4d2434: "the posters and artwork on the C9
// are not loading", and on the TCL the little that loads is slow; "the icons
// also are not loading for some components, like the control centre". The refusal
// of item 4 (plx-recusa) came back from tex_obter_limite AFTER BUSCA_MEDIDA, which
// takes the cache mutex and never releases it. The SDL mutex is recursive: the
// main thread keeps going, but the network and decode threads wait forever. On
// Home a card of the cull band is COMPLETELY off screen (level 2) on every frame,
// so the first refusal freezes the whole cache: poster, background, logo and the
// Lucide icons of the Control Centre (gfx_icone goes through the same cache).
//
// Here: real threads, GL context, one "Home" frame per iteration with the edge
// card refused, the poster visible and one Control Centre icon. It measures the
// time until both are published. NV_SEM_RECUSA=1 removes the off-screen card
// (the frame from before plx-recusa) to compare the time.
//   argv[1]: PNG of the last frame (optional)
#include "gfx.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include "gl_compat.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CARTAZ "deploy/app/art/poster/00.jpg"
#define FORA   "deploy/app/art/poster/01.jpg"
#define ICONE  "deploy/app/art/icones/aj_wifi.png"
#define PRAZO_MS 4000

int main(int argc, char **argv) {
  const char *png = argc > 1 && argv[1][0] ? argv[1] : NULL;
  const char *sem = getenv("NV_SEM_RECUSA");
  int semRecusa = sem && *sem == '1', pronto = 0;
  SDL_Window *w;
  Uint32 t0, ms = 0;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  w = SDL_CreateWindow("plx_recusa_trava", 0, 0, 1920, 1080,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(w && SDL_GL_CreateContext(w));
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(tex_iniciar(192) == 1);
  tex_escala(1.0f);
  gfx_icones_dir("deploy/app/art");

  t0 = SDL_GetTicks();
  while (!pronto && (ms = SDL_GetTicks() - t0) < PRAZO_MS) {
    SDL_PumpEvents();
    tex_novo_quadro();
    gfx_novo_quadro();
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    // Stalled row, cold start: the last card of the cull band is entirely past the
    // right edge (level 2) and is refused on every frame.
    tex_grade_movendo(0);
    if (!semRecusa) {
      tex_pedido_fora(2);
      (void)tex_obter_larg(FORA, 300.0f);
      tex_pedido_fora(0);
    }
    GLuint t = tex_obter_larg(CARTAZ, 300.0f);
    if (t) gfx_rect((GfxRect){ 120, 200, 300, 450 }, t, GFX_CARD, 0, 0, 0, 0.05f, 1, 1, 1, 1);
    // Icone da Central de controle (central.c: gfx_icone 32x32).
    gfx_icone((GfxRect){ 480, 200, 32, 32 }, "aj_wifi", 1, 1, 1, 1);
    pronto = t && tex_aspecto(ICONE) > 0.0f;
    tex_bombear(3);
    if (pronto && png) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
      SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
      assert(pix && s);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      for (int y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
      assert(IMG_SavePNG(s, png) == 0);
      SDL_FreeSurface(s); free(pix);
      printf("captura: %s\n", png);
    }
    SDL_GL_SwapWindow(w);
    SDL_Delay(16);
  }
  printf("plx_recusa_trava (%s): cartaz+icone %s em %u ms, recusas=%d\n",
         semRecusa ? "sem recusa" : "com recusa", pronto ? "prontos" : "AUSENTES",
         (unsigned)ms, tex_n_recusa);
  if (!pronto) { puts("plx_recusa_trava: FAIL"); return 1; }
  puts("plx_recusa_trava: PASS");
  return 0;
}
