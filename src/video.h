// Real video playback on this TV (webOS 4.10), through LS2 directly.
//
// The module draws NOTHING. The video lives on a separate HARDWARE PLANE behind the
// app's GL surface; what the app does is open a transparent hole through which that
// plane shows (see gfx_furo). Consequence that saves hours: glReadPixels and the TV's
// capture service will NEVER photograph the video. This is the model, not a defect:
// checking playback is done through the state, or through the access log of whatever
// serves the file.
//
// Why direct LS2 and not StarfishMediaAPIs, all measured on the device: the
// StarfishMediaAPIs constructor calls exit(0) when the process does not match the
// "exeName" of the LS2 role (not a crash: atexit fires and the journal stays silent),
// and even with the right role it never gets to talk to com.webos.media here: it
// answers error 202 "Media Not Found", which is the library's own internal string.
// The sequence below, on the other hand, came from an ls-monitor capture of the TV's
// browser playing the same file: it is what is proven to work.
#ifndef NV_VIDEO_H
#define NV_VIDEO_H

// Registers on the bus and starts the event loop. 1 if it worked.
// Failing here is not fatal: the app goes on without video.
int  video_iniciar(void);
// THE SAME, for whoever offers itself on its own (the detail page's trailer): it
// follows the back-off in lsregistro.h and gives up after a few refusals, instead of
// calling LSRegister every 15 s for the whole session (log lines 1720-1774). Where
// there is no LS2 hub, this is only video_iniciar.
int  video_iniciar_auto(void);
// 1 when the LS2 hub refused the registration for PERMISSION
// (LS_ERROR_CODE_PERMISSION) in this session: no video opens, and the player says so
// instead of "could not open the source": the source is not to blame.
int  video_registro_negado(void);

// Starts playing. `url` is http(s):// or file://. Do NOT send mediaTransportType:
// the transport comes from the URL prefix, and sending the field makes the load accept,
// return a mediaId and never fetch the file: a silent failure.
int  video_tocar(const char *url);
#ifdef NV_ANDROID
// Absolute position in seconds, zero = start/default. The Kotlin side configures the
// MediaItem before prepare; the ack belongs to this opening's generation. State:
// 0 waiting, 1 accepted, -1 normal opening (late seek as fallback).
int  video_tocar_posicao(const char *url, double segundos);
// Like the one above, plus the percentage (0..100) for when there are no exact seconds
// (resuming an account: Trakt/Simkl only give a percentage). The Kotlin side applies it
// to the container's duration BEFORE the first frame; same ack/state.
int  video_tocar_retomada(const char *url, double segundos, double pct);
int  video_retomada_inicial_estado(void);
// Source prepared on the title page: player paused, no image, audio or events from the
// playback session. The token identifies the owner; zero cancels all.
int  video_precarregar(const char *url, const char *cabecalhos, double segundos,
                      double pct, int buffer, int cacheMb, unsigned token, const char *idiomaAudio, int kbps);
int  video_precarregar_proximo(const char *url, const char *cabecalhos, double segundos,
                              double pct, int buffer, int cacheMb, unsigned token, const char *idiomaAudio, int kbps);
// 0 ausente, 1 preparando, 2 pronto, -1 falhou. Nao muda video_pronto().
int  video_precarregar_estado(unsigned token);
void video_precarregar_cancelar(unsigned token);
void video_precarregar_adotar(unsigned token);
#endif

// Call ONCE PER FRAME. Today it serves the Dolby Vision fallback deadline (see the
// comment in video.c): without this beat, a file the TV refuses with DolbyHdrInfo
// would stay without picture until the user gave up and left.
void video_bombear(void);
void video_parar(void);
void video_pausar(int pausado);
// Pipeline volume, 0..100 (uMS setVolume). It exists for the muted trailer in the
// background of the title page (trailer.h); normal playback does not touch this.
void video_volume(int pct);
void video_buscar(double segundos);

// Rectangle of the video plane, in 1920x1080 screen coordinates. It is clamped to the
// screen: asking for a negative origin or a size larger than the panel ERASES the
// plane, since a hardware plane does not crop the excess. To enlarge, use the function below.
void video_janela(int x, int y, int w, int h);

