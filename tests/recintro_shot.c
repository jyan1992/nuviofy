// CAPTURE OF THE THREE PAGES of the Social first-time card (recintro.c), with no
// interaction and no network.
//
// It exists for the reason tests/ajustes_shot.c already records: a TV interface
// judged by code alone comes out unreadable at 3 m. Here each page is drawn and
// written to a BMP to be LOOKED AT, and two of this resource's pitfalls only showed
// up by looking: the gfx_cor radius is a FRACTION OF THE HEIGHT (not pixels), and a
// white ring over a light pill is invisible.
//
// -DNV_REC_URL through the include: the card ONLY EXISTS with the service compiled in
// (recomenda_ativo). Without the flag it would not open, which is the right behavior
// for a package without the service and not what this screenshot wants to prove. Same
// maneuver as tests/social_shot.c: src/recomenda.c leaves the .sh list and enters here.
#define NV_REC_URL "http://127.0.0.1:8799"
#include "../src/recomenda.c"
#include "nvtmp.h"
#include "recintro.h"
#include "dados.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  recintro_evento(&e);
}

static void captura(const char *nome, SDL_Window *win) {
  int i;
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_novo_quadro();
    tex_novo_quadro();
    tex_bombear(6);
    recintro_atualizar(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    recintro_desenhar(SDL_GetTicks());
    if (i == 89) {
      unsigned char *pix = (unsigned char *)malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32,
                                         SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4,
               1920 * 4);
      assert(SDL_SaveBMP(s, nome) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", nome);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-recintro");
  const char *dir = getenv("NUVIO_DADOS");
  char nome[700];
  SDL_Window *w;
  SDL_GLContext gl;

  // THE SAME LOCK as tests/social_shot.c, and for the same reason: this test WRITES
  // ajustes.txt and, on closing the card, would write the mark. Without the check it
  // would touch the real folder of whoever runs it.
  if (!dir || !dir[0]) {
    printf("recintro_shot: NUVIO_DADOS nao esta no ambiente; recusando rodar\n");
    return 2;
  }
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) {
    printf("recintro_shot: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando\n",
           dados_dir(), dir);
    return 2;
  }

  // DISK LANGUAGE, by the real path. The factory default is ENGLISH (ajustes.c) and
  // whoever reviews these captures reads Portuguese. "selected_theme 2" is the OCEAN
  // accent: the page dots and the thumbnail rings must come out BLUE, proving they came
  // from ajustes_acento and not from hard-coded white.
  { char caminho[700]; FILE *f;
    snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dados_dir());
    f = fopen(caminho, "w");
    assert(f);
    fprintf(f, "idioma 0\nselected_theme 2\n");
    fclose(f);
    ajustes_dir(dados_dir()); }

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  w = SDL_CreateWindow("Nuvio: recintro", SDL_WINDOWPOS_CENTERED,
                       SDL_WINDOWPOS_CENTERED, 1920, 1080,
                       SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(64);
  gfx_icones_dir("deploy/app/art");

  assert(recomenda_ativo());
  recintro_primeira_vez();
  assert(recintro_aberto());

  snprintf(nome, sizeof nome, "%s-1.bmp", saida);
  captura(nome, w);

  tecla(SDLK_RIGHT);
  snprintf(nome, sizeof nome, "%s-2.bmp", saida);
  captura(nome, w);

  tecla(SDLK_RIGHT);
  snprintf(nome, sizeof nome, "%s-3.bmp", saida);
  captura(nome, w);

  // RIGHT ON THE LAST DOES NOTHING and OK closes it: both rules are checked, because a
  // first-time card that does not close is an app stuck on its first opening.
  tecla(SDLK_RIGHT);
  assert(recintro_aberto());
  tecla(SDLK_RETURN);
  assert(!recintro_aberto());
  { char *m = dados_ler("recintro-social.txt");
    assert(m);
    free(m); }

  tex_encerrar();
  txt_encerrar();
  gfx_encerrar();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: tres paginas gravadas, OK fecha e a marca foi escrita.");
  return 0;
}
