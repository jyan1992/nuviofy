// Samsung .tpk player. What plays is the .NET host (Tizen.Multimedia.Player, tizen-tpk/Program.cs), on the TV's video plane, below the GLWindow; here there is only the state the rest of the app reads (video.h) and the calls to the host.
//
// The host registers its functions once (nv_tpk_video_registrar) and reports what happens through nv_tpk_video_evento, from any thread. The app reads the state on its own thread; for that reason the fields are volatile and nothing here blocks.
//
// Tracks: the host sends the list after the prepare (nv_tpk_video_faixa) and the app chooses one through hEscolher. EMBEDDED subtitles: the player delivers the text per event (SubtitleUpdated, with duration) and the app draws it, as in the Tizen web build. EXTERNAL subtitles (OpenSubtitles/addon) do not go through here at all: legenda.c downloads and draws them.
//
// #269: embedded TEXT subtitles in an MKV (ASS, SRT, WebVTT) no longer depend on SubtitleUpdated: faixas.c hands the track to the app's overlay, which reads it from the MKV by Range (mkvass.c, wired here through mkvass_aceitar_texto), and the player's subtitle stays "off" (legAtual = -1: whatever text it sends is not drawn, so there is no double drawing). The native path remains for sources that are not MKV, for a track without a pair in the header, and for the mkvass no-go, and it now leaves a trace: "[video] tpk: first subtitle cue ..." or "... no subtitle cue in 60 s ...".
#ifdef NV_TPK
#include "video.h"
#include "mediaurl.h"
#include "video_reconexao.h"
#include "idioma.h"
#include "linguas.h"
#include "audioescolha.h"
#include "mkv.h"
#include "capmkv.h"
#include "mkvass.h"
#include "rede.h"
#include "faixasmkv.h"
#include "velocidade.h"
#include "vazao.h"
#include "ajustes.h"
#include "proxyts.h"
#include "dts/dts_hls_tpk.h"
#include "dts/dts_remux.h"
#include "cdnlink.h"
#include "debrid.h"
#include "mkvfix.h"
#include <SDL2/SDL.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

typedef void (*FnAbrir)(const char *url, const char *cabecalhos);
typedef void (*FnSemArg)(void);
typedef void (*FnInt)(int);
typedef void (*FnRet)(int x, int y, int w, int h);
typedef int  (*FnPos)(void);

static FnAbrir  hAbrir;
static FnSemArg hParar;
static FnInt    hPausar, hBuscar, hVolume;
static FnRet    hJanela;
typedef void (*FnAspecto)(int, int, int, int, int, int, int, int);
static FnAspecto hAspecto;
static int ultRoiX, ultRoiY, ultRoiW, ultRoiH, temRoi;
static int planoX, planoY, planoW, planoH;
static int ultLegX, ultLegY, ultLegW, ultLegH;
static FnPos    hPos;
typedef void (*FnEscolher)(int tipo, int idx);
static FnEscolher hEscolher;

#define MAX_FAIXAS 32
static VideoFaixa faixaAudio[MAX_FAIXAS], faixaLeg[MAX_FAIXAS];
static volatile int nAudio, nLeg, audioAtual, legAtual = -1;
static SDL_mutex *travaLeg;
static char legTexto[1024];
static Uint32 legAte;
// Host cue callbacks may run on another thread; only access under travaLeg.
static int legCuesBloqueados = 1;
// #269 DIAGNOSTIC OF SubtitleUpdated. No TV log had ever shown a native cue arriving, so it was not known whether the event fires on Tizen 9. Under travaLeg: `legEnvAtivo`/`legEnvEm` = whether and when a track was written to the player; `legEnvFaixa` = which one; `legCueSessao` = whether any cue has come in this session; `legCueEnv` = whether a cue has come after the write. `legSemCueMs` (app thread) = time PLAYING since the write, without a cue.
static Uint32 legEnvEm, legAbriuEm;
static int legEnvAtivo;
static int legEnvFaixa = -1, legCueSessao, legCueEnv, legSemCueLogado;
static Uint32 legSemCueMs, legBombeouEm;
#ifndef LEG_SEM_CUE_MS
#define LEG_SEM_CUE_MS 60000u   // o teste encurta
#endif

static char urlAtual[NV_MEDIA_URL_MAX];
static char cabecalhos[2048];
static volatile int ativo, pronto, falhou, terminou, tocando, largura, altura;
// video_parar until the next video_tocar: nothing opens the converter (convIniciar).
static int parado;
static volatile int conflito;   // ver video_tpk_log_host
static volatile int durMs, bufferando;
// SPEED (#202, video.h). The host applies it through escolher(3, centesimos), Player.SetPlaybackRate, and answers in the EV_VELOCIDADE event (a = centesimos, b = 1 accepted / 0 refused). The Tizen.Multimedia documentation says SetPlaybackRate throws InvalidOperationException on "Streaming playback", and every source in the app is streaming: the line appears, the first request is the proof, and the refusal hides it for the rest of the run.
static volatile int velPedida = 100, velEnviada = 100, velRecusada;
static volatile Uint32 bufferDesde;
static volatile int bufPct;   // o ultimo evento 7 do host (0..100)
static unsigned sessao;
// The host reports numeric errors from another thread. Preserve that evidence
// for the source failure screen without guessing a codec or network cause.
static atomic_uint erroDetalhe;
static atomic_int temErroDetalhe;
// DEFERRED SELECTION (see escolhasPendentes). The track choice is born too
// soon after open and the write is swallowed: measured on the TV, the subtitle
// write at 0.00 s of the first tick was accepted by the player's bookkeeping
// and NEVER applied to the demuxer. Audio only needed the deferral (measured:
// the Korean audio came up right); the subtitle waits for the player to settle.
// Counted from the first FRAME, not from EV_TOCANDO - see escolhasPendentes.
static volatile int comecou;                 // the FRAME arrived (not EV_TOCANDO)
static Uint32 comecouEm;                     // when the frame arrived (SDL clock)
static volatile int audioComecou;            // audio only needs the first tick
static int audioPend = -1, legPend = -1;     // choice waiting to be written
// A seek landing right after a track write resets demuxer selection to track 0.
// Choices wait while a seek is in flight and re-send if the seek collided.
static int legReescrever = -1;
static int legEscrito = -1;
static int seekNearWrite;
static atomic_int legSeekChegou;
#define LEG_ESPERA_SEEK_MS 10000u
static Uint32 legEsperaSeekEm;

// RECONNECTION (video_reconexao.h). Event 5 arrives from any thread and only NOTES it; the decision and the reload belong to video_bombear. The error class comes from the event code or from the "erro ConnectionFailed" line that the host logs just before it (Video.cs, ErrorOccurred).
static NvReconexao recon;
static int reconProxima, reconPermitida, reconIniciou;
static volatile int reconErroPend, reconErroCod, reconLinhaRede;
// Choices at the moment of the drop, and what has to be given back when the reload opens.
static int reconAudio = -1, reconLeg = -1;
static volatile int reconFaixasPend;
static int reconBuscarMs = -1;
// #412: relogio congelado com estado Playing, fora de pausa/buffer/seek.
#define TPK_PRESO_MS 15000u
static Uint32 progressoEm;
static double progressoPos;
static int vigiaAtiva, pausaPedida;
static atomic_int vigiaReiniciar;
static atomic_int playerPreso = -2;   // -2 = no warning (0 is a valid clock)
// Last query of >= 5 s (0 = none). It only counts when recent: one slow isolated query must not arm the watchdog during a legitimate pause.
#define TPK_LENTA_VALE_MS 11000u   // ~2 consultas de 5 s seguidas
static atomic_uint consultaLentaEm;
static int reconPausa = -1;
// Seek sent without confirmation from the host: the recovery resumes on it.
static atomic_int buscaAlvoMs = -1;
static int reconAlvoMs = -1;

// MKV HEADER (#206). The host player only gives the language of each track; the Name ("Forced", "DD 5.1"), the FlagForced and the channels are in the TrackEntry, and the .wgt already shows them for that reason. Source, in this order: the stretch that the mkvass pre-fetch has already read (no network, the common case: in the 1.6.5 log on the QE65Q80A the header arrived BEFORE the tracks), otherwise a Range of its own on a thread, only once the video has been running for 5 s (same trigger as video_tizen.c). RECONNECTION reopens the SAME file: what was read remains valid.
// mkvEstado: 0 nothing to do, 1 searching, 2 thread on the network, 3 read (or gave up).
static MkvFaixa mkvFx[MKV_MAX_FAIXAS];
static volatile int mkvN, mkvEstado, faixasNovas;
// #269: the sheet asked for the probe straight away (video_sondar_mkv_agora); `mkvNaoMkv`: the network probe came back with no TrackEntry at all (it is not an MKV).
static volatile int mkvSondarJa, mkvNaoMkv;
static unsigned mkvGeracao;
// AUDIO THE TV REFUSES (#313). The Samsung does not play DTS (2018+) nor TrueHD: the player only lists the tracks it decodes, so an MKV with only DTS arrives with an empty audio list and the film plays silent, with no error at all. The MKV header (mkvFx) says what the file has; the player's list (nAudio) says what the TV accepted. audioNaoSup = 1 only when EVERY audio track of the file is of a codec the TV does not play AND the TV listed none (a list with at least one track means audio is coming out: no warning). NOT PROVEN on the TV: what the Player returns exactly in that case; the [audio] line of the log is the proof.
static volatile int audioNaoSup, faixasLidas;
static int audioLogado;
static int fonteMp4;
static Uint32 mkvOlhou;

// CONVERSION DTS/TrueHD -> DOLBY DIGITAL (docs/features/dts/README.md). The TV player opens the converted stream from the local server (dts/dts_hls_tpk.c); urlAtual STAYS the original source, because subtitles (mkvass), chapters and the MKV probe read from it. Trigger, without changing anything in what already plays:
//  - EVERY audio track of the MKV is DTS/TrueHD/MLP and the TV listed none (or reported NotSupportedAudioCodec): converts, at the position it was in;
//  - the header was already read before opening (mkvass pre-fetch): it opens converted straight away, without passing through the silent original;
//  - the person chooses, in the audio menu, a DTS/TrueHD track (which the TV does not list): converts that track.
// A file with a track the TV plays keeps playing that one; the DTS/TrueHD tracks appear in the menu with "-> Dolby Digital 5.1". Test setting "Desligado" = like the master.
// Any failure before the first frame returns to the original (silent) and warns.
static struct {
  int ativo;            // o host toca o fluxo convertido
  int track;            // TrackNumber do MKV convertido
  int modo, prog;       // DTSTPK_*; prog = progressivo (posicao com deslocamento)
  char url[256];        // o que o host abriu
  double desloc;        // progressivo: posicao = player + desloc
  int deslocOk;
  int tocou;            // o convertido ja mostrou quadro (desde a ultima abertura)
  int jaTocou;          // ... alguma vez nesta fonte: dai em diante erro e reconexao, nao desistencia
  int desistiu;         // falhou nesta fonte: nao tenta de novo
  int buscarMs;         // seek after opening (switch in the middle of the film), -1 nothing
  Uint32 abriuEm;
  int seekPend; double seekAlvo; Uint32 seekEm;
  int voltar;           // voltando ao original: escolher a faixa `rotuloVolta`
  char rotuloVolta[48];
  int recusadas;        // entradas DTS/TrueHD acrescentadas ao menu (original)
  int offLogado;
  double inicio;        // position of the source where the converted one opened
  int refezProg;        // HLS without an index (MKV without Cues) already rebuilt into continuous TS
  // MP4 / source that is not MKV: the converter's probe runs alongside the original (which keeps playing) and only switches when it finds DTS/TrueHD (convBombear).
  int sondando, naoSup; // naoSup: a TV acusou NotSupportedAudioCodec
  // REOPENING: the converted one opens another player (progressive seek, reconnection, switch in the middle of the film) on a source that has already shown a frame. For the app this is a seek, not a source opening: video_pronto() stays 1 and video_pos() stays at the target, otherwise the "Abrindo fonte" card and the opening deadlines of app.c (aberturaVencida, manual choice) treat the source as dead.
  int reabrindo; double posMantida; Uint32 reabriuEm, reabTocandoEm;
  int fonteTocou;       // this source (original or converted) has already moved > 0.5 s
  double posConhecida;  // last real position of the converted one (never 0 for lack of data)
} cv = { .buscarMs = -1 };
static Uint32 faixasEm;           // when the player's last track list arrived
static volatile int naoSupPend;   // NotSupportedAudioCodec veio do host (outro fio)
// RESCUE BY THE CONVERTER (owner, 16/10/2026). The player reports AudioCodecNotSupported (0xfe6c002e) on a file with only DTS/TrueHD; the error turned into `falhou` on the spot, and the app put the error card and marked the source dead 2 s before the converter took over (TTGA is DTS only: the converted one started playing 21 s behind the card). Now, when conversion is possible, this error opens a window: the converter has up to RESGATE_MS to take over; errors from the original inside this window (the Prepare that fails later) do not count. Without a converter by the end of the window: `falhou`, as before.
#define TPK_ERRO_AUDIO 0xFE6C002Eu
#define RESGATE_MS 20000u
static Uint32 resgateAte;
int video_faixa_dts(const VideoFaixa *f);
static int convIniciar(int track, double pos, const char *motivo);
static void convDesistir(const char *motivo);
static void convVoltar(void);
static int convPossivel(void);
static double posReal(void);

__attribute__((visibility("default")))
void nv_tpk_video_registrar(FnAbrir abrir, FnSemArg parar, FnInt pausar, FnInt buscar,
                            FnInt volume, FnRet janela, FnPos pos) {
  hAbrir = abrir; hParar = parar; hPausar = pausar; hBuscar = buscar;
  hVolume = volume; hJanela = janela; hPos = pos;
}

__attribute__((visibility("default")))
void nv_tpk_video_registrar_faixas(FnEscolher escolher) { hEscolher = escolher; }

__attribute__((visibility("default")))
void nv_tpk_video_registrar_aspecto(FnAspecto janela) { hAspecto = janela; }

void video_escolher_audio(int i);

static int convPossivel(void);
static int faixasDaTv(void);
// THE AUDIO ORDER (audioescolha.h) over the menu list: the tracks the TV plays plus the file's DTS/TrueHD that the menu adds (acrescentarRecusadas; chosen, it converts). Without a choice from the rule, the file's order stands.
static void escolherAudioPreferido(void) {
  AudioCand c[MAX_FAIXAS];
  int i, o, k;
  // Converting, the list is the file's and the track has already been chosen.
  if (cv.ativo || nAudio < 1) return;
  memset(c, 0, sizeof c);   // Casa (17/12/2026): fields added to AudioCand start at "not known"
  for (i = 0; i < nAudio; i++) {
    const VideoFaixa *f = &faixaAudio[i];
    c[i].idioma = f->idioma; c[i].codec = f->codec; c[i].rotulo = f->rotulo; c[i].canais = f->canais;
    c[i].dts = f->numero < 0 || audioesc_dts_truehd(f->codec, f->rotulo);
    c[i].pode = f->numero >= 0 || convPossivel();
    c[i].numero = video_audio_numero_memoria(f);
  }
  k = audioesc_escolher(c, nAudio, &o);
  if (k >= 0 && k == audioAtual) {
    // The proof that the order ran even when nothing changes (BD T3: the TV hides its Japanese DTS and track 0 of it is already the English FLAC).
    printf("[video] audio pela ordem (%s): fica %s (faixa %d de %d; a TV listou %d)\n", audioesc_origem_nome(o),
           faixaAudio[k].rotulo, k + 1, nAudio, faixasDaTv());
    fflush(stdout);
  }
  if (k < 0 || k == audioAtual) return;
  printf("[video] audio pela ordem (%s): %s (faixa %d de %d)%s\n", audioesc_origem_nome(o), faixaAudio[k].rotulo,
         k + 1, nAudio, faixaAudio[k].numero < 0 ? ", DTS/TrueHD: converte" : "");
  fflush(stdout);
  video_escolher_audio(k);
}

