// CAPTURE OF THE FONT SHEET with the "Sua escolha anterior" mark.
//
// It exists because two regressions in this repository were only seen by LOOKING: the radius of gfx_cor is a
// FRACTION OF THE HEIGHT (not pixels), and a white focus ring on a light pill is invisible. A new text mark seen
// at 3 m falls in the same category: does it fit on the line? Does it vanish under the highlight? Does it collide
// with the provider?
//
// NOT IN THE SUITE (tools/testa-tudo.sh skips *_shot.sh): it needs a GL window and a human eye. It does not call
// dados_iniciar: with no data folder, fontepref neither reads nor writes any file, and the capture does not touch
// the ~/.nuvio of whoever runs it.
#include "catalogo.h"
#include "nvtmp.h"
#include "streams.h"
#include "fontepref.h"
#include "badges.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "ajustes.h"
#include "selospacote.h"
#include "vidro_fundo.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fonte(Stream *s, const char *provedor, const char *rotulo,
                  const char *descricao, int altura, int mp4, int dv) {
  memset(s, 0, sizeof *s);
  snprintf(s->provedor, sizeof s->provedor, "%s", provedor);
  snprintf(s->rotulo, sizeof s->rotulo, "%s", rotulo);
  snprintf(s->descricao, sizeof s->descricao, "%s", descricao);
  snprintf(s->url, sizeof s->url, "https://exemplo.invalido/%s.mkv", provedor);
  s->altura = altura; s->mp4 = mp4; s->dolbyVision = dv;
  s->tamanhoMB = altura >= 2160 ? 11264 : 2048;
  // THE BADGE ROW IS THE SECOND ITEM THE CAPTURE HAS TO SHOW: in the app it is filled by stream_parse, which this
  // capture does not use. Without this line the base of the row comes out empty, and the regression "white badge on
  // a light row" stays invisible in exactly the tool that exists to see it.
  s->badges = badges_detectar(descricao);
}

