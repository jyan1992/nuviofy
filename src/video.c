#include "app_id.h"
#include "video.h"
#include "mediaurl.h"
#include "webosver.h"
#include "audioinfo.h"
#include "esmaecer.h"
#include "video_escala.h"
#include "video_reconexao.h"
#include "video_seekretry.h"
#include "video_dvretry.h"
#include "video_dvaudio.h"
#include "idioma.h"
#include "linguas.h"
#include "audioescolha.h"
#include <SDL2/SDL.h>
#include "marco.h"
#include "mkv.h"
#include "capmkv.h"
#include "mkvass.h"
#include "faixasmkv.h"
#include "js.h"
#include "lsregistro.h"
#include "rede.h"
#include "velocidade.h"
#include "cacheboost.h"
#include "moviebuffer.h"
#include "memlog.h"
#include "dts/dts_playback.h"
#include "dts_tv.h"
#include "dts/dts_engine.h"
#include "dts/dv7.h"
#include "ajustes.h"
#include "dts/dts_overlay.h"
#include "legenda.h"
#include "dados.h"
#include "ilha.h"
#include "vazao.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include <ctype.h>
#include <stdint.h>
#include <stdatomic.h>
#include <unistd.h>
#include <math.h>
#include <limits.h>

#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif

#define DTS_MARCA_ARQ "dts-conversao.txt"
static void dtsMarcarAbertas(int n) {
  char b[sizeof NV_VERSAO + 32];
  snprintf(b, sizeof b, "%d\n%s\n", n, NV_VERSAO);
  dados_gravar(DTS_MARCA_ARQ, b);
}
static int dtsAbertasSemFechar(void) {
  char *t = dados_ler(DTS_MARCA_ARQ);
  char *versao = t ? strchr(t, '\n') : NULL;
  int n = t ? atoi(t) : 0;
  if (t && (!versao || strcmp(versao + 1, NV_VERSAO "\n"))) {
    n = 0;
    dtsMarcarAbertas(0);
    printf("[dv] guard reset: version changed\n"); fflush(stdout);
  }
  free(t);
  return n;
}
void video_dv_guard_reiniciar(void) {
  dtsMarcarAbertas(0);
  printf("[dv] guard reset: user toggle\n"); fflush(stdout);
}

static DtsPlayback *dtsSessao;
static char dtsSaida[64];
// DOLBY VISION IN MKV (Settings > Playback, experimental). The TV's own URI
// player turns a Dolby Vision MKV into HDR10 (measured on an LG C9). The same
// Starfish BUFFERSTREAM path used for DTS conversion, fed by our demux with the
// file's DolbyHdrInfo, engages Dolby Vision there (DV badge, picture and E-AC-3
// 5.1 sound confirmed by the owner on the C9, webOS 4.10). The trigger is the
// file's own dvcC (MKV header probe), never the add-on's label.
// dvMkv*: what the header says, written by the probe thread and read here;
// plain ints, the same tolerance faixaLeg already has.
static volatile int dvSondado, dvMkvPerfil, dvMkvEl, dvMkvBl, dvMkvRpu;
// The probe read the start of the file and it is not Matroska (mkv_contentor_definitivo).
static volatile int mkvNaoMkv;
static char dvAudioCodec[16][16];   // Matroska CodecID of each audio track, file order
static char dvAudioIdioma[16][8];   // language/name of each track OF THE MKV (the TV list may bring only one)
static char dvAudioNome[16][48];
static int  dvAudioCanais[16];       // Audio > Channels of each track OF THE MKV (0 = not reported)
static volatile int dvAudios;
// MKV track (ordinal among the audio tracks) chosen by dvPronto in place of one that the path
// does not feed; -1 = none. iniciarDts hands it to the engine.
static int dvAudioMkvOrd = -1;
static int dvHabilitado, dtsModoDv, dvRecuoAviso;
// The player has not yet asked the TV player for the saved point (video_dv_segurar): the switch
// to the path waits, so that it starts at the right position.
static int dvSegurar;
// THE DV SCREEN (dvtela.h, video_dv_fase): why the DV of this source will not happen
// (VIDEO_DV_NAO_*), the new source, the demuxer already opened the file, the TV track that was
// switched, and the TV player's mute while the screen covers it.
static int dvNao, dvSessaoN, dvFonteAberta, dvSilencio, dvSilenciado;
// THE STARTING POINT: where the person pressed Play (0, or the resume requested with the DV
// screen up). The screen only silences the TV's HDR10, which keeps running underneath it during
// the new probe attempts (3/8/20 s): nobody saw that stretch. The DV path starts here, and the
// HDR10 that stays comes back here.
static double dvEntradaSeg;
// Less than this played does not pay for the seek (and the re-buffer) back.
#define DV_ENTRADA_FOLGA_S 2.0
static char dvAudioDe[16];
// The audio track a Dolby Vision session of this URL last played (file
// ordinal + language). Leaving the film and resuming the same source reopens
// it natively with the TV's default track; the path starts on this one.
static char dvMemUrl[1024], dvMemIdioma[8];
static int dvMemOrd = -1;
// Island notice for app.c: 1 = the source could not keep up, 2 = the path did
// not start. Consumed once.
int video_dv_recuo_consumir(void) { int v = dvRecuoAviso; dvRecuoAviso = 0; return v; }
int video_dv_ativo(void) { return dtsSessao && dtsModoDv; }
// This source already played (webOS): a later reload of the SAME source
// (Dolby Vision/DTS path handing back to the TV player, audio switch) is not
// a source that failed to open. Other targets keep 0.
static int fonteTocou;
#ifdef NV_TPK
// .tpk: only the converted DTS/TrueHD stream answers here (video_tpk.c); the rest stays 0, as before.
int video_tpk_fonte_tocou(void);
int video_fonte_tocou(void) { return fonteTocou || video_tpk_fonte_tocou(); }
#else
int video_fonte_tocou(void) { return fonteTocou; }
#endif
static int dvLiberadoNestaTv(void);
static int dvPronto(void);
const char *video_dts_saida(void) { return dtsSaida; }

int video_faixa_dts(const VideoFaixa *f) {
  char s[96];
  size_t i;
  if (!f) return 0;
  snprintf(s, sizeof s, " %s %s ", f->codec, f->rotulo);
  for (i = 0; s[i]; i++) s[i] = (char)tolower((unsigned char)s[i]);
  if (!strstr(s, "dts") && !strstr(s, " dca")) return 0;
  if (strstr(s, "dts:x") || strstr(s, "dts-x") || strstr(s, "dtsx")) return 3;
  if (strstr(s, "dts-hd") || strstr(s, "dts hd") || strstr(s, "a_dts/") ||
      strstr(s, "dts-ma") || strstr(s, "dts ma")) return 2;
  return 1;
}
// Only the webOS branch writes here (PREPARANDO, CONVERTIDO, FALHOU): the rest comes from the
// track and the pipeline, the same on all targets. On the Mac, video_simular.
static int dtsEstado;
#ifdef NV_TPK
int video_tpk_dts_estado(void);   // video_tpk.c: enquanto o .tpk converte o DTS
#endif
int video_dts_estado(void) {
  if (dtsEstado) return dtsEstado;
#ifdef NV_TPK
  { int e = video_tpk_dts_estado(); if (e) return e; }
#endif
  if (!video_pronto() || !video_faixa_dts(video_audio(video_audio_atual()))) return VIDEO_DTS_NENHUM;
  return video_audio_nao_suportado() ? VIDEO_DTS_SEM_SOM : VIDEO_DTS_NATIVO;
}
int video_dts_legenda_desenhar(double seconds, int delay, float x, float y,
                              float w, float h, float alpha) {
  return dts_overlay_draw(dtsSessao, seconds - delay / 1000.0, x, y, w, h,
                          video_largura(), video_altura(), alpha);
}

// Names that uMS accepts in charColor, and the labels that the sheet shows.
//
// OUTSIDE the #if of the device: the track sheet also draws these labels on the Mac, where the rest
// of the module is a stub. Leaving them on the TV side broke the link of the development build, which
// is where the interface is checked.
const char *const VIDEO_LEG_CORES[VIDEO_LEG_NCORES] = {
  "white", "yellow", "green", "blue", "red", "black"
};
const char *const VIDEO_LEG_CORES_PT[VIDEO_LEG_NCORES] = {
  "Branco", "Amarelo", "Verde", "Azul", "Vermelho", "Preto"
};

static int extensaoLegenda(const char *ini, const char *fim) {
  static const char *const ext[] = { ".srt", ".vtt", ".smi", ".ass", ".ssa", ".sub" };
  size_t i;
  for (i = 0; i < sizeof ext / sizeof *ext; i++) {
    size_t n = strlen(ext[i]);
    const char *p;
    if ((size_t)(fim - ini) < n) continue;
    p = fim - n;
    { size_t k; for (k = 0; k < n; k++)
        if (tolower((unsigned char)p[k]) != ext[i][k]) break;
      if (k == n) return 1; }
  }
  return 0;
}

void video_normalizar_url_legenda(const char *url, char *dst, unsigned tam) {
  const char *q;
  size_t antes, sufixo, cabe;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!url) return;
  q = strchr(url, '?');
  if (!q) q = url + strlen(url);
  if (extensaoLegenda(url, q)) { snprintf(dst, tam, "%s", url); return; }
  antes = (size_t)(q - url); sufixo = strlen(q);
  cabe = antes + 4 + sufixo;
  if (cabe + 1 > tam) { snprintf(dst, tam, "%s", url); return; }
  memcpy(dst, url, antes);
  memcpy(dst + antes, ".srt", 4);
  memcpy(dst + antes + 4, q, sufixo + 1);
}

// ============================================================================
// FROM HERE DOWN, NOTHING COMPILES ON THE TIZEN TARGET (Emscripten).
//
// The body of this file is LS2 + dlopen + libAcbAPI + libglib, and the Samsung TV browser has none of
// those. The problem is that ALL OF THIS COMPILES under emcc (Emscripten's dlfcn.h ships dlopen/dlsym
// stubs that return NULL without an error), so the Tizen target fell into this branch by mistake, linked,
// and had no video with not a single log line saying why. The body of the Tizen target lives in
// src/video_tizen.c, on top of the AVPlay API; it is the same pattern that src/rede.c already uses
// (there libcurl via dlopen became XHR).
//
// THE GUARD STARTS HERE, and not at the top of the file, on purpose: VIDEO_LEG_CORES and
// video_normalizar_url_legenda, just above, are pure code that ALL THREE targets use: the track sheet
// draws the color labels on the Mac too. Pushing the guard to the top would force duplicating them in
// video_tizen.c, and two copies of a table is one copy waiting to diverge from the other.
// ============================================================================
#ifndef __EMSCRIPTEN__

// Declared here because loadCompleted calls it long before it is defined. The Mac clang accepts the
// implicit declaration; the ARM gcc rejects it, and the ARM is right.
static void aplicarEstilo(void);

// Declared here because loadCompleted calls it long before it is defined. The Mac clang accepts the
// implicit declaration and the ARM gcc rejects it, and the ARM is right.
static void aplicarEstilo(void);


// Defined further down (next to urlAtual, which is what the thread consumes); declared here
// because the sourceInfo parse, well above, is what triggers the thread.
// Same limit as Stream.url: the pipeline gets the original URL, and cutting the copy would make only
// the MKV/ASS probe fail (even after retrying).
static char  urlAtual[NV_MEDIA_URL_MAX];
#if !defined(NV_TPK) && !defined(NV_ANDROID)   // .tpk and Android: video_url_atual comes from the video_*.c of the target
const char *video_url_atual(void) { return urlAtual; }
#endif
// Recovery of a destroyed pipeline: requested by the luna response thread and executed on the main
// thread (video_bombear), because reloading from inside the event handler re-enters the same path that
// has just failed.
static int    recuperando;
static double retomarEm;
// Position to apply as soon as the load finishes. A seek before loadCompleted is sent to a pipeline
// that does not exist yet and vanishes without an error.
static double posAoCarregar;
// TRACKS to restore after a pipeline drop. Without this the video came back with ANOTHER audio: the new
// pipeline always starts on track 0, and the owner, who had chosen his, saw the choice undone on its own.
// `-1` = nothing to restore.
static int   audioAoCarregar = -1, legAoCarregar = -1;
// Defined well below; used when reading sourceInfo to apply the preferred audio language as soon as the
// tracks appear.
void video_escolher_audio(int i);
static char  legUrlAoCarregar[1024];
// URL of the EXTERNAL subtitle in use. legAtual does not represent it: whoever picks an OpenSubtitles
// subtitle does not touch any track in the file, it only points setSubtitleSource. Without storing the URL,
// the recovery brought back the earlier embedded subtitle, or none.
static char  legUrlAtual[1024];
// Avanco pendente: alvo e quando manda-lo. Ver SEEK_REPOUSO_MS.
static _Atomic int pausaPedida;   // 1 while the pause was requested by us
static int    pausaConfirmada;
static int    recarregarPausa = -1;
// Sonda de MKV pedida, esperando o buffer. Ver a nota no sourceInfo.
static int    mkvPendente;
// 1 when the source was announced as MP4. See video_definir_mp4.
static int    fonteMp4;
static double seekAlvo;
static Uint32 seekEm;
// Seek diagnostics (#246): when the last "seek" went out, whether seekDone has
// come back, and the seekable/trickable flags the uMS reported. Log only.
static Uint32 seekEnvEm;
static NvSeekRetry seekRetry;
// MKV probe that failed: a new attempt is scheduled (clock) for the SAME source. mkvRetrySessao/mkvRetryUrl
// tie the schedule to whoever requested it.
static NvDvSonda mkvRetry;
static Uint32 mkvRetryEm;
static unsigned mkvFioSessao;   // sessao em que o fio lerMkv atual nasceu
static unsigned mkvRetrySessao;
static char   mkvRetryUrl[NV_MEDIA_URL_MAX];   // the size of urlAtual: strcmp cannot fail because of a cut
static Uint32 seekRetryEm;   // != 0: reenviar seekAlvo quando o relogio passar disto
static int    seekEnvAlvo, seekEnvAviso;
static int    srcSeekable = -1, srcTrickable = -1;
// Declared here because video_bombear calls it before its definition. The Mac clang accepts the implicit
// declaration; the ARM gcc rejects it, and the ARM is right. Third time in this file.
static void seekAgora(double segundos);
static void *lerMkv(void *arg);
static pthread_t fioMkv;
static int       fioMkvVivo;
// Monotonic identity of the pipeline. LS2 callbacks can survive the unload; without a generation, the old
// response can occupy the state of the next opening and make the correct load be ignored.
static unsigned  sessao;

#if defined(__APPLE__) || defined(NV_LINUX_DESKTOP)
// The Mac has no bus and no video plane. The stubs let the rest of the app compile and run the same, only
// without a moving image. The captures can simulate a video (video_simular, video.h); zeroed is the silent stub.
static VideoSimulacao SIM;
void video_simular(const VideoSimulacao *s) {
  if (s) SIM = *s; else memset(&SIM, 0, sizeof SIM);
  dtsEstado = SIM.dts;
}
int  video_iniciar(void) { return 0; }
int  video_iniciar_auto(void) { return 0; }
int  video_registro_negado(void) { return 0; }
int video_luna(const char *uri, const char *carga, void (*cb)(const char *, void *), void *ctx) {
  (void)uri; (void)carga; (void)cb; (void)ctx; return 0;
}
int  video_tocar(const char *u) { snprintf(urlAtual, sizeof urlAtual, "%s", u ? u : ""); return SIM.aceita; }
void video_bombear(void) {}
void video_parar(void) {}
void video_pausar(int p) { (void)p; }
int  video_pausa_confirmada(void) { return 0; }
void video_volume(int pct) { (void)pct; }
void video_buscar(double s) { (void)s; }
void video_janela(int x,int y,int w,int h) { (void)x;(void)y;(void)w;(void)h; }
// A stub that was MISSING: the function existed only in the device branch, so the Mac build broke at link with
// "_video_janela_fonte, referenced from _aplicarAspecto". It is the mirror of the already known trap: the Mac does
// not compile half of the pipeline, and therefore does not validate `video.c`; here it charges for the declaration
// the other half does not have. Every new video function must appear in BOTH branches.
void video_janela_fonte(int sx,int sy,int sw,int sh,int dx,int dy,int dw,int dh) {
  (void)sx;(void)sy;(void)sw;(void)sh;(void)dx;(void)dy;(void)dw;(void)dh;
}
void video_recorte_reaplicar(void) {}
void video_escala_definir(int sw, int sh) { (void)sw; (void)sh; }
double video_pos(void) { return SIM.pos; }
double video_duracao(void) { return SIM.duracao; }
// Without a pipeline there is no file to read chapters from: on the Mac the post-playback falls back to the
// plan B of the last minutes, which is the same path as an MKV without chapters. An honest stub is better than
// an invented number.
double video_creditos(void) { return 0.0; }
double video_buffer_fim(void) { return SIM.bufferFim; }
static VideoStats simStats;
static int simStatsDef;
void video_simular_estatisticas(const VideoStats *s) {
  if (s) { simStats = *s; simStatsDef = 1; } else simStatsDef = 0;
}
void video_estatisticas(VideoStats *s) {
  if (simStatsDef) { *s = simStats; return; }
  video_stats_vazio(s);
  if (SIM.bufferFim > 0) s->bufferSeg = SIM.bufferFim - SIM.pos;
}
void video_definir_dv(int dv) { (void)dv; }
int  video_tocando(void) { return SIM.tocando; }
int  video_iniciando(void) { return SIM.iniciando; }
int  video_pronto(void) { return SIM.pronto; }
// The DV screen on the Mac: whatever the simulation says, and the log of the calls so that the tests prove the
// mute (dv_tela) and the choice of HDR10 (refuse).
static int simDvTela = -1, simDvRecusas;
void video_dv_fase(VideoDvFase *f) { if (f) *f = SIM.dvFase; }
int  video_dv_candidato(const char *url) { (void)url; return SIM.dvCandidato; }
void video_dv_tela(int cobrindo) { simDvTela = cobrindo ? 1 : 0; }
void video_dv_recusar(void) { simDvRecusas++; SIM.dvFase.recusa = VIDEO_DV_NAO_PESSOA; }
void video_dv_segurar(int segurar) { (void)segurar; }
int  video_simulado_dv_tela(void) { return simDvTela; }
int  video_simulado_dv_recusas(void) { return simDvRecusas; }
int  video_ativo(void) { return SIM.aceita; }
int  video_falhou(void) { return 0; }
const char *video_erro_texto(void) { return ""; }
int  video_decoder_anunciou(void) { return 1; }
int  video_audio_nao_suportado(void) { return 0; }
int  video_seek_desistiu(void) { return 0; }
int  video_terminou(void) { return 0; }
int  video_conflito_recurso(void) { return 0; }
unsigned video_bufferando_ms(void) { return SIM.bufferandoMs; }
int  video_n_audio(void) { return SIM.nAudio; }
int  video_n_legenda(void) { return SIM.nLeg; }
const VideoFaixa *video_audio(int i) { return i >= 0 && i < SIM.nAudio ? &SIM.audio[i] : 0; }
const VideoFaixa *video_legenda(int i) { return i >= 0 && i < SIM.nLeg ? &SIM.leg[i] : 0; }
int video_legenda_ordinal_mkv(int i) { (void)i; return -1; }
int  video_mkv_sondado(void) { return 2; }
void video_sondar_mkv_agora(void) {}
int  video_audio_atual(void) { return SIM.audioAtual; }
int  video_legenda_atual(void) { return SIM.nLeg ? SIM.legAtual : -1; }
void video_escolher_audio(int i) { (void)i; }
void video_escolher_legenda(int i) { (void)i; }
int  video_legenda_nativa(char *d, int t) { (void)t; if (d) d[0] = 0; return 0; }
void video_legenda_externa(const char *u) { (void)u; }
void video_legenda_estilo(const VideoLegendaEstilo *e) { (void)e; }
void video_definir_mp4(int m) { (void)m; }
void video_definir_reconexao(int sim) { (void)sim; }
int  video_recarregar(void) { return 0; }
int  video_reconectando(void) { return SIM.reconectando; }
// On the Mac the system pipeline is the one that plays, by another path; the addon headers only have an effect on
// the webOS load payload. Stub so the target links.
void video_definir_cabecalhos(const char *cabs) { (void)cabs; }
const char *video_cabecalhos(void) { return ""; }
int  video_tem_atmos(void) { return SIM.atmos; }
int  video_tem_dolby_vision(void) { return SIM.dv; }
const char *video_hdr(void) { return SIM.hdr[0] ? SIM.hdr : "none"; }
int  video_largura(void) { return SIM.largura; }
int  video_altura(void) { return SIM.altura; }
#ifdef NV_SHOT_HOOKS
// Captures: the Sources sheet with the LG's "Sem HDR" (6 buttons in the header).
static int shotSdr;
void video_shot_pode_forcar_sdr(int sim) { shotSdr = sim; }
int  video_pode_forcar_sdr(void) { return shotSdr; }
#else
int  video_pode_forcar_sdr(void) { return 0; }
#endif
// On the Mac there is no video plane: 1 so that the aspect screen offers all modes while developing, which is what
// the LG does.
int  video_recorte_fonte(void) { return 1; }
void video_forcar_sdr(void) {}
void video_encerrar(void) {}
// No pipeline on the Mac: the speed line appears (for the captures and to develop the sheet) and the request is just kept.
static int velMac = VEL_NORMAL;
int  video_velocidade_suportada(void) { return 1; }
void video_velocidade(int c) { velMac = c > 0 ? c : VEL_NORMAL; }
int  video_velocidade_atual(void) { return velMac; }
void video_velocidade_recusada(void) { velMac = VEL_NORMAL; }
// Capturas: o passthrough simulado (cacheboost_ganho_relato) esmaece a linha.
int  video_velocidade_bloqueada(void) { return cacheboost_ganho_estado() == CB_GANHO_PASSTHROUGH; }
// Samsung .tpk: the player is the one of the .NET host, in video_tpk.c.
#elif !defined(NV_TPK) && !defined(NV_ANDROID)   // ramo luna (webOS): Android usa video_android.c
#include <dlfcn.h>

typedef struct LSHandle LSHandle;
typedef struct LSMessage LSMessage;
typedef int (*Filtro)(LSHandle *, LSMessage *, void *);

// LSError, in the form of luna-service2 (include/public/luna-service2/lunaservice.h). There is no C header in the
// SDK, so the struct is repeated here, and the 256 byte margin stays, so the lib never writes past what we allocated.
//
// THE `message` FIELD IS A POINTER. Up to 1.4.1 the log printed ERRO+4 as text, that is, the BYTES OF THE POINTER:
// it was the `msg=<garbage>` of records 1720-1774, and the garbage changed on every attempt because it was the address
// of the new message. And as nobody called LSErrorFree, each refusal left that message allocated.
typedef struct {
  int         code;
  char       *message;
  const char *file;
  int         line;
  const char *func;
  void       *padding;
  unsigned long magic;
} NvLsErro;
static union { NvLsErro e; char folga[256]; } ERRO_U;
#define ERRO ((void *)&ERRO_U)

static int  (*lsErroIniciar)(void *);   // LSErrorInit: poe o `magic`
static void (*lsErroLiberar)(void *);   // LSErrorFree: solta a `message`

// Before EVERY call that receives the LSError: frees the message of the previous one and restarts the struct as the lib
// expects (LSErrorInit), instead of a plain memset.
static void erroLimpar(void) {
  if (ERRO_U.e.message && lsErroLiberar) lsErroLiberar(ERRO);
  memset(&ERRO_U, 0, sizeof ERRO_U);
  if (lsErroIniciar) lsErroIniciar(ERRO);
}

static void logErroLs(const char *onde) {
  const char *nome = lsreg_nome_codigo(ERRO_U.e.code);
  printf("[video] %s: lsError code=%d (%s) msg=%.200s\n", onde, ERRO_U.e.code,
         nome ? nome : "?", ERRO_U.e.message ? ERRO_U.e.message : "(vazio)");
  fflush(stdout);
}

// Process context, ONCE, on the first refusal. The LS2 role of the app matches by exeName
// (/var/palm/ls2-dev/roles/*/space.nuvio.native.legacy.json), and in the refused sessions of records 1720-1774 the
// "[HLunaServiceBridge::proc]" line at the start was missing and HOME was /tmp: a sign that the app was not opened the
// usual way. Hypothesis, not proof: this line is what will separate "the role disappeared" from "the process is not who
// the role describes".
static void logContextoLs(void) {
  char exe[256]; ssize_t n;
  const char *home = getenv("HOME"), *app = getenv("APPID");
  n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  exe[n > 0 ? n : 0] = 0;
  printf("[video] contexto do registro: uid=%d exe=%s HOME=%s APPID=%s papel=%s\n",
         (int)getuid(), exe[0] ? exe : "?", home ? home : "-", app ? app : "-",
         access("/var/palm/ls2-dev/roles/pub/" NV_APP_ID ".json", F_OK) == 0
           ? "visivel" : "nao visivel daqui");
  fflush(stdout);
}

static LsRegEstado regEstado;
static int regNegado;          // PERMISSION nesta sessao
static int regAvisouDesistir;

static int         (*lsRegister)(const char *, LSHandle **, void *);
static int         (*lsUnregister)(LSHandle *, void *);
static int         (*lsAttach)(LSHandle *, void *, void *);
static int         (*lsCall)(LSHandle *, const char *, const char *, Filtro, void *, unsigned long *, void *);
static int (*lsCallUma)(LSHandle *, const char *, const char *, Filtro, void *, unsigned long *, void *);
static const char *(*lsPayload)(LSMessage *);
static void *(*loopNovo)(void *, int);
static void  (*loopRodar)(void *);
static void  (*loopParar)(void *);
static unsigned (*loopAgendar)(int, int (*)(void *), void *, void (*)(void *));

// libAcbAPI is ALWAYS loaded by dlopen. Linking creates a DT_NEEDED and, if the lib is missing (it disappeared on webOS 5),
// the process dies before main and before the log: not even one line is left to diagnose it.
static long (*acbCriar)(void);
static int  (*acbIniciar)(long, int, const char *, void *);
static int  (*acbSink)(long, int);
static int  (*acbMidia)(long, const char *);
static int  (*acbEstado)(long, int, int, long *);
static int  (*acbJanela)(long, long, long, long, long, int, long *);
// CUSTOM WINDOW: source crop + destination rectangle. It is the path with permission. Calling
// luna://com.webos.service.tv.display/setCustomDisplayWindow directly is REFUSED by the hub, "Not permitted to send to
// com.webos.service.tv.display", because the app registers as com.webos.media.client.nuvio and that role does not reach
// the display service. libAcbAPI does: it exposes AcbAPI_setCustomDisplayWindow and talks to tv.display from the inside,
// which is how the TV's own browser does it.
static int  (*acbJanelaCustom)(long, long, long, long, long,
                               long, long, long, long, int, long *);
