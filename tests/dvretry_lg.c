// THE STARTING POINT with the DV screen covering (dvtela.h) and the MKV probe
// in retry (video_dvretry.h). The screen only silences the TV player: the HDR10
// keeps running underneath it during the 3/8/20 s waits, and nobody saw
// that stretch. So:
//   * the DV path, when it opens after a retry, starts at the starting point (the resume
//     requested with the screen up), not at posSeg;
//   * the HDR10 that stays (probe gave up, profile, audio, or the HDR10 button) goes back
//     to the starting point before the screen leaves;
//   * the internal reload (dead pipeline) does not change the starting point;
//   * without the screen (mini player, channel), nothing changes.
// Builds the real LS2 branch of video.c; bus and DV engine are doubled.
#include "video.h"
#include "video_escala.h"
#include "video_reconexao.h"
#include "idioma.h"
#include "linguas.h"
#include "marco.h"
#include "mkv.h"
#include "mkvass.h"
#include "js.h"
#include "lsregistro.h"
#include "rede.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include <ctype.h>
#include <stdint.h>
#include <unistd.h>
#include <dlfcn.h>
#include <assert.h>
#include "dts/dts_playback.h"
// Before the #undef __APPLE__: gl_compat.h (via ajustes.h) chooses the Mac's GL.
#include "ajustes.h"
#include "legenda.h"
#include "dados.h"
#include "dts/dts_engine.h"
#include "dts/dts_overlay.h"
// The real DV engine would open network and threads: here it only records the start.
#define dts_playback_start dublePartida
#define dts_playback_close dubleFechar
static double partidaPos = -1.0;
static int partidas;
static DtsPlayback *dublePartida(const char *url, const char *headers, int audio_stream,
                                 double position, int paused, const char *window,
                                 int webos_major, const DtsTrack *selected, int ordinal,
                                 int count) {
  (void)url; (void)headers; (void)audio_stream; (void)paused; (void)window;
  (void)webos_major; (void)selected; (void)ordinal; (void)count;
  partidas++; partidaPos = position;
  return (DtsPlayback *)(uintptr_t)0x1;
}
static void dubleFechar(DtsPlayback *p) { (void)p; }
#undef __APPLE__
#include "../src/video.c"

static int fakeCall(LSHandle *h, const char *uri, const char *carga, Filtro cb,
                    void *ctx, unsigned long *tok, void *erro) {
  (void)h; (void)uri; (void)carga; (void)cb; (void)ctx; (void)tok; (void)erro;
  return 1;
}
static const char *fakePayload(LSMessage *m) { return (const char *)m; }
static void evento(const char *p) {
  aoEvento(NULL, (LSMessage *)p, (void *)(uintptr_t)sessao);
}

// The DV source opened in the TV player with the screen up; the resume asked for 600 s, the
// seek was done, and the HDR10 ran 31 s underneath the screen (3 + 8 + 20 s of
// waiting for the new retries).
static void fonteCoberta(int cobrir) {
  dtsSessao = NULL; dtsModoDv = 0; dtsTentou = 0; dvAudioMkvOrd = -1;
  ligado = pronto = tocando = 1;
  snprintf(midia, sizeof midia, "fixture-hdr10");
  snprintf(urlAtual, sizeof urlAtual, "http://h/filme.dv.mkv");
  dvHabilitado = 1; dvNao = 0; dvSondado = 0; dvMkvPerfil = 0; dvAudios = 0;
  nv_dvsonda_zerar(&mkvRetry); mkvRetryEm = 0;
  posSeg = 0.0;
  video_dv_tela(cobrir);
  video_buscar(600.0);               // a retomada do player (player.c, prontoDesde)
  seekEm = seekEnvEm = seekRetryEm = 0;   // o seek foi e voltou
  evento("{\"currentTime\":631000}");
  assert(posSeg > 630.9 && posSeg < 631.1);
}
static void sondaDesistiu(void) {
  int t;
  while (nv_dvsonda_falhou(&mkvRetry, &t)) {}
  assert(mkvRetry.desistiu);
  dvSondado = 1;
}

