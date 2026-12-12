// THE DOLBY VISION SCREEN IN MKV inside the real player (dvtela.h), with the simulated pipeline
// (video_simular). Needs a GL window; outside the suite, like every *_shot.
//
//   bash tests/dvtela_shot.sh /tmp/nv-dvtela/dv
//
// Proves, with the whole player (player.c, plrilha.c, pausao.c):
//   1. the screen enters on Play from a candidate source and the TV's player stays MUTE;
//   2. there is NO "Abrindo fonte" card underneath (the second island of the report);
//   3. the preroll of the path (loadCompleted without playing) does NOT raise the pause panel, with the
//      screen and WITHOUT it (the "comeca pausado" defect);
//   4. the screen only leaves with DV confirmed + playing, and the mute is returned;
//   5. the refusal leaves with the one-line note on the island;
//   6. "Assistir agora em HDR10" calls video_dv_recusar; Voltar leaves the player.
// And it saves a 1920x1080 capture of each step.
#include "catalogo.h"
#include "nvtmp.h"
#include "player.h"
#include "pausao.h"
#include "plrilha.h"
#include "dvtela.h"
#include "ajustes.h"
#include "faixas.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "episodios.h"
#include "streams.h"
#include "video.h"
#include "idioma.h"
#include "artehero.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static GLuint fbo, fboTex;
static const int LW = 1920, LH = 1080;
static const char *saida;
static Uint32 relogio = 100000;
static VideoSimulacao V;

static void salvar(const char *passo) {
  char nome[700];
  SDL_Surface *s = SDL_CreateRGBSurface(0, LW, LH, 24, 0xff, 0xff00, 0xff0000, 0);
  int y; unsigned char *p, *t;
  glFinish(); glBindFramebuffer(GL_FRAMEBUFFER, fbo); glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, LW, LH, GL_RGB, GL_UNSIGNED_BYTE, s->pixels);
  p = s->pixels; t = malloc((size_t)s->pitch);
  for (y = 0; y < LH / 2; y++) {
    memcpy(t, p + y * s->pitch, (size_t)s->pitch);
    memcpy(p + y * s->pitch, p + (LH - 1 - y) * s->pitch, (size_t)s->pitch);
    memcpy(p + (LH - 1 - y) * s->pitch, t, (size_t)s->pitch);
  }
  free(t);
  snprintf(nome, sizeof nome, "%s-%s.bmp", saida, passo);
  assert(SDL_SaveBMP(s, nome) == 0);
  SDL_FreeSurface(s);
  printf("captura: %s\n", nome);
}

// BANDS IN THE BACKGROUND (owner, C9 OLED, 08/10: "o gradiente do background ta daquele jeito"). Measures the
// band ABOVE the card (y 24..156, the blurred art with the veil, no text at all): the longest horizontal run
// with the SAME pixel and how many distinct luminance levels there are. A dark gradient quantized to 8 bits
// without noise becomes wide plateaus (which the OLED shows as a contour); with the half-step of noise from
// nv_dither the plateaus disappear.
static void medirFaixas(int *maiorPatamar, int *niveis) {
  static unsigned char px[1920 * 3];
  static char visto[256];
  int y, x, maior = 0, n = 0;
  memset(visto, 0, sizeof visto);
  glFinish(); glBindFramebuffer(GL_FRAMEBUFFER, fbo); glPixelStorei(GL_PACK_ALIGNMENT, 1);
  for (y = 24; y < 156; y += 4) {
    int run = 1;
    glReadPixels(0, LH - 1 - y, LW, 1, GL_RGB, GL_UNSIGNED_BYTE, px);
    for (x = 0; x < LW; x++) {
      unsigned char *c = px + x * 3;
      int l = (c[0] * 54 + c[1] * 183 + c[2] * 19) >> 8;
      if (!visto[l]) { visto[l] = 1; n++; }
      if (x && !memcmp(c, c - 3, 3)) { if (++run > maior) maior = run; } else run = 1;
    }
  }
  *maiorPatamar = maior; *niveis = n;
}