static void (*acbDestruir)(long);
static int  (*acbFinalizar)(long);
// The TV browser calls this and we did not: without the connect the video plane exists, decodes and plays the audio, but
// it is not wired to the output: black screen with sound, exactly the symptom observed.
static int  (*acbConectar)(long, int, long *);
// Receives JSON as a string (confirmed: the lib calls strlen on the argument before building a std::string). Without this
// call the ACB service never passes anything on to com.webos.service.tv.display and the video plane does not light up:
// the symptom is normal audio with a black screen.
static int  (*acbVideoData)(long, const char *, long *);
static int  (*acbAudioData)(long, const char *, long *);

// ---------------------------------------------------------------- webOS 5+
//
// LG erased libAcbAPI in webOS 5.0. Without it the dlopen failed, video_iniciar returned 0 and NO source opened: the report
// "streams are not playing" from someone who tested on a 2020 OLED (CX, webOS 5). The path there is different: the TV's own
// SDL exports a window to the video plane and uMS receives its ID in `windowId`, in place of the "window_id_dummy" that the
// ACB path uses. It is the same thing Kodi and moonlight do on 5+.
//
// Signatures TAKEN FROM THE SDK HEADER (SDL2/SDL_webOS.h of the openlgtv buildroot), not from memory:
//   const char *SDL_webOSCreateExportedWindow(int type);
//   SDL_bool    SDL_webOSSetExportedWindow(const char *id, SDL_Rect *src, SDL_Rect *dst);
//   SDL_bool    SDL_webOSExportedSetCropRegion(const char *id, SDL_Rect *org,
//                                              SDL_Rect *src, SDL_Rect *dst);
//   void        SDL_webOSDestroyExportedWindow(const char *id);
// type 0 = SDL_WEBOS_EXPORED_WINDOW_TYPE_VIDEO (the truncated spelling is from the header).
//
// Through dlsym and not by a direct call: the binary is the SAME in both worlds, and on webOS 4 these symbols do not exist.
// A direct reference would become a link dependency and the app would no longer start on the C9, trading one broken device
// for another.
static const char *(*sdlExpCriar)(int);
static int         (*sdlExpJanela)(const char *, SDL_Rect *, SDL_Rect *);
static int         (*sdlExpRecorte)(const char *, SDL_Rect *, SDL_Rect *, SDL_Rect *);
static void        (*sdlExpDestruir)(const char *);
// ID returned by SDL. Empty = we are on the ACB path (webOS 4).
static char        expWin[64];

static LSHandle *bus;
static void     *laco;
static pthread_t fio;
// 1 from video_encerrar (#205): no loop callback acts after this, and the thread is stopped/AWAITED before LSUnregister.
// Without this the handle vanished in the middle of an lsChamar with a callback: the race that brought the app down when
// waking the TV with a movie open.
static int      encerrando;   // __atomic sempre
static long      acb;
// Rectangle requested by the UI. Stored because the ACB only accepts the window after loadCompleted, which arrives much later
// than whoever asked.
static int       janX, janY, janW = 1920, janH = 1080;
// Size of the surface (drawable) in which the DESTINATION rectangle of the video plane is understood; 1920x1080 until main says
// otherwise. See video_escala.h.
static int       escW = 1920, escH = 1080;
// Destination in layout units -> surface pixels. Only the DESTINATION scales: the source (crop) and the `org` frame are
// coordinates of the decoded frame.
static SDL_Rect escDst(int x, int y, int w, int h) {
  NvRetInt r = { x, y, w, h };
  SDL_Rect o;
  r = nv_video_escalar(r, 1920, 1080, escW, escH);
  o.x = r.x; o.y = r.y; o.w = r.w; o.h = r.h;
  return o;
}
// Last source/destination pair applied by uMS setDisplayWindow, so as not to repeat the same call on every frame. fonX = -1
// means "nothing applied".
static int       fonX = -1, fonY, fonW, fonH, dstX = -1, dstY, dstW, dstH;
// Stream characteristics, taken from the videoInfo event of the uMS subscription. The ACB needs them to describe the video to
// the display pipeline.
static int       vidW = 1920, vidH = 1080, vidTaxa = 30;
// Frame size used in the last SDL_webOSSetExportedWindow (#158). When videoInfo arrives later with another size, the window is
// reapplied with it.
static int       expSrcW, expSrcH;
static void      expJanelaAplicar(void);
static long      vidBits;
static char      vidVarredura[24] = "progressive";
// Real hdrType reported by uMS for the layer that reached the decoder. This beats the addon's label: a file marked HDR-DV may
// deliver only the HDR10 layer on this TV/profile.
static char      vidHdr[24] = "none";
static long      seiX0, seiX1, seiX2, seiY0, seiY1, seiY2;
static long      seiBrancoX, seiBrancoY, seiMinLum, seiMaxLum;
static long      seiMaxCLL, seiMaxFALL;
static int       vuiPrim = 2, vuiTrans = 2, vuiMatriz = 2;
static int       vidAtmos, vidDV;
// State of the Dolby Vision fallback (see the block in video_tocar). Declared HERE and not next to the function because the videoInfo
// parser, well above, marks viuVideo, and in C the declaration order rules.
static int       dvNaCarga, dvRecuado, viuVideo;
// The person asked for NO HDR in this session (see video_forcar_sdr). It stays on until the next source: if she asked because the
// screen was black, an automatic recovery cannot give back the Dolby Vision and the black screen together.
static int       semDVForcado;

// Tracks read from sourceInfo. Stored because the screen needs them on every frame, and reprocessing the JSON in the draw would be waste.
static VideoFaixa faixaAudio[NV_FAIXA_MAX], faixaLeg[NV_FAIXA_MAX];
static int nAudio, nLeg, audioAtual, legAtual = -1;

// DV claim of the chosen source. Set by video_definir_dv BEFORE tocar, because video_tocar zeroes vidDV when a new session starts.
static int dvPedido;

// The readable name of the language lives in linguas.c: addons.c needed the same table and kept its own, with three languages.

static char      midia[64];
static double    posSeg, durSeg, posNativa;
static _Atomic int tocando, falhou, terminou;
static int       pronto, ligado;
static _Atomic int ackMidia; // presenca de midia, sem ler a string entre fios
static void ack_publicar(void);
// SPEED (#202, video.h). velPedida is what the person wants; velEnviada what this pipeline has already received (starts at 100 on
// every load). The uMS setPlayRate is the same one the Nuvio web app sends ({mediaId, playRate, audioOutput:true}); the response says
// whether the TV accepted it. If it refused once, the line disappears from the whole app (the same TV does not start accepting it on
// the next title).
static volatile int velPedida = 100, velEnviada = 100, velRecusada;
// See video_erro_texto. Written on the LS2 thread, read by the draw thread: it is only short text, and the worst race is reading half
// a message in one frame.
static char      erroTexto[96];
// errorCode 200 "Audio Codec Not Supported": o VIDEO segue tocando e so o
// audio morre. Ver o tratamento em lerEvento.
static int       audioNaoSup;
static int dtsHabilitado, dtsTentou, dtsRevisao, dtsFalhaLogada;
static int dtsLegAntes = -1, dtsLegCount;
static VideoFaixa dtsLegFaixa;
static int dtsNativePending;
static VideoFaixa dtsNativeTarget;
static char dtsLegUrlAntes[1024];
static char cabsHttp[512];
static int iniciarDts(int stream);
static void bombearDts(void);
static int dtsLiberadoNestaTv(void);
// RECONNECTION (video_reconexao.h). The error arrives on the LS2 thread and only NOTES it (reconErroPend); the decision and the reload
// belong to video_bombear, on the main thread, like `recuperando`.
static NvReconexao recon;
static int reconProxima, reconPermitida, reconIniciou;
static volatile int reconErroPend, reconErroRede;
// The person's choices at the moment of the drop. Stored separately because each attempt goes through tocarInterno, which zeroes
// audioAtual/legAtual/legUrlAtual: a second attempt would read the state of the reload that did not open.
static int  reconAudio = -1, reconLeg = -1;
static char reconLegUrl[1024];

// PLAYER_TYPE_MSE. The ACB uses this to know the source is a media pipeline and not a tuner.
// The ACB enums have no public header and guessing is expensive: with playerType 10 and sink 1 the device registered
// "playerType":"mse","vsmSinkType":"sub", that is, the video went to the SECONDARY plane (PIP) and the screen went black. The numbers
// stay adjustable through /tmp/nuvio-acb precisely to check against what ls-monitor shows the ACB resolved, instead of guessing again.
static int tipoJogador = 0, tipoSink = 0, estCarregado = 1, estTocando = 2;
static int tipoJogadorManual, acbTipoAtual = -1, acbTipoFalhou = -1;
#define NV_ACB_PLAYER_MSE 10
// hdrType of setMediaVideoData. The default is "none"; to test Dolby Vision, write on the SECOND line of /tmp/nuvio-acb:
// "dolby_vision" or "hdr10". Claiming DV without the pipeline asking for it is a lie, which is why there is NO automatic detection:
// the uMS sourceInfo does not tell HEVC main-10 HDR10 from DV.
static char hdrTipo[24] = "none";

static void lerAjustesAcb(void) {
  FILE *f = fopen("/tmp/nuvio-acb", "r");
  if (!f) return;
  if (fscanf(f, "%d %d %d %d", &tipoJogador, &tipoSink, &estCarregado, &estTocando) > 0) {
    tipoJogadorManual = 1;
    printf("[video] acb ajustes: jogador=%d sink=%d carregado=%d tocando=%d\n",
           tipoJogador, tipoSink, estCarregado, estTocando);
  }
  { // the rest of the first line is discarded; the SECOND line, if it exists, is the hdrType.
    char linha[64];
    if (fgets(linha, sizeof linha, f) && fgets(linha, sizeof linha, f)) {
      char t[24] = "";
      if (sscanf(linha, "%23s", t) == 1 && t[0]) {
        snprintf(hdrTipo, sizeof hdrTipo, "%s", t);
        if (strstr(hdrTipo, "dolby")) vidDV = 1;
        printf("[video] acb ajustes: hdrType=%s\n", hdrTipo);
      }
    }
  }
  fclose(f);
}

#define NV_ACB_FOREGROUND 1

// Looks for the key and requires that what follows be a NUMBER.
//
// The event is {"currentTime":{"currentTime":8580,...}}: the first occurrence of the key is the outer object, and atof("{...")
// returns 0. The bar stayed still at 0:00 with the correct duration beside it: the kind of error that looks like "the player does not
// update", when it is really reading the wrong field.
static double numeroDe(const char *p, const char *chave) {
  const char *q = p;
  size_t n = strlen(chave);
  while ((q = strstr(q, chave)) != NULL) {
    const char *v = q + n;
    while (*v == ' ') v++;
    if ((*v >= '0' && *v <= '9') || *v == '-' || *v == '.') return atof(v);
    q += n;
  }
  return -1.0;
}

static pthread_t fioBind;
static volatile int bindVivo = 0;   // existe um bind em andamento?
static int bindJoinable;
typedef struct { unsigned sessao; long acb; int tipo; char midia[64]; } AcbBind;
static int bindAtivo(void) { return __atomic_load_n(&bindVivo, __ATOMIC_ACQUIRE); }
static int acbConfigurarTipo(int bufferstream);
static void acbBindRecolher(void) {
  if (bindJoinable && !bindAtivo()) { pthread_join(fioBind, NULL); bindJoinable = 0; }
}
// If the new load ends during the slow bind of the previous session, it keeps the work. video_bombear starts the bind as soon as the
// previous thread releases.
static volatile int bindPendente;

// Pipeline latency: load request -> loadCompleted -> first frame. These are the numbers that say whether the start and the buffer are
// healthy; without them "it is slow" is an impression.
static struct timespec t0Pedido;
static int cronPediu, cronLoad, cronQuadro;
static long msDesdePedido(void) {
  struct timespec a;
  clock_gettime(CLOCK_MONOTONIC, &a);
  return (a.tv_sec - t0Pedido.tv_sec) * 1000L + (a.tv_nsec - t0Pedido.tv_nsec) / 1000000L;
}
// How far the pipeline buffer already covers (seconds), from the bufferRange event.
static double bufferSeg;
// Instant of the bufferingStart that has NOT YET had a bufferingEnd; 0 = not buffering. Written on the LS2 thread and read on the draw
// thread: a Uint32 that only alternates between 0 and a timestamp, the same degree of carelessness that posSeg and bufferSeg already have
// here: a wrong read costs one decision frame, never an invalid state.
static Uint32 bufferandoDesde;

static void esperar(int ms) { struct timespec t; t.tv_sec = ms / 1000;
  t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }

// The JSON of the ACB video, built in parts because the HDR values change with what is being claimed. VUI follows
// H.273/HEVC: 9=BT.2020, 16=PQ (SMPTE 2084): the pair that HDR10 and DV ask for. SDR stays at 2 (unspecified),
// which is what has always been sent and played.
static int webosMaior(void) {
  static int v, lido;
  if (v) return v;
  v = nv_webos_major();
  if (!lido) {
    lido = 1;
    char sf[128];
    nv_webos_starfish_linha(sf, sizeof sf);
    printf("[video] starfish-release: %s\n", sf[0] ? sf : "(sem arquivo)");
    printf("[video] webos major=%d fonte=%s\n", v, nv_webos_fonte());
    fflush(stdout);
  }
  if (!v) v = expWin[0] ? 5 : 4;
  return v;
}

static void montarVideoData(char *vd, size_t n, const char *ctx,
                            const char *htipo, int prim, int trans, int matriz) {
  const char *varr = strstr(vidVarredura, "inter") ? "VIDEO_INTERLACED"
                   : "VIDEO_PROGRESSIVE";
  const char *kSei = webosMaior() < 5 ? "mediaSei" : "sei";
  const char *kVui = webosMaior() < 5 ? "mediaVui" : "vui";
  char cor[768] = "";
  if (!strcmp(htipo, "HDR10")) {
    snprintf(cor, sizeof cor,
      "\"%s\":{\"displayPrimariesX0\":%ld,\"displayPrimariesX1\":%ld,"
      "\"displayPrimariesX2\":%ld,\"displayPrimariesY0\":%ld,"
      "\"displayPrimariesY1\":%ld,\"displayPrimariesY2\":%ld,"
      "\"maxContentLightLevel\":%ld,\"maxDisplayMasteringLuminance\":%ld,"
      "\"maxPicAverageLightLevel\":%ld,\"minDisplayMasteringLuminance\":%ld,"
      "\"whitePointX\":%ld,\"whitePointY\":%ld},"
      "\"%s\":{\"colorPrimaries\":%d,\"matrixCoeffs\":%d,"
      "\"transferCharacteristics\":%d,\"videoFullRangeFlag\":false},",
      kSei, seiX0, seiX1, seiX2, seiY0, seiY1, seiY2, seiMaxCLL, seiMaxLum,
      seiMaxFALL, seiMinLum, seiBrancoX, seiBrancoY,
      kVui, prim, matriz, trans);
  } else if (!strcmp(htipo, "none")) {
    snprintf(cor, sizeof cor,
      "\"%s\":{\"displayPrimariesX0\":0,\"displayPrimariesX1\":0,"
      "\"displayPrimariesX2\":0,\"displayPrimariesY0\":0,"
      "\"displayPrimariesY1\":0,\"displayPrimariesY2\":0,"
      "\"maxContentLightLevel\":0,\"maxDisplayMasteringLuminance\":0,"
      "\"maxPicAverageLightLevel\":0,\"minDisplayMasteringLuminance\":0,"
      "\"whitePointX\":0,\"whitePointY\":0},"
      "\"%s\":{\"colorPrimaries\":2,\"matrixCoeffs\":2,"
      "\"transferCharacteristics\":2,\"videoFullRangeFlag\":false},",
      kSei, kVui);
  }
  snprintf(vd, n,
    //  - "context" with the mediaId MUST come in the JSON itself: the ACB service passes the payload on as it came, it does
    //    not insert the field. Without it tv.display answers ERROR_06 "Invalid argument" with
    //    "context": "", and the error does not say which argument it is.
    "{\"content\":\"movie\",\"context\":\"%s\",\"video\":{"
    "\"adaptive\":false,\"bitRate\":%ld,"
    "\"data3D\":{\"currentPattern\":\"2d\",\"originalPattern\":\"2d\","
            "\"typeLR\":\"LR\"},"
    "\"frameRate\":%d.0,\"hdrType\":\"%s\","
    "\"height\":%d,\"width\":%d,"
    "%s"
    "\"hfr\":false,"
    "\"path\":\"network\","
    "\"pixelAspectRatio\":{\"height\":1,\"width\":1},"
    "\"rotation\":\"0\",\"scanType\":\"%s\",\"specificRendering\":\"none\""
    "}}", ctx, vidBits, vidTaxa, htipo, vidH, vidW, cor, varr);
}

static int acbBindValido(const AcbBind *bind) {
  return bind->sessao == __atomic_load_n(&sessao, __ATOMIC_ACQUIRE) &&
    bind->acb == acb && !strcmp(bind->midia, midia);
}

