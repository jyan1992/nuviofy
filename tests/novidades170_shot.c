// Capture of the 1.7 news card WITHOUT a visible window: hidden GL window, drawing into an FBO, frame via glReadPixels,
// like tests/novidades160_shot.c. Before the captures, it checks the card's rules
// per key event. Then it records the three scenes (clock island, Spotlight,
// Apple TV layout) in Portuguese and in English, at the moments of each one, the modal
// and the Spotlight in Russian, and with reduced animations.
#include "novidades170.h"
#include "nvtmp.h"
#include "dados.h"
#include "ajustes.h"
#include "badges.h"
#include "gfx.h"
#include "idiomacod.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static GLuint fbo, fboTex;

static void ajustesDeTeste(int idioma, int reduzidas, int tema) {
  char caminho[700];
  FILE *f;
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dados_dir());
  f = fopen(caminho, "w");
  assert(f);
  fprintf(f, "idioma %d\nselected_theme %d\nanimacoes %d\n", idioma, tema, reduzidas);
  fclose(f);
  ajustes_dir(dados_dir());
}

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  novidades170_evento(&e);
}

static int existe(const char *arq) {
  char *s = dados_ler(arq);
  int ok = s != NULL;
  free(s);
  return ok;
}

#define MARCA "novidades-170-ui.txt"

static void regras(void) {
  int c;
  // OK com o foco inicial = Abrir o Spotlight.
  dados_apagar(MARCA);
  novidades170_abrir();
  assert(!novidades170_foco_na_previa());
  tecla(SDLK_RETURN);
  assert(!novidades170_aberto());
  assert(novidades170_pedido() == N170_PEDIU_SPOT);
  assert(novidades170_pedido() == N170_PEDIU_NADA);   // consumido
  assert(existe(MARCA));
  // Left + OK = "Agora nao"; two lefts stop at the edge.
  dados_apagar(MARCA);
  novidades170_abrir();
  tecla(SDLK_LEFT); tecla(SDLK_LEFT);
  tecla(SDLK_RETURN);
  assert(!novidades170_aberto());
  assert(novidades170_pedido() == N170_PEDIU_NADA);
  assert(existe(MARCA));
  // Esquerda e direita de volta: o Spotlight de novo.
  dados_apagar(MARCA);
  novidades170_abrir();
  tecla(SDLK_LEFT); tecla(SDLK_RIGHT); tecla(SDLK_RIGHT);
  tecla(SDLK_RETURN);
  assert(novidades170_pedido() == N170_PEDIU_SPOT);
  // Up: focus on the preview. Right/OK change the scene and do NOT close; left on the
  // first one goes to the last. Down returns focus to the buttons, on the primary.
  dados_apagar(MARCA);
  novidades170_abrir();
  tecla(SDLK_UP);
  assert(novidades170_foco_na_previa());
  c = novidades170_cena();
  tecla(SDLK_RIGHT);
  assert(novidades170_cena() == (c + 1) % novidades170_cenas());
  tecla(SDLK_RETURN);
  assert(novidades170_aberto());
  assert(novidades170_cena() == (c + 2) % novidades170_cenas());
  tecla(SDLK_LEFT); tecla(SDLK_LEFT); tecla(SDLK_LEFT);
  assert(novidades170_cena() == novidades170_cenas() - 1);
  tecla(SDLK_DOWN);
  assert(!novidades170_foco_na_previa());
  tecla(SDLK_RETURN);
  assert(novidades170_pedido() == N170_PEDIU_SPOT);
  // Back = "Agora nao", and records the mark.
  dados_apagar(MARCA);
  novidades170_abrir();
  tecla(SDLK_ESCAPE);
  assert(!novidades170_aberto());
  assert(novidades170_pedido() == N170_PEDIU_NADA);
  assert(existe(MARCA));
  // With the mark recorded, primeira_vez does not open.
  novidades170_primeira_vez();
  assert(!novidades170_aberto());
  puts("PASS: regras do cartao da 1.7");
}

static void quadro(float dt) {
  SDL_PumpEvents();
  txt_novo_quadro();
  tex_novo_quadro();
  tex_bombear(8);
  gfx_novo_quadro();
  novidades170_atualizar(dt, SDL_GetTicks());
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(0, 0, 1920, 1080);
  glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  novidades170_desenhar(SDL_GetTicks());
  glFinish();
}

static void gravar(const char *nome) {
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
  printf("captura: %s\n", nome);
}

