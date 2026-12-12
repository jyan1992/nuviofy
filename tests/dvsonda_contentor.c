// THE MKV PROBE THAT READ A FILE THAT IS NOT MATROSKA (C9, 2.0.3, build
// e5b54bc4, "Dolby Vision em MKV" on). Deadpool & Wolverine via AIOStreams/ElfHosted: URL with no extension, the card said MP4, the DV screen
// came in, the probe read the start of the file, which did not have the EBML signature, and
// treated it as a network failure: 3 new attempts (3/8/20 s) and the screen stayed up ~50 s on a file that would never be MKV.
//
// What protects it:
//   * bytes that arrived and belong to another container (MP4 "ftyp" at byte 4,
//     MPEG-TS 0x47 every 188 bytes) are a definitive answer: no new
//     attempt, the DV of this source ends there, HDR10 goes back to the starting point
//     and the screen leaves on the NEXT frame (< 1 s after the read), without the
//     "could not read" note;
//   * a real network failure (nothing arrived) keeps the new attempts.
// Compiles the real LS2 branch of src/video.c (as dvretry_lg); the probe's network is
// a double: what goes in is what mkv_faixas_e_caps would have seen.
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
#include "dvtela.h"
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
#include "ajustes.h"
#include "legenda.h"
#include "dados.h"
#include "dts/dts_engine.h"
#include "dts/dts_overlay.h"

// Values from mkv.h (MKV_CONT_*). Repeated here only so the test compiles against the
// tree from before the fix and FAILS by the assertion, not by the compiler.
#ifndef MKV_CONT_NADA
#define MKV_CONT_NADA 0
#define MKV_CONT_MP4  2
#define MKV_CONT_TS   3
#endif