// Real zoom: crops the SOURCE (coordinates of the decoded frame, see video_largura and
// video_altura) and draws it into the destination (screen coordinates). Asking for a
// smaller piece of the source for the same destination is what enlarges the image, and
// what takes the black bar built into the frame out of view.
void video_janela_fonte(int sx, int sy, int sw, int sh,
                        int dx, int dy, int dw, int dh);

// 1 when the target CAN crop the source; 0 when it only knows how to fit and stretch.
// Whoever offers the aspect modes asks first, so as not to announce a zoom that will
// not happen.
//
// MEASURED on the QN85Q70AAGXZD (Tizen 6.0), testing the API on the TV itself:
//   * setVideoRoi EXISTS but only works for 360 video. Values outside 0..1 give
//     InvalidValuesError and values INSIDE 0..1 give NotSupportedErr. The change of
//     error is the proof: 0..1 passes validation and the implementation refuses it.
//   * setDisplayRect accepts a rectangle LARGER than the screen, but requires x and y
//     >= 0. "-521,-79 2966x1242" -> InvalidValuesError; "0,0,2966x1242" -> OK. Without a
//     negative origin there is no way to centre the crop.
//   * setDisplayMethod only has LETTER_BOX, FULL_SCREEN and AUTO_ASPECT_RATIO.
//     CROPPED_FULL, ORIGIN_SIZE, DST_ROI and ORIGIN_OR_LETTER: InvalidValuesError.
//
// With these three, fitting and stretching work; cropping and enlarging do not.
int  video_recorte_fonte(void);
// Sends the last source/destination pair to the plane again, without the dedup. It
// exists for the trailer (trailer.c): the pipeline pins the plane at more than one point
// after the load and can swallow a crop requested early.
void video_recorte_reaplicar(void);
// Size of the surface (drawable) from which the video plane's destination is read; the
// layout is 1920x1080 and the rectangle is scaled by it (issue #176). Call once, after
// creating the window. See video_escala.h.
void video_escala_definir(int sw, int sh);

// URL of the current playback ("" when there is none). It exists so the track sheet can
// have mkvass.c read the ASS subtitle from inside the SAME file being played: it is the
// only thing that identifies the file, on both targets.
const char *video_url_atual(void);
double video_pos(void);      // segundos decorridos
double video_duracao(void);  // 0 enquanto desconhecida

// Second at which the CREDITS start, or 0 when the file does not say. It comes from the
// final Matroska chapter, read in the same header segment already downloaded to find
// the track languages: see mkv.h. Valid only for MKV with chapters; the caller needs a
// fallback plan.
double video_creditos(void);
double video_buffer_fim(void); // up to where the buffer covers (s); 0 if unknown
// How long (ms) the pipeline has been stalled waiting for data, from the
// bufferingStart/bufferingEnd event pair of uMS; 0 when it is NOT buffering.
//
// It exists because filling and emptying the buffer does not go through `paused` or
// through an error: a source that dies in the middle of playback leaves the app with a
// frozen image and video_falhou() at 0 forever. Whoever watches a channel source
// (app.c) needs this number to know the source died without saying so.
unsigned video_bufferando_ms(void);
#ifdef NV_ANDROID
// Atomic live-window sample for the watchdog; signed position, same-origin buffer edge.
// Returns zero without modifying outputs when this open has no live sample.
int video_live_progresso(double *pos, double *fim);
// Same-player live-window repair, scoped to this open and bounded to 60 seconds.
int video_recuperando_live(void);
// HLS target duration for this live session; zero for VOD/unknown.
unsigned video_live_segmento_ms(void);
#endif
// Dolby Vision claim of the CHOSEN SOURCE (the addon describes the file). Call BEFORE
// video_tocar/definir_fonte: it decides the hdrType that the ACB describes to tv.display.
void video_definir_dv(int dv);
// Explicit Settings off-to-on retry of the shared Dolby Vision/DTS crash guard.
void video_dv_guard_reiniciar(void);

