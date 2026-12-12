// CAPTURES OF THE PROFILE AND STATS SCREEN, without network and without a Trakt account.
//
// It exists for the same reason as tests/perfilsel_visual.c: TV interface is not reviewed by reading code. The screen is looked at from 3 m, and
// text collisions, gray on gray and focus that cannot be found are invisible when reading the source - that is how the top notice ended up drawn
// TWICE and how the streak numeral went over its caption.
//
// The snapshot is a FAKE PerfilDados, with the shape that trakt.c really produces: `parcial` on, `aviso` filled in (the two together were the case
// where the notice appeared in duplicate), name + user + period, a full month of irregular activity and four highlights with art from the PACKAGE -
// no network URL, no personal data.
//
// WHERE IT WRITES. This test does NOT write app data, but it calls dados_iniciar() as the app does, and so it refuses to run if dados_dir() is not
// the disposable folder that tests/perfil_shot.sh exports. The repo rule: never ~/.nuvio.
//
//   bash tests/perfil_shot.sh [prefixo]
#include "perfil.h"
#include "nvtmp.h"
#include "ajustes.h"
#include "rail_shot.h"
#include "dados.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "socialvis.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *win;

static void tecla(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  perfil_evento(&e);
}

// 90 frames: enough for the entry spring to settle (NV_MOLA_TELA), for the focus one to finish the measured 120 ms, and for the art decode to reach the GPU.
static void captura(const char *nome) {
  int i;
  rail_shot_aplicar();
  for (i = 0; i < 90; i++) {
    SDL_PumpEvents();
    txt_novo_quadro(); tex_novo_quadro(); tex_bombear(6); gfx_novo_quadro();
    perfil_atualizar(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.051f, 0.051f, 0.051f, 1.0f); glClear(GL_COLOR_BUFFER_BIT);
    perfil_desenhar(SDL_GetTicks());
    rail_shot_desenhar(MENU_PERFIL);
    if (i == 89) {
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
      SDL_FreeSurface(s); free(pix);
    }
    SDL_GL_SwapWindow(win); SDL_Delay(2);
  }
  printf("  %s  (preenchimento %.2f telas, %d desenhos)\n",
         nome, gfx_fill, gfx_n_rect);
}

// The REAL SHAPE of the trakt.c snapshot: a 30-day month starting on a Tuesday (primeiroDiaSemana = 2), irregular activity with a peak, a streak in
// progress and the clipping notices that the producer always turns on.
static void montar(PerfilDados *d) {
  static const unsigned short ATIV[30] = {
    0,2,0,1,0,0,3, 1,0,0,0,4,1,0, 0,1,1,0,7,2,0, 0,0,1,2,3,1, 2,1,1
  };
  static const char *TIT[4] = {
    "Pluribus", "A Casa do Dragão", "Duna: Parte Dois",
    "Uma Série de Eventos Muito Longos com Nome Enorme"
  };
  static const char *DET[4] = { "T1E6", "T2E4", "Filme", "T3E11" };
  static const char *GEN[4] = { "Drama", "Ficção científica", "Ação", "Comédia" };
  static const int GQ[4] = { 34, 21, 17, 9 };
  int i;
  memset(d, 0, sizeof *d);
  snprintf(d->nome, sizeof d->nome, "Henrique Rocha");
  snprintf(d->usuario, sizeof d->usuario, "iqui27");
  snprintf(d->periodo, sizeof d->periodo, "SETEMBRO 2026");
  d->minutos = 2384; d->plays = 41; d->filmes = 6; d->episodios = 35;
  d->nDias = 30; d->primeiroDiaSemana = 2;
  for (i = 0; i < 30; i++) {
    d->atividade[i] = ATIV[i];
    if (ATIV[i]) d->diasAtivosMes++;
  }
  d->streakAtual = 3;
  d->nGeneros = PERFIL_MAX_GENEROS;
  for (i = 0; i < d->nGeneros; i++) {
    snprintf(d->generos[i].nome, sizeof d->generos[i].nome, "%s", GEN[i]);
    d->generos[i].quantidade = GQ[i];
  }
  d->nDestaques = PERFIL_MAX_DESTAQUES;
  for (i = 0; i < d->nDestaques; i++) {
    PerfilDestaque *p = &d->destaques[i];
    snprintf(p->id, sizeof p->id, "tt000000%d", i);
    snprintf(p->titulo, sizeof p->titulo, "%s", TIT[i % 4]);
    snprintf(p->detalhe, sizeof p->detalhe, "%s", DET[i % 4]);
    snprintf(p->backdrop, sizeof p->backdrop, "deploy/app/art/0%d.jpg", i);
    p->plays = 9 - i * 2; p->minutos = 480 - i * 90;
  }
  // The two that trakt.c always turns on, and which made the notice come out duplicated.
  d->parcial = 1;
  snprintf(d->aviso, sizeof d->aviso,
           "Recorte das 100 reproduções mais recentes do mês. Durações informadas pelo Trakt.");
}