static void *prenderPlano(void *u) {
  AcbBind *bind = u;
  const char *minha = bind->midia;
  const long meuAcb = bind->acb;
  // The bind is PER SESSION: every loadCompleted has to reconnect the plane. This was the bug of the "second playback black
  // with sound": the ACB kept pointing at the mediaId of the previous session, which the unload had killed. The media guard
  // covers the title change in the MIDDLE of the bind (unload+load in less than ~1.5 s of pauses): carrying on would describe
  // to tv.display a mediaId that is already dead.
  printf("[video] bind inicio sessao=%u tipo=%d acb=%ld mediaId=%.63s\n",
         bind->sessao, bind->tipo, bind->acb, bind->midia);
  fflush(stdout);
  if (!acbBindValido(bind)) goto fora;
  long tarefa = 0;
  printf("[video] bind mediaId=%d\n", acbMidia(meuAcb, minha)); esperar(200);
  if (!acbBindValido(bind)) goto fora;
  printf("[video] bind loaded=%d\n", acbEstado(meuAcb, NV_ACB_FOREGROUND, estCarregado, &tarefa)); esperar(200);
  if (!acbBindValido(bind)) goto fora;
  printf("[video] connect=%d\n", acbConectar(meuAcb, tipoSink, &tarefa)); esperar(200);
  if (!acbBindValido(bind)) goto fora;
  {
    // Strings and format copied from positive controls on the SAME TV: Apple TV and the Nuvio web app use "DolbyVision" without
    // SEI/VUI; HDR10 uses the real SEI/VUI from videoInfo. The spelling/capitalization is semantically relevant.
    // While this did not exist, "none" always went out: the C9 showed the video mapped to SDR and the TV's HDR/DV mode never
    // turned on, exactly the symptom of the 4K test.
    char htipo[24];
    int prim = 2, trans = 2, matriz = 2;
    if (strcmp(hdrTipo, "none")) { snprintf(htipo, sizeof htipo, "%s", hdrTipo);
                                  prim = vuiPrim; trans = vuiTrans; matriz = vuiMatriz; }
    else if (!strcasecmp(vidHdr, "DolbyVision") || vidDV) {
                                  snprintf(htipo, sizeof htipo, "DolbyVision"); }
    else if (!strcasecmp(vidHdr, "HDR10")) {
                                  snprintf(htipo, sizeof htipo, "HDR10");
                                  prim = vuiPrim; trans = vuiTrans; matriz = vuiMatriz; }
    else                           snprintf(htipo, sizeof htipo, "none");
    char vd[2048];
    montarVideoData(vd, sizeof vd, minha, htipo, prim, trans, matriz);
    { char ad[160];
      snprintf(ad, sizeof ad,
               "{\"context\":\"%s\",\"audio\":{\"immersive\":\"none\"}}", minha);
      if (!acbBindValido(bind)) goto fora;
      int rvd = acbVideoData(meuAcb, vd, &tarefa);
      // DOLBY VISION IN MKV: the file's own dvcC proved the layer and our
      // demux feeds it with DolbyHdrInfo, so the "decoder did not see DV"
      // guesses below do not apply. They read vidHdr, which this path resets
      // and the TV re-reports only after the bind; on the C9 the 700 ms
      // re-send as SDR/HDR10 won that race and the TV never entered its
      // Dolby Vision mode (no DV popup) although the pipeline said DolbyVision.
      const int dvNosso = dtsSessao && dtsModoDv && !strcmp(htipo, "DolbyVision");
      printf("[video] videoData=%d (hdrType=%s%s)\n", rvd, htipo, dvNosso ? ", Dolby Vision from the file" : "");
      if (dvNosso) { /* keep DolbyVision */ }
      else if (!strcmp(htipo, "DolbyVision") && !strcasecmp(vidHdr, "HDR10")) {
        // The ACB accepts DolbyVision and the TV lights up the badge even when the MKV demuxer only delivered the HDR10 layer: in that
        // case the plane has no image. The synchronous return does not detect this. After negotiating DV, going back to the REAL format
        // of the decoder recovers image + HDR10.
        esperar(700);
        if (!acbBindValido(bind)) goto fora;
        montarVideoData(vd, sizeof vd, minha, "HDR10", vuiPrim, vuiTrans, vuiMatriz);
        printf("[video] MKV DV entregue como HDR10; fallback real: %d\n",
               acbVideoData(meuAcb, vd, &tarefa));
      } else if (!strcmp(htipo, "DolbyVision") && !strcasecmp(vidHdr, "none")) {
        // A DV profile that this TV's demuxer did not recognize even as an HDR10 layer. The badge turns on, but there is no DV frame;
        // going back to SDR guarantees the image. A recognized MP4 comes as DolbyVision and does not enter here.
        esperar(700);
        if (!acbBindValido(bind)) goto fora;
        montarVideoData(vd, sizeof vd, minha, "none", 2, 2, 2);
        printf("[video] DV nao reconhecido pelo decoder; fallback SDR: %d\n",
               acbVideoData(meuAcb, vd, &tarefa));
      } else if (rvd != 1 && strcmp(htipo, "none")) {
        montarVideoData(vd, sizeof vd, minha, "none", 2, 2, 2);
        printf("[video] videoData recusou hdrType=%s, repetindo sem HDR: %d\n",
               htipo, acbVideoData(meuAcb, vd, &tarefa));
      }
      if (acbAudioData) {
        if (!acbBindValido(bind)) goto fora;
        printf("[video] audioData=%d\n", acbAudioData(meuAcb, ad, &tarefa));
      }
      fflush(stdout);
    }
    esperar(300);
    if (!acbBindValido(bind)) goto fora;
  }
  // WITH A SOURCE CROP ALREADY REQUESTED, it pins the plane with the crop, the plain window here was what undid the trailer zoom
  // (trailer.c asks for the crop as soon as videoInfo arrives, and this bind finishes after that).
  if (!acbBindValido(bind)) goto fora;
  { SDL_Rect d = escDst(fonX >= 0 ? dstX : janX, fonX >= 0 ? dstY : janY,
                        fonX >= 0 ? dstW : janW, fonX >= 0 ? dstH : janH);
    if (fonX >= 0 && acbJanelaCustom)
      printf("[video] bind customWindow=%d\n", acbJanelaCustom(meuAcb, fonX, fonY, fonW, fonH, d.x, d.y, d.w, d.h,
                      (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &tarefa));
    else {
      d = escDst(janX, janY, janW, janH);
      printf("[video] bind window=%d\n", acbJanela(meuAcb, d.x, d.y, d.w, d.h,
                (janX == 0 && janY == 0 && janW == 1920 && janH == 1080), &tarefa));
    } }
  if (!acbBindValido(bind)) goto fora;
  printf("[video] bind playing=%d\n", acbEstado(meuAcb, NV_ACB_FOREGROUND, pausaPedida ? 3 : estTocando, &tarefa));
  printf("[video] plano preso em %d,%d %dx%d%s\n", janX, janY, janW, janH,
         fonX >= 0 ? " (com recorte)" : "");
  fflush(stdout);
fora:
  if (!acbBindValido(bind)) printf("[video] bind abortado: sessao ou midia mudou\n");
  fflush(stdout);
  free(bind);
  __atomic_store_n(&bindVivo, 0, __ATOMIC_RELEASE);
  return NULL;
}

// See the comment in lerEvento (#111). It only does something when a crop is ALREADY applied on this media; the path is the same
// one video_janela_fonte would use.
static void recorteNoPrimeiroQuadro(void) {
  if (fonX < 0 || !ligado || !midia[0]) return;
  if (expWin[0] && sdlExpRecorte) {
    SDL_Rect org, src, dst;
    int ok;
    org.x = 0; org.y = 0; org.w = vidW > 0 ? vidW : 1920; org.h = vidH > 0 ? vidH : 1080;
    src.x = fonX; src.y = fonY; src.w = fonW; src.h = fonH;
    dst = escDst(dstX, dstY, dstW, dstH);
    ok = sdlExpRecorte(expWin, &org, &src, &dst);
    printf("[video] recorte reaplicado no primeiro quadro (janela exportada) -> %d\n", ok);
    fflush(stdout);
  } else if (acb && acbJanelaCustom) {
    printf("[video] recorte reaplicado no primeiro quadro (acb)\n");
    video_recorte_reaplicar();
  }
}

// Defined together with the DV screen (video_dv_tela), called on load and on playing.
static void dvSilenciarTv(void);
static int eventoPayload(const char *p, unsigned minhaSessao) {
  if (minhaSessao != sessao) return 1;
  if (!p) return 1;
  // The uMS payload can come with '\n' at the end (measured on the C9 on 23/09: 4370 of the 4391 "[video] ev" lines followed by an
  // empty line). It is cut only in the log.
  // CLOCK EVENTS ARE SAMPLED IN THE LOG. currentTime arrives every ~200 ms and bufferRange/streamingInfo/subtitlePosition almost as
  // often: in the field logs of 1.4.3 they were 84% of the record, and the 200 KB of the automatic upload only covered ~4 minutes of
  // film, so what happened before the problem had already been pushed out. One of each type every 30 s is enough to know the video was
  // moving; state, error, sourceInfo and the rest stay whole.
  { static Uint32 ultimoRel[4];
    static const char *const RELOGIO[4] = {
      "\"currentTime\"", "\"bufferRange\"", "\"streamingInfo\"", "subtitlePosition"
    };
    size_t n = strlen(p);
    int k, logar = 1;
    for (k = 0; k < 4; k++)
      if (strstr(p, RELOGIO[k])) {
        Uint32 agora = SDL_GetTicks();
        if (ultimoRel[k] && agora - ultimoRel[k] < 30000) logar = 0;
        else ultimoRel[k] = agora;
        break;
      }
    if (strstr(p, "\"error") || strstr(p, "rror\"")) logar = 1;   // erro sempre sai
    while (n && (p[n - 1] == '\n' || p[n - 1] == '\r' || p[n - 1] == ' ')) n--;
    if (logar) { printf("[video] ev %.*s\n", (int)n, p); fflush(stdout); } }
  if (strstr(p, "seekDone") && seekEnvEm) {
    printf("[video] seek to %ds done in %ums\n", seekEnvAlvo, (unsigned)(SDL_GetTicks() - seekEnvEm));
    fflush(stdout);
    seekEnvEm = 0;
    nv_seek_ok(&seekRetry);
  }
  if (strstr(p, "sourceInfo")) {
    { const char *q = strstr(p, "\"seekable\":");
      srcSeekable = q ? (strncmp(q + 11, "true", 4) == 0) : -1;
      q = strstr(p, "\"trickable\":");
      srcTrickable = q ? (strncmp(q + 12, "true", 4) == 0) : -1; }
    const char *q;
    nAudio = nLeg = 0;
    vidAtmos = 0;
    // Empty strings/arrays mean no tracks. Stay inside each track array so
    // the following videoTrackInfo cannot be mistaken for audio.
    q = js_array(p, NULL, "audioTrackInfo");
    if (q) {
      const char *o = q;
      while (o && *o == '{' && nAudio < NV_FAIXA_MAX) {
        const char *fo = js_fim(o);
        if (!fo) break;
        VideoFaixa *f = &faixaAudio[nAudio];
        char cod[16] = "", ch[8] = "", imm[16] = "";
        memset(f, 0, sizeof *f);
        f->numero = nAudio;
        f->stream_index = -1; f->stream_id = -1;
        { const char *l = strstr(o, "\"language\":\"");
          if (l && (!fo || l < fo)) {
            size_t k = 0; l += 12;
            while (*l && *l != '"' && k + 1 < sizeof f->idioma) f->idioma[k++] = *l++;
            f->idioma[k] = 0;
            if (!strcmp(f->idioma, "(null)")) f->idioma[0] = 0;
          } }
        { const char *c2 = strstr(o, "\"codec\":\"");
          if (c2 && (!fo || c2 < fo)) {
            size_t k = 0; c2 += 9;
            while (*c2 && *c2 != '"' && k + 1 < sizeof cod) cod[k++] = *c2++;
            cod[k] = 0;
          } }
        snprintf(f->codec, sizeof f->codec, "%s", cod);
        f->canais = (int)js_num(o, fo, "channels", 0);
        { const char *m = strstr(o, "\"immersive\":\"");
          if (m && (!fo || m < fo)) {
            size_t k = 0; m += 13;
            while (*m && *m != '"' && k + 1 < sizeof imm) imm[k++] = *m++;
            imm[k] = 0;
            if (!strcasecmp(imm, "ATMOS")) vidAtmos = 1;
          } }
        { double c3 = numeroDe(o, "\"channels\":");
          if (c3 == 6) snprintf(ch, sizeof ch, "5.1");
          else if (c3 == 8) snprintf(ch, sizeof ch, "7.1");
          else if (c3 == 2) snprintf(ch, sizeof ch, "2.0"); }
        // TRANSLATE THE PART BEFORE ASSEMBLING: "Português  ·  5.1" never matches any key of the table (varredura-i18n.py, port 2), so the
        // label stayed in Portuguese even with the app in English whenever there was a channel or Atmos next to the language. i18n() here,
        // snprintf after, as the already fixed screens do.
        // #293: with the codec known, the bottom line is "E-AC-3 5.1 Atmos"; without it, what it always was ("Atmos 5.1" / "5.1").
        { char ai[40];
          if (audioinfo_texto(cod, f->canais, !strcasecmp(imm, "ATMOS"), ai, sizeof ai))
            snprintf(f->rotulo, sizeof f->rotulo, "%s  \xc2\xb7  %s",
                     f->idioma[0] ? i18n(ling_nome(f->idioma)) : i18n("Faixa"), ai);
          else
            snprintf(f->rotulo, sizeof f->rotulo, "%s%s%s%s%s",
                     f->idioma[0] ? i18n(ling_nome(f->idioma)) : i18n("Faixa"),
                     imm[0] ? "  \xc2\xb7  " : (ch[0] ? "  \xc2\xb7  " : ""),
                     imm[0] ? "Atmos" : "",
                     (imm[0] && ch[0]) ? " " : "", ch); }
        nAudio++;
        o = js_prox(fo);
      }
    }
    // DIAGNOSTIC: dumps the RAW sourceInfo once per title. The TV does not return a subtitle language for the owner's files (all come out
    // as "Legenda N"), and without seeing the real JSON any fix is a guess, it may be another field name, or the pipeline may simply not
    // tag them. Read with: sshpass ... scp root@TV:/tmp/nuvio-faixas.json .
    { static int despejou;
      if (!despejou) {
        FILE *fd = fopen("/tmp/nuvio-faixas.json", "w");
        if (fd) { fputs(p, fd); fclose(fd); despejou = 1; }
      } }

    q = js_array(p, NULL, "subtitleTrackInfo");
    if (q) {
      const char *o = q;
      while (o && *o == '{' && nLeg < NV_FAIXA_MAX) {
        const char *fo = js_fim(o);
        if (!fo) break;
        VideoFaixa *f = &faixaLeg[nLeg];
        memset(f, 0, sizeof *f);
        f->numero = (int)numeroDe(o, "\"trackNum\":");
        // Resolved only when the MKV header arrives (lerMkv). The memset above would leave 0, which is a VALID ordinal: the first subtitle.
        f->ordinalMkv = -1;
        { const char *l = strstr(o, "\"language\":\"");
          if (l && (!fo || l < fo)) {
            size_t k = 0; l += 12;
            while (*l && *l != '"' && k + 1 < sizeof f->idioma) f->idioma[k++] = *l++;
            f->idioma[k] = 0;
            if (!strcmp(f->idioma, "(null)")) f->idioma[0] = 0;
          } }
        // Arquivo sem etiqueta de idioma e o caso comum em MKV de release.
        // Numerar e honesto; inventar "Ingles" seria pior.
        if (f->idioma[0])
          snprintf(f->rotulo, sizeof f->rotulo, "%s", i18n(ling_nome(f->idioma)));
        else
          snprintf(f->rotulo, sizeof f->rotulo, i18n("Legenda %d"), f->numero + 1);
        nLeg++;
        o = js_prox(fo);
      }
    }
    printf("[video] faixas: audio=%d legenda=%d atmos=%d\n", nAudio, nLeg, vidAtmos);
    fflush(stdout);

    if (dtsNativePending) {
      int match = -1, matches = 0;
      for (int i = 0; i < nAudio; i++) {
        const VideoFaixa *f = &faixaAudio[i];
        if (!strcasecmp(f->codec, dtsNativeTarget.codec) &&
            (!dtsNativeTarget.idioma[0] || ling_casa(f->idioma, dtsNativeTarget.idioma)) &&
            (!dtsNativeTarget.canais || f->canais == dtsNativeTarget.canais)) {
          match = i; matches++;
        }
      }
      dtsNativePending = 0;
      if (matches == 1) { audioAoCarregar = match; video_escolher_audio(match); }
      else {
        falhou = 1;
        ack_publicar();
        snprintf(erroTexto, sizeof erroTexto, "Cannot safely identify the selected native audio track");
        return 1;
      }
    }

    // THE AUDIO ORDER (audioescolha.h): the one chosen by hand in this playback, the preferred language, the second, the original; in each
    // language, the one that is not DTS/TrueHD first (DTS that the TV refuses is converted, see audioNaoSup). With no rule deciding, NOTHING
    // is changed: the pipeline's choice (track 0) is better than one swapped on a guess; whoever wants another opens the track sheet.
    if (nAudio > 1) {
      AudioCand c[NV_FAIXA_MAX];
      int i, o, k;
      memset(c, 0, sizeof c);   // Casa (17/12/2026): fields added to AudioCand start at "not known"
      for (i = 0; i < nAudio; i++) {
        c[i].idioma = faixaAudio[i].idioma; c[i].codec = faixaAudio[i].codec;
        c[i].rotulo = faixaAudio[i].rotulo; c[i].canais = faixaAudio[i].canais;
        c[i].dts = audioesc_dts_truehd(faixaAudio[i].codec, faixaAudio[i].rotulo); c[i].pode = 1;
        c[i].numero = faixaAudio[i].numero;
      }
      k = audioesc_escolher(c, nAudio, &o);
      if (k >= 0 && k != audioAtual) {
        printf("[video] audio pela ordem (%s): %s (faixa %d de %d)\n", audioesc_origem_nome(o),
               faixaAudio[k].rotulo, k + 1, nAudio);
        fflush(stdout);
        // Direct, and not through audioAoCarregar: that field belongs to RECOVERY (dead pipeline) and overwriting it here would erase the track the
        // person had chosen before the drop. sourceInfo arrives with the pipeline already loaded, so selectTrack applies right now.
        if (audioAoCarregar < 0) video_escolher_audio(k);
      }
    }

    // THE PIPELINE DOES NOT GIVE THE SUBTITLE LANGUAGE. Measured on this TV, on a file with 43 subtitles: audioTrackInfo comes with "en"/"es"/"fr"/"it"
    // and EVERY entry of subtitleTrackInfo comes with "language":"(null)". There is no other field there: the information does not leave the
    // pipeline, and the list became "Legenda 1..43", which helps nobody choose.
    //
    // The way to know it is to read the file itself, which is what the browser does for free in the web app. It starts a thread that downloads the
    // first 2 MB by Range and reads the Matroska Tracks element; when it returns, it matches by ordinal (mkv_casar_legendas) and rewrites the labels.
    // It does not block playback: if it fails, or if the file is not an MKV, what was already there stays.
    { int faltando = 0, i;
      for (i = 0; i < nLeg; i++) if (!faixaLeg[i].idioma[0]) faltando = 1;
      // ONLY NOTES. The trigger is video_bombear, when the buffer is healthy, the probe competes with the playback itself (same connection, same server),
      // and the sourceInfo arrives precisely at the worst moment, with the pipeline still filling the buffer. MEASURED on the TV: buffer short 1.6 s
      // after the read, dropping to 2.8 s and taking 9 s to recover.
      //
      // The subtitle language is in no hurry: it only matters when the owner opens the track sheet.
      // MP4 never has Matroska Tracks: probing is guaranteed wasted traffic, and it goes out on the SAME connection as the video.
      // The SAME download also brings the CHAPTERS, and the credits marker (creditosNomeado -> video_creditos) comes from them. Tying the probe to the
      // subtitle language left every MKV WITHOUT a subtitle track (nLeg==0, `faltando` stays 0) with no marker: without a marker, the next-episode card
      // falls back to the rule of the last 2 minutes and comes up before the credits, #34, back as #73. Tizen always probed every MKV (video_tizen.c:
      // mkvPendente = !fonteMp4), and that is why the card gets it right there.
      if (!fonteMp4 && !nv_url_e_mp4(urlAtual)) mkvPendente = 1;
      else if (faltando) marco("mkv: fonte e MP4, sonda dispensada"); }
  }

  if (strstr(p, "videoInfo")) {
    viuVideo = 1;   // closes the DV fallback deadline
    double v;
    v = numeroDe(p, "\"width\":");      if (v > 0) vidW = (int)v;
    v = numeroDe(p, "\"height\":");     if (v > 0) vidH = (int)v;
    // The real frame arrived differently from what the exported window received as origin (#158): reapplies it, without a source crop (that one has
    // its own path).
    if (expWin[0] && fonX < 0 && expSrcW > 0 && (vidW != expSrcW || vidH != expSrcH))
      expJanelaAplicar();
    v = numeroDe(p, "\"frameRate\":");  if (v > 0) vidTaxa = (int)v;
    v = numeroDe(p, "\"bitRate\":");    if (v > 0) vidBits = (long)v;
    { const char *q = strstr(p, "\"scanType\":\"");
      if (q) { const char *f; q += 12; f = strchr(q, '"');
        if (f && f - q < (int)sizeof vidVarredura) {
          memcpy(vidVarredura, q, f - q); vidVarredura[f - q] = 0; } } }
    { const char *q = strstr(p, "\"hdrType\":\"");
      if (q) { const char *f; q += 11; f = strchr(q, '"');
        if (f && f - q < (int)sizeof vidHdr) {
          memcpy(vidHdr, q, f - q); vidHdr[f - q] = 0;
          // Together with what the SOURCE claimed. Alone, hdrType does not answer the question that matters in MKV: "we asked for Dolby Vision and the TV
          // delivered Dolby Vision, or did it downgrade to HDR10?". Reports from outside (Kodi, Plex, UMS) say that webOS triggers native DV on MP4 profiles
          // 5 and 8 and falls back to HDR10 in Matroska; this line is what lets us confirm or deny that on THIS TV, with a measurement instead of hearsay.
          printf("[video] HDR do pipeline: %s (fonte afirmava DV=%d)\n",
                 vidHdr, dvPedido);
          // It goes to the MARKERS too, which are readable on the device: the stdout of the app launched by applicationManager does not reach anywhere, and that
          // is why this measurement, the only one that answers whether the TV honored or downgraded the Dolby Vision, only existed in theory.
          { char m[64];
            snprintf(m, sizeof m, "hdr do pipeline: %s (fonte DV=%d)",
                     vidHdr, dvPedido);
            marco(m); } } } }
    // The Nuvio web app that plays correctly passes these values through unchanged. For DolbyVision it omits both blocks; montarVideoData does the same.
    { double x;
#define LER_SEI(nome, dst) do { x = numeroDe(p, "\"" nome "\":"); if (x >= 0) dst = (long)x; } while (0)
      LER_SEI("displayPrimariesX0", seiX0); LER_SEI("displayPrimariesX1", seiX1);
      LER_SEI("displayPrimariesX2", seiX2); LER_SEI("displayPrimariesY0", seiY0);
      LER_SEI("displayPrimariesY1", seiY1); LER_SEI("displayPrimariesY2", seiY2);
      LER_SEI("whitePointX", seiBrancoX); LER_SEI("whitePointY", seiBrancoY);
      LER_SEI("minDisplayMasteringLuminance", seiMinLum);
      LER_SEI("maxDisplayMasteringLuminance", seiMaxLum);
      LER_SEI("maxContentLightLevel", seiMaxCLL);
      LER_SEI("maxPicAverageLightLevel", seiMaxFALL);
#undef LER_SEI
      x = numeroDe(p, "\"colorPrimaries\":"); if (x >= 0) vuiPrim = (int)x;
      x = numeroDe(p, "\"transferCharacteristics\":"); if (x >= 0) vuiTrans = (int)x;
      x = numeroDe(p, "\"matrixCoeffs\":"); if (x >= 0) vuiMatriz = (int)x;
    }
  }
  if (strstr(p, "loadCompleted")) {
    marco("video loadCompleted");
    // ORDER: tracks first, position after. Switching tracks restarts the decode in the pipeline; doing it AFTER the seek would throw the position away.
    if (audioAoCarregar >= 0) {
      int a2 = audioAoCarregar; audioAoCarregar = -1;
      video_escolher_audio(a2);
    }
    if (legUrlAoCarregar[0]) {
      char u[1024];
      snprintf(u, sizeof u, "%s", legUrlAoCarregar);
      legUrlAoCarregar[0] = 0; legAoCarregar = -1;
      video_legenda_externa(u);
    } else if (legAoCarregar >= 0) {
      int l2 = legAoCarregar; legAoCarregar = -1;
      video_escolher_legenda(l2);
    } else if (recarregarPausa >= 0) {
      video_escolher_legenda(-1);
    }
    if (recarregarPausa >= 0) {
      // Zero is also a valid point. The manual request uses the clock that came from the TV, without confusing a seek still pending with the position on screen.
      double alvo = posAoCarregar;
      posAoCarregar = 0.0;
      seekAlvo = alvo;
      seekAgora(alvo);
    } else if (posAoCarregar > 1.0) {
      double alvo = posAoCarregar, entrada = dvEntradaSeg;
      posAoCarregar = 0.0;
      video_buscar(alvo);
      dvEntradaSeg = entrada;   // recarga interna: o ponto de partida nao muda
      marco("retomado apos queda do pipeline");
    }
    // The pipeline is new: the subtitle style does not survive the previous load.
    aplicarEstilo();
    pronto = 1;
    if (recarregarPausa >= 0) {
      int pausado = recarregarPausa;
      recarregarPausa = -1;
      if (pausado) video_pausar(1);
    }
    dvSilenciarTv();   // the DV screen covers this HDR10: no sound (dvtela.h)
    if (cronPediu && !cronLoad) {
      cronLoad = 1;
      printf("[video] load->loadCompleted %lums\n", msDesdePedido());
    }
    // The ACB bind goes to a thread of its own WITH PAUSES between the steps. Measured reason: each AcbAPI call is asynchronous (the service answers over the bus),
    // and firing everything in sequence made setMediaVideoData arrive before register finished: the service answered "piplineID key Error!!", stopped the
    // sequence and never sent stopMute. Without stopMute the video stays muted: black screen with normal audio.
    // It is PER SESSION, not once per process: without this, the second playback inherits an ACB pointing at the dead mediaId of the previous one.
    if (acb && midia[0]) bindPendente = 1;
  }
  if (strstr(p, "bufferRange")) {
    double e = numeroDe(p, "\"endTime\":");
    if (e >= 0) bufferSeg = e;
  }
  // PAUSE FOR LACK OF DATA. The owner reported "it keeps pausing" and the milestones recorded NOTHING, because filling and emptying the buffer generates no event
  // on this side, and a pause like that does not go through `paused` or through an error. Without this, the only thing left is guessing.
  //
  // It stamps how much buffer there was at the moment: the number that separates "the source does not deliver" from "the decoder choked".
  if (strstr(p, "bufferingStart")) {
    char m[64];
    // ONLY the FIRST of a sequence stamps. uMS repeats bufferingStart until it fills; restarting the clock on every repeat would give an eternal "stalled for 0 ms",
    // which is exactly the case we want to detect.
    if (!bufferandoDesde) bufferandoDesde = SDL_GetTicks();
    snprintf(m, sizeof m, "buffering INICIO (buffer %+.1fs a frente)",
             bufferSeg - posSeg);
    marco(m);
  }
  if (strstr(p, "bufferingEnd")) {
    char m[64];
    bufferandoDesde = 0;
    snprintf(m, sizeof m, "buffering FIM (buffer %+.1fs a frente)",
             bufferSeg - posSeg);
    marco(m);
  }
  if (strstr(p, "playing")) {
    pausaConfirmada = 0;
    tocando = 1;
    dvSilenciarTv();
    if (acb && midia[0]) {
      long tarefa = 0;
      // WITH A SOURCE CROP, reapplies the crop, and not the plain window. The plain window on top of the crop returned the whole frame: the trailer (trailer.c)
      // asked for the zoom before `playing`, this line undid it, and the black bar came back (owner, 20/09/2026: "but it is with the bar").
      if (fonX >= 0 && acbJanelaCustom) {
        SDL_Rect d = escDst(dstX, dstY, dstW, dstH);
        acbJanelaCustom(acb, fonX, fonY, fonW, fonH, d.x, d.y, d.w, d.h,
                        (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &tarefa);
        printf("[video] recorte reaplicado com o fluxo ja tocando\n");
      } else {
        SDL_Rect d = escDst(janX, janY, janW, janH);
        acbJanela(acb, d.x, d.y, d.w, d.h,
                  (janX == 0 && janY == 0 && janW == 1920 && janH == 1080), &tarefa);
        printf("[video] janela reaplicada com o fluxo ja tocando\n");
      }
      fflush(stdout);
    }
  }
  if (strstr(p, "paused")) {
    // It only stamps when WE did NOT pause: an owner's pause is expected, a pause coming from the pipeline is the defect.
    if (tocando && !pausaPedida) marco("pausado PELO PIPELINE");
    tocando = 0;
    pausaConfirmada = pausaPedida;
  }
  if (strstr(p, "endOfStream")) { tocando = 0; terminou = 1; marco("endOfStream"); }

  // PIPELINE ERROR. There was no handling at all: when uMS refused a seek or lost the source, the app simply stopped and nobody knew why, "I skipped
  // and it did not continue anymore" is exactly the shape of that silence. There is nothing to fix without knowing the cause, and the cause comes in
  // the event itself.
  // REAL ERROR, and not "errorCode: 0".
  //
  // The first version stamped everything that had `errorCode`, and uMS sends that field in a NORMAL response, the milestones filled up with
  // `pipeline erro: errorText":"No Error"`, which is noise hiding the signal.
  if (strstr(p, "errorText") && !strstr(p, "\"No Error\"")) {
    const char *q = strstr(p, "errorText");
    char m[96];
    snprintf(m, sizeof m, "pipeline erro: %.60s", q);
    { char *n2; for (n2 = m; *n2; n2++) if (*n2 == '\n' || *n2 == '\r') *n2 = ' '; }
    marco(m);
    // Kept for the screen (video_erro_texto): code and text, without the rest of the JSON. "40403 server error:40403" is what record 4958 (#158) brought
    // on the channel that the provider labeled "Media Not Found".
    { double cod = numeroDe(p, "\"errorCode\":");
      const char *t = strstr(p, "errorText\":\"");
      char txt[72] = "";
      if (t) {
        const char *f;
        t += 12;
        f = strchr(t, '"');
        if (f && f - t < (int)sizeof txt) { memcpy(txt, t, (size_t)(f - t)); txt[f - t] = 0; }
      }
      snprintf(erroTexto, sizeof erroTexto, "%.0f %s", cod >= 0 ? cod : 0.0, txt); }
    // DESTROYED PIPELINE. Measured twice on the owner's TV: ~71 s after a skip, uMS answers "com.webos.pipeline.<id> is not running" and the video simply
    // stops, the app did NOTHING, and that is what it described as "I skipped and it did not continue anymore".
    //
    // It reloads the same source and goes back to where it was. It is not a fix for the CAUSE (the pipeline dies because of something between the seek and the
    // debrid source, which this side does not see), but it does not leave the owner on a frozen screen.
    // UNSUPPORTED AUDIO IS NOT A DEAD SOURCE. MEASURED in record 1545 (webOS 5, 1.4.0, 2160p HDR10 MKV with EAC3 6ch): uMS sends errorCode 200
    // "Audio Codec Not Supported" and carries on, loadCompleted, currentTime moving on up to 1946 s. Marking `falhou` here made the channel watchdog skip
    // the source and the trailer give up for dead while the image played; and the person, with no sound, got no explanation. Now it is a warning: the
    // player shows that this source's audio does not play on this TV.
    if (js_num(p, NULL, "errorCode", -1) == 200) {
      audioNaoSup = 1;
      marco("audio nao suportado pela TV (errorCode 200): video segue");
    } else
    if (strstr(p, "is not running") && urlAtual[0] && !recuperando) {
      tocando = 0;
      recuperando = 1;
      retomarEm = posSeg;
      // KEEPS THE CHOICES. Position alone is not enough: the new pipeline is born with track 0 and the subtitle off.
      audioAoCarregar = audioAtual;
      legAoCarregar   = legAtual;
      snprintf(legUrlAoCarregar, sizeof legUrlAoCarregar, "%s", legUrlAtual);
      marco("pipeline morreu: recarregando");
    } else if (nv_seek_e_recusa(js_num(p, NULL, "errorCode", -1), strstr(p, "seek Failure") != NULL)) {
      // A REFUSED SEEK IS NOT A DEAD SOURCE (#246, record 54650): it tries again after a wait and, once exhausted, keeps playing from where it is.
      unsigned w = nv_seek_recusado(&seekRetry);
      if (w) {
        char m2[64];
        seekRetryEm = (SDL_GetTicks() + w) | 1;
        snprintf(m2, sizeof m2, "seek recusado: nova tentativa %d/%d em %u ms",
                 seekRetry.falhas, NV_SEEK_MAX, w);
        marco(m2);
      } else {
        seekRetryEm = 0; seekEnvEm = 0;
        marco("seek recusado: desistiu, segue tocando de onde esta");
      }
    } else if (!recuperando) {
      // Any other error: it may be the network dropping with the episode running. Whoever decides between reconnecting and `falhou` is video_bombear.
      tocando = 0;
      reconErroRede = nv_recon_rede_ums(numeroDe(p, "\"errorCode\":"));
      reconErroPend = 1;
    } else { tocando = 0; falhou = 1; }
  }
  { double v = numeroDe(p, "\"currentTime\":");
    if (v >= 0) {
      posSeg = posNativa = v / 1000.0;
      // Primeiro quadro com avanco: o numero de inicio de verdade.
      if (cronPediu && !cronQuadro && posSeg > 0.0) {
        cronQuadro = 1;
        printf("[video] load->primeiro quadro %lums\n", msDesdePedido());
        // #111 (LG 50UA73006LA, webOS 25): "starts with a black screen; changing the aspect ratio makes the image appear". Changing the aspect ratio is the ONLY thing
        // that resends the crop, because video_janela_fonte discards a request identical to the previous one. CONSISTENT WITH the firmware ignoring the crop that
        // arrived before the first frame, NOT PROVEN, there is no log from the reporter and no webOS 25 here. Reapplying the last crop now is cheap (one call) and
        // the log line says, in the next record, whether it was accepted.
        recorteNoPrimeiroQuadro();
        fflush(stdout);
      }
    } }
  { double v = numeroDe(p, "\"duration\":");
    if (v >= 0) durSeg = v / 1000.0; }
  ack_publicar();
  return 1;
}

static int aoEvento(LSHandle *h, LSMessage *m, void *u) {
  (void)h;
  return eventoPayload(lsPayload(m), (unsigned)(uintptr_t)u);
}

static int soLog(LSHandle *h, LSMessage *m, void *u) {
  (void)h; (void)u;
  printf("[video] %s\n", lsPayload(m)); fflush(stdout);
  return 1;
}

// LSCall with its OWN LSError, on the stack: this way no call shares the global ERROR with LSRegister or with another call on another thread. The failure now
// says the reason, and the message is freed (before, it stayed allocated on every refusal).
static int lsChamar(const char *uri, const char *carga, Filtro cb, void *ctx,
                    const char *rotulo) {
  union { NvLsErro e; char folga[256]; } er;
  unsigned long tok = 0;
  int ok;
  if (__atomic_load_n(&encerrando, __ATOMIC_ACQUIRE) || !bus) return 0;
  memset(&er, 0, sizeof er);
  if (lsErroIniciar) lsErroIniciar(&er);
  ok = lsCall(bus, uri, carga, cb, ctx, &tok, &er);
  if (!ok) {
    const char *nome = lsreg_nome_codigo(er.e.code);
    printf("[video] %s falhou: code=%d (%s) msg=%.200s\n", rotulo, er.e.code,
           nome ? nome : "?", er.e.message ? er.e.message : "(vazio)");
  }
  if (er.e.message && lsErroLiberar) lsErroLiberar(&er);
  return ok;
}

// LUNA CALL FOR SOMEONE OTHER THAN THE PLAYER (ondever.c: list apps, open Netflix, open the store). Same bus: the app runs as a normal user in the jail and
// cannot run luna-send (measured on the C9, 02/10: "sh: luna-send: Permission denied"); LS2 via dlopen is the door that works. One reply only
// (LSCallOneReply), delivered on the glib loop thread.
static int iniciar(int automatico);
typedef struct { void (*cb)(const char *, void *); void *ctx; } LunaPedido;
static int lunaResposta(LSHandle *h, LSMessage *m, void *u) {
  LunaPedido *p = u;
  (void)h;
  if (p) { if (p->cb) p->cb(lsPayload(m), p->ctx); free(p); }
  return 1;
}
int video_luna(const char *uri, const char *carga, void (*cb)(const char *, void *), void *ctx) {
  union { NvLsErro e; char folga[256]; } er;
  unsigned long tok = 0;
  LunaPedido *p;
  int ok;
  if (!bus) iniciar(1);
  if (!bus || !lsCallUma) { printf("[video] luna %s: bus unavailable\n", uri); fflush(stdout); return 0; }
  p = malloc(sizeof *p);
  if (!p) return 0;
  p->cb = cb; p->ctx = ctx;
  memset(&er, 0, sizeof er);
  if (lsErroIniciar) lsErroIniciar(&er);
  ok = lsCallUma(bus, uri, carga, lunaResposta, p, &tok, &er);
  if (!ok) {
    printf("[video] luna %s failed: code=%d msg=%.200s\n", uri, er.e.code,
           er.e.message ? er.e.message : "(vazio)");
    fflush(stdout);
    free(p);
  }
  if (er.e.message && lsErroLiberar) lsErroLiberar(&er);
  return ok;
}

static void chamar(const char *metodo, const char *carga, Filtro cb) {
  char uri[128];
  snprintf(uri, sizeof uri, "luna://com.webos.media/%s", metodo);
  lsChamar(uri, carga, cb, NULL, metodo);
}

// Variant for callbacks that need to know which session they belong to. The context is an integer cast to a pointer; there is no allocation to leak and no
// memory whose lifetime could end before the asynchronous reply.
static int chamarCtx(const char *metodo, const char *carga, Filtro cb,
                      void *ctx) {
  char uri[128];
  snprintf(uri, sizeof uri, "luna://com.webos.media/%s", metodo);
  return lsChamar(uri, carga, cb, ctx, metodo);
}

// Call to ANOTHER service. The source crop does NOT live in com.webos.media: it answered `Unknown method "setDisplayWindow" for category "/"`, and the list
// from `ls-monitor -i com.webos.media` confirms it is not there. The window methods belong to com.webos.service.tv.display:
//
//   "setDisplayWindow":       {"provides":["tv.management","private","tv.settings","all","public"]}
//   "setCustomDisplayWindow": idem
//
// setCustomDisplayWindow is what accepts the source together with the destination, which is the crop the zoom needs.
static void chamarEm(const char *servico, const char *metodo,
                     const char *carga, Filtro cb) {
  char uri[160], rot[160];
  snprintf(uri, sizeof uri, "luna://%s/%s", servico, metodo);
  snprintf(rot, sizeof rot, "%s/%s", servico, metodo);
  lsChamar(uri, carga, cb, NULL, rot);
}

static void protegerScreensaver(void);
static int modoLoad;   // video_modo_live_consumir do load em curso
static char cargaBufferPadrao[NV_MEDIA_URL_MAX + 4096];
static int bufferCustom;
static int aoCarregar(LSHandle *h, LSMessage *m, void *u);
static void repetirBufferPadrao(void *u) {
  bufferCustom = 0;
  printf("[video] bufferControl custom recusado, voltando ao padrao\n");
  fflush(stdout);
  chamarCtx("load", cargaBufferPadrao, aoCarregar, u);
}
static int aoCarregar(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m), *q;
  char b[256];
  unsigned minhaSessao = (unsigned)(uintptr_t)u;
  (void)h;
  printf("[video] load: %s\n", p ? p : "(nulo)"); fflush(stdout);
  if (minhaSessao != sessao) {
    printf("[video] load antigo ignorado (sessao %u, atual %u)\n",
           minhaSessao, sessao);
    // A cancelled load can still create a pipeline in uMS. Releasing this resource avoids leaving the decoder busy when the user reopens the film.
    char antigo[96] = "";
    if (p) js_texto(p, NULL, "mediaId", antigo, sizeof antigo);
    if (antigo[0] && strcmp(antigo, midia)) {
      snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", antigo);
      chamar("unload", b, soLog);
    }
    return 1;
  }
  if (p && bufferCustom) {
    char retorno[16] = "";
    js_bruto(p, NULL, "returnValue", retorno, sizeof retorno);
    if (!strcmp(retorno, "false") || js_num(p, NULL, "errorCode", 0) != 0) {
      repetirBufferPadrao(u);
      return 1;
    }
  }
  bufferCustom = 0;
  if (!p || midia[0]) return 1;
  q = strstr(p, "\"mediaId\":\"");
  if (!q) return 1;
  q += 11;
  { const char *f = strchr(q, '"');
    if (!f || f - q >= (int)sizeof midia) return 1;
    memcpy(midia, q, f - q); midia[f - q] = 0; }

  ackMidia = midia[0] != 0;
  ack_publicar();
  protegerScreensaver();
  snprintf(b, sizeof b, "{\"connectionId\":\"%s\"}", midia);
  chamar("notifyForeground", b, soLog);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", midia);
  chamarCtx("subscribe", b, aoEvento, (void *)(uintptr_t)minhaSessao);
  // Let uMS discover and select its default tracks. Selecting video index 0
  // before sourceInfo can stall TS startup on webOS 24 (#625); a successful
  // load only allocates the pipeline, so request play without selecting tracks.
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", midia);
  chamar("play", b, soLog);
  return 1;
}

static void *rodarLaco(void *u) { (void)u; loopRodar(laco); return NULL; }

// LG SCREENSAVER DURING THE FILM. The video hole composed by GL does not count as "video in full screen" for tvpower, so the remote's idle timer triggers
// the screensaver in the middle of the film (report C1, 1.7.0: every ~20 min). Undocumented API: it subscribes to registerScreenSaverRequest; when the
// screensaver is about to activate, it receives state "Active" + timestamp, and answering ack:false with the SAME timestamp cancels it. With no film playing
// we answer ack:true so as not to hold back the TV's normal screensaver.
static int protetorLigado;
// The ACK is published by the setters and events, even without drawing (#205/#428). The callback reads only the atomic snapshot; the pump stays as a fallback.
// It serializes the publishers so that a snapshot computed earlier does not overwrite a newer one. The inputs read here are atomic too.
static int ackEstado;   // bits ACK_*; __atomic sempre
#define ACK_SEGURAR   1   // filme tocando: ack:false
#define ACK_DESCANSO  2   // Nuvio rest screen: ack:false
#define ACK_MIDIA     4
#define ACK_TOCANDO   8
#define ACK_PAUSA    16
#define ACK_FIM      32
#define ACK_ERRO     64
static void ack_publicar(void) {
  static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
  int e = 0;
  pthread_mutex_lock(&mutex);
  if (ackMidia) e |= ACK_MIDIA;
  if (tocando) e |= ACK_TOCANDO;
  if (pausaPedida) e |= ACK_PAUSA;
  if (terminou) e |= ACK_FIM;
  if (falhou) e |= ACK_ERRO;
  if ((e & (ACK_MIDIA | ACK_TOCANDO | ACK_PAUSA | ACK_FIM | ACK_ERRO)) ==
      (ACK_MIDIA | ACK_TOCANDO)) e |= ACK_SEGURAR;
  else if (esmaecer_segura_protetor_tv()) e |= ACK_DESCANSO;
  __atomic_store_n(&ackEstado, e, __ATOMIC_RELEASE);
  pthread_mutex_unlock(&mutex);
}
static int aoPedidoScreensaver(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  char estado[24], ts[64], b[192];
  int e, segurar;
  (void)h; (void)u;
  if (__atomic_load_n(&encerrando, __ATOMIC_ACQUIRE) || !ligado || !bus || !p ||
      !js_texto_raiz(p, "state", estado, sizeof estado) || strcmp(estado, "Active")) return 1;
  // Preserves the token received, including when it is a string, without rounding large numbers or answering with a truncated timestamp.
  if (!js_bruto(p, NULL, "timestamp", ts, sizeof ts)) return 1;
  if (ts[0] != '"') {
    char *fim;
    if (!isdigit((unsigned char)ts[0]) && ts[0] != '-') return 1;
    strtod(ts, &fim);
    if (*fim) return 1;
  }
  e = __atomic_load_n(&ackEstado, __ATOMIC_ACQUIRE);
  segurar = (e & ACK_SEGURAR) ? 1 : (e & ACK_DESCANSO) ? 2 : 0;
  snprintf(b, sizeof b, "{\"clientName\":\"" NV_APP_ID "\",\"ack\":%s,\"timestamp\":%s}",
           segurar ? "false" : "true", ts);
  printf("[video] screensaver pedido: %s timestamp=%s midia=%d tocando=%d pausa=%d fim=%d erro=%d\n",
         segurar == 2 ? "seguro (tela de descanso do Nuvio)"
                      : segurar ? "seguro (filme tocando)" : "liberado",
         ts, !!(e & ACK_MIDIA), !!(e & ACK_TOCANDO), !!(e & ACK_PAUSA),
         !!(e & ACK_FIM), !!(e & ACK_ERRO));
  fflush(stdout);
  lsChamar("luna://com.webos.service.tvpower/power/responseScreenSaverRequest",
           b, NULL, NULL, "responseScreenSaverRequest");
  return 1;
}
static void protegerScreensaver(void) {
  if (protetorLigado || !ligado || !bus) return;
  esmaecer_protetor_publicador(ack_publicar);
  protetorLigado = lsChamar("luna://com.webos.service.tvpower/power/registerScreenSaverRequest",
           "{\"subscribe\":true,\"clientName\":\"" NV_APP_ID "\"}",
           aoPedidoScreensaver, NULL, "registerScreenSaverRequest");
}

// The ACB REQUIRES a real callback. Passing NULL is not ignored: on the first event it jumps to address 0 and the app dies with SIGSEGV at pc=0x0, far from
// the point where the NULL was written.
static void acbNotificou(long h, long tarefa, long evento,
                         long estApp, long estToca, int resposta) {
  (void)h; (void)tarefa;
  printf("[video] acb evento=%ld app=%ld toca=%ld resp=%d\n",
         evento, estApp, estToca, resposta);
  fflush(stdout);
}

/* URI sources use VIDEO (0); BUFFERSTREAM uses MSE (10), per the inspected
 * SDK and both native reference players. An explicit acb override wins.
 * Rebuild only on the main thread after the old bind has stopped, so no bind
 * can call a freed handle. Failed initialization is not retried every frame. */
static int acbConfigurarTipo(int bufferstream) {
  int alvo = tipoJogadorManual ? tipoJogador : (bufferstream ? NV_ACB_PLAYER_MSE : tipoJogador);
  if (!acbCriar || !acbIniciar) return 0;
  if (acb && acbTipoAtual == alvo) return 1;
  if (bindAtivo() || acbTipoFalhou == alvo) return 0;
  acbBindRecolher();
  if (acb) {
    if (acbFinalizar) printf("[video] acb finalize=%d\n", acbFinalizar(acb));
    acbDestruir(acb); acb = 0;
  }
  long novo = acbCriar();
  int ok = novo && acbIniciar(novo, alvo, NV_APP_ID, (void *)acbNotificou);
  printf("[video] acb tipo=%d init=%d\n", alvo, ok); fflush(stdout);
  if (!ok) {
    if (novo) { if (acbFinalizar) acbFinalizar(novo); acbDestruir(novo); }
    acbTipoAtual = -1; acbTipoFalhou = alvo; return 0;
  }
  acb = novo; acbTipoAtual = alvo; acbTipoFalhou = -1;
  printf("[video] acb sink=%d\n", acbSink(acb, tipoSink)); fflush(stdout);
  if (pronto && midia[0]) bindPendente = 1;
  return 1;
}

#define SIM(h, v, n) do { \
    *(void **)(&v) = dlsym(h, n); \
    if (!v) { printf("[video] falta %s\n", n); return 0; } \
  } while (0)