// HEADERS THE ADDON REQUIRES (behaviorHints.proxyHeaders), one "Name: value" line per
// header. Call BEFORE video_tocar, together with video_definir_dv. An empty string clears.
//
// MEASURED ON THE C9 on 18/09, with the addon from a report: the CDN answers 403 without
// a Referer and 200 with it, and it bills on EACH SEGMENT, not only on the playlist,
// so it does not help to fetch the list with the header and hand the rest to the
// pipeline. Proven that the TV can do it:
//   gst-launch-1.0 souphttpsrc location=<url> ! fakesink            -> Forbidden
//   ... extra-headers="headers,Referer=(string)\"<ref>\"" ! fakesink -> downloads
void video_definir_cabecalhos(const char *cabs);
// The headers in use (same lines). "" when none or unsupported.
const char *video_cabecalhos(void);

// Is the source an MP4? Call BEFORE video_tocar, together with video_definir_dv.
//
// It serves so as NOT to probe the Matroska header on a file that will never have one.
// That probe downloads the start of the file over the SAME connection that is streaming,
// and on an MP4 it is guaranteed wasted work: the log itself said "no track read" every time.
void video_definir_mp4(int ehMp4);
// RECONNECTION when the network drops in the middle of playback (video_reconexao.h).
// Call BEFORE video_tocar, like video_definir_dv; it applies only to the next source
// (video_tocar consumes it). Whoever does not ask for it (trailer, live channel, which
// has its own watchdog in app.c) keeps falling into video_falhou right away.
void video_definir_reconexao(int sim);
// Reopens only the current VOD source, without resolving another URL or resetting the
// reconnection limit. It keeps the point given by the backend, tracks, speed and pause.
// 1 = request accepted; 0 = unavailable in this state/target.
int  video_recarregar(void);
// LOAD MODE for the NEXT video_tocar (#158, LG C4: data arrives, VDEC granted, the decoder
// never announces). 0/1 = default-track startup (the legacy mode 1 is retained for saved
// settings); 2 = the lean live payload (mediaTransportType HLS/URI, without
// useSeekableRanges/bufferControl). Valid ONCE (video_modo_live_consumir resets it); only
// webOS reads it. See video_modo.c.
void video_definir_modo_live(int modo);
int  video_modo_live_consumir(void);
// Attempt number (1..3) while a drop is in progress, waiting or reloading; 0 otherwise.
// While it is not 0, video_falhou stays at 0.
int    video_reconectando(void);
#ifdef NV_TPK
// Seek sent and not yet confirmed by the TV (video_tpk.c), and a counter of
// seeks the TV refused (EV_BUSCA_FALHOU). Used by player.c to hold the bar on
// the target instead of the stale position.
int      video_busca_em_voo(void);
unsigned video_busca_falhas(void);
#endif
int    video_tocando(void);
// Pause confirmed by the current session's backend, not the local intent of video_pausar.
// Targets without reliable confirmation return 0.
int    video_pausa_confirmada(void);
#ifdef NV_ANDROID
void   video_retida(int on);   // Casa: the paused film is behind the Home, which takes its 60 Hz back
#endif
int    video_pronto(void);   // 1 after loadCompleted
#ifdef NV_ANDROID
int    video_janela_pronta(void);   // latest native window request completed layout
int    video_superficie_estavel(void);   // 1 after the last Surface recreation (HDR/DV)
int    video_quadro_visto(void);   // 1 after the first drawn frame (before "pronto")
#ifdef NV_ANDROID
// Casa (2026-12-18): paused frame for the player's glass (pausavidro.c). pedir = ask for a copy (0 = not
// available); pegar = the RGBA copy once it arrived (malloc, the caller frees; NULL = not yet); soltar = drop it.
int  video_quadro_pausa_pedir(void);
unsigned char *video_quadro_pausa_pegar(int *w, int *h);
void video_quadro_pausa_soltar(void);
#endif
int    video_rede_lenta(void);   // !=0: download below the declared bitrate or repeated rebuffers (redefit.h)
#endif
int    video_ativo(void);    // 1 as soon as there is a mediaId: this is what opens the hole
int    video_falhou(void);   // 1 after a real errorText from the current source
// THE LAST REAL ERROR of the pipeline on the current source, as the pipeline reported it
// ("40403 server error:40403", "100 Playing error"); "" when there is no error. It exists
// so the channel's error card can say what the server answered instead of the generic
// message (#158). Valid until the next video_tocar/video_parar.
const char *video_erro_texto(void);
#ifdef NV_ANDROID
// Current error code only if the renderer is VIDEO; 0 for audio/unknown.
int video_erro_decoder_codigo(void);
#endif
// 1 after the decoder announced itself (videoInfo from uMS) on the current source. It
// exists so the channel watchdog can tell "opens slowly" from "data arrives and the
// decoder never starts": the symptom of #158, with bufferRange rising and no videoInfo.
// Where the platform does not give the signal (Tizen), 1: it asserts nothing.
int video_decoder_anunciou(void);
int video_dts_legenda_desenhar(double seconds, int delay_ms, float x, float y, float w, float h, float alpha);
// Dolby Vision in MKV (webOS, Settings > Playback): 1 while our demux feeds
// the TV with the file's Dolby Vision; video_dv_recuo_consumir says once why
// it handed playback back to the TV player (1 slow source, 2 did not start).
int video_dv_ativo(void);
int video_dv_recuo_consumir(void);

