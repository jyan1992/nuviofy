// Capture of the news card for 1.6.0 WITHOUT a visible window: GL window hidden, drawing into an FBO, frame read by glReadPixels, like tests/novidades148_shot.c. Before the captures, it checks the card's rules per key event. Then it records the seven scenes in Portuguese, and some in English, Japanese, Russian and German (the CJK fallback font, Cyrillic and the longest list), with focus on the preview, in the middle of a transition and with reduced animations.
#include "novidades160.h"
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
  novidades160_evento(&e);
}

static int existe(const char *arq) {
  char *s = dados_ler(arq);
  int ok = s != NULL;
  free(s);
  return ok;
}

#define MARCA "novidades-160-ui.txt"

static void regras(void) {
  int c;
  // OK com o foco inicial = Escolher o layout.
  dados_apagar(MARCA);
  novidades160_abrir();
  assert(!novidades160_foco_na_previa());
  tecla(SDLK_RETURN);
  assert(!novidades160_aberto());
  assert(novidades160_pedido() == N160_PEDIU_LAYOUT);
  assert(novidades160_pedido() == N160_PEDIU_NADA);   // consumido
  assert(existe(MARCA));
  // Esquerda + OK = Experimentar o vidro.
  dados_apagar(MARCA);
  novidades160_abrir();
  tecla(SDLK_LEFT);
  tecla(SDLK_RETURN);
  assert(novidades160_pedido() == N160_PEDIU_VIDRO);
  // Three lefts (the last one stops at the edge) + OK = "Agora nao", and records the mark.
  dados_apagar(MARCA);
  novidades160_abrir();
  tecla(SDLK_LEFT); tecla(SDLK_LEFT); tecla(SDLK_LEFT);
  tecla(SDLK_RETURN);
  assert(novidades160_pedido() == N160_PEDIU_NADA);
  assert(existe(MARCA));
  // Up: focus on the preview. Right/OK change the scene and do NOT close; left on the first lap goes to the last one. Down returns focus to the buttons, on the primary one.
  dados_apagar(MARCA);
  novidades160_abrir();
  tecla(SDLK_UP);
  assert(novidades160_foco_na_previa());
  c = novidades160_cena();
  tecla(SDLK_RIGHT);
  assert(novidades160_cena() == (c + 1) % novidades160_cenas());
  tecla(SDLK_RETURN);
  assert(novidades160_aberto());
  assert(novidades160_cena() == (c + 2) % novidades160_cenas());
  tecla(SDLK_LEFT); tecla(SDLK_LEFT); tecla(SDLK_LEFT);
  assert(novidades160_cena() == novidades160_cenas() - 1);
  tecla(SDLK_DOWN);
  assert(!novidades160_foco_na_previa());
  tecla(SDLK_RETURN);
  assert(novidades160_pedido() == N160_PEDIU_LAYOUT);
  // Back = "Agora nao", and records the mark.
  dados_apagar(MARCA);
  novidades160_abrir();
  tecla(SDLK_ESCAPE);
  assert(!novidades160_aberto());
  assert(novidades160_pedido() == N160_PEDIU_NADA);
  assert(existe(MARCA));
  // With the mark recorded, primeira_vez does not open.
  novidades160_primeira_vez();
  assert(!novidades160_aberto());
  // Both shortcuts land on Ajustes, ON THE LINE, once only.
  ajustes_abrir_no_layout();
  ajustes_iniciar();
  assert(!ajustes_foco_no_indice());
  assert(ajustes_opcao_em_foco() > 0);
  { int lay = ajustes_opcao_em_foco();
    ajustes_iniciar();
    assert(ajustes_foco_no_indice());
    ajustes_abrir_no_vidro();
    ajustes_iniciar();
    assert(!ajustes_foco_no_indice());
    assert(ajustes_opcao_em_foco() > 0 && ajustes_opcao_em_foco() != lay); }
  puts("PASS: regras do cartao da 1.6.0");
}