static int iniciar(int automatico);
int video_iniciar(void)      { mkvass_aceitar_imagem(1); return iniciar(0); }
int video_iniciar_auto(void) { mkvass_aceitar_imagem(1); return iniciar(1); }
int video_registro_negado(void) { return regNegado; }

static int iniciar(int automatico) {
  void *L, *G, *A;
  if (ligado) return 1;
  if (!lsreg_pode_tentar(&regEstado, SDL_GetTicks(), automatico)) {
    if (lsreg_desistiu(&regEstado) && !regAvisouDesistir) {
      regAvisouDesistir = 1;
      printf("[video] registro recusado %d vez(es) (%s): o trailer para de tentar "
             "nesta sessao; play ainda tenta\n", regEstado.falhas,
             lsreg_nome_codigo(regEstado.ultimoCodigo)
               ? lsreg_nome_codigo(regEstado.ultimoCodigo) : "?");
      fflush(stdout);
    }
    return 0;
  }
  L = dlopen("libluna-service2.so.3", RTLD_NOW);
  if (!L) L = dlopen("libluna-service2.so", RTLD_NOW);
  G = dlopen("libglib-2.0.so.0", RTLD_NOW);
  A = dlopen("libAcbAPI.so.1", RTLD_NOW);
  if (!L || !G) { printf("[video] libs: %s\n", dlerror()); return 0; }
  if (!A) {
    // webOS 5+: without the ACB, the window exported by SDL is what pins the plane. dlopen(NULL) returns the handle of the process ITSELF: libSDL2 is already
    // loaded (the binary links against it), so the symbols, when they exist, are there. A dlopen of another copy of SDL would give two states of it in the same
    // process. (RTLD_DEFAULT would do the same, but needs _GNU_SOURCE.)
    void *eu = dlopen(NULL, RTLD_NOW);
    printf("[video] sem libAcbAPI (webOS 5+): tentando janela exportada da SDL\n");
    *(void **)(&sdlExpCriar)    = dlsym(eu, "SDL_webOSCreateExportedWindow");
    *(void **)(&sdlExpJanela)   = dlsym(eu, "SDL_webOSSetExportedWindow");
    *(void **)(&sdlExpRecorte)  = dlsym(eu, "SDL_webOSExportedSetCropRegion");
    *(void **)(&sdlExpDestruir) = dlsym(eu, "SDL_webOSDestroyExportedWindow");
    // The source crop is optional (it costs the zoom, not the image), in the same way that AcbAPI_setCustomDisplayWindow is optional on the ACB path.
    if (!sdlExpRecorte) printf("[video] sem SDL_webOSExportedSetCropRegion; zoom fica indisponivel\n");
    if (!sdlExpCriar || !sdlExpJanela) {
      printf("[video] esta TV nao tem ACB nem janela exportada; sem caminho de video\n");
      return 0;
    }
    { const char *id = sdlExpCriar(0);   /* 0 = ..._TYPE_VIDEO */
      if (!id || !*id) { printf("[video] SDL_webOSCreateExportedWindow nao devolveu id\n"); return 0; }
      snprintf(expWin, sizeof expWin, "%s", id);
      printf("[video] janela exportada: %s\n", expWin); }
  }

  SIM(L, lsRegister, "LSRegister");
  SIM(L, lsAttach,   "LSGmainAttach");
  SIM(L, lsCall,     "LSCall");
  SIM(L, lsPayload,  "LSMessageGetPayload");
  // Soft: without them the error just stays without `magic` and without being freed, as it was before.
  *(void **)(&lsErroIniciar) = dlsym(L, "LSErrorInit");
  *(void **)(&lsErroLiberar) = dlsym(L, "LSErrorFree");
  // Soft like acbJanelaCustom: it is only used to clean up a registration halfway; a missing symbol in a lib must not cost the whole video.
  *(void **)(&lsUnregister) = dlsym(L, "LSUnregister");
  *(void **)(&lsCallUma) = dlsym(L, "LSCallOneReply");
  SIM(G, loopNovo,   "g_main_loop_new");
  SIM(G, loopRodar,  "g_main_loop_run");
  SIM(G, loopParar,  "g_main_loop_quit");
  SIM(G, loopAgendar, "g_idle_add_full");
  if (A) {
  SIM(A, acbCriar,    "AcbAPI_create");
  SIM(A, acbIniciar,  "AcbAPI_initialize");
  SIM(A, acbSink,     "AcbAPI_setSinkType");
  SIM(A, acbMidia,    "AcbAPI_setMediaId");
  SIM(A, acbEstado,   "AcbAPI_setState");
  SIM(A, acbJanela,   "AcbAPI_setDisplayWindow");
  // Does NOT use SIM: if this TV's lib lacks the symbol, the app carries on without zoom instead of not starting. The crop is useful, but it is not worth the whole app.
  *(void **)(&acbJanelaCustom) = dlsym(A, "AcbAPI_setCustomDisplayWindow");
  if (!acbJanelaCustom) printf("[video] sem AcbAPI_setCustomDisplayWindow; zoom fica indisponivel\n");
  SIM(A, acbDestruir, "AcbAPI_destroy");
  *(void **)(&acbFinalizar) = dlsym(A, "AcbAPI_finalize");
  SIM(A, acbConectar, "AcbAPI_connectDass");
  SIM(A, acbVideoData, "AcbAPI_setMediaVideoData");
  // Does NOT use SIM, for the same reason as AcbAPI_setCustomDisplayWindow above. The webosbrew firmware dumps show AcbAPI_setMediaAudioData missing on
  // webOS 3.4.0 (W16N, 2016) and present on 3.9.2 and 4.10. With SIM, the missing symbol brought down the whole video_iniciar() and the 2016 TV was left with NO
  // video path at all because of a diagnostic printf.
  *(void **)(&acbAudioData) = dlsym(A, "AcbAPI_setMediaAudioData");
  if (!acbAudioData) printf("[video] sem AcbAPI_setMediaAudioData; seguindo sem ele\n");
  }

  // The NAME MUST MATCH the pattern of the app's LS2 role (allowedNames: "com.webos.media.client.*"). Any other name is refused by the hub and nothing after that happens.
  //
  // The fixed name is what uMS expects day to day. After a deploy that kills the process without video_encerrar(), the hub still holds this name for a while, and the
  // new start falls into "LSRegister recusado" forever on the fixed name. The suffix with the PID is the same allowed pattern and frees the trailer/player without
  // waiting for the hub to release the ghost registration.
  //
  // The alternative name is still tried on any refusal: it is not known with which code the deploy case (which motivated the suffix) was refused, because the log did not read the code
  // properly. What limits the cost is the policy above.
  bus = NULL;
  erroLimpar();
  if (!lsRegister(NV_LS_MEDIA_CLIENT, &bus, ERRO)) {
    char alt[160];
    logErroLs("LSRegister nome fixo recusado");
    snprintf(alt, sizeof alt, "%s.%d", NV_LS_MEDIA_CLIENT, (int)getpid());
    printf("[video] tentando %s\n", alt);
    bus = NULL;
    erroLimpar();
    if (!lsRegister(alt, &bus, ERRO)) {
      int cod = ERRO_U.e.code;
      logErroLs("LSRegister recusado");
      if (!regEstado.falhas) logContextoLs();
      lsreg_falhou(&regEstado, cod, SDL_GetTicks());
      if (cod == LSR_PERMISSION) regNegado = 1;
      erroLimpar();
      bus = NULL;
      return 0;
    }
  }
  if (!laco) laco = loopNovo(NULL, 0);
  erroLimpar();
  if (!lsAttach(bus, laco, ERRO)) {
    logErroLs("attach falhou");
    // Gives the name back to the hub: without this the registration stays stuck and the NEXT attempt of video_iniciar falls into "LSRegister recusado" forever.
    erroLimpar();
    if (lsUnregister) lsUnregister(bus, ERRO);
    erroLimpar();
    bus = NULL;
    lsreg_falhou(&regEstado, 0, SDL_GetTicks());
    return 0;
  }
  erroLimpar();
  lsreg_deu_certo(&regEstado);
  regNegado = 0;
  // Own loop: LS2 requires a spinning GMainLoop, and spinning it on the draw loop would cost frames. The responses arrive on this thread and only touch simple variables,
  // read by the draw without a lock.
  __atomic_store_n(&encerrando, 0, __ATOMIC_RELEASE);   // reinicio pos-encerrar
  if (pthread_create(&fio, NULL, rodarLaco, NULL) != 0) {
    // Without the loop thread no response arrives. It undoes the registration so as not to leave the name stuck in the hub (video_encerrar only joins with ligado==1,
    // and ligado==1 only exists with the thread running).
    printf("[video] fio do laco nao nasceu\n");
    if (lsUnregister) { erroLimpar(); lsUnregister(bus, ERRO); erroLimpar(); }
    bus = NULL;
    return 0;
  }

  if (A) {
    lerAjustesAcb();
    acbConfigurarTipo(0);
  }
  ligado = 1;
  ack_publicar();
  printf("[video] pronto (webOS %d, acb=%ld, janela=%s)\n",
         webosMaior(), acb, expWin[0] ? expWin : "-");
  fflush(stdout);
  // REST SCREEN (esmaecer.h): the TV's screensaver request is now answered right away, and not only on the first film. Without the Nuvio rest screen, the answer stays
  // ack:true (the TV's own comes in as always).
  protegerScreensaver();
  return 1;
}

// --- automatic Dolby Vision fallback ---------------------------------------
//
// MEASURED on the OLED65C9, two DV files in MKV:
//   file A: without DolbyHdrInfo it plays as HDR10; WITH the block Dolby Vision engages.
//   file B: without the block it plays normally (HDR10, with image); WITH the block ONLY THE AUDIO remains, and the pipeline never reports videoInfo.
// Tested 8/"single" and 7/"dual" on file B: both break the same way.
// Since we do not demux, there is no way to know beforehand which of the two cases the source falls into: declaring blind wins DV on one file and loses the IMAGE
// on the other, which is a bad trade. So the declaration becomes a BET WITH A DEADLINE: if the pipeline does not report videoInfo within NV_DV_PRAZO_MS, it reloads the
// same URL without the block. The cost is a few seconds on the file that does not accept it; the gain is never being left without an image because of a claim of ours.
#define NV_DV_PRAZO_MS 7000


// --- subtitle language read from the file itself -----------------------------
// See the note at the trigger point, right below the sourceInfo parse.
// START OF THE CREDITS, in seconds, or 0 when the file does not say.
//
// It comes from the final chapter of the Matroska, read in the SAME 320 KB download that already looked for the tracks. It is the "correct marker" that was missing:
// without it, when the credits start they can only be guessed, and the guess is off by minutes, too early steals the ending, too late shows up with the credits already rolling.
// There are two values, not one: the NAMED one is conclusive as soon as it is read; the POSITIONAL one depends on the duration, which is almost always still 0 when the
// header finishes being read (the MKV thread runs together with the video session opening). Fixing the positional one there would give 0 always, and the rule
// would exist without ever being valid.
static double creditosNomeado;   // chapter identified as credits
static double creditosUltimo;    // inicio do ultimo capitulo, seja qual for

double video_creditos(void) {
  double dur;
  if (creditosNomeado > 1.0) return creditosNomeado;
  dur = video_duracao();
  // The last chapter only counts as credits if it starts in the last quarter: on a disc with a chapter every five minutes, the last one is just any scene.
  if (creditosUltimo > 1.0 && dur > 1.0 && creditosUltimo > dur * 0.75)
    return creditosUltimo;
  return 0.0;
}

/* LG can omit an unsupported audio track entirely from sourceInfo. Recover
 * its identity only when the file has a single audio track; a filtered list
 * with several tracks does not tell us which one native playback selected. */
static void completarAudioMkv(const MkvFaixa *fx, int n) {
  const MkvFaixa *audio = NULL;
  int count = 0;
  for (int i = 0; i < n; i++) {
    if (fx[i].tipo == 2) { audio = &fx[i]; count++; }
  }
  if (count != 1 || nAudio > 1 || (nAudio && faixaAudio[0].codec[0])) return;
  VideoFaixa *f = &faixaAudio[0];
  if (!nAudio) {
    memset(f, 0, sizeof *f);
    f->stream_index = f->stream_id = -1;
    f->ordinalMkv = 0;
    audioAtual = 0;
  }
  snprintf(f->codec, sizeof f->codec, "%s", !strncmp(audio->codec, "A_DTS", 5) ? "dts" : audio->codec);
  if (!f->idioma[0] && strcmp(audio->idioma, "und"))
    snprintf(f->idioma, sizeof f->idioma, "%s", audio->idioma);
  if (!f->canais) f->canais = audio->canais;
  snprintf(f->rotulo, sizeof f->rotulo, "%s", audio->nome[0] ? audio->nome : audio->codec);
  nAudio = 1;
  printf("[dts] MKV recovered single audio track: codec=%s channels=%d\n", f->codec, f->canais);
  fflush(stdout);
}