// --- THE DOLBY VISION SCREEN IN MKV (dvtela.h) --------------------------------
// What the DV path is doing NOW, for the screen that covers the swap from the TV's
// player (HDR10) to our demux. Everything is real backend state; nothing here is a
// timer. Outside webOS (and on the Mac without simulation) it comes back zeroed.
enum {
  VIDEO_DV_NAO_NADA = 0,
  VIDEO_DV_NAO_SEM_DV,    // the file header has no Dolby Vision
  VIDEO_DV_NAO_PERFIL,    // unsupported profile/layout or missing converter
  VIDEO_DV_NAO_AUDIO,     // nenhuma faixa de audio que o caminho alimenta
  VIDEO_DV_NAO_SONDA,     // o cabecalho nao veio (a sonda desistiu)
  VIDEO_DV_NAO_LENTO,     // o caminho abriu e a fonte nao acompanhou
  VIDEO_DV_NAO_FALHOU,    // o caminho nao abriu
  VIDEO_DV_NAO_PESSOA,    // a pessoa escolheu HDR10
  VIDEO_DV_NAO_CONTENTOR, // the file is not Matroska (MP4/TS without an extension in the URL)
  VIDEO_DV_NAO_NATIVE     // selected profile stays on the native player
};
typedef struct {
  int sessao;          // muda a cada video_tocar (fonte nova)
  int sondado;         // the MKV header has already been read
  int perfil, el;      // from the file's dvcC (0 = no Dolby Vision)
  int audioTrocado;    // the TV's track does not pass this path and another one came in
  char audioDe[16], audioPara[16];   // CodecID do Matroska ("A_TRUEHD", "A_EAC3")
  int caminho;         // nosso demux foi pedido (iniciarDts em modo DV)
  int fonteAberta;     // o demux abriu o arquivo (stage source-opened)
  int carregado;       // a TV aceitou o fluxo (loadCompleted no caminho)
  int dvConfirmado;    // o pipeline disse hdrType DolbyVision
  int tocando;         // `playing` no caminho
  int recusa;          // VIDEO_DV_NAO_*: the DV of this source is not going to happen
  int falhou;          // a fonte falhou de vez (video_falhou)
} VideoDvFase;
void video_dv_fase(VideoDvFase *f);
// 1 when the NEXT opening of `url` will try Dolby Vision in MKV: the source asserted DV
// (video_definir_dv), it is not MP4 (video_definir_mp4 and the extension), and the
// option is on and allowed on this TV. Call AFTER video_definir_dv and video_definir_mp4,
// like video_tocar.
int  video_dv_candidato(const char *url);
// The screen is covering the opening: the TV player that plays the HDR10 stays SILENT
// while the header is read (uMS setVolume 0). 0 returns the volume if the source stays
// on the TV's player.
void video_dv_tela(int cobrindo);
// The person preferred HDR10 now: this source no longer tries Dolby Vision. If the path
// has already opened, it goes back to the TV's player at the same position.
void video_dv_recusar(void);
// THE PLAYER HAS NOT FINISHED RESUMING YET: holds the switch to the DV path until the seek
// to the saved point has been requested of the TV's player (the path is born at its
// position). Called per frame by the player.
void video_dv_segurar(int segurar);
// The own path (DV/DTS) has loaded and has not yet played the first frame, without a
// pause from us: it is the preroll of our demux, NOT a pause. The pause panel and the
// resume "for whoever opens paused" ask this.
int  video_iniciando(void);
// 1 once the current source has played on webOS (kept across reloads of it).
int video_fonte_tocou(void);
const char *video_dts_saida(void);  // actual local conversion output, empty for native playback
int    video_audio_nao_suportado(void);  // uMS errorCode 200: video segue sem som
int    video_seek_desistiu(void);  // webOS: seek refused 3x; keeps playing from where it is
int    video_terminou(void); // 1 after the end of stream (endOfStream) of the current source
// 1 after ANOTHER app took the TV's video in this session (only the .tpk knows: "interrupted:
// ResourceConflict" from the host). Sticky until the end of the session.
int    video_conflito_recurso(void);
#ifdef NV_TPK
void   video_tpk_log_host(const char *linha);   // tpk.c passes on each line from the host
int    video_tpk_codec_recusado(const char *codecId);  // #313: DTS/TrueHD/MLP, which Samsung does not play
// Zoom/crop of the video plane (ROI), experimental (#241): on/off at runtime; the default
// is NV_TPK_ZOOM_ROI (0). It logs "[trailer] tpk zoom ROI: ...".
void   video_tpk_zoom_roi_definir(int ligado);
int    video_tpk_zoom_roi(void);
// trailer.c marks that what is playing now is a trailer (only it may have ROI outside the screen).
void   video_tpk_trailer_marcar(int sim);
void   video_tpk_cartao_marcar(int sim);   // the destination is the home card's hole
int    video_tpk_cartao_cover(void);       // 1 = o cartao recebe cover (recorte de fonte), 0 = encaixe
void   video_tpk_cartao_destino(float x, float y, float w, float h, float *ox, float *oy, float *ow, float *oh);
void   video_tpk_cartao_furo(float x, float y, float w, float h, float *ox, float *oy, float *ow, float *oh);
void   video_tpk_tizen_definir(const char *versao);   // gpunivel.c: platform.version
int    video_recorte_fonte_trailer(void);   // so o trailer: o ajuste em execucao
#else
static inline int video_recorte_fonte_trailer(void) { return video_recorte_fonte(); }
#endif