// Host, main thread, after the prepare: one call per track (type 0 = audio, 1 = subtitle) and at the end nv_tpk_video_faixas_fim. The counter only goes up at the end, with the whole list written: the app never reads a track half-way.
static VideoFaixa novasA[MAX_FAIXAS], novasL[MAX_FAIXAS];
static int nNovasA, nNovasL;
__attribute__((visibility("default")))
void nv_tpk_video_faixa(int tipo, int idx, const char *lingua) {
  VideoFaixa *f;
  const char *l = lingua ? lingua : "";
  if (tipo == 0) { if (nNovasA >= MAX_FAIXAS) return; f = &novasA[nNovasA++]; }
  else           { if (nNovasL >= MAX_FAIXAS) return; f = &novasL[nNovasL++]; }
  memset(f, 0, sizeof *f);
  printf("[video] tpk faixa %s%d idioma=%s\n", tipo ? "L" : "A", idx, l[0] ? l : "-");
  f->numero = idx;
  f->ordinalMkv = tipo ? idx : -1;
  if (strcmp(l, "und") && strcmp(l, "unknown")) snprintf(f->idioma, sizeof f->idioma, "%s", l);
  if (f->idioma[0]) snprintf(f->rotulo, sizeof f->rotulo, "%s", i18n(ling_nome(f->idioma)));
  else snprintf(f->rotulo, sizeof f->rotulo, "%s %d", i18n(tipo ? "Legenda" : "Áudio"),
                tipo ? nNovasL : nNovasA);
}
__attribute__((visibility("default")))
void nv_tpk_video_faixas_fim(int selAudio, int selLeg) {
  // Second read (the host rereads the audio with the video already playing, #165): only the audio changes; the subtitle the app has already chosen stays.
  int releitura = (nAudio || nLeg) && !nNovasL && nLeg;
  memcpy(faixaAudio, novasA, sizeof novasA);
  audioAtual = selAudio >= 0 ? selAudio : 0;
  if (!releitura) {
    memcpy(faixaLeg, novasL, sizeof novasL);
    legAtual = -1;   // the TV may even have one chosen; it is the app that decides (faixas.c)
    nLeg = nNovasL;
  }
  (void)selLeg;
  nAudio = nNovasA;
  nNovasA = nNovasL = 0;
  faixasNovas = 1;   // video_bombear reapplies the MKV header, if it has already been read
  faixasLidas = 1;
  faixasEm = SDL_GetTicks();
  audioLogado = 0; audioNaoSup = 0;   // o host rele o audio em 2 s (#165): decide de novo
  cv.recusadas = 0;                   // new list: the DTS/TrueHD of the menu come back on the next bombear
  printf("[video] faixas: %d audio, %d legenda%s\n", nAudio, nLeg, cv.ativo ? " (fluxo convertido)" : "");
  fflush(stdout);
  // Converted: the list that counts is the file's (sondaMkv builds it); the player's is only the AC3 track it receives.
  if (cv.ativo) { reconFaixasPend = 0; return; }
  // Reload after reconnection: the tracks the person had, not the preference. With no audio yet (the host rereads in 2 s, #165), the audio waits for the reread.
  if (reconFaixasPend) {
    if (!releitura && reconLeg >= 0 && reconLeg < nLeg) video_escolher_legenda(reconLeg);
    if (nAudio > 0) {
      reconFaixasPend = 0;
      if (reconAudio > 0 && reconAudio < nAudio) video_escolher_audio(reconAudio);
    }
    printf("[video] reconexao: faixas devolvidas (audio %d, legenda %d)\n", reconAudio, reconLeg);
    fflush(stdout);
    return;
  }
  // With the MKV header read, the order runs in sondaMkv, with its labels and the file's DTS/TrueHD in the menu; without it, right away, only with what the TV listed.
  if (mkvN == 0) escolherAudioPreferido();
}

// Host: texto da legenda embutida escolhida, valido por `durMs`.
__attribute__((visibility("default")))
void nv_tpk_video_legenda(const char *texto, int durMs) {
  int primeiroSessao = 0, primeiroEnv = 0, faixa = -1, chars = texto ? (int)strlen(texto) : 0;
  Uint32 agora = SDL_GetTicks(), desdeEnv = 0, desdeAbriu = 0;
  // The player emits an empty cue right after the write; it must not consume
  // the one-shot evidence line, or the log says "0 chars" and nothing more.
  int temTexto = chars > 0;
  if (!travaLeg) return;
  SDL_LockMutex(travaLeg);
    // A cue that arrives DURING the write (blocked) belongs to the old track: it does not prove the new one.
  if (temTexto && !legCueSessao) { legCueSessao = 1; primeiroSessao = 1; desdeAbriu = agora - legAbriuEm; }
  if (temTexto && legEnvAtivo && !legCueEnv && !legCuesBloqueados) {
    legCueEnv = 1; primeiroEnv = 1; desdeEnv = agora - legEnvEm; faixa = legEnvFaixa;
  }
  SDL_UnlockMutex(travaLeg);
  if (primeiroEnv)
    printf("[video] tpk: first subtitle cue after %u ms, %d chars (track=%d, dur %d ms)\n",
           (unsigned)desdeEnv, chars, faixa, durMs);
  else if (primeiroSessao)
    printf("[video] tpk: first subtitle cue of the session %u ms after open, %d chars (no track written)\n",
           (unsigned)desdeAbriu, chars);
  if (primeiroEnv || primeiroSessao) fflush(stdout);
  SDL_LockMutex(travaLeg);
  if (legCuesBloqueados) { SDL_UnlockMutex(travaLeg); return; }
  snprintf(legTexto, sizeof legTexto, "%s", texto ? texto : "");
  legAte = SDL_GetTicks() + (Uint32)(durMs > 0 ? durMs : 3000);
  SDL_UnlockMutex(travaLeg);
}

enum { EV_PRONTO = 1, EV_TOCANDO = 2, EV_PAUSADO = 3, EV_FIM = 4, EV_ERRO = 5,
       EV_TAMANHO = 6, EV_BUFFER = 7, EV_VELOCIDADE = 8,
       EV_PRESO = 9, EV_CONSULTA_LENTA = 10, EV_BUSCOU = 11, EV_BUSCA_FALHOU = 12 };

// SEEK THE TV REFUSES ON AN MKV WITH A HIDDEN INDEX (mkvfix.h). `hostUrl` is what the player really received (CDN link, from the addon or from TorBox): it is that which the probe reads, without going back to the addon.
static char hostUrl[sizeof urlAtual], hostCab[sizeof cabecalhos];
static struct {
  int sondou;            // a sonda deste arquivo ja saiu
  int ativo;             // o player le pelo servidor local
  int pend; double pendAlvo; Uint32 pendEm;   // seek pedido com a sonda em curso
  int avisou;            // "cannot seek" has already been said on this source
  // Text subtitles hidden from the TV (mkvfix.h): the opening waits for the probe when the header has already shown ASS/SSA; otherwise an early reopening.
  int esperando; Uint32 esperaDesde;
  int reabriuLeg;
} mf;
static char mfEspUrl[sizeof urlAtual], mfEspCab[sizeof cabecalhos];
static int mfEsperarAntes(const char *url, const char *cab);
static atomic_int mfRecusas;   // EV_BUSCA_FALHOU (fio do host)
static atomic_int mfAviso;     // video_tpk_aviso_busca consome
static atomic_uint buscaFalhas;  // EV_BUSCA_FALHOU, so cresce (player.c: seek em voo)
static void abrirHost(const char *url, const char *cab) {
  char seguros[sizeof cabecalhos];
  const char *orig = strstr(urlAtual, "://"), *dest = url ? strstr(url, "://") : NULL;
  size_t no = orig ? (size_t)(orig + 3 - urlAtual) + strcspn(orig + 3, "/?#") : 0;
  size_t nd = dest ? (size_t)(dest + 3 - url) + strcspn(dest + 3, "/?#") : 0;
  // Across origins, forward only transport preferences, never source secrets.
  if (cab && *cab && (!no || no != nd || strncasecmp(urlAtual, url, no))) {
    size_t used = 0;
    seguros[0] = 0;
    for (const char *p = cab; *p;) {
      size_t n = strcspn(p, "\r\n");
      if (!strncasecmp(p, "User-Agent:", 11) || !strncasecmp(p, "Accept:", 7) ||
          !strncasecmp(p, "Accept-Language:", 16)) {
        if (n + 1 < sizeof seguros - used) {
          memcpy(seguros + used, p, n); used += n;
          seguros[used++] = '\n'; seguros[used] = 0;
        }
      }
      p += n; while (*p == '\r' || *p == '\n') p++;
    }
    cab = seguros;
  }
  if (!mkvfix_e_url(url)) {
    snprintf(hostUrl, sizeof hostUrl, "%s", url ? url : "");
    snprintf(hostCab, sizeof hostCab, "%s", cab ? cab : "");
  }
  if (mfEsperarAntes(url, cab)) return;   // mfBombear opens when the probe answers
  hAbrir(nv_media_url(url), cab);
}

__attribute__((visibility("default")))
void nv_tpk_video_evento(int tipo, int a, int b) {
  if (!ativo) return; // evento tardio depois de sair
  if ((tipo == EV_TOCANDO && !tocando) || tipo == EV_PAUSADO ||
      (tipo == EV_BUFFER && bufferando != (a < 100)))
    atomic_store(&vigiaReiniciar, 1);
  switch (tipo) {
    case EV_PRESO: { // -1 = ultimo relogio; GetState nao apaga alvo de seek.
      int vazio = -2;
      if (a >= 0) atomic_store(&playerPreso, a);
      else atomic_compare_exchange_strong(&playerPreso, &vazio, -1);
      break;
    }
    case EV_BUSCOU:
      if (atomic_compare_exchange_strong(&buscaAlvoMs, &a, -1))
        atomic_store(&legSeekChegou, 1);
      break;
    case EV_CONSULTA_LENTA: atomic_store(&consultaLentaEm, SDL_GetTicks() | 1u); break;
    case EV_PRONTO:  durMs = a; pronto = 1; break;
    case EV_TOCANDO: tocando = 1; bufferando = 0; break;
    case EV_PAUSADO: tocando = 0; break;
    case EV_FIM:     terminou = 1; tocando = 0; break;
    // No `falhou` here: video_bombear decides between reconnecting and giving up.
    case EV_ERRO:    atomic_store(&erroDetalhe, (unsigned)a);
                     atomic_store(&temErroDetalhe, 1);
                     reconErroCod = a; reconErroPend = 1; tocando = 0;
                     printf("[video] tpk: player error 0x%08x (%d)\n", (unsigned)a, b); break;
    case EV_TAMANHO: largura = a; altura = b; break;
    case EV_BUFFER:
      bufPct = a < 0 ? 0 : a > 100 ? 100 : a;
      if (a < 100 && !bufferando) { bufferando = 1; bufferDesde = SDL_GetTicks(); }
      else if (a >= 100) bufferando = 0;
      break;
    case EV_BUSCA_FALHOU: atomic_fetch_add(&mfRecusas, 1); atomic_fetch_add(&buscaFalhas, 1u); break;
    case EV_VELOCIDADE:
      vel_log(a, b ? "plataforma ok" : "plataforma recusou");
      if (!b) { velRecusada = 1; velPedida = 100; }
      break;
    default: break;
  }
  if (tipo != EV_BUFFER) { printf("[video] tpk evento %d (%d, %d)\n", tipo, a, b); fflush(stdout); }
}

static void legendaLimpar(int bloquear) {
  if (!travaLeg) return;
  SDL_LockMutex(travaLeg);
  legTexto[0] = 0; legAte = 0; legCuesBloqueados = bloquear;
  SDL_UnlockMutex(travaLeg);
}
// #269: marks the write of track `i` to the player (or -1 = none), for the diagnostic of the first cue / of the 60 s silence.
static void legendaMarcarEnvio(int i) {
  if (!travaLeg) return;
  SDL_LockMutex(travaLeg);
  legEnvAtivo = i >= 0; legEnvEm = SDL_GetTicks();
  legEnvFaixa = i; legCueEnv = 0;
  SDL_UnlockMutex(travaLeg);
  legSemCueMs = 0; legSemCueLogado = 0;
}
static void legendaEnviar(int i) {
  // Discard the cached old cue and callbacks during the host write. The host
  // callback has no track/session identity; late cues after dispatch cannot
  // be identified here and still require the host's track switch to work.
  legendaLimpar(1);
  legendaMarcarEnvio(i);
  if (hEscolher) hEscolher(1, faixaLeg[i].numero);
  legEscrito = i;
  legendaLimpar(0);
}

// #269: write done, video PLAYING for 60 s and no cue from the player: SubtitleUpdated does not deliver this track on this TV. One line per write, with the codec from the MKV header (the player does not expose the subtitle codec: the Tizen.Multimedia SubtitleTrackInfo only has GetCount/GetLanguageCode/Selected). Counts playback time, not clock time: pause and buffering do not count as silence.
static void legendaVigiarSilencio(Uint32 agora) {
  int env, cue, faixa, l = legAtual;
  Uint32 dt = legBombeouEm ? agora - legBombeouEm : 0;
  legBombeouEm = agora;
  if (!travaLeg || legSemCueLogado || l < 0) return;
  SDL_LockMutex(travaLeg);
  env = legEnvAtivo; cue = legCueEnv; faixa = legEnvFaixa;
  SDL_UnlockMutex(travaLeg);
  if (!env || cue || faixa != l) return;
  if (tocando && !bufferando && dt < 1000u) legSemCueMs += dt;
  if (legSemCueMs < LEG_SEM_CUE_MS) return;
  legSemCueLogado = 1;
  printf("[video] tpk: no subtitle cue in %u s (track=%d, lang=%s, codec=%s, mkv probe=%d)\n",
         LEG_SEM_CUE_MS / 1000u, faixa, faixaLeg[l].idioma[0] ? faixaLeg[l].idioma : "-",
         faixaLeg[l].codec[0] ? faixaLeg[l].codec : "unknown", mkvEstado);
  fflush(stdout);
}

int  video_iniciar(void) {
  if (!travaLeg) travaLeg = SDL_CreateMutex();
  // #269: plain text subtitle of the MKV through the overlay (see faixas.c).
  mkvass_aceitar_texto(1);
  mkvass_aceitar_imagem(1);
  return hAbrir != NULL;
}
int  video_iniciar_auto(void) { return hAbrir != NULL; }
int  video_registro_negado(void) { return 0; }

// CDN LINK (cdnlink.h). The player receives the final address on the CDN instead of the addon's link (MediaFusion takes 2-4 s on the first request and the player gives up at ~3 s). urlAtual stays the addon's link: converter, subtitles, MKV probe and the rest read from it. Without hooks (tests) none of this runs.
static CdnlinkGanchos cdnG;
static struct {
  int pend;          // resolvendo num fio: o hAbrir espera (cdnBombear)
  unsigned ger;      // pedido em curso
  Uint32 pediuEm;
  int usado;         // o player desta sessao recebeu o link do CDN
  Uint32 em;         // when this link was resolved (SDL clock)
  int avisouVelho;
  int arquivo, usenet, item, file;
} cdn;
static atomic_uint cdnGer, cdnFeitoGer;
static pthread_mutex_t cdnTrava = PTHREAD_MUTEX_INITIALIZER;
static char cdnFinal[NV_MEDIA_URL_MAX];
static int cdnOk;
typedef struct { char orig[NV_MEDIA_URL_MAX]; char cab[2048]; unsigned ger; int arquivo, usenet, item, file; } CdnPedido;

void video_tpk_cdn_arquivo(const char *url, int usenet, int item, int file) {
  if (!ativo || !url || strcmp(url, urlAtual) || item <= 0 || file < 0) return;
  cdn.arquivo = 1; cdn.usenet = usenet; cdn.item = item; cdn.file = file;
  cdn.usado = 1; cdn.em = SDL_GetTicks();
}

__attribute__((visibility("default")))
void video_tpk_cdn_ganchos(const CdnlinkGanchos *g) {
  if (g) cdnG = *g; else memset(&cdnG, 0, sizeof cdnG);
}

static void *fioCdn(void *arg) {
  CdnPedido *p = arg;
  char fim[sizeof cdnFinal];
  int ok = p->arquivo ? debrid_tb_link(p->usenet, p->item, p->file, fim, sizeof fim) :
                       cdnG.resolver(p->orig, p->cab, CDNLINK_PRAZO_S, fim, sizeof fim, NULL);
  pthread_mutex_lock(&cdnTrava);
  if (atomic_load(&cdnGer) == p->ger) {
    cdnOk = ok;
    if (ok) memcpy(cdnFinal, fim, strlen(fim) + 1); else cdnFinal[0] = 0;
    atomic_store(&cdnFeitoGer, p->ger);
  }
  pthread_mutex_unlock(&cdnTrava);
  free(p);
  return NULL;
}

// Age of the CDN link in use, in ms (0 without a CDN link).
static Uint32 cdnIdade(void) { return cdn.usado ? SDL_GetTicks() - cdn.em : 0; }
// The player's CDN link is already past its validity (cdnlink_validade_ms): every new connection of its (seek, resume) risks the expired link.
static int cdnVelho(void) {
  return cdn.usado && !cv.ativo && !mf.ativo && cdnG.validade_ms && cdnIdade() > cdnG.validade_ms();
}