static void *lerMkv(void *arg) {
  MkvFaixa fx[MKV_MAX_FAIXAS];
  MkvCap   caps[MKV_MAX_CAPS];
  char url[sizeof urlAtual];
  int n, i, j, casou = 0, nCaps = 0;
  (void)arg;

  snprintf(url, sizeof url, "%s", urlAtual);

  // PRE-FETCH (#92, v1.4.7): the start of the file has already been read BEFORE the video by mkvass. It serves here without one more request over the network ,
  // with the video playing and on the same CDN, which is exactly when the complaining one refused.
  n = 0;
  { unsigned char *cab = NULL; long cabN = 0;
    if (mkvass_cabecalho(url, &cab, &cabN)) {
      n = mkv_faixas_do_trecho(cab, cabN, fx, MKV_MAX_FAIXAS, caps, MKV_MAX_CAPS, &nCaps);
      printf("[mkv] sonda pelo trecho da pre-busca (%ld bytes, sem rede): %d faixa(s)%s\n", cabN, n,
             n > 0 ? "" : " — Tracks nao coube, vai a rede");
      fflush(stdout);
      // Tracks in the window but Chapters outside it: ONE Range through the SeekHead.
      if (n > 0 && nCaps == 0) nCaps = mkv_capitulos_alem(url, cab, cabN, caps, MKV_MAX_CAPS, NULL);
      // #483: Tracks beyond the window and a SeekHead that says where, ONE Range instead of downgrading 320 KB with the video playing.
      if (n < 1) n = mkv_tracks_alem(url, fx, MKV_MAX_FAIXAS, NULL);
      free(cab);
    } }
  if (n < 1) n = mkv_faixas_e_caps(url, fx, MKV_MAX_FAIXAS, caps, MKV_MAX_CAPS, &nCaps);
  // The 320 KB stretch itself may have read the SeekHead without reaching the Tracks.
  if (n < 1) n = mkv_tracks_alem(url, fx, MKV_MAX_FAIXAS, NULL);
  if (nCaps > 0) {
    creditosNomeado = mkv_creditos_nomeados(caps, nCaps);
    creditosUltimo  = mkv_creditos_ultimo(caps, nCaps);
    printf("[mkv] %d capitulos; creditos nomeados em %.0fs, ultimo \"%s\" em %.0fs\n",
           nCaps, creditosNomeado, caps[nCaps - 1].nome, creditosUltimo);
    fflush(stdout);
    capmkv_aplicar(caps, nCaps);   // abertura/creditos/previa do arquivo -> modulo de intro
  }
  if (n < 1) {
    // Without this, the only signal was a stdout line, which on the TV does not reach anywhere, and the list stayed at "Legenda 1, Legenda 2" with nobody knowing
    // whether the file is not an MKV, whether the Range failed, or whether the header goes past the 2 MB we downloaded.
    marco("mkv: nenhuma faixa lida (nao e MKV, ou Range falhou)");
    // BYTES ARRIVED AND THEY ARE NOT MATROSKA (MP4 "ftyp", MPEG-TS 0x47...): a definitive answer, not a network failure. C9, 2.0.3: an MP4 with a URL without an extension
    // went through the 3 new attempts (3/8/20 s) with the DV screen up for ~50 s. No DV for this source; dvPronto() returns the HDR10 to the starting point and the screen
    // leaves on the next frame.
    { int cont = mkv_ultimo_contentor();
      if (mkv_contentor_definitivo(cont) && mkvFioSessao == __atomic_load_n(&sessao, __ATOMIC_ACQUIRE) &&
          !strcmp(url, urlAtual)) {
        char m[96];
        printf("[mkv] nao e Matroska (%s no comeco do arquivo): sem nova tentativa\n",
               mkv_contentor_nome(cont));
        fflush(stdout);
        snprintf(m, sizeof m, "mkv: nao e Matroska (%s), sem nova tentativa", mkv_contentor_nome(cont));
        marco(m);
        mkvNaoMkv = 1; dvSondado = 1;
        fioMkvVivo = 0; return NULL;
      } }
    // A probe failure is not "not an MKV" (C9: the TV's network was down for ~10 s right after the trigger). If DV may still be valid for THIS source, it schedules a new
    // attempt instead of setting dvSondado=1 and losing DV for the rest of the session.
    if (dvHabilitado && !fonteMp4 && !nv_url_e_mp4(url) && !dtsSessao && !dtsTentou && !dvSondado &&
        mkvFioSessao == __atomic_load_n(&sessao, __ATOMIC_ACQUIRE) && !strcmp(url, urlAtual)) {
      int tent = 0;
      unsigned espera = nv_dvsonda_falhou(&mkvRetry, &tent);
      if (espera) {
        char m[96];
        snprintf(m, sizeof m, "mkv: sonda falhou: nova tentativa %d/%d em %u ms", tent, NV_DVSONDA_MAX, espera);
        printf("[mkv] sonda falhou: nova tentativa %d/%d em %u ms\n", tent, NV_DVSONDA_MAX, espera);
        fflush(stdout);
        marco(m);
        snprintf(mkvRetryUrl, sizeof mkvRetryUrl, "%s", url);
        mkvRetrySessao = mkvFioSessao;
        mkvRetryEm = SDL_GetTicks() + espera;
        if (!mkvRetryEm) mkvRetryEm = 1;
        fioMkvVivo = 0; return NULL;
      }
      printf("[mkv] sonda desistiu\n"); fflush(stdout);
      marco("mkv: sonda desistiu");
    }
    dvSondado = 1;
    fioMkvVivo = 0; return NULL;
  }

  completarAudioMkv(fx, n);
  { int na = 0, achouVideo = 0;
    for (j = 0; j < n; j++) {
      if (fx[j].tipo == 1 && !achouVideo) {
        achouVideo = 1;
        dvMkvEl = fx[j].dvEl; dvMkvBl = fx[j].dvBl; dvMkvRpu = fx[j].dvRpu;
        dvMkvPerfil = fx[j].dvPerfil;
        if (fx[j].dvPerfil)
          printf("[dv] file: profile=%d level=%d rpu=%d el=%d bl=%d compat=%d\n", fx[j].dvPerfil,
                 fx[j].dvNivel, fx[j].dvRpu, fx[j].dvEl, fx[j].dvBl, fx[j].dvCompat);
      } else if (fx[j].tipo == 2 && na < 16) {
        snprintf(dvAudioIdioma[na], sizeof dvAudioIdioma[0], "%s", fx[j].idioma);
        snprintf(dvAudioNome[na], sizeof dvAudioNome[0], "%s", fx[j].nome);
        dvAudioCanais[na] = fx[j].canais;
        snprintf(dvAudioCodec[na++], sizeof dvAudioCodec[0], "%s", fx[j].codec);
      }
    }
    dvAudios = na; }

  // DV DIAGNOSTIC (203-dvrpu). "Sem [dv] file:" had three possible causes and the log did not tell them apart: the file has no dvcC; the Tracks did not fit; or the DV is
  // ONLY IN-BAND (NAL 62 in the frames, no dvcC). This line decides it on the TV.
  for (j = 0; j < n; j++) if (fx[j].tipo == 1) {
    const MkvDiag *d = mkv_diag();
    char bt[5] = "-";
    if (fx[j].bamN) { int k; for (k = 0; k < 4; k++) { char c = (char)(fx[j].bamTipo >> (24 - 8 * k)); bt[k] = c >= 32 && c < 127 ? c : '?'; } bt[4] = 0; }
    printf("[dv] sonda: trecho=%ld tracks=%s(%ld B) hvcC=%s(%ld B, nal62=%d) bam=%d(%s) dvcC=%d entrada=%s rpu_banda=%s quadros=%d rpu_tipo=%d vdr_rpu_profile=%d\n",
           d->lidos, !d->tracksAchado ? "ausente" : d->tracksInteiro ? "inteiro" : "cortado", d->tracksTam,
           fx[j].nalTam ? "sim" : "nao", fx[j].cpN, fx[j].hvccNal62, fx[j].bamN, bt, fx[j].dvPerfil != 0,
           fx[j].entradaInteira ? "inteira" : "parcial",
           d->rpu == 1 ? "sim" : d->rpu == 0 ? "nao" : d->blocoIni >= 0 ? "indeciso(quadro-cortado)" : "indeciso(sem-quadro)",
           d->quadros, d->rpuTipo, d->rpuPerfil);
    // The source CLAIMED DV, the header has no dvcC and the 1st frame went past the stretch: ONE Range with that frame (4 MB ceiling), only in this rare case, the note at
    // the top of mkv.c measures the cost of reading more while the video plays.
    if (dvPedido && !fx[j].dvPerfil && fx[j].nalTam && d->rpu == -1 && d->blocoIni >= 0) {
      long long q = d->blocoFim - d->blocoIni;
      int r = mkv_rpu_alem(url, fx[j].nalTam, 4L * 1024 * 1024);
      printf("[dv] sonda: rpu_banda pelo 1o quadro (%lld bytes em %lld): %s rpu_tipo=%d vdr_rpu_profile=%d\n",
             q, d->blocoIni, r == 1 ? "sim" : r == 0 ? "nao" : "indeciso", d->rpuTipo, d->rpuPerfil);
    }
    // C9 firmware dereferences a null HEVC timing context in the DV demuxer
    // on this input. A profile 8.1 declaration alone is not proof of safe
    // samples; keep its HDR10 base layer when the probe cannot confirm RPU.
    // ponytail: conservative probe gate; inspect actual startup packets before
    // admitting unprobed files (see docs/reviews/c9-dv-crash-2.md).
    if (fx[j].dvPerfil == 8 && fx[j].dvCompat == 1 &&
        (d->rpu != 1 || d->quadros < 1)) {
      dvMkvRpu = 0;
      printf("[dv] HDR10: profile 8.1 in-band RPU unconfirmed (rpu=%d frames=%d)\n",
             d->rpu, d->quadros);
    }
    fflush(stdout);
    break;
  }

  // WITHOUT A MUTEX, on purpose: this file has none. faixaLeg is already written by the luna response thread and read by the draw without any lock, and introducing a lock
  // just here would give false safety, it would protect the write and not the read. The possible damage is a label read half-way in ONE frame; that is why each field is
  // filled at once, with a single snprintf, and the label (which is what appears) is written LAST, after the language.
  //
  // The trackNum of the LG sourceInfo is the ORDINAL among the subtitles of the file, NOT the Matroska TrackNumber (#92, measured: see mkv_casar_legendas). This note said the
  // opposite, and matching by TrackNumber shifted everything: subtitle N of the TV received the codec and language of TrackEntry number N, the first did not match anything
  // (no ASS badge, drawn by the TV), the second became the video, the third the audio, and from then on each one carried what belonged to the subtitle three positions before.
  // mkvass collected that same wrong track: the "Italian" of the report played the lines in English.
  { int tv[NV_FAIXA_MAX], idx[NV_FAIXA_MAX], modo, nt = nLeg;
    if (nt > NV_FAIXA_MAX) nt = NV_FAIXA_MAX;
    for (i = 0; i < nt; i++) tv[i] = faixaLeg[i].numero;
    modo = mkv_casar_legendas(fx, n, tv, nt, idx);
    // SEM_IMAGEM only checks the count: with the language on both sides, it has to match.
    if (modo == MKV_CASA_SEM_IMAGEM && !faixasmkv_idiomas_coerentes(faixaLeg, nt, fx, idx)) {
      int q;
      printf("[mkv] legendas: casamento sem imagem contradiz o idioma da TV; descartado\n");
      for (q = 0; q < nt; q++) idx[q] = -1;
      modo = MKV_CASA_NADA;
    }
    if (modo == MKV_CASA_NADA && faixasmkv_legendas_por_idioma(faixaLeg, nt, fx, n, idx))
      printf("[mkv] legendas: pares unicos por idioma (lista da TV diferente)\n");
    // DIAGNOSTIC that was missing in #92: without the two lists side by side in the log, the shift looked like "the TV draws badly" and nobody saw it was the app.
    { int nArq = 0;
      for (j = 0; j < n; j++) {
        if (fx[j].tipo == 17) nArq++;
        printf("[mkv] faixa num=%d tipo=%d codec=%s idioma=%s nome=%s\n", fx[j].numero,
               fx[j].tipo, fx[j].codec, fx[j].idioma[0] ? fx[j].idioma : "-",
               fx[j].nome[0] ? fx[j].nome : "-");
      }
      // The COUNTS go into the line: "nenhum" with tv != file and the TV hiding (or the 320 KB stretch cutting) tracks, and in that case NO ASS track goes to the app's
      // overlay, all of them stay with the TV.
      printf("[mkv] legendas da TV x arquivo: modo=%s (tv=%d, arquivo=%d, lista da TV %s)\n",
             modo == MKV_CASA_ORDINAL ? "ordinal" : modo == MKV_CASA_NUMERO ? "trackNumber" :
             modo == MKV_CASA_SEM_IMAGEM ? "ordinal (sem legendas de imagem)" : "nenhum",
             nt, nArq, nLeg > NV_FAIXA_MAX ? "CORTADA em NV_FAIXA_MAX" : "inteira");
      if (modo == MKV_CASA_NADA && nt > 0) {
        char m[96];
        snprintf(m, sizeof m, "mkv: legendas nao casaram (tv=%d, arquivo=%d): ASS fica com a TV", nt, nArq);
        marco(m);
      } }
    for (i = 0; i < nt; i++) {
      VideoFaixa *f = &faixaLeg[i];
      int jaTemIdioma = f->idioma[0] != 0, ordinal = -1, k;
      const MkvFaixa *m;
      j = idx[i];
      printf("[mkv]   tv[%d] trackNum=%d idiomaTV=%s -> %s%d %s %s\n", i, f->numero,
             f->idioma[0] ? f->idioma : "-", j >= 0 ? "num=" : "sem par", j >= 0 ? fx[j].numero : 0,
             j >= 0 ? fx[j].codec : "", j >= 0 && fx[j].idioma[0] ? fx[j].idioma : "");
      if (j < 0) continue;
      m = &fx[j];
      // The name is display data even when the TV has already given the language.
      if (m->nome[0]) snprintf(f->nome, sizeof f->nome, "%s", m->nome);
      for (k = 0; k < j; k++) if (fx[k].tipo == 17) ordinal++;
      ordinal++;
      // The codec and the ordinal ALWAYS go in (the sheet marks the ASS track by its codec and mkvass collects it by the ordinal); the language and the name only when the
      // sourceInfo of the TV brought no language.
      snprintf(f->codec, sizeof f->codec, "%s", m->codec);
      f->ordinalMkv = ordinal;
      { const char *peloNome = ling_do_nome(m->nome);
        int letreiro = ling_letreiro(m->nome, m->forcado), corrigiu = 0;
        char id[8];
        snprintf(id, sizeof id, "%s", jaTemIdioma ? f->idioma
                 : (m->idioma[0] && strcmp(m->idioma, "und")) ? m->idioma : "");
        // THE NAME SAYS ANOTHER LANGUAGE: "Português" tagged eng is common in a re-mastered release, and whoever chooses from the list reads the name. Only when the name states
        // ONE language in full (ling_do_nome); otherwise the file's tag stays.
        if (peloNome && (!id[0] || !ling_casa(peloNome, id))) {
          printf("[mkv]   tv[%d]: nome \"%s\" diz %s, etiqueta diz %s: vale o nome\n", i,
                 m->nome, peloNome, id[0] ? id : "-");
          snprintf(id, sizeof id, "%s", peloNome);
          corrigiu = 1;
        }
        f->letreiro = letreiro;
        f->tipoLeg = ling_tipo_legenda(m->nome, m->forcado, m->sdh);
        if (jaTemIdioma && !corrigiu && !letreiro) continue;
        if (!jaTemIdioma && id[0]) casou++;
        snprintf(f->idioma, sizeof f->idioma, "%s", id);
        // SIGNS: "Português  ·  Letreiros", whether the name is "Signs & Songs", "Forced" or the file's flag, the person needs to know this one does not translate the dialogue.
        if (letreiro)
          snprintf(f->rotulo, sizeof f->rotulo, "%s%s%s",
                   f->idioma[0] ? i18n(ling_nome(f->idioma)) : "",
                   f->idioma[0] ? "  \xc2\xb7  " : "", i18n(ling_tipo_legenda_rotulo(f->tipoLeg)));
        // The track NAME ("SDH", "Full") is what separates two subtitles of the SAME language. Without it the owner sees "Portugues" three times and chooses in the dark, and
        // that is exactly the list he complained about. A name that is only the language ("Português", one word) does not repeat what is already there.
        else if (m->nome[0] && !(peloNome && !strchr(m->nome, ' ')))
          snprintf(f->rotulo, sizeof f->rotulo, "%s%s%s",
                   f->idioma[0] ? i18n(ling_nome(f->idioma)) : "",
                   f->idioma[0] ? "  \xc2\xb7  " : "", m->nome);
        else if (f->idioma[0])
          snprintf(f->rotulo, sizeof f->rotulo, "%s", i18n(ling_nome(f->idioma)));
      }
    }
    fflush(stdout); }
  // #510: sourceInfo can omit embedded text tracks the app can render itself.
  nLeg = faixasmkv_acrescentar_texto(faixaLeg, nLeg, NV_FAIXA_MAX, fx, n);
  // PGS (BD/remux): uMS does not list image subtitles. The app decodes them (pgs.c/imgsub, the same as in the .tpk) and they go to the end of the list, with the file's ordinal.
  nLeg = faixasmkv_acrescentar_imagem(faixaLeg, nLeg, NV_FAIXA_MAX, fx, n);
  { char m[64];
    snprintf(m, sizeof m, "mkv: %d faixas lidas, %d legendas com idioma", n, casou);
    marco(m); }
  printf("[mkv] %d legendas ganharam idioma\n", casou);
  fflush(stdout);
  // Publish only after the DV admission check; the main thread may pump now.
  dvSondado = 1;
  fioMkvVivo = 0;
  return NULL;
}

static long  msDoLoad = 0;