// --- LIVE STATISTICS (estatvivo.h) ---------------------------------------
// What the PLATFORM measures of the current playback, with no estimate at all: each
// target fills in only what its pipeline actually reports and leaves the rest at -1
// (or an empty host). The estimate, when there is one, comes from estatvivo.c, never from here.
//   webOS    bufferSeg (bufferRange of uMS minus the position); no bytes, connections or
//            frames: uMS does not count them.
//   Android  bytes (read from the socket in ParaleloDataSource.kt), bufferSeg (bufferedPosition
//            of ExoPlayer), open connections and the final host, time to the 1st byte and
//            lost frames (AnalyticsListener).
//   Samsung  bufferPct (onbufferingprogress of AVPlay / event 7 of the .tpk host): only a
//            percentage, never seconds; no bytes or frames.
typedef struct {
  long long bytes;          // corpo lido desde a abertura; -1 = nao conta
  double bufferSeg;         // segundos de video baixados a frente; < 0 = nao sabe
  double bufferAlvoSeg;     // what the player tries to keep; 0 = does not say
  int bufferPct;            // 0..100; -1 = nao informa
  int conexoes;             // open now for the video; -1 = does not know
  int primeiroByteMs;       // from the request to the 1st byte of the last segment; -1
  long long quadrosPerdidos, quadros;   // -1 = o decodificador nao conta
  char host[96];            // public host (no path) of the FINAL link; "" = does not know
} VideoStats;
static inline void video_stats_vazio(VideoStats *s) {
  s->bytes = -1; s->bufferSeg = -1.0; s->bufferAlvoSeg = 0.0; s->bufferPct = -1;
  s->conexoes = -1; s->primeiroByteMs = -1; s->quadrosPerdidos = s->quadros = -1;
  s->host[0] = 0;
}
void video_estatisticas(VideoStats *s);
#if defined(__APPLE__) || defined(NV_LINUX_DESKTOP)
void video_simular_estatisticas(const VideoStats *s);   // capturas; NULL zera
#endif

// --- tracks -----------------------------------------------------------------
// All of this comes from the sourceInfo event of the uMS subscription: the addon does
// not report any of it, and only the pipeline knows what is INSIDE the file.