// One frame of the app in app.c's order: player, the player's island and the DV screen on top of everything.
// The background is light on purpose: whatever the screen does not cover shows.
static void quadros(int n) {
  int i;
  for (i = 0; i < n; i++) {
    relogio += 16;
    SDL_PumpEvents(); txt_novo_quadro(); tex_novo_quadro(); tex_bombear(6);
    video_simular(&V);
    player_atualizar(1.f / 60, relogio);
    episodios_atualizar(1.f / 60);
    stream_folha_atualizar(1.f / 60, relogio); faixas_atualizar(1.f / 60, relogio);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, LW, LH);
    glClearColor(.62f, .66f, .74f, 1); glClear(GL_COLOR_BUFFER_BIT);
    player_desenhar(relogio);
    plrilha_desenhar(relogio);
    dvtela_desenhar(relogio);
  }
}
// THE BACKGROUND READY BEFORE MEASURING. dvtelaui.c (background) only draws the art when tex_obter_larg has
// already decoded the JPEG (asynchronous queue, tex_bombear) AND gfx_desfocado has already generated the 96x54
// copy (at most NV_DESF_POR_QUADRO per frame); before that the background is the flat gfx_cor, one whole line of
// the same pixel: the "longest plateau of 1920 px" that showed up now and then. Here it waits for both (same key:
// the copy stays cached for the draw) and for a few more frames so the spring settles.
static int esperarFundo(void) {
  const char *u = artehero_url(cat_item(0));
  int i;
  for (i = 0; i < 1200; i++) {
    GLuint t = u && u[0] ? tex_obter_larg(u, 480) : 0;
    if (t && gfx_desfocado(t, u)) { quadros(8); return i; }
    quadros(1);
  }
  return -1;
}

// Clock seconds without drawing each frame (the pause panel waits 5 s).
static void segundos(int s) { int i; for (i = 0; i < s * 4; i++) { relogio += 234; quadros(1); } }

static void tecla(SDL_Keycode k) {
  SDL_Event ev;
  memset(&ev, 0, sizeof ev);
  ev.type = SDL_KEYDOWN; ev.key.keysym.sym = k;
  player_evento(&ev);
}

static void abrirFonte(void) {
  if (player_aberto()) player_encerrar();
  memset(&V, 0, sizeof V);
  V.aceita = 1; V.dvCandidato = 1; V.duracao = 7980.0;
  video_simular(&V);
  player_abrir(0, NULL);
  quadros(4);
  // No ".mkv" in the name: the mkvass pre-fetch would go to the network.
  player_definir_fonte("https://fonte.invalid/arquivo?id=1");
}