// Opens urlAtual through the CDN. 1 = took care of the opening (it already opened with the link from the check, or the thread is resolving and cdnBombear opens); 0 = open the addon's link as always.
static int cdnAbrir(void) {
  char fim[sizeof cdnFinal];
  unsigned idade = 0;
  CdnPedido *p;
  pthread_t t;
  cdn.pend = 0; cdn.usado = 0; cdn.avisouVelho = 0;
  atomic_fetch_add(&cdnGer, 1);
  // So filme/episodio (reconPermitida = !canal) e so link http(s) de fora.
  if (!reconPermitida || (!cdn.arquivo &&
      (!cdnG.resolver || !cdnG.origem_ok || !cdnG.origem_ok(urlAtual)))) return 0;
  if (!cdn.arquivo && cdnG.recente && cdnG.recente(urlAtual, cabecalhos, CDNLINK_REUSO_MS, fim, sizeof fim, &idade)) {
    cdn.usado = 1; cdn.em = SDL_GetTicks() - idade;
    printf("[fonte-cdn] the player gets the CDN link the check resolved %u s ago\n", idade / 1000u);
    fflush(stdout);
    abrirHost(fim, cabecalhos);
    return 1;
  }
  p = calloc(1, sizeof *p);
  if (!p) return 0;
  snprintf(p->orig, sizeof p->orig, "%s", urlAtual);
  snprintf(p->cab, sizeof p->cab, "%s", cabecalhos);
  p->ger = atomic_load(&cdnGer);
  p->arquivo = cdn.arquivo; p->usenet = cdn.usenet; p->item = cdn.item; p->file = cdn.file;
  cdn.ger = p->ger; cdn.pend = 1; cdn.pediuEm = SDL_GetTicks();
  if (pthread_create(&t, NULL, fioCdn, p) != 0) { free(p); cdn.pend = 0; return 0; }
  pthread_detach(t);
  // The previous player (seek with an old link, reconnection, another source) does not keep playing while the new link is resolved.
  if (hParar) hParar();
  return 1;
}

// Per frame: the resolution has finished (or passed the deadline) -> opens.
static void cdnBombear(void) {
  char fim[sizeof cdnFinal];
  int ok;
  if (!cdn.pend) return;
  if (atomic_load(&cdnFeitoGer) == cdn.ger) {
    pthread_mutex_lock(&cdnTrava);
    ok = cdnOk;
    memcpy(fim, cdnFinal, sizeof fim);
    pthread_mutex_unlock(&cdnTrava);
    cdn.pend = 0;
    if (!ativo || parado || !hAbrir) return;
    if (ok) {
      cdn.usado = 1; cdn.em = SDL_GetTicks();
      abrirHost(fim, cabecalhos);
    } else abrirHost(urlAtual, cabecalhos);
    return;
  }
  if (SDL_GetTicks() - cdn.pediuEm > (CDNLINK_PRAZO_S + 3) * 1000u) {
    printf("[fonte-cdn] no answer in %d s: the player gets the add-on link\n", CDNLINK_PRAZO_S + 3);
    fflush(stdout);
    cdn.pend = 0;
    atomic_fetch_add(&cdnGer, 1);   // o fio atrasado descarta o que achar
    if (ativo && !parado && hAbrir) abrirHost(urlAtual, cabecalhos);
  }
}

static void abrirSessao(void);
// Reopens the original source at `alvo` with a new CDN link (the old one may have expired). For the app it is a seek: video_pronto stays 1, the position stays at the target and the chosen tracks come back (the same path as the reconnection reload).
static void cdnRenovar(double alvo, const char *porque) {
  printf("[fonte-cdn] CDN link is %u min old (limit %u min): %s at %.1f s reopens with a fresh link\n",
         (unsigned)(cdnIdade() / 60000u), cdnG.validade_ms ? cdnG.validade_ms() / 60000u : 0u, porque, alvo);
  fflush(stdout);
  reconAudio = audioAtual; reconLeg = legAtual; reconFaixasPend = 1;
  reconBuscarMs = alvo > 1.0 ? (int)(alvo * 1000.0) : -1;
  cv.reabrindo = 1; cv.posMantida = alvo; cv.reabriuEm = SDL_GetTicks(); cv.reabTocandoEm = 0;
  abrirSessao();
}

static int emTrailer = 0;   // ver video_tpk_trailer_marcar
static int emCartao = 0;    // ver video_tpk_cartao_marcar
// #471: the card's cover fell into place in this session (plane larger than the panel, or the host refused the ROI). The home's hole follows this.
static volatile int cartaoSemCover = 0;
// Reopens through the local server at `alvo` (mkvfix.h): for the app it is a seek, like the switch of the CDN link: position kept, tracks returned, cover on top.
static void mfLigar(double alvo, const char *porque) {
  printf("[mkvfix] %s at %.1f s: reopening through the local fix\n", porque, alvo);
  fflush(stdout);
  mf.ativo = 1; mf.pend = 0;
  reconAudio = audioAtual; reconLeg = legAtual; reconFaixasPend = 1;
  reconBuscarMs = alvo > 1.0 ? (int)(alvo * 1000.0) : -1;
  cv.reabrindo = 1; cv.posMantida = alvo; cv.reabriuEm = SDL_GetTicks(); cv.reabTocandoEm = 0;
  abrirSessao();
}
// The probe: only film/episode, only the original file (not the converter) and only an http(s) link from outside. Once per source.
static int mfPode(void) {
  return reconPermitida && !cv.ativo && !emTrailer && !mf.sondou && hostUrl[0] &&
         (!strncmp(hostUrl, "http://", 7) || !strncmp(hostUrl, "https://", 8)) &&
         !strstr(hostUrl, "://127.0.0.1") && !strstr(hostUrl, "://localhost");
}
static void mfSondar(void) {
  if (!mfPode()) return;
  mf.sondou = 1;
  if (cdn.arquivo) mkvfix_sondar_arquivo(hostUrl, hostCab, cdn.usenet, cdn.item, cdn.file);
  else mkvfix_sondar(hostUrl, hostCab, strcmp(urlAtual, hostUrl) ? urlAtual : NULL);
}
// File with ASS/SSA in the header already read (the subtitle pre-fetch, no network): the TV must not receive the raw file. The opening waits for the probe (a few hundred ms) and the player is born on the local server; without an answer within MF_ESPERA_MS, it opens the link as always and the early reopening covers it later.
#define MF_ESPERA_MS 4000u
static int mkvTemAss(void) {
  for (int i = 0; i < mkvN; i++)
    if (mkvFx[i].tipo == 17 && (!strcmp(mkvFx[i].codec, "S_TEXT/ASS") || !strcmp(mkvFx[i].codec, "S_TEXT/SSA") ||
                                !strcmp(mkvFx[i].codec, "S_ASS") || !strcmp(mkvFx[i].codec, "S_SSA"))) return 1;
  return 0;
}
static int mfEsperarAntes(const char *url, const char *cab) {
  if (!mfPode() || mf.ativo || mkvfix_e_url(url)) return 0;
  // #648: the Tizen.Multimedia.Player only delivers User-Agent and Cookie on the network (host: "header ignored by the player"). A source whose addon requires another header (Referer, Origin, Authorization; measured: the CDN answers 403/timeout without it) never opens directly: it goes through the mkvfix local server, whose curl sends the headers on every Range.
  int relay = cab && mkvfix_cab_fora_da_tv(cab);
  if (!relay && (mkvEstado != 3 || !mkvTemAss())) return 0;
  mf.sondou = 1; mf.esperando = 1; mf.esperaDesde = SDL_GetTicks();
  snprintf(mfEspUrl, sizeof mfEspUrl, "%s", url ? url : "");
  snprintf(mfEspCab, sizeof mfEspCab, "%s", cab ? cab : "");
  if (cdn.arquivo) mkvfix_sondar_arquivo(hostUrl, hostCab, cdn.usenet, cdn.item, cdn.file);
  else if (relay) mkvfix_sondar_relay(hostUrl, hostCab, strcmp(urlAtual, hostUrl) ? urlAtual : NULL);
  else mkvfix_sondar(hostUrl, hostCab, strcmp(urlAtual, hostUrl) ? urlAtual : NULL);
  printf(relay ? "[mkvfix] a fonte exige cabecalho que o player da TV nao envia: abrindo pelo servidor local\n"
              : "[mkvfix] the file has ASS/SSA subtitles: checking it before the TV opens it\n");
  fflush(stdout);
  // The previous player does not keep playing during the probe (as in cdnAbrir).
  if (hParar) hParar();
  return 1;
}
// The current session plays through the server with the text subtitles hidden from the TV.
static int legOcultas(void) { return mf.ativo && mkvfix_ocultas() > 0; }

static void mfBombear(void) {
  int e;
  if (mf.esperando) {
    char u[256];
    e = mkvfix_estado();
    if (e == MKVFIX_SONDANDO && SDL_GetTicks() - mf.esperaDesde < MF_ESPERA_MS) return;
    mf.esperando = 0;
    if (!ativo || parado || !hAbrir) return;
    if ((mkvfix_ocultas() > 0 || mkvfix_relay()) && mkvfix_url(u, sizeof u)) {
      mf.ativo = 1;
      printf("[mkvfix] the TV opens the file through the local server (%s), %u ms\n",
             mkvfix_relay() ? "addon headers the TV cannot send" : "subtitle tracks hidden",
             (unsigned)(SDL_GetTicks() - mf.esperaDesde));
      fflush(stdout);
      abrirHost(u, "");
    } else {
      printf("[mkvfix] %s: opening the file directly\n",
             e == MKVFIX_SONDANDO ? "no answer from the check in time" : "nothing hidden");
      fflush(stdout);
      abrirHost(mfEspUrl, mfEspCab);
    }
    return;
  }
  if (pronto && !mf.sondou) mfSondar();
  if (!mf.sondou) return;
  e = mkvfix_estado();
  if (e == MKVFIX_SONDANDO) return;
  if (mf.pend) {
    mf.pend = 0;
    if (e == MKVFIX_PRECISA && !mf.ativo && !cv.ativo && ativo && !parado && SDL_GetTicks() - mf.pendEm < 20000u)
      mfLigar(mf.pendAlvo, "seek asked during the check (the TV can't seek this file as served)");
  }
  // Header without a known ASS before opening: the probe run after ready found a subtitle to hide. Reopens early, once, at the current point.
  if (mkvfix_ocultas() > 0 && !mf.ativo && !mf.reabriuLeg && !cv.ativo && ativo && !parado && pronto) {
    mf.reabriuLeg = 1;
    mfLigar(posReal(), "subtitle tracks hidden from the TV player (it hangs on some ASS drawings)");
    return;
  }
  // The TV refused the seek and there is nothing to fix: says so once, instead of nothing.
  if (atomic_load(&mfRecusas) > 0 && !mf.ativo && !mf.avisou && (e == MKVFIX_SEM_INDICE || e == MKVFIX_NORMAL)) {
    mf.avisou = 1;
    printf("[mkvfix] the TV refused a seek and the header has %s\n",
           e == MKVFIX_SEM_INDICE ? "no index to point to (nothing to fix)" : "its index listed (not the hidden-index case)");
    fflush(stdout);
    if (e == MKVFIX_SEM_INDICE) atomic_store(&mfAviso, 1);
  }
}
__attribute__((visibility("default")))
int video_tpk_aviso_busca(void) { return atomic_exchange(&mfAviso, 0); }

// Opens urlAtual on the host. Serves the new source and the reconnection reload.
static void abrirSessao(void) {
  // video_iniciar() is NOT called in the .tpk (only video.c, the LG branch, calls it; here the trailer uses video_iniciar_auto, which does not call it), so the plain text flag stayed at 0 and every S_TEXT/UTF8 track came out of mkvass as "no-go: track is not ASS" and went back to the TV (2.0.1: 13 people, 125 logs, and not a single "is plain text" line). Now it is set on every session, before the app chooses any track.
  mkvass_aceitar_texto(1);
  mkvass_aceitar_imagem(1);   // PGS: o app decodifica e desenha (imgsub)
  atomic_store(&temErroDetalhe, 0);
  vigiaAtiva = 0; buscaAlvoMs = -1;
  atomic_store(&vigiaReiniciar, 1);
  ativo = 1; pronto = falhou = terminou = tocando = 0;
  largura = altura = durMs = 0; bufferando = 1; bufferDesde = SDL_GetTicks(); bufPct = 0;
  // When converting an MKV, the lists are the FILE's (montarListaConvertida) and do not change with the player: a switch, a progressive seek and a reconnection open another player, but the chosen subtitle (the app's overlay) and the menu stay. The new player's faixas_fim only switch the audio (0 subtitles = reread).
  if (!(cv.ativo && mkvN > 0)) {
    nAudio = 0; audioAtual = 0;
    // Through the server with the subtitles hidden: the list is the file's and stays.
    if (!(legOcultas() && mkvN > 0)) { nLeg = 0; legAtual = -1; }
  }
  audioNaoSup = faixasLidas = audioLogado = 0;
  comecou = 0; comecouEm = 0; audioComecou = 0; audioPend = legPend = -1; legReescrever = -1;
  legEscrito = -1; seekNearWrite = 0; legEsperaSeekEm = 0;
  atomic_store(&legSeekChegou, 0);
  if (!travaLeg) travaLeg = SDL_CreateMutex();
  legendaLimpar(1);
  legendaMarcarEnvio(-1);
  if (travaLeg) { SDL_LockMutex(travaLeg); legCueSessao = 0; legAbriuEm = SDL_GetTicks(); SDL_UnlockMutex(travaLeg); }
  emTrailer = emCartao = 0;
  cartaoSemCover = 0;
  planoW = planoH = 0;
  temRoi = 0;
  sessao++;
  velEnviada = 100;   // Player novo no host: nasce em 1x
  if (!hAbrir) { falhou = 1; printf("[video] tpk: host sem player\n"); return; }
  if (cv.ativo) {
    // The player reads from the local server; the addon's headers belong to the source (the server already uses them), not to 127.0.0.1.
    cv.abriuEm = SDL_GetTicks(); cv.tocou = 0;
    // The prebuffer goes as a pseudo header that the host turns into
    // player_set_streaming_buffering_time (never sent).
    { char pre[48] = ""; int ms = dts_tpk_prebuffer_ms();
      if (ms > 0) snprintf(pre, sizeof pre, "X-Nuvio-Prebuffer: %d", ms);
      hAbrir(cv.url, pre); }
  } else {
    char u[256];
    if (mf.ativo && mkvfix_url(u, sizeof u)) abrirHost(u, "");
    else {
      if (mf.ativo) {
        mf.ativo = 0;
        printf("[mkvfix] the local fix is gone: opening the file directly\n");
        fflush(stdout);
      }
      if (!cdnAbrir()) abrirHost(urlAtual, cabecalhos);
    }
  }
  // After hAbrir: the host switches session on it, and a warning from the old session emitted before that must not be left over to kill the new one.
  atomic_store(&playerPreso, -2); atomic_store(&consultaLentaEm, 0);
  return;
}

static void guardarMkv(const MkvFaixa *fx, int n);
static int trilhaParaConverter(int tvLista);
static int trilhaPelaOrdem(void);
static int videoConvertivel(void);

int video_tocar(const char *u) {
  cdn.arquivo = 0;
  parado = 0; resgateAte = 0;
  if (cv.ativo || cv.sondando) dts_tpk_fechar();
  memset(&cv, 0, sizeof cv); cv.buscarMs = -1; naoSupPend = 0;
  // The lists of the previous title do not pass to the converted one (which keeps them in abrirSessao); on the usual path abrirSessao already zeroed them.
  nAudio = nLeg = 0; audioAtual = 0; legAtual = -1;
  snprintf(urlAtual, sizeof urlAtual, "%s", u ? u : "");
  memset(&mf, 0, sizeof mf); atomic_store(&mfRecusas, 0); atomic_store(&mfAviso, 0);
  hostUrl[0] = hostCab[0] = 0;
  mkvfix_parar();
  // player.c supplies !ehCanal(): live must not open side connections to
  // IPTV providers, which can evict the playing session at the next HLS window.
  reconPermitida = reconProxima; reconProxima = 0;
  if (reconPermitida) capmkv_iniciar(urlAtual);
  else capmkv_zerar();
  mkvGeracao++; mkvN = 0; faixasNovas = 0; mkvOlhou = 0; mkvSondarJa = 0; mkvNaoMkv = !reconPermitida;
  // A thread of the previous source still on the network sees the generation changed and discards.
  mkvEstado = urlAtual[0] && reconPermitida ? 1 : 0;
  pausaPedida = 0; reconPausa = -1;
  nv_recon_zerar(&recon);
  reconIniciou = 0; reconErroPend = 0; reconLinhaRede = 0;
  reconAudio = reconLeg = -1; reconFaixasPend = 0; reconBuscarMs = -1;
  // HEADER ALREADY READ (mkvass pre-fetch, no network): an MKV with only DTS/TrueHD already opens converted, without the silent original first.
  // Read whenever the pre-fetch brought the header: ASS subtitles decide the opening through the local server (mfEsperarAntes); the converter, the rest.
  if (urlAtual[0] && reconPermitida && mkvass_cabecalho(urlAtual, NULL, NULL)) {
    unsigned char *cab = NULL; long cabN = 0;
    if (mkvass_cabecalho(urlAtual, &cab, &cabN)) {
      MkvFaixa *fx = calloc(MKV_MAX_FAIXAS, sizeof *fx);
      int n = fx ? mkv_faixas_do_trecho(cab, cabN, fx, MKV_MAX_FAIXAS, NULL, 0, NULL) : 0;
      if (n > 0) {
        printf("[mkv] sonda pelo trecho da pre-busca (%ld bytes, sem rede, antes de abrir): %d faixa(s)\n", cabN, n);
        guardarMkv(fx, n); mkvEstado = 3;
      }
      free(fx); free(cab);
      if (convPossivel()) { int t = mkvEstado == 3 ? trilhaParaConverter(-1) : 0;
        if (t > 0 && convIniciar(t, 0.0, i18n("cabecalho lido antes de abrir: so DTS/TrueHD"))) return 1;
        t = mkvEstado == 3 ? trilhaPelaOrdem() : 0;
        if (t > 0 && convIniciar(t, 0.0, "cabecalho lido antes de abrir: a ordem do audio escolhe uma faixa DTS/TrueHD")) return 1; }
    }
  }
  abrirSessao();
  return 1;
}