// 64 (was 12, then 32; #92): an anime "Multi-Subs" goes past twelve subtitles, and a
// multi-language BD/remux goes past thirty. A TV list cut below the file's total never
// matches by ordinal (mkv_casar_legendas requires an equal count): no ASS track ever went
// to the app's overlay, they all stayed with the TV. The file side (MKV_MAX_FAIXAS) was
// already 64.
#define NV_FAIXA_MAX 64

typedef struct {
  char rotulo[48];   // "Ingles · Atmos 5.1" ou "Legenda 3"
  char idioma[8];    // "en"; empty when the file has no label
  int  numero;       // indice que o selectTrack espera
  int  ordinalMkv;   // subtitle ordinal (AVPlay; in the .tpk, the file's one, faixasmkv.c); -1 if not reported
  // Matroska CodecID ("S_TEXT/ASS", "S_TEXT/UTF8", "S_HDMV/PGS"), read from the MKV header;
  // empty outside MKV. The track sheet marks the ASS subtitle with this (#92): it is the
  // track the TV's pipeline draws badly.
  char codec[24];
  // Track of SIGNS ONLY ("Signs", "Songs", "Signs & Songs", FlagForced): it does not
  // translate the dialogue. The sheet labels it as such and lists it last.
  int  letreiro;
  // LING_LEG_* (#287): forced, signs, SDH, full or common. The list shows it next to
  // "Embutida"; the automatic choice weighs it. 0 = common / not known.
  int  tipoLeg;
  int canais;        // original audio channels, 0 unknown
  int stream_index;  // source demux index for DTS sessions, -1 in native webOS
  int stream_id;     // original container track ID, -1 when unknown
  // ORIGINAL name of the subtitle, when the container/player reports it. Kept apart from
  // the label so the sheet can show it below the language without changing the track's memory.
  char nome[128];
  // Casa (17/12/2026): audio only, Android only for now (nativeFaixa): the container's default flag
  // and a commentary track (role flag or name). Read by escolherAudioPreferido; 0 elsewhere.
  int predefinita;
  int comentario;
} VideoFaixa;

// Identity used by candidates and manual audio memory, separate from selectTrack.
static inline int video_audio_numero_memoria(const VideoFaixa *f) {
#ifdef NV_TPK
  // MKV TrackNumber occupies a separate namespace from native player indices.
  if (f->numero < 0 && f->stream_id > 0) return 0x40000000 | f->stream_id;
#endif
  return f->numero;
}

int  video_n_audio(void);
int  video_n_legenda(void);
const VideoFaixa *video_audio(int i);
const VideoFaixa *video_legenda(int i);
int  video_legenda_ordinal_mkv(int i); // Tizen ordinal to match the TrackEntry
// MKV header probe (language, codec and subtitle ordinals): 0 = has not returned yet
// (pending or running), 1 = returned (with or without a pair), 2 = no probe (MP4 source,
// no URL). The subtitle sheet waits for the 1 before deciding whether the ASS track goes
// to the app's overlay or stays with the TV (#92).
int  video_mkv_sondado(void);
// Fires the probe now, without waiting for the buffer trigger. Harmless if it has already run.
void video_sondar_mkv_agora(void);
int  video_audio_atual(void);
// Is the track DTS? 0 no, 1 DTS, 2 DTS-HD (MA/HRA/Express), 3 DTS:X. It reads the codec and
// the label (uMS and MKV write "DTS", "A_DTS/LOSSLESS", "DTS-HD MA"; the converted session,
// the FFmpeg name "dts"). Pure code, all targets.
int  video_faixa_dts(const VideoFaixa *f);
// What happened to the current track's DTS audio (DTS mark on the player and the island
// notice). The mark appears in EVERY state other than NONE: the DTS comes from the source,
// and the state only says how it arrives (the owner's request, 06/10).
enum {
  VIDEO_DTS_NENHUM = 0,     // current track is not DTS (or nothing playing)
  VIDEO_DTS_NATIVO,         // a TV decodifica o DTS sozinha
  VIDEO_DTS_PREPARANDO,     // a conversao local (PR #259) esta abrindo
  VIDEO_DTS_CONVERTIDO,     // DTS -> AAC estereo convertido no app
  VIDEO_DTS_FALHOU,         // the conversion failed; went back to native with no sound
  VIDEO_DTS_SEM_SOM         // the TV refuses DTS and the conversion is off here
};
int  video_dts_estado(void);
int  video_legenda_atual(void);   // -1 = desligada