static long agoraMs(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int tocarInterno(const char *url, int comDV);
static void pararSessao(void);

// Reloads the current source and, when the load finishes, returns tracks and position (loadCompleted applies them: tracks first, position after). It serves pipeline death
// and reconnection.
//
// The choices go into the *AoCarregar fields AFTER tocarInterno: it goes through pararSessao, which zeroes them. Before, `recuperando` wrote tracks and the external subtitle
// on the LS2 thread and tocarInterno erased them right after, so the video always came back on track 0 and without subtitles.
static int recarregarMesmaFonte(double alvo, int aud, int leg, const char *legUrl) {
  char lu[sizeof legUrlAoCarregar];
  snprintf(lu, sizeof lu, "%s", legUrl ? legUrl : "");
  if (!tocarInterno(urlAtual, !semDVForcado)) return 0;
  audioAoCarregar = aud;
  legAoCarregar   = leg;
  snprintf(legUrlAoCarregar, sizeof legUrlAoCarregar, "%s", lu);
  // The seek only counts after the load; storing the target and letting loadCompleted apply it avoids sending a position to a pipeline that does not exist yet.
  if (alvo > 1.0) posAoCarregar = alvo;
  return 1;
}

void video_definir_reconexao(int sim) { reconProxima = sim ? 1 : 0; }
int video_recarregar(void) {
  double alvo = posNativa;
  int pausado = pausaPedida;
  if (!ligado || !midia[0] || !pronto || !urlAtual[0] || falhou || terminou ||
      dtsSessao || dtsModoDv || dtsNativePending ||
      dtsEstado == VIDEO_DTS_PREPARANDO || dtsEstado == VIDEO_DTS_CONVERTIDO ||
      dvSilencio || dvSegurar || recuperando || reconErroPend ||
      video_reconectando() || recarregarPausa >= 0 || !isfinite(alvo) ||
      alvo < 0 || alvo > INT_MAX / 1000.0)
    return 0;
  if (!recarregarMesmaFonte(alvo, audioAtual, legAtual, legUrlAtual)) return 0;
  reconAudio = audioAoCarregar; reconLeg = legAoCarregar;
  snprintf(reconLegUrl, sizeof reconLegUrl, "%s", legUrlAoCarregar);
  posAoCarregar = alvo;
  pausaPedida = pausado;
  recarregarPausa = pausado;
  return 1;
}
int  video_reconectando(void) {
  return nv_recon_ativa(&recon) && (recon.pendente || !pronto) ? recon.tentativa : 0;
}

int video_tocar(const char *url) {
  dvRecuado = 0;
  dtsTentou = 0; dtsRevisao = 0; dtsSaida[0] = 0; dtsNativePending = 0; dtsEstado = 0;
  dtsHabilitado = dts_playback_enabled() && dtsLiberadoNestaTv();
  printf("[dts] fallback %s\n", dtsHabilitado ? "available" : "unavailable");
  dvSondado = dvMkvPerfil = dvAudios = 0; dtsModoDv = 0; dvAudioMkvOrd = -1; dvSegurar = 0;
  mkvNaoMkv = 0;
  dvNao = 0; dvSessaoN++; dvFonteAberta = 0; dvAudioDe[0] = 0;
  nv_dvsonda_zerar(&mkvRetry); mkvRetryEm = 0; dvEntradaSeg = 0.0;
  dvHabilitado = dvLiberadoNestaTv();
  fflush(stdout);
  // The mode applies to this source and to its reloads (tocarInterno).
  modoLoad = video_modo_live_consumir();
  nv_recon_zerar(&recon);
  reconPermitida = reconProxima; reconProxima = 0;
  reconIniciou = 0; reconErroPend = 0; fonteTocou = 0;
  reconAudio = reconLeg = -1; reconLegUrl[0] = 0;
  falhou = 0; terminou = 0; audioNaoSup = 0;
  ack_publicar();
  // FONTE NOVA, decisao nova: o "sem HDR" era sobre o arquivo anterior.
  semDVForcado = 0;
  // New title: the marker of the previous one does not count. Without this, a film without chapters would inherit the credits of the previous film, and the panel would
  // come up at a time with no relation to what is playing.
  creditosNomeado = creditosUltimo = 0.0;
  snprintf(urlAtual, sizeof urlAtual, "%s", url ? url : "");
  return tocarInterno(url, 1);
}

// Called once per frame. It only exists for the deadline above: without it the fallback would depend on the user noticing there is no image and leaving the screen.
static void velBombear(void);
// Retry of the MKV probe (see mkvRetry). Runs on the draw thread; it only fires when the deadline has expired, OUTSIDE buffering, and if the source and the session are still
// the ones that scheduled it, switching source or leaving cancels it silently.
static void mkvRetryBombear(void) {
  if (!mkvRetryEm) return;
  if (mkvRetrySessao != __atomic_load_n(&sessao, __ATOMIC_ACQUIRE) || strcmp(mkvRetryUrl, urlAtual) ||
      dtsSessao || fonteMp4 || nv_url_e_mp4(urlAtual) || !dvHabilitado || dtsTentou) {
    mkvRetryEm = 0; return;
  }
  if (fioMkvVivo || !nv_dvsonda_pronta((int)(SDL_GetTicks() - mkvRetryEm) >= 0, bufferandoDesde != 0)) return;
  mkvRetryEm = 0;
  mkvPendente = 1;
  video_sondar_mkv_agora();
}
void video_bombear(void) {
  ack_publicar();
  velBombear();
  mkvRetryBombear();
  acbBindRecolher();
  if (ligado) acbConfigurarTipo(dtsSessao != NULL);
  if (dtsSessao) bombearDts();
  else if (dvHabilitado && !dtsNativePending && !dtsTentou && !modoLoad && urlAtual[0] && !dvSegurar && dvPronto()) {
    dtsModoDv = 1;
    iniciarDts(-1);
  }
  else if (dtsHabilitado && !dtsNativePending && !dtsTentou && !modoLoad && urlAtual[0]) {
    // ONLY WITH A KNOWN DTS TRACK (test on the C9, 06/10): error 200 also comes from TrueHD and from a track still without a codec; the fallback would bring down the native
    // playback, which in 2.0.0 carried on. Without the track list, it waits for it to arrive.
    int knownDts = video_faixa_dts(video_audio(audioAtual)) > 0;
    int forcar = 0;
#ifdef NV_DTS_DEBUG
    // The C9 decodes DTS by itself: without this the conversion path never runs on it. `touch /tmp/nuvio-dts-forcar` converts every DTS track chosen.
    forcar = knownDts && access("/tmp/nuvio-dts-forcar", F_OK) == 0;
#endif
    // Every LG from 2020 onwards (release >= 5, dts_tv.h) converts DTS before playing, including the 2023/24 models that have DTS: support cannot be
    // detected safely (webOS 26 plays MUTE without errorCode 200, #285). Only the C9 and earlier (webOS < 5) use the native path + errorCode 200.
    if ((audioNaoSup && knownDts) || forcar ||
        nv_dts_converter_ja(webosMaior(), knownDts, 1, dtsTentou)) {
      dtsEstado = VIDEO_DTS_PREPARANDO;
      iniciarDts(-1);
    }
  }
  // No conversion on this TV (adapter missing, app died with it open, webOS 3/4): if the TV has no DTS, the silence is correct, it warns on the island
  // instead of letting it seem to play.
  else if (!dtsHabilitado && pronto && (!dtsEstado || dtsEstado == VIDEO_DTS_SEM_SOM))
    dtsEstado = nv_dts_sem_som(webosMaior(), video_faixa_dts(video_audio(audioAtual)) > 0, 0)
                ? VIDEO_DTS_SEM_SOM : 0;
  // The ACB takes about 1.5 s to start a session. If the user leaves and reopens within that interval, the new loadCompleted finds bindVivo=1. Before, it simply
  // gave up for good; now the request stays pending.
  if (bindPendente && !bindAtivo() && acb && midia[0] && pronto && acbConfigurarTipo(dtsSessao != NULL)) {
    AcbBind *bind = malloc(sizeof *bind);
    if (bind) {
      bind->sessao = __atomic_load_n(&sessao, __ATOMIC_ACQUIRE);
      bind->acb = acb; bind->tipo = acbTipoAtual; snprintf(bind->midia, sizeof bind->midia, "%s", midia);
      bindPendente = 0;
      __atomic_store_n(&bindVivo, 1, __ATOMIC_RELEASE);
      if (pthread_create(&fioBind, NULL, prenderPlano, bind) == 0) bindJoinable = 1;
      else { free(bind); __atomic_store_n(&bindVivo, 0, __ATOMIC_RELEASE); bindPendente = 1; }
    }
  }
  // MKV PROBE only with a buffer margin. 20 s ahead is the sign that the source is delivering faster than the decoder consumes, and therefore that there is spare
  // bandwidth for the 320 KB of the header.
  //
  // With the start of the file ALREADY READ by the mkvass pre-fetch (#92, v1.4.7) the probe costs no network: it fires right away, and the automatic subtitle is
  // decided in the sourceInfo instead of waiting for the 20 s of buffer.
  if (mkvPendente && !fioMkvVivo && urlAtual[0] &&
      ((audioNaoSup && !nAudio) || bufferSeg - posSeg >= 20.0 || mkvass_cabecalho(urlAtual, NULL, NULL)))
    video_sondar_mkv_agora();
  // Pending seek that has already settled.
  if (seekEm && SDL_GetTicks() >= seekEm) {
    Uint32 q = seekEm; seekEm = 0; (void)q;
    seekAgora(seekAlvo);
  }
  if (seekRetryEm && (int)(SDL_GetTicks() - seekRetryEm) >= 0) {
    seekRetryEm = 0;
    if (!seekEm && pronto) seekAgora(seekAlvo);   // a new seek from the owner has priority
  }
  if (seekEnvEm && !seekEnvAviso && SDL_GetTicks() - seekEnvEm >= 3000) {
    seekEnvAviso = 1;
    printf("[video] seek to %ds: no seekDone after 3000 ms; pipeline at %dms, seekable=%d trickable=%d\n",
           seekEnvAlvo, (int)(posSeg * 1000.0), srcSeekable, srcTrickable);
    fflush(stdout);
  }
  // PIPELINE RECOVERY, on the main thread. See the note in `recuperando`.
  if (recuperando) {
    double alvo = retomarEm;
    recuperando = 0;
    marco("recarregando a fonte");
    recarregarMesmaFonte(alvo, audioAoCarregar, legAoCarregar, legUrlAoCarregar);
  }
  // RECONEXAO: ver video_reconexao.h.
  if (pronto && posSeg > 0.5) reconIniciou = fonteTocou = 1;
  if (pronto) nv_recon_progresso(&recon, posSeg);
  if (!falhou && (!pronto || (!pausaPedida && bufferandoDesde)) &&
      nv_recon_expirou(&recon, SDL_GetTicks())) {
    reconErroRede = 1; reconErroPend = 1;
    snprintf(erroTexto, sizeof erroTexto, "network recovery timeout");
  }
  if (reconErroPend) {
    int antes = recon.tentativa;
    reconErroPend = 0;
    if (reconPermitida && urlAtual[0] && (reconIniciou || recon.tentativa) &&
        nv_recon_erro(&recon, reconErroRede, SDL_GetTicks(),
                      recarregarPausa >= 0 ? posAoCarregar : posSeg)) {
      if (!antes && recarregarPausa < 0) {
        reconAudio = audioAtual; reconLeg = legAtual;
        snprintf(reconLegUrl, sizeof reconLegUrl, "%s", legUrlAtual);
      }
      if (recon.tentativa != antes) {
        char m[96];
        snprintf(m, sizeof m, "conexao caiu (%.40s): tentativa %d/%d, espera %u ms",
                 erroTexto, recon.tentativa, NV_RECON_MAX,
                 nv_recon_espera_ms(recon.tentativa));
        marco(m);
      }
      bufferandoDesde = 0;
    } else {
      if (recon.esgotou) marco("reconexao: desistiu depois de " NV_RECON_MAX_TXT " tentativas");
      falhou = 1;
      ack_publicar();
    }
  }
  if (recarregarPausa >= 0 && (falhou || terminou))
    recarregarPausa = -1;
  if (nv_recon_vencida(&recon, SDL_GetTicks())) {
    char m[64];
    snprintf(m, sizeof m, "reconectando: alvo %.0fs, tentativa %d", recon.alvo, recon.tentativa);
    marco(m);
    // A load that does not even leave here counts as the next attempt.
    int pausado = recarregarPausa;
    if (!recarregarMesmaFonte(recon.alvo, reconAudio, reconLeg, reconLegUrl)) {
      reconErroRede = 1; reconErroPend = 1;
    }
    if (pausado >= 0) {
      recarregarPausa = pausaPedida = pausado;
      posAoCarregar = recon.alvo;
    }
  }
  // The deadline fallback was REMOVED because it did not work: the trigger was "the pipeline did not report videoInfo", and uMS reports videoInfo, sourceInfo and
  // loadCompleted normally even on the files that end up without an image. Measured: videoInfo 3840x1606 hdrType=DolbyVision and loadCompleted at 3212 ms, black
  // screen with audio running. uMS has no signal of a FRAME DISPLAYED: currentTime advances driven by the audio.
  //
  // The function stays because the per-frame beat is useful once a better signal exists (a frame counter, or the profile read from the MKV itself).
  (void)dvNaCarga; (void)dvRecuado; (void)viuVideo;
  (void)msDoLoad; (void)urlAtual; (void)agoraMs; (void)tocarInterno;
}

// CABECALHOS EXIGIDOS PELO ADDON, ver video.h.
void video_definir_cabecalhos(const char *cabs) {
  snprintf(cabsHttp, sizeof cabsHttp, "%s", cabs ? cabs : "");
}
const char *video_cabecalhos(void) { return cabsHttp; }

// Builds the "httpHeader" of the load payload from the "Name: value" lines.
//
// WHERE THIS KEY COMES FROM, because it is not in public documentation: it was read on the device itself. In /usr/lib/libcbe.so, the media_option table of
// umediaclient_impl.cc has "httpHeader" between "usePipelinePreload" and "bufferControl", a sibling of "useSeekableRanges" and "bufferControl", which are exactly
// the ones this payload already uses and that work. And /usr/lib/libpf-1.0.so consumes PF_HTTP_HEADER_REFERRER, PF_HTTP_HEADER_USER_AGENT and PF_HTTP_HEADER_COOKIES,
// which are the three fields below.
//
// METHOD THAT DID NOT WORK, recorded so nobody repeats it: searching for the keys in the umediaserver binary FROM SCRATCH, and from scratch also for "bufferControl"
// and "useSeekableRanges", which are proven to work. The parser is libcbe, not umediaserver. And `luna-send` over ssh prints NO response on this TV, not even for
// getSystemTime, so it is not a usable probe either.
static void montarHttpHeader(char *dst, unsigned tam) {
  char copia[512], ref[320], ua[320], ck[320];
  char *l, *ctx = NULL;
  int algum = 0;
  dst[0] = 0; ref[0] = 0; ua[0] = 0; ck[0] = 0;
  if (!cabsHttp[0]) return;
  snprintf(copia, sizeof copia, "%s", cabsHttp);
  for (l = strtok_r(copia, "\n", &ctx); l; l = strtok_r(NULL, "\n", &ctx)) {
    char *d = strchr(l, ':');
    char *v;
    if (!d) continue;
    *d = 0;
    v = d + 1;
    while (*v == ' ') v++;
    if (!strcasecmp(l, "referer") || !strcasecmp(l, "referrer"))
      snprintf(ref, sizeof ref, "%s", v);
    else if (!strcasecmp(l, "user-agent"))
      snprintf(ua, sizeof ua, "%s", v);
    else if (!strcasecmp(l, "cookie") || !strcasecmp(l, "cookies"))
      snprintf(ck, sizeof ck, "%s", v);
    // Origin and anything else stay out: libpf only consumes these three, and inventing a field in the payload is the kind of thing uMS ignores silently.
  }
  if (!ref[0] && !ua[0] && !ck[0]) return;
  // THE CORRECT FORM IS THE NESTING, and it was MEASURED on the C9 on 18/09, there is no public documentation for this.
  //
  // What works is  option.transmission.httpHeader.referer . I tested six forms on the device, all with the same channel and the same Referer, and only this one
  // makes the pipeline play:
  //
  //   {"httpHeader":{"referer":...}}                  -> errorCode 203
  //   {"httpHeader":"Referer: ..."}                   -> errorCode 203
  //   {"httpHeader":{"Referer":...}}  (uppercase)     -> errorCode 203
  //   {"referer":...} loose in option                 -> errorCode 203
  //   {"option":{"httpHeader":{...}}}                 -> errorCode 203
  //   {"transmission":{"httpHeader":{"referer":...}}} -> errorCode 0, PLAYS
  //
  // "errorCode 203" is "AV Type Not Founded": the pipeline fetched the 403 page instead of the video. With the correct form the log shows the buffer rising
  // (endTime 0 -> 5 -> 11 -> 17 -> 23 s) and no error line after the load.
  //
  // The name "httpHeader" came from the media_option table of libcbe.so and the PF_HTTP_HEADER_REFERRER/_USER_AGENT/_COOKIES fields of libpf-1.0.so. What was missing
  // was the parent: "transmission", which is in the same table.
  //
  // MEASURED: only "referer" has been proven playing. "userAgent" and "cookies" go along because libpf consumes them with the same prefix, but there is no case here
  // that depends on them, if an addon ever requires them, check before assuming.
  { int u = snprintf(dst, tam, "\"transmission\":{\"httpHeader\":{");
    if (ref[0]) { u += snprintf(dst + u, tam - u, "%s\"referer\":\"%s\"", algum++ ? "," : "", ref); }
    if (ua[0])  { u += snprintf(dst + u, tam - u, "%s\"userAgent\":\"%s\"", algum++ ? "," : "", ua); }
    if (ck[0])  { u += snprintf(dst + u, tam - u, "%s\"cookies\":\"%s\"", algum++ ? "," : "", ck); }
    snprintf(dst + u, tam - u, "}},");
  }
  // The stream cookie is a third party's credential (signed CloudFront): the log goes to the D1, so it only shows which fields were sent, never the value.
  printf("[video] httpHeader no load: referer=%s userAgent=%s cookies=%s\n",
         ref[0] ? "sim" : "nao", ua[0] ? "sim" : "nao",
         ck[0] ? "sim (omitido)" : "nao");
  fflush(stdout);
}

static void montarCarga(char *dst, size_t tam, const char *url, int modo,
                        const char *dolby, const char *hh, const char *janela,
                        int preset, long livreMb) {
  char buffer[192] = "\"bufferControl\":{\"userBufferCtrl\":false},";
  int mb = !modo && (!strncasecmp(url, "http://", 7) ||
                    !strncasecmp(url, "https://", 8))
           ? cacheboost_buffer_mb(preset, livreMb) : 0;
  if (mb) {
    unsigned bytes = (unsigned)mb * 1024U * 1024U;
    // Start at 1/8 capacity; refill below 1/4, up to the RAM-clamped limit.
    snprintf(buffer, sizeof buffer,
             "\"bufferControl\":{\"userBufferCtrl\":true,\"preBufferByte\":%u,"
             "\"bufferMinLevel\":%u,\"bufferMaxLevel\":%u},",
             bytes / 8, bytes / 4, bytes);
  }
  if (modo == 2) {
    snprintf(dst, tam,
        "{\"payload\":{\"option\":{"
        "\"appId\":\"" NV_APP_ID "\","
        "%s%s"
        "\"mediaTransportType\":\"%s\","
        "\"windowId\":\"%s\"}},"
        "\"uri\":\"%s\",\"type\":\"media\"}",
        dolby, hh, strstr(url, ".m3u8") ? "HLS" : "URI", janela, url);
  } else {
    snprintf(dst, tam,
        "{\"payload\":{\"option\":{\"useSeekableRanges\":true,"
        "\"appId\":\"" NV_APP_ID "\","
        "%s%s%s"
        "\"windowId\":\"%s\"}},"
        "\"uri\":\"%s\",\"type\":\"media\"}",
        dolby, hh, buffer, janela, url);
  }
}

static int tocarInterno(const char *url, int comDV) {
  // Complete supported URL plus load options/headers; reject overflow below.
  char carga[NV_MEDIA_URL_MAX + 4096];
  unsigned minhaSessao;
  if (!ligado && !video_iniciar()) return 0;
  pararSessao();
  minhaSessao = __atomic_add_fetch(&sessao, 1, __ATOMIC_ACQ_REL);
  viuVideo = 0;
  // The rectangle applied belongs to the SESSION: without resetting it, a new session that computes the same rect would hit "this is already it" and never send anything to the plane.
  // (semUms does NOT reset: if this TV does not understand the source crop, it does not understand it in the next title either, and insisting only risks the image again.)
  fonX = -1; dstX = dstY = dstW = dstH = -1;
  posSeg = posNativa = durSeg = bufferSeg = 0; tocando = pronto = 0; midia[0] = 0;
  ackMidia = 0; ack_publicar();
  velEnviada = 100;   // pipeline novo nasce em 1x; video_bombear reaplica
  bufferandoDesde = 0;
  nAudio = nLeg = 0; audioAtual = 0; legAtual = -1; vidAtmos = 0;
  legUrlAtual[0] = 0; mkvPendente = 0;
  snprintf(vidHdr, sizeof vidHdr, "none");
  seiX0 = seiX1 = seiX2 = seiY0 = seiY1 = seiY2 = 0;
  seiBrancoX = seiBrancoY = seiMinLum = seiMaxLum = seiMaxCLL = seiMaxFALL = 0;
  vuiPrim = vuiTrans = vuiMatriz = 2;
  // The DV claim of the chosen source survives the reset: it is what the bind describes to tv.display. Without it, every session would be born "none".
  vidDV = dvPedido;
  cronPediu = 1; cronLoad = 0; cronQuadro = 0;
  clock_gettime(CLOCK_MONOTONIC, &t0Pedido);
  // windowId "window_id_dummy" is NOT decoration: with an empty string the load answers returnValue:true, allocates a mediaId and never fetches the file. The failure is silent.
  // DolbyHdrInfo: this is how Kodi announces Dolby Vision to this same pipeline (xbmc/cores/VideoPlayer/MediaPipelineWebOS.cpp):
  //   contents["DolbyHdrInfo"]["encryptionType"] = "clear"
  //   contents["DolbyHdrInfo"]["profileId"]      = dovi.dv_profile
  //   contents["DolbyHdrInfo"]["trackType"]      = el_present_flag ? "dual" : "single"
  //
  // A DIFFERENCE THAT MAY INVALIDATE ALL OF THIS, and that is why it is an EXPERIMENT: Kodi demuxes with ffmpeg and DELIVERS BUFFERS through option.externalStreamingInfo,
  // where this block lives. We pass a URI and the TV does the HTTP, demux and decode. Declaring the block in URI mode may be silently ignored, and the only way to know is
  // to measure the hdrType that comes back.
  //
  // profileId 8 / "single" is what Kodi declares AFTER converting profile 7, not what the file has. Since we do not demux, we do not know the real profile; that is why the
  // values can be adjusted by environment variable, to test 7/"dual" against 8/"single" on the same file without recompiling.
  char dolby[192] = "";
  dvNaCarga = 0;
  if (dvPedido && comDV) {
    // The values also come from /tmp/nuvio-dv.conf ("<profile> <track>", e.g. "7 dual"), because the app is launched by SAM and there is no way to pass an environment variable
    // through it. Without the file, the environment applies and then the default.
    static char pArq[16], tArq[16];
    const char *perfil = getenv("NUVIO_DV_PROFILE");
    const char *trilha = getenv("NUVIO_DV_TRACK");
    { FILE *f = fopen("/tmp/nuvio-dv.conf", "r");
      if (f) {
        pArq[0] = tArq[0] = 0;
        if (fscanf(f, "%15s %15s", pArq, tArq) >= 1) {
          if (pArq[0]) perfil = pArq;
          if (tArq[0]) trilha = tArq;
        }
        fclose(f);
      } }
    // OFF BY DEFAULT, and the reason is measured:
    //
    //   file A: without the block it plays HDR10; WITH the block Dolby Vision engages.
    //   several others: without the block they play normally; WITH the block they stay WITHOUT IMAGE
    //                  (one managed to show the first frame and freeze, with the audio running).
    //
    // Gaining DV on one file and losing the image on several is a bad trade. And there is no way to choose alone: I tried a deadline that would reload without the block if the
    // pipeline did not report video, and it does NOT WORK, uMS reports videoInfo (3840x1606, hdrType DolbyVision) and loadCompleted normally even when no frame reaches the
    // plane. "Reported" is not "displayed", and uMS has no signal of a frame advancing: currentTime moves with the audio.
    //
    // So it becomes OPT-IN, to experiment file by file:
    //   echo "8 single" > /tmp/nuvio-dv.conf   (or "7 dual")
    //   rm /tmp/nuvio-dv.conf                  back to safe
    // The definitive path is knowing the real profile of the file before claiming anything: read the MKV header by HTTP Range and find the BlockAdditionMapping with dvcC/dvvC,
    // which is where Matroska keeps this.
    if (!perfil || !*perfil || !strcmp(perfil, "off")) {
      /* sem declaracao: comportamento conhecido e seguro */
    } else {
      snprintf(dolby, sizeof dolby,
               "\"externalStreamingInfo\":{\"contents\":{\"DolbyHdrInfo\":{"
               "\"encryptionType\":\"clear\",\"profileId\":%s,\"trackType\":\"%s\"}}},",
               (perfil && *perfil) ? perfil : "8",
               (trilha && *trilha) ? trilha : "single");
      printf("[video] DolbyHdrInfo declarado: %s\n", dolby); fflush(stdout);
      dvNaCarga = 1;
    }
  }
  char bufferedUrl[256];
  const char *loadUrl=url;
  // Recheck available RAM immediately before creating the read-ahead ring.
  // Keep the official floor active; the proxy replaces custom native buffering.
  int ownBuffer = !modoLoad && moviebuffer_url(url,cabsHttp,
      cacheboost_buffer_mb(ajustes_buffer_preset(),memlog_livre_mb()),
      bufferedUrl,sizeof bufferedUrl);
  if(ownBuffer)loadUrl=bufferedUrl;
  { char hh[768];
    montarHttpHeader(hh, sizeof hh);
    montarCarga(carga, sizeof carga, nv_media_url(loadUrl), modoLoad, dolby, hh,
                expWin[0] ? expWin : "window_id_dummy",
                ownBuffer ? 0 : ajustes_buffer_preset(), memlog_livre_mb());
    bufferCustom = strstr(carga, "\"userBufferCtrl\":true") != NULL;
    if (bufferCustom)
      montarCarga(cargaBufferPadrao, sizeof cargaBufferPadrao, nv_media_url(loadUrl), modoLoad,
                  dolby, hh, expWin[0] ? expWin : "window_id_dummy", 0, 0);
    if (strlen(carga) >= sizeof carga - 1) {
      printf("[video] carga do load nao coube em %zu bytes (URL de %zu): recusando\n",
             sizeof carga, strlen(url));
      fflush(stdout);
      falhou = 1;
      ack_publicar();
      return 0;
    } }
  // THE WHOLE URL DOES NOT GO TO THE LOG (#158). Up to 1.5.3 this line printed the raw URL, and the Xtream one carries the user and password in the path
  // (<server>/live/U/P/<id>.m3u8): records 4958 and 6311 reached the D1 with the provider's credential of the person inside. The host and the extension are enough for triage
  // ("which server", "HLS or TS").
  { char pub[160], ext[12] = "";
    const char *q = strchr(url, '?'), *b, *d;
    size_t n = q ? (size_t)(q - url) : strlen(url);
    for (b = url + n; b > url && b[-1] != '/'; b--) {}
    for (d = url + n; d > b && d[-1] != '.'; d--) {}
    if (d > b && (size_t)(url + n - d) < sizeof ext - 1) {
      size_t k = (size_t)(url + n - d), i;
      int ok = 1;
      for (i = 0; i < k; i++) if (!isalnum((unsigned char)d[i])) ok = 0;
      if (ok && k) { ext[0] = '.'; memcpy(ext + 1, d, k); ext[k + 1] = 0; }
    }
    printf("[video] URL: %s%s%s\n", rede_url_publica(url, pub, sizeof pub),
           ext[0] ? " " : "", ext);
    fflush(stdout); }
  // WINDOW EXPORTED BEFORE THE LOAD (#158), DEFENSIVE, NOT PROVEN.
  //
  // What the record shows (6311/6314, LG C4 on webOS 11.2, and 6362/6372, another TV with a PowerVR, another provider): the load returns errorCode 0, the resourceInfo
  // reserves VDEC and ADEC, the bufferRange rises (9 s in one, 36 s in the other), and videoInfo, sourceInfo and loadCompleted NEVER arrive, in ANY source (Xtream, flixnest,
  // sslip), until "Playing error" (100). On the other TVs with the same path (c7ca4398, 7005) the videoInfo arrives in ~3 s. The data arrives; the decoder does not announce itself.
  //
  // What changes here: until now SetExportedWindow was only called AFTER the load (video_janela gives up without a mediaId, and the preview had already recorded the rectangle
  // before, the "no repeat" swallowed the next call). On the first playback of a session the exported window went to the pipeline without ever having received a frame or a
  // destination. The order in the webosbrew media guide is: create the window, SetExportedWindow, and only then the load with the windowId. Whether this is what webOS 11 started
  // requiring, I do not know: it is the only protocol difference this side controls, and it costs one call the flow already made (later). The proof is the next record from that TV
  // showing videoInfo.
  if (expWin[0]) expJanelaAplicar();
  if (modoLoad) { printf("[video] modo do load: %d\n", modoLoad); fflush(stdout); }
  msDoLoad = agoraMs();
  if (!chamarCtx("load", carga, aoCarregar, (void *)(uintptr_t)minhaSessao) && bufferCustom)
    repetirBufferPadrao((void *)(uintptr_t)minhaSessao);
  return 1;
}

// Leaving the video (or switching source) cancels the fallback in progress: without this, video_bombear would reload the old source after the screen had already closed.
void video_parar(void) {
  nv_recon_zerar(&recon);
  reconErroPend = 0;
  pararSessao();
}

static void pararSessao(void) {
  char b[128];
  /* Invalidate native callbacks before closing the DTS worker. A closing
   * pipeline must not queue an error for the replacement source. */
  __atomic_add_fetch(&sessao, 1, __ATOMIC_ACQ_REL);
  moviebuffer_stop();
  int tinhaDts = dtsSessao != NULL;
  DtsPlayback *antigoDts = dtsSessao;
  dtsSessao = NULL;
  if (antigoDts) dts_playback_close(antigoDts);
  dtsSaida[0] = 0;

  // Also invalidates the session that is still waiting for the load return. That was the open -> leave -> open case that got stuck: there was no mediaId to unload, but the old callback
  // stayed alive and contaminated the new one.
  bindPendente = 0;
  recuperando = 0; retomarEm = posAoCarregar = 0.0;
  audioAoCarregar = legAoCarregar = -1;
  legUrlAoCarregar[0] = 0;
  pausaPedida = 0; seekEm = 0; mkvPendente = 0;
  recarregarPausa = -1;
  nv_seek_zerar(&seekRetry); seekRetryEm = 0;
  seekEnvEm = 0;   // seek without seekDone dies with the session (iniciarDts reads all three)
  dvSilenciado = 0;   // o mudo e por mediaId: o pipeline novo nasce com som
  mkvRetryEm = 0;   // sonda reagendada morre com a sessao (o contador zera em video_tocar)
  pausaConfirmada = 0;
  if (ligado && midia[0] && !tinhaDts) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", midia);
    chamar("unload", b, soLog);
  }
  if (tinhaDts) {
    dts_overlay_draw(NULL, 0, 0, 0, 0, 0, 0, 0, 0);
    dtsMarcarAbertas(0);   // fechou sem o app morrer
    if (dtsEstado != VIDEO_DTS_FALHOU) dtsEstado = 0;
  }
  midia[0] = 0; tocando = pronto = 0; falhou = 0; audioNaoSup = 0;
  /* A queued error belongs to the pipeline just closed. Keep reconnection
   * attempts/target intact, but never replay its pending event on a new load. */
  reconErroPend = reconErroRede = 0;
  ackMidia = 0; ack_publicar();
  erroTexto[0] = 0;
}


