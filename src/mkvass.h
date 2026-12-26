// Embedded ASS subtitles in Matroska, read by HTTP Range and handed to the app overlay without downloading the film (#92, phase 3).
//
// WHY IT EXISTS. The LG uMS pipeline draws S_TEXT/ASS as running text: no position, no colour, and it swallows simultaneous events (the dialogue below and the sign above). The app already has an overlay that understands ASS (legenda.c + player.c), but it only received EXTERNAL files. What was missing was getting the TEXT of the track from inside the MKV that is already playing.
//
// HOW. The spike tests/spike_mkv_ass.py proved that ffmpeg and mkvmerge write one CuePoint PER BLOCK of the subtitle track, with CueRelativePosition. So: SeekHead -> Cues (usually at the END of the file) -> CuePoints of the track -> one small Range per block. Measured cost: 0.07% of the bytes; the real cost is LATENCY (about 2 Ranges per line of speech), which is why collection is done AHEAD OF THE PLAYHEAD, within a window of MKVASS_JANELA_SEG seconds, with a cap on requests per second, and not all at once.
//
// NOT A DEMUXER. It decodes nothing. With the track index, it reads ONLY the bytes the index points to. WITHOUT a track index (mkvmerge --cues none, a remux that only indexes the video, CuePoint without CueRelativePosition) it SCANS the Clusters in windows, skipping the payload of the other tracks. That costs bandwidth, so it only enters this case and warns in the log (#92: before, it was a no-go and the track went back to the TV renderer, which flickers and cuts half the sentence).
//
// SIDECAR. When it finishes (or when it stops with what it has collected), the assembled ASS body goes to dados_dir()/mkvass-<hash of the url>.ass; on the next opening of the SAME URL it comes back from there without a single Range. A debrid URL that changes every session does not reuse it: that is the price of having no other identifier for the file.
//
// TIME. The Start of each event is the Cluster timestamp plus the block's relative time, in the Segment's TimestampScale (1 ms by default), counted from the START OF THE FILE. The player's posSeg comes from the uMS currentTime, which ALSO counts from the start of the file: the same origin the external SRT subtitle already uses and which works. There is no offset compensation: if a file ever starts in a Cluster with Timestamp != 0 and uMS reports 0 there, the drift appears the same way for the external SRT, and the "Delay" adjustment on the sheet is the remedy.
//
// SAMSUNG (Tizen): the AVPlay URL also feeds this collector. The overlay uses Range via XHR from rede.c; while collecting, the native track stays silent. If the server or file does not allow recoverable extraction, the module hands the track back to AVPlay as a fallback.
#ifndef NV_MKVASS_H
#define NV_MKVASS_H
#include "legenda.h"
#include <stddef.h>
// Local ASS snapshot with an index of >= 8000 points: never opens the network nor touches the overlay.
// Only returns an interval whose indexed points were ALL collected.
LegendaDocumento *mkvass_referencia(const char *url, uint64_t sessao,
                                    const int *excluidas, int nExcluidas);

// States. Those >= MKVASS_NOGO are terminal: the sheet shows the reason and lets the pipeline draw again.
enum {
  MKVASS_OCIOSO = 0,       // nada pedido
  MKVASS_PREPARANDO,       // lendo cabecalho e Cues
  MKVASS_COLHENDO,         // indice pronto, colhendo a frente do playhead
  MKVASS_COMPLETO,         // todos os blocos entregues (ou sidecar completo)
  MKVASS_NOGO = 10,
  MKVASS_NOGO_NAO_MKV = 10, // sem assinatura EBML (MP4, HTML de erro...)
  MKVASS_NOGO_SEM_RANGE,   // server returned the start of the file where we asked for the end
  MKVASS_NOGO_FAIXA,       // a faixa pedida nao e S_TEXT/ASS nem S_TEXT/SSA
  MKVASS_NOGO_SEM_INDICE,  // no Cues, or no CuePoint for the subtitle track
  MKVASS_NOGO_SEM_REL,     // CuePoints exist but without CueRelativePosition
  MKVASS_NOGO_REDE,        // Range falhou repetidamente (PASSAGEIRO: timeout, 5xx, 429, 403 com varias conexoes)
  MKVASS_NOGO_HTTP,        // o servidor RECUSOU de vez (404, 410, 401, 400, 416 no byte 0,
                           // 403 with a single connection), see mkvass_ultima_falha
  MKVASS_NOGO_RESTO        // o servidor recusou o RESTO de um Range cortado (0 bytes, #92
                           // v1.4.7): TRANSIENT, but with a long backoff (20, 30, 45, 60 s)
};

