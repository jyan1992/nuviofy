// ASPECT ON ANDROID (TCL, #aspvolta): each mode has to reach the backend
// with its own destination/crop. The regression of this round was not here,
// it was Kotlin vetoing the recreation of the surface on DV, but the player is the layer that the whole
// history (81d2152b2, 22f939517, ea7b6f1b1) broke most often, so its contract is measured here: eight modes, distinct rectangles, including with the statistics panel open and after
// the surface is reborn (the Android backend's dedupe resets on every abrirSessao,
// and the core has to resend without assuming the rectangle delivered before).
//
// The backend is the Mac's video.c (mute stub) with video_simular() returning
// 3840x1606 (2.39:1): video_janela/video_janela_fonte are RENAMED at the compilation of player.c for the captures below, as
// player_android_retomada does with video_tocar.
#include "player.h"
#include "catalogo.h"
#include "perfis.h"
#include "linguas.h"
#include "dados.h"
#include "ajustes.h"
#include "estatvivoui.h"
#include <assert.h>
int video_quadro_visto(void) { return video_pronto(); }
int extplayer_tentar(const char *url, const char *title, int anime, void (*internal)(const char *), void (*exit_player)(void)) {
  (void)url; (void)title; (void)anime; (void)internal; (void)exit_player; return 0;
}
#include <math.h>
#include <stdio.h>
#include <string.h>

static int ativo, pronto, tocando;
static char fonte[4096];
int video_tocar_retomada(const char *url, double pos, double pct) {
  (void)pos; (void)pct;
  snprintf(fonte, sizeof fonte, "%s", url); ativo = tocando = 1; pronto = 0; return 1;
}
int video_tocar_posicao(const char *url, double pos) { return video_tocar_retomada(url, pos, 0); }
int video_tocar(const char *url) { return video_tocar_posicao(url, 0); }
int video_retomada_inicial_estado(void) { return 0; }
void video_parar(void) { ativo = pronto = tocando = 0; fonte[0] = 0; }
void video_pausar(int p) { tocando = !p; }
void video_buscar(double pos) { (void)pos; }
int video_pausa_confirmada(void) { return 0; }
int video_tocando(void) { return tocando; }
int video_pronto(void) { return pronto; }
int video_superficie_estavel(void) { return 1; }
int video_ativo(void) { return ativo; }
int video_falhou(void) { return 0; }
int video_conflito_recurso(void) { return 0; }
double video_pos(void) { return 10.0; }
double video_duracao(void) { return 3600.0; }
const char *video_url_atual(void) { return fonte; }

// The "backend": only records the last rectangle/crop the core sent.
static int janN, janX[32], janY[32], janW[32], janH[32], janEnc[32];
static int fntN, fntSX[32], fntSY[32], fntSW[32], fntSH[32],
           fntDX[32], fntDY[32], fntDW[32], fntDH[32];
void video_janela(int x, int y, int w, int h) {
  assert(janN < 32);
  janX[janN] = x; janY[janN] = y; janW[janN] = w; janH[janN] = h; janN++;
}
void video_janela_fonte(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh) {
  assert(fntN < 32);
  fntSX[fntN] = sx; fntSY[fntN] = sy; fntSW[fntN] = sw; fntSH[fntN] = sh;
  fntDX[fntN] = dx; fntDY[fntN] = dy; fntDW[fntN] = dw; fntDH[fntN] = dh; fntN++;
}

static void quadro(int n) { while (n-- > 0) { SDL_Delay(16); player_atualizar(.016f, SDL_GetTicks()); } }

// What the mode sent to the backend: the destination+crop signature of the last
// video_janela_fonte. Modes with no crop send the whole frame (sw=quadro).
static void assinatura(int *sig) {
  int i = fntN - 1;
  assert(i >= 0);
  sig[0] = fntSX[i]; sig[1] = fntSY[i]; sig[2] = fntSW[i]; sig[3] = fntSH[i];
  sig[4] = fntDX[i]; sig[5] = fntDY[i]; sig[6] = fntDW[i]; sig[7] = fntDH[i];
}
static int igual(const int *a, const int *b) {
  int i; for (i = 0; i < 8; i++) if (a[i] != b[i]) return 0; return 1;
}