void video_definir_reconexao(int sim) { reconProxima = sim ? 1 : 0; }
int  video_recarregar(void) { return 0; }
int  video_reconectando(void) {
  return nv_recon_ativa(&recon) && (recon.pendente || !pronto) ? recon.tentativa : 0;
}

typedef struct { char url[sizeof urlAtual]; unsigned geracao; } PedidoMkv;

static void guardarMkv(const MkvFaixa *fx, int n) {
  int i;
  memcpy(mkvFx, fx, sizeof mkvFx);
  for (i = 0; i < n; i++)
    printf("[mkv] faixa num=%d tipo=%d codec=%s idioma=%s nome=%s forcada=%d canais=%d\n",
           fx[i].numero, fx[i].tipo, fx[i].codec, fx[i].idioma[0] ? fx[i].idioma : "-",
           fx[i].nome[0] ? fx[i].nome : "-", fx[i].forcado, fx[i].canais);
  fflush(stdout);
  mkvN = n;
  faixasNovas = 1;
}

static void *fioMkv(void *arg) {
  PedidoMkv *p = arg;
  MkvFaixa *fx = calloc(MKV_MAX_FAIXAS, sizeof *fx);
  int n;
  // #385: the probe is a reading SIDE-BY-SIDE with the video. A host that has just refused a connection (subtitle pre-fetch, chapters) does not get another one from here.
  rede_lateral(1);
  n = fx ? mkv_faixas(p->url, fx, MKV_MAX_FAIXAS) : 0;
  if (p->geracao == mkvGeracao) {
    printf("[mkv] sonda pela rede: %d faixa(s)\n", n);
    if (n > 0) guardarMkv(fx, n);
    else mkvNaoMkv = 1;
    mkvEstado = 3;
  }
  free(fx); free(p);
  return NULL;
}

// MKV audio codec that the Samsung does not play (DTS in all its variants, TrueHD, MLP). Pure: the Mac test calls it through video_tpk_codec_recusado.
int video_tpk_codec_recusado(const char *codecId) {
  return codecId && (!strncmp(codecId, "A_DTS", 5) || !strncmp(codecId, "A_TRUEHD", 8) ||
                     !strncmp(codecId, "A_MLP", 5));
}

// --- DTS/TrueHD conversion ----------------------------------------------------
// Can conversion happen on this source? Only on Tizen 6+ (NuvioTpk60/65 and NuvioTpk packages) with FFmpeg in the .so (dts_tpk_disponivel), test setting on, source over http(s) and no giving up on this source. MKV decides by the header; MP4 (and whatever is not MKV) by the converter's probe, alongside the original (convSondar).
static int convPossivel(void) {
  if (!reconPermitida || cv.desistiu || emTrailer || !urlAtual[0]) return 0;
  if (strncmp(urlAtual, "http://", 7) && strncmp(urlAtual, "https://", 8)) return 0;
  if (proxyts_e_url(urlAtual) || dts_tpk_e_url(urlAtual)) return 0;
  if (ajustes_dts_tpk_modo() == DTSTPK_DESLIGADO || !videoConvertivel()) return 0;
  return dts_tpk_disponivel();
}

static int faixaRecusada(const MkvFaixa *m) { return m->tipo == 2 && video_tpk_codec_recusado(m->codec); }

// VIDEO THE CONVERTER ACCEPTS: only HEVC and H.264 (dts_remux). VC-1 and MPEG-2 do not play through the converted TS/HLS on the TV: those files stay on the original, as on the master, without a player switch that would only come back. With no video track read (MP4, header not yet read) the converter decides.
static int videoConvertivel(void) {
  for (int i = 0; i < mkvN; i++)
    if (mkvFx[i].tipo == 1)
      return !strcmp(mkvFx[i].codec, "V_MPEGH/ISO/HEVC") || !strcmp(mkvFx[i].codec, "V_MPEG4/ISO/AVC");
  return 1;
}

// The track (TrackNumber) to convert without the person asking, or 0. tvLista: how many audio tracks the TV listed (-1 = not yet known). Only when NONE of the file's tracks plays on the TV: a mixed file keeps what already plays (the menu offers the others). Among the refused ones, the one from the audio order, otherwise the first.
static int trilhaParaConverter(int tvLista) {
  int i, nArq = 0, nRec = 0, prim = 0, pre;
  if (tvLista > 0 || !videoConvertivel()) return 0;
  for (i = 0; i < mkvN; i++) {
    if (mkvFx[i].tipo != 2) continue;
    nArq++;
    if (!faixaRecusada(&mkvFx[i])) continue;
    nRec++;
    if (!prim) prim = mkvFx[i].numero;
  }
  if (!nRec || nRec != nArq) return 0;
  pre = trilhaPelaOrdem();   // the one from the audio order (audioescolha.h), otherwise the first
  return pre ? pre : prim;
}

// THE AUDIO ORDER BY THE HEADER, before the TV lists (opening already converted, without the silent original first): the DTS/TrueHD track that the order chooses, or 0 (the chosen one the TV plays, or no rule decides). The TV plays every track of a codec that is not refused.
static int trilhaPelaOrdem(void) {
  AudioCand c[MKV_MAX_FAIXAS];
  int num[MKV_MAX_FAIXAS], rec[MKV_MAX_FAIXAS];
  int i, n = 0, k, pode = convPossivel();
  if (!videoConvertivel()) return 0;
  memset(c, 0, sizeof c);   // Casa (17/12/2026): fields added to AudioCand start at "not known"
  for (i = 0; i < mkvN && n < MKV_MAX_FAIXAS; i++) {
    if (mkvFx[i].tipo != 2) continue;
    rec[n] = faixaRecusada(&mkvFx[i]); num[n] = mkvFx[i].numero;
    c[n].idioma = mkvFx[i].idioma; c[n].codec = mkvFx[i].codec; c[n].rotulo = mkvFx[i].nome;
    c[n].canais = mkvFx[i].canais;
    c[n].dts = rec[n] || audioesc_dts_truehd(mkvFx[i].codec, "");
    c[n].pode = !rec[n] || pode;
    c[n].numero = 0x40000000 | mkvFx[i].numero;   // same MKV identity as the converted menu
    n++;
  }
  k = audioesc_escolher(c, n, NULL);
  return k >= 0 && rec[k] ? num[k] : 0;
}

static const MkvFaixa *mkvTrack(int numero) {
  for (int i = 0; i < mkvN; i++) if (mkvFx[i].numero == numero) return &mkvFx[i];
  return NULL;
}

// "Dolby Digital 5.1" / "2.0" / "AAC 2.0": what goes out to the TV.
static const char *saidaRotulo(int canais) {
  if (!ajustes_dts_ac3()) return "AAC 2.0";
  return canais == 1 ? "Dolby Digital 1.0" : canais == 2 ? "Dolby Digital 2.0" : "Dolby Digital 5.1";
}

// label + " → " + output, cutting the label (without splitting UTF-8) to fit.
static void rotuloConvertido(char *rot, size_t n, int canais) {
  char suf[40];
  size_t k, max;
  if (strstr(rot, "\xe2\x86\x92")) return;
  snprintf(suf, sizeof suf, " \xe2\x86\x92 %s", saidaRotulo(canais));
  max = n - 1 - strlen(suf);
  k = strlen(rot);
  if (k > max) {
    k = max;
    while (k > 0 && ((unsigned char)rot[k] & 0xC0) == 0x80) k--;
    rot[k] = 0;
  }
  strncat(rot, suf, n - strlen(rot) - 1);
}

// Image subtitle (PGS, VobSub, DVB): the TV player does not list it. The app decodes and draws PGS; VobSub and DVB stay out of the converted list, as in the original.
static int legendaImagemMkv(const MkvFaixa *m) {
  return !strncmp(m->codec, "S_HDMV/", 7) || !strcmp(m->codec, "S_VOBSUB") || !strcmp(m->codec, "S_DVBSUB");
}

// The file's audio and TEXT subtitle tracks, in the TrackEntry order, with their labels (and the codec and the mkvass ordinal, for subtitles) from faixasmkv. Audio: number = -1, none of this is a player track. Subtitle: number = position among the text ones, the way the player numbers the same file in the original: the subtitle remembered for this title (legmem) and the sheet's id (legendasui) match in both modes, and each entry has its own id.
static int listaDoArquivo(VideoFaixa *a, int *na, VideoFaixa *l, int *nl) {
  int i;
  *na = *nl = 0;
  for (i = 0; i < mkvN; i++) {
    VideoFaixa *f = NULL;
    if (mkvFx[i].tipo == 2 && *na < MAX_FAIXAS) f = &a[(*na)++];
    else if (mkvFx[i].tipo == 17 && (!legendaImagemMkv(&mkvFx[i]) || faixasmkv_imagem_overlay(mkvFx[i].codec)) &&
             *nl < MAX_FAIXAS) f = &l[(*nl)++];
    if (!f) continue;
    memset(f, 0, sizeof *f);
    f->numero = mkvFx[i].tipo == 17 ? *nl - 1 : -1;
    f->ordinalMkv = -1; f->stream_index = -1; f->stream_id = mkvFx[i].numero;
    snprintf(f->idioma, sizeof f->idioma, "%s", mkvFx[i].idioma);
  }
  faixasmkv_aplicar(a, *na, l, *nl, mkvFx, mkvN);
  for (i = 0; i < *na; i++) {
    const MkvFaixa *m = mkvTrack(a[i].stream_id);
    if (m && faixaRecusada(m)) rotuloConvertido(a[i].rotulo, sizeof a[i].rotulo, m->canais);
  }
  return *na + *nl;
}

// Converting: the menu shows the whole file (the player's is only the AC3). The chosen subtitle follows the same track of the file (by the mkvass ordinal), whether the previous player list comes or this same function.
static void montarListaConvertida(void) {
  static VideoFaixa a[MAX_FAIXAS], l[MAX_FAIXAS];
  int na, nl, i, sel = 0, ordLeg = legAtual >= 0 && legAtual < nLeg ? faixaLeg[legAtual].ordinalMkv : -1;
  listaDoArquivo(a, &na, l, &nl);
  for (i = 0; i < na; i++) if (a[i].stream_id == cv.track) sel = i;
  memcpy(faixaAudio, a, sizeof faixaAudio); memcpy(faixaLeg, l, sizeof faixaLeg);
  audioAtual = sel; nAudio = na; nLeg = nl;
  if (legAtual >= nLeg) legAtual = -1;
  if (ordLeg >= 0) for (i = 0; i < nl; i++) if (l[i].ordinalMkv == ordLeg) legAtual = i;
  printf("[dts-tpk] menu: %d audio e %d legenda(s) de texto do arquivo; tocando faixa %d (%s)%s\n", na, nl, cv.track,
         na ? faixaAudio[sel].rotulo : "-", legAtual >= 0 ? i18n(", legenda escolhida mantida") : "");
  fflush(stdout);
}

// Subtitles hidden from the TV (mkvfix.h): the TV does not list the text ones, so the subtitle menu is the FILE's, as in the converted one. The numbers follow the original's (legmem and the sheet match); none of this is written to the player (video_escolher_legenda). The chosen one stays, by the mkvass ordinal.
static void legendasDoArquivo(void) {
  static VideoFaixa a[MAX_FAIXAS], l[MAX_FAIXAS];
  int na, nl, i, ordLeg = legAtual >= 0 && legAtual < nLeg ? faixaLeg[legAtual].ordinalMkv : -1;
  listaDoArquivo(a, &na, l, &nl);
  memcpy(faixaLeg, l, sizeof faixaLeg);
  nLeg = nl;
  legAtual = -1;
  if (ordLeg >= 0) for (i = 0; i < nl; i++) if (l[i].ordinalMkv == ordLeg) legAtual = i;
  printf("[mkvfix] subtitle menu: %d subtitle(s) from the file (hidden from the TV, drawn by the app)%s\n",
         nl, legAtual >= 0 ? i18n(", legenda escolhida mantida") : "");
  fflush(stdout);
}

// Original playing: the file's DTS/TrueHD tracks go to the END of the player's list, so the person can choose one (it converts on the spot).
static void acrescentarRecusadas(void) {
  static VideoFaixa a[MAX_FAIXAS], l[MAX_FAIXAS];
  int na, nl, i, n = 0;
  if (cv.recusadas) return;
  cv.recusadas = 1;            // once per player list (and not on every frame)
  if (!convPossivel()) return;
  listaDoArquivo(a, &na, l, &nl);
  for (i = 0; i < na && nAudio < MAX_FAIXAS; i++) {
    const MkvFaixa *m = mkvTrack(a[i].stream_id);
    if (!m || !faixaRecusada(m)) continue;
    faixaAudio[nAudio++] = a[i];
    n++;
  }
  if (n) {
    printf("[dts-tpk] menu: %d faixa(s) DTS/TrueHD do arquivo acrescentadas ao audio da TV (convertem se escolhidas)\n", n);
    fflush(stdout);
  }
}

static const char *nomeModo(int m) { return dts_tpk_modo_nome(m); }

// Position of the track among the file's AUDIO tracks (0, 1, ...): this is how the converter finds it (FFmpeg does not expose the Matroska TrackNumber).
static int ordinalAudio(int numero) {
  int i, k = 0;
  for (i = 0; i < mkvN; i++) {
    if (mkvFx[i].tipo != 2) continue;
    if (mkvFx[i].numero == numero) return k;
    k++;
  }
  return -1;
}

// Opens the converter session (the probe runs on a thread). 0: server/FFmpeg unavailable.
static int convAbrirSessao(int ordinal, int modo, double pos, char *url, size_t n) {
  dts_remux_set_audio_offset_ms(ajustes_audio_offset_ms());
  if (dts_tpk_abrir(urlAtual, cabecalhos, ordinal, !ajustes_dts_ac3(), modo, pos, url, n))
    return 1;
  printf("[dts-tpk] conversao nao comecou (servidor/FFmpeg indisponivel); fica o original\n");
  fflush(stdout);
  cv.desistiu = 1;
  return 0;
}

static int modoProg(int modo) { return modo == DTSTPK_PROG_TS; }

// Another player in the middle of a source that has already played: the app sees a seek until the converted one shows a frame again (convBombear releases it).
static void convReabrir(double alvo, const char *porque) {
  if (!cv.fonteTocou) return;
  cv.reabrindo = 1; cv.posMantida = alvo; cv.reabriuEm = SDL_GetTicks();
  printf("[dts-tpk] reabrindo o convertido em %.1f s (%s): para o app e um seek\n", alvo, porque);
  fflush(stdout);
}

// The player now reads the converted stream `url`, which starts at `pos` of the source.
static void convTrocar(int track, int modo, double pos, const char *url) {
  // An error not yet handled at this instant comes from the player that is leaving (the original that refused the audio, its Prepare that failed): it does not take down the converted one.
  if (reconErroPend) {
    printf("[dts-tpk] player error 0x%x of the original, pending at the switch: dropped\n", (unsigned)reconErroCod);
    fflush(stdout);
    reconErroPend = 0; reconLinhaRede = 0;
  }
  cv.ativo = 1; cv.sondando = 0; cv.track = track; cv.modo = modo; cv.inicio = pos;
  cv.prog = modoProg(modo);
  snprintf(cv.url, sizeof cv.url, "%s", url);
  cv.desloc = 0; cv.deslocOk = !cv.prog; cv.tocou = cv.jaTocou = 0;
  cv.buscarMs = !cv.prog && pos > 1.0 ? (int)(pos * 1000.0) : -1;
  cv.seekPend = 0; cv.voltar = 0;
  cv.posConhecida = pos;
  convReabrir(pos, i18n("troca para o convertido"));
  // The file's list already, before the new player answers: the subtitle chosen on the original (text, drawn by the app's overlay reading the source) stays on the same track, and abrirSessao does not zero it (see there).
  if (mkvN > 0) montarListaConvertida();
  faixasNovas = 1;
  abrirSessao();
}

