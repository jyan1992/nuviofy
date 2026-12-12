// CAPTURE OF THE EPISODES SHEET AND THE WATCHED MENU, no interaction and no network.
//
// Same reason as tests/ajustes_shot.c: a TV interface judged only by code comes out
// unreadable at 3 m. And this particular screen cannot be reached on the TV by an
// injected key: it opens from the PLAYER's episodes button, and getting there requires
// playing something. A headless capture is repeatable and costs no source.
#include "episodios.h"
#include "nvtmp.h"
#include "catalogo.h"
#include "vistoep.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "ajustes.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void tecla(SDL_Keycode k, int tipo, int repeticao) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = tipo;
  e.key.keysym.sym = k;
  e.key.repeat = repeticao;
  episodios_evento(&e);
}

static void captura(const char *nome, SDL_Window *win) {
  int i;
  for (i = 0; i < 50; i++) {
    SDL_PumpEvents();
    txt_novo_quadro();
    tex_novo_quadro();
    tex_bombear(6);
    episodios_atualizar(1.0f / 60.0f);
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    episodios_desenhar();
    if (i == 49) {
      unsigned char *pix = malloc(1920 * 1080 * 4);
      SDL_Surface *s;
      int y;
      assert(pix);
      glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
      s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
      assert(s);
      for (y = 0; y < 1080; y++)
        memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
      assert(SDL_SaveBMP(s, nome) == 0);
      SDL_FreeSurface(s);
      free(pix);
    }
    SDL_GL_SwapWindow(win);
  }
  printf("captura: %s\n", nome);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-episodios");
  char nome[600];
  SDL_Window *w;
  SDL_GLContext gl;
  CatItem c;
  CatEp eps[10];
  int i;

  // Same Ocean accent as the social capture; the theme is adjustable from the environment.
  { const char *dir = getenv("NUVIO_DADOS");
    if (dir && *dir) {
      const char *temaEnv = getenv("NUVIO_SHOT_THEME");
      char caminho[700];
      FILE *f;
      int tema = temaEnv && *temaEnv ? atoi(temaEnv) : 2;
      if (tema < 0 || tema >= 12) tema = 2;
      snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
      f = fopen(caminho, "w"); assert(f);
      fprintf(f, "idioma 0\nselected_theme %d\n", tema);
      fclose(f);
      ajustes_dir(dir);
    } }

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  w = SDL_CreateWindow("Nuvio: revisao dos episodios", SDL_WINDOWPOS_CENTERED,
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

  memset(&c, 0, sizeof c);
  snprintf(c.tipo, sizeof c.tipo, "series");
  snprintf(c.titulo, sizeof c.titulo, "Silo");
  snprintf(c.imdb, sizeof c.imdb, "tt14688458");
  c.nTemporadas = 1; c.temporadas[0] = 1;
  cat_definir(&c, 1);
  memset(eps, 0, sizeof eps);
  for (i = 0; i < 8; i++) {
    eps[i].temporada = 1; eps[i].episodio = i + 1;
    snprintf(eps[i].nome, sizeof eps[i].nome, "Episódio %d", i + 1);
    snprintf(eps[i].data, sizeof eps[i].data, "5 de dezembro de 2024");
    snprintf(eps[i].duracao, sizeof eps[i].duracao, "53 min");
    snprintf(eps[i].sinopse, sizeof eps[i].sinopse,
             "Juliette parte numa busca perigosa para recuperar um traje.");
  }
  cat_definir_episodios(0, eps, 8);

  // Four watched, the fifth explicitly NOT watched, the rest unknown: the three states the
  // row knows how to draw.
  for (i = 1; i <= 4; i++) vistoep_definir("tt14688458", 1, i, 1);
  vistoep_definir("tt14688458", 1, 5, 0);

  episodios_abrir(0, 1, 3);
  snprintf(nome, sizeof nome, "%s-lista.bmp", saida);
  captura(nome, w);

  // Goes down to a WATCHED episode and holds OK: the menu has to open offering UNMARK,
  // because that is the gesture that makes sense on something already watched.
  tecla(SDLK_DOWN, SDL_KEYDOWN, 0);
  tecla(SDLK_RETURN, SDL_KEYDOWN, 0);
  SDL_Delay(800);                      // maior que NV_HOLD_MS
  tecla(SDLK_RETURN, SDL_KEYUP, 0);
  snprintf(nome, sizeof nome, "%s-menu.bmp", saida);
  captura(nome, w);

  tecla(SDLK_DOWN, SDL_KEYDOWN, 0);
  snprintf(nome, sizeof nome, "%s-menu-ate.bmp", saida);
  captura(nome, w);

  // ONE OK ONLY APPLIES (#70: there used to be two, because the OK that opened the menu
  // had already been released and was still "consumed"). After applying, the menu stays
  // on screen with the check and the count, and closes on its own.
  tecla(SDLK_RETURN, SDL_KEYDOWN, 0);
  tecla(SDLK_RETURN, SDL_KEYUP, 0);
  if (!episodios_menu_aberto_qualquer()) { puts("FALHOU: um OK nao aplicou (menu fechou sem confirmar?)"); return 1; }
  snprintf(nome, sizeof nome, "%s-menu-feito.bmp", saida);
  captura(nome, w);
  { int estado = vistoep_estado("tt14688458", 1, 2);
    if (estado != 0) { printf("FALHOU: T1E2 deveria estar desmarcado (ate aqui), estado=%d\n", estado); return 1; } }
  SDL_Delay(1000);
  snprintf(nome, sizeof nome, "%s-menu-fechado.bmp", saida);
  captura(nome, w);   // a confirmacao expirou: o desenho fecha o menu
  if (episodios_menu_aberto_qualquer()) { puts("FALHOU: a confirmacao nao fechou sozinha"); return 1; }

  // THE SEASON MENU: the big line is the SERIES, and it becomes the logo
  // (logotitulo.h). First without a logo (the name in the reserved box), then with one.
  episodios_menu_temporada(0, 1);
  snprintf(nome, sizeof nome, "%s-menu-temporada.bmp", saida);
  captura(nome, w);
  tecla(SDLK_ESCAPE, SDL_KEYDOWN, 0);
  tecla(SDLK_ESCAPE, SDL_KEYUP, 0);
  snprintf(c.logo, sizeof c.logo, "%s", "deploy/app/art/logo/07.png");
  cat_definir(&c, 1);
  cat_definir_episodios(0, eps, 8);
  episodios_menu_temporada(0, 1);
  snprintf(nome, sizeof nome, "%s-menu-temporada-logo.bmp", saida);
  captura(nome, w);

  tex_encerrar(); txt_encerrar(); gfx_encerrar();
  SDL_GL_DeleteContext(gl); SDL_DestroyWindow(w); SDL_Quit();
  puts("PASS: capturas da folha de episodios gravadas.");
  return 0;
}