int main(void) {
  lsCall = fakeCall; lsPayload = fakePayload;
  bus = (LSHandle *)(uintptr_t)1; sessao = 40;

  // 1. Three failures: HDR10 stays and goes back to the starting point.
  fonteCoberta(1);
  sondaDesistiu();
  assert(!dvPronto() && dvNao == VIDEO_DV_NAO_SONDA);
  assert(seekEm && seekAlvo > 599.9 && seekAlvo < 600.1);
  puts("dvretry_lg: sonda desistiu com a tela de pe -> HDR10 volta a 600 s (andara ate 631 s)");

  // 2. A nova tentativa leu o cabecalho: o DV nasce no ponto de partida.
  fonteCoberta(1);
  dvSondado = 1; dvMkvPerfil = 8; dvMkvBl = 1; dvMkvRpu = 1; dvMkvEl = 0;
  assert(dvPronto());
  dtsModoDv = 1; partidas = 0;
  assert(iniciarDts(-1) && partidas == 1);
  assert(partidaPos > 599.9 && partidaPos < 600.1);
  assert(posSeg > 599.9 && posSeg < 600.1);
  dtsSessao = NULL;
  puts("dvretry_lg: DV aberto na nova tentativa -> caminho parte de 600 s, nao de 631 s");

  // 3. "Assistir agora em HDR10" durante a espera: o mesmo ponto de partida.
  fonteCoberta(1);
  video_dv_recusar();
  assert(dvNao == VIDEO_DV_NAO_PESSOA && seekEm && seekAlvo > 599.9 && seekAlvo < 600.1);
  puts("dvretry_lg: botao HDR10 durante a espera -> volta a 600 s");

  // 4. Profile 7 read only on the third attempt: same.
  fonteCoberta(1);
  dvSondado = 1; dvMkvPerfil = 7; dvMkvEl = 1;
  assert(!dvPronto() && dvNao == VIDEO_DV_NAO_PERFIL);
  assert(seekEm && seekAlvo > 599.9 && seekAlvo < 600.1);
  dvMkvEl = 0;
  puts("dvretry_lg: perfil 7 lido tarde -> volta a 600 s");

  // 5. Dead pipeline reloaded with the screen up: the reload seeks to the position
  //    where it died (631 s), but the starting point stays 600 s.
  fonteCoberta(1);
  posAoCarregar = 631.0;
  evento("{\"loadCompleted\":true}");
  assert(seekAlvo > 630.9 && seekAlvo < 631.1);
  seekEm = 0;
  sondaDesistiu();
  assert(!dvPronto());
  assert(seekEm && seekAlvo > 599.9 && seekAlvo < 600.1);
  puts("dvretry_lg: recarga interna nao move o ponto de partida");

  // 6. Without the screen (mini player, channel): the person saw the HDR10 run; no
  //    going back, and the DV starts from where the HDR10 is (as before).
  fonteCoberta(0);
  sondaDesistiu();
  assert(!dvPronto() && !seekEm && posSeg > 630.9);
  fonteCoberta(0);
  dvSondado = 1; dvMkvPerfil = 8; dvMkvBl = 1; dvMkvRpu = 1;
  assert(dvPronto());
  dtsModoDv = 1;
  assert(iniciarDts(-1) && partidaPos > 630.9 && partidaPos < 631.1);
  dtsSessao = NULL;
  puts("dvretry_lg: sem a tela, nada muda");

  // 7. Slack: the HDR10 ran only 1 s (probe of the prefetch stretch, no network):
  //    not worth a seek (re-buffer) for that.
  fonteCoberta(1);
  evento("{\"currentTime\":601000}");
  sondaDesistiu();
  assert(!dvPronto() && !seekEm);
  puts("dvretry_lg: 1 s andado nao vira seek");
  return 0;
}