// Starts collecting track `numeroFaixa` (Matroska TrackNumber, the same `numero` as VideoFaixa) from `url`, on its own thread. Replaces any previous collection. Does NOT block.
void mkvass_iniciar(const char *url, int numeroFaixa);
// Tizen variant: uses the subtitleTrack ordinal published by AVPlay and resolves it to a TrackNumber by reading Tracks before querying the CuePoints.
void mkvass_iniciar_ordinal(const char *url, int ordinalFaixa);

// Call ONCE PER FRAME with the player position: this is what moves the collection window. Cheap: it only compares and wakes the thread when the position has moved.
void mkvass_passo(double posSeg);
// How much VIDEO buffer there is ahead of the playhead, in seconds; negative = unknown. Only the SCAN uses it: below 20 s it pauses, so as not to compete with the video for the connection. Call together with mkvass_passo.
void mkvass_folga(double segundosAFrente);

// New attempt for the SAME url and track as the last request, after a transient no-go (see mkvass_recuo_ms). The document already on the overlay stays on screen: the first delivery of the new thread is an update, not a load from scratch, as long as the subtitle is still of the same generation.
void mkvass_retomar(void);
// Casa (2026-12-17): the player's own download got HTTP 429 from the video host (GitHub #11, TorBox).
// For `ms` milliseconds the subtitle reader keeps ONE extra connection, so both together stay under
// the host's per-user connection limit.
void mkvass_freio_externo(long ms);
// Same, for when the TV is drawing FOR NOW (faixas.c): the thread does NOT deliver what it already had (partial sidecar), only from the first NEW block, or from the end of the track. Without this the overlay reconnected with the old text on top of the TV's subtitle until the network really came back.
void mkvass_retomar_segurando(void);

// FALLBACK POLICY FOR THE TV. Receives the no-go, how many attempts have already been made on this track choice, and how many times the Range has already been refused. Returns the backoff in ms before trying again, or 0 when the track should go back to the TV FOR GOOD.
//   TRANSIENT (network, timeout, 5xx, CDN throttling, Range refused once):
//     2, 5, 15, 30 s and then 60 s, WITHOUT ATTEMPT LIMIT (#92: three consecutive failures used to return the track to the TV forever, with "network failure").
//   OTHER REFUSAL (MKVASS_NOGO_RESTO): 20, 30, 45 and then 60 s. The server that refused to continue a cut Range refuses again 2 s later.
//   DEFINITIVE (not MKV, codec not ASS, no index, Range refused again, definitive HTTP refusal): 0.
// The caller (faixas.c) keeps the app overlay for the first MKVASS_TENTATIVAS_OVERLAY attempts; from then on the TV draws FOR NOW and the app keeps trying in the background. When an attempt delivers again, the track goes back to the overlay.
#define MKVASS_TENTATIVAS_OVERLAY 2
long mkvass_recuo_ms(int estado, int falhas, int recusasRange);
// Quantas pausas de "CDN pediu calma" (429/5xx/timeout) o modulo ja fez. Testes.
long mkvass_pausas_cdn(void);

