// THE DV AUDIO SWITCH (dvPronto + iniciarDts) with the TV's list DIFFERENT from the MKV's.
// audioAtual is the index in the TV's list; dvAudioCodec/dvAudioIdioma are the MKV's
// tracks in file order. The TV may filter its list (C9: only one track), so the index of
// one does not serve as an index in the other: the TV's current track has to be located
// in the MKV by language/codec/channels (as dts_playback.c prepare() does). Without a
// safe location, it does not switch.
// Compiles the real LS2 branch of video.c; the bus and the DV engine are faked.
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
// Before the #undef __APPLE__: gl_compat.h (via ajustes.h) picks the Mac's GL.
#include "ajustes.h"
#include "legenda.h"
#include "dados.h"
#include "dts/dts_engine.h"
#include "dts/dts_overlay.h"
// The real DV engine would open network and threads: here it only records the start.
#define dts_playback_start dublePartida
#define dts_playback_close dubleFechar
static DtsTrack partidaFaixa;
static int partidas, partidaOrdinal, partidaContagem, partidaComFaixa;
static DtsPlayback *dublePartida(const char *url, const char *headers, int audio_stream,
                                 double position, int paused, const char *window,
                                 int webos_major, const DtsTrack *selected, int ordinal,
                                 int count) {
  (void)url; (void)headers; (void)audio_stream; (void)position; (void)paused; (void)window;
  (void)webos_major;
  partidas++; partidaOrdinal = ordinal; partidaContagem = count;
  partidaComFaixa = selected != NULL;
  memset(&partidaFaixa, 0, sizeof partidaFaixa);
  if (selected) partidaFaixa = *selected;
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


typedef struct { const char *codec, *idioma, *nome; } Mkv;
typedef struct { const char *idioma, *codec; int canais; } Tv;

static void montar(const Mkv *m, int nm, const Tv *t, int nt, int atual) {
  int i;
  dtsSessao = NULL; dtsModoDv = 0; dtsTentou = 0; dvAudioMkvOrd = -1; dvAudioDe[0] = 0;
  ligado = pronto = tocando = 1;
  snprintf(midia, sizeof midia, "fixture-hdr10");
  snprintf(urlAtual, sizeof urlAtual, "http://h/remux.dv.mkv");
  dvHabilitado = 1; dvNao = 0; dvSondado = 1;
  dvMkvPerfil = 8; dvMkvBl = 1; dvMkvRpu = 1; dvMkvEl = 0;
  dvMemOrd = -1;
  for (i = 0; i < nm; i++) {
    snprintf(dvAudioCodec[i], sizeof dvAudioCodec[0], "%s", m[i].codec);
    snprintf(dvAudioIdioma[i], sizeof dvAudioIdioma[0], "%s", m[i].idioma);
    snprintf(dvAudioNome[i], sizeof dvAudioNome[0], "%s", m[i].nome);
  }
  dvAudios = nm;
  memset(faixaAudio, 0, sizeof faixaAudio);
  for (i = 0; i < nt; i++) {
    snprintf(faixaAudio[i].idioma, sizeof faixaAudio[i].idioma, "%s", t[i].idioma);
    snprintf(faixaAudio[i].codec, sizeof faixaAudio[i].codec, "%s", t[i].codec);
    faixaAudio[i].canais = t[i].canais;
    faixaAudio[i].stream_index = faixaAudio[i].stream_id = -1;
  }
  nAudio = nt; audioAtual = atual;
}
// dvPronto decide; iniciarDts entrega ao motor. Devolve o idioma entregue.
static const char *abrir(void) {
  assert(dvPronto());
  dtsModoDv = 1; partidas = 0;
  assert(iniciarDts(-1) && partidas == 1);
  dtsSessao = NULL;
  return partidaComFaixa ? partidaFaixa.language : "";
}

int main(void) {
  lsCall = fakeCall; lsPayload = fakePayload;
  bus = (LSHandle *)(uintptr_t)1; sessao = 40;

  // 1. The review scenario (#7): MKV [TrueHD eng, E-AC-3 eng, E-AC-3 por], the TV exposes
  //    only the Portuguese one, at index 0. The Portuguese has to reach the engine.
  { Mkv m[] = {{"A_TRUEHD", "eng", "TrueHD Atmos 7.1"}, {"A_EAC3", "eng", "DD+ 7.1"},
               {"A_EAC3", "por", "DD+ 5.1"}};
    Tv t[] = {{"pt", "eac3", 6}};
    montar(m, 3, t, 1, 0);
    const char *l = abrir();
    printf("dvaudio_lg: TV [E-AC-3 por] x MKV [TrueHD eng, E-AC-3 eng, E-AC-3 por] -> motor recebe \"%s\" (ord %d de %d)\n",
           l, partidaOrdinal, partidaContagem);
    assert(ling_casa(l, "pt"));
    assert(dvAudioMkvOrd == -1 || dvAudioMkvOrd == 2); }

  // 2. The TV exposes only the Portuguese TrueHD: switches to the MKV's PORTUGUESE E-AC-3.
  { Mkv m[] = {{"A_TRUEHD", "eng", "TrueHD"}, {"A_EAC3", "eng", "DD+ eng"},
               {"A_TRUEHD", "por", "TrueHD por"}, {"A_EAC3", "por", "DD+ por"}};
    Tv t[] = {{"pt", "truehd", 8}};
    montar(m, 4, t, 1, 0);
    const char *l = abrir();
    assert(dvAudioMkvOrd == 3 && !strcmp(dvAudioDe, "A_TRUEHD"));
    assert(ling_casa(l, "pt") && partidaOrdinal == 3 && partidaContagem == 4);
    puts("dvaudio_lg: TV [TrueHD por] -> E-AC-3 por (ordinal 3 do MKV)"); }

  // 3. No match: the TV's track (Spanish) does not exist in the MKV read.
  //    Does not switch (the safe choice belongs to the engine, which checks language and codec).
  { Mkv m[] = {{"A_TRUEHD", "eng", "TrueHD"}, {"A_EAC3", "eng", "DD+"}};
    Tv t[] = {{"es", "truehd", 8}};
    montar(m, 2, t, 1, 0);
    (void)dvPronto();
    assert(dvAudioMkvOrd == -1 && !dvAudioDe[0]);
    puts("dvaudio_lg: TV [es] sem par no MKV -> nao troca"); }

  // 4. Ambiguous: the TV does not say the codec and two MKV tracks have its language.
  { Mkv m[] = {{"A_TRUEHD", "eng", "TrueHD"}, {"A_EAC3", "eng", "DD+"}, {"A_EAC3", "por", "DD+ por"}};
    Tv t[] = {{"en", "", 0}, {"pt", "", 0}};
    montar(m, 3, t, 2, 0);
    (void)dvPronto();
    assert(dvAudioMkvOrd == -1 && !dvAudioDe[0]);
    puts("dvaudio_lg: TV [en sem codec] ambigua no MKV -> nao troca"); }

  // 5. C9 (o caso que criou a troca): TV [TrueHD eng], MKV [TrueHD eng, E-AC-3 eng].
  { Mkv m[] = {{"A_TRUEHD", "eng", "Dolby TrueHD Atmos 7.1"}, {"A_EAC3", "eng", "Dolby Digital Plus 7.1"}};
    Tv t[] = {{"en", "truehd", 8}};
    montar(m, 2, t, 1, 0);
    const char *l = abrir();
    assert(dvAudioMkvOrd == 1 && ling_casa(l, "en") && partidaOrdinal == 1 && partidaContagem == 2);
    puts("dvaudio_lg: C9 TV [TrueHD eng] -> E-AC-3 eng"); }

  // 6. Lists of the same size: the order counts (the engine does the same), even without
  //    a codec in the TV's list.
  { Mkv m[] = {{"A_TRUEHD", "eng", "TrueHD"}, {"A_EAC3", "eng", "DD+"}};
    Tv t[] = {{"en", "", 0}, {"en", "", 0}};
    montar(m, 2, t, 2, 0);
    (void)abrir();
    assert(dvAudioMkvOrd == 1);
    puts("dvaudio_lg: listas iguais, indice 0 = TrueHD -> E-AC-3 eng"); }
  return 0;
}