int main(int argc, char **argv) {
  saida = argc > 1 ? argv[1] : nvt("/nv-dvtela/dv");
  SDL_SetHint("SDL_MAC_BACKGROUND_APP", "1");
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  SDL_Window *w = SDL_CreateWindow("Nuvio: dvtela", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN); assert(w);
  SDL_GLContext gl = SDL_GL_CreateContext(w); assert(gl); SDL_GL_SetSwapInterval(0);
  glGenTextures(1, &fboTex); glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, LW, LH, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glViewport(0, 0, LW, LH); gfx_tamanho_alvo(LW, LH); assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1)); tex_iniciar(64);
  gfx_icones_dir("deploy/app/art");
  { char caminho[700]; FILE *f;
    const char *en = getenv("NUVIO_SHOT_EN");
    snprintf(caminho, sizeof caminho, "%s/ajustes.txt", getenv("NUVIO_DADOS"));
    f = fopen(caminho, "w"); assert(f);
    fprintf(f, "idioma %d\nselected_theme 2\ntelaAberturaLocal %d\n", en && *en == '1',
            getenv("NUVIO_SHOT_DETALHADA") != NULL);
    fclose(f);
    ajustes_dir(getenv("NUVIO_DADOS")); }
  ajustes_iniciar();
  // #205: the Cinema face is the normal opening; the band measurement is that of the blurred gradient (the sharp
  // art has flat bands of its own).
  assert(ajustes_shot_valor("aberturaFundoLocal", 2));
  if (getenv("NUVIO_SHOT_VIDRO")) ajustes_definir_vidro(1);
  { CatItem c; memset(&c, 0, sizeof c);
    snprintf(c.tipo, sizeof c.tipo, "movie");
    snprintf(c.titulo, sizeof c.titulo, "A Noite dos Espelhos");
    snprintf(c.backdrop, sizeof c.backdrop, "deploy/app/art/19.jpg");
    snprintf(c.meta, sizeof c.meta, "2024 · 2h 13min · Suspense");
    snprintf(c.sinopse, sizeof c.sinopse, "Uma restauradora herda um casarao cheio de espelhos.");
    cat_definir(&c, 1); }

  // NUVIO_DVTELA_SO_PAUSA=1: only step 10 (the "comeca pausado" defect, independent of the screen), to prove the
  // before and after of it alone.
  if (getenv("NUVIO_DVTELA_SO_PAUSA")) goto soPausa;

  // ---- 1. Play numa fonte candidata: a tela desde o primeiro quadro --------
  abrirFonte();
  quadros(40);
  assert(dvtela_ativa());
  assert(video_simulado_dv_tela() == 1);            // the player's HDR10 stays mute
  assert(plrilha_corpo_alfa() < 0.01f);             // sem "Abrindo fonte" por baixo
  { int q = esperarFundo();
    printf("fundo pronto depois de %d quadros a mais\n", q);
    assert(q >= 0); }
  // #205: the setting decides the screen's face (Cinema by default; Detailed = the usual one).
  assert(dvtela_variante() == (getenv("NUVIO_SHOT_DETALHADA") ? DVT_VAR_DETALHADA : DVT_VAR_CINEMA));
  salvar("1-lendo");
  { int patamar, niveis;
    medirFaixas(&patamar, &niveis);
    printf("faixas do fundo: maior patamar %d px, %d niveis de luminancia\n", patamar, niveis);
    // Without noise the plateau goes past 100 px; with dither it stays at a few px.
    assert(patamar <= 24); }

  // ---- 2. o cabecalho chegou: perfil 8 e a troca do TrueHD -----------------
  V.pronto = 1; V.tocando = 1;                      // o HDR10 tocando, coberto e mudo
  V.dvFase.sondado = 1; V.dvFase.perfil = 8;
  V.dvFase.audioTrocado = 1;
  snprintf(V.dvFase.audioDe, sizeof V.dvFase.audioDe, "A_TRUEHD");
  snprintf(V.dvFase.audioPara, sizeof V.dvFase.audioPara, "A_EAC3");
  quadros(50);
  assert(dvtela_ativa() && dvtela_estado()->passo == DVT_PASSO_AUDIO);
  assert(!pausao_visivel() && plrilha_corpo_alfa() < 0.01f);
  salvar("2-achou");

  // ---- 3. o nosso demux abrindo (a parte lenta) ----------------------------
  V.pronto = 0; V.tocando = 0;                      // o player da TV saiu
  V.dvFase.caminho = 1;
  quadros(50);
  assert(dvtela_ativa() && dvtela_estado()->passo == DVT_PASSO_ABRIR);
  assert(plrilha_corpo_alfa() < 0.01f);             // the SECOND island of the report
  salvar("3-abrindo");

  // ---- 4. loaded, without playing: preroll, not pause -----------------------
  V.dvFase.fonteAberta = 1; V.dvFase.carregado = 1;
  V.pronto = 1; V.iniciando = 1;
  segundos(8);
  assert(dvtela_ativa() && dvtela_estado()->passo == DVT_PASSO_IMAGEM);
  assert(!pausao_visivel());
  salvar("4-imagem");

  // ---- 5. 60 s with nothing changing: the calm hint --------------------------
  segundos(61);
  assert(dvtela_ativa() && dvtela_estado()->dica);
  quadros(40);
  salvar("5-dica");
  // Cinema: Down shows the detailed card (and the machine keeps the same).
  if (dvtela_variante() == DVT_VAR_CINEMA) {
    tecla(SDLK_DOWN); quadros(30);
    assert(dvtela_ativa() && dvtela_variante() == DVT_VAR_DETALHADA);
    salvar("5b-detalhe");
  }

  // ---- 6. DV confirmado e tocando: esvai sobre o filme ---------------------
  V.dvFase.dvConfirmado = 1; V.dvFase.tocando = 1;
  V.tocando = 1; V.iniciando = 0; V.dv = 1;
  snprintf(V.hdr, sizeof V.hdr, "DolbyVision");
  quadros(6);
  assert(!dvtela_ativa() && dvtela_visivel());
  salvar("6-saindo");
  quadros(90);
  assert(!dvtela_visivel());
  assert(video_simulado_dv_tela() == 0);
  assert(!pausao_visivel());

  // ---- 7. refusal: profile 7 with the highlight layer -> HDR10 with the note --------
  abrirFonte();
  quadros(20);
  assert(dvtela_ativa());
  V.pronto = 1; V.tocando = 1;
  V.dvFase.sondado = 1; V.dvFase.perfil = 7; V.dvFase.recusa = VIDEO_DV_NAO_PERFIL;
  quadros(12);
  assert(!dvtela_ativa());
  assert(video_simulado_dv_tela() == 0);            // the HDR10 sound comes back
  printf("nota: %s\n", player_shot_toast_texto(relogio));
  assert(player_shot_toast_texto(relogio)[0]);
  quadros(60);
  salvar("7-nota-hdr10");

  // ---- 8. "Assistir agora em HDR10" -----------------------------------------
  abrirFonte();
  quadros(20);
  assert(dvtela_ativa());
  { int antes = video_simulado_dv_recusas();
    tecla(SDLK_RETURN);                               // the OK left over from Play is ignored
    quadros(2);
    assert(dvtela_ativa() && video_simulado_dv_recusas() == antes);
    quadros(60);
    if (dvtela_variante() == DVT_VAR_CINEMA) {
      tecla(SDLK_RETURN); quadros(2);
      assert(dvtela_ativa() && video_simulado_dv_recusas() == antes);
      tecla(SDLK_DOWN); quadros(2);
      assert(dvtela_variante() == DVT_VAR_DETALHADA);
    }
    tecla(SDLK_RETURN);
    quadros(2);
    assert(video_simulado_dv_recusas() == antes + 1);
    assert(!dvtela_ativa() && dvtela_estado()->saida == DVT_SAIDA_HDR10); }
  quadros(60);

  // ---- 9. Back cancels to the title's page, as it does today ----------------------
  abrirFonte();
  quadros(20);
  assert(dvtela_ativa());
  tecla(SDLK_ESCAPE);
  quadros(2);
  assert(player_quer_sair());
  assert(!dvtela_ativa() && dvtela_estado()->saida == DVT_SAIDA_VOLTAR);

  // ---- 10. WITHOUT the screen: the path's preroll does not raise the pause panel ------
  // (a search on the DV path reloads the stream: loadCompleted, a few seconds without playing, and the panel rose
  // as if the person had paused.)
soPausa:
  if (player_aberto()) player_encerrar();
  memset(&V, 0, sizeof V);
  V.aceita = 1; V.duracao = 7980.0;
  video_simular(&V);
  player_abrir(0, NULL);
  player_definir_fonte("https://fonte.invalid/arquivo?id=2");
  V.pronto = 1; V.tocando = 1; quadros(30);
  assert(!dvtela_ativa());
  V.tocando = 0; V.iniciando = 1;
  segundos(8);
  assert(!pausao_visivel());
  // E a pausa de verdade continua subindo o painel.
  V.iniciando = 0;
  segundos(7);
  assert(pausao_visivel());

  puts("dvtela_shot: ok");
  return 0;
}