// The probe's network: what the server returned in Range 0-327679.
static int contentorVisto = MKV_CONT_NADA, sondas;
static int dvFixture;
static MkvFaixa fixtureVideo;
static MkvDiag fixtureDiag;
static const MkvDiag *fixtureMkvDiag(void) { return &fixtureDiag; }
static int dubleCab(const char *url, unsigned char **buf, long *n) {
  (void)url; if (buf) *buf = NULL; if (n) *n = 0; return 0;   // sem pre-busca
}
static int dubleFaixas(const char *url, MkvFaixa *saida, int max, MkvCap *caps, int maxCaps,
                       int *nCaps) {
  (void)url; (void)max; (void)caps; (void)maxCaps;
  if (nCaps) *nCaps = 0;
  sondas++;
  if (dvFixture) { saida[0] = fixtureVideo; return 1; }
  return 0;                       // no track: MP4, TS or network, it does not matter here
}
static int dubleContentor(void) { return contentorVisto; }
#define mkvass_cabecalho dubleCab
#define mkv_faixas_e_caps dubleFaixas
#define mkv_ultimo_contentor dubleContentor
#define mkv_diag fixtureMkvDiag
#define dts_playback_start dublePartida
#define dts_playback_close dubleFechar
static DtsPlayback *dublePartida(const char *url, const char *headers, int audio_stream,
                                 double position, int paused, const char *window,
                                 int webos_major, const DtsTrack *selected, int ordinal,
                                 int count) {
  (void)url; (void)headers; (void)audio_stream; (void)position; (void)paused; (void)window;
  (void)webos_major; (void)selected; (void)ordinal; (void)count;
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

// The source of the report: URL with no extension, announced DV, not announced MP4; the screen
// stayed up, the resume asked for 600 s and HDR10 ran up to 612 s beneath it.
static void fonteDoRelato(void) {
  dtsSessao = NULL; dtsModoDv = 0; dtsTentou = 0; dvAudioMkvOrd = -1;
  ligado = pronto = tocando = 1;
  snprintf(midia, sizeof midia, "fixture-hdr10");
  snprintf(urlAtual, sizeof urlAtual, "https://addon.invalid/playback/abc");
  fonteMp4 = 0;
  dvHabilitado = 1; dvNao = 0; dvSondado = 0; dvMkvPerfil = 0; dvAudios = 0;
  nv_dvsonda_zerar(&mkvRetry); mkvRetryEm = 0;
  mkvFioSessao = sessao; fioMkvVivo = 1; sondas = 0;
  posSeg = 0.0;
  video_dv_tela(1);
  video_buscar(600.0);
  seekEm = seekEnvEm = seekRetryEm = 0;
  evento("{\"currentTime\":612000}");
  assert(posSeg > 611.9 && posSeg < 612.1);
}

// The real screen (dvtela.c) receiving the signals the player builds from
// video_dv_fase: returns in how many ms after the read it left (-1 = did not leave
// within 1 s).
static int telaSaiEm(Uint32 leitura, int *saida) {
  DvtelaEstado e; DvtelaSinais s; VideoDvFase f; Uint32 t;
  memset(&e, 0, sizeof e);
  dvt_entrar(&e, leitura - 2000);
  for (t = leitura; t <= leitura + 1000; t += 16) {
    video_dv_fase(&f);
    memset(&s, 0, sizeof s);
    s.sessao = f.sessao; s.sondado = f.sondado; s.perfil = f.perfil; s.recusa = f.recusa;
    s.caminho = f.caminho; s.carregado = f.carregado; s.tocando = f.tocando;
    s.dvConfirmado = f.dvConfirmado; s.falhou = f.falhou;
    if ((*saida = dvt_passo(&e, &s, t)) != 0) return (int)(t - leitura);
    // the video frame: this is where dvPronto decides (video_atualizar)
    if (dvHabilitado && !dvSondado) continue;
    if (dvHabilitado) (void)dvPronto();
  }
  return -1;
}

static void definitivo(int contentor, const char *nome) {
  int saida = 0, ms;
  fonteDoRelato();
  contentorVisto = contentor;
  lerMkv(NULL);
  assert(sondas == 1);
  // No new attempt: nothing scheduled, no failure counted.
  if (mkvRetryEm != 0 || mkvRetry.falhas != 0) {
    fprintf(stderr, "FALHOU: %s tratado como falha de rede (tentativa %d agendada)\n", nome,
            mkvRetry.falhas);
    exit(1);
  }
  assert(dvSondado == 1 && !fioMkvVivo);
  ms = telaSaiEm(1000, &saida);
  assert(ms >= 0 && ms < 1000);
  assert(saida == DVT_SAIDA_RECUSA);
  // The reason is not "the probe gave up" (the note "Nao deu para ler o arquivo").
  assert(dvNao != VIDEO_DV_NAO_NADA && dvNao != VIDEO_DV_NAO_SONDA);
  // The HDR10 that ran beneath the screen goes back to the starting point.
  assert(seekEm && seekAlvo > 599.9 && seekAlvo < 600.1);
  printf("dvsonda_contentor: %s -> sem nova tentativa, tela saiu em %d ms, volta a 600 s\n",
         nome, ms);
}

int main(void) {
  lsCall = fakeCall; lsPayload = fakePayload;
  bus = (LSHandle *)(uintptr_t)1; sessao = 41;

  // 1. MP4 ("ftyp" at byte 4): the file from the report.
  definitivo(MKV_CONT_MP4, "MP4 (ftyp)");
  // 2. MPEG-TS (0x47 a cada 188 bytes).
  definitivo(MKV_CONT_TS, "MPEG-TS (0x47)");

  // 3. Real network failure (nothing arrived): keeps the new attempts.
  fonteDoRelato();
  contentorVisto = MKV_CONT_NADA;
  lerMkv(NULL);
  assert(sondas == 1);
  assert(mkvRetryEm != 0 && mkvRetry.falhas == 1 && !mkvRetry.desistiu);
  assert(dvSondado == 0 && dvNao == VIDEO_DV_NAO_NADA);
  puts("dvsonda_contentor: rede sem resposta -> nova tentativa 1/3 agendada, tela fica");

  // C9 crash input: a valid dvvC declaration, but no observed video frame.
  // Removing the probe guard must reopen the unsafe native DV path.
  dvFixture = 1;
  const struct { int profile, rpu, frames, hvccRpu, ready; } cases[] = {
    {8, -1, 0, 0, 0}, // Exact report: unknown in-band RPU.
    {8,  0, 1, 0, 0}, // Complete frame without RPU.
    {8, -1, 0, 1, 0}, // hvcC declaration is not in-band proof.
    {8,  1, 1, 0, 1}, // Confirmed in-band RPU retains DV.
    {5, -1, 0, 0, 1}, // Profile 5 has no HDR10 base-layer fallback.
    {8, -1, 0, 0, 0}, // A later source must not reuse earlier proof.
  };
  for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    fonteDoRelato();
    memset(&fixtureVideo, 0, sizeof fixtureVideo);
    fixtureVideo.tipo = fixtureVideo.numero = 1;
    snprintf(fixtureVideo.codec, sizeof fixtureVideo.codec, "V_MPEGH/ISO/HEVC");
    fixtureVideo.dvPerfil = cases[i].profile; fixtureVideo.dvNivel = 6;
    fixtureVideo.dvRpu = fixtureVideo.dvBl = fixtureVideo.dvCompat = 1;
    fixtureVideo.cpN = 129; fixtureVideo.nalTam = 4;
    fixtureVideo.entradaInteira = fixtureVideo.bamN = 1;
    fixtureVideo.bamTipo = 0x64767643; fixtureVideo.hvccNal62 = cases[i].hvccRpu;
    memset(&fixtureDiag, 0, sizeof fixtureDiag);
    fixtureDiag.lidos = 327680; fixtureDiag.tracksTam = 709;
    fixtureDiag.tracksAchado = fixtureDiag.tracksInteiro = 1;
    fixtureDiag.rpu = cases[i].rpu; fixtureDiag.quadros = cases[i].frames;
    fixtureDiag.rpuTipo = fixtureDiag.rpuPerfil = -1;
    fixtureDiag.blocoIni = fixtureDiag.blocoFim = -1;
    lerMkv(NULL);
    assert(dvSondado && !fioMkvVivo);
    assert(dvPronto() == cases[i].ready);
    if (!cases[i].ready) {
      int saida = 0;
      assert(!dvHabilitado && !dtsSessao && !dtsTentou);
      assert(seekEm && seekAlvo > 599.9 && seekAlvo < 600.1);
      assert(telaSaiEm(1000, &saida) >= 0 && saida == DVT_SAIDA_RECUSA);
    }
  }
  puts("dvsonda_contentor: C9 unconfirmed RPU stays HDR10; confirmed RPU retains DV");
  return 0;
}