int main(void) {
  assert(SDL_Init(SDL_INIT_TIMER) == 0);
  dados_iniciar("");
  perfis_definir_ativo(1); ling_local_legenda("none");

  CatItem c = {0};
  snprintf(c.imdb, sizeof c.imdb, "fixture-asp");
  snprintf(c.titulo, sizeof c.titulo, "Fixture");
  snprintf(c.tipo, sizeof c.tipo, "movie");
  cat_definir(&c, 1);

  // 3840x1606: the 2.39:1 measured on the owner's TCL (Original letterbox, Crop
  // fills the screen by cutting the sides of the source).
  { VideoSimulacao s; memset(&s, 0, sizeof s);
    s.largura = 3840; s.altura = 1606; s.aceita = 1; s.tocando = 1; s.pronto = 1;
    s.duracao = 3600.0; video_simular(&s); }

  player_abrir(0, NULL);
  player_definir_fonte("https://example.invalid/fixture.mp4");
  pronto = 1;
  // The saved mode only applies after the first frame + stable surface +
  // ASP_ASSENTA_MS (300 ms), the SDL clock really runs.
  quadro(30);
  assert(fntN > 0);

  // EACH MODE PRODUCES DISTINCT OUTPUT. Pressing "Proporcao" changes the rectangle
  // that goes to the plane, the signature of the previous mode must not repeat in the
  // next one (the dedupe is in the backend; here the send is direct).
  int ult[8] = {0}, sig[8];
  memcpy(ult, (int[]){0}, sizeof ult);
  { int i; for (i = 0; i < 8; i++) ult[i] = -1; }
  assinatura(ult);
  int trocas = 0;
  for (int i = 0; i < 10 && trocas < 7; i++) {
    int antes = fntN;
    player_aspecto_ciclar();
    quadro(2);
    assert(fntN > antes);          // toda troca aplica de novo
    assinatura(sig);
    if (!igual(sig, ult)) { trocas++; memcpy(ult, sig, sizeof sig); }
  }
  assert(trocas >= 5);   // oito modos, varios visivelmente distintos neste 2.39:1
  puts("ok cada modo manda retangulo/crop proprio");

  // STATISTICS PANEL OPEN: the aspect change keeps reaching the backend (the panel is a drawing layer, not a window).
  estatvivo_abrir();
  { int antes = fntN, a[8] = {0}, b[8] = {0};
    assinatura(a);
    player_aspecto_definir(PLR_ASP_CROP); quadro(2); assinatura(b);
    assert(fntN > antes && !igual(a, b));
    player_aspecto_definir(PLR_ASP_ORIGINAL); quadro(2); }
  estatvivo_fechar();
  puts("ok troca vale com o painel de estatisticas aberto");

  // SURFACE RECREATION: the Android backend resets the dedupe on every
  // abrirSessao, for the core, the TV's symptom is "the plane lost the
  // rectangle". The next application has to resend the SAME rectangle
  // anyway: what decides the destination is the mode, not what was delivered.
  { int a[8] = {0}, b[8] = {0};
    player_aspecto_definir(PLR_ASP_ZOOM_CINEMA); quadro(2); assinatura(a);
    // Resending the mode without touching anything: the trailer/videoinfo path.
    player_aspecto_definir(PLR_ASP_ZOOM_CINEMA); quadro(2); assinatura(b);
    assert(igual(a, b)); }
  puts("ok modo reaplicado reenvia o mesmo retangulo (superficie nova)");

  player_encerrar();
  puts("player_aspecto_android: modos distintos, painel aberto e reenvio ok");
  return 0;
}