void video_escolher_audio(int i);
void video_escolher_legenda(int i);   // -1 desliga
// Text of the EMBEDDED subtitle in effect when the native player does not draw it
// (Samsung: AVPlay only delivers the text in onsubtitlechange, issue #122). Returns 1 and
// fills `dst` when there is speech on screen now; 0 on webOS (uMS draws it) and on the Mac.
int  video_legenda_nativa(char *dst, int tam);

// Legenda de arquivo externo (OpenSubtitles). O uMS baixa e sincroniza
// sozinho; o app so passa a URL.
void video_legenda_externa(const char *url);
// uMS identifies the format by the URI extension. Addons usually deliver /file/123 without
// .srt; this function makes the URI recognisable without changing the file.
void video_normalizar_url_legenda(const char *url, char *dst, unsigned tam);

// --- SUBTITLE STYLE -------------------------------------------------------
//
// PROVEN ON THE DEVICE (LG C9, webOS 4.10, 2026-09-02) with a film playing: the five
// methods below change the subtitle on the real screen. The test was visual and not by
// return value, because uMS answers `returnValue:true` FOR ANYTHING: it accepted even
// values I made up for `charEdgeType`. In this API the return code is no evidence of anything.
//
// The subtitle is drawn by the PIPELINE, below the GL surface: it does not show up in
// glReadPixels, same as the video. To verify a change here you have to look at the screen.
//
// The values are the indices of the options offered in the sheet, not the uMS ones: the
// translation to the device's vocabulary lives in video.c, which is the one that knows the pipeline.
typedef struct {
  int tamanho;    // 50..200%, passo 10 (120 = padrao)
  int cor;        // indice em VIDEO_LEG_CORES
  int fundo;      // 0 nenhum; 1..4 = escuro 25/50/75/100%
  int posicao;    // 0..7  -> position -3..4 no uMS
  int borda;      // 0 nenhuma, 1 contorno, 2 sombra
  int atrasoMs;   // negativo adianta
  int opacidade;  // 0..3 = texto 100/75/50/25%
  int familia;    // TxtFamilia; aplicada ao overlay externo (OpenSubtitles)
  int negrito;    // 1 = bold weight on the overlay (only what the app draws)
  int corBorda;   // -1 unset (legacy outline); 0 Black, 1 White, 2 Yellow, 3 Green, 4 Blue, 5 Red
} VideoLegendaEstilo;

#define VIDEO_LEG_NCORES 6
// The edge is pure black by default; the other samples use the text's palette.
static inline unsigned video_legenda_borda_rgb(int indice) {
  static const unsigned cores[VIDEO_LEG_NCORES] = {
    0x000000u, 0xffffffu, 0xffde30u, 0x40e070u, 0x4e9cffu, 0xff5050u
  };
  return cores[indice >= 0 && indice < VIDEO_LEG_NCORES ? indice : 0];
}
// Names that uMS accepts in charColor. Exposed because the sheet draws the labels and
// needs the same order.
extern const char *const VIDEO_LEG_CORES[VIDEO_LEG_NCORES];
extern const char *const VIDEO_LEG_CORES_PT[VIDEO_LEG_NCORES];

// Applies now, if there is a session. The style is STORED and reapplied on each load: the
// pipeline is born again for each video and does not carry the previous setting.
void video_legenda_estilo(const VideoLegendaEstilo *e);

// The truth about the stream, so the screen badges do not lie.
int  video_tem_atmos(void);
// 1 only when the PIPELINE's hdrType says DolbyVision. The source's claim (video_definir_dv)
// is deliberately not included here: see the comment in video.c.
int  video_tem_dolby_vision(void);
const char *video_hdr(void);   // hdrType cru: "none", "HDR10", "DolbyVision"...
// Dimensions of the decoded FRAME, from videoInfo. They give the proportion used by the
// player's zoom modes.
int  video_largura(void);
int  video_altura(void);

