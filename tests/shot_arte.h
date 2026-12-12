// REAL ARTWORK BEHIND THE GLASS UI CAPTURES (tests/*_shot.c).
//
// Glass is a translucent core: over the flat glClearColor background it comes out the
// same as solid, and the capture "proves" a panel that on the TV, with the title's
// artwork behind it, looks different. So the captures of the "Glass UI, island"
// look paint a full-screen artwork before the tested screen.
//
// The image: NUVIO_SHOT_ARTE (path to a JPG/PNG) or, without it, the first embedded
// artwork (deploy/app/art/00.jpg, the same as tests/ilha_shot.c). The artwork of the
// mockups (design/glass-ilha/arte.jpg) has a blur in the top left corner (the faded
// logo), which in the captures looks like a defect of the clock island, right on top
// of it; use it only for the environment. With no file at all it falls back to a
// warm-striped background with a light block, the worst contrast case (the same as
// tests/fontepref_shot.c). NUVIO_SHOT_ARTE=- turns it off (flat background).
#ifndef NV_SHOT_ARTE_H
#define NV_SHOT_ARTE_H
#include "gfx.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <stdlib.h>
#include <string.h>

static GLuint shotArteTex;
static int    shotArteFeito;

static GLuint shot_arte_carregar(void) {
  const char *c = getenv("NUVIO_SHOT_ARTE");
  SDL_Surface *s, *t;
  if (shotArteFeito) return shotArteTex;
  shotArteFeito = 1;
  if (c && !strcmp(c, "-")) return 0;
  s = IMG_Load(c && *c ? c : "deploy/app/art/00.jpg");
  if (!s) return 0;
  t = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
  SDL_FreeSurface(s);
  if (!t) return 0;
  glGenTextures(1, &shotArteTex);
  glBindTexture(GL_TEXTURE_2D, shotArteTex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, t->pitch / 4);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t->w, t->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, t->pixels);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  SDL_FreeSurface(t);
  return shotArteTex;
}

// Paints the artwork (or the fallback background) over the whole screen, with the light
// veil of the mockups (black at `veu`) on top.
static void shot_arte_desenhar(float veu) {
  GLuint tex = shot_arte_carregar();
  const char *c = getenv("NUVIO_SHOT_ARTE");
  if (c && !strcmp(c, "-")) return;
  if (tex) {
    gfx_tex_aspect_atual = 16.0f / 9.0f;   // the package artworks are 16:9
    gfx_rect((GfxRect){ 0, 0, 1920, 1080 }, tex, GFX_CARD, 0, 0, 0, 0, 0, 0, 0, 1);
  } else {
    gfx_cor((GfxRect){ 0, 0, 1920, 1080 }, 0, .26f, .17f, .12f, 1);
    gfx_cor((GfxRect){ 0, 0, 1920, 360 }, 0, .55f, .36f, .22f, 1);
    gfx_cor((GfxRect){ 900, 420, 900, 260 }, 0, .82f, .78f, .70f, 1);
  }
  if (veu > 0.0f) gfx_cor((GfxRect){ 0, 0, 1920, 1080 }, 0, 0, 0, 0, veu);
}

// Capture material: NUVIO_SHOT_VIDRO=0 writes `vidroLocal 1` (glass off = solid) into
// ajustes.txt; any other value leaves the glass on.
static void shot_arte_material(FILE *ajustesTxt) {
  const char *v = getenv("NUVIO_SHOT_VIDRO");
  fprintf(ajustesTxt, "vidroLocal %d\n", v && *v == '0' ? 1 : 0);
}
#endif