static int convIniciar(int track, double pos, const char *motivo) {
  char url[256];
  int modo = ajustes_dts_tpk_modo();
  const MkvFaixa *m = mkvTrack(track);
  // Stopped (Back, error card): the track list of the file that stopped reopens nothing; only video_tocar starts another source.
  if (parado) return 0;
  if (!convAbrirSessao(ordinalAudio(track), modo, pos, url, sizeof url)) return 0;
  printf("[dts-tpk] convertendo a faixa %d do MKV (audio %d; %s %d canais%s%s) a partir de %.1f s, modo %s, saida %s; motivo: %s\n",
         track, ordinalAudio(track), m ? m->codec : "?", m ? m->canais : 0, m && m->idioma[0] ? ", " : "", m ? m->idioma : "", pos,
         nomeModo(modo), saidaRotulo(m ? m->canais : 6), motivo);
  fflush(stdout);
  convTrocar(track, modo, pos, url);
  return 1;
}

// HLS needs the complete keyframe index (the playlist comes out of it). An MKV without Cues does not have it: the same audio goes out through the continuous TS, which seeks by time. Once per source; the 404/503 of the playlist that the player has already requested does not count against it.
static void convRefazerProg(void) {
  char url[256];
  double pos = cv.inicio;
  int track = cv.track;
  printf("[dts-tpk] HLS nao serve para esta fonte (%s): refazendo no modo %s a partir de %.1f s\n",
         dts_tpk_erro(), nomeModo(DTSTPK_PROG_TS), pos);
  fflush(stdout);
  dts_tpk_fechar();
  cv.refezProg = 1;
  if (!convAbrirSessao(track > 0 ? ordinalAudio(track) : -1, DTSTPK_PROG_TS, pos, url, sizeof url)) {
    cv.ativo = 0; cv.prog = 0; cv.deslocOk = 1;
    cv.buscarMs = pos > 1.0 ? (int)(pos * 1000.0) : -1;
    abrirSessao();
    return;
  }
  reconErroPend = 0;
  convTrocar(track, DTSTPK_PROG_TS, pos, url);
}

// NO TRACK HEADER (MP4): only the converter itself knows whether there is DTS/TrueHD. Its probe runs ALONGSIDE the original, which keeps playing; the switch only happens when it finds the track (convBombear). If it does not find one, or the TV listed audio: nothing changes and nothing reloads.
// Only MP4 announced as VOD (known duration): a side probe on a live channel would open another connection to the source, and some providers drop the first one.
static int semCabecalho(void) { return fonteMp4 && durMs > 0; }
static int faixasDaTv(void) {
  int i, n = 0;
  for (i = 0; i < nAudio; i++) if (faixaAudio[i].numero >= 0) n++;
  return n;
}
static void convSondar(int modo, const char *motivo) {
  if (parado || cv.ativo || cv.sondando || !convPossivel() || strstr(urlAtual, ".m3u8")) return;
  if (!convAbrirSessao(-1, modo, video_pos(), cv.url, sizeof cv.url)) return;
  cv.sondando = 1; cv.modo = modo;
  printf("[dts-tpk] %s, %s: o conversor procura DTS/TrueHD na fonte (modo %s); o original segue tocando\n",
         semCabecalho() ? "MP4" : "MKV", motivo, nomeModo(modo));
  fflush(stdout);
}

// Failure of the converted one before it plays: goes back to the original, at the same position, and the usual warning ("this TV does not play the audio") appears (rule 4 of the plan).
static void convDesistir(const char *motivo) {
  // Before the first frame the player still has no position: the point where the converted one opened (or the seek requested mid-way) applies.
  double pos = cv.jaTocou ? video_pos() : cv.seekPend ? cv.seekAlvo : cv.inicio;
  printf("[dts-tpk] desisti da conversao: %s; voltando a fonte original (sem som) em %.1f s\n", motivo, pos);
  fflush(stdout);
  dts_tpk_fechar();
  cv.ativo = 0; cv.desistiu = 1; cv.prog = 0; cv.deslocOk = 1;
  cv.buscarMs = pos > 1.0 ? (int)(pos * 1000.0) : -1;
  convReabrir(pos, i18n("volta ao original"));
  abrirSessao();
}

// The person chose a track the TV plays: goes back to the original at the position and, when the tracks arrive, chooses the one with the same label (cv.rotuloVolta).
static void convVoltar(void) {
  double pos = video_pos();
  printf("[dts-tpk] voltando ao audio da TV (%s) em %.1f s\n", cv.rotuloVolta, pos);
  fflush(stdout);
  dts_tpk_fechar();
  cv.ativo = 0; cv.prog = 0; cv.deslocOk = 1; cv.voltar = 1;
  cv.buscarMs = pos > 1.0 ? (int)(pos * 1000.0) : -1;
  convReabrir(pos, i18n("volta ao audio da TV"));
  abrirSessao();
}

// Crosses the file with what the TV listed. Runs on every tick until it decides, and logs once per session when there is a refused codec in the file.
static void avaliarAudioTv(void) {
  int i, nArq = 0, nRec = 0, nTv = 0;
  char lista[128] = "", recusados[48] = "";
  if (audioLogado || !faixasLidas || mkvN <= 0 || cv.ativo) return;
  // Only the PLAYER's tracks count (the DTS/TrueHD the menu adds do not).
  for (i = 0; i < nAudio; i++) if (faixaAudio[i].numero >= 0) nTv++;
  for (i = 0; i < mkvN; i++) {
    const char *nome;
    if (mkvFx[i].tipo != 2) continue;
    nArq++;
    nome = faixasmkv_codec(mkvFx[i].codec);
    if (!nome[0]) nome = mkvFx[i].codec;
    if (strlen(lista) + strlen(nome) + 2 < sizeof lista) {
      if (lista[0]) strcat(lista, ",");
      strcat(lista, nome);
    }
    if (video_tpk_codec_recusado(mkvFx[i].codec)) {
      nRec++;
      if (!strstr(recusados, nome) && strlen(recusados) + strlen(nome) + 2 < sizeof recusados) {
        if (recusados[0]) strcat(recusados, "/");
        strcat(recusados, nome);
      }
    }
  }
  audioLogado = 1;
  if (!nRec) return;
  printf("[audio] TV recusou %s: faixas da TV=%d, no arquivo=%d [%s]%s\n", recusados, nTv, nArq, lista,
         nRec == nArq && nTv == 0 ? " -> sem audio tocavel" : "");
  fflush(stdout);
  if (nRec == nArq && nTv == 0) {
    int t = convPossivel() ? trilhaParaConverter(0) : 0;
    if (t > 0 && convIniciar(t, video_pos(), i18n("a TV nao listou audio e o arquivo so tem DTS/TrueHD"))) return;
    if (!cv.offLogado && ajustes_dts_tpk_modo() == DTSTPK_DESLIGADO) {
      cv.offLogado = 1;
      printf("[dts-tpk] teste Desligado: tocando o original (sem som), como o master\n");
      fflush(stdout);
    }
    audioNaoSup = 1;
  }
}

// App thread. Looks for the header and, when there are new tracks, rewrites the labels. No mutex, as in the rest of this file: the label comes out all at once.
static void sondaMkv(double pos) {
  Uint32 t = SDL_GetTicks();
  if (mkvEstado == 1 && urlAtual[0] && t - mkvOlhou >= 500) {
    unsigned char *cab = NULL; long cabN = 0;
    mkvOlhou = t;
    if (mkvass_cabecalho(urlAtual, NULL, NULL) && mkvass_cabecalho(urlAtual, &cab, &cabN)) {
      MkvFaixa *fx = calloc(MKV_MAX_FAIXAS, sizeof *fx);
      int n = fx ? mkv_faixas_do_trecho(cab, cabN, fx, MKV_MAX_FAIXAS, NULL, 0, NULL) : 0;
      printf("[mkv] sonda pelo trecho da pre-busca (%ld bytes, sem rede): %d faixa(s)\n", cabN, n);
      fflush(stdout);
      if (n > 0) { guardarMkv(fx, n); mkvEstado = 3; }
      free(fx); free(cab);
    }
    // The TV listed no audio (or reported the codec) and the conversion can come in: the header is needed right now, not 5 s of silent video later. The rescue (NotSupportedAudioCodec) does not wait for the original to prepare: it may not even prepare.
    if (mkvEstado == 1 && (pronto || naoSupPend) && !mkvSondarJa && convPossivel() &&
        ((faixasLidas && nAudio == 0) || naoSupPend)) mkvSondarJa = 1;
    // Without the pre-fetch (or Tracks outside the stretch): a Range of its own, with the video running. MP4 has no TrackEntry: the descent is not worth it.
    if (mkvEstado == 1 && (pronto || (naoSupPend && mkvSondarJa)) && (pos >= 5.0 || mkvSondarJa)) {
      PedidoMkv *p = fonteMp4 ? NULL : malloc(sizeof *p);
      pthread_t fio;
      mkvEstado = 3;
      if (p) {
        snprintf(p->url, sizeof p->url, "%s", urlAtual);
        p->geracao = mkvGeracao;
        mkvEstado = 2;
        if (pthread_create(&fio, NULL, fioMkv, p) == 0) pthread_detach(fio);
        else { free(p); mkvEstado = 3; }
      }
    }
  }
  if (cv.ativo) {
    // Converted: the list is the file's, built when the player answers.
    if (faixasNovas && mkvN > 0 && faixasLidas) { faixasNovas = 0; montarListaConvertida(); }
    return;
  }
  if (faixasNovas && mkvN > 0 && (nAudio || nLeg || faixasmkv_tem_imagem(mkvFx, mkvN))) {
    int m;
    faixasNovas = 0;
    m = faixasmkv_aplicar(faixaAudio, nAudio, faixaLeg, nLeg, mkvFx, mkvN);
    // PGS: the player does not list it; it goes at the end of the list, with the file's ordinal.
    nLeg = faixasmkv_acrescentar_imagem(faixaLeg, nLeg, MAX_FAIXAS, mkvFx, mkvN);
    if (legOcultas()) legendasDoArquivo();
    printf("[mkv] %d rotulo(s) de faixa vindos do cabecalho\n", m);
    fflush(stdout);
    // Coming back from the converted one: the track the person chose, by its label.
    if (cv.voltar) {
      int i;
      cv.voltar = 0;
      for (i = 0; i < nAudio; i++)
        if (!strcmp(faixaAudio[i].rotulo, cv.rotuloVolta)) { video_escolher_audio(i); break; }
      acrescentarRecusadas();
    } else {
      acrescentarRecusadas();
      // Labels and languages from the header, and the DTS/TrueHD in the menu: the audio order.
      if (!reconFaixasPend) escolherAudioPreferido();
    }
  } else if (mkvN > 0 && faixasLidas && !cv.recusadas && nAudio > 0) {
    acrescentarRecusadas();
    if (!reconFaixasPend) escolherAudioPreferido();
  }
  avaliarAudioTv();
}

// A deferred choice leaves once playback has really started. AUDIO leaves on the
// first tick, measured to be enough. SUBTITLE waits longer: at 0.00 s the write
// was swallowed even while Playing (the player's bookkeeping said "already on 2"
// while the demuxer kept track 0).
//
// The subtitle window used to count from EV_TOCANDO, which the host emits right
// after Start() with the buffer still filling - `tocando` does not prove a
// decoded frame exists. The 2500 ms expired during buffering and the write landed
// on nothing. Measured over five sessions on the TV, the write took effect only
// when it fell after the first frame (see the commit message for the table); the
// one session where it worked was the one whose buffer was slow.
#define LEG_ACOMODAR_MS 2500u
// The frame is proven by the position passing 0.25 s - the same signal the hole
// of #188 uses (player.c). It is the only "there is a picture" evidence Tizen
// exposes through .NET. Deliberately no ceiling: the one slow-buffer session that
// worked took 4519 ms, so a timeout would fire mid-buffer and restore the bug.
#define LEG_QUADRO_S   0.25
// Progressive: the player's raw clock (video_pos still adds the offset).
static int temQuadro(void) {
  double p = cv.ativo && cv.prog ? (hPos && pronto ? hPos() / 1000.0 : 0) : posReal();
  return pronto && p >= LEG_QUADRO_S;
}
static void escolhasPendentes(void) {
  Uint32 agora = SDL_GetTicks();
  // Audio keeps its own state: it leaves on the first tick and never had this
  // defect, so it must not be made to wait for the frame.
  if (!audioComecou && (tocando || temQuadro())) audioComecou = 1;
  if (audioComecou && audioPend >= 0) {
    int i = audioPend; audioPend = -1;
    printf("[video] tpk: deferred audio dispatched track=%d\n", i);
    fflush(stdout);
    if (hEscolher) hEscolher(0, faixaAudio[i].numero);
  }
  // The subtitle window counts from this, the first frame.
  if (!comecou && temQuadro()) {
    comecou = 1; comecouEm = agora;
    // The position is the frame evidence and this logs it: on a RESUMED episode
    // the seek target can read >= LEG_QUADRO_S before any frame is decoded, and
    // the log would show "first frame" at 2730.12s one tick into the session.
    printf("[video] tpk: first frame at %.2fs\n", video_pos());
    if (cv.ativo && !cv.tocou)
      printf("[dts-tpk] primeiro quadro do convertido %u ms depois de abrir (modo %s, %s)\n",
             (unsigned)(agora - cv.abriuEm), nomeModo(cv.modo),
             !strncmp(cv.url, "http://127.0.0.1:", 17) ? "127.0.0.1" : "IP da rede");
    if (cv.ativo) cv.tocou = cv.jaTocou = 1;
    fflush(stdout);
  }
  if (!comecou) return;
  // Hold writes while a seek is in flight; timeout if the host never confirms.
  if (atomic_load(&buscaAlvoMs) >= 0) {
    if (!legEsperaSeekEm) legEsperaSeekEm = agora ? agora : 1u;
    if (agora - legEsperaSeekEm < LEG_ESPERA_SEEK_MS) return;
    atomic_store(&buscaAlvoMs, -1);
    printf("[video] tpk: seek did not confirm in %u ms; choosing the subtitle anyway\n",
           LEG_ESPERA_SEEK_MS);
    fflush(stdout);
  }
  legEsperaSeekEm = 0;
  // Seek landed: restart the settle clock and repeat an earlier write if it collided.
  if (atomic_exchange(&legSeekChegou, 0)) {
    comecouEm = agora;
    if (seekNearWrite && legAtual >= 0 && legEscrito == legAtual && legPend < 0)
      legReescrever = legAtual;
    seekNearWrite = 0;
  }
  if (legPend >= 0 && agora - comecouEm >= LEG_ACOMODAR_MS) {
    int i = legPend; legPend = -1; legReescrever = -1;
    printf("[video] tpk: settled subtitle dispatched track=%d (frame at %u ms)\n",
           i, (unsigned)(agora - comecouEm));
    fflush(stdout);
    legendaEnviar(i);
    return;
  }
  // Once, and only for the track that is still the current one.
  if (legReescrever >= 0 && agora - comecouEm >= LEG_ACOMODAR_MS) {
    int i = legReescrever; legReescrever = -1;
    if (legAtual >= 0 && i == legAtual) {
      printf("[video] tpk: subtitle track=%d written again after the seek\n", i);
      fflush(stdout);
      legendaEnviar(i);
    }
  }
}

static void recuperarPlayer(int alvoMs) {
  if (reconErroPend) return; // there is already recovery/error on this frame: a single hParar only
  reconAlvoMs = alvoMs >= 0 ? alvoMs : buscaAlvoMs;
  reconPausa = pausaPedida;
  reconErroCod = -2; reconErroPend = 1; reconLinhaRede = 1; reconIniciou = 1;
  tocando = 0; vigiaAtiva = 0;
  if (hParar) hParar(); // host confirma/libera antes de aceitar outra abertura
}