// LATERAL PREFETCH: header, Tracks, fonts and Cues on their own thread while the video plays. 12 s window by the playhead, preserved after adoption; the thread parks for 250 ms when there are no blocks in the window. The video never waits for this phase. CDN refusals follow the existing backoff/fallback.
//
// `escolher` receives the subtitle languages of the file IN THE ORDER OF the TrackEntry (the same as the ordinal) and returns the ordinal to collect, or -1. If the chosen one is not ASS/SSA or accepted plain text, or nothing matches, the thread ends after the header (one Range).
// `fracInicio` (0..1) is where the player will resume, as a fraction of the duration: the prefetched window starts there (the duration comes from the file's own Info).
//
// The thread does NOT DELIVER to the overlay while nobody adopts it: when faixas.c calls mkvass_iniciar_ordinal with the SAME url and the SAME ordinal, the live thread is ADOPTED (nothing is requested again) and the first delivery goes out at once. A different track, mkvass_parar or another url end the prefetch.
// Returns 1 if the prefetch started.
#ifndef MKVASS_PREBUSCA_MS
#define MKVASS_PREBUSCA_MS 4000
#endif
typedef int (*MkvassEscolher)(const char *const *idiomas, int n);
int  mkvass_prebuscar(const char *url, MkvassEscolher escolher, double fracInicio);
// Independent prefetch of the next episode. Collects through the same parser, with the same limits and cap on Ranges, without changing the current track or fonts. The choice context is copied (up to 4096 bytes); use self-contained bytes, no borrowed pointers. Create/phase/adopt/cancel belong to the UI thread.
typedef struct MkvassPreparo MkvassPreparo;
typedef int (*MkvassEscolherCom)(const char *const *idiomas, int n, const void *contexto);
MkvassPreparo *mkvass_preparo_criar(const char *url, MkvassEscolherCom escolher,
                                  const void *contexto, size_t tamanhoContexto,
                                  double fracInicio);
int mkvass_preparo_fase(MkvassPreparo *preparo);
// Only after closing the previous video. URL and fraction must be the ones that were captured. Success consumes the handle (NULL) and keeps the worker, header, fonts and collected blocks; the choice by ordinal adopts as always. Failure keeps the handle for cancellation/fallback. Never waits on HTTP.
int mkvass_preparo_adotar(MkvassPreparo **preparo, const char *url, double fracInicio);
void mkvass_preparo_cancelar(MkvassPreparo **preparo);

// 0 = no prefetch; 1 = running; 2 = finished (ready, gave up, or there was no ASS track to collect). Diagnostics only; does not hold up the video.
int  mkvass_prebusca_fase(void);
// Copy of the START of the file that the prefetch read (the same stretch where the header probe looks for Tracks), so that the video.c probe does not ask the network again while the video is playing. 1 if there was one; *buf belongs to the caller. With buf or n NULL it only answers whether there is one, without copying.
int  mkvass_cabecalho(const char *url, unsigned char **buf, long *n);
// Is the video pipeline holding the URL open? Diagnostics for #92: every Range failure says whether it happened "with video open" or "before the video", so the next log entry separates "the CDN refuses while the video plays" from the rest.
void mkvass_video_aberto(int aberto);

// The last Range failure of the current collection: HTTP code (0 = no response) and libcurl's (28 = timeout; 0 on Tizen). For the log and the drop warning.
void mkvass_ultima_falha(int *http, int *curl);

// Stops the collection and writes the partial sidecar with what has already arrived. Does NOT block: the thread ends on its own (it may be in the middle of a Range).
void mkvass_parar(void);

int  mkvass_estado(void);
// #269: also accept PLAIN TEXT tracks (S_TEXT/UTF8 and S_TEXT/WEBVTT), delivered to the overlay as SubRip (the app's style applies, as with the external file). Default 1 (#421), including in the prefetch: LG and .tpk use the app's Settings. Android keeps default 0: Media3 already delivers the text to the overlay. Can be switched off for tests or consumers that only need ASS.
void mkvass_aceitar_texto(int sim);
// Faixas de imagem (S_HDMV/PGS): colhe os blocos e decodifica para o imgsub.
void mkvass_aceitar_imagem(int sim);
// 1 when the state is one of the no-go states.
int  mkvass_nogo(void);
// 1 when the collection is by SCANNING the Clusters (the index did not point to the track's blocks: no CuePoint for it, or no CueRelativePosition). Costs bandwidth; the sheet says so next to the track.
int  mkvass_varredura(void);
// 1 enquanto ha fio de colheita vivo (o teste espera por isto).
int  mkvass_ocupado(void);

// Telemetry: Ranges made, bytes downloaded, blocks collected and total indexed blocks. Any pointer may be NULL. `colhidos` counts what has been collected SO FAR: with the body in a window (#384, a track that does not fit whole) the blocks that left the body still count, so the number only grows, and it can exceed `total` after several seeks.
void mkvass_estatisticas(long *pedidos, long *bytes, int *colhidos, int *total);

#endif