// DTS CONVERSION ONLY ON webOS 5+ (PR #259). On the LG C9 (webOS 4.10.2), with the conversion forced, the app died twice at the same point, right after
// "native-play-accepted": SIGSEGV in pthread_setname_np with a null pthread_t, called by KADP_OSA_CreateThread <- KADP_AUDIO_OpenMaster <- lxao_open_renderer
// <- gst_lx_audio_render_event, on a GStreamer thread that the Starfish BUFFERSTREAM pipeline runs INSIDE our process (the normal uMS path runs the audio in the LG process).
// That is, the LG's pthread_create failed and it did not check. Our code is not in the stack, and the cause of the pthread_create failure is NOT PROVEN (guess: real-time
// thread denied to the app in the jail). Until there is proof on a webOS 3/4 TV, the conversion stays off on those, and the TV does what 2.0.0 did: video without the audio it refuses.
// `touch /tmp/nuvio-dts-liberar` turns it back on for testing.
//
// AND IN ANY VERSION: dts-conversao.txt counts the open conversions that did not close. Two in a row = the app died twice with the conversion open, and it switches off in this
// version until the person turns it back on in Settings. Only one can be the TV turned off in the middle of the film.
static int dtsLiberadoNestaTv(void) {
  int v, maior, abertas;
  if (access("/tmp/nuvio-dts-liberar", F_OK) == 0) {
    printf("[dts] conversao liberada por /tmp/nuvio-dts-liberar\n"); fflush(stdout);
    return v = 1;
  }
  maior = webosMaior();
  abertas = dtsAbertasSemFechar();
  if (maior < 5) {
    printf("[dts] conversao desligada no webOS %d (crash no audio da LG na C9 4.10)\n", maior);
    v = 0;
  } else if (abertas >= 2) {
    printf("[dts] conversao desligada: o app morreu %d vezes com ela aberta\n", abertas);
    v = 0;
  } else v = 1;
  fflush(stdout);
  return v;
}
// Dolby Vision in MKV: the Settings option, then what this TV can do. webOS 3
// is out (no proof of the BUFFERSTREAM audio path there); two app deaths with
// the path open turn it off on this TV, the same counter as DTS conversion.
// webOS 3 fica fora; desconhecida chega aqui ja como o chute do webosMaior().
static int dvVersaoLiberada(int maior) { return maior >= 4; }
static int dvLiberadoNestaTv(void) {
  static int avisado;
  int forcado = 0;
#ifdef NV_DTS_DEBUG
  forcado = access("/tmp/nuvio-dv-forcar", F_OK) == 0;
#endif
  if (!dts_playback_enabled() || (!ajustes_dv_mkv() && !ajustes_dv7() && !forcado)) return 0;
  if (!dvVersaoLiberada(webosMaior())) {
    printf("[dv] Dolby Vision in MKV unavailable on webOS %d\n", webosMaior()); fflush(stdout);
    return 0;
  }
  if (dtsAbertasSemFechar() >= 2) {
    printf("[dv] Dolby Vision in MKV off: the app died twice with it open\n"); fflush(stdout);
    if (!avisado) {
      avisado = 1;
      ilha_avisar("dv-guard", ILHA_ERRO, NULL,
        i18n("Dolby Vision desligado: o app fechou 2 vezes com ele. Religue em Ajustes para tentar de novo."), 10000u, 0);
    }
    return 0;
  }
  return 1;
}
// HDR10 stays (it refuses with the screen up): it goes back to the starting point before the screen leaves. Without the screen the person saw the HDR10 play, and it carries on from where it is.
static void dvVoltarEntrada(void) {
  char m[80];
  if (!dvSilencio || dtsSessao || !ligado || !midia[0] || posSeg - dvEntradaSeg <= DV_ENTRADA_FOLGA_S) return;
  printf("[dv] HDR10 andou %.1f s coberto pela tela: volta ao ponto de partida %.1fs\n",
         posSeg - dvEntradaSeg, dvEntradaSeg);
  fflush(stdout);
  snprintf(m, sizeof m, "dv: HDR10 volta ao ponto de partida %ds", (int)dvEntradaSeg);
  marco(m);
  video_buscar(dvEntradaSeg);
}
// The file decides: single-layer profile 5/8, or P7 with the experimental
// converter built in; and audio the path can feed (E-AC-3 and
// AC-3 pass through, DTS is converted). Anything else stays with the TV player.
static int dvPronto(void) {
  if (fonteMp4) { dvHabilitado = 0; dvNao = VIDEO_DV_NAO_SEM_DV; return 0; }
  if (!dvSondado) {
    if (mkvPendente && !fioMkvVivo) video_sondar_mkv_agora();
    return 0;
  }
  if (dvMkvPerfil && !nv_dv7_selected(dvMkvPerfil,ajustes_dv_mkv(),ajustes_dv7())) {
    dvNao=VIDEO_DV_NAO_NATIVE;dvHabilitado=0;return 0;
  }
  if (!nv_dv7_profile(dvMkvPerfil, dvMkvEl, dvMkvBl, dvMkvRpu)) {
    if (dvMkvPerfil) {
      printf("[dv] profile %d (el=%d): stays on the TV player\n", dvMkvPerfil, dvMkvEl);
      fflush(stdout);
    }
    // No profile: the file has no dvcC, or the probe gave up reading the header (three failures), these are different notes for the person.
    dvNao = dvMkvPerfil ? VIDEO_DV_NAO_PERFIL : mkvNaoMkv ? VIDEO_DV_NAO_CONTENTOR
          : mkvRetry.desistiu ? VIDEO_DV_NAO_SONDA : VIDEO_DV_NAO_SEM_DV;
    dvHabilitado = 0; dvVoltarEntrada(); return 0;
  }
  if (dvMemOrd >= 0 && dvMemOrd < nAudio && dvMemOrd != audioAtual && !strcmp(urlAtual, dvMemUrl) &&
      (!dvMemIdioma[0] || !faixaAudio[dvMemOrd].idioma[0] || ling_casa(faixaAudio[dvMemOrd].idioma, dvMemIdioma))) {
    printf("[dv] audio track %d restored for this source\n", dvMemOrd + 1); fflush(stdout);
    video_escolher_audio(dvMemOrd);
  }
  if (dvAudioMkvOrd >= 0) return 1;   // already decided; iniciarDts may have postponed (bind active)
  // audioAtual is the index of the TV's list; dvAudio* are the MKV's tracks. The TV may filter the list: find its track in the MKV before looking at the codec.
  const VideoFaixa *tv = audioAtual >= 0 && audioAtual < nAudio ? &faixaAudio[audioAtual] : NULL;
  int m = nv_dvaudio_localizar(nAudio, dvAudios, audioAtual, tv ? tv->idioma : "", tv ? tv->codec : "",
                               tv ? tv->canais : 0, (const char (*)[16])dvAudioCodec,
                               (const char (*)[8])dvAudioIdioma, dvAudioCanais, ling_casa, audioinfo_codec);
  if (m < 0 && audioAtual >= 0 && dvAudios > 0) {
    // No safe pair: it does not switch. The engine checks the language and codec on its own (dts_playback.c) and, without a track to feed it, goes back to HDR10.
    printf("[dv] audio da TV %d (%s %s) sem par seguro nas %d faixas do MKV: nao troca\n", audioAtual + 1,
           tv ? tv->idioma : "-", tv ? tv->codec : "-", dvAudios);
    fflush(stdout);
  }
  if (m >= 0) {
    const char *c = dvAudioCodec[m];
    if (!nv_dvaudio_alimentavel(c)) {
      // TrueHD (and the like) does not enter the path, but the remux usually brings an E-AC-3 of the same language. The choice comes from the MKV's OWN list (the TV's has only one track)
      // and goes straight to the engine: iniciarDts passes it as the file's ordinal. There is NO selectTrack in the TV player, which does not even know the track.
      // The dvMem above has already been applied, so a remembered choice is not overwritten; the person's choice LATER (video_escolher_audio with the DV session active) keeps handing the
      // rest to the TV player.
      int k = nv_dvaudio_decidir(nAudio, dvAudios, m, (const char (*)[16])dvAudioCodec,
                                 (const char (*)[8])dvAudioIdioma, (const char (*)[48])dvAudioNome,
                                 ling_casa);
      if (k >= 0) {
        printf("[dv] audio %s -> faixa %d (%s %s) para manter Dolby Vision\n", c, k + 1,
               dvAudioCodec[k], dvAudioNome[k]);
        fflush(stdout);
        dvAudioMkvOrd = k;
        snprintf(dvAudioDe, sizeof dvAudioDe, "%s", c);
        return 1;
      }
      printf("[dv] audio %s cannot be fed: stays on the TV player\n", c); fflush(stdout);
      dvNao = VIDEO_DV_NAO_AUDIO;
      dvHabilitado = 0; dvVoltarEntrada(); return 0;
    }
  }
  return 1;
}
// THE CONVERSION FAILED: back to the native player at the same position, as if DTS had never been tried (video without the refused audio, the behavior of 2.0.0).
// dtsTentou stays 1, so there is no second attempt on this source. Before, the player closed (C9 log: "playback failed" and then "saida").
static void dtsVoltarNativo(const char *motivo) {
  char lu[sizeof legUrlAtual];
  dtsEstado = VIDEO_DTS_FALHOU;
  printf("[dts] conversao falhou (%s): volta ao player nativo em %.1fs\n", motivo, posSeg);
  fflush(stdout);
  snprintf(lu, sizeof lu, "%s", legUrlAtual);
  if (!recarregarMesmaFonte(posSeg, -1, -1, lu)) falhou = 1;
  ack_publicar();
}
// The DV path did not even open (MSE plane, converter missing): the same note as the path that did not open, and the screen leaves instead of waiting forever.
static void dvCaminhoNaoAbriu(void) {
  if (!dtsModoDv) return;
  dvRecuoAviso = 2; dvNao = VIDEO_DV_NAO_FALHOU;
  dtsModoDv = 0; dvHabilitado = 0;
}
static int iniciarDts(int stream) {
  /* Retry from the next pump before unloading or spawning a native worker.
   * The old bind must finish before its ACB handle can become MSE. */
  if (bindAtivo()) return 0;
  DtsTrack selected;
  const VideoFaixa *a = video_audio(audioAtual);
  // THE STARTING POINT. A seek requested from the TV player that has not been done yet (the saved resume point, sent 350 ms after the request, or already sent without seekDone)
  // is the right position; posSeg is not, because the TV's currentTime keeps writing it back with the old position until the seek happens. The pararSessao below zeroes seekEm,
  // and the path was born at the start of the file instead of the saved point.
  // With the DV screen up, HDR10 kept playing without anyone seeing it (probe retries): the path starts from the starting point, not from where the TV got to.
  double alvo = dtsModoDv && dvSilencio ? dvEntradaSeg
              : (seekEm || seekEnvEm || seekRetryEm) ? seekAlvo : posSeg;
  int paused = pausaPedida, ordinal = audioAtual, count = nAudio, trocada = 0;
  memset(&selected, 0, sizeof selected);
  if (a) {
    snprintf(selected.language, sizeof selected.language, "%s", a->idioma);
    snprintf(selected.codec, sizeof selected.codec, "%s", a->codec);
    selected.channels = a->canais;
  }
  // DV with the track swapped by dvPronto: ordinal, count and language are those of the MKV (dts_playback.c prepare(): the k-th audio of the file, checked by the language and by the codec
  // that the path feeds). Channels stay 0 = not checked.
  if (dtsModoDv && dvAudioMkvOrd >= 0 && dvAudioMkvOrd < dvAudios) {
    memset(&selected, 0, sizeof selected);
    snprintf(selected.language, sizeof selected.language, "%s", dvAudioIdioma[dvAudioMkvOrd]);
    snprintf(selected.codec, sizeof selected.codec, "%s",
             !strcmp(dvAudioCodec[dvAudioMkvOrd], "A_EAC3") ? "eac3" : "ac3");
    ordinal = dvAudioMkvOrd; count = dvAudios; trocada = 1;
  }
  dtsLegAntes = legAtual; dtsLegCount = nLeg;
  memset(&dtsLegFaixa, 0, sizeof dtsLegFaixa);
  if (video_legenda(legAtual)) dtsLegFaixa = *video_legenda(legAtual);
  snprintf(dtsLegUrlAntes, sizeof dtsLegUrlAntes, "%s", legUrlAtual);
  dtsTentou = 1;
  dvFonteAberta = 0;
  pararSessao();
  posSeg = alvo; pausaPedida = paused;
  ack_publicar();
  dtsRevisao = 0; dtsFalhaLogada = 0;
  if (acbCriar && !acbConfigurarTipo(1)) {
    marco("DTS startup failed: MSE video plane initialization");
    dvCaminhoNaoAbriu();
    dtsVoltarNativo("video plane");
    return 0;
  }
  dtsMarcarAbertas(dtsAbertasSemFechar() + 1);
  dts_engine_set_ac3(ajustes_dts_ac3());
  dts_engine_set_ahead_mib(cacheboost_backend_buffer_mb());   // #338: Settings > Buffer size
  dts_playback_next_dv(dtsModoDv);
  dts_playback_next_p7(ajustes_dv7());
  dtsSessao = dts_playback_start(urlAtual, cabsHttp, stream, alvo,
                               paused, expWin, 0, (a || trocada) ? &selected : NULL, ordinal, count);
  if (!dtsSessao) {
    dtsMarcarAbertas(0);
    marco("DTS startup failed: software playback unavailable");
    dvCaminhoNaoAbriu();
    dtsVoltarNativo("converter unavailable");
    return 0;
  }
  if (dtsModoDv) {
    marco("Dolby Vision: MKV path requested");
    return 1;
  }
  dtsEstado = VIDEO_DTS_PREPARANDO;
  snprintf(dtsSaida, sizeof dtsSaida, "DTS: preparing audio");
  marco("DTS: local software conversion requested");
  return 1;
}
/* Adapter diagnostics contain only stage names and bounded technical details;
 * they must not carry the source URL, authentication headers or packet addresses. */
static int logDtsStage(const char *event) {
  char name[48] = "", detail[160] = "";
  if (!js_tem(event, NULL, "dtsStage")) return 0;
  js_texto(event, NULL, "name", name, sizeof name);
  js_texto(event, NULL, "detail", detail, sizeof detail);
  for (char *p = name; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
  for (char *p = detail; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
  printf("[dts] stage=%s %s\n", name, detail);
  fflush(stdout);
  if (!strcmp(name, "source-opened")) dvFonteAberta = 1;
  return 1;
}
/* Native load callbacks can precede publication of the prepared metadata.
 * Restore readiness from the worker snapshot after each metadata reset: an
 * already consumed loadCompleted event will not be emitted a second time. */
static void sincronizarPlanoDts(const DtsPlaybackStatus *st) {
  int novaMidia = st->media_id[0] && strcmp(midia, st->media_id);
  int estavaPronto = pronto;
  pronto = st->prepared && st->native_loaded;
  if (!pronto) bindPendente = 0;
  if (st->prepared && novaMidia) {
    snprintf(midia, sizeof midia, "%s", st->media_id);
    ackMidia = midia[0] != 0; ack_publicar();
    printf("[dts] native media ID ready\n"); fflush(stdout);
    if (expWin[0]) expJanelaAplicar();
  }
  if (pronto && acb && midia[0] && (novaMidia || !estavaPronto)) {
    bindPendente = 1;
    printf("[dts] native video plane bind pending\n"); fflush(stdout);
  }
}
static void bombearDts(void) {
  DtsPlaybackStatus st;
  char event[2048];
  int i;
  memset(&st, 0, sizeof st);
  dts_playback_status(dtsSessao, &st);
  if (st.failed) {
    /* A fast startup failure can happen before the main thread sees its stages. */
    while (dts_playback_event(dtsSessao, event, sizeof event)) logDtsStage(event);
    if (!dtsFalhaLogada) {
      printf("[dts] playback failed: %.159s\n", st.error); fflush(stdout);
      dtsFalhaLogada = 1;
    }
    dtsSaida[0] = 0;
    if (dtsModoDv) {
      dvRecuoAviso = !strcmp(st.error, DTS_PLAYBACK_STARVED) ? 1 : 2;
      dvNao = dvRecuoAviso == 1 ? VIDEO_DV_NAO_LENTO : VIDEO_DV_NAO_FALHOU;
      dtsModoDv = 0; dvHabilitado = 0;
      dtsVoltarNativo("dolby vision");
      dtsEstado = 0;
      return;
    }
    dtsVoltarNativo("converter");
    return;
  }
  /* Load may synchronously queue videoInfo/playing before the worker publishes
   * its source metadata. Process metadata first so it cannot erase those
   * native observations on the following pump. Startup failures drain above. */
  if (!st.prepared) return;
  if (st.prepared && st.revision != dtsRevisao) {
    int initial = !dtsRevisao;
    int selectedSub = initial ? -1 : (video_legenda(legAtual) ? video_legenda(legAtual)->stream_index : -1);
    dtsRevisao = st.revision;
    pronto = 0; tocando = 0; bindPendente = 0;
    if (!st.media_id[0]) { midia[0] = 0; ackMidia = 0; }
    ack_publicar();
    printf("[dts] prepared revision=%d video=%s %dx%d audio=%s channels=%d stream=%d\n",
           st.revision, st.info.video_codec, st.info.width, st.info.height,
           st.info.audio_codec, st.info.channels, st.info.audio_stream);
    fflush(stdout);
    durSeg = st.info.duration_ns / 1e9;
    vidW = st.info.width; vidH = st.info.height;
    vidTaxa = st.info.fps_den ? st.info.fps_num / st.info.fps_den : 30;
    vuiPrim = st.info.color_primaries; vuiTrans = st.info.color_transfer;
    vuiMatriz = st.info.color_matrix; vidDV = st.info.dovi_profile != 0;
    /* Source metadata configures playback; only native videoInfo proves HDR.
     * A reload of the same session (seek, track switch) keeps what the TV
     * already reported: paused after a seek, videoInfo only comes back on
     * play, and the Dolby Vision badge used to vanish until then. */
    if (initial) { snprintf(vidHdr, sizeof vidHdr, "%s", "none"); vidAtmos = 0; }
    viuVideo = 0;
    nAudio = nLeg = 0;
    for (i = 0; i < st.info.n_tracks; i++) {
      const DtsTrack *t = &st.info.tracks[i];
      VideoFaixa *f;
      if (t->kind == DTS_AUDIO && nAudio < NV_FAIXA_MAX) {
        f = &faixaAudio[nAudio];
        if (t->stream_index == st.info.audio_stream) audioAtual = nAudio;
        memset(f, 0, sizeof *f); f->numero = nAudio++;
      } else if (t->kind == DTS_SUBTITLE && nLeg < NV_FAIXA_MAX) {
        f = &faixaLeg[nLeg];
        memset(f, 0, sizeof *f); f->numero = nLeg; f->ordinalMkv = nLeg++;
      } else continue;
      f->stream_index = t->stream_index; f->stream_id = t->stream_id;
      f->canais = t->channels; f->letreiro = t->forced;
      f->tipoLeg = t->forced ? LING_LEG_FORCADA : LING_LEG_COMUM;
      snprintf(f->codec, sizeof f->codec, "%s", t->codec);
      /* ASS consumers expect the Matroska CodecID, not an FFmpeg name. */
      if (!strcmp(t->codec, "ass") || !strcmp(t->codec, "ssa"))
        snprintf(f->codec, sizeof f->codec, "S_TEXT/ASS");
      snprintf(f->idioma, sizeof f->idioma, "%.7s", t->language);
      snprintf(f->rotulo, sizeof f->rotulo, "%.26s · %.12s", t->language[0] ?
               i18n(ling_nome(t->language)) : i18n("Faixa"), t->codec);
    }
    legAtual = -1;
    if (initial) {
      int matches = 0, match = -1;
      /* Native subtitle trackNum is a file ordinal. When a list is filtered,
       * restore only a uniquely identifiable language/codec combination. */
      if (dtsLegAntes >= 0 && dtsLegCount == nLeg) {
        int ordinal = dtsLegFaixa.ordinalMkv >= 0 ? dtsLegFaixa.ordinalMkv : dtsLegFaixa.numero;
        if (ordinal >= 0 && ordinal < nLeg) match = ordinal;
        if (match >= 0 && dtsLegFaixa.idioma[0] &&
            !ling_casa(dtsLegFaixa.idioma, faixaLeg[match].idioma)) match = -1;
      }
      if (match < 0 && dtsLegAntes >= 0 && dtsLegFaixa.idioma[0]) {
        for (i = 0; i < nLeg; i++)
          if (ling_casa(dtsLegFaixa.idioma, faixaLeg[i].idioma) &&
              (!dtsLegFaixa.codec[0] || !strcmp(dtsLegFaixa.codec, faixaLeg[i].codec))) {
            match = i; matches++;
          }
        if (matches != 1) match = -1;
      }
      legAtual = match;
      snprintf(legUrlAtual, sizeof legUrlAtual, "%s", dtsLegUrlAntes);
      if (match >= 0 && !legUrlAtual[0])
        dts_playback_subtitle(dtsSessao, faixaLeg[match].stream_index);
    } else {
      for (i = 0; i < nLeg; i++) if (faixaLeg[i].stream_index == selectedSub) legAtual = i;
    }
    if (dtsModoDv && audioAtual >= 0 && audioAtual < nAudio) {
      snprintf(dvMemUrl, sizeof dvMemUrl, "%s", urlAtual);
      snprintf(dvMemIdioma, sizeof dvMemIdioma, "%s", faixaAudio[audioAtual].idioma);
      dvMemOrd = audioAtual;
    }
    /* Converted only when the source track is DTS; on the Dolby Vision path
     * AC-3/E-AC-3 pass through untouched and there is nothing to label. */
    if (!dtsModoDv || (audioAtual >= 0 && audioAtual < nAudio && !strcmp(faixaAudio[audioAtual].codec, "dts"))) {
      snprintf(dtsSaida, sizeof dtsSaida, "%s", !strcmp(st.info.audio_codec, "ac3") ? "DTS → AC3 5.1" : "DTS → AAC Stereo");
      dtsEstado = VIDEO_DTS_CONVERTIDO;
    } else { dtsSaida[0] = 0; dtsEstado = 0; }
    if (expWin[0]) expJanelaAplicar();
    protegerScreensaver();
  }
  /* Also handles media IDs assigned only after native preroll. */
  sincronizarPlanoDts(&st);
  while (dts_playback_event(dtsSessao, event, sizeof event))
    if (!logDtsStage(event)) eventoPayload(event, sessao);
}

void video_pausar(int pausado) {
  char b[128];
  if (dtsSessao) {
    pausaConfirmada = 0; pausaPedida = !!pausado;
    ack_publicar();
    dts_playback_pause(dtsSessao, pausado); return;
  }

  if (!ligado || !midia[0]) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", midia);
  pausaConfirmada = 0;
  pausaPedida = pausado;
  if (recarregarPausa >= 0) recarregarPausa = !!pausado;
  chamar(pausado ? "pause" : "play", b, soLog);
  tocando = !pausado;
  ack_publicar();
}

int video_pausa_confirmada(void) {
  return pausaPedida && pausaConfirmada && pronto && midia[0] &&
         !falhou && !terminou && !video_reconectando();
}

void video_volume(int pct) {
  char b[128];
  if (dtsSessao) { dts_playback_volume(dtsSessao, pct); return; }
  if (!ligado || !midia[0]) return;
  if (pct < 0) pct = 0; else if (pct > 100) pct = 100;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"volume\":%d}", midia, pct);
  chamar("setVolume", b, soLog);
}

// SEEK WITH REST.
//
// Measured on the TV: holding the arrow produced FOUR seeks in 0.8 s (16 s, 26 s, 36 s, 46 s), four track requests in a row for the same source, and ~71 s later the pipeline
// died. It is not proven that one causes the other, but sending four positions when the owner wanted ONE is waste anyway: the first three are discarded as soon as the fourth arrives.
//
// The position SHOWN changes right away (otherwise the bar would not respond to the touch); what waits for the rest is the command to the pipeline.
#define SEEK_REPOUSO_MS 350

void video_buscar(double segundos) {
  if (dtsSessao) {
    if (segundos < 0) segundos = 0;
    if (dvSilencio) dvEntradaSeg = segundos;
    posSeg = segundos; seekAlvo = segundos;
    seekEm = SDL_GetTicks() + SEEK_REPOUSO_MS; return;
  }
  if (!ligado || !midia[0]) return;
  if (segundos < 0) segundos = 0;
  // With the DV screen up nobody seeks with the remote (it eats the keys): the seek is the resume, the point where the film should start.
  if (dvSilencio) dvEntradaSeg = segundos;
  posSeg = segundos;
  seekAlvo = segundos;
  seekEm = SDL_GetTicks() + SEEK_REPOUSO_MS;
}

// Actually sends it. Called by video_bombear when the rest expires.
static void seekAgora(double segundos) {
  char b[192];
  if (dtsSessao) { dts_playback_seek(dtsSessao, segundos); return; }

  if (!ligado || !midia[0]) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"position\":%d}",
           midia, (int)(segundos * 1000.0));
  chamar("seek", b, soLog);
  seekEnvEm = SDL_GetTicks() | 1; seekEnvAlvo = (int)segundos; seekEnvAviso = 0;
  { char m[48]; snprintf(m, sizeof m, "seek para %ds", (int)segundos); marco(m); }
}

// The hardware plane's rectangle. THIS is where the zoom modes happen: the video is not an element with `transform: scale()` as in the web app, it is a plane behind the GL surface, and
// enlarging means sending a rectangle BIGGER than the screen, with negative x/y, and letting the excess leave through the edge. It is the same result as the web's transform: the black
// bar embedded in the frame leaves the visible area instead of being (impossibly) cropped by object-fit.
//
// The rectangle CANNOT go past the screen. MEASURED: sending the ACB a rectangle with a negative origin or bigger than the panel (which is how I tried to enlarge) crops NOTHING, the plane
// simply GOES BLACK, and the screen is black in every scaled mode, with the image only at ORIGINAL, the only one where the scale is 1. acbJanela receives ONE rectangle, the DESTINATION,
// and there is no source crop there; a hardware plane does not discard the excess the way the browser compositor does with transform: scale(). The one who enlarges is
// video_janela_fonte below, by cropping the SOURCE.
// THE EXPORTED WINDOW WITH THE WHOLE FRAME AS ORIGIN (#158). Here `src` went in as NULL ("the whole frame"), and on some TVs the SDL passes the null straight to the protocol: "error
// marshalling arguments for set_exported_window (signature oo): null value passed for arg 0". On some TVs that only stays in the log (1.4.2: the video kept playing); on others the
// connection to Wayland drops, SDL sends SDL_QUIT and the app closes, the "I press play on the channel and the app exits" of #158, with "tipo=0x100" right after the error in
// records 4000 and 4012 (LG C4).
// `src` is the frame the decoder delivers, as in the webosbrew media guide and ss4s: {0, 0, width, height}. The source crop is done by video_janela_fonte. Before videoInfo, vidW/vidH are
// still those of the previous media (or 1920x1080); when it arrives with another size, the window is reapplied (see the videoInfo block).
static void expJanelaAplicar(void) {
  SDL_Rect src, dst;
  if (!expWin[0] || !sdlExpJanela || janW < 1 || janH < 1) return;
  src.x = 0; src.y = 0; src.w = vidW > 0 ? vidW : 1920; src.h = vidH > 0 ? vidH : 1080;
  dst = escDst(janX, janY, janW, janH);
  expSrcW = src.w; expSrcH = src.h;
  printf("[video] janela exportada (quadro %dx%d) -> %d\n", src.w, src.h,
         sdlExpJanela(expWin, &src, &dst));
  fflush(stdout);
}

// Called ONCE by main, with the drawable that SDL delivered. It stays at 1920x1080 (scale 1, the C9 path) if something invalid comes.
void video_escala_definir(int sw, int sh) {
  if (sw < 1 || sh < 1) return;
  escW = sw; escH = sh;
  printf("[video] escala da janela %.3fx%.3f (superficie %dx%d, layout 1920x1080)%s\n",
         (double)sw / 1920.0, (double)sh / 1080.0, sw, sh,
         (sw == 1920 && sh == 1080) ? "" : " — HIPOTESE: destino lido no espaco da superficie (#176)");
  fflush(stdout);
  // A rectangle already stored in old pixels does not exist: the dedup cache is in layout units, which did not change, so there is nothing to invalidate.
}

void video_janela(int x, int y, int w, int h) {
  long tarefa = 0;
  int cheia = (x == 0 && y == 0 && w == 1920 && h == 1080);
  if (w < 1 || h < 1) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > 1920) w = 1920 - x;
  if (y + h > 1080) h = 1080 - y;
  if (w < 1 || h < 1) return;
  if (x == janX && y == janY && w == janW && h == janH) return;  // without repeating the same rect on every frame
  janX = x; janY = y; janW = w; janH = h;
  // The simple window changes the plane without going through the source/destination pair, the cache would stop reflecting what was applied and would swallow the next identical call
  // (this was "Blue restores the UI but the video stays at the PiP size": the full-screen pair was equal to the last one sent, and the dedup discarded it).
  fonX = -1; dstX = -1;
  if (!ligado || !midia[0]) return;   // no media stuck, applying would be into the void
  if (!acb && !expWin[0]) return;
  printf("[video] janela %d,%d %dx%d cheia=%d\n", x, y, w, h, cheia);
  fflush(stdout);
  if (expWin[0]) {
    expJanelaAplicar();
    return;
  }
  { SDL_Rect d = escDst(x, y, w, h);
    acbJanela(acb, d.x, d.y, d.w, d.h, cheia, &tarefa); }
}

// uMS's response to setDisplayWindow, LOGGED, and AGIDA.
//
// The source/destination signature has not yet been confirmed on this TV (ls-monitor was postponed, the TV was busy). If it is wrong, the request is refused and the plane keeps the
// earlier rectangle, that is, the symptom would again be "black screen on zoom", exactly the error this round corrected. So the refusal cannot pass silently: at the first returnValue:false
// the module GIVES UP on the uMS path and goes back to acbJanela in full screen. The zoom is lost, which is a feature; the image is not lost, which is the film. Erring on the side of
// continuing to show video is the only defensible choice while this has not been measured.
static int semUms;   // 1 after uMS refused setDisplayWindow

static int aoJanela(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  (void)h; (void)u;
  printf("[video] setDisplayWindow -> %s\n", p ? p : "(nulo)");
  fflush(stdout);
  if (p && strstr(p, "\"returnValue\":false")) {
    long tarefa = 0;
    semUms = 1;
    printf("[video] uMS recusou o recorte de fonte; voltando a tela cheia pelo ACB\n");
    fflush(stdout);
    janX = janY = 0; janW = 1920; janH = 1080;
    if (acb) acbJanela(acb, 0, 0, escW, escH, 1, &tarefa);
  }
  return 1;
}

// REAL ZOOM: crops the SOURCE and keeps the destination within the screen.
//
// uMS accepts both rectangles in the same call, `source` in coordinates of the DECODED FRAME and `destination` in screen coordinates. Enlarging is then not inflating the destination
// (which blacks out the plane), but asking for a SMALLER piece of the source for the same destination: that is how the black bar embedded in the frame leaves the visible area.
// It is the same image the web produces with transform: scale(), only computed on the correct side of the scaler.
//
// Keeps acbJanela for the full-screen case without a crop, which already worked.
void video_recorte_reaplicar(void) {
  long tarefa = 0;
  SDL_Rect d;
  if (fonX < 0 || !ligado || !midia[0] || !acb || !acbJanelaCustom) return;
  d = escDst(dstX, dstY, dstW, dstH);
  printf("[video] recorte repetido: fonte %d,%d %dx%d -> destino %d,%d %dx%d -> %d\n",
         fonX, fonY, fonW, fonH, dstX, dstY, dstW, dstH,
         acbJanelaCustom(acb, fonX, fonY, fonW, fonH, d.x, d.y, d.w, d.h,
                         (dstX == 0 && dstY == 0 && dstW == 1920 && dstH == 1080), &tarefa));
  fflush(stdout);
}