int main(int argc, char **argv) {
  const char *prefixo = argc > 1 ? argv[1] : nvt("/nuvio-perfil");
  char nome[600];
  PerfilDados d;
  SDL_GLContext gl;
  int i;

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  win = SDL_CreateWindow("Nuvio: revisão do Perfil e Stats",
                         SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(win);
  gl = SDL_GL_CreateContext(win); assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(64);
  gfx_icones_dir("deploy/app/art");

  // FOLDER GUARD. The argument to dados_iniciar is the ART folder, not a detour for the data: the detour is the NUVIO_DADOS variable. Without this check
  // a graphic test writes to ~/.nuvio, the REAL data of whoever runs it.
  dados_iniciar(NULL);
  { const char *dir = dados_dir();
    const char *tmp = getenv("NUVIO_TESTE_DIR");
    if (!tmp || !*tmp || !dir || strcmp(dir, tmp)) {
      fprintf(stderr,
              "perfil_shot: recusando rodar fora de uma pasta descartável.\n"
              "  dados_dir()=%s   NUVIO_TESTE_DIR=%s\n"
              "  Rode por tests/perfil_shot.sh, que exporta NUVIO_DADOS.\n",
              dir && *dir ? dir : "(nenhuma)", tmp ? tmp : "(vazia)");
      return 1;
    } }

  // LANGUAGE AND THEME COMING FROM DISK, through the real path (ajustes_dir reads ajustes.txt from the data folder). Two reasons:
  //   - "idioma 0" puts the interface in Portuguese; the factory default is ENGLISH (ajustes.c:620), and whoever reviews this screen reads Portuguese;
  //   - "selected_theme 2" is the OCEANO accent. The focus ring has to come out BLUE: it was hardcoded to white on this screen (the old anel() used
  //     0.96/0.96/0.98), so the theme did nothing here. Blue next to the violet cells also shows that the THEME's accent and the violet of the DATA
  //     are two roles, not the same color.
  { char caminho[700]; FILE *f;
    snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dados_dir());
    f = fopen(caminho, "w");
    assert(f);
    fprintf(f, "idioma 0\nselected_theme 2\n");
    // NUVIO_SHOT_VIDRO=1: Interface de vidro ligada (V_LIGA: 0 = Ligado).
    // NUVIO_SHOT_VIDRO=0: o material solido (vidroLocal 1).
    if (getenv("NUVIO_SHOT_VIDRO"))
      fprintf(f, "vidroLocal %d\n", *getenv("NUVIO_SHOT_VIDRO") == '0' ? 1 : 0);
    fclose(f);
    // The ONE-TIME 2.0 MIGRATION (ajustes.c) turns the glass off on the first read; with NUVIO_SHOT_VIDRO requested, it already counts as done.
    if (getenv("NUVIO_SHOT_VIDRO")) {
      snprintf(caminho, sizeof caminho, "%s/aparencia-20.txt", dados_dir());
      f = fopen(caminho, "w");
      assert(f);
      fputs("1\n", f);
      fclose(f);
    }
    ajustes_dir(dados_dir()); }

  montar(&d);
  // THE FRIENDS CARD reads socialvis. With -DNV_SOCIALVIS_DEMO (perfil_shot.sh) the example friends from socialvis.c come in - three, one watching now -,
  // which is the mockup's case; without the flag the card comes out in the no-friends state.
#ifdef NV_SOCIALVIS_DEMO
  socialvis_demo(4);
#endif

  // 1. LOADING: the skeleton has to fall in the same boxes as the real content. Compare this capture with the next one - nothing may jump into place.
  perfil_iniciar(); perfil_abrir(); perfil_definir_carregando(1);
  snprintf(nome, sizeof nome, "%s-carregando.bmp", prefixo);
  captura(nome);

  // 2. PRONTO, foco no calendario (a primeira parada).
  perfil_definir_dados(&d);
  snprintf(nome, sizeof nome, "%s-calendario.bmp", prefixo);
  captura(nome);

  // 3. Walking through the calendar: one week down and three days to the right, so the ring lands on a lit day in the middle of the grid.
  tecla(SDLK_DOWN); tecla(SDLK_DOWN);
  for (i = 0; i < 4; i++) tecla(SDLK_RIGHT);
  snprintf(nome, sizeof nome, "%s-dia.bmp", prefixo);
  captura(nome);

  // 4. The second stop: right until the end of the month moves on to the highlights. The day in focus is the 19th (index 18): 11 arrows to day 30 and the
  // 12th goes to the highlights. (With the third stop, more arrows would carry on to the Friends card.)
  for (i = 0; i < 12; i++) tecla(SDLK_RIGHT);
  tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-destaques.bmp", prefixo);
  captura(nome);

  // 4b. THE THIRD STOP (2.0): right at the end of the highlights goes to the Friends card, which becomes a light surface with the ring on the first face.
  tecla(SDLK_RIGHT);
  snprintf(nome, sizeof nome, "%s-amigos.bmp", prefixo);
  captura(nome);

#ifdef NV_SOCIALVIS_DEMO
  // 4c. THE DUEL with Pedro (the example friend with a server profile). The example comparison EXISTS ONLY HERE, in the capture: the app's comes from
  // recomenda_amigo and never from a fixed number.
  { SvPerfil pp;
    int k = socialvis_amigo_indice("nuvio:pedro");
    assert(k >= 0 && socialvis_perfil("nuvio:pedro", &pp));
    pp.estado = SV_PERFIL_OK; pp.compartilha = 1;
    pp.cmp[SV_CMP_MATCH].estado = SV_CMPE_OK; pp.cmp[SV_CMP_MATCH].pct = 82;
    pp.cmp[SV_CMP_MATCH].iguais = 14; pp.cmp[SV_CMP_MATCH].total = 17;
    pp.cmp[SV_CMP_COMUM].estado = SV_CMPE_OK;
    pp.cmp[SV_CMP_COMUM].filmes = 9; pp.cmp[SV_CMP_COMUM].series = 5;
    socialvis_definir_perfil_extra("nuvio:pedro", &pp);
    for (i = 0; i < k; i++) tecla(SDLK_RIGHT);
    snprintf(nome, sizeof nome, "%s-amigos-pedro.bmp", prefixo);
    captura(nome); }
  tecla(SDLK_RETURN);
  snprintf(nome, sizeof nome, "%s-duelo.bmp", prefixo);
  captura(nome);
  tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-duelo-cartazes.bmp", prefixo);
  captura(nome);
  // A friend WITHOUT a server profile: their numbers are "none", with the reason.
  tecla(SDLK_UP); tecla(SDLK_LEFT);
  snprintf(nome, sizeof nome, "%s-duelo-sem-dado.bmp", prefixo);
  captura(nome);
  // Voltar leaves the duel for the summary, and not the screen.
  { SDL_Event e = { 0 };
    e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_ESCAPE;
    perfil_evento(&e);
    assert(perfil_aberto()); }
#endif

  // 5. NO IDENTITY AND NO GENRE: the Trakt case that only returns history. The numbers band must not collapse or shift the sections below.
  { PerfilDados m = d;
    m.nome[0] = m.usuario[0] = m.avatar[0] = 0;
    m.nGeneros = 0; m.minutos = 0; m.streakCompleto = 1;
    perfil_definir_dados(&m); }
  snprintf(nome, sizeof nome, "%s-sem-identidade.bmp", prefixo);
  captura(nome);

  // 6. ESTADO VAZIO: sem snapshot, OK pede nova tentativa.
  perfil_definir_dados(NULL);
  perfil_definir_estado(PERFIL_ESTADO_DESCONECTADO, NULL);
  snprintf(nome, sizeof nome, "%s-vazio.bmp", prefixo);
  captura(nome);

  tex_encerrar(); txt_encerrar(); gfx_encerrar();
  SDL_GL_DeleteContext(gl); SDL_DestroyWindow(win); SDL_Quit();
  puts("PASS: capturas do Perfil e Stats gravadas.");
  return 0;
}