static void captura(const char *nome, SDL_Window *win) {
  int i;
  for (i = 0; i < 60; i++) {
    SDL_PumpEvents();
    txt_novo_quadro();
    tex_novo_quadro();
    tex_bombear(6);
    stream_folha_atualizar(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    gfx_novo_quadro();
    // A FAKE ART behind the sheet: without it the glass (translucent body) and the edge gradient have nothing to let
    // through, and the capture does not prove whether the text sits over a background. Warm bands and a light block
    // crossing the edge of the sheet, the worst case for contrast.
    if (vidroFundoAtivo()) vidroFundoDesenhar();
    else {
    gfx_cor((GfxRect){ 0, 0, 1920, 1080 }, 0, .26f, .17f, .12f, 1);
    gfx_cor((GfxRect){ 0, 0, 1920, 360 }, 0, .55f, .36f, .22f, 1);
    gfx_cor((GfxRect){ 900, 420, 900, 260 }, 0, .82f, .78f, .70f, 1);
    }
    stream_folha_desenhar(SDL_GetTicks());
    if (i == 59) {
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

static void tecla(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  stream_folha_evento(&e);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-fontepref");
  char nome[600];
  SDL_Window *w;
  SDL_GLContext gl;
  Stream v[5];
  int i;

  // The focus capture uses the same Ocean accent as the sidebar album when NUVIO_DADOS comes from the wrapper; the
  // theme stays selectable in the environment.
  { const char *dir = getenv("NUVIO_DADOS");
    if (dir && *dir) {
      const char *temaEnv = getenv("NUVIO_SHOT_THEME");
      char caminho[700];
      FILE *f;
      int tema = temaEnv && *temaEnv ? atoi(temaEnv) : 2;
      if (tema < 0 || tema >= 12) tema = 2;
      snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
      f = fopen(caminho, "w"); assert(f);
      { const char *li = getenv("NUVIO_SHOT_IDIOMA");   // 2 = English
        fprintf(f, "idioma %d\nselected_theme %d\n", li && *li ? atoi(li) : 0, tema); }
      { const char *fu = getenv("NUVIO_SHOT_FONTE_UI");   // 3 = Montserrat
        if (fu && *fu) fprintf(f, "fonteInterface %d\n", atoi(fu)); }
      { const char *t = getenv("NUVIO_SHOT_TEXTO");
        if (t && *t == '1') fprintf(f, "fonteTextoLocal 1\n");
        // NUVIO_SHOT_LOGO=1: "Texto das fontes" (source text) > "Logo do titulo" (title logo).
        if (getenv("NUVIO_SHOT_LOGO")) fprintf(f, "fonteTextoLocal 2\n");
        // NUVIO_SHOT_SELOS=1: Selos coloridos ligado.
        if (getenv("NUVIO_SHOT_SELOS")) fprintf(f, "selosColoridosLocal 0\n"); }
      // Material: NUVIO_SHOT_VIDRO=0 desliga a Interface de vidro (folha solida).
      { const char *v = getenv("NUVIO_SHOT_VIDRO");
        fprintf(f, "vidroLocal %d\n", v && *v == '0' ? 1 : 0); }
      fclose(f);
      ajustes_dir(dir);
      ajustes_teste_vidro_env();   // NUVIO_SHOT_VIDRO_OPAC / _FOSCO
    } }

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  w = SDL_CreateWindow("Nuvio: folha de fontes", SDL_WINDOWPOS_CENTERED,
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
  vidroFundoPreparar();
  gfx_icones_dir("deploy/app/art");
  badges_carregar("deploy/app/art");   // whoever does this in the app is home.c
  // NUVIO_SHOT_PACOTE=<json>: a Nuvio badge pack (3 accepted forms) becomes the active pack, as after
  // "Adicionar pacote de selos". Sample: tests/selospacote_amostra.json (local images + text-only filters).
  { const char *pc = getenv("NUVIO_SHOT_PACOTE");
    if (pc && *pc) {
      FILE *f = fopen(pc, "rb");
      char *buf; long n;
      assert(f);
      fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
      buf = malloc((size_t)n + 1); assert(buf);
      assert(fread(buf, 1, (size_t)n, f) == (size_t)n);
      buf[n] = 0; fclose(f);
      assert(selospacote_adicionar(buf, "https://pacote.exemplo.invalido/amostra.json") == SELOS_OK);
      free(buf);
    } }

  // THE SET OF A REAL SHEET: five sources as the owner's AIOStreams sent them for Silo S02E05 on 02/10: `name` the
  // same in all of them, `description` in lines (size | rate, group, languages, file). The same set serves both
  // modes of "Ajustes > Texto das fontes" (Source text settings): in "Do Nuvio" it exercises tituloDa (origin ·
  // highlight) over real text; in "Do addon" (NUVIO_SHOT_TEXTO=1) it shows the text as it arrived, ⚡ and ⚑ included.
#define AIO "AIOStreams | ElfHosted"
#define NOME "\xe2\x9a\xa1\xef\xb8\x8e  Silo S02 E05 "
  fonte(&v[0], AIO, NOME,
        "11.1 GB  |   30.1 Mbps  |\nSGF   \n\xe2\x9a\x91 English | Spanish | German | Italian | French | Portuguese\n"
        "Silo.S02E05.Eng.Fre.Ger.Ita.Por.Spa.2160p.WEBMux.DV.HDR.HEVC.Atmos-SGF.mkv", 2160, 0, 1);
  fonte(&v[1], AIO, NOME, "10.2 GB  |   27.8 Mbps  |\nSilo.S02E05.2160p.DV.HDR.mkv", 2160, 0, 1);
  fonte(&v[2], AIO, NOME, "4.1 GB  |   11.2 Mbps  |\nSilo.2024.S02E05.WEB-DL.1080p.HDREZKA.STUDIO.mkv", 1080, 0, 0);
  fonte(&v[3], AIO, NOME, "413 MB  |   1.12 Mbps  |\nELiTE\nSilo.S02E05.1080p.x265-ELiTE.mkv", 1080, 0, 0);
  fonte(&v[4], AIO, NOME, "1.2 GB  |   3.27 Mbps  |\nSilo S02E05.mp4", 720, 1, 0);
  // The target and the name make up each row's title: "Silo Temporada 2 Episodio 5".
  stream_definir_alvo("tt14688458:2:5");
  stream_definir_lista(v, 5);
  stream_folha_nome("Silo");
  // The logo of the first title in the sample catalog (deploy/app/art/logo).
  if (getenv("NUVIO_SHOT_LOGO") && cat_carregar("deploy/app/art")) stream_folha_item(0);
  stream_folha_contexto("T2:E5 · Silo");

  // THE DUBBED AND THE REMEMBERED (index 3), and the one that is PLAYING is the 4K (index 0): it is the case worth
  // looking at, because both marks appear in the same column on different rows.
  stream_definir_atual(0);
  stream_preferir(3);
  stream_folha_abrir();
  // stream_folha_abrir puts focus on the one that is playing; going down to the remembered one also shows how the
  // mark behaves UNDER the highlight.
  tecla(SDLK_DOWN);   // from the button group to the list
  snprintf(nome, sizeof nome, "%s-folha.bmp", saida);
  captura(nome, w);

  // THE REMEMBERED (index 3) UNDER THE HIGHLIGHT. It is the only combination that proves both things at once: the
  // mark and the badge row over the LIGHT surface. Without this capture only row 1 (badges without mark) and row 4
  // (no mark) remain, and that is how "light pill over light row" slipped through.
  for (i = 0; i < 2; i++) tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-folha-marca.bmp", saida);
  captura(nome, w);

  tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-folha-foco.bmp", saida);
  captura(nome, w);

  tex_encerrar();
  txt_encerrar();
  gfx_encerrar();
  SDL_GL_DeleteContext(gl);
  SDL_DestroyWindow(w);
  SDL_Quit();
  puts("PASS: capturas da folha de fontes gravadas.");
  return 0;
}