static void quadro(float dt) {
  SDL_PumpEvents();
  txt_novo_quadro();
  tex_novo_quadro();
  tex_bombear(8);
  gfx_novo_quadro();
  novidades160_atualizar(dt, SDL_GetTicks());
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(0, 0, 1920, 1080);
  glClearColor(0.051f, 0.051f, 0.051f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  novidades160_desenhar(SDL_GetTicks());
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

// Opens the card at scene `c`, with its clock at `t` seconds, waits for art and text (still frames, real decode on the cache thread) and records. `andar` extra seconds run in 1/60 s frames (to catch a transition).
static void captura(const char *saida, const char *sufixo, int c, float t, int previa, float andar) {
  char nome[800];
  int i, n = (int)(andar * 60.0f + 0.5f);
  novidades160_abrir();
  if (previa) tecla(SDLK_UP);
  novidades160_ir(c, t);
  for (i = 0; i < 160; i++) { quadro(0.0f); SDL_Delay(4); }
  for (i = 0; i < n; i++) quadro(1.0f / 60.0f);
  for (i = 0; i < 6; i++) { quadro(0.0f); SDL_Delay(2); }
  snprintf(nome, sizeof nome, "%s-%s.bmp", saida, sufixo);
  gravar(nome);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-novidades160");
  const char *so = getenv("N160_SO");   // "pt", "en"...: only one group of captures
  const char *dir = getenv("NUVIO_DADOS");
  SDL_Window *w;
  SDL_GLContext gl;
  static const float TEMPO[7] = { 3.4f, 1.2f, 3.6f, 3.2f, 5.6f, 2.2f, 2.4f };
  char suf[64];
  int c;
  if (!dir || !dir[0]) return 2;
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) return 2;
  novidades160_dir("deploy/app/art");

  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  w = SDL_CreateWindow("novidades160-shot", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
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
  badges_carregar("deploy/app/art");   // the format marks (the home does this in the app)

  regras();

  // EACH DESCRIPTION FITS ON ONE LINE, in the 30 languages. With two, the list still gets arranged (medirLista), but it is cut with an ellipsis when the height runs short: here you see which text needs shortening. It only warns; N160_ESTRITO=1 rejects.
  { int lg, i, largas = 0;
    for (lg = 0; lg < IDIOMA_N; lg++) {
      ajustesDeTeste(lg, 0, 2);
      for (i = 0; i < novidades160_itens(); i++) {
        int lim = 0;
        const char *nome = NULL;
        int w = novidades160_item_largura(i, &lim, &nome);
        if (w > lim) { printf("larga: idioma %d, %s: %d > %d\n", lg, nome, w, lim); largas++; }
      }
    }
    printf("descricoes em duas linhas: %d\n", largas);
    if (getenv("N160_ESTRITO")) assert(largas == 0); }

  // Tema fixo (2) nas capturas; o de animacoes reduzidas usa outro realce.
  assert(novidades160_cenas() == 7);
  if (!so || !strcmp(so, "pt")) {
    ajustesDeTeste(IDIOMA_PT, 0, 2);
    for (c = 0; c < novidades160_cenas(); c++) {
      snprintf(suf, sizeof suf, "pt-%d", c);
      captura(saida, suf, c, TEMPO[c], 0, 0.0f);
    }
    captura(saida, "pt-1-dinamica", 1, 5.4f, 0, 0.0f);
    captura(saida, "pt-previa", 1, 4.0f, 1, 0.0f);
    // In the middle of the transition from scene 2 to 3 (2.8 s after 5.6 s = 5.8 s).
    captura(saida, "pt-passagem", 2, 7.4f, 0, 0.45f);
  }
  if (!so || !strcmp(so, "en")) {
    ajustesDeTeste(IDIOMA_EN, 0, 2);
    captura(saida, "en-0", 0, TEMPO[0], 0, 0.0f);
    captura(saida, "en-3", 3, TEMPO[3], 0, 0.0f);
  }
  if (!so || !strcmp(so, "ja")) {
    ajustesDeTeste(IDIOMA_JA, 0, 2);
    captura(saida, "ja-2", 2, 3.4f, 0, 0.0f);   // na saudacao em japones
    captura(saida, "ja-5", 5, TEMPO[5], 0, 0.0f);
  }
  if (!so || !strcmp(so, "ru")) {
    ajustesDeTeste(IDIOMA_RU, 0, 2);
    captura(saida, "ru-4", 4, TEMPO[4], 0, 0.0f);
  }
  if (!so || !strcmp(so, "de")) {
    ajustesDeTeste(IDIOMA_DE, 0, 2);
    captura(saida, "de-6", 6, TEMPO[6], 0, 0.0f);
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
  puts("PASS: capturas da 1.6.0 gravadas.");
  return 0;
}