static void vigiarPlayer(double pos) {
  Uint32 agora = SDL_GetTicks(), lentaEm = atomic_load(&consultaLentaEm);
  int lenta = lentaEm && agora - lentaEm < TPK_LENTA_VALE_MS;
  if (atomic_exchange(&vigiaReiniciar, 0)) vigiaAtiva = 0;
  if (!ativo || !reconPermitida || !pronto || ((!tocando || pausaPedida || bufferando) && !lenta) || terminou ||
      falhou || recon.pendente || reconBuscarMs >= 0) { vigiaAtiva = 0; return; }
  if (!vigiaAtiva || pos != progressoPos) {
    if (vigiaAtiva && pos != progressoPos) atomic_store(&consultaLentaEm, 0);
    vigiaAtiva = 1; progressoPos = pos; progressoEm = agora; return;
  }
  if (agora - progressoEm < TPK_PRESO_MS) return;
  printf("[video] tpk preso: relogio %.3fs sem andar ha %u ms; parar e recuperar\n",
         pos, (unsigned)(agora - progressoEm));
  fflush(stdout);
  // The same limited machine as the reconnection: does not create an infinite parallel loop.
  recuperarPlayer(-1);
}

// The converted one in progress: a probe that failed, a prepare that does not come, an error before the first frame, a seek after opening, the progressive offset and the time of each seek. App thread.
static void convBombear(void) {
  Uint32 agora = SDL_GetTicks();
  if (naoSupPend && cv.sondando) { naoSupPend = 0; cv.naoSup = 1; }   // a sonda em curso ja decide
  if (naoSupPend && !cv.ativo && (semCabecalho() || mkvEstado == 3 || mkvEstado == 0)) {
    // NotSupportedAudioCodec (host log, another thread): with the header read, it converts right away; without it, the probe was brought forward in sondaMkv. Without a track header (MP4), the converter's probe decides.
    naoSupPend = 0;
    if (semCabecalho()) {
      cv.naoSup = 1;
      convSondar(ajustes_dts_tpk_modo(), "a TV acusou NotSupportedAudioCodec");
      if (!cv.sondando) audioNaoSup = 1;
    } else {
      int t = convPossivel() ? trilhaParaConverter(0) : 0;
      if (t > 0 && convIniciar(t, video_pos(), "a TV acusou NotSupportedAudioCodec")) return;
      if (t <= 0 && mkvN == 0 && convPossivel()) {
        // The header probe brought no track at all (host paused for side reading, network): the converter reads the file itself and decides.
        cv.naoSup = 1;
        convSondar(ajustes_dts_tpk_modo(), "cabecalho do MKV nao lido; a TV acusou NotSupportedAudioCodec");
        if (cv.sondando) return;
      }
      printf("[dts-tpk] rescue: nothing converted (track to convert %d, header tracks %d, converter %s)\n",
             t, mkvN, t > 0 ? "did not open" : convPossivel() ? "available" : "not possible");
      fflush(stdout);
      audioNaoSup = 1;
    }
  }
  if (!cv.ativo && !cv.sondando && semCabecalho() && pronto && faixasLidas && !faixasDaTv() && convPossivel())
    convSondar(ajustes_dts_tpk_modo(), i18n("a TV nao listou audio"));
  if (cv.sondando) {
    int e = dts_tpk_estado(), nTv = faixasDaTv();
    if (nTv > 0) {
      printf("[dts-tpk] a TV listou %d faixa(s) de audio: sem conversao\n", nTv);
      fflush(stdout);
      dts_tpk_fechar(); cv.sondando = 0; cv.desistiu = 1;
    } else if (e == DTSTPK_FALHOU && dts_tpk_sem_indice() && !cv.refezProg) {
      // Fragmented MP4 without a full index: the probe again, on the continuous TS.
      int modo = DTSTPK_PROG_TS;
      dts_tpk_fechar(); cv.sondando = 0; cv.refezProg = 1;
      convSondar(modo, i18n("sem indice de quadros-chave para o HLS"));
    } else if (e == DTSTPK_FALHOU) {
      printf("[dts-tpk] o conversor nao converte esta fonte (%s): fica o original\n", dts_tpk_erro());
      fflush(stdout);
      dts_tpk_fechar(); cv.sondando = 0; cv.desistiu = 1;
      if (cv.naoSup) audioNaoSup = 1;
    } else if (e == DTSTPK_PRONTO && ((pronto && faixasLidas && (int)(agora - faixasEm) >= 2500) || (cv.naoSup && resgateAte))) {
      // 2.5 s after the list: the host's audio reread (#165) has already come in.
      char url[256];
      double pos = video_pos();
      snprintf(url, sizeof url, "%s", cv.url);
      if (modoProg(cv.modo)) dts_tpk_url_em(pos, url, sizeof url);
      printf("[dts-tpk] convertendo o audio da fonte sem cabecalho MKV (%s) a partir de %.1f s, modo %s, saida %s; motivo: %s\n",
             dts_tpk_caminho(), pos, nomeModo(cv.modo), saidaRotulo(6),
             cv.naoSup ? "a TV acusou NotSupportedAudioCodec" : i18n("a TV nao listou audio"));
      fflush(stdout);
      convTrocar(0, cv.modo, pos, url);
    }
    return;
  }
  if (!cv.ativo) {
    // Back to the original (failure or choice): the seek to where it was.
    if (cv.buscarMs >= 0 && pronto && tocando) {
      if (hBuscar) hBuscar(cv.buscarMs);
      cv.buscarMs = -1;
    }
    return;
  }
  if (!cv.jaTocou) {
    if (dts_tpk_estado() == DTSTPK_FALHOU && dts_tpk_sem_indice() && !cv.prog && !cv.refezProg) { convRefazerProg(); return; }
    if (dts_tpk_estado() == DTSTPK_FALHOU) { char m[200]; snprintf(m, sizeof m, i18n("a fonte nao abriu no conversor (%s)"), dts_tpk_erro()); convDesistir(m); return; }
    if (reconErroPend) {
      char m[64];
      snprintf(m, sizeof m, i18n("o player recusou o fluxo convertido (erro 0x%08x)"), (unsigned)reconErroCod);
      reconErroPend = 0;
      convDesistir(m);
      return;
    }
    // With a signal: `agora` is read at the top, and a converted one opened on this same frame (probe, NotSupportedAudioCodec) has abriuEm AFTER it; without the signal the count gave 4 billion and gave up on the spot (S95C, 16/10: "did not prepare in 45 s" with 0 requests to the server).
    if (!pronto && (int)(agora - cv.abriuEm) > 45000) { convDesistir(i18n("o player nao preparou em 45 s")); return; }
  }
  // Switch in the middle of the film (HLS): the player opened from zero, and the seek goes after the Start, as in the reconnection reload.
  if (cv.buscarMs >= 0 && pronto && tocando) {
    if (hBuscar) hBuscar(cv.buscarMs);
    printf("[dts-tpk] seek para %.1f s depois de abrir o convertido\n", cv.buscarMs / 1000.0);
    fflush(stdout);
    cv.seekPend = 1; cv.seekAlvo = cv.buscarMs / 1000.0; cv.seekEm = agora;
    cv.buscarMs = -1;
  }
  // Progressive: does the player count from the start of the stream or of the source? It decides once per opening, with the keyframe where the stream starts (the server knows).
  if (cv.prog && !cv.deslocOk && pronto && hPos) {
    double raw = hPos() / 1000.0, base = dts_tpk_inicio_stream();
    if (raw >= 0.3 && base >= 0) {
      const char *como;
      if (fabs(raw - base) < 3.0) { cv.desloc = 0; como = i18n("absoluta (tempo da fonte)"); }
      else if (fabs(raw - (base + 10.0)) < 3.0) { cv.desloc = -10.0; como = i18n("absoluta com os +10 s do fluxo"); }
      else if (raw < 3.0) { cv.desloc = base; como = i18n("relativa ao comeco do fluxo"); }
      else { cv.desloc = base - raw; como = "desconhecida (ajustada pelo quadro-chave)"; }
      cv.deslocOk = 1;
      printf("[dts-tpk] progressivo: o player informou %.2f s com o fluxo comecando em %.3f s: posicao %s, desloc %+.2f s\n",
             raw, base, como, cv.desloc);
      fflush(stdout);
    }
  }
  if (cv.seekPend && pronto && tocando && cv.deslocOk) {
    // The player returns the target right after the seek, before it has a frame: it only counts when the position MOVES from the first value near the target.
    static Uint32 baseEm; static double base = -1;
    double p = posReal();
    if (baseEm != cv.seekEm) { baseEm = cv.seekEm; base = -1; }
    if (base < 0 && fabs(p - cv.seekAlvo) < 2.5 && p >= cv.seekAlvo - 0.5) base = p;
    if (base >= 0 && p >= base + 0.3) {
      printf("[dts-tpk] seek para %.1f s: tocando de novo em %u ms (posicao %.2f s, modo %s)\n", cv.seekAlvo,
             (unsigned)(agora - cv.seekEm), p, nomeModo(cv.modo));
      fflush(stdout);
      cv.seekPend = 0;
    } else if ((int)(agora - cv.seekEm) > 30000) {
      printf("[dts-tpk] seek para %.1f s: posicao %.2f s depois de 30 s\n", cv.seekAlvo, p);
      fflush(stdout);
      cv.seekPend = 0;
    }
  }
}

// Releases the "reabrindo" when the new player shows a frame near the target (or runs 10 s at another point: a keyframe far away, a seek that fell to the side). Failure, exit or 60 s without a player: the app goes back to seeing the real state.
static void reabrindoVigiar(void) {
  Uint32 agora = SDL_GetTicks();
  double p;
  if (!cv.reabrindo) return;
  if (!ativo || falhou || agora - cv.reabriuEm > 60000u) {
    if (ativo && !falhou) { printf("[dts-tpk] reabrindo: sem quadro em 60 s, o app ve o estado real\n"); fflush(stdout); }
    cv.reabrindo = 0; return;
  }
  if (!pronto || !tocando || cv.buscarMs >= 0 || reconBuscarMs >= 0 || recon.pendente ||
      (cv.ativo && cv.prog && !cv.deslocOk)) { cv.reabTocandoEm = 0; return; }
  if (!cv.reabTocandoEm) cv.reabTocandoEm = agora ? agora : 1u;   // "| 1" passava agora (par) e virava 4 G ms
  p = posReal();
  // With a signal: on the frame where it was marked, `agora | 1` can go past agora by 1 ms, and the count without a signal gave 4 billion (released at position 0).
  if (p < 0.3 && (int)(agora - cv.reabTocandoEm) < 10000) return;
  if (fabs(p - cv.posMantida) > 20.0 && (int)(agora - cv.reabTocandoEm) < 10000) return;
  printf("%s reaberto em %u ms: posicao %.2f s (alvo %.1f s)\n", cv.ativo ? "[dts-tpk]" : "[fonte-cdn]",
         (unsigned)(agora - cv.reabriuEm), p, cv.posMantida);
  fflush(stdout);
  cv.reabrindo = 0;
}

void video_bombear(void) {
  // EOS wins over late polling errors and pending network retries.
  if (terminou) {
    nv_recon_zerar(&recon);
    reconErroPend = 0; reconBuscarMs = reconPausa = -1;
    atomic_store(&playerPreso, -2);
    return;
  }
  cdnBombear();
  mfBombear();
  convBombear();
  reabrindoVigiar();
  escolhasPendentes();
  legendaVigiarSilencio(SDL_GetTicks());
  // SetPlaybackRate requires Ready/Playing/Paused: only with the prepare done.
  if (!velRecusada && pronto && hEscolher && velEnviada != velPedida) {
    velEnviada = velPedida;
    hEscolher(3, velEnviada);
  }
  double pos = video_pos();
  int preso = atomic_exchange(&playerPreso, -2);
  // Live (without reconnection) the refused key is only ignored, as before #412.
  if (preso >= -1 && ativo && reconPermitida && !recon.pendente && !falhou) recuperarPlayer(preso);
  vigiarPlayer(pos);
  sondaMkv(pos);
  if (pronto && pos > 0.5) reconIniciou = 1;
  if (pronto && !cv.reabrindo && posReal() > 0.5) cv.fonteTocou = 1;
  if (cv.ativo && pronto && !cv.reabrindo && (cv.deslocOk || !cv.prog) && posReal() > 0.5) cv.posConhecida = posReal();
  if (pronto && reconBuscarMs < 0) nv_recon_progresso(&recon, pos);
  // The seek of the reload goes out with the player already playing: the host starts right after the prepare, and a seek in the middle of that competes with it.
  if (reconBuscarMs >= 0 && pronto && tocando) {
    int ms = reconBuscarMs;
    reconBuscarMs = -1;
    if (cv.ativo && cv.prog) {
      // Progressive: the pending seek reopens the stream at the target (?t=); the TS has no raw seek. Without the server URL, it stays at the current point.
      double alvo = ms / 1000.0;
      if (dts_tpk_url_em(alvo, cv.url, sizeof cv.url)) {
        cv.seekPend = 1; cv.seekAlvo = alvo; cv.seekEm = SDL_GetTicks(); cv.deslocOk = 0;
        convReabrir(alvo, "seek pendente");
        abrirSessao();
      }
    } else {
      if (hBuscar) hBuscar(ms);
      if (cv.ativo) { cv.seekPend = 1; cv.seekAlvo = ms / 1000.0; cv.seekEm = SDL_GetTicks(); }
    }
    vigiaAtiva = 0;
    printf("[video] reconexao: retomado em %ds\n", ms / 1000);
    fflush(stdout);
  }
  if (reconPausa >= 0 && pronto && tocando && reconBuscarMs < 0 && !reconErroPend && !recon.pendente) {
    if (hPausar) hPausar(reconPausa);
    reconPausa = -1;
  }
  if (resgateAte) {
    if (cv.ativo || parado || !ativo) resgateAte = 0;   // o conversor assumiu (ou saiu)
    else if (!cv.sondando && (!naoSupPend || (int)(SDL_GetTicks() - resgateAte) >= 0)) {
      // convBombear has already decided and did not convert (no track to convert, converter refused), or the header did not arrive in time: failed. The converter's probe (MP4) in progress decides first.
      resgateAte = 0;
      printf("[dts-tpk] the converter did not take over: the source failed (TV refused the audio; header %s, %d track(s), %s)\n",
             mkvEstado == 3 ? "read" : mkvEstado == 2 ? "still reading" : "not read", mkvN,
             naoSupPend ? "timed out waiting" : "nothing to convert");
      fflush(stdout);
      falhou = 1;
    }
  }
  if (!falhou && !parado && (!pronto || reconBuscarMs >= 0 || (!pausaPedida && bufferando)) &&
      nv_recon_expirou(&recon, SDL_GetTicks())) {
    reconErroCod = NV_RECON_TPK_CONNECTION_FAILED; reconErroPend = 1;
  }
  if (reconErroPend && !cv.ativo && !parado) {
    Uint32 agora = SDL_GetTicks();
    if (resgateAte) {
      printf("[dts-tpk] player error 0x%x while the converter takes over: ignored\n", (unsigned)reconErroCod);
      fflush(stdout);
      reconErroPend = 0; reconLinhaRede = 0;
    } else if ((unsigned)reconErroCod == TPK_ERRO_AUDIO && !reconIniciou && convPossivel()) {
      printf("[dts-tpk] the TV refused the audio codec: the converter takes over (not a failed source; %u s to start)\n",
             RESGATE_MS / 1000u);
      fflush(stdout);
      resgateAte = (agora + RESGATE_MS) | 1u;
      naoSupPend = 1;
      reconErroPend = 0; reconLinhaRede = 0;
    }
  }
  if (reconErroPend) {
    int antes = recon.tentativa;
    int rede = nv_recon_rede_tpk(reconErroCod, NULL) || reconLinhaRede;
    // CDN link and the source has already played: any error may be the expired link. The reconnection opens again through the addon's link, which gives a new CDN link.
    if (!rede && cdn.usado && !cv.ativo && reconIniciou && !recon.tentativa) {
      rede = 1;
      printf("[fonte-cdn] player error 0x%x after playing with a CDN link (%u min old): reconnecting with a fresh link\n",
             (unsigned)reconErroCod, (unsigned)(cdnIdade() / 60000u));
      fflush(stdout);
    }
    reconErroPend = 0; reconLinhaRede = 0;
    int alvoMs = reconAlvoMs;
    reconAlvoMs = -1;
    if (reconPermitida && urlAtual[0] && (reconIniciou || recon.tentativa) &&
        nv_recon_erro(&recon, rede, SDL_GetTicks(), alvoMs >= 0 ? alvoMs / 1000.0 : pos)) {
      if (alvoMs >= 0) recon.alvo = alvoMs / 1000.0;
      if (!antes) { reconAudio = audioAtual; reconLeg = legAtual; }
      if (recon.tentativa != antes) {
        printf("[video] conexao caiu (0x%x): tentativa %d/%d, espera %u ms\n",
               (unsigned)reconErroCod, recon.tentativa, NV_RECON_MAX,
               nv_recon_espera_ms(recon.tentativa));
        fflush(stdout);
      }
      bufferando = 0;
    } else {
      if (recon.esgotou) { printf("[video] reconexao: desistiu depois de %d tentativas\n", NV_RECON_MAX); fflush(stdout); }
      falhou = 1;
    }
  }
  if (nv_recon_vencida(&recon, SDL_GetTicks())) {
    printf("[video] reconectando: alvo %.0fs, tentativa %d\n", recon.alvo, recon.tentativa);
    fflush(stdout);
    reconFaixasPend = 1;
    reconBuscarMs = recon.alvo > 1.0 ? (int)(recon.alvo * 1000.0) : -1;
    if (cv.ativo) {
      double alvo = recon.alvo > 1.0 ? recon.alvo : cv.posConhecida;
      convReabrir(alvo, "reconexao");
      // Progressive: the stream restarts at the target (?t=); never a raw seek on it.
      if (cv.prog) {
        reconBuscarMs = -1; cv.deslocOk = 0;
        if (dts_tpk_url_em(alvo, cv.url, sizeof cv.url)) {
          cv.seekPend = 1; cv.seekAlvo = alvo; cv.seekEm = SDL_GetTicks();
        } else {
          printf("[dts-tpk] reconexao: o servidor nao deu o fluxo em %.1f s; reabrindo o fluxo atual\n", alvo);
          fflush(stdout);
        }
      }
    }
    abrirSessao();
  }
}
void video_parar(void) {
  largura = altura = 0; // Stopped stream metadata must not shape the next live open.
  parado = 1; resgateAte = 0;
  cdn.pend = 0; cdn.usado = 0; cdn.arquivo = 0;
  atomic_fetch_add(&cdnGer, 1);
  if (cv.ativo || cv.sondando) dts_tpk_fechar();
  memset(&cv, 0, sizeof cv); cv.buscarMs = -1; naoSupPend = 0;
  emTrailer = emCartao = 0;
  cartaoSemCover = 0;
  planoW = planoH = 0;
  temRoi = 0;
  memset(&mf, 0, sizeof mf);
  mkvfix_parar();
  capmkv_zerar();   // a chapter thread in flight does not feed the next title
  audioPend = legPend = -1; comecou = 0; comecouEm = 0; audioComecou = 0; legReescrever = -1;
  legEscrito = -1; seekNearWrite = 0; legEsperaSeekEm = 0;
  atomic_store(&legSeekChegou, 0);
  legendaLimpar(1);
  nv_recon_zerar(&recon);
  reconErroPend = 0; reconFaixasPend = 0; reconBuscarMs = -1; reconPausa = -1;
  reconAlvoMs = buscaAlvoMs = -1;
  atomic_store(&playerPreso, -2); // a warning from before exit does not reopen the video
  if (ativo && hParar) hParar();
  ativo = pronto = tocando = 0;
}
void video_pausar(int p) {
  int estavaPausado = pausaPedida;
  pausaPedida = p != 0; vigiaAtiva = 0;
  // Resuming with an expired CDN link: opens again at the position with a new link (the player opens playing). The long pause is the classic case of the link that dies.
  if (!p && estavaPausado && pronto && cdnVelho()) { cdnRenovar(posReal(), "resume"); return; }
  if (nv_recon_ativa(&recon) && (recon.pendente || reconErroPend || !pronto || reconBuscarMs >= 0)) reconPausa = pausaPedida; else if (hPausar) hPausar(p); }