// Opens the card on scene `c`, with its clock at `t` seconds, waits for art and
// text (still frames, real decode on the cache thread) and records. `andar`
// extra seconds run in frames of 1/60 s (to catch a pass).
static void captura(const char *saida, const char *sufixo, int c, float t, int previa, float andar) {
  char nome[800];
  int i, n = (int)(andar * 60.0f + 0.5f);
  novidades170_abrir();
  if (previa) tecla(SDLK_UP);
  novidades170_ir(c, t);
  for (i = 0; i < 160; i++) { quadro(0.0f); SDL_Delay(4); }
  for (i = 0; i < n; i++) quadro(1.0f / 60.0f);
  for (i = 0; i < 6; i++) { quadro(0.0f); SDL_Delay(2); }
  snprintf(nome, sizeof nome, "%s-%s.bmp", saida, sufixo);
  gravar(nome);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-novidades170");
  const char *so = getenv("N170_SO");   // "pt", "en"...: just one group of captures
  const char *dir = getenv("NUVIO_DADOS");
  SDL_Window *w;
  SDL_GLContext gl;
    char suf[64];
  if (!dir || !dir[0]) return 2;
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) return 2;
  novidades170_dir("deploy/app/art");

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  w = SDL_CreateWindow("novidades170-shot", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);
  glGenTextures(1, &fboTex);
  glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(96);
  gfx_tex_esquecer(0);
  gfx_icones_dir("deploy/app/art");
  badges_carregar("deploy/app/art");   // the format marks (the home does it in the app)

  regras();

  // EACH DESCRIPTION FITS ON ONE LINE, in the 30 languages. With two, the list still
  // gets arranged (medirLista), but it is cut with ellipses when height runs out: here
  // you can see which text needs shortening. It only warns; N170_ESTRITO=1 rejects.
  { int lg, i, largas = 0;
    for (lg = 0; lg < IDIOMA_N; lg++) {
      ajustesDeTeste(lg, 0, 2);
      for (i = 0; i < novidades170_itens(); i++) {
        int lim = 0;
        const char *nome = NULL;
        int w = novidades170_item_largura(i, &lim, &nome);
        if (w > lim) { printf("larga: idioma %d, %s: %d > %d\n", lg, nome, w, lim); largas++; }
      }
    }
    printf("descricoes em duas linhas: %d\n", largas);
    if (getenv("N170_ESTRITO")) assert(largas == 0); }

  // Fixed theme (2) in the captures; the one for reduced animations uses another highlight.
  // Each scene at a "full" instant and the moments that have tight text: the
  // pill with the episode, the modal, the focus on "Salvos ›", the panel, the return,
  // the premiere; the empty Spotlight, each letter and with focus on the list; the bar and
  // the carousel.
  assert(novidades170_cenas() == 3);
  { static const struct { const char *suf; int c; float t; } MOM[] = {
      { "0-relogio", 0, 0.3f }, { "0-vivo", 0, 1.6f }, { "0-tecla", 0, 2.55f },
      { "0-crescendo", 0, 3.0f }, { "0-modal", 0, 4.4f }, { "0-modal-salvos", 0, 6.2f },
      { "0-painel-nascendo", 0, 6.5f }, { "0-painel", 0, 8.0f }, { "0-recolhendo", 0, 9.5f },
      { "0-de-volta", 0, 10.2f }, { "0-estreia", 0, 12.0f },
      { "1-vazio", 1, 1.0f }, { "1-m", 1, 2.2f }, { "1-ma", 1, 3.2f }, { "1-mar", 1, 4.6f },
      { "1-lista", 1, 5.8f }, { "1-desce", 1, 7.5f },
      { "2-barra", 2, 2.75f }, { "2-passagem", 2, 4.65f }, { "2-carrossel", 2, 7.4f },
      { "2-andando", 2, 8.8f },
    };
    static const int LG[2] = { IDIOMA_PT, IDIOMA_EN };
    static const char *const NOME[2] = { "pt", "en" };
    int l, i;
    for (l = 0; l < 2; l++) {
      if (so && strcmp(so, NOME[l])) continue;
      ajustesDeTeste(LG[l], 0, 2);
      for (i = 0; i < (int)(sizeof MOM / sizeof *MOM); i++) {
        snprintf(suf, sizeof suf, "%s-%s", NOME[l], MOM[i].suf);
        captura(saida, suf, MOM[i].c, MOM[i].t, 0, 0.0f);
      }
    }
    if (!so || !strcmp(so, "pt")) {
      captura(saida, "pt-previa", 1, 4.6f, 1, 0.0f);
      // In the middle of the pass from scene 0 to 1.
      captura(saida, "pt-passagem", 0, 13.05f, 0, 0.45f);
    } }
  if (!so || !strcmp(so, "ru")) {
    ajustesDeTeste(IDIOMA_RU, 0, 2);
    captura(saida, "ru-0-modal", 0, 4.4f, 0, 0.0f);
    captura(saida, "ru-1-mar", 1, 4.6f, 0, 0.0f);
  }
  if (!so || !strcmp(so, "reduzido")) {
    ajustesDeTeste(IDIOMA_PT, 1, 5);
    captura(saida, "reduzido", 0, 0.0f, 0, 0.0f);
  }

  tex_encerrar();
  txt_encerrar();
  gfx_encerrar();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  IMG_Quit();
  SDL_Quit();
  puts("PASS: capturas da 1.7 gravadas.");
  return 0;
}