// --- BLACK SCREEN WITH AUDIO PLAYING -------------------------------------------
//
// IT CANNOT BE DETECTED, and this was MEASURED on this device, not assumed: uMS reports
// videoInfo, sourceInfo and loadCompleted normally on the files that stay without picture
// (recorded case: videoInfo 3840x1606 hdrType=DolbyVision, loadCompleted at 3212 ms, black
// screen with audio running). uMS has no signal for a FRAME BEING SHOWN: currentTime
// advances driven by the audio. The attempt at an automatic fallback by deadline is recorded
// as removed in video.c.
//
// The two automatic fallbacks that EXIST cover the case where the pipeline contradicts the
// source (we asked for DolbyVision and hdrType comes back HDR10 or none). The remaining case
// is the worst: the pipeline CONFIRMS DolbyVision, the ACB accepts it, and there is no frame.
// Falling back automatically there would break the DV that really works on profile 5 and 8
// MP4s, and that is why the way out is the person saying the screen is black, instead of the
// app guessing.
//
// video_forcar_sdr reloads the SAME source, at the current position, without claiming any
// HDR. The choice lasts for the session: a later recovery of the pipeline does not bring
// Dolby Vision back behind your back.
//
// video_pode_forcar_sdr says whether the target has something to renegotiate: only webOS does.
// On Tizen HDR is decided by the firmware's AVPlay and there is no equivalent; the interface
// uses this so as not to offer a button that does nothing.
int  video_pode_forcar_sdr(void);
#ifdef NV_SHOT_HOOKS
void video_shot_pode_forcar_sdr(int sim);   // only the Mac stub (captures)
#endif
void video_forcar_sdr(void);

// PLAYBACK SPEED (#202), in hundredths (150 = 1.5x; velocidade.h). video_velocidade stores
// the request, and the backend applies it when the pipeline accepts (ready; on LG also while
// playing), and again on each new pipeline of the SAME playback (reconnection, source
// switch): the new pipeline is born at 1x. Whoever returns to 1x is the player (new title, close).
//   suportada: 0 = hide the line. The .wgt (AVPlay setSpeed and whole trick play, without
//              audio) never has it; LG and .tpk go to 0 when the platform REFUSES the
//              request (uMS response / host exception), and then the speed in effect goes
//              back to 100.
//   atual:     the request in effect (100 after a refusal).
int  video_velocidade_suportada(void);
void video_velocidade(int centesimos);
int  video_velocidade_atual(void);
// The PLAYER measured that the pipeline did not speed up (velocidade.h, VelMedidor) despite
// the platform's "ok": the backend now behaves as after a refusal (suportada = 0, atual = 100)
// and returns the pipeline to 1x.
void video_velocidade_recusada(void);
// 1 = the speed is NOT possible NOW, with a known reason: the audio goes out in passthrough
// to the receiver (Android: ExoPlayer does not change the timing of an EAC3/AC3 stream it
// does not decode). The line is shown faded, with the reason.
int  video_velocidade_bloqueada(void);

void video_encerrar(void);

// ONLY ON THE MAC (captures tests/*_shot.c): the pipeline stub responds with whatever is here
// (tracks, size, HDR, Atmos, buffer) so the player screens are drawn with data from a "real"
// video. Zeroed (the default) is the same silent stub as always. On the TV targets this
// function does not exist.
#if defined(__APPLE__) || defined(NV_LINUX_DESKTOP)
typedef struct {
  int nAudio, nLeg, audioAtual, legAtual;
  VideoFaixa audio[8], leg[8];
  int largura, altura, atmos, dv;
  char hdr[16];
  int pronto, reconectando;
  unsigned bufferandoMs;
  double pos, duracao, bufferFim;
  int dts;           // VIDEO_DTS_* que video_dts_estado devolve
  int aceita;               // video_tocar devolve isto (1 = o player tem video)
  int tocando, iniciando;   // video_tocando / video_iniciando
  int dvCandidato;          // video_dv_candidato
  VideoDvFase dvFase;       // video_dv_fase
} VideoSimulacao;
// Captures/tests: what video_dv_tela and video_dv_recusar received (call count and last
// value), to prove the silence and the HDR10 choice.
int video_simulado_dv_tela(void);
int video_simulado_dv_recusas(void);
void video_simular(const VideoSimulacao *s);
#endif

// One-reply webOS LS2 request; callback runs on the GLib thread.
#if !defined(NV_TPK) && !defined(NV_ANDROID)
int video_luna(const char *uri, const char *payload, void (*callback)(const char *, void *), void *context);
#endif
#endif