int video_pausa_confirmada(void) { return 0; } // host nao fornece ack por sessao
void video_volume(int pct) { if (hVolume) hVolume(pct); }
void video_buscar(double s) {
  if (nv_recon_ativa(&recon)) {
    recon.alvo = s;
    if (recon.pendente || reconErroPend || !pronto || reconBuscarMs >= 0) { reconBuscarMs = (int)(s * 1000.0); return; }
  }
  progressoEm = SDL_GetTicks(); progressoPos = video_pos(); vigiaAtiva = 1;
  buscaAlvoMs = (int)(s * 1000.0);
  legEsperaSeekEm = 0;
  if (legEscrito >= 0 && travaLeg) {
    Uint32 envEm;
    SDL_LockMutex(travaLeg);
    envEm = legEnvEm;
    SDL_UnlockMutex(travaLeg);
    if (SDL_GetTicks() - envEm < LEG_ACOMODAR_MS * 2) seekNearWrite = 1;
  }
  if (cv.ativo) { cv.seekPend = 1; cv.seekAlvo = s; cv.seekEm = SDL_GetTicks(); }
  if (cv.ativo && cv.prog) {
    // Progressive: the stream restarts at the keyframe before `s` (?t=).
    if (dts_tpk_url_em(s, cv.url, sizeof cv.url)) {
      printf("[dts-tpk] seek progressivo para %.1f s: fluxo novo\n", s);
      fflush(stdout);
      cv.deslocOk = 0;
      convReabrir(s, "seek");
      abrirSessao();
    } else {
      // Never a raw seek on the progressive stream (the player cannot seek on it).
      printf("[dts-tpk] seek progressivo para %.1f s: o servidor nao deu o fluxo novo; fica onde esta\n", s);
      fflush(stdout);
      cv.seekPend = 0;
    }
    terminou = 0;
    return;
  }
  // Seek with the expired CDN link: the seek would open a new connection with it.
  if (pronto && cdnVelho()) { cdnRenovar(s, "seek"); terminou = 0; return; }
  // MKV with the index only in the second SeekHead (mkvfix.h): the TV would refuse it.
  if (!cv.ativo && !mf.ativo && pronto) {
    if (!mf.sondou) mfSondar();
    if (mf.sondou) {
      int e = mkvfix_estado();
      if (e == MKVFIX_PRECISA) { mfLigar(s, "seek (the TV can't seek this file as served)"); terminou = 0; return; }
      if (e == MKVFIX_SONDANDO) { mf.pend = 1; mf.pendAlvo = s; mf.pendEm = SDL_GetTicks(); }
    }
  }
  if (hBuscar) hBuscar((int)(s * 1000.0));
  terminou = 0;
}
void video_janela(int x, int y, int w, int h) {
  planoX=x; planoY=y; planoW=w; planoH=h;
  temRoi = 0;   // reposicionar invalida o recorte do destino anterior
  if (hJanela) hJanela(x, y, w, h);
}

// SOURCE CROP EMULATED BY THE DESTINATION RECTANGLE (ROI).
//
// webOS crops by the SOURCE: the ACB accepts (sx,sy,sw,sh) of the decoded frame plus a destination, and the player's aspect modes come out of that. The Tizen.Multimedia.Player (tizen-tpk/Video.cs) has NO source rectangle: only DisplaySettings.SetRoi, which is the DESTINATION on the screen. The first version of this discarded the source and applied only the destination, and the result was that EVERY aspect mode drew the same rectangle: on the TV the crop/zoom button changed nothing, in any mode (#178).
//
// The calculation that replaces it: drawing the crop (sx,sy,sw,sh) inside (dx,dy,dw,dh) is the SAME as drawing the WHOLE frame in a larger rectangle, shifted so the wanted piece falls over the destination.
//
//   escalaX = dw/sw            (how much the source is enlarged horizontally)
//   escalaY = dh/sh            (ditto, vertically)
//   W = qw * escalaX           (the whole frame at this scale)
//   H = qh * escalaY
//   X = dx - sx * escalaX      (moves the origin back so the crop falls on dx)
//   Y = dy - sy * escalaY
//
// What is left outside the screen is what the crop would discard. The resulting ROI can be LARGER than the screen and have a NEGATIVE origin: Video.cs.Janela lets that rectangle through raw to SetRoi (it only falls back to LetterBox on the full frame without zoom).
//
// ROI OUTSIDE THE SCREEN NO LONGER GOES OUT (#188, #195). Since this zoom (1.6.x), every highlight trailer sends an ROI like that (the default trailer zoom is 1.34) and the S90C/S90D/QN90D (Tizen 9) show the Samsung home screen in place of the video, with the sound playing. The app's background showing through where the hole has no video was already seen on the S90D (#185). NOT PROVEN that the firmware clears the plane with an ROI outside the panel, but it is what webOS does (player.c, aplicarAspecto: "rectangle outside the panel is not a crop, it is an invalid rectangle: the plane clears") and the zoom was never seen working on a Samsung. So the default goes back to what it was before the zoom: video_recorte_fonte() = 0 (the player stays in the modes without crop, the trailer without zoom) and, if anyone calls this anyway, an ROI that leaves the screen becomes the raw destination.
// NV_TPK_ZOOM_ROI=1 turns the zoom back on, only for canary.
#ifndef NV_TPK_ZOOM_ROI
#define NV_TPK_ZOOM_ROI 0
#endif
// #203: on the 4/5 (NV_TPK40) the PLAYER's aspect button had no effect: without a crop the cycle only offers "Original". The 4/5 host applies the destination by moving the video window (Video.cs JanelaTizen45), which is not the ROI that cleared the plane on Tizen 9, so the player releases the crop modes there. The trailer stays without zoom (video_recorte_fonte_trailer) unless the setting is on.
#ifdef NV_TPK40
#define NV_TPK_PLAYER_RECORTE 1
#else
#define NV_TPK_PLAYER_RECORTE 0
#endif
// RUN-TIME flag (#241, #290): Ajustes > Trailers > "Zoom no trailer e no player (experimental)" lets each owner test it on their own TV. It starts at the build default above.
static int zoomRoi = 0;
// 1 only while what plays is a TRAILER (trailer.c marks it after video_tocar); reset on every opening and in video_parar. Informational only since #290: with the setting on, the player also gets an ROI outside the screen.
void video_tpk_trailer_marcar(int sim) { emTrailer = sim ? 1 : 0; }
// #471: the current destination is the hole of the home card (trailer.c, trailer_no_cartao).
void video_tpk_cartao_marcar(int sim) { emCartao = sim ? 1 : 0; }
void video_tpk_zoom_roi_definir(int ligado) {
  ligado = ligado ? 1 : 0;
  if (ligado == zoomRoi) return;
  zoomRoi = ligado;
  printf("[trailer] tpk zoom ROI (trailer + player): %s (setting)\n", ligado ? "on" : "off");
  fflush(stdout);
}
int video_tpk_zoom_roi(void) { return zoomRoi; }
#define TPK_TELA_W 1920   // o host (Program.cs) usa 1920x1080 e o layout tambem
#define TPK_TELA_H 1080
static unsigned roiForaLogado;
static int roiNaTela(int x, int y, int w, int h) {
  return w > 0 && h > 0 && x >= 0 && y >= 0 && x + w <= TPK_TELA_W && y + h <= TPK_TELA_H;
}
// Quadro (largura x altura) inteiro, proporcional, centrado em (x,y,w,h).
static void encaixar(int x, int y, int w, int h, int *fx, int *fy, int *fw, int *fh) {
  int ew = w, eh = h;
  if ((double)w * altura > (double)h * largura) ew = (int)((double)h * largura / altura + 0.5) & ~1;
  else eh = (int)((double)w * altura / largura + 0.5) & ~1;
  *fx = x + (w - ew) / 2; *fy = y + (h - eh) / 2; *fw = ew; *fh = eh;
}
// Tizen version (gpunivel.c reads platform.version); only the major one matters.
static int tizenMaior;
void video_tpk_tizen_definir(const char *v) { tizenMaior = v ? atoi(v) : 0; }
// COVER ON THE CARD (#471): only on Tizen 6.x (the TV in the report, an AU7000 6.0) or with the experimental zoom on. An ROI with a negative origin was never seen on the 4/5 (#426) and clears the plane on Tizen 9 (#188), so the other families stay on the full frame fitted. Visual proof of the cover on this TV is still the owner's.
static int coverCartao(void) { return tizenMaior == 6 || NV_TPK_ZOOM_ROI || zoomRoi; }
// The EFFECTIVE mode: home.c opens the hole and trailer.c waits for the crop through here.
int video_tpk_cartao_cover(void) { return coverCartao() && !cartaoSemCover; }
void video_tpk_cartao_destino(float x, float y, float w, float h, float *ox, float *oy, float *ow, float *oh) {
  float fx=x, fy=y, fw=w, fh=h;
  if (!video_tpk_cartao_cover()) {
    float asp = (largura > 0 && altura > 0) ? (float)largura / (float)altura : 16.0f / 9.0f;
    if (w / h > asp) { fw = h * asp; fx = x + (w - fw) * 0.5f; }
    else             { fh = w / asp; fy = y + (h - fh) * 0.5f; }
    fx = (float)(int)(fx + 0.5f); fy = (float)(int)(fy + 0.5f);
    fw = (float)((int)(fw + 0.5f) & ~1); fh = (float)((int)(fh + 0.5f) & ~1);
  }
  if (ox) *ox=fx; if (oy) *oy=fy; if (ow) *ow=fw; if (oh) *oh=fh;
}
// The hole is the intersection of the final plane with the card: the cover never clears outside it.
void video_tpk_cartao_furo(float x, float y, float w, float h, float *ox, float *oy, float *ow, float *oh) {
  float fx, fy, fw, fh;
  if (emTrailer && emCartao && planoW > 0 && planoH > 0) {
    fx=planoX; fy=planoY; fw=planoW; fh=planoH;
  } else video_tpk_cartao_destino(x,y,w,h,&fx,&fy,&fw,&fh);
  float right = fx + fw < x + w ? fx + fw : x + w;
  float bottom = fy + fh < y + h ? fy + fh : y + h;
  if (fx < x) fx=x; if (fy < y) fy=y;
  fw = right > fx ? right - fx : 0; fh = bottom > fy ? bottom - fy : 0;
  if (ox) *ox=fx; if (oy) *oy=fy; if (ow) *ow=fw; if (oh) *oh=fh;
}
static unsigned cartaoLogado;
static void cartaoModo(const char *modo, const char *porque) {
  if (cartaoLogado == sessao) return;
  cartaoLogado = sessao;
  printf("[trailer] tpk cartao: %s (%s, tizen %d)\n", modo, porque, tizenMaior);
  fflush(stdout);
}
static void cartaoEncaixar(int x, int y, int w, int h, const char *porque) {
  int fx, fy, fw, fh;
  encaixar(x, y, w, h, &fx, &fy, &fw, &fh);
  cartaoModo("letterbox", porque);
  video_janela(fx, fy, fw, fh);
}
void video_janela_fonte(int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
  double qw = largura, qh = altura, ex, ey;
  int X, Y, W, H, lx, ly, lw, lh, cartao;

  // Without the frame dimensions, or without a real crop, the raw destination serves.
  if (qw < 2.0 || qh < 2.0 || sw <= 0 || sh <= 0) { temRoi = 0; video_janela(dx, dy, dw, dh); return; }
  // Card TRAILER: full frame fitted (see video_tpk_cartao_marcar). Hero, detail and full screen follow the usual path, below.
  cartao = emTrailer && emCartao;
  if (cartao && !video_tpk_cartao_cover()) {
    // The home has already fitted the destination with the same rectangle used for the hole. Fitting again loses pixels to rounding and exposes the TV's background.
    cartaoModo("letterbox", cartaoSemCover ? "cover recusado nesta sessao" : "cover sem prova nesta familia");
    video_janela(dx, dy, dw, dh);
    return;
  }
  if (cartao && sx <= 0 && sy <= 0 && sw >= (int)qw && sh >= (int)qh) { cartaoEncaixar(dx, dy, dw, dh, "quadro inteiro"); return; }
  // A crop that covers the whole frame AND the no-zoom case: the same thing.
  if (sx <= 0 && sy <= 0 && sw >= (int)qw && sh >= (int)qh) { temRoi = 0; video_janela(dx, dy, dw, dh); return; }

  ex = (double)dw / (double)sw;
  ey = (double)dh / (double)sh;
  W  = (int)(qw * ex + 0.5);
  H  = (int)(qh * ey + 0.5);
  X  = (int)(dx - sx * ex + 0.5);
  Y  = (int)(dy - sy * ey + 0.5);

  // A plane larger than the panel (portrait on the card) has no possible cover.
  if (cartao && (W > TPK_TELA_W || H > TPK_TELA_H)) { cartaoSemCover = 1; cartaoEncaixar(dx, dy, dw, dh, "cover maior que o painel"); return; }

  printf("[video] tpk recorte %d,%d %dx%d de %.0fx%.0f -> roi %d,%d %dx%d\n",
         sx, sy, sw, sh, qw, qh, X, Y, W, H);
  fflush(stdout);
  if (cartao) cartaoModo("cover", "recorte de fonte");

  // Preserve the exact 2.0.4 fallback rectangle, including its opt-in gate.
  lx = X; ly = Y; lw = W; lh = H;
  if (cartao) encaixar(dx, dy, dw, dh, &lx, &ly, &lw, &lh);   // host sem ROI: encaixe
  else if (!NV_TPK_ZOOM_ROI && !NV_TPK_PLAYER_RECORTE && !zoomRoi && !roiNaTela(X,Y,W,H)) {
    lx = dx; ly = dy; lw = dw; lh = dh;
  }
  planoX=X; planoY=Y; planoW=W; planoH=H;
  // New hosts accept B without a diagnostic/experimental flag for the player.
  // Trailer zoom remains opt-in. Old staged hosts retain the previous gate.
  if (hAspecto && (!emTrailer || cartao || NV_TPK_ZOOM_ROI || zoomRoi || roiNaTela(X,Y,W,H))) {
    ultRoiX=X; ultRoiY=Y; ultRoiW=W; ultRoiH=H; temRoi=1;
    ultLegX=lx; ultLegY=ly; ultLegW=lw; ultLegH=lh;
    hAspecto(X,Y,W,H,lx,ly,lw,lh);
    return;
  }

  // #290: old host / trailer path.
  if (!cartao && !NV_TPK_ZOOM_ROI && !NV_TPK_PLAYER_RECORTE && !zoomRoi && !roiNaTela(X, Y, W, H)) {
    if (roiForaLogado != sessao) {
      roiForaLogado = sessao;
      printf("[video] tpk: roi fora da tela nao vai ao plano, fica o destino %d,%d %dx%d (sem zoom)\n",
             dx, dy, dw, dh);
      fflush(stdout);
    }
    temRoi = 0;
    video_janela(dx, dy, dw, dh);
    return;
  }

  ultRoiX = X; ultRoiY = Y; ultRoiW = W; ultRoiH = H; temRoi = 1;
  ultLegX=lx; ultLegY=ly; ultLegW=lw; ultLegH=lh;
  if (hJanela) hJanela(X, Y, W, H);
}
// #290 ("aspect ratio still doesn't work"): without a crop, the player's cycle only offered modes that fit on the screen, and on a 16:9 they all gave the same rectangle. The same experimental trailer setting (off by default) releases the crop/zoom modes in the player.
int  video_recorte_fonte(void) { return hAspecto != NULL || NV_TPK_ZOOM_ROI || NV_TPK_PLAYER_RECORTE || zoomRoi; }
int  video_recorte_fonte_trailer(void) { return NV_TPK_ZOOM_ROI || zoomRoi; }
// The host pins the plane in more than one place after the prepare; an ROI requested early can be swallowed. trailer.c/player.c repeat the request in the first seconds from here: resends the last ROI computed, without recalculating.
void video_recorte_reaplicar(void) {
  if (!temRoi) return;
  if (hAspecto) hAspecto(ultRoiX,ultRoiY,ultRoiW,ultRoiH,ultLegX,ultLegY,ultLegW,ultLegH);
  else if (hJanela) hJanela(ultRoiX,ultRoiY,ultRoiW,ultRoiH);
}
const char *video_url_atual(void) { return urlAtual; }
static double posReal(void) {
  if (cv.ativo && cv.prog) {
    // Until the offset is known, the start of the stream (or the seek target, or the last known position: 0 here became "reconnecting: target 0s").
    if (!cv.deslocOk) {
      double b = dts_tpk_inicio_stream();
      return b >= 0 ? b : cv.seekPend ? cv.seekAlvo : cv.posConhecida;
    }
    return (hPos && pronto) ? hPos() / 1000.0 + cv.desloc : cv.posConhecida;
  }
  return (hPos && pronto) ? hPos() / 1000.0 : 0;
}
// SEEK IN FLIGHT (player.c, owner 20/10): the host's position cache (posMs)
// only moves when SetPlayPositionAsync finishes, so until then video_pos() is
// the OLD position. The player keeps its target while this says 1.
int video_busca_em_voo(void) {
  return atomic_load(&buscaAlvoMs) >= 0 || reconBuscarMs >= 0 || cv.reabrindo ||
         (cv.ativo && cv.seekPend) || mf.pend;
}
unsigned video_busca_falhas(void) { return atomic_load(&buscaFalhas); }
double video_pos(void) {
  if (terminou && video_duracao() > 0) return video_duracao();
  return cv.reabrindo ? cv.posMantida : posReal();
}
double video_duracao(void) {
  // Progressive: the player sees an endless stream; the duration is the source's.
  if (cv.ativo && cv.prog) return dts_tpk_duracao();
  return durMs / 1000.0;
}
// MKV chapters read by a side thread (capmkv.c, 203-capitulos).
double video_creditos(void) { return capmkv_creditos(video_duracao()); }
double video_buffer_fim(void) { return 0; }
// SAMSUNG (.tpk): the host only passes on the buffering PERCENTAGE (event 7); no bytes, seconds, connections or frames. The host is that of the requested link.
void video_estatisticas(VideoStats *s) {
  video_stats_vazio(s);
  if (urlAtual[0]) s->bufferPct = bufPct;
  vazao_host_publico(urlAtual, s->host, sizeof s->host);
}
unsigned video_bufferando_ms(void) {
  unsigned ms;
  // Waiting to reconnect: the watchdog (app.c) does not switch source.
  if (nv_recon_ativa(&recon)) return 0;
  ms = bufferando ? SDL_GetTicks() - bufferDesde : 0;
  // Reopening the converted one (seek in the TS, switch): the buffer ring appears (>= 600 ms), but never the 30 s after which app.c switches source; the 60 s ceiling of the reopening (reabrindoVigiar) gives the app back the real state.
  if (cv.reabrindo && ms > 25000u) ms = 25000u;
  return ms;
}
void video_definir_dv(int dv) { (void)dv; }
void video_definir_cabecalhos(const char *c) { snprintf(cabecalhos, sizeof cabecalhos, "%s", c ? c : ""); }
const char *video_cabecalhos(void) { return cabecalhos; }
void video_definir_mp4(int m) { fonteMp4 = m != 0; }
int  video_tocando(void) { return tocando; }
int  video_pronto(void) { return pronto || cv.reabrindo; }
int  video_ativo(void) { return ativo; }
int  video_falhou(void) { return falhou; }
int  video_audio_nao_suportado(void) { return cv.ativo ? 0 : audioNaoSup; }
// video.c (video_fonte_tocou): reloading a source that has already played is not a source that does not open. Only when converting, so that "Desligado" stays like the master.
int video_tpk_fonte_tocou(void) { return cv.ativo && cv.fonteTocou; }
// player.c: the source error card for the converted one (otherwise it keeps playing behind the card and the home screen).
int video_tpk_convertendo(void) { return cv.ativo || cv.sondando; }
// player.c: the converted one's new player has not yet shown a frame on a source that was already playing (seek in the TS, reconnection, switch): the screen covers the black with a cover. Until the player is at the target, not just on the first frame: in HLS the new player plays a moment of seg0 (the start of the film) before the seek lands.
int video_tpk_capa(void) { return cv.reabrindo; }
// video.c (video_dts_estado): the DTS badge/warning while this file converts. TrueHD has no DTS badge: 0.
int video_tpk_dts_estado(void) {
  const VideoFaixa *f = audioAtual >= 0 && audioAtual < nAudio ? &faixaAudio[audioAtual] : NULL;
  if (!cv.ativo) return 0;
  // No MKV header (MP4): the list is the player's (only the AC3); the converter knows.
  if (!cv.track) return strncmp(dts_tpk_caminho(), "DTS", 3) ? 0 : cv.tocou ? VIDEO_DTS_CONVERTIDO : VIDEO_DTS_PREPARANDO;
  if (!f || !video_faixa_dts(f)) return 0;
  return cv.tocou ? VIDEO_DTS_CONVERTIDO : VIDEO_DTS_PREPARANDO;
}
int  video_seek_desistiu(void) { return 0; }
int  video_terminou(void) { return terminou; }
int  video_conflito_recurso(void) { return conflito; }