void video_janela_fonte(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh) {
  char b[420];
  int cheia;
  if (sw < 2 || sh < 2 || dw < 1 || dh < 1) return;
  // uMS already refused once in this session: do not insist. Each new attempt would be another chance to leave the plane in a state without an image.
  if (semUms) { video_janela(dx, dy, dw, dh); return; }
  // Destination pinned to the screen: the same limit that applies to acbJanela.
  if (dx < 0) { dw += dx; dx = 0; }
  if (dy < 0) { dh += dy; dy = 0; }
  if (dx + dw > 1920) dw = 1920 - dx;
  if (dy + dh > 1080) dh = 1080 - dy;
  if (dw < 1 || dh < 1) return;
  cheia = (dx == 0 && dy == 0 && dw == 1920 && dh == 1080);
  if (sx == fonX && sy == fonY && sw == fonW && sh == fonH &&
      dx == dstX && dy == dstY && dw == dstW && dh == dstH) return;
  fonX = sx; fonY = sy; fonW = sw; fonH = sh;
  dstX = dx; dstY = dy; dstW = dw; dstH = dh;
  janX = dx; janY = dy; janW = dw; janH = dh;   // o reaplicar do bind usa estes
  if (!ligado || !midia[0]) return;
  // Format of com.webos.service.tv.display: `sourceInput` is the crop in the decoded frame, `displayOutput` the rectangle on the screen, `sink` MAIN because the video goes to the main plane
  // (the secondary is the PIP).
  snprintf(b, sizeof b,
           "{\"sink\":\"MAIN\",\"fullScreen\":%s,"
           "\"sourceInput\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d},"
           "\"displayOutput\":{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}}",
           cheia ? "true" : "false", sx, sy, sw, sh, dx, dy, dw, dh);
  printf("[video] fonte %d,%d %dx%d -> destino %d,%d %dx%d\n",
         sx, sy, sw, sh, dx, dy, dw, dh);
  fflush(stdout);
  // webOS 5+: the crop lives in the exported window. `org` is the whole frame, `src` the requested piece and `dst` the rectangle on the screen, the same three roles as sourceInput/displayOutput
  // of tv.display, only said to SDL.
  if (expWin[0]) {
    SDL_Rect org, src, dst;
    org.x = 0;  org.y = 0;  org.w = vidW > 0 ? vidW : 1920; org.h = vidH > 0 ? vidH : 1080;
    src.x = sx; src.y = sy; src.w = sw; src.h = sh;
    dst = escDst(dx, dy, dw, dh);
    if (sdlExpRecorte && sdlExpRecorte(expWin, &org, &src, &dst)) return;
    // Refused (or does not exist): falls back to full screen without a crop by the same rule as the ACB, the zoom is lost, not the image.
    printf("[video] janela exportada recusou o recorte; sem zoom\n"); fflush(stdout);
    semUms = 1;
    video_janela(dx, dy, dw, dh);
    return;
  }
  // The path is the ACB, not luna directly: the hub refuses the app on tv.display.
  if (acbJanelaCustom && acb) {
    long tarefa = 0;
    SDL_Rect d = escDst(dx, dy, dw, dh);
    int r = acbJanelaCustom(acb, sx, sy, sw, sh, d.x, d.y, d.w, d.h, cheia, &tarefa);
    printf("[video] acb janela custom -> %d\n", r); fflush(stdout);
    if (r) return;
    printf("[video] acb recusou o recorte; voltando a tela cheia\n"); fflush(stdout);
  }
  semUms = 1;
  video_janela(dx, dy, dw, dh);
  (void)b; (void)aoJanela;
}

double video_pos(void)      { return posSeg; }
double video_duracao(void)  { return durSeg; }
double video_buffer_fim(void) {
  DtsBufferInfo b={0};double end=bufferSeg;
  if(dtsSessao) {
    DtsPlaybackStatus st={0};dts_playback_status(dtsSessao,&st);
    if(!st.failed && st.prepared) {
      if(st.buffered_until>end)end=st.buffered_until;
      if(st.buffer.total>0 && st.buffer.contiguous_bytes>0 && durSeg>0) {
        double estimate=posSeg+(double)st.buffer.contiguous_bytes*durSeg/(double)st.buffer.total;
        if(estimate>end)end=estimate;
      }
      if(durSeg>0 && end>durSeg)end=durSeg;
    }
    return end;
  }
  if(!dtsSessao && moviebuffer_info(&b)>0 && b.total>0 && b.ready_bytes>0 && durSeg>0) {
    // Estimate only the standard buffered rail from measured payload and
    // average file bitrate. No labels, counters or extra player overlay.
    double estimate=bufferSeg+(double)b.ready_bytes*durSeg/(double)b.total;
    if(estimate>end)end=estimate>durSeg?durSeg:estimate;
  }
  return end;
}
// webOS: only the buffer in SECONDS is real (bufferRange of uMS); bytes, connections and frames uMS does not count. The host is that of the requested link (uMS does not say the end).
void video_estatisticas(VideoStats *s) {
  video_stats_vazio(s);
  if (bufferSeg > 0 && bufferSeg >= posSeg) s->bufferSeg = bufferSeg - posSeg;
  vazao_host_publico(urlAtual, s->host, sizeof s->host);
}
int    video_tocando(void)  { return tocando; }
int    video_pronto(void)   { return pronto; }
// The "STARTS PAUSED" OF DOLBY VISION IN MKV (#203, owner's C9, 08/10). On the dedicated path `pronto` goes up on loadCompleted (sincronizarPlanoDts: prepared && native_loaded), but the
// first frame only comes after the worker fills the pipeline: 3.4 s on the C9 on 07/10 (loadCompleted 204769, `playing` 208141) and 10 s on the slow source of 08/10 (516911 -> 526691).
// The worker does NOT pause anything there (worker-rate pause=0, native-play-accepted count=1 right after the loadCompleted). What read "ready and not playing" as a pause was the player:
// player_carregando() = !video_pronto() was already 0, and the pause panel came up at 5 s (PAUSAO_ESPERA_MS) with the title card, and the "resume for whoever opens paused" (2.5 s after
// ready) sent a seek that reloads the path. This separates the preroll from the pause: loaded, without `playing`, not our pause.
int    video_iniciando(void) {
  return dtsSessao && pronto && !tocando && !pausaPedida && !falhou && !terminou;
}
void   video_dv_segurar(int segurar) { dvSegurar = segurar ? 1 : 0; }

// --- THE DV SCREEN (dvtela.h) -------------------------------------------------
void video_dv_fase(VideoDvFase *f) {
  int nosso = dtsSessao && dtsModoDv;
  if (!f) return;
  memset(f, 0, sizeof *f);
  f->sessao = dvSessaoN;
  f->sondado = dvSondado; f->perfil = dvMkvPerfil; f->el = dvMkvEl;
  if (dvAudioMkvOrd >= 0 && dvAudioMkvOrd < dvAudios && dvAudioDe[0]) {
    f->audioTrocado = 1;
    snprintf(f->audioDe, sizeof f->audioDe, "%s", dvAudioDe);
    snprintf(f->audioPara, sizeof f->audioPara, "%s", dvAudioCodec[dvAudioMkvOrd]);
  }
  f->caminho = dtsModoDv && dtsTentou;
  f->fonteAberta = nosso && (dvFonteAberta || dtsRevisao > 0);
  f->carregado = nosso && pronto;
  f->dvConfirmado = nosso && !strcmp(vidHdr, "DolbyVision");
  f->tocando = nosso && tocando;
  f->recusa = dvNao;
  f->falhou = falhou;
}
int video_dv_candidato(const char *url) {
  return dvPedido && !fonteMp4 && url && !nv_url_e_mp4(url) && dvLiberadoNestaTv();
}
// The HDR10 of the TV player, covered by the screen, stays MUTE. setVolume is the same as the mute trailer (uMS, by mediaId); normal playback never touches the volume, so giving it back
// means going back to 100. The DV path is another mediaId, with its own volume (dts_playback: 100 on every load).
static void dvSilenciarTv(void) {
  char b[128];
  if (!dvSilencio || dvSilenciado || dtsSessao || !ligado || !midia[0]) return;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"volume\":0}", midia);
  chamar("setVolume", b, soLog);
  dvSilenciado = 1;
  printf("[dv] tela cobrindo: player da TV mudo\n"); fflush(stdout);
}
void video_dv_tela(int cobrindo) {
  char b[128];
  cobrindo = cobrindo ? 1 : 0;
  dvSilencio = cobrindo;
  if (cobrindo) { dvSilenciarTv(); return; }
  if (dvSilenciado && !dtsSessao && ligado && midia[0]) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"volume\":100}", midia);
    chamar("setVolume", b, soLog);
    printf("[dv] tela saiu: volume do player da TV de volta\n"); fflush(stdout);
  }
  dvSilenciado = 0;
}
// "Watch now in HDR10": this source no longer tries DV. With the path already open, it goes back to the TV player at its starting point (the preroll has not moved yet); before that, it only
// turns it off and the TV player carries on.
void video_dv_recusar(void) {
  dvNao = VIDEO_DV_NAO_PESSOA;
  dvHabilitado = 0; mkvRetryEm = 0;
  if (dtsSessao && dtsModoDv) {
    char lu[sizeof legUrlAtual];
    double alvo = posSeg;
    dtsModoDv = 0;
    printf("[dv] a pessoa escolheu HDR10: volta ao player da TV em %.1fs\n", alvo); fflush(stdout);
    snprintf(lu, sizeof lu, "%s", legUrlAtual);
    if (!recarregarMesmaFonte(alvo, -1, -1, lu)) falhou = 1;
    ack_publicar();
  } else { printf("[dv] a pessoa escolheu HDR10\n"); fflush(stdout); dvVoltarEntrada(); }
}
// There is media loaded. The hole in the surface uses THIS and not loadCompleted: opening the hole early costs nothing (behind it there is only the video plane), and waiting for the event would
// leave the screen drawn over the video if the event changes name or never comes.
int    video_ativo(void)    { return midia[0] != 0; }
// Real pipeline error on the current source ("Playing error" and the like). Cleared on the next video_tocar. The channel watchdog uses this to switch source, without the flag, a pipeline that
// loads and dies right after would never trigger the next one in the list.
int    video_falhou(void)   { return falhou; }
const char *video_erro_texto(void) { return erroTexto; }
int    video_decoder_anunciou(void) { return viuVideo; }
int    video_audio_nao_suportado(void) { return audioNaoSup; }
int    video_seek_desistiu(void) { return seekRetry.desistiu; }
int    video_terminou(void) { return terminou; }
int    video_conflito_recurso(void) { return 0; }
unsigned video_bufferando_ms(void) {
  Uint32 d = bufferandoDesde;
  // Waiting to reconnect is not "source that died without saying so": the watchdog (app.c) cannot switch source while the reconnection state machine decides.
  if (!d || nv_recon_ativa(&recon)) return 0;
  // 1 and not 0 when the stamp has just been set: 0 is the value reserved for "not buffering", and returning it in the first millisecond would say the opposite of what happened.
  { Uint32 v = SDL_GetTicks() - d; return v ? (unsigned)v : 1u; }
}

int  video_n_audio(void)   { return nAudio; }
int  video_n_legenda(void) { return nLeg; }
const VideoFaixa *video_audio(int i)   { return (i >= 0 && i < nAudio) ? &faixaAudio[i] : NULL; }
const VideoFaixa *video_legenda(int i) { return (i >= 0 && i < nLeg) ? &faixaLeg[i] : NULL; }
int video_legenda_ordinal_mkv(int i) { return (i >= 0 && i < nLeg) ? faixaLeg[i].ordinalMkv : -1; }

// See video.h. Derived from the two signals that already exist, with no new state: the probe "came back" when it is neither pending nor running. Before the sourceInfo both are 0 and this would
// say "came back", but then nLeg is also 0 and there is no track to choose, so nobody asks.
int video_mkv_sondado(void) {
  if (dtsSessao) return dtsRevisao ? 1 : 0;
  if (!urlAtual[0] || fonteMp4) return 2;
  return (mkvPendente || fioMkvVivo) ? 0 : 1;
}

// Fires the probe NOW, outside the video buffer trigger of video_bombear. Called by the subtitle sheet (#92, webOS 25): the person chose a track and the ordinal only exists after the probe, waiting
// for 20 s of buffer that on a slow source never arrive left the ASS track with the TV in silence, without a log line saying why. The 320 KB compete with the buffer (measured), but the mkvass
// collection that comes next asks for more than that.
void video_sondar_mkv_agora(void) {
  if (dtsSessao || !mkvPendente || fioMkvVivo || !urlAtual[0]) return;
  mkvPendente = 0;
  if (nv_url_e_mp4(urlAtual)) return;   // .mp4 never has Matroska Tracks
  fioMkvVivo = 1;
  printf("[mkv] sonda do cabecalho disparada (buffer %.0f s a frente)\n", bufferSeg - posSeg);
  fflush(stdout);
  mkvFioSessao = __atomic_load_n(&sessao, __ATOMIC_ACQUIRE);
  if (pthread_create(&fioMkv, NULL, lerMkv, NULL) != 0) fioMkvVivo = 0;
  else pthread_detach(fioMkv);
}
int  video_audio_atual(void)   { return audioAtual; }
int  video_legenda_atual(void) { return legAtual; }
int  video_tem_atmos(void)        { return vidAtmos; }
// The BADGE now comes from the PIPELINE, not from the source's claim.
//
// `vidDV` is what the addon CLAIMED about the URL, and it remains what the bind describes to tv.display (montarVideoData reads vidDV, not this function), there the claim is the only information
// available before there is an image, and without it there is no way to ask for Dolby Vision. But for the BADGE it is the wrong source: it is MEASURED on this TV that an MKV announced as DV comes
// back with hdrType "HDR10" in videoInfo. Turning the badge on from the claim made the screen announce Dolby Vision over an HDR10 stream, and a badge that lies is worse than a missing badge,
// because it is what the owner trusts to know whether he got the good version.
//
// Before videoInfo arrives, vidHdr is "none" and the answer is 0: no badge for a few seconds is honest; a badge that appears and is then contradicted is not.
int  video_tem_dolby_vision(void) {
  return !strcasecmp(vidHdr, "DolbyVision") || !strcasecmp(vidHdr, "dolby_vision");
}
// Raw hdrType from the pipeline, so the screen can say "HDR10" when it is HDR10 instead of staying silent. "none" when the stream is SDR or it is not yet known.
const char *video_hdr(void)       { return vidHdr; }
int  video_largura(void)          { return vidW; }
int  video_altura(void)           { return vidH; }

// See the "BLACK SCREEN WITH AUDIO PLAYING" block in video.h. It reuses the machinery of `recuperando`, which already knows how to reload the source and return to the position, reimplementing the reload
// here would be a second path to the same thing, and the load has to happen on the main thread.
// The webOS tv.display has the sourceInput/displayOutput pair: asking for a SMALLER piece of the frame for the same destination is a real crop.
int  video_recorte_fonte(void) { return 1; }

int  video_pode_forcar_sdr(void) { return urlAtual[0] != 0; }
void video_forcar_sdr(void) {
  if (!urlAtual[0]) return;
  semDVForcado = 1;
  if (recuperando) return;            // a reload is already on its way
  recuperando = 1;
  retomarEm = posSeg;
  printf("[video] pedido manual: recarregar sem HDR em %.1fs "
         "(hdr do pipeline=%s, fonte afirmava DV=%d)\n",
         posSeg, vidHdr, dvPedido);
  fflush(stdout);
}

void video_definir_dv(int dv) { dvPedido = dv ? 1 : 0; }

void video_escolher_audio(int i) {
  char b[192];
  const VideoFaixa *f = video_audio(i);
  if (dtsSessao && f) {
    if (f->stream_index < 0) return;
    if (!strcmp(f->codec, "dts") ||
        (dtsModoDv && (!strcmp(f->codec, "eac3") || !strcmp(f->codec, "ac3")))) {
      dts_playback_seek(dtsSessao, posSeg);
      dts_playback_audio(dtsSessao, f->stream_index);
      audioAtual = i;
    } else {
      VideoFaixa target = *f;
      double alvo = posSeg;
      char lu[sizeof legUrlAtual];
      snprintf(lu, sizeof lu, "%s", legUrlAtual);
      /* Match the native list after it arrives; demux ordinals need not match. */
      dtsNativeTarget = target; dtsNativePending = 1;
      /* A track the Dolby Vision path cannot feed: the TV player takes the
       * rest of this source (HDR10), and the path does not come back. */
      if (dtsModoDv) { dtsModoDv = 0; dvHabilitado = 0; }
      if (recarregarMesmaFonte(alvo, -1, -1, lu)) dtsTentou = 0;
      else dtsNativePending = 0;
    }
    return;
  }

  if (!ligado || !midia[0] || !f) return;
  /* Unsupported audio belongs to the previous selection. Give the new native
   * track a chance before allowing its own codec error to trigger conversion. */
  if (i != audioAtual) audioNaoSup = 0;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"audio\",\"index\":%d}",
           midia, f->numero);
  chamar("selectTrack", b, soLog);
  audioAtual = i;
}

void video_escolher_legenda(int i) {
  char b[192];
  if (dtsSessao) {
    const VideoFaixa *f = video_legenda(i);
    if (i >= 0 && (!f || f->stream_index < 0)) return;
    legAtual = i < 0 ? -1 : i; legUrlAtual[0] = 0;
    dts_playback_subtitle(dtsSessao, f ? f->stream_index : -1);
    if (f) dts_playback_seek(dtsSessao, posSeg);
    return;
  }
  if (!ligado || !midia[0]) return;
  if (i >= 0) {
    const VideoFaixa *f = video_legenda(i);
    if (f && f->numero < 0) i = -1;
  }
  if (i < 0) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":false}", midia);
    chamar("setSubtitleEnable", b, soLog);
    legAtual = -1;
    legUrlAtual[0] = 0;
    return;
  }
  { const VideoFaixa *f = video_legenda(i);
    if (!f) return;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":true}", midia);
    chamar("setSubtitleEnable", b, soLog);
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"text\",\"index\":%d}",
             midia, f->numero);
    chamar("selectTrack", b, soLog);
    legAtual = i;
    legUrlAtual[0] = 0;   // went back to a track of the file
    aplicarEstilo(); }
}

// The chosen style, stored because the PIPELINE IS BORN ON EVERY LOAD and inherits nothing from the previous video. Reapplied on loadCompleted and whenever the subtitle is (re)selected.
static VideoLegendaEstilo estilo = { 120, 0, 0, 3, 1, 0, 0, 0 };
static int temEstilo;

static void aplicarEstilo(void) {
  char b[256];
  if (dtsSessao) return;
  if (!ligado || !midia[0] || !temEstilo) return;
  /* The built-in one still belongs to uMS: it reduces the percentage to the five steps. */
  { int p=estilo.tamanho, t=p<=70?0:p<=100?1:p<=130?2:p<=165?3:4;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"fontSize\":%d}", midia, t);
    chamar("setSubtitleFontSize", b, soLog); }
  { int c = estilo.cor;
    if (c < 0 || c >= VIDEO_LEG_NCORES) c = 0;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charColor\":\"%s\"}",
             midia, VIDEO_LEG_CORES[c]);
    chamar("setSubtitleCharacterColor", b, soLog); }
  // Opacity OF THE LETTER, separate from the background's. The handler exists in the C9 firmware (`setSubtitleCharacterOpacity`) and takes 0..255. Three levels avoid an endless sheet on the
  // remote and keep the text readable over video.
  { int op = estilo.opacidade == 3 ? 64 : estilo.opacidade == 2 ? 128
           : estilo.opacidade == 1 ? 191 : 255;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charOpacity\":%d}", midia, op);
    chamar("setSubtitleCharacterOpacity", b, soLog); }
  // The background is the color+opacity pair: without declaring the color, changing only the opacity has nothing to reveal.
  { int f = estilo.fundo; if (f < 0) f = 0; if (f > 4) f = 4;
    int op = f == 4 ? 255 : f * 64;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"bgColor\":\"black\"}", midia);
    chamar("setSubtitleBackgroundColor", b, soLog);
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"bgOpacity\":%d}", midia, op);
    chamar("setSubtitleBackgroundOpacity", b, soLog); }
  // A folha oferece 0..7; o uMS quer -3..4.
  { int p = estilo.posicao; if (p < 0) p = 0; if (p > 7) p = 7;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"position\":%d}", midia, p - 3);
    chamar("setSubtitlePosition", b, soLog); }
  // CHECKED ON SCREEN: "uniform" draws an outline around the letters. "none" is the borderless one. The uMS return is no proof here, it answered returnValue:true even for invented values.
  { const char *ed = estilo.borda == 2 ? "dropShadow"
                   : (estilo.borda == 1 ? "uniform" : "none");
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charEdgeType\":\"%s\"}",
             midia, ed);
    chamar("setSubtitleCharacterEdge", b, soLog);
    static const char *const colors[] = {"black", "white", "yellow", "green", "blue", "red"};
    int c = estilo.corBorda;
    if (c < 0 || c >= VIDEO_LEG_NCORES) c = 0;
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"charEdgeColor\":\"%s\"}", midia, colors[c]);
    chamar("setSubtitleCharacterEdgeColor", b, soLog); }
  if (estilo.atrasoMs) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"sync\":%d}", midia, estilo.atrasoMs);
    chamar("setSubtitleSync", b, soLog);
  }
}

void video_legenda_estilo(const VideoLegendaEstilo *e) {
  if (!e) return;
  estilo = *e;
  temEstilo = 1;
  aplicarEstilo();
}

void video_definir_mp4(int ehMp4) { fonteMp4 = ehMp4; }

void video_legenda_externa(const char *url) {
  char b[1400], reconhecivel[1024];
  if (dtsSessao && url && *url) {
    dts_playback_subtitle(dtsSessao, -1); legAtual = -1;
    snprintf(legUrlAtual, sizeof legUrlAtual, "%s", url);
    legenda_carregar(url); return;
  }
  if (!ligado || !midia[0] || !url || !*url) return;
  // uMS downloads and syncs by itself, the app just points. It is what allows using an OpenSubtitles subtitle on a file that carries none embedded. On this LG, URI /file/123 produced errorCode 210
  // "Unknown Subtitle"; the SAME file served as /file/123.srt is recognized by its format.
  video_normalizar_url_legenda(url, reconhecivel, sizeof reconhecivel);
  snprintf(b, sizeof b,
           "{\"mediaId\":\"%s\",\"uri\":\"%s\",\"preferredEncodings\":[\"UTF-8\"]}",
           midia, reconhecivel);
  chamar("setSubtitleSource", b, soLog);
  snprintf(legUrlAtual, sizeof legUrlAtual, "%s", reconhecivel);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":true}", midia);
  chamar("setSubtitleEnable", b, soLog);
  aplicarEstilo();
  printf("[video] legenda externa: %.80s\n", reconhecivel);
  fflush(stdout);
}

// Response of setPlayRate. The context carries the session and the requested value, so that a late response from a pipeline that has already left does not turn off the line.
static int aoVelocidade(LSHandle *h, LSMessage *m, void *u) {
  const char *p = lsPayload(m);
  unsigned ctx = (unsigned)(uintptr_t)u, minhaSessao = ctx >> 10;
  int cent = (int)(ctx & 0x3ffu), ok = p && strstr(p, "\"returnValue\":true") != NULL;
  (void)h;
  if (!ok) printf("[video] setPlayRate: %.200s\n", p ? p : "(nulo)");
  if (minhaSessao != (sessao & 0x3fffffu)) return 1;
  vel_log(cent, ok ? "plataforma ok" : "plataforma recusou");
  if (!ok) { velRecusada = 1; velPedida = 100; }
  return 1;
}

// Only sends with the pipeline ready AND playing: there is no proof that setPlayRate on a paused media does not resume it, and the pause is the person's. Paused, the request waits for play.
static void velBombear(void) {
  char b[160];
  int v = velPedida;
  if (velRecusada || !ligado || !midia[0] || !pronto || !tocando || v == velEnviada) return;
  velEnviada = v;
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"playRate\":%d.%02d,\"audioOutput\":true}",
           midia, v / 100, v % 100);
  chamarCtx("setPlayRate", b, aoVelocidade,
            (void *)(uintptr_t)(((sessao & 0x3fffffu) << 10) | ((unsigned)v & 0x3ffu)));
}

int  video_velocidade_suportada(void) { return !velRecusada; }
void video_velocidade(int c) {
  if (c <= 0 || c > 400) c = 100;
  if (velRecusada) return;
  velPedida = c;
}
int  video_velocidade_atual(void) { return velRecusada ? 100 : velPedida; }
void video_velocidade_recusada(void) {
  velRecusada = 1; velPedida = 100;
  // Undoes it on the pipeline too (setPlayRate may have taken effect halfway).
  if (ligado && midia[0]) {
    char b[160];
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"playRate\":1.00,\"audioOutput\":true}", midia);
    chamar("setPlayRate", b, soLog);
  }
  velEnviada = 100;
}
int  video_velocidade_bloqueada(void) { return 0; }

static int encerrarLaco(void *l) {
  loopParar(l);
  return 0; // remove a fonte
}

void video_encerrar(void) {
  if (!ligado) return;
  video_parar();
  // Up to here the unload still counts (bus alive). From here on no loop callback acts, and the thread is stopped/AWAITED before the handle disappears.
  __atomic_store_n(&encerrando, 1, __ATOMIC_RELEASE);
  if (bindJoinable) { pthread_join(fioBind, NULL); bindJoinable = 0; }
  if (acb) { if (acbFinalizar) acbFinalizar(acb); acbDestruir(acb); acb = 0; }
  acbTipoAtual = acbTipoFalhou = -1;
  if (expWin[0] && sdlExpDestruir) { sdlExpDestruir(expWin); expWin[0] = 0; }
  // The loop uses the default context (loopNovo(NULL, 0)). The source stays pending until it runs: a quit right BEFORE the run is lost and hangs the join (#205).
  // High priority (-100 = G_PRIORITY_HIGH), without waiting for the context to become idle.
  // The join still waits for callbacks in flight before releasing the LS2 handle.
  if (laco) loopAgendar(-100, encerrarLaco, laco, NULL);
  pthread_join(fio, NULL);
  if (bus && lsUnregister) {
    erroLimpar();
    lsUnregister(bus, ERRO);
    erroLimpar();
    bus = NULL;
  }
  protetorLigado = 0;
  ligado = 0;
  ack_publicar();
}
// Converted playback uses the same GL text overlay as external subtitles.
int video_legenda_nativa(char *d, int t) {
  if (dtsSessao && t > 0)
    return dts_playback_subtitle_text(dtsSessao, posSeg - estilo.atrasoMs / 1000.0, d, (size_t)t);
  if (d && t > 0) d[0] = 0;
  return 0;
}

#endif

#endif  /* !__EMSCRIPTEN__ */