// ANOTHER APP WITH THE TV'S VIDEO (#178, rawldon AU7000 and 2 more TVs in the records 10257-10419). The host reports the interruption only as EV_PAUSADO; here that only zeroed `tocando`, `pronto` stayed 1 and the trailer kept "playing" with the hole open, and what showed in the hole was the YouTube video, the plane's owner. The reason only arrives through the host's log line (Video.cs: "interrompido: " + Reason); the mute clip at start-up logs "prime interrompido ..." and is deliberately left out. Conflict = the source failed: the trailer closes and returns to the artwork, and the film's player takes the usual error path.
// Only counts with Nuvio IN FRONT. In the 1.6.0 logs half of the ResourceConflicts come right after "[janela] principal visivel=False": the person left the app in the middle of the film and the TV took the video, which is only a pause. And the MAIN player is never marked as failed here: that would make the automatic switch source when returning; only the trailer reads `conflito`.
static volatile int janelaVisivel = 1;
void video_tpk_log_host(const char *linha) {
  if (!linha) return;
  // "erro ConnectionFailed" comes right before event 5 (Video.cs).
  if (!strncmp(linha, "erro ", 5) && nv_recon_rede_tpk(0, linha)) reconLinhaRede = 1;
  // The player reports the codec without an empty list: same warning, with the proof line. Video.cs logs the name of the Tizen.Multimedia PlayerError enum, which is "AudioCodecNotSupported" (log from the S95C, 16/10); the other is the CAPI name.
  if (!strncmp(linha, "erro NotSupportedAudioCodec", 27) || !strncmp(linha, "erro AudioCodecNotSupported", 27)) {
    printf("[audio] TV recusou o audio da fonte: player acusou NotSupportedAudioCodec (faixas da TV=%d)\n", nAudio);
    fflush(stdout);
    // With conversion possible, the app thread decides (convBombear); without it, the usual warning.
    if (!cv.ativo && convPossivel()) naoSupPend = 1;
    else if (!cv.ativo) audioNaoSup = 1;
  }
  // Video.cs: DisplayRoi refused -> the plane went to the fit (lx..lh).
  if (!strncmp(linha, "[aspecto] ", 10) && strstr(linha, " DisplayRoi") && emTrailer && emCartao) {
    cartaoSemCover = 1;
    if (temRoi) { planoX=ultLegX; planoY=ultLegY; planoW=ultLegW; planoH=ultLegH; }
    return;
  }
  if (strstr(linha, "[janela] principal visivel=")) {
    janelaVisivel = strstr(linha, "visivel=True") != NULL;
    return;
  }
  if (!strstr(linha, "interrompido: ResourceConflict") || !janelaVisivel) return;
  tocando = 0;
  if (!conflito) { printf("[video] tpk: outro app tomou o video da TV; trailers automaticos desligados nesta sessao\n"); fflush(stdout); }
  conflito = 1;
}
int  video_n_audio(void) { return nAudio; }
int  video_n_legenda(void) { return nLeg; }
const VideoFaixa *video_audio(int i) { return (i >= 0 && i < nAudio) ? &faixaAudio[i] : 0; }
const VideoFaixa *video_legenda(int i) { return (i >= 0 && i < nLeg) ? &faixaLeg[i] : 0; }
int  video_legenda_ordinal_mkv(int i) { return (i >= 0 && i < nLeg) ? faixaLeg[i].ordinalMkv : -1; }
// #269: the real probe (it used to always be 2, "not MKV", and no track went to the overlay). 0 while searching, or with the header read and not yet applied to the tracks (sondaMkv, on the next bombear); 2 when it is not MKV.
int  video_mkv_sondado(void) {
  if (!urlAtual[0] || fonteMp4 || mkvNaoMkv) return 2;
  if (mkvEstado == 1 || mkvEstado == 2) return 0;
  if (faixasNovas && mkvN > 0 && (nAudio || nLeg || faixasmkv_tem_imagem(mkvFx, mkvN))) return 0;
  return 1;
}
// Cheap: the sheet calls it on every frame while waiting. The Range goes out on the next bombear, without waiting the 5 s of video (needs the prepare done).
void video_sondar_mkv_agora(void) { if (mkvEstado == 1) mkvSondarJa = 1; }
int  video_audio_atual(void) { return audioAtual; }
int  video_legenda_atual(void) { return legAtual; }
void video_escolher_audio(int i) {
  if (i < 0 || i >= nAudio) return;
  // DTS/TrueHD track of the file (the TV does not list it): converts that one.
  if (faixaAudio[i].numero < 0 && faixaAudio[i].stream_id > 0) {
    const MkvFaixa *m = mkvTrack(faixaAudio[i].stream_id);
    if (m && faixaRecusada(m)) {
      if (cv.ativo && cv.track == faixaAudio[i].stream_id) { audioAtual = i; return; }
      if (convPossivel()) { audioAtual = i; convIniciar(faixaAudio[i].stream_id, video_pos(), "faixa escolhida no menu"); }
      return;
    }
    // Converting, a track the TV plays: goes back to the original and chooses it.
    if (cv.ativo) {
      snprintf(cv.rotuloVolta, sizeof cv.rotuloVolta, "%s", faixaAudio[i].rotulo);
      audioAtual = i;
      convVoltar();
    }
    return;
  }
  audioAtual = i;
  // Deferred until the first tick: a write before Start is accepted and ignored.
  // The tick, not the frame - audio was measured working that way.
  if (!audioComecou) { audioPend = i; return; }
  if (hEscolher) hEscolher(0, faixaAudio[i].numero);
}
void video_escolher_legenda(int i) {
  if (i >= nLeg) return;
  // Converting, the subtitles are the file's: text goes to the app's overlay (faixas.c/mkvass, reading the original source); the converted stream has no subtitle at all, so nothing goes to the player.
  if (i >= 0 && cv.ativo) {
    legAtual = i; legPend = -1; legendaLimpar(1);
    printf("[dts-tpk] legenda %d (%s, %s) sem faixa no fluxo convertido: so o overlay do app desenha texto\n",
           i, faixaLeg[i].rotulo, faixaLeg[i].codec[0] ? faixaLeg[i].codec : "?");
    fflush(stdout);
    return;
  }
  // Hidden from the TV (mkvfix.h): only the app's overlay draws; nothing goes to the player.
  if (i >= 0 && legOcultas()) {
    legAtual = i; legPend = -1; legendaLimpar(1); legendaMarcarEnvio(-1);
    return;
  }
  legAtual = i;
  // Every new choice supersedes an older deferred one, including immediate
  // choices made after the settle window but before the next pump.
  legPend = -1; legReescrever = -1; seekNearWrite = 0;
  legendaLimpar(1);
  // App-only track (PGS, number -1): nothing to write to the player.
  if (i >= 0 && faixaLeg[i].numero < 0) { legendaMarcarEnvio(-1); return; }
  if (i < 0) legendaMarcarEnvio(-1);
  if (i >= 0 && hEscolher) {
    if (!comecou || SDL_GetTicks() - comecouEm < LEG_ACOMODAR_MS ||
        atomic_load(&buscaAlvoMs) >= 0) { legPend = i; return; }
    legendaEnviar(i);
  }
}

int  video_legenda_nativa(char *d, int t) {
  if (!d || t < 2) return 0;
  d[0] = 0;
  if (!ativo || legAtual < 0 || !travaLeg) return 0;
  SDL_LockMutex(travaLeg);
  if (!legCuesBloqueados && legTexto[0] && (Sint32)(legAte - SDL_GetTicks()) > 0) snprintf(d, (size_t)t, "%s", legTexto);
  SDL_UnlockMutex(travaLeg);
  return d[0] != 0;
}
void video_legenda_externa(const char *u) { (void)u; }
// The style's delay applies to the embedded one (the player shifts the event).
void video_legenda_estilo(const VideoLegendaEstilo *e) { if (e && hEscolher) hEscolher(2, e->atrasoMs); }
int  video_tem_atmos(void) { return 0; }
int  video_tem_dolby_vision(void) { return 0; }
const char *video_hdr(void) { return "none"; }
// Numeric host error is useful evidence even when no textual cause is exposed.
// Formatting happens on the app thread; the callback only publishes atomics.
const char *video_erro_texto(void) {
  static char texto[64];
  if (!atomic_load(&temErroDetalhe)) return "";
  snprintf(texto, sizeof texto, "Samsung player error 0x%08x",
           atomic_load(&erroDetalhe));
  return texto;
}
int video_decoder_anunciou(void) { return 1; }
// Scale of the drawing target (adaptive GPU, LG): the .tpk host does not use it.
void video_escala_definir(int sw, int sh) { (void)sw; (void)sh; }
int  video_largura(void) { return largura; }
int  video_altura(void) { return altura; }
int  video_pode_forcar_sdr(void) { return 0; }
int  video_velocidade_suportada(void) { return !velRecusada && hEscolher != NULL; }
void video_velocidade(int c) {
  if (c <= 0 || c > 400) c = 100;
  if (!velRecusada) velPedida = c;
}
int  video_velocidade_atual(void) { return velRecusada ? 100 : velPedida; }
void video_velocidade_recusada(void) {
  velRecusada = 1; velPedida = 100;
  if (ativo && pronto && hEscolher && velEnviada != 100) hEscolher(3, 100);
  velEnviada = 100;
}
int  video_velocidade_bloqueada(void) { return 0; }
void video_forcar_sdr(void) {}
void video_encerrar(void) { video_parar(); }
#endif
