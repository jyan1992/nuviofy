#include "mediaurl.h"
#include "mkvass.h"

#include "rede.h"
#include "legenda.h"
#include "assrender.h"
#include "dados.h"
#include "imgsub.h"
#include "pgs.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <math.h>
#include <limits.h>

// --- parametros --------------------------------------------------------------

// How far AHEAD of the playhead to collect. 90 s, the top of the band the spike
// suggested (60-90): it covers a short forward seek without waiting, and still
// keeps the request queue small.
#ifndef MKVASS_JANELA_SEG
#define MKVASS_JANELA_SEG 90.0
#endif
// Blocks that STARTED before this, behind the playhead, still get in: a long
// speech or an 8 s sign that began before the seek has to appear.
#define MKVASS_ATRAS_SEG 8.0
#define MKVASS_LATERAL_SEG 12.0
// Cap on Ranges per wall-clock second. The network thread competes with the
// pipeline for the SAME connection/server (see the 320 KB note in mkv.c); 8 small
// requests per second are a fraction of what a video segment costs.
#ifndef MKVASS_RANGES_POR_SEG
#define MKVASS_RANGES_POR_SEG 3
#endif
// Two blocks of the SAME Cluster less than this far apart go out in one Range:
// downloading 64 KB of video in the middle costs less than an extra round-trip
// on the TV.
#define MKVASS_JUNTAR      (256L * 1024)
// First read of the file: SeekHead, Info and Tracks live in the first KBs in
// everything ffmpeg and mkvmerge produce. If the SeekHead points elsewhere, the
// element is fetched where it says.
#define MKVASS_CAB         (16L * 1024)
// In the PRE-FETCH (before the video, no connection contention) the first read is
// bigger: 64 KB usually brings Tracks, Chapters and the small fonts, and the same
// chunk serves the probe in video.c (mkvass_cabecalho) without another request
// over the network while the video plays.
#define MKVASS_CAB_PRE     (64L * 1024)
// How much MEDIA the pre-fetch collects before releasing the video: the first
// 2.5 min from where the player will start. The rest comes in the background, as
// always.
#ifndef MKVASS_PREBUSCA_SEG
#define MKVASS_PREBUSCA_SEG 150.0
#endif
// Window per block: BlockGroup header + the line. A fansub speech is 60-200 bytes;
// 512 leaves room and avoids a second Range to complete it.
#define MKVASS_BLOCO       512L
// Cap on the Cues element. A 3 h film with a cue per subtitle block and per video
// keyframe stays at a few hundred KB.
#define MKVASS_CUES_MAX    (4L * 1024 * 1024)
#define MKVASS_CUES_1      (256L * 1024)
// Cap on the INDEX (points) and on the BODY (collected text). These are different
// things, and treating them as one was #384: the index stopped at 8000 points
// ("the same cap as legenda.c, more than this the overlay does not accept") and,
// in an anime with karaoke and frame-by-frame signs, the 8000 ran out together
// with the opening: from there to the end of the episode there was no speech, and
// collection still closed as "completo: 8000/8000". A point costs ~40 bytes: the
// index covers the WHOLE track (Cues has its own cap, MKVASS_CUES_MAX, which does
// not even reach that many points). What has to fit in the TV's memory is the
// body, and that one stays in the playhead WINDOW once it passes
// MKVASS_CORPO_ALTO (see despejar).
#ifndef MKVASS_MAX_PONTOS
#define MKVASS_MAX_PONTOS  200000
#endif
#ifndef MKVASS_CORPO_MAX
#define MKVASS_CORPO_MAX   (16L * 1024 * 1024)
#endif
// The WHOLE track is collected in the background only up to this many points: the
// old index cap, that is, exactly what 2.0.2 already collected. Above that, the
// track is collected ONLY in the playhead window, from the first block: #384 must
// not become #308/#385 (the side reader asking the debrid CDN for too many Ranges,
// which brakes it and brings the VIDEO down). A 20-thousand-block track in the
// background would mean thousands of Ranges nobody asked to see.
#ifndef MKVASS_PONTOS_INTEIRA
#define MKVASS_PONTOS_INTEIRA 8000
#endif
// Above this, the body stops being "the whole track" and becomes the window. The
// margin up to MKVASS_CORPO_MAX is for the group that is arriving.
#ifndef MKVASS_CORPO_ALTO
#define MKVASS_CORPO_ALTO  (MKVASS_CORPO_MAX / 4 * 3)
#endif
// What the eviction tries to keep around the playhead; it shrinks (down to
// MKVASS_ATRAS_SEG behind and MKVASS_URGENTE_SEG ahead) while what remains goes
// past half of MKVASS_CORPO_ALTO.
#define MKVASS_MANTER_ATRAS_SEG  30.0
#define MKVASS_MANTER_FRENTE_SEG (2.0 * MKVASS_JANELA_SEG)
// Two points closer together than this are not separated by the eviction cut: the
// body line stores the start in centiseconds, and the cut is only exact (no line
// ends up on the wrong side of its point) with a margin between them.
#define MKVASS_DESPEJO_FOLGA_SEG 0.025
// Consecutive Range failures before giving up (NOGO_REDE). Between one and the next
// the thread BACKS OFF (0.5, 1, 2, 4 s): before it was a fixed 500 ms, and five
// requests in 2.5 s against a CDN that had just refused a connection only repeated
// the refusal. NOGO_REDE is not the end: faixas.c tries again with back-off, with
// no limit, while the track stays selected (see mkvass_recuo_ms).
#define MKVASS_FALHAS_MAX  5
// Pause after the CDN asked for calm (#308) and back-off between failures: only the
// tests shorten it (-D); on the TV they are 10 s (doubling up to 60 s) and 0.5 s
// (up to 8 s).
#ifndef MKVASS_PAUSA_CDN_INI_MS
#define MKVASS_PAUSA_CDN_INI_MS 10000L
#endif
#ifndef MKVASS_PAUSA_CDN_MAX_MS
#define MKVASS_PAUSA_CDN_MAX_MS 60000L
#endif
#ifndef MKVASS_RECUO_INI_MS
#define MKVASS_RECUO_INI_MS 500L
#endif
#ifndef MKVASS_RECUO_MAX_MS
#define MKVASS_RECUO_MAX_MS 8000L
#endif
static long pausasCdn;   // quantas pausas de CDN o modulo ja fez (testes)
// #385: the mkvass threads are SIDE reads relative to the video (rede_lateral).
// Weak: tests that swap rede.c for a local transport do not need to define it.
__attribute__((weak)) void rede_lateral(int sim) { (void)sim; }
// Connection that never even opened (curl 6, 7, 35): the CDN node refused, vanished
// or dropped the handshake. Same family as the "CDN asked for calm" of #308.
static int conexaoRecusada(int e) { return e == 6 || e == 7 || e == 35; }
// Smaller window for the scan, after deadline overruns: each overrun cuts the
// window in half, down to here. 64 KB still covers the header of a Cluster and
// dozens of subtitle blocks.
#define MKVASS_VARRE_CH_MIN (64L * 1024)
// Duration when the block has no BlockDuration (SimpleBlock). Rare in subtitles
// (ffmpeg and mkvmerge write BlockGroup), but a value is better than a zero-second
// event that never shows.
#define MKVASS_DUR_PADRAO  3.0
// Speech that starts up to this far ahead of the playhead is URGENT: the batch goes
// to the overlay as soon as it arrives, without waiting for the pass (which costs
// 1-2 s because of the Range cap). With the flicker-free delivery
// (legenda_atualizar_corpo) this is cheap.
#define MKVASS_URGENTE_SEG 20.0
// Outside the urgent case, one delivery at most every this much: each delivery
// reparses the whole body (legenda.c and libass).
#define MKVASS_ENTREGA_MS  2000L
// With the body in a window (#384) the document is MBs and collection never ends:
// it follows the playhead, one Cluster per second of film. Delivering on every pass
// would mean reparsing those MBs once a second for the whole episode. Outside the
// urgent case, delivery waits this long: what was collected is more than
// MKVASS_URGENTE_SEG from the playhead, so it arrives with margin.
#ifndef MKVASS_ENTREGA_JANELA_MS
#define MKVASS_ENTREGA_JANELA_MS 10000L
#endif
// Ranges IN PARALLEL. Measured on the C9 with the Debridio source (23/09): ~1.2 s
// per Range, whatever the size. One at a time collected a speech every 1.2 s, and
// the 90 s window took 49 s. Three extra connections (the pipeline already uses one
// or two) triple the pace without competing for bandwidth: each request is ~1 KB.
#ifndef MKVASS_PARALELOS
#define MKVASS_PARALELOS   3
#endif
#define MKVASS_PREBUSCA    8
// SCAN (#92, webOS 25): when the index has NO CuePoint for the subtitle track
// (mkvmerge --cues none, a remux that only indexes the video) or has them without
// CueRelativePosition, the block can only be found by reading the Cluster. Instead
// of giving up and handing the track to the TV renderer (the "flicker and cut half
// the sentence"), the module SCANS the Clusters: windows of MKVASS_VARRE_CH bytes,
// skipping over the video/audio payload that goes past the window (the next request
// starts at the end of the block, without downloading it). This costs bandwidth: it
// downloads a good part of the file, not 0.07%, so it only applies when the index
// is not usable, and it writes a log line. 512 KB is the compromise between
// round-trips (~1.2 s each on the C9) and MKVASS_RANGES_POR_SEG: at most 4 MB/s of
// extra reading.
#define MKVASS_VARRE_CH    (512L * 1024)
// Cap on one track block read whole during the scan. A speech in ASS is a few dozen
// bytes; a vector drawing, a few KB. More than this is video whose track number
// matches by coincidence.
#define MKVASS_VARRE_BLOCO (1L * 1024 * 1024)
// SCAN WINDOW, in seconds of media ahead of the playhead. This is what limits the
// traffic: without an index, each second of window costs a second of VIDEO in
// bytes, not a few speeches; on a 1.4 GB MKV, scanning everything would double the
// playback traffic. The scan NEVER leaves the window: when it ends, the thread
// sleeps until the playhead moves, and a seek restarts it at the new position.
// (The tests compile with a smaller value to prove the ratio.)
#ifndef MKVASS_VARRE_JANELA_SEG
#define MKVASS_VARRE_JANELA_SEG 120.0
#endif
// Behind the playhead: the Cluster that contains the position always goes in;
// beyond it, only what was left behind recently (short backward seek).
#define MKVASS_VARRE_ATRAS_SEG 30.0
// Minimum margin of the VIDEO buffer for the scan to request bytes. Below this it
// pauses: video has priority over subtitles on the same connection. The player
// reports it (mkvass_folga); without information (Tizen, which only gives a
// percentage) there is no pause.
#define MKVASS_VARRE_FOLGA_SEG 20.0
// Scanned stretches kept in the NO Cues AT ALL mode (so the bitrate jump does not
// reread what has already come in).
#define MKVASS_COB 32

// --- EBML --------------------------------------------------------------------
//
// The same readers as mkv.c, repeated here on purpose: mkv.c is "header only" by
// contract, and including its .c to share three static functions would tie the two
// modules together by the worst side. They are twenty lines.

static int larguraDe(unsigned char b) {
  int i;
  for (i = 0; i < 8; i++) if (b & (0x80 >> i)) return i + 1;
  return 0;
}

static unsigned long lerId(const unsigned char *p, long resta, int *usou) {
  int w, i; unsigned long v = 0;
  if (resta < 1) return 0;
  w = larguraDe(p[0]);
  if (w < 1 || w > 4 || resta < w) return 0;
  for (i = 0; i < w; i++) v = (v << 8) | p[i];
  *usou = w;
  return v;
}

// FILE POSITION: 64 bits even on the 32-bit ARM (#269). `long` is 32 bits on the TV
// (webOS and .tpk are ARMv7): the Segment of a 4K remux goes past 2 GiB, and lerTam
// refused it ("not MKV", HTTP 0), and the SeekHead and Cues positions beyond 2 GiB
// wrapped around. Sizes INSIDE a buffer stay `long` (nothing in memory goes past
// 2 GiB).
typedef long long Off;

// Element size that can go past 2 GiB (the Segment). -1 invalid, -2 unknown.
static Off lerTam64(const unsigned char *p, long resta, int *usou) {
  int w, i, todosUm = 1; unsigned long long v;
  if (resta < 1) return -1;
  w = larguraDe(p[0]);
  if (w < 1 || w > 8 || resta < w) return -1;
  v = p[0] & (0xFF >> w);
  if ((unsigned char)(p[0] & (0xFF >> w)) != (unsigned char)(0xFF >> w)) todosUm = 0;
  for (i = 1; i < w; i++) { if (p[i] != 0xFF) todosUm = 0; v = (v << 8) | p[i]; }
  *usou = w;
  if (todosUm) return -2;
  if (v > (unsigned long long)LLONG_MAX) return -1;
  return (Off)v;
}

// -1 invalido, -2 tamanho desconhecido.
static long lerTam(const unsigned char *p, long resta, int *usou) {
  int w, i, todosUm = 1; unsigned long long v;
  if (resta < 1) return -1;
  w = larguraDe(p[0]);
  if (w < 1 || w > 8 || resta < w) return -1;
  v = p[0] & (0xFF >> w);
  if ((unsigned char)(p[0] & (0xFF >> w)) != (unsigned char)(0xFF >> w)) todosUm = 0;
  for (i = 1; i < w; i++) { if (p[i] != 0xFF) todosUm = 0; v = (v << 8) | p[i]; }
  *usou = w;
  if (todosUm) return -2;
  if (v > LONG_MAX) return -1;
  return (long)v;
}

// Vint of DATA (the track number in the Block): mask removed, without the "unknown"
// case.
static long long lerVint64(const unsigned char *p, long resta, int *usou) {
  int w, i; unsigned long long v;
  *usou = 0;
  if (resta < 1) return -1;
  w = larguraDe(p[0]);
  if (w < 1 || w > 8 || resta < w) return -1;
  v = p[0] & (0xFF >> w);
  for (i = 1; i < w; i++) v = (v << 8) | p[i];
  *usou = w;
  return (long long)v;
}

static long lerVint(const unsigned char *p, long resta, int *usou) {
  long long v = lerVint64(p, resta, usou);
  return v < 0 || v > LONG_MAX ? -1 : (long)v;
}

static unsigned long lerUint(const unsigned char *p, long n) {
  unsigned long v = 0; long i;
  if (n < 1 || n > 8) return 0;
  for (i = 0; i < n; i++) v = (v << 8) | p[i];
  return v;
}

// Position (SeekPosition, CueClusterPosition): 64 bits, -1 when it does not fit.
static Off lerPos(const unsigned char *p, long n) {
  unsigned long long v = 0; long i;
  if (n < 1 || n > 8) return -1;
  for (i = 0; i < n; i++) v = (v << 8) | p[i];
  return v > (unsigned long long)LLONG_MAX ? -1 : (Off)v;
}

// Iterates the children of an element: each call returns the id, a pointer to the
// data and the size; 0 when it is finished or when something does not close.
typedef struct { const unsigned char *p; long n, o; } Iter;
static int proximo(Iter *it, unsigned long *id, const unsigned char **dados, long *tam) {
  int ui = 0, ut = 0; long t;
  if (it->o >= it->n) return 0;
  *id = lerId(it->p + it->o, it->n - it->o, &ui);
  if (!*id) return 0;
  t = lerTam(it->p + it->o + ui, it->n - it->o - ui, &ut);
  if (t < 0) return 0;
  it->o += ui + ut;
  if (t > it->n - it->o) return 0;
  *dados = it->p + it->o; *tam = t;
  it->o += t;
  return 1;
}

#define ID_EBML        0x1A45DFA3UL
#define ID_SEGMENT     0x18538067UL
#define ID_SEEKHEAD    0x114D9B74UL
#define ID_SEEK        0x4DBBUL
#define ID_SEEKID      0x53ABUL
#define ID_SEEKPOS     0x53ACUL
#define ID_INFO        0x1549A966UL
#define ID_TSSCALE     0x2AD7B1UL
#define ID_TRACKS      0x1654AE6BUL
#define ID_TRACKENTRY  0xAEUL
#define ID_TRACKNUMBER 0xD7UL
#define ID_TRACKTYPE   0x83UL
#define ID_CODECID     0x86UL
#define ID_CODECPRIV   0x63A2UL
#define ID_CUES        0x1C53BB6BUL
#define ID_CUEPOINT    0xBBUL
#define ID_CUETIME     0xB3UL
#define ID_CUETRACKPOS 0xB7UL
#define ID_CUETRACK    0xF7UL
#define ID_CUECLUSTER  0xF1UL
#define ID_CUERELPOS   0xF0UL
#define ID_CLUSTER     0x1F43B675UL
#define ID_TIMESTAMP   0xE7UL
#define ID_BLOCKGROUP  0xA0UL
#define ID_BLOCK       0xA1UL
#define ID_BLOCKDUR    0x9BUL
#define ID_SIMPLEBLOCK 0xA3UL
#define ID_ATTACHMENTS 0x1941A469UL
#define ID_ATTACHEDFILE 0x61A7UL
#define ID_FILENAME     0x466EUL
#define ID_FILEMIMETYPE 0x4660UL
#define ID_FILEDATA     0x465CUL

// --- estado ------------------------------------------------------------------

typedef struct {
  Off           cluster;   // ABSOLUTE position of the Cluster element in the file
  long          rel;       // CueRelativePosition: counted from the Cluster's DATA
  unsigned long tempo;     // CueTime, em unidades de TimestampScale
  unsigned char colhido;   // 0 no; 1 yes; 2 gave up (block does not match)
  Off           cursor;    // scan: where to resume (absolute position; 0 = from the start)
  double        cursorTs;  // media time of the Cluster at the cursor (-1 = unknown). While
                           // it is past the window, the thread sleeps WITHOUT touching the network.
} Ponto;

// Scan with no Cues at all: stretch already read, in bytes and in media time.
typedef struct { Off b0, b1; double t0, t1; } Cob;
// Byte window of the scan: [ini, ini+n) of the file, in a single buffer. `eof`: the
// server returned less than requested with no known end.
typedef struct { unsigned char *p; Off ini; long n; int eof; } Janela;

// Header cache for the last Clusters visited: header width (id + size) and
// Timestamp. Blocks come in time order, so the Clusters repeat in sequence: a small
// ring solves it.
#define CL_CACHE 16
typedef struct { Off pos; int hdr; unsigned long ts; int temTs; } ClCache;

typedef struct {
  char *nome;
  unsigned char *dados;
  long tam;
} FonteMkv;

struct MkvassPreparo {
  pthread_mutex_t trava;
  pthread_cond_t  sinal;
  char     url[NV_MEDIA_URL_MAX];       // mesmo limite de Stream.url e video_url_atual
  int      faixa;
  unsigned geracao;
  int      estado;
  double   pos;
  int      vivos;          // fios de colheita vivos (o novo espera o velho)
  int      parar;
  long     pedidos, bytes;
  int      nPontos, nColhidos;
  int      varredura;      // 0 pelo indice; 1 varrendo Clusters (ver MKVASS_VARRE_CH)
  double   folga;          // buffer de video a frente (s); < 0 = desconhecido
  unsigned fontesLegG;     // generation of the subtitle in which the MKV's sources came in (0 = none)
  // WHAT THE URL TAUGHT, kept between the attempts (mkvass_retomar) of the SAME url and
  // track; a new request resets it. `urlFinal`: the address after redirects, resolved
  // ONCE ("" = not resolved, or the same). `paralelos`: extra connections the server
  // accepts (drops to 1 at the first brake). `varreCh`: scan window (halved at each
  // missed deadline). `ultHttp`/`ultCurl`: the last failure, for the log and the
  // warning.
  char     urlFinal[NV_MEDIA_URL_MAX];
  int      paralelos;
  long     varreCh;
  int      ultHttp, ultCurl;
  // PRE-FETCH (see mkvass_prebuscar). `prebusca`: this generation's thread collects
  // WITHOUT delivering, waiting to be adopted. `prebuscaFase`: 0 nothing, 1 running,
  // 2 done (the player releases the video). `prebuscaOrdinal`: the track the thread
  // chose from the header (-1 = not yet). `adotar`/`adotarLegG`: the adoption request
  // from faixas.c, and the subtitle generation the thread now delivers to.
  int      prebusca, prebuscaFase, prebuscaOrdinal, adotar;
  int      lateral;        // conserva pacing nas retomadas de rede
  unsigned adotarLegG;
  int      videoAberto;     // the pipeline has the url (mkvass_video_aberto)
  // Start of the file read by the pre-fetch, for the probe (mkvass_cabecalho).
  unsigned char *cab;
  long     cabN;
  char     cabUrl[NV_MEDIA_URL_MAX];
  LegendaDocumento *referencia;
  char refUrl[NV_MEDIA_URL_MAX];
  int refFaixa;
  unsigned referencias;
  int isolado;
  void (*destruir)(MkvassPreparo *);
  void *contextoEscolha;
  size_t tamanhoContexto;
  MkvassEscolherCom escolherCom;
  double fracPreparo;
};

static MkvassPreparo estadoInicial = {
  .trava = PTHREAD_MUTEX_INITIALIZER, .sinal = PTHREAD_COND_INITIALIZER,
  .estado = MKVASS_OCIOSO, .folga = -1.0, .referencias = 1
};
static pthread_mutex_t ativoTrava = PTHREAD_MUTEX_INITIALIZER;
static MkvassPreparo *estadoAtivo = &estadoInicial;
// Keeps the name used by the tests that include this file. The API and the workers
// below always hold their owner; they do not follow this mutable pointer.
#define S (*estadoAtivo)

static MkvassPreparo *reterEstado(MkvassPreparo *s) {
  __atomic_add_fetch(&s->referencias, 1, __ATOMIC_RELAXED);
  return s;
}
static void destruirEstado(MkvassPreparo *s) {
  free(s->cab);
  legenda_documento_liberar(s->referencia);
  free(s->contextoEscolha);
  if (s == &estadoInicial) {
    s->cab = NULL; s->cabN = 0; s->referencia = NULL; s->contextoEscolha = NULL;
    return;
  }
  pthread_cond_destroy(&s->sinal);
  pthread_mutex_destroy(&s->trava);
  free(s);
}
static void soltarEstado(MkvassPreparo *s) {
  void (*destruir)(MkvassPreparo *);
  if (!s || __atomic_sub_fetch(&s->referencias, 1, __ATOMIC_ACQ_REL)) return;
  destruir = __atomic_load_n(&s->destruir, __ATOMIC_ACQUIRE);
  if (destruir) destruir(s);
}
static MkvassPreparo *reterAtivo(void) {
  MkvassPreparo *s;
  pthread_mutex_lock(&ativoTrava);
  s = reterEstado(estadoAtivo);
  pthread_mutex_unlock(&ativoTrava);
  return s;
}
static int estadoDe(MkvassPreparo *s) {
  int e;
  pthread_mutex_lock(&s->trava); e = s->estado; pthread_mutex_unlock(&s->trava);
  return e;
}
static void pararEstado(MkvassPreparo *s) {
  pthread_mutex_lock(&s->trava);
  if (s->vivos > 0) s->parar = 1;
  s->prebusca = 0; s->adotar = 0;
  if (s->prebuscaFase == 1) s->prebuscaFase = 2;
  if (s->estado != MKVASS_COMPLETO && s->estado < MKVASS_NOGO) s->estado = MKVASS_OCIOSO;
  s->pos = 0.0;
  pthread_cond_broadcast(&s->sinal);
  pthread_mutex_unlock(&s->trava);
}

// Everything below belongs to the THREAD: only the collection thread touches it,
// without a lock.
typedef struct {
  MkvassPreparo *dono;
  unsigned g;
  char     url[sizeof S.url];
  int      faixa;
  Off      segIni;         // where the Segment's data begins
  unsigned long escala;    // TimestampScale (ns por unidade)
  Off      posTracks, posCues, posInfo;   // absolutas; -1 = SeekHead nao disse
  Off      posAttachments;
  Off      posSeek2;       // SeekHead that the first one points to (mkvpropedit); -1 none
  int      seekHeadVisto;
  Off      segFim;         // fim do Segment (absoluto); -1 = tamanho desconhecido
  Off      primeiroCluster;// position of the first Cluster; -1 = not seen yet
  // SCAN (see MKVASS_VARRE_CH): the `pontos` stop being blocks and become Clusters to
  // scan (rel = -1). `varreEncadeia`: the list came from the VIDEO's index and a
  // Cluster may be missing between two points, so the scan follows from one point to
  // the next point's Cluster; 0 = the list came from the track itself (no
  // CueRelativePosition) and each listed Cluster is enough.
  long     pausaMs;        // pausa atual apos freio do CDN (0 = nenhuma); dobra ate 60 s
  int      varredura, varreEncadeia;
  // NO Cues AT ALL mode (varreInteira): a single stretch, read by a cursor inside the
  // window; a seek far away jumps by bitrate (varreDur comes from Info) and
  // resynchronizes at the next Cluster; `cob` stores what has already been read.
  int      varreInteira, varreSaltou;
  double   varreDur;       // Duration of the Segment, in seconds (0 = not given)
  double   varreTs;        // time of the last Cluster seen by the scan (-1 = none)
  Cob      cob[MKVASS_COB];
  int      nCob;
  Janela   jan;            // janela da varredura, viva entre trechos
  Ponto   *pontos;
  int      nPontos, nColhidos;
  char    *corpo;          // cabecalho ASS + linhas Dialogue: colhidas (ou SRT, ver `texto`)
  // #421: PLAIN TEXT track (S_TEXT/UTF8, S_TEXT/WEBVTT). The body is SubRip: the overlay
  // draws it with the app's style, same as an external subtitle (which works on the
  // same TV).
  int      texto;
  // IMAGE subtitle (S_HDMV/PGS): `imagem` uses the empty body only so the overlay
  // recognizes the owner (`texto` also stays set and diverts the sidecar and the
  // eviction). The blocks wait in `pend` (raw bytes, small) until adoption, and become
  // bitmaps in imgsub in entregarImagens. `durCerta`: the block carried a
  // BlockDuration; without it the frame stays on screen until the next one.
  int      imagem, durCerta;
  Pgs     *pgs;
  struct PendImg { double ini, fim; unsigned char *b; long n; } *pend;
  int      nPend, capPend;
  size_t   bytesPend;
  int      refInvalida; // forced, letreiro, comentario ou faixa codificada
  size_t   corpoTam, corpoCap;
  ClCache  cl[CL_CACHE];
  int      clProx;
  char     sidecar[64];
  char     sidecarFontes[80];
  int      falhas;         // Ranges falhados seguidos
  // WHY IT FAILED (#92). `urlOrig`: the url requested (the player's); `url` can be the
  // final address after redirects. `ultSt`/`ultErro`: HTTP and libcurl of the last
  // failed Range. `definitivo`: the HTTP of a refusal that does not pass by trying
  // again (404, 410, 401, 400, 416 at byte 0, 403 with a single connection): becomes
  // MKVASS_NOGO_HTTP. `freios`: CDN brakes seen (429, 503, 403). `reresolveu`: the
  // final url has already been swapped back to the original once (expired link).
  char     urlOrig[sizeof S.url];
  int      ultSt, ultErro, definitivo, freios, reresolveu, paralelos;
  int      finalVisto;     // the final address was already read from a response
  long     varreCh;
  // CuePoint of the track whose block cannot be found by position: without
  // CueRelativePosition (rel = -1 since the index), or with one that does not fall in
  // a block of the track (it becomes -1 at collection). These points are collected by
  // reading the WHOLE Cluster (colherCluster): only inside the media window and with
  // buffer margin, like the scan, because each one costs a Cluster.
  int      semRel, relRuins;
  int      trechoSemCluster;   // colherCluster: o indice apontava para outra coisa
  double   folgaJan;           // S.folga copiada pelo laco (ver proximoPendente)
  int      sujo;           // corpo mudou desde a ultima entrega ao overlay
  // SUBTITLE GENERATION that this thread delivers to (legenda_geracao at the track
  // choice; the new one after the first load). A batch whose generation is no longer
  // the subtitle's comes from a track that left: discarded. `herdar`: a new attempt of
  // the SAME track (mkvass_retomar), which continues the document on screen without
  // reloading, if it is still of this generation.
  unsigned legG;
  int      herdar;
  // `segurar` (mkvass_retomar_segurando): does not deliver until nColhidos passes
  // `colhidosIni` (what the partial sidecar brought), or the track closes.
  int      segurar, colhidosIni;
  int      entregas;       // 0 = a proxima e a primeira (fontes + carga cheia)
  long     t0, ultEntrega; // ms monotonicos: pedido, ultima entrega
  long     refUltima; int refColhidos; // snapshot only when there was progress
  int      eventosEntregues, primeiraFala;
  double   posRef;         // playhead when the group was requested (measured)
  int      atrasados, perdidos, palpites, palpitesFalhos;
  long     redeMs, redeMaxMs, redeN;   // latencia dos Ranges (medida)
  struct Job *pre[MKVASS_PREBUSCA];     // pre-fetch: Ranges already requested from the pool
  struct Job *jobFontes;               // Attachments, lidos em segundo plano
  // 0 nothing; 1 header requested; 2 data requested; 3 done; 4 header DEFERRED;
  // 5 data DEFERRED (single connection: see buscarFontesAdiadas)
  int      fontesPasso;
  long     fontesCabN; Off fontesDadosIni;
  int      fontesRepetidas;             // pedidos de fontes refeitos apos falha de rede
  FonteMkv *fontes;
  int      nFontes;
  int      fontesCompletas;
  // PRE-FETCH: `prebusca` = not yet adopted (does not deliver); `escolher` decides the
  // ordinal by language; `fracIni` is where the player will start; `ordinal` is the
  // track chosen (-1 = none).
  int      prebusca, ordinal, lateral;
  MkvassEscolher escolher;
  MkvassEscolherCom escolherCom;
  const void *contextoEscolha;
  int independente;
  double   fracIni;
  // The server refused the rest of a cut Range (rede_resto_recusado): this attempt
  // stops and becomes MKVASS_NOGO_RESTO, with a long back-off in faixas.c.
  int      restoRecusado;
  int      fontesFalharam; // fontes anexadas indisponiveis: o libass usa as do app
  // #384: BODY IN A WINDOW. `janela`: the body has already gone past MKVASS_CORPO_ALTO
  // once and stopped keeping the whole track; from then on it is only collected around
  // the playhead (see despejar). `manterFrente`: how far ahead the last eviction
  // managed to keep. Collection does not go past this, otherwise it would download
  // what the next eviction throws away. `despejados`: points returned to the queue.
  // `despejoPos`: the playhead at the last eviction. `cheio`: not even the minimum
  // window fit; waits for the playhead to move. `indiceCortado`: the Cues had more
  // points than MKVASS_MAX_PONTOS. `corpoCortou`: a line did not fit in
  // MKVASS_CORPO_MAX and was lost. With either of the last two the track is NOT whole:
  // no "completo".
  int      janela, cheio, indiceCortado, corpoCortou;
  double   manterFrente, despejoPos;
  long     despejados, despejos;
} Fio;

// Threads built by the API always have an owner. The fallback only keeps the old
// tests that create synthetic Fio/Job with calloc/memset.
static MkvassPreparo *estadoDoFio(const Fio *f) {
  return f->dono ? f->dono : &estadoInicial;
}

// #269: see mkvass_aceitar_texto. Read by the thread in the header.
#ifdef NV_ANDROID
static volatile int aceitaTexto; // Media3 already delivers text to the overlay.
#else
static volatile int aceitaTexto = 1;
#endif
void mkvass_aceitar_texto(int sim) { aceitaTexto = sim ? 1 : 0; }
// Image subtitle (PGS) decoded here and drawn by the app: only the .tpk turns it on.
static volatile int aceitaImagem;
void mkvass_aceitar_imagem(int sim) { aceitaImagem = sim ? 1 : 0; }

static int minhaVez(const Fio *f) {
  int ok;
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  ok = (f->g == estadoDoFio(f)->geracao) && !estadoDoFio(f)->parar;
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  return ok;
}

// The thread's publications must check the generation INSIDE the same lock as the
// track switch. Checking with minhaVez() and writing afterwards leaves a window
// where the new request can be born while the old thread still overwrites its state.
static int definirEstadoSeAtual(Fio *f, int e) {
  int ok = 0;
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar) { estadoDoFio(f)->estado = e; ok = 1; }
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  return ok;
}

// State of the video pipeline, only for the log of failures (#92).
static const char *momentoVideo(const Fio *f) {
  int v;
  pthread_mutex_lock(&estadoDoFio(f)->trava); v = estadoDoFio(f)->videoAberto; pthread_mutex_unlock(&estadoDoFio(f)->trava);
  return v ? "com video aberto" : "antes do video";
}

// --- rede, com contagem e teto -----------------------------------------------

// Pre-fetch with the video still closed: no cap per second (see range).
static int foraDoTeto(const Fio *f) {
  int v;
  if (!f->prebusca) return 0;
  pthread_mutex_lock(&estadoDoFio(f)->trava); v = !estadoDoFio(f)->isolado && !estadoDoFio(f)->videoAberto; pthread_mutex_unlock(&estadoDoFio(f)->trava);
  return v;
}

static long agoraMs(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

// Casa (2026-12-17): brake set by the player's own download (mkvass_freio_externo). Read without a
// lock: a stale read costs one Range. 64-bit because a 32-bit long of milliseconds wraps after 24.8 days of uptime.
static volatile long long freioExternoAte;
static long long agoraMs64(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
}

void mkvass_freio_externo(long ms) {
  if (ms <= 0) return;
  freioExternoAte = agoraMs64() + ms;
  printf("[mkvass] o player recebeu HTTP 429 do host do video: 1 conexao extra por %ld s\n", ms / 1000);
  fflush(stdout);
}

static int freioExterno(void) { long long ate = freioExternoAte; return ate && agoraMs64() < ate; }

// Cap on Ranges per second: HOLDS the thread when the current second went over.
// Every request goes through here (range and the pool), so the cap applies to
// everything (header, Cues and blocks). Called by whoever IS GOING to request (the
// thread in range, the pool before each request): the cap applies to the instant the
// server receives the request.
static pthread_mutex_t vezTrava = PTHREAD_MUTEX_INITIALIZER;
static void esperarVez(void) {
  // SLIDING window: at most MKVASS_RANGES_POR_SEG starts in any 1 s (+50 ms of margin
  // for the request to reach the server). The per-second cut on the wall clock left 8
  // at the end of one second and 8 at the start of the next: 16 in one second as seen
  // by the server, with the pool threads.
  static long inicios[MKVASS_RANGES_POR_SEG]; static int prox;
  long agora, espera;
  pthread_mutex_lock(&vezTrava);
  agora = agoraMs();
  espera = inicios[prox] ? inicios[prox] + 1050L - agora : 0;
  if (espera > 0) { usleep((useconds_t)(espera * 1000L)); agora = agoraMs(); }
  inicios[prox] = agora ? agora : 1;
  prox = (prox + 1) % MKVASS_RANGES_POR_SEG;
  pthread_mutex_unlock(&vezTrava);
}

// --- Range pool ---------------------------------------------------------------
//
// Fixed threads, alive for the whole session: each keeps its own libcurl handle
// (rede.c: one handle per thread), and the TLS connection stays open between
// requests. A new thread per request would pay the handshake again for every speech.
typedef struct Job {
  MkvassPreparo *dono;
  char url[sizeof estadoInicial.url];
  Off  ini; long n;
  unsigned char *r; long tam, ms;
  int st, erro;               // HTTP e libcurl da resposta (ver rede_baixar_trecho_st)
  int resto;                  // rede_resto_recusado() of the pool thread, right after the request
  int semTeto;                // pre-fetch request: outside the per-second cap (see range)
  int estado;                 // 0 na fila, 1 baixando, 2 pronto
  unsigned g;                 // geracao de quem pediu (contabilidade)
  struct Job *prox;
} Job;
static pthread_mutex_t PT = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  PTem = PTHREAD_COND_INITIALIZER, PFeito = PTHREAD_COND_INITIALIZER;
static Job *filaIni, *filaFim;
static int poolFios;

// Deadline of a Range: 15 s as always, plus 1 s per 64 KB. The 256 KB Cues and the
// 512 KB scan window compete for the connection with the video; a fixed 15 s deadline
// for 512 KB on a TV that downloads the video at 9 Mbit/s would expire even with the
// network not down.
static int prazoDe(long n) {
  long s = 15 + n / (64L * 1024);
  return s > 45 ? 45 : (int)s;
}

// Stale generation or mkvass_parar(): the request no longer serves anyone.
static MkvassPreparo *estadoDoJob(const Job *j) {
  return j->dono ? j->dono : &estadoInicial;
}

static int jobObsoleto(const Job *j) {
  int velho;
  pthread_mutex_lock(&estadoDoJob(j)->trava);
  velho = j->g != estadoDoJob(j)->geracao || estadoDoJob(j)->parar;
  pthread_mutex_unlock(&estadoDoJob(j)->trava);
  return velho;
}

static void *poolFio(void *u) {
  (void)u;
  rede_lateral(1);
  for (;;) {
    Job *j; long t;
    pthread_mutex_lock(&PT);
    while (!filaIni) pthread_cond_wait(&PTem, &PT);
    j = filaIni; filaIni = j->prox; if (!filaIni) filaFim = NULL;
    j->estado = 1;
    pthread_mutex_unlock(&PT);
    // #330: a Range from a generation that has already passed (the user opened another
    // source, or left the player) is not downloaded: nobody will use it (colherJobDe
    // discards the body), and in a FIFO queue of 3 threads it delayed the Ranges of the
    // new source and competed for network and CPU with the video. Opening the same series
    // several times piled up to 8 pre-fetches plus the attached sources (MBs) of each
    // old source.
    if (jobObsoleto(j)) {
      j->tam = 0; j->st = j->erro = 0; j->r = NULL; j->resto = 0; j->ms = 0;
      pthread_mutex_lock(&PT);
      j->estado = 2;
      pthread_cond_broadcast(&PFeito);
      pthread_mutex_unlock(&PT);
      continue;
    }
    if (!j->semTeto) esperarVez();
    t = agoraMs();
    j->tam = 0; j->st = j->erro = 0;
    j->r = (unsigned char *)rede_baixar_trecho_st(j->url, prazoDe(j->n), j->ini, j->ini + j->n - 1,
                                                  &j->tam, &j->st, &j->erro, NULL, 0);
    j->resto = j->r ? 0 : rede_resto_recusado();
    j->ms = agoraMs() - t;
    // Counted HERE, when the server responded, and not when the thread consumes it: a
    // pre-fetch consumed in a burst looked like 10 requests in one second.
    pthread_mutex_lock(&estadoDoJob(j)->trava);
    if (j->g == estadoDoJob(j)->geracao && !estadoDoJob(j)->parar) { estadoDoJob(j)->pedidos++; if (j->r) estadoDoJob(j)->bytes += j->tam; }
    pthread_mutex_unlock(&estadoDoJob(j)->trava);
    pthread_mutex_lock(&PT);
    j->estado = 2;
    pthread_cond_broadcast(&PFeito);
    pthread_mutex_unlock(&PT);
  }
  return NULL;
}

static Job *submeter(Fio *f, Off ini, long n) {
  Job *j = calloc(1, sizeof *j);
  if (!j) return NULL;
  j->dono = reterEstado(estadoDoFio(f));
  snprintf(j->url, sizeof j->url, "%s", f->url);
  j->ini = ini; j->n = n; j->g = f->g; j->semTeto = foraDoTeto(f);
  pthread_mutex_lock(&PT);
  while (poolFios < MKVASS_PARALELOS) {
    pthread_t t;
    if (pthread_create(&t, NULL, poolFio, NULL) != 0) break;
    pthread_detach(t); poolFios++;
  }
  if (!poolFios) { pthread_mutex_unlock(&PT); soltarEstado(j->dono); free(j); return NULL; }
  if (filaFim) filaFim->prox = j; else filaIni = j;
  filaFim = j;
  pthread_cond_signal(&PTem);
  pthread_mutex_unlock(&PT);
  return j;
}

static int jobPronto(Job *j) {
  int e;
  pthread_mutex_lock(&PT); e = j->estado; pthread_mutex_unlock(&PT);
  return e == 2;
}

static void contarRede(Fio *f, long ms) {
  f->redeN++; f->redeMs += ms; if (ms > f->redeMaxMs) f->redeMaxMs = ms;
}

// Refusal that does NOT pass by retrying the same url: a file that vanished (404,
// 410), a link without permission (401), a malformed request (400), and 416 at byte
// 0 (the server serves no Range at all). 416 further on is only "went past the end".
static int httpDefinitivo(int st, Off ini) {
  return st == 400 || st == 401 || st == 404 || st == 410 || (st == 416 && ini == 0);
}
// BRAKE from the CDN: 429 (too many requests), 503 (busy) and 403, which debrid CDNs
// also use for "too many connections on this link". The response is to have ONE
// extra connection, not five requests in a row (see falhou).
static int httpFreio(int st) { return st == 403 || st == 429 || st == 503; }

static void publicarAprendido(Fio *f) {
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar) {
    estadoDoFio(f)->ultHttp = f->ultSt; estadoDoFio(f)->ultCurl = f->ultErro;
    estadoDoFio(f)->paralelos = f->paralelos; estadoDoFio(f)->varreCh = f->varreCh;
    if (strcmp(f->url, f->urlOrig)) snprintf(estadoDoFio(f)->urlFinal, sizeof estadoDoFio(f)->urlFinal, "%s", f->url);
    else estadoDoFio(f)->urlFinal[0] = 0;
  }
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
}

// ONE Range failed. Counts the failure and decides WHAT IT TEACHES (#92):
//   - definitive refusal: on the final url, goes back ONCE to the original (the
//     debrid link may have expired and the redirector issues another); on the
//     original, the track gives up with the code (MKVASS_NOGO_HTTP) instead of
//     "network failure";
//   - CDN brake: goes to ONE extra connection (the video's and the other one);
//   - deadline overrun (curl 28): scan window halved, and from the second in a row
//     also a single connection.
// One log line per failure, with HTTP and libcurl: that was what was missing to read
// a "network failure" in the log of whoever reported it. And if the VIDEO already had
// the url open (#92, v1.4.7): the hypothesis that the CDN refuses an extra connection
// while the pipeline plays is either confirmed or dropped by this line in the log.
//   - rest refused (`resto`): the server closed a Range in the middle, and the request
//     for the rest came back with zero bytes. Insisting 0.5-8 s later only repeats the
//     refusal (measured in the report: 77465 and 11929 bytes, every time): the attempt
//     stops and faixas.c backs off 20-60 s (MKVASS_NOGO_RESTO).
static void falhou(Fio *f, Off ini, long n, int st, int erro, int resto) {
  int def;
  f->falhas++;
  f->ultSt = st; f->ultErro = erro;
  printf("[mkvass] Range %lld+%ld falhou: HTTP %d, curl %d (%d seguida(s), %d conexao(oes) extra(s), url %s, %s)\n",
         ini, n, st, erro, f->falhas, f->paralelos, strcmp(f->url, f->urlOrig) ? "final" : "original",
         momentoVideo(f));
  if (resto && !f->restoRecusado) {
    f->restoRecusado = 1;
    printf("[mkvass] servidor recusou o resto do Range %lld+%ld (0 bytes depois do corte, %s): "
           "esta tentativa para\n", ini, n, momentoVideo(f));
  }
  def = httpDefinitivo(st, ini) || (st == 403 && f->paralelos <= 1 && f->freios > 0);
  if (def) {
    if (!f->reresolveu && strcmp(f->url, f->urlOrig)) {
      f->reresolveu = 1;
      snprintf(f->url, sizeof f->url, "%s", f->urlOrig);
      f->falhas = 0;
      f->finalVisto = 0;     // a proxima resposta traz o link novo
      printf("[mkvass] HTTP %d na url final: de volta a url original (o link pode ter vencido)\n", st);
    } else {
      f->definitivo = st;
      f->falhas = MKVASS_FALHAS_MAX;
      printf("[mkvass] HTTP %d: recusa definitiva, nao adianta tentar de novo\n", st);
    }
  } else if (conexaoRecusada(erro)) {
    // #385: the video's host REFUSED the connection (in the .tpk log, the TorBox CDN node,
    // 11 times in 13-15 s with the video open). No more four Ranges with 0.5-8 s back-off:
    // this round ends here (the pre-fetch gives up, the header and the Cues come back as
    // a network no-go for faixas.c to back off, the block loop pauses as in #308), and
    // when it returns, ONE extra connection. rede.c already put the host on pause: until
    // it clears, no side Range opens a connection to it.
    f->falhas = MKVASS_FALHAS_MAX;
    f->paralelos = 1;
    printf("[mkvass] host do video recusou conexao (curl %d, %s): sem nova tentativa agora, "
           "leitura da legenda em pausa\n", erro, momentoVideo(f));
  } else {
    if (httpFreio(st)) f->freios++;
    // curl 18/56 here is a cut that even the rest did NOT bring (rede.c already joins the
    // pieces of a cut 206): the CDN dropping an extra connection on the link.
    if ((httpFreio(st) || erro == 18 || erro == 56 || (erro == 28 && f->falhas >= 2)) &&
        f->paralelos > 1) {
      f->paralelos = 1;
      printf("[mkvass] freio do servidor (HTTP %d, curl %d): 1 conexao extra daqui em diante\n", st, erro);
    }
    if (erro == 28 && f->varreCh > MKVASS_VARRE_CH_MIN) {
      f->varreCh /= 2;
      if (f->varreCh < MKVASS_VARRE_CH_MIN) f->varreCh = MKVASS_VARRE_CH_MIN;
      printf("[mkvass] prazo estourado: janela da varredura agora %ld KB\n", f->varreCh / 1024);
    }
  }
  fflush(stdout);
  publicarAprendido(f);
}

// This link's host CUTS Ranges (rede_corte_host: a 206 that closed midway, #92 with
// Real-Debrid): the cut was patched by the network layer, but an extra connection on
// the same link is the suspect. From now on, ONE extra connection.
static void conferirCorte(Fio *f) {
  long teto;
  if (f->paralelos <= 1) return;
  teto = rede_corte_host(f->url);
  if (teto <= 0 && strcmp(f->url, f->urlOrig)) teto = rede_corte_host(f->urlOrig);
  if (teto <= 0) return;
  f->paralelos = 1;
  printf("[mkvass] o servidor corta Range (pedidos de ate %ld KB): 1 conexao extra daqui em diante\n",
         teto / 1024);
  fflush(stdout);
  publicarAprendido(f);
}

// Back-off between consecutive failures INSIDE the thread: 0.5, 1, 2, 4, 8 s. It
// wakes early only to stop or to switch track: the playhead moving does not shorten
// the back-off.
static void esperarMs(Fio *f, long ms);
static void recuar(Fio *f) {
  long ms = MKVASS_RECUO_INI_MS;
  int k;
  for (k = 1; k < f->falhas && ms < MKVASS_RECUO_MAX_MS; k++) ms *= 2;
  if (ms > MKVASS_RECUO_MAX_MS) ms = MKVASS_RECUO_MAX_MS;
  esperarMs(f, ms);
}

static void esperarMs(Fio *f, long ms) {
  long ate = agoraMs() + ms;
  while (minhaVez(f)) {
    long falta = ate - agoraMs();
    struct timespec rt;
    if (falta <= 0) break;
    if (falta > 250) falta = 250;
    pthread_mutex_lock(&estadoDoFio(f)->trava);
    clock_gettime(CLOCK_REALTIME, &rt);
    rt.tv_nsec += falta * 1000000L;
    while (rt.tv_nsec >= 1000000000L) { rt.tv_sec++; rt.tv_nsec -= 1000000000L; }
    if (f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar) pthread_cond_timedwait(&estadoDoFio(f)->sinal, &estadoDoFio(f)->trava, &rt);
    pthread_mutex_unlock(&estadoDoFio(f)->trava);
  }
}

// Waits for the job, does the SAME accounting as range(), and returns the body (which
// now belongs to the caller). The job is freed.
//
// `fontes`: the request for the ATTACHED SOURCES. Its failure does NOT count as a
// failure of the collection (#92, v1.4.7): in the report's log the 5.6 MB attachment
// was cut at 11929 bytes four times in a row, and those four failures, added to the
// Cues one, closed MKVASS_FALHAS_MAX and sent the track to the TV. A source that does
// not come is just a source: libass draws with the app's. Nor does it become a
// definitive refusal or a brake: the subtitle's own Ranges decide that.
static unsigned char *colherJobDe(Fio *f, Job *j, long *tam, int fontes) {
  unsigned char *r; int atual, st, erro, resto; Off ini; long n;
  pthread_mutex_lock(&PT);
  while (j->estado != 2) pthread_cond_wait(&PFeito, &PT);
  pthread_mutex_unlock(&PT);
  r = j->r; *tam = j->tam;
  st = j->st; erro = j->erro; ini = j->ini; n = j->n; resto = j->resto;
  contarRede(f, j->ms);
  soltarEstado(j->dono); free(j);
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  atual = f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar;
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  if (!atual) { free(r); *tam = 0; return NULL; }
  if (!r && fontes) {
    f->ultSt = st; f->ultErro = erro;
    printf("[mkvass] Range %lld+%ld (fontes anexadas) falhou: HTTP %d, curl %d (%s%s) — nao conta "
           "como falha da legenda\n", ini, n, st, erro, momentoVideo(f), resto ? ", resto recusado" : "");
    fflush(stdout);
    return NULL;
  }
  if (!r) { falhou(f, ini, n, st, erro, resto); return NULL; }
  if (!fontes) f->falhas = 0;
  conferirCorte(f);
  return r;
}
static unsigned char *colherJob(Fio *f, Job *j, long *tam) { return colherJobDe(f, j, tam, 0); }

// One Range. Counts requests and bytes, and goes through the cap. If the same chunk
// was already requested from the pool (the loop's pre-fetch), waits for that one
// instead of requesting it again.
static int avancarFontes(Fio *f, int esperar);

static unsigned char *range(Fio *f, Off ini, long n, long *tam) {
  char *r; int atual, k, st = 0, erro = 0, pedirFinal = !f->finalVisto; long t;
  char fin[sizeof f->url];
  for (k = 0; k < MKVASS_PREBUSCA; k++)
    if (f->pre[k] && f->pre[k]->ini == ini && f->pre[k]->n == n) {
      Job *j = f->pre[k]; f->pre[k] = NULL;
      return colherJob(f, j, tam);
    }
  // Definitive refusal already seen: does not hit the server again. Rest refused: this
  // attempt is over (faixas.c backs off 20-60 s).
  if (f->definitivo || f->restoRecusado) { *tam = 0; return NULL; }
  // Single connection: the request for the sources that is already in the pool finishes
  // before this one leaves, but ONLY IT (#92, v1.4.7): the next step and the re-requests
  // are deferred (avancarFontes with esperar 1). Before, the Cues waited for the 5.6 MB
  // attachment whole, and its four failures counted as the subtitle's.
  if (f->jobFontes && !foraDoTeto(f)) avancarFontes(f, 1);
  // PRE-FETCH outside the per-second cap: the cap exists so as not to compete with the
  // VIDEO connection, and it has not started yet. What holds the pace there is
  // MKVASS_PARALELOS (and the CDN brake, which drops it to one connection).
  if (!foraDoTeto(f)) esperarVez();
  *tam = 0;
  t = agoraMs();
  r = rede_baixar_trecho_st(f->url, prazoDe(n), ini, ini + n - 1, tam, &st, &erro,
                            pedirFinal ? fin : NULL, sizeof fin);
  contarRede(f, agoraMs() - t);
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  atual = f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar;
  if (atual) {
    estadoDoFio(f)->pedidos++;
    if (r) estadoDoFio(f)->bytes += *tam;
  }
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  if (!atual) { free(r); *tam = 0; return NULL; }
  if (!r) { falhou(f, ini, n, st, erro, rede_resto_recusado()); return NULL; }
  f->falhas = 0;
  // FINAL URL ONCE (#92), read from the FIRST response (no extra request): addon links
  // (AIOStreams, Comet...) are a redirector, and each Range paid the 307 again. In a
  // report of 24/09 (webOS, anime via AIOStreams) the redirector overran the deadline
  // (curl 28 with HTTP 307) while the TorBox CDN answered the video. Kept for the
  // following attempts; if the final address refuses (expired link), falhou() goes back
  // to the original once. The sidecar still goes by the name of the REQUESTED url.
  if (pedirFinal) {
    f->finalVisto = 1;
    if (fin[0] && strcmp(fin, f->url)) {
      char a[120], b[120];
      snprintf(f->url, sizeof f->url, "%s", fin);
      printf("[mkvass] url final resolvida: %s -> %s\n",
             rede_url_publica(f->urlOrig, a, sizeof a), rede_url_publica(f->url, b, sizeof b));
      fflush(stdout);
      publicarAprendido(f);
    }
  }
  conferirCorte(f);
  return (unsigned char *)r;
}

// The ONE-TIME requests (header, Tracks, Cues): before, a single failed Range there
// became NOGO_REDE right away, and three of these (one per faixas.c attempt) handed
// the track back to the TV with "network failure" within seconds. Now each one retries
// with back-off, like the blocks, up to MKVASS_FALHAS_MAX or a definitive refusal.
static unsigned char *rangeInsistir(Fio *f, Off ini, long n, long *tam) {
  for (;;) {
    unsigned char *p = range(f, ini, n, tam);
    if (p) return p;
    if (f->definitivo || f->restoRecusado || f->falhas >= MKVASS_FALHAS_MAX || !minhaVez(f)) return NULL;
    recuar(f);
    if (!minhaVez(f)) return NULL;
  }
}

// Discards the leftover pre-fetch (counted as a request: the server got it).
static void soltarPrebusca(Fio *f) {
  int k;
  for (k = 0; k < MKVASS_PREBUSCA; k++)
    if (f->pre[k]) { long t; Job *j = f->pre[k]; f->pre[k] = NULL; free(colherJob(f, j, &t)); }
}

// --- corpo ASS ---------------------------------------------------------------

static int corpoAnexar(Fio *f, const char *s, size_t n) {
  if (f->corpoTam + n + 1 > f->corpoCap) {
    size_t nc = f->corpoCap ? f->corpoCap : 8192;
    char *nv;
    while (nc < f->corpoTam + n + 1) nc *= 2;
    if (nc > MKVASS_CORPO_MAX) {
      // The line is lost. Before, this was silent and the track still closed "completo";
      // now it is marked (see corpoCortou in the struct).
      if (!f->corpoCortou) {
        f->corpoCortou = 1;
        printf("[mkvass] corpo no teto de %ld KB com %zu KB colhidos: uma fala de %zu bytes ficou de fora "
               "(a faixa nao fecha completa)\n", (long)(MKVASS_CORPO_MAX / 1024), f->corpoTam / 1024, n);
        fflush(stdout);
      }
      return 0;
    }
    nv = realloc(f->corpo, nc);
    if (!nv) return 0;
    f->corpo = nv; f->corpoCap = nc;
  }
  memcpy(f->corpo + f->corpoTam, s, n);
  f->corpoTam += n;
  f->corpo[f->corpoTam] = 0;
  return 1;
}

// The track's CodecPrivate is the whole ASS header ([Script Info], the styles and the
// Format: line of the events). Everything up to [Events] is kept; from there the
// module writes ITS OWN Format: line, because the Dialogue: lines it builds follow the
// classic order (Layer, Start, End, Style, Name, margins, Effect, Text) and not the
// order the original file declared. The Matroska block already comes WITHOUT
// Start/End and with ReadOrder in front, so the file's order is useless here.
// The events section that the module opens. The eviction (#384) finds by it where the
// header ends and the Dialogue: lines begin.
static const char CORPO_EVENTOS[] = "\n[Events]\nFormat: Layer, Start, End, Style, Name, "
                                    "MarginL, MarginR, MarginV, Effect, Text\n";

static int montarCabecalho(Fio *f, const unsigned char *priv, long n) {
  const char *ev;
  size_t ate = (size_t)n;
  char *tmp = malloc((size_t)n + 1);
  if (!tmp) return 0;
  memcpy(tmp, priv, (size_t)n); tmp[n] = 0;
  ev = strstr(tmp, "[Events]");
  if (ev) ate = (size_t)(ev - tmp);
  f->corpoTam = 0;
  if (!corpoAnexar(f, tmp, ate)) { free(tmp); return 0; }
  free(tmp);
  if (f->corpoTam && f->corpo[f->corpoTam - 1] != '\n') corpoAnexar(f, "\n", 1);
  return corpoAnexar(f, CORPO_EVENTOS, sizeof CORPO_EVENTOS - 1);
}

static int extensaoFonte(const char *nome, const char *mime) {
  const char *p = nome ? strrchr(nome, '.') : NULL;
  if (mime && (!strncasecmp(mime, "font/", 5) || !strncasecmp(mime, "application/x-font", 18))) return 1;
  if (!p) return 0;
  return !strcasecmp(p, ".ttf") || !strcasecmp(p, ".otf") ||
         !strcasecmp(p, ".ttc") || !strcasecmp(p, ".otc");
}

static void liberarFontes(Fio *f) {
  int i;
  for (i = 0; i < f->nFontes; i++) { free(f->fontes[i].nome); free(f->fontes[i].dados); }
  free(f->fontes); f->fontes = NULL; f->nFontes = 0;
}

static int lerAttachments(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  while (proximo(&it, &id, &d, &t)) {
    Iter j; unsigned long fid; const unsigned char *fd; long ft;
    const unsigned char *dados = NULL; long dadosN = 0;
    char nome[256] = {0}, mime[128] = {0};
    if (id != ID_ATTACHEDFILE) continue;
    j.p = d; j.n = t; j.o = 0;
    while (proximo(&j, &fid, &fd, &ft)) {
      if (fid == ID_FILENAME) {
        size_t z = (size_t)ft < sizeof nome - 1 ? (size_t)ft : sizeof nome - 1;
        memcpy(nome, fd, z); nome[z] = 0;
      } else if (fid == ID_FILEMIMETYPE) {
        size_t z = (size_t)ft < sizeof mime - 1 ? (size_t)ft : sizeof mime - 1;
        memcpy(mime, fd, z); mime[z] = 0;
      } else if (fid == ID_FILEDATA) { dados = fd; dadosN = ft; }
    }
    if (!dados || dadosN <= 0 || !extensaoFonte(nome, mime)) continue;
    if (f->nFontes >= 32) continue;
    {
      FonteMkv *nv = realloc(f->fontes, (size_t)(f->nFontes + 1) * sizeof *nv);
      if (!nv) return 0;
      f->fontes = nv;
      f->fontes[f->nFontes].nome = strdup(nome[0] ? nome : "attachment.ttf");
      f->fontes[f->nFontes].dados = malloc((size_t)dadosN);
      if (!f->fontes[f->nFontes].nome || !f->fontes[f->nFontes].dados) {
        free(f->fontes[f->nFontes].nome); free(f->fontes[f->nFontes].dados); return 0;
      }
      memcpy(f->fontes[f->nFontes].dados, dados, (size_t)dadosN);
      f->fontes[f->nFontes].tam = dadosN;
      f->nFontes++;
    }
  }
  return 1;
}

// SubRip: "HH:MM:SS,mmm".
static void tempoSrt(double s, char *dst, size_t tam) {
  long long ms; int h, m, sec;
  if (s < 0) s = 0;
  ms = llround(s * 1000.0);
  h = (int)(ms / 3600000LL); ms -= (long long)h * 3600000LL;
  m = (int)(ms / 60000LL);   ms -= (long long)m * 60000LL;
  sec = (int)(ms / 1000LL);  ms -= (long long)sec * 1000LL;
  snprintf(dst, tam, "%02d:%02d:%02d,%03lld", h, m, sec, ms);
}

// S_TEXT/UTF8 block (the raw speech text, with <i>/<b> and breaks) becomes a SubRip
// entry. A blank line inside the speech would end the block in the SRT parser, so
// consecutive breaks become one, and those at the ends are removed. No sequence number
// (the parser only looks for the line with "-->").
static int anexarTexto(Fio *f, const unsigned char *dados, long n, double ini, double fim) {
  char a[24], b[24], *linha;
  size_t w, cap = (size_t)n + 64u;
  long k;
  int temTexto = 0;
  tempoSrt(ini, a, sizeof a); tempoSrt(fim, b, sizeof b);
  linha = malloc(cap);
  if (!linha) return 0;
  w = (size_t)snprintf(linha, cap, "\n%s --> %s\n", a, b);
  for (k = 0; k < n && w + 3 < cap; k++) {
    char c = (char)dados[k];
    if (c == '\r' || c == 0) continue;
    if (c == '\n') {
      if (!temTexto || linha[w - 1] == '\n') continue;
    } else if (c != ' ' && c != '\t') temTexto = 1;
    linha[w++] = c;
  }
  while (w && linha[w - 1] == '\n') w--;
  if (!temTexto) { free(linha); return 0; }
  linha[w++] = '\n'; linha[w] = 0;
  k = corpoAnexar(f, linha, w);
  free(linha);
  return (int)k;
}

static void tempoAss(double s, char *dst, size_t tam) {
  long cs; int h, m, sec;
  if (s < 0) s = 0;
  /* CENTISECONDS, as the ASS format requires. Before, milliseconds came out
   * ("31.660"), and libass always reads the fraction as centiseconds: string2timecode
   * does ms * 10. "0:14:31.660" became 871 s + 6.60 s = 877.6 s (checked with
   * libass 0.17.5: Start 877600). The result: each speech came in 0 to 9.9 s late,
   * depending on the milliseconds, and those with a negative duration never
   * appeared. It was the "fora de sincronia" and part of the "falas faltando".
   * The legenda.c parser reads "%lf" and accepts both formats. The rounding error
   * stays below 5 ms, less than one frame. */
  cs = (long)llround(s * 100.0);
  h = (int)(cs / 360000L); cs -= (long)h * 360000L;
  m = (int)(cs / 6000L);   cs -= (long)m * 6000L;
  sec = (int)(cs / 100L);  cs -= (long)sec * 100L;
  snprintf(dst, tam, "%d:%02d:%02d.%02ld", h, m, sec, cs);
}

#define MKVASS_PEND_MAX 512
#define MKVASS_PEND_BYTES (16u << 20)

// PGS: keeps the raw block (RLE, tens of KB at most) to decode at delivery, in arrival
// order. Without BlockDuration the end is -1.
static int anexarImagem(Fio *f, const unsigned char *dados, long n, double ini, double fim) {
  struct PendImg *p;
  if (n <= 0 || f->nPend >= MKVASS_PEND_MAX || f->bytesPend + (size_t)n > MKVASS_PEND_BYTES) return 0;
  if (f->nPend == f->capPend) {
    int c = f->capPend ? f->capPend * 2 : 32;
    struct PendImg *g = realloc(f->pend, (size_t)c * sizeof *g);
    if (!g) return 0;
    f->pend = g; f->capPend = c;
  }
  p = &f->pend[f->nPend];
  p->b = malloc((size_t)n);
  if (!p->b) return 0;
  memcpy(p->b, dados, (size_t)n);
  p->n = n; p->ini = ini; p->fim = f->durCerta ? fim : -1.0;
  f->nPend++; f->bytesPend += (size_t)n;
  return 1;
}

static void soltarPendentes(Fio *f) {
  int i;
  for (i = 0; i < f->nPend; i++) free(f->pend[i].b);
  f->nPend = 0; f->bytesPend = 0;
}

// Bloco "ReadOrder,Layer,Style,Name,MarginL,MarginR,MarginV,Effect,Text" ->
// "Dialogue: Layer,Start,End,Style,Name,MarginL,MarginR,MarginV,Effect,Text".
static int anexarEvento(Fio *f, const unsigned char *dados, long n,
                        double ini, double fim) {
  char a[24], b[24];
  char *linha;
  const char *p = (const char *)dados;
  long i = 0, layerIni, layerFim, k;
  size_t w, capacidade;
  if (f->imagem) return anexarImagem(f, dados, n, ini, fim);
  if (f->texto) return anexarTexto(f, dados, n, ini, fim);
  // Pula ReadOrder; guarda Layer.
  while (i < n && p[i] != ',') i++;
  if (i >= n) return 0;
  layerIni = ++i;
  while (i < n && p[i] != ',') i++;
  if (i >= n) return 0;
  layerFim = i++;
  tempoAss(ini, a, sizeof a); tempoAss(fim, b, sizeof b);
  /* ASS text is a field with no practical limit (vector drawings and some karaoke
   * speeches easily pass 1 KiB). The old version used a linha[1024] and silently
   * cut the event in the middle of a tag. */
  capacidade = (size_t)n + 64u;
  linha = malloc(capacidade);
  if (!linha) return 0;
  w = (size_t)snprintf(linha, capacidade, "Dialogue: %.*s,%s,%s,",
                       (int)(layerFim - layerIni), p + layerIni, a, b);
  // The rest (Style to Text) goes through as it is. A raw line break inside the block
  // would become a line ending in the body and split the event in two; the ASS break is
  // \N, and that one passes through intact.
  for (k = i; k < n && w + 2 < capacidade; k++) {
    char c = p[k];
    if (c == '\r' || c == '\n') c = ' ';
    linha[w++] = c;
  }
  linha[w++] = '\n'; linha[w] = 0;
  k = corpoAnexar(f, linha, w);
  free(linha);
  return (int)k;
}

// --- sidecar -----------------------------------------------------------------

// 64-bit FNV-1a of the URL: the sidecar's name. It is not cryptographic and does not
// need to be. A collision here costs a wrong subtitle in a file the person can still
// swap on the sheet.
static void nomeSidecar(const char *url, int faixa, char *dst, size_t tam) {
  unsigned long long h = 1469598103934665603ULL;
  const unsigned char *p = (const unsigned char *)url;
  while (*p) { h ^= *p++; h *= 1099511628211ULL; }
  // The track goes into the name: an MKV with two ASS subtitles (normal and "signs") has
  // two sidecars, and the one from the wrong track cannot answer for the other.
  snprintf(dst, tam, "mkvass-%016llx-%d.ass", h, faixa);
}

// v3: times moved to centiseconds (see tempoAss). v2 sidecars store milliseconds,
// which libass reads wrongly: they are discarded and collected again. v4 (#384): the
// "completo-v3" could be a body TRUNCATED at the first 8000 points of the index (the
// anime's opening and nothing else), stored as complete. The complete one is now
// stored as v4. A v3 still counts when it has fewer events than the old cap would
// leave in a truncated one (sidecarCompleto): these are the normal tracks, which do
// not need to be collected again. The partial does not change version: it carries one
// bit per point, and a partial made with the cut index has 8000 bits for an index
// that is now larger, so restaurarParcial ignores it.
#define MARCA_COMPLETO    "; mkvass-estado: completo-v4\n"
#define MARCA_COMPLETO_V3 "; mkvass-estado: completo-v3\n"
#define MARCA_V3_EVENTOS  7000
#define MARCA_PARCIAL  "; mkvass-estado: parcial-v3 "
#define MARCA_FONTES   "NVASS-FONTES-1\n"

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t b64_tamanho(size_t n) { return ((n + 2u) / 3u) * 4u; }

static void b64_codificar(char *dst, const unsigned char *src, size_t n) {
  size_t i = 0, o = 0;
  while (i < n) {
    size_t resto = n - i;
    unsigned a = src[i++], b = resto > 1u ? src[i++] : 0, c = resto > 2u ? src[i++] : 0;
    dst[o++] = B64[a >> 2]; dst[o++] = B64[((a & 3u) << 4) | (b >> 4)];
    dst[o++] = resto > 1u ? B64[((b & 15u) << 2) | (c >> 6)] : '=';
    dst[o++] = resto > 2u ? B64[c & 63u] : '=';
  }
  dst[o] = 0;
}

static int b64_valor(unsigned char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

static unsigned char *b64_decodificar(const char *src, size_t n, size_t *tam) {
  unsigned char *dst; size_t i, o = 0;
  if (!src || !tam || n % 4u || n > 24u * 1024u * 1024u) return NULL;
  dst = malloc(n / 4u * 3u + 1u);
  if (!dst) return NULL;
  for (i = 0; i < n; i += 4u) {
    int a = b64_valor((unsigned char)src[i]), b = b64_valor((unsigned char)src[i + 1]);
    int c = src[i + 2] == '=' ? 0 : b64_valor((unsigned char)src[i + 2]);
    int d = src[i + 3] == '=' ? 0 : b64_valor((unsigned char)src[i + 3]);
    if (a < 0 || b < 0 || c < 0 || d < 0 ||
        (src[i + 2] == '=' && src[i + 3] != '=') ||
        ((src[i + 2] == '=' || src[i + 3] == '=') && i + 4u != n)) {
      free(dst); return NULL;
    }
    dst[o++] = (unsigned char)((a << 2) | (b >> 4));
    if (src[i + 2] != '=') dst[o++] = (unsigned char)((b << 4) | (c >> 2));
    if (src[i + 3] != '=') dst[o++] = (unsigned char)((c << 6) | d);
  }
  *tam = o;
  return dst;
}

// Body of a COMPLETE sidecar that can be trusted, or NULL (partial, other version, or
// the "completo" truncated one from 2.0.2: see MARCA_COMPLETO).
static const char *sidecarCompleto(const char *sc) {
  const char *corpo, *p; int n = 0;
  if (!sc) return NULL;
  if (!strncmp(sc, MARCA_COMPLETO, strlen(MARCA_COMPLETO))) return sc + strlen(MARCA_COMPLETO);
  if (strncmp(sc, MARCA_COMPLETO_V3, strlen(MARCA_COMPLETO_V3))) return NULL;
  corpo = sc + strlen(MARCA_COMPLETO_V3);
  // A truncated one has the 8000 points of the old cap (less the ones given up, which
  // are rare). When in doubt, collect again: it costs one collection, once.
  for (p = corpo; n < MARCA_V3_EVENTOS && (p = strstr(p, "\nDialogue: ")) != NULL; p += 11) n++;
  for (p = corpo; n < MARCA_V3_EVENTOS && (p = strstr(p, " --> ")) != NULL; p += 5) n++;
  if (n >= MARCA_V3_EVENTOS) {
    printf("[mkvass] sidecar completo antigo com %d+ eventos: pode estar cortado no teto de 8000, "
           "a faixa e colhida de novo\n", n);
    fflush(stdout);
    return NULL;
  }
  return corpo;
}

static const char *linhaCache(const char **p, size_t *n) {
  const char *ini = *p, *fim = strchr(ini, '\n');
  if (!fim) return NULL;
  *n = (size_t)(fim - ini); *p = fim + 1;
  return ini;
}

// Workers only: serializes the body/sources pair between independent owners. No Range,
// renderer or UI lock is called inside this lock.
static pthread_mutex_t cacheTrava = PTHREAD_MUTEX_INITIALIZER;

static int lerFontesSidecar(Fio *f) {
  char *cache = dados_ler(f->sidecarFontes);
  const char *p; size_t linhaN, cacheN; long count, i, total = 0;
  if (!cache) return 0;
  cacheN = strlen(cache);
  if (cacheN > 24u * 1024u * 1024u || strncmp(cache, MARCA_FONTES, strlen(MARCA_FONTES))) {
    free(cache); return 0;
  }
  p = cache + strlen(MARCA_FONTES);
  { const char *l = linhaCache(&p, &linhaN); char tmp[16];
    if (!l || !linhaN || linhaN >= sizeof tmp) { free(cache); return 0; }
    memcpy(tmp, l, linhaN); tmp[linhaN] = 0; count = strtol(tmp, NULL, 10);
    if (count < 0 || count > 32) { free(cache); return 0; } }
  liberarFontes(f);
  for (i = 0; i < count; i++) {
    size_t nome64N = 0, nomeN = 0;
    const char *nome64 = linhaCache(&p, &nome64N);
    unsigned char *nome = nome64 ? b64_decodificar(nome64, nome64N, &nomeN) : NULL;
    const char *dados64; size_t dados64N, dadosN = 0;
    unsigned char *dados;
    FonteMkv *nv;
    if (!nome || nomeN == 0 || nomeN >= 256 || memchr(nome, 0, nomeN)) { free(nome); goto falha; }
    dados64 = linhaCache(&p, &dados64N);
    dados = dados64 ? b64_decodificar(dados64, dados64N, &dadosN) : NULL;
    if (!dados || dadosN == 0 || dadosN > MKVASS_CORPO_MAX || total > MKVASS_CORPO_MAX - (long)dadosN) {
      free(nome); free(dados); goto falha;
    }
    nv = realloc(f->fontes, (size_t)(f->nFontes + 1) * sizeof *nv);
    if (!nv) { free(nome); free(dados); goto falha; }
    f->fontes = nv;
    f->fontes[f->nFontes].nome = malloc(nomeN + 1u);
    if (!f->fontes[f->nFontes].nome) { free(nome); free(dados); goto falha; }
    memcpy(f->fontes[f->nFontes].nome, nome, nomeN); f->fontes[f->nFontes].nome[nomeN] = 0;
    f->fontes[f->nFontes].dados = dados; f->fontes[f->nFontes].tam = (long)dadosN;
    f->nFontes++; total += (long)dadosN;
    free(nome);
  }
  if (p != cache + cacheN) goto falha;
  f->fontesCompletas = 1;
  free(cache); return 1;
falha:
  liberarFontes(f); free(cache); return 0;
}

static char *lerSidecar(Fio *f, int *fontesConfirmadas) {
  char *corpo;
  pthread_mutex_lock(&cacheTrava);
  corpo = dados_ler(f->sidecar);
  *fontesConfirmadas = sidecarCompleto(corpo) && lerFontesSidecar(f);
  pthread_mutex_unlock(&cacheTrava);
  return corpo;
}

// A late cleanup does not downgrade a complete cache, validated by the same font
// reader as at opening. Does not swap the sources already collected for `f`. The
// caller holds cacheTrava.
static int cacheCompleto(Fio *f) {
  char *corpo = dados_ler(f->sidecar);
  int ok = 0;
  if (sidecarCompleto(corpo)) {
    Fio prova = {0};
    snprintf(prova.sidecarFontes, sizeof prova.sidecarFontes, "%s", f->sidecarFontes);
    ok = lerFontesSidecar(&prova);
    liberarFontes(&prova);
  }
  free(corpo);
  return ok;
}

// The caller holds cacheTrava during the sources/body pair.
static int gravarFontesSidecar(Fio *f) {
  size_t cap = strlen(MARCA_FONTES) + 8u, usado;
  char *cache, *p;
  int i, ok;
  if (!f->fontesCompletas || f->nFontes < 0 || f->nFontes > 32) return 0;
  for (i = 0; i < f->nFontes; i++) {
    size_t nn = strlen(f->fontes[i].nome), dn = (size_t)f->fontes[i].tam;
    if (nn > 255 || dn == 0 || dn > MKVASS_CORPO_MAX) return 0;
    cap += b64_tamanho(nn) + b64_tamanho(dn) + 2u;
  }
  if (cap > 24u * 1024u * 1024u) return 0;
  cache = malloc(cap + 1u); if (!cache) return 0;
  p = cache; usado = strlen(MARCA_FONTES); memcpy(p, MARCA_FONTES, usado); p += usado;
  p += sprintf(p, "%d\n", f->nFontes);
  for (i = 0; i < f->nFontes; i++) {
    size_t nn = strlen(f->fontes[i].nome), dn = (size_t)f->fontes[i].tam;
    b64_codificar(p, (const unsigned char *)f->fontes[i].nome, nn); p += b64_tamanho(nn); *p++ = '\n';
    b64_codificar(p, f->fontes[i].dados, dn); p += b64_tamanho(dn); *p++ = '\n';
  }
  *p = 0;
  ok = dados_gravar_leve(f->sidecarFontes, cache);
  free(cache); return ok;
}

// Writes the body with the state mark on the FIRST line (';' is a comment in ASS, and
// before any section the legenda.c parser ignores the line). In the partial, the mark
// carries one bit per CuePoint, in index order: that is what lets the next opening
// continue from where it stopped instead of starting over.
static void gravarSidecar(Fio *f, int completo, int saindo) {
  char *tudo; size_t n, i; int gravou = 0;
  if (!f->corpo || !f->corpoTam || !f->sidecar[0]) return;
  n = f->corpoTam + 64 + (completo ? 0 : (size_t)f->nPontos);
  tudo = malloc(n + 1);
  if (!tudo) return;
  if (completo) strcpy(tudo, MARCA_COMPLETO);
  else {
    // Writes through the pointer: strcat per bit reread the whole mark each time, and with
    // the index covering the whole track (#384) that became tens of thousands.
    char *w;
    strcpy(tudo, MARCA_PARCIAL);
    w = tudo + strlen(tudo);
    for (i = 0; i < (size_t)f->nPontos; i++) *w++ = f->pontos[i].colhido == 1 ? '1' : '0';
    *w++ = '\n'; *w = 0;
  }
  memcpy(tudo + strlen(tudo), f->corpo, f->corpoTam + 1);
  // Within one owner, the new thread waits for the previous one to finish. Between
  // owners, the cache transaction protects the .tmp files and keeps the body/sources of
  // the same write together. The UI neither holds nor waits for this lock when cancelling
  // the preparation.
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  int atual = f->g == estadoDoFio(f)->geracao || saindo;
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  if (atual) {
    pthread_mutex_lock(&cacheTrava);
    if (!completo && cacheCompleto(f)) {
      // Preserves a complete one that another owner finished before this cleanup.
    } else if (completo && !gravarFontesSidecar(f)) {
      fprintf(stderr, "[mkvass] cache completo adiado: fontes Matroska nao foram confirmadas\n");
    } else {
      gravou = dados_gravar_leve(f->sidecar, tudo);
    }
    pthread_mutex_unlock(&cacheTrava);
  }
  free(tudo);
  if (!gravou) return;
  printf("[mkvass] sidecar %s gravado (%s, %d/%d blocos, %zu bytes)\n",
         f->sidecar, completo ? "completo" : "parcial", f->nColhidos, f->nPontos,
         f->corpoTam);
  fflush(stdout);
}

// --- cabecalho: SeekHead, Info, Tracks ---------------------------------------

static void lerSeekHead(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  while (proximo(&it, &id, &d, &t)) {
    if (id != ID_SEEK) continue;
    { Iter j = { d, t, 0 }; unsigned long sid; const unsigned char *sd; long st;
      unsigned long alvo = 0; Off pos = -1;
      while (proximo(&j, &sid, &sd, &st)) {
        if (sid == ID_SEEKID)  alvo = lerUint(sd, st);
        if (sid == ID_SEEKPOS) pos  = lerPos(sd, st);
      }
      if (pos < 0 || pos > LLONG_MAX - f->segIni) continue;
      if (alvo == ID_TRACKS)      f->posTracks = f->segIni + pos;
      if (alvo == ID_CUES)        f->posCues = f->segIni + pos;
      if (alvo == ID_INFO)        f->posInfo = f->segIni + pos;
      if (alvo == ID_ATTACHMENTS) f->posAttachments = f->segIni + pos;
      if (alvo == ID_SEEKHEAD)    f->posSeek2 = f->segIni + pos; }
  }
}

// EBML float (4 or 8 bytes, big-endian). Own 64-bit reading: lerUint returns unsigned
// long, which on webOS's 32-bit ARM does not hold 8 bytes.
static double lerFloat(const unsigned char *p, long n) {
  if (n == 4) { union { unsigned int u; float f; } v; v.u = (unsigned int)lerUint(p, 4); return v.f; }
  if (n == 8) { union { unsigned long long u; double d; } v; long i; v.u = 0;
                for (i = 0; i < 8; i++) v.u = (v.u << 8) | p[i]; return v.d; }
  return 0.0;
}

#define ID_DURATION 0x4489UL

static void lerInfo(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  double dur = 0.0;
  while (proximo(&it, &id, &d, &t)) {
    if (id == ID_TSSCALE) { unsigned long v = lerUint(d, t); if (v) f->escala = v; }
    else if (id == ID_DURATION) dur = lerFloat(d, t);
  }
  // Duration is in TimestampScale units; the scale may come after it in the same Info,
  // so the conversion is done at the end.
  if (dur > 0.0) f->varreDur = dur * (double)f->escala / 1e9;
}

#define ID_LANGUAGE    0x22B59CUL
#define ID_LANG_BCP47  0x22B59DUL

// PRE-FETCH: the track has not been chosen yet (f->faixa == 0). Gathers the language of
// each subtitle in the file, in TrackEntry order (the ordinal that the TV and faixas.c
// use), and asks the player which one to collect. The chosen one becomes a request by
// ordinal, and lerTracks proceeds as if faixas.c had asked.
// Returns 0 if it chose; -1 nothing to collect (no subtitle, nothing matched).
static int escolherNoCabecalho(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  char idiomas[64][16];
  const char *vetor[64];
  int nLeg = 0, ord;
  while (proximo(&it, &id, &d, &t) && nLeg < 64) {
    Iter j = { d, t, 0 }; unsigned long fid; const unsigned char *fd; long ft;
    int tipo = 0; char lang[16] = "", bcp[16] = "";
    if (id != ID_TRACKENTRY) continue;
    while (proximo(&j, &fid, &fd, &ft)) {
      if (fid == ID_TRACKTYPE) tipo = (int)lerUint(fd, ft);
      else if (fid == ID_LANGUAGE || fid == ID_LANG_BCP47) {
        char *dst = fid == ID_LANGUAGE ? lang : bcp;
        size_t z = (size_t)ft < 15 ? (size_t)ft : 15;
        memcpy(dst, fd, z); dst[z] = 0;
      }
    }
    if (tipo != 17) continue;
    // Without Language, the Matroska default is "eng", the same as mkv.c reads.
    snprintf(idiomas[nLeg], sizeof idiomas[nLeg], "%s", bcp[0] ? bcp : lang[0] ? lang : "eng");
    vetor[nLeg] = idiomas[nLeg];
    nLeg++;
  }
  ord = nLeg && f->escolherCom
      ? f->escolherCom(vetor, nLeg, f->contextoEscolha)
      : nLeg && f->escolher ? f->escolher(vetor, nLeg) : -1;
  if (ord < 0 || ord >= nLeg) {
    printf("[mkvass] pre-busca: %d legenda(s) no arquivo, nenhuma no idioma preferido\n", nLeg);
    fflush(stdout);
    return -1;
  }
  f->ordinal = ord;
  f->faixa = -ord - 1;
  printf("[mkvass] pre-busca: legenda de ordinal %d (%s) escolhida no cabecalho, de %d\n",
         ord, idiomas[ord], nLeg);
  fflush(stdout);
  return 0;
}

// Releasing the player from a TEXT pre-fetch: the TV already draws the native track
// from the first frame (faixas.c overlayAssumir, "TV enquanto aguarda texto"), the
// app's cues arrive in the background, and the handoff happens at faixas.c's PROGRESS.
// There is no reason to hold the video until MKVASS_PREBUSCA_MS.
static void prebuscaTextoSoltar(Fio *f);

// Returns: 1 found the track and it is ASS (or accepted plain text); 0 not found;
// -1 found and not usable.
static int lerTracks(Fio *f, const unsigned char *p, long n) {
  Iter it = { p, n, 0 }; unsigned long id; const unsigned char *d; long t;
  int ordinalLeg = 0;
  if (f->faixa == 0 && escolherNoCabecalho(f, p, n) < 0) return -1;
  while (proximo(&it, &id, &d, &t)) {
    Iter j; unsigned long fid; const unsigned char *fd; long ft;
    int numero = 0, tipo = 0, ehAss = 0, ehTexto = 0, ehPgs = 0, refInvalida = 0; const unsigned char *priv = NULL; long privN = 0;
    if (id != ID_TRACKENTRY) continue;
    j.p = d; j.n = t; j.o = 0;
    while (proximo(&j, &fid, &fd, &ft)) {
      if (fid == ID_TRACKNUMBER) numero = (int)lerUint(fd, ft);
      else if (fid == ID_TRACKTYPE) tipo = (int)lerUint(fd, ft);
      else if (fid == ID_CODECID) {
        ehAss = ft >= 10 && (!strncmp((const char *)fd, "S_TEXT/ASS", 10) ||
                             !strncmp((const char *)fd, "S_TEXT/SSA", 10));
        ehTexto = (ft == 11 && !memcmp(fd, "S_TEXT/UTF8", 11)) ||
                  (ft == 13 && !memcmp(fd, "S_TEXT/WEBVTT", 13));
        ehPgs = ft == 10 && !memcmp(fd, "S_HDMV/PGS", 10);
      }
      else if (fid == ID_CODECPRIV) { priv = fd; privN = ft; }
      else if (fid == 0x55AA && lerUint(fd, ft)) refInvalida = 1;
      else if (fid == 0x6D80) refInvalida = 1;
      else if (fid == 0x536E) {
        char nome[96]; size_t k = (size_t)ft < sizeof nome - 1 ? (size_t)ft : sizeof nome - 1;
        memcpy(nome, fd, k); nome[k] = 0;
        for (size_t x = 0; x < k; x++) if (nome[x] >= 'A' && nome[x] <= 'Z') nome[x] += 'a' - 'A';
        if (strstr(nome, "forced") || strstr(nome, "sign") || strstr(nome, "song") ||
            strstr(nome, "letreiro") || strstr(nome, "forzad") || strstr(nome, "forc") ||
            strstr(nome, "comment") || strstr(nome, "coment")) refInvalida = 1;
      }
    }
    if (f->faixa < 0) {
      if (tipo != 17 || ordinalLeg++ != -f->faixa - 1) continue;
      f->faixa = numero;
    } else if (numero != f->faixa) continue;
    f->refInvalida = refInvalida;
    // #421: the same SubRip as the external ones, including in the pre-fetch.
    if (!ehAss && ehTexto && aceitaTexto) {
      f->texto = 1;
      f->corpoTam = 0;
      if (!corpoAnexar(f, "", 0)) return -1;
      if (f->prebusca) prebuscaTextoSoltar(f);
      printf("[mkvass] faixa %d e texto simples (SubRip pelo overlay do app)\n", f->faixa);
      fflush(stdout);
      return 1;
    }
    if (ehPgs && aceitaImagem) {
      f->pgs = pgs_novo();
      if (!f->pgs) return -1;
      f->texto = f->imagem = 1;
      f->corpoTam = 0;
      if (!corpoAnexar(f, "", 0)) return -1;
      if (f->prebusca) prebuscaTextoSoltar(f);
      printf("[mkvass] faixa %d e PGS (bitmap decodificado pelo app)\n", f->faixa);
      fflush(stdout);
      return 1;
    }
    if (!ehAss || !priv) return -1;
    // libass starts here, with the ASS track already found, and not when the thread is
    // born: the warm-up reads the whole fonts folder into memory (106 MB on the C9, 2-12 s
    // and +65-120 MB of RSS on webOS), and before, it ran on every pre-fetch, even for MP4
    // and MKV without ASS. 2.0.1: 35 of 38 people with "[ass] libass iniciado" in the log
    // never loaded an ASS track in that log.
    // The next episode only collects: it does not warm up or swap the current renderer.
    if (!f->independente) assrender_preaquecer();
    return montarCabecalho(f, priv, privN) ? 1 : -1;
  }
  return 0;
}

// Reads the header: EBML, Segment, and the level-1 elements that fit in the first
// window. What the SeekHead points outside to is fetched later.
// Request ceiling that the host has already taught (rede_corte_host), 0 = none.
static long tetoHost(const Fio *f) {
  long t = rede_corte_host(f->url);
  if (t <= 0 && strcmp(f->url, f->urlOrig)) t = rede_corte_host(f->urlOrig);
  return t > 0 ? t : 0;
}

// First read: 16 KB; in the pre-fetch 64 KB, but never more than the host's ceiling.
// On a CDN that cuts, each extra piece is a round trip (1.2 s on the C9).
static long tamCabecalho(const Fio *f) {
  long n = f->prebusca ? MKVASS_CAB_PRE : MKVASS_CAB, t = tetoHost(f);
  if (t > 0 && n > t) n = t > MKVASS_CAB ? t : MKVASS_CAB;
  return n;
}

static int lerCabecalho(Fio *f) {
  long n = 0, o = 0; int ui = 0, ut = 0; unsigned long id; long tam; Off segTam;
  int achouTracks = 0, achouInfo = 0, achouAttachments = 0, tracksVisto = 0;
  unsigned char *p = rangeInsistir(f, 0, tamCabecalho(f), &n);
  if (!p) return MKVASS_NOGO_REDE;
  if (n < 64 || lerId(p, n, &ui) != ID_EBML) { free(p); return MKVASS_NOGO_NAO_MKV; }
  // Keeps the start of the file for the video probe (mkvass_cabecalho) in video.c.
  if (f->prebusca) {
    unsigned char *c = malloc((size_t)n);
    if (c) {
      memcpy(c, p, (size_t)n);
      pthread_mutex_lock(&estadoDoFio(f)->trava);
      if (f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar) {
        free(estadoDoFio(f)->cab); estadoDoFio(f)->cab = c; estadoDoFio(f)->cabN = n; c = NULL;
        snprintf(estadoDoFio(f)->cabUrl, sizeof estadoDoFio(f)->cabUrl, "%s", f->urlOrig);
      }
      pthread_mutex_unlock(&estadoDoFio(f)->trava);
      free(c);
    }
  }
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam < 0) { free(p); return MKVASS_NOGO_NAO_MKV; }
  o = ui + ut + tam;
  if (lerId(p + o, n - o, &ui) != ID_SEGMENT) { free(p); return MKVASS_NOGO_NAO_MKV; }
  // 64 bits: o Segment de um filme 4K passa de 2 GiB (#269).
  segTam = lerTam64(p + o + ui, n - o - ui, &ut);
  if (segTam == -1) { free(p); return MKVASS_NOGO_NAO_MKV; }
  o += ui + ut;
  f->segIni = o;
  // The Segment's size is the end of the file for the scan: asking beyond it is a 416
  // that rede.c returns as a failure. -2 = unknown (streaming).
  f->segFim = segTam >= 0 && segTam <= LLONG_MAX - o ? o + segTam : -1;
  f->primeiroCluster = -1;
  f->escala = 1000000UL;
  f->posTracks = f->posCues = f->posInfo = f->posAttachments = f->posSeek2 = -1;
  while (o < n) {
    id = lerId(p + o, n - o, &ui);
    if (!id) break;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam < 0) break;
    o += ui + ut;
    if (o + tam > n) {             // elemento passa da janela: o SeekHead resolve
      // Without a SeekHead saying where Tracks is, its own start serves (#308: Tracks of
      // 96 KB in a remux without a SeekHead for it).
      if (id == ID_TRACKS && f->posTracks < 0) f->posTracks = f->segIni + (o - ui - ut - f->segIni);
      break;
    }
    if (id == ID_SEEKHEAD) { f->seekHeadVisto = 1; lerSeekHead(f, p + o, tam); }
    else if (id == ID_INFO) { lerInfo(f, p + o, tam); achouInfo = 1; }
    else if (id == ID_TRACKS) {
      tracksVisto = 1;
      achouTracks = lerTracks(f, p + o, tam);
      if (achouTracks < 0) { free(p); return MKVASS_NOGO_FAIXA; }
    }
    else if (id == ID_ATTACHMENTS) {
      achouAttachments = lerAttachments(f, p + o, tam);
      if (!achouAttachments) { free(p); return MKVASS_NOGO_REDE; }
      f->fontesCompletas = 1;
    }
    else if (id == ID_CLUSTER) { f->primeiroCluster = o - ui - ut; break; }
    o += tam;
  }
  free(p);
  // Outside the window: one extra trip, only when the SeekHead knows where.
  if (!achouInfo && f->posInfo >= 0) {
    p = rangeInsistir(f, f->posInfo, 4096, &n);
    if (p) { ui = 0; if (lerId(p, n, &ui) == ID_INFO) { tam = lerTam(p + ui, n - ui, &ut);
               if (tam > 0 && ui + ut + tam <= n) lerInfo(f, p + ui + ut, tam); }
             free(p); }
  }
  /* Attachments usually sit after Tracks and outside the first window. Most muxers'
   * SeekHead points to them: we read the element's size first and only then fetch the
   * bytes, without downloading the video. */
  //
  // IN THE BACKGROUND (#92): on the C9 each Range costs ~1.2 s, and the sources came in
  // two requests first, so the first speech waited for them. Now the request goes to the
  // pool and the loop keeps collecting; when the sources arrive, the next delivery
  // reloads with them (avancarFontes).
  //
  // ONE CONNECTION ONLY (host that cuts Range): the sources do not go out in parallel
  // with the Cues. They are DEFERRED (step 4) until the thread is idle, with the
  // subtitle window already collected (buscarFontesAdiadas). Before, the Cues waited for
  // the whole attachment (#92, v1.4.7: 5.6 MB cut at 11929 bytes, four times). In the
  // pre-fetch with the video still closed they do go out in parallel anyway: there is no
  // video to compete with for the connection, and it was after the video that the
  // report's CDN was cutting.
  if (!achouAttachments && !f->fontesCompletas && f->posAttachments >= 0) {
    if (foraDoTeto(f)) {
      f->jobFontes = submeter(f, f->posAttachments, 64);
      f->fontesPasso = f->jobFontes ? 1 : 3;
    } else f->fontesPasso = 4;
  }
  if (achouAttachments) f->fontesCompletas = 1;
  else if (f->posAttachments < 0 && f->seekHeadVisto) f->fontesCompletas = 1;
  if (!achouTracks) {
    // Tracks is whole in the window and the track is not there: nothing to fetch.
    if (tracksVisto || f->posTracks < 0) return MKVASS_NOGO_FAIXA;
    p = rangeInsistir(f, f->posTracks, 64L * 1024, &n);
    if (!p) return MKVASS_NOGO_REDE;
    ui = 0;
    if (lerId(p, n, &ui) != ID_TRACKS) { free(p); return MKVASS_NOGO_SEM_RANGE; }
    tam = lerTam(p + ui, n - ui, &ut);
    // #308: a fansub's CodecPrivate (styles and typesetting) takes Tracks to 96 KB; with
    // the fixed 64 KB above, the element came in cut and the ASS track became "not ASS",
    // going to the TV as plain text. Now it requests the whole element (cap MKVASS_CORPO_MAX,
    // the same as the ASS body).
    if (tam > 0 && tam <= MKVASS_CORPO_MAX && ui + ut + tam > n) {
      long total = ui + ut + tam;
      free(p);
      p = rangeInsistir(f, f->posTracks, total, &n);
      if (!p) return MKVASS_NOGO_REDE;
      ui = 0;
      if (lerId(p, n, &ui) != ID_TRACKS) { free(p); return MKVASS_NOGO_SEM_RANGE; }
      tam = lerTam(p + ui, n - ui, &ut);
    }
    if (tam <= 0 || ui + ut + tam > n) { free(p); return MKVASS_NOGO_FAIXA; }
    // #308: the label probe (mkv.c) reads the header kept in estadoDoFio(f)->cab; with the
    // whole Tracks now in hand, it extends the header to the end of it.
    if (f->prebusca && f->posTracks > 0) {
      pthread_mutex_lock(&estadoDoFio(f)->trava);
      if (f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar && estadoDoFio(f)->cab && estadoDoFio(f)->cabN >= f->posTracks && estadoDoFio(f)->cabN < f->posTracks + n) {
        long ptr = (long)f->posTracks, nn = ptr + n;
        unsigned char *nc = malloc((size_t)nn);
        if (nc) {
          memcpy(nc, estadoDoFio(f)->cab, (size_t)ptr); memcpy(nc + ptr, p, (size_t)n);
          free(estadoDoFio(f)->cab); estadoDoFio(f)->cab = nc; estadoDoFio(f)->cabN = nn;
        }
      }
      pthread_mutex_unlock(&estadoDoFio(f)->trava);
    }
    achouTracks = lerTracks(f, p + ui + ut, tam);
    free(p);
    if (achouTracks <= 0) return MKVASS_NOGO_FAIXA;
  }
  return 0;
}

// May the sources go to the pool NOW, alongside the subtitle's Ranges? With more than
// one extra connection, or in the pre-fetch with the video closed.
static int fontesEmParalelo(const Fio *f) { return foraDoTeto(f); }

// Advances the sources' request. `esperar`: 0 only looks; 1 waits for the request in
// the air (single connection: range() does not leave while it is in the air); 2 waits
// until the end, requesting what is missing (idle thread, or the complete sidecar,
// which requires the sources). With a single connection and esperar < 2, the next
// step (the data after the header, or a re-request) is DEFERRED instead of going out
// in parallel. Returns 1 when the sources have just come in.
static int avancarFontes(Fio *f, int esperar) {
  long n = 0; unsigned char *p;
  if (f->fontesPasso != 1 && f->fontesPasso != 2) return 0;
  if (!esperar && !jobPronto(f->jobFontes)) return 0;
  { Off ji = f->jobFontes->ini; long jn = f->jobFontes->n; int resto = 0, passo = f->fontesPasso;
    pthread_mutex_lock(&PT); while (f->jobFontes->estado != 2) pthread_cond_wait(&PFeito, &PT);
    resto = f->jobFontes->resto; pthread_mutex_unlock(&PT);
    p = colherJobDe(f, f->jobFontes, &n, 1);
    f->jobFontes = NULL;
    // Network failure on the sources' request (the 429 of a CDN that accepts one
    // connection, which this request in parallel with the Cues provokes): asks again, up
    // to three times. Before, the subtitle carried on without the fansub's sources. A
    // refused remainder is not repeated: it would be the same cut (#92, v1.4.7).
    if (!p && !resto && !f->definitivo && f->fontesRepetidas < 3 && minhaVez(f)) {
      f->fontesRepetidas++;
      if (esperar < 2 && !fontesEmParalelo(f)) {
        f->fontesPasso = passo == 1 ? 4 : 5;
        f->fontesDadosIni = ji; f->fontesCabN = passo == 1 ? f->fontesCabN : jn;
        printf("[mkvass] fontes anexadas: adiadas para quando a janela estiver colhida (%d/3)\n",
               f->fontesRepetidas);
        fflush(stdout);
        return 0;
      }
      f->jobFontes = submeter(f, ji, jn);
      if (f->jobFontes) {
        printf("[mkvass] fontes anexadas: pedido de novo (%d/3)\n", f->fontesRepetidas);
        fflush(stdout);
        // With esperar 1 (range() with a single connection), ONLY the request that was in the
        // air is waited for; the new one runs in parallel only if that is allowed.
        if (esperar == 2) return avancarFontes(f, 2);
        return 0;
      }
    } }
  if (f->fontesPasso == 1) {
    int ai, at = 0; long an;
    if (!p || n < 2) { free(p); f->fontesPasso = 3; goto falhou; }
    ai = larguraDe(p[0]);
    an = ai > 0 && ai < n ? lerTam(p + ai, n - ai, &at) : -1;
    if (an <= 0 || an > MKVASS_CORPO_MAX) { free(p); f->fontesPasso = 3; goto falhou; }
    if (ai + at + an <= n) {
      int ok = lerAttachments(f, p + ai + at, an);
      free(p); f->fontesPasso = 3;
      if (!ok) goto falhou;
    } else {
      free(p);
      f->fontesCabN = an;
      f->fontesDadosIni = f->posAttachments + ai + at;
      // Single connection: the data (MBs, sometimes) does not go out alongside the Cues.
      if (esperar < 2 && !fontesEmParalelo(f)) { f->fontesPasso = 5; return 0; }
      f->jobFontes = submeter(f, f->fontesDadosIni, an);
      f->fontesPasso = f->jobFontes ? 2 : 3;
      if (!f->jobFontes) goto falhou;
      if (esperar == 2) return avancarFontes(f, 2);
      return 0;
    }
  } else {
    int ok = p && n >= f->fontesCabN && lerAttachments(f, p, f->fontesCabN);
    free(p); f->fontesPasso = 3;
    if (!ok) goto falhou;
  }
  f->fontesCompletas = 1;
  // The next delivery is "first" again: cleared, passes the sources, reloads. Also on a
  // resume (herdar), since the previous thread may have died before the sources. An
  // orphan (deliveries < 0) stays an orphan.
  if (f->entregas >= 0) f->entregas = 0;
  // A resume only reloads if the sources are not yet in this generation's libass.
  { int temFontes;
    pthread_mutex_lock(&estadoDoFio(f)->trava); temFontes = estadoDoFio(f)->fontesLegG && estadoDoFio(f)->fontesLegG == f->legG; pthread_mutex_unlock(&estadoDoFio(f)->trava);
    if (f->nFontes && !temFontes) f->herdar = 0; }
  f->sujo = 1;
  printf("[mkvass] fontes anexadas: %d, %ld ms desde a escolha\n", f->nFontes, agoraMs() - f->t0);
  fflush(stdout);
  return 1;
falhou:
  // The subtitle does NOT go to the TV because of this: the overlay stays, and libass
  // draws with the app's sources. (The old message, "segue com as da TV", was false:
  // nothing changed owner here. What handed the track back to the TV was the failure
  // count, which now does not include the sources.)
  f->fontesFalharam = 1;
  printf("[mkvass] fontes anexadas indisponiveis: usando as do app (HTTP %d, curl %d, %s)\n",
         f->ultSt, f->ultErro, momentoVideo(f));
  fflush(stdout);
  return 0;
}

// DEFERRED sources (single connection, see lerCabecalho): requested now, with the
// thread idle and the subtitle window already collected, and awaited here. Returns 1
// when they came in (the next delivery reloads with them).
static int buscarFontesAdiadas(Fio *f) {
  if ((f->fontesPasso != 4 && f->fontesPasso != 5) || f->prebusca) return 0;
  if (f->fontesPasso == 4) { f->jobFontes = submeter(f, f->posAttachments, 64); f->fontesPasso = 1; }
  else { f->jobFontes = submeter(f, f->fontesDadosIni, f->fontesCabN); f->fontesPasso = 2; }
  if (!f->jobFontes) { f->fontesPasso = 3; return 0; }
  printf("[mkvass] fontes anexadas: pedidas agora, com a janela da legenda ja colhida (uma conexao so)\n");
  fflush(stdout);
  return avancarFontes(f, 2);
}

// --- Cues ----------------------------------------------------------------------

static int cmpPonto(const void *a, const void *b) {
  const Ponto *x = a, *y = b;
  if (x->tempo < y->tempo) return -1;
  if (x->tempo > y->tempo) return 1;
  if (x->cluster != y->cluster) return x->cluster < y->cluster ? -1 : 1;
  return x->rel < y->rel ? -1 : x->rel > y->rel;
}

// --- scan: when the index does not point to the track's blocks -----------------

// A Cluster candidate for the scan: absolute position and the index's CueTime.
typedef struct { Off cluster; unsigned long tempo; } ClVarre;

static int cmpClVarre(const void *a, const void *b) {
  const ClVarre *x = a, *y = b;
  return x->cluster < y->cluster ? -1 : x->cluster > y->cluster;
}

static int anexarClVarre(ClVarre **v, int *n, int *cap, Off cluster, unsigned long tempo) {
  if (*n >= MKVASS_MAX_PONTOS) return 1;
  if (*n >= *cap) {
    int nc = *cap ? *cap * 2 : 64;
    ClVarre *nv = realloc(*v, (size_t)nc * sizeof *nv);
    if (!nv) return 0;
    *v = nv; *cap = nc;
  }
  (*v)[*n].cluster = cluster; (*v)[*n].tempo = tempo; (*n)++;
  return 1;
}

// Walks the level-1 elements from the Segment up to the first Cluster: a 16-byte Range
// per element (SeekHead, Info, Tracks, Attachments, Tags: half a dozen trips). Only
// called when there are no Cues to say where the Clusters are, and the first one did
// not fit the header window (multi-MB attached sources before the video, the fansub case).
static int acharPrimeiroCluster(Fio *f) {
  Off o = f->segIni; int passos = 0;
  while (passos++ < 32 && (f->segFim < 0 || o < f->segFim)) {
    long n = 0; Off tam; int ui = 0, ut = 0; unsigned long id;
    unsigned char *p = rangeInsistir(f, o, 16, &n);
    if (!p) return 0;
    id = lerId(p, n, &ui);
    tam = id ? lerTam64(p + ui, n - ui, &ut) : -1;
    free(p);
    if (!id || tam == -1) return 0;
    if (id == ID_CLUSTER) { f->primeiroCluster = o; return 1; }
    if (tam == -2) return 0;
    o += ui + ut + tam;
  }
  return 0;
}

// Replaces the block index with the list of Clusters to scan (sorted, no repeats).
// See `varreEncadeia` in the struct.
static int armarVarredura(Fio *f, ClVarre *v, int n, int encadeia) {
  int i, k = 0;
  qsort(v, (size_t)n, sizeof *v, cmpClVarre);
  free(f->pontos);
  f->pontos = calloc((size_t)n, sizeof *f->pontos);
  if (!f->pontos) { f->nPontos = 0; return 0; }
  for (i = 0; i < n; i++) {
    if (k && f->pontos[k - 1].cluster == v[i].cluster) continue;
    f->pontos[k].cluster = v[i].cluster; f->pontos[k].rel = -1;
    f->pontos[k].tempo = v[i].tempo; f->pontos[k].colhido = 0;
    f->pontos[k].cursor = 0; f->pontos[k].cursorTs = -1.0; k++;
  }
  f->nPontos = k;
  f->varredura = 1; f->varreEncadeia = encadeia;
  return k > 0;
}

// No Cues at all: a single stretch, from the first Cluster to the end of the Segment,
// read by the cursor inside the window, with a bitrate jump on seek.
static int armarVarreduraInteira(Fio *f) {
  ClVarre v;
  if (f->primeiroCluster < 0 && !acharPrimeiroCluster(f)) return 0;
  v.cluster = f->primeiroCluster; v.tempo = 0;
  if (!armarVarredura(f, &v, 1, 1)) return 0;
  f->varreInteira = 1; f->varreTs = -1.0;
  return 1;
}

// UNREADABLE CUES (#92, v1.4.7). The Cues sits at the END of the file; in the report its
// Range was cut at 77465 bytes and the rest refused. Without it, instead of handing the
// track to the TV, it SCANS the Clusters near the playhead: the byte is estimated by
// playhead x (size / duration), with the Duration of the Info and the size of the
// Segment, and it resynchronizes at the next Cluster (id 1F 43 B6 75, see
// ressincronizar). From there it reads the block headers and only the payload of the
// subtitle track. Requests go out in pieces of the host's ceiling (rede_corte_host,
// 32 KB at minimum) through rede_baixar_trecho_st itself. Only when the failure is from
// the host that CUTS (learned cut, or refused remainder): an ordinary network failure
// stays NOGO_REDE, and the next attempt reads the Cues, which is much cheaper than scanning.
static int cuesPorVarredura(Fio *f, const char *porque) {
  long teto = tetoHost(f);
  if (f->definitivo || !minhaVez(f)) return MKVASS_NOGO_REDE;
  if (!f->restoRecusado && teto <= 0) return MKVASS_NOGO_REDE;
  printf("[mkvass] Cues ilegivel (%s, %s): varrendo os Clusters perto do playhead "
         "(salto por bitrate, pedidos de ate %ld KB)\n", porque, momentoVideo(f),
         (teto > 0 ? teto : MKVASS_VARRE_CH) / 1024);
  fflush(stdout);
  // The scan is another attempt: the refused remainder of the Cues does not condemn it.
  f->restoRecusado = 0; f->falhas = 0;
  if (armarVarreduraInteira(f)) return 0;
  return MKVASS_NOGO_REDE;
}

static int lerCues(Fio *f) {
  long n = 0, tam; int ui = 0, ut = 0; unsigned char *p;
  Iter it; unsigned long id; const unsigned char *d; long t;
  int semRel = 0, cap = 256, r = 0;
  // Clusters cited by the index: those of the track ITSELF (CuePoint without
  // CueRelativePosition) and those of the OTHERS (the video). They serve the scan when the
  // per-block index does not exist.
  ClVarre *daFaixa = NULL, *doVideo = NULL;
  int nFaixa = 0, capFaixa = 0, nVideo = 0, capVideo = 0;
  // CHAINED SEEKHEAD (owner, 16/10, log 21: Baka and Test [KH] S1-01). mkvpropedit, with
  // no space in the SeekHead at the start, leaves ONE entry in it pointing to a second
  // SeekHead at the end of the file, and that one says where the Cues are. Without
  // following it, the subtitle downloaded the whole file (~128 MB per minute) assuming
  // there was no index.
  if (f->posCues < 0 && f->posSeek2 > 0) {
    long n2 = 0; int u1 = 0, u2 = 0;
    long quer = f->segFim > f->posSeek2 && f->segFim - f->posSeek2 < 4096 ? (long)(f->segFim - f->posSeek2) : 4096;
    unsigned char *q = rangeInsistir(f, f->posSeek2, quer, &n2);
    unsigned long id2 = q ? lerId(q, n2, &u1) : 0;
    long t2 = id2 == ID_SEEKHEAD ? lerTam(q + u1, n2 - u1, &u2) : -1;
    Off antes = f->posSeek2;
    if (t2 > 0 && u1 + u2 + t2 <= n2) lerSeekHead(f, q + u1 + u2, t2);
    f->posSeek2 = -1;   // nunca encadeia de novo
    printf("[mkvass] faixa %d: segundo SeekHead em %lld (%s): Cues %s\n", f->faixa, (long long)antes,
           id2 == ID_SEEKHEAD ? "lido" : "ilegivel", f->posCues >= 0 ? "achado" : "nao listado");
    fflush(stdout);
    free(q);
  }
  // No Cues in the SeekHead: there is no index at all. Scans from the first Cluster.
  if (f->posCues < 0) return armarVarreduraInteira(f) ? 0 : MKVASS_NOGO_SEM_INDICE;
  // ONE Range with margin (MKVASS_CUES_1) instead of "16 bytes to read the size, and then
  // the body": on the C9 each trip costs ~1.5 s. The Cues of a 24-min episode fits
  // comfortably; bigger than that, the rest comes in a second request. On a host with a
  // CEILING (it cuts Range), the 256 KB would go out in eight pieces, one per trip: the
  // first request is the size of the ceiling, and only what is missing of the element comes
  // afterwards (the "Cues maior que a primeira leitura" path). The end of the Segment also
  // limits it: there are no Cues after it.
  { long primeiro = MKVASS_CUES_1, t = tetoHost(f);
    if (t > 0 && t < primeiro) primeiro = t;
    if (f->segFim > f->posCues && f->posCues + primeiro > f->segFim) primeiro = (long)(f->segFim - f->posCues);
    p = rangeInsistir(f, f->posCues, primeiro, &n); }
  if (!p) return cuesPorVarredura(f, f->restoRecusado ? "resto recusado" : "o host corta Range");
  id = lerId(p, n, &ui);
  if (id != ID_CUES) {
    // The start of the file where we asked for the end: the server ignored the Range.
    // Another thing here: the SeekHead lies about the Cues, so the scan is worth it.
    if (n >= 4 && lerId(p, n, &ui) == ID_EBML) { free(p); return MKVASS_NOGO_SEM_RANGE; }
    free(p);
    return armarVarreduraInteira(f) ? 0 : MKVASS_NOGO_SEM_INDICE;
  }
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam <= 0 || tam > MKVASS_CUES_MAX) {
    free(p);
    return armarVarreduraInteira(f) ? 0 : MKVASS_NOGO_SEM_INDICE;
  }
  if (ui + ut + tam <= n) {
    memmove(p, p + ui + ut, (size_t)tam);
  } else {
    long falta = ui + ut + tam - n, m = 0;
    unsigned char *q = realloc(p, (size_t)(ui + ut + tam)), *resto;
    if (!q) { free(p); return MKVASS_NOGO_REDE; }
    p = q;
    resto = rangeInsistir(f, f->posCues + n, falta, &m);
    if (!resto || m < falta) {
      free(resto); free(p);
      return cuesPorVarredura(f, f->restoRecusado ? "resto recusado" : "o host corta Range");
    }
    memcpy(p + n, resto, (size_t)falta); free(resto);
    memmove(p, p + ui + ut, (size_t)tam);
  }
  n = tam;
  f->pontos = calloc((size_t)cap, sizeof *f->pontos);
  if (!f->pontos) { free(p); return MKVASS_NOGO_REDE; }
  it.p = p; it.n = tam; it.o = 0;
  while (proximo(&it, &id, &d, &t)) {
    Iter j; unsigned long cid; const unsigned char *cd; long ct;
    unsigned long tempo = 0;
    if (id != ID_CUEPOINT) continue;
    j.p = d; j.n = t; j.o = 0;
    while (proximo(&j, &cid, &cd, &ct)) {
      if (cid == ID_CUETIME) tempo = lerUint(cd, ct);
      else if (cid == ID_CUETRACKPOS) {
        Iter k = { cd, ct, 0 }; unsigned long kid; const unsigned char *kd; long kt;
        long trk = -1, rel = -1; Off cl = -1;
        while (proximo(&k, &kid, &kd, &kt)) {
          if (kid == ID_CUETRACK)   trk = (long)lerUint(kd, kt);
          if (kid == ID_CUECLUSTER) cl  = lerPos(kd, kt);
          if (kid == ID_CUERELPOS)  rel = (long)lerUint(kd, kt);
        }
        if (cl < 0 || cl > LLONG_MAX - f->segIni) continue;
        if (trk != f->faixa) {
          if (!anexarClVarre(&doVideo, &nVideo, &capVideo, f->segIni + cl, tempo)) r = MKVASS_NOGO_REDE;
          continue;
        }
        if (!anexarClVarre(&daFaixa, &nFaixa, &capFaixa, f->segIni + cl, tempo)) r = MKVASS_NOGO_REDE;
        // Without CueRelativePosition the point stays with rel = -1: the Cluster is known and
        // will be read whole (colherCluster). Before, this sent the WHOLE track to the scan.
        if (rel < 0) semRel++;
        if (f->nPontos >= MKVASS_MAX_PONTOS) { f->indiceCortado = 1; continue; }
        if (f->nPontos >= cap) {
          Ponto *nv = realloc(f->pontos, (size_t)cap * 2 * sizeof *nv);
          if (!nv) break;
          f->pontos = nv; cap *= 2;
        }
        f->pontos[f->nPontos].cluster = f->segIni + cl;
        f->pontos[f->nPontos].rel = rel;
        f->pontos[f->nPontos].tempo = tempo;
        f->pontos[f->nPontos].colhido = 0;
        f->nPontos++;
      }
    }
  }
  free(p);
  if (r) { free(daFaixa); free(doVideo); return r; }
  if (f->nPontos) {
    free(daFaixa); free(doVideo);
    qsort(f->pontos, (size_t)f->nPontos, sizeof *f->pontos, cmpPonto);
    f->semRel = semRel;
    if (f->indiceCortado) {
      printf("[mkvass] faixa %d: o indice tem mais de %d pontos — o que passa disso fica de fora "
             "e a faixa nao fecha completa\n", f->faixa, MKVASS_MAX_PONTOS);
      fflush(stdout);
    }
    if (semRel)
      printf("[mkvass] faixa %d: %d de %d CuePoints sem CueRelativePosition — "
             "o Cluster deles e lido inteiro, na janela do playhead\n", f->faixa, semRel, f->nPontos);
    return 0;
  }
  // The index has no CuePoint for the track. Before, this was a no-go and the track went
  // back to the TV renderer. Now it SCANS: by the track's own list (only left over when
  // the points cap cut everything), otherwise by the video's (a Cluster may be missing
  // between two points, so it chains), otherwise the whole file.
  if (nFaixa)      r = armarVarredura(f, daFaixa, nFaixa, 0) ? 0 : MKVASS_NOGO_SEM_REL;
  else if (nVideo) r = armarVarredura(f, doVideo, nVideo, 1) ? 0 : MKVASS_NOGO_SEM_INDICE;
  else             r = armarVarreduraInteira(f) ? 0 : MKVASS_NOGO_SEM_INDICE;
  free(daFaixa); free(doVideo);
  // "No index" because of a Range that failed on the path (acharPrimeiroCluster) is a
  // NETWORK failure, transient: not the file (see mkvass_recuo_ms).
  if (r == MKVASS_NOGO_SEM_INDICE && f->falhas) r = MKVASS_NOGO_REDE;
  return r;
}

// --- blocos --------------------------------------------------------------------

static double segundosDe(const Fio *f, unsigned long unidades) {
  return (double)unidades * (double)f->escala / 1e9;
}

// Cluster header: width (id + size) and the Timestamp, which is the first child in
// everything the muxers produce. A 24-byte Range per new Cluster; repeats come out of
// the ring.
static const ClCache *cluster(Fio *f, Off pos) {
  int i; long n = 0; int ui = 0, ut = 0; long tam; unsigned char *p; ClCache *c;
  for (i = 0; i < CL_CACHE; i++) if (f->cl[i].hdr && f->cl[i].pos == pos) return &f->cl[i];
  p = range(f, pos, 24, &n);
  if (!p) return NULL;
  if (lerId(p, n, &ui) != ID_CLUSTER) { free(p); return NULL; }
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam == -1) { free(p); return NULL; }
  c = &f->cl[f->clProx]; f->clProx = (f->clProx + 1) % CL_CACHE;
  c->pos = pos; c->hdr = ui + ut; c->temTs = 0; c->ts = 0;
  { long o = ui + ut; int vi = 0, vt = 0;
    if (o < n && lerId(p + o, n - o, &vi) == ID_TIMESTAMP) {
      long vt2 = lerTam(p + o + vi, n - o - vi, &vt);
      if (vt2 > 0 && o + vi + vt + vt2 <= n) { c->ts = lerUint(p + o + vi + vt, vt2); c->temTs = 1; }
    } }
  free(p);
  return c;
}

/* Frame sizes of a laced Block. The first byte of the payload is the number of frames
 * minus one; the Xiph, fixed and EBML formats differ only in how the first N-1 sizes
 * are written. */
static int tamanhosLace(const unsigned char *p, long n, unsigned flags,
                        long **saida, int *nFrames, long *cab) {
  long *tam = NULL, pos = 0, soma = 0;
  int i, nf;
  if (!(flags & 0x06)) {
    tam = calloc(1, sizeof *tam);
    if (!tam) return 0;
    tam[0] = n; *saida = tam; *nFrames = 1; *cab = 0; return 1;
  }
  if (n < 1) return 0;
  nf = (int)p[pos++] + 1;
  if (nf < 1 || nf > 256) return 0;
  tam = calloc((size_t)nf, sizeof *tam);
  if (!tam) return 0;
  if ((flags & 0x06) == 0x02) {             /* Xiph lacing */
    for (i = 0; i < nf - 1; i++) {
      long v = 0;
      do {
        if (pos >= n) { free(tam); return 0; }
        unsigned b = p[pos++];
        if (v > n - pos || b > n - pos - v) { free(tam); return 0; }
        v += b;
      } while (p[pos - 1] == 255);
      if (soma > n - pos || v > n - pos - soma) { free(tam); return 0; }
      tam[i] = v; soma += v;
    }
  } else if ((flags & 0x06) == 0x04) {      /* fixed-size lacing */
    long resto = n - pos;
    if (resto < 0 || resto % nf) { free(tam); return 0; }
    for (i = 0; i < nf - 1; i++) tam[i] = resto / nf;
    soma = tam[0] * (nf - 1);
  } else {                                  /* EBML lacing */
    int w = 0; long v;
    v = lerVint(p + pos, n - pos, &w);
    if (v < 0) { free(tam); return 0; }
    tam[0] = v; soma = v; pos += w;
    if (soma > n - pos) { free(tam); return 0; }
    for (i = 1; i < nf - 1; i++) {
      long long raw = lerVint64(p + pos, n - pos, &w), delta;
      if (raw < 0) { free(tam); return 0; }
      pos += w;
      /* The bias uses the 7*w bits of DATA, including for w=8. Doing it in long overflowed
       * on the 32-bit ARM, and LONG_MAX gave another value on the host. */
      delta = raw - ((1LL << (7 * w - 1)) - 1LL);
      if (delta < -(long long)tam[i - 1] ||
          delta > (long long)(n - pos) - tam[i - 1]) { free(tam); return 0; }
      tam[i] = (long)((long long)tam[i - 1] + delta);
      if (soma > n - pos || tam[i] > n - pos - soma) { free(tam); return 0; }
      soma += tam[i];
    }
  }
  if (pos > n || soma > n - pos) { free(tam); return 0; }
  tam[nf - 1] = n - pos - soma;
  *saida = tam; *nFrames = nf; *cab = pos;
  return 1;
}

// Interprets ONE block (BlockGroup or SimpleBlock) in p[0..n). Returns the bytes it
// occupies (to walk to the next one), 0 when it is not the track's or does not close,
// and -k when k bytes are missing for the block to fit in the window.
static long lerBloco(Fio *f, const unsigned char *p, long n, const ClCache *cl,
                     unsigned long cueTempo) {
  int ui = 0, ut = 0; unsigned long id; long tam, total;
  const unsigned char *bl = NULL; long blN = 0; unsigned long dur = 0; int temDur = 0;
  id = lerId(p, n, &ui);
  if (id != ID_BLOCKGROUP && id != ID_SIMPLEBLOCK) return 0;
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam <= 0) return 0;
  if (tam > LONG_MAX - ui - ut) return 0;
  total = ui + ut + tam;
  if (total > n) return -(total - n);
  if (id == ID_BLOCKGROUP) {
    Iter it = { p + ui + ut, tam, 0 }; unsigned long gid; const unsigned char *gd; long gt;
    while (proximo(&it, &gid, &gd, &gt)) {
      if (gid == ID_BLOCK) { bl = gd; blN = gt; }
      else if (gid == ID_BLOCKDUR) { dur = lerUint(gd, gt); temDur = 1; }
    }
  } else { bl = p + ui + ut; blN = tam; }
  if (!bl || blN < 4) return total;
  { int vt = 0; long trk = lerVint(bl, blN, &vt); int rel; unsigned flags;
    double ini, fim;
    if (trk != f->faixa || vt + 3 > blN) return total;
    rel = (int)(short)((bl[vt] << 8) | bl[vt + 1]);
    flags = bl[vt + 2];
    // Start = the Cluster's Timestamp + the block's relative. Without a Timestamp in the
    // Cluster (should not happen), the CueTime is the same thing seen from the index.
    ini = cl->temTs ? segundosDe(f, cl->ts) + (double)rel * (double)f->escala / 1e9
                    : segundosDe(f, cueTempo);
    fim = ini + (temDur ? segundosDe(f, dur) : MKVASS_DUR_PADRAO);
    if (fim <= ini) fim = ini + 0.5;
    f->durCerta = temDur;
    {
      const unsigned char *frames = bl + vt + 3;
      long framesN = blN - vt - 3, cab, *tams = NULL, off = 0;
      int nf = 0, fi;
      if (!tamanhosLace(frames, framesN, flags, &tams, &nf, &cab)) return total;
      for (fi = 0; fi < nf; fi++) {
        if (tams[fi] > 0 && anexarEvento(f, frames + cab + off, tams[fi], ini, fim)) {
          f->sujo = 1;
          // The speech arrived when it should already have been on screen (or had already left).
          // Before the seek/choice it is expected; in the middle of the film it is the symptom.
          if (f->posRef > 0 && fim <= f->posRef) f->perdidos++;
          else if (f->posRef > 0 && ini < f->posRef) {
            f->atrasados++;
            if (f->atrasados <= 20)
              printf("[mkvass] fala %.3f-%.3f colhida TARDE: playhead %.3f (%+.0f ms)\n",
                     ini, fim, f->posRef, (f->posRef - ini) * 1000.0);
          }
        }
        off += tams[fi];
      }
      free(tams);
    }
    return total;
  }
}

static int blocoDaFaixa(const Fio *f, const unsigned char *p, long n);

// Interprets the points [i..j] from a buffer that starts at file byte `bufIni`. Same
// contract as colherGrupo.
static int colherDoBuffer(Fio *f, int i, int j, unsigned char *p, long n, Off bufIni,
                          const ClCache *cl) {
  int k;
  for (k = i; k <= j; k++) {
    // The difference is small (it fits in the buffer) only when the point is in it.
    Off oo = f->pontos[k].cluster + cl->hdr + f->pontos[k].rel - bufIni;
    long o = oo >= 0 && oo < n ? (long)oo : -1;
    // Only a block of THIS track counts: lerBloco also "accepts" a video block (it returns
    // the size to walk past), and the point would come out collected with no speech.
    long r = (o >= 0 && o < n && blocoDaFaixa(f, p + o, n - o))
           ? lerBloco(f, p + o, n - o, cl, f->pontos[k].tempo) : 0;
    if (r < 0) {
      // A speech bigger than the window: completes it with a Range just for it.
      long falta = -r, m = 0;
      unsigned char *q = malloc((size_t)(n - o + falta));
      unsigned char *resto = q ? range(f, bufIni + n, falta, &m) : NULL;
      if (q && resto && m >= falta) {
        memcpy(q, p + o, (size_t)(n - o)); memcpy(q + (n - o), resto, (size_t)falta);
        r = lerBloco(f, q, n - o + falta, cl, f->pontos[k].tempo);
      }
      if (q && (!resto || m < falta)) { free(q); free(resto); return -2; }
      free(q); free(resto);
    }
    if (r == 0) {
      // The index position does not fall on a block of the track. Before, the point was given
      // up and the speech vanished; now it goes back to the queue so the Cluster is read
      // whole (colherCluster).
      f->pontos[k].rel = -1; f->pontos[k].colhido = 0;
      if (++f->relRuins <= 3)
        printf("[mkvass] CueRelativePosition nao aponta um bloco da faixa (%.3f s): "
               "o Cluster sera lido inteiro\n", segundosDe(f, f->pontos[k].tempo));
      continue;
    }
    f->pontos[k].colhido = 1;
    f->nColhidos++;
  }
  return 1;
}

// 1 when p[0..n) begins with a block (BlockGroup with Block first, or SimpleBlock) of
// this track. Only the header: the block may go past the window.
static int blocoDaFaixa(const Fio *f, const unsigned char *p, long n) {
  int ui = 0, ut = 0, vt = 0; unsigned long id; long tam, blN;
  const unsigned char *bl;
  id = lerId(p, n, &ui);
  if (id != ID_BLOCKGROUP && id != ID_SIMPLEBLOCK) return 0;
  tam = lerTam(p + ui, n - ui, &ut);
  if (tam < 4) return 0;
  bl = p + ui + ut; blN = n - ui - ut; if (blN > tam) blN = tam;
  if (id == ID_BLOCKGROUP) {
    int bi = 0, bt = 0; long bn;
    if (lerId(bl, blN, &bi) != ID_BLOCK) return 0;
    bn = lerTam(bl + bi, blN - bi, &bt);
    if (bn < 4 || bi + bt + bn > tam) return 0;
    bl += bi + bt; blN -= bi + bt;
  }
  return lerVint(bl, blN, &vt) == f->faixa && vt > 0;
}

// GUESS of the Cluster header: id (4 bytes) + size (1 to 8). CueRelativePosition counts
// from the Cluster's DATA, so the block is at cluster + 5..12 + rel. A Range covering
// the eight possible places finds the block without the 24-byte header Range: HALF the
// requests, because in anime subtitles almost every speech falls in a different
// Cluster. The Start comes from CueTime (the absolute timestamp of the block, per the
// spec). It only holds with ONE place that matches; ambiguous or none, it goes back to
// the header path.
// Returns: 1 collected, 0 network, -2 short response, 2 guess did not serve.
static int colherPorPalpite(Fio *f, int i, int j) {
  Off cl0 = f->pontos[i].cluster;
  Off base = cl0 + 5 + f->pontos[i].rel;
  long len = 7 + f->pontos[j].rel - f->pontos[i].rel + MKVASS_BLOCO;
  long n = 0; unsigned char *p; int h, achou = 0, bate = 0, r;
  ClCache *c;
  p = range(f, base, len, &n);
  if (!p) return 0;
  if (n < len) { free(p); return -2; }
  for (h = 5; h <= 12; h++)
    if (blocoDaFaixa(f, p + (h - 5), n - (h - 5))) { achou = h; bate++; }
  if (bate != 1) { free(p); f->palpitesFalhos++; return 2; }
  c = &f->cl[f->clProx]; f->clProx = (f->clProx + 1) % CL_CACHE;
  c->pos = cl0; c->hdr = achou; c->temTs = 0; c->ts = 0;
  f->palpites++;
  r = colherDoBuffer(f, i, j, p, n, base, c);
  free(p);
  return r;
}

static const ClCache *clusterVisto(const Fio *f, Off pos) {
  int k;
  for (k = 0; k < CL_CACHE; k++) if (f->cl[k].hdr && f->cl[k].pos == pos) return &f->cl[k];
  return NULL;
}

static int temPre(const Fio *f, Off ini, long n) {
  int k;
  for (k = 0; k < MKVASS_PREBUSCA; k++)
    if (f->pre[k] && f->pre[k]->ini == ini && f->pre[k]->n == n) return 1;
  return 0;
}

// From the scan (defined further on): the first window of a stretch.
static long varreTam(const Fio *f, Off o, Off fim, long precisa);
static Off varreFim(const Fio *f, int i);

// The Range colherGrupo will request for [i..j]: by the known header, or the guess's.
static void rangeDoGrupo(const Fio *f, int i, int j, Off *ini, long *n) {
  const ClCache *cl = clusterVisto(f, f->pontos[i].cluster);
  Off cl0 = f->pontos[i].cluster;
  // Scan: the first window of the stretch (the same calculation as garantir).
  if (f->varredura || f->pontos[i].rel < 0) { *ini = cl0; *n = varreTam(f, cl0, varreFim(f, i), 16); return; }
  // Guess already in the air for this group: this is what colherGrupo will use.
  if (cl && temPre(f, cl0 + 5 + f->pontos[i].rel,
                   7 + f->pontos[j].rel - f->pontos[i].rel + MKVASS_BLOCO)) cl = NULL;
  if (cl) { *ini = cl0 + cl->hdr + f->pontos[i].rel;
            *n = f->pontos[j].rel - f->pontos[i].rel + MKVASS_BLOCO; }
  else    { *ini = cl0 + 5 + f->pontos[i].rel;
            *n = 7 + f->pontos[j].rel - f->pontos[i].rel + MKVASS_BLOCO; }
}

// --- scan: read the Clusters when the index does not point to the blocks ------

static void entregar(Fio *f);

// Byte window of the scan: [ini, ini+n) of the file, in one buffer. `eof`: the server
// returned less than requested with no known end, so there is no more file after the window.

// Size of the scan's next request from `o`, without going past `fim` (0 = unknown). The
// SAME calculation in the pre-fetch (rangeDoGrupo), otherwise the Range requested in
// advance would not match what the scan asks for.
static long varreTam(const Fio *f, Off o, Off fim, long precisa) {
  long ch = f->varreCh > 0 ? f->varreCh : MKVASS_VARRE_CH;
  long len = precisa > ch ? precisa : ch;
  if (fim > 0 && o + len > fim) len = (long)(fim - o);
  return len;
}

// End of the stretch of point i: the Cluster of the next point, or the end of the Segment
// (0 = unknown: reads until the server returns less than requested).
static Off varreFim(const Fio *f, int i) {
  // By the track's index (colherCluster) the next point may be in the SAME Cluster: the
  // stretch goes to the end of the Segment and stops at the end of this Cluster
  // (varreEncadeia = 0).
  if (f->varredura && i + 1 < f->nPontos) return f->pontos[i + 1].cluster;
  return f->segFim > 0 ? f->segFim : 0;
}

// Guarantees `precisa` bytes from `o` in the window, requesting another Range when it is
// needed. *out points to byte `o`; *disp says how many there are from there to the end of
// the window. Returns 1 ok; 2 stretch/file ended; 0 the network failed; -2 short response
// within a known end (truncated).
static int garantir(Fio *f, Janela *w, Off o, long precisa, Off fim,
                    const unsigned char **out, long *disp) {
  long n = 0, len; unsigned char *p;
  if (fim > 0 && o + precisa > fim) precisa = (long)(fim - o);
  if (precisa <= 0) return 2;
  if (w->p && o >= w->ini && o + precisa <= w->ini + w->n) {
    *out = w->p + (o - w->ini); *disp = (long)(w->ini + w->n - o); return 1;
  }
  if (w->p && w->eof && o >= w->ini) {
    if (o >= w->ini + w->n) return 2;
    *out = w->p + (o - w->ini); *disp = (long)(w->ini + w->n - o); return 1;
  }
  len = varreTam(f, o, fim, precisa);
  if (len <= 0) return 2;
  p = range(f, o, len, &n);
  if (!p) return 0;
  free(w->p); w->p = p; w->ini = o; w->n = n; w->eof = n < len;
  if (n < precisa) return fim > 0 ? -2 : 2;
  *out = p; *disp = n;
  return 1;
}

// --- coverage (no-Cues-at-all mode) --------------------------------------------

static const Cob *cobQueContem(const Fio *f, Off b) {
  int k;
  for (k = 0; k < f->nCob; k++) if (b >= f->cob[k].b0 && b < f->cob[k].b1) return &f->cob[k];
  return NULL;
}

static const Cob *cobNoTempo(const Fio *f, double t) {
  int k;
  for (k = 0; k < f->nCob; k++) if (t >= f->cob[k].t0 && t <= f->cob[k].t1) return &f->cob[k];
  return NULL;
}

// Records [b0,b1) as read, merging with neighbours that touch it.
static void cobAdicionar(Fio *f, Off b0, Off b1, double t0, double t1) {
  int k;
  if (b1 <= b0) return;
  for (k = 0; k < f->nCob; k++) {
    Cob *c = &f->cob[k];
    if (b0 <= c->b1 && b1 >= c->b0) {
      if (b0 < c->b0) { c->b0 = b0; c->t0 = t0; }
      if (b1 > c->b1) { c->b1 = b1; c->t1 = t1; }
      // May have touched the next one: merges once.
      { int m; for (m = 0; m < f->nCob; m++) {
          Cob *d = &f->cob[m];
          if (d == c || d->b0 > c->b1 || d->b1 < c->b0) continue;
          if (d->b0 < c->b0) { c->b0 = d->b0; c->t0 = d->t0; }
          if (d->b1 > c->b1) { c->b1 = d->b1; c->t1 = d->t1; }
          f->cob[m] = f->cob[--f->nCob]; break; } }
      return;
    }
  }
  if (f->nCob < MKVASS_COB) { Cob c = { b0, b1, t0, t1 }; f->cob[f->nCob++] = c; }
}

// 1 when a single read stretch goes from the first Cluster to the end of the Segment.
static int cobCompleta(const Fio *f) {
  const Cob *c = cobQueContem(f, f->primeiroCluster);
  return c && f->segFim > 0 && c->b1 >= f->segFim;
}

// Finds the next Cluster from `byte`, looking for id 1F 43 B6 75 and checking that what
// follows is a valid size and a Timestamp (E7). It is the classic Matroska
// resynchronization. Returns the position and the time of the Cluster in *ts; -1 if it
// is not found within 4 MB.
static Off ressincronizar(Fio *f, Off byte, double *ts) {
  int tent;
  for (tent = 0; tent < 8; tent++) {
    long n = 0, k; unsigned char *p;
    long len = f->varreCh > 0 ? f->varreCh : MKVASS_VARRE_CH;
    if (f->segFim > 0 && byte + len > f->segFim) len = (long)(f->segFim - byte);
    if (len < 16) return -1;
    p = range(f, byte, len, &n);
    if (!p) return -1;
    for (k = 0; k + 16 <= n; k++) {
      int ut = 0, ti = 0, tt = 0; long tam, tn; unsigned long v;
      if (p[k] != 0x1F || p[k + 1] != 0x43 || p[k + 2] != 0xB6 || p[k + 3] != 0x75) continue;
      tam = lerTam(p + k + 4, n - k - 4, &ut);
      if (tam == -1 || (tam > 0 && f->segFim > 0 && byte + k + 4 + ut + tam > f->segFim + 1)) continue;
      if (lerId(p + k + 4 + ut, n - k - 4 - ut, &ti) != ID_TIMESTAMP) continue;
      tn = lerTam(p + k + 4 + ut + ti, n - k - 4 - ut - ti, &tt);
      if (tn < 1 || tn > 8 || k + 4 + ut + ti + tt + tn > n) continue;
      v = lerUint(p + k + 4 + ut + ti + tt, tn);
      *ts = segundosDe(f, v);
      free(p);
      return byte + k;
    }
    free(p);
    // No Cluster in the window: carries on (the window is smaller than a 4K Cluster).
    byte += n > 8 ? n - 8 : n;
    if (n < len) return -1;
  }
  return -1;
}

// Sets the cursor of the no-Cues mode where the window [pos - atras, pos + janela] asks.
// Stays as it is if the cursor already serves; uses what was already read when the
// playhead came back inside a covered stretch; otherwise it JUMPS: estimates the byte by
// bitrate (Duration from Info) and resynchronizes at the next Cluster. Without Duration
// there is no jump: the scan stays sequential (limited by the window, so a long seek waits
// for the playhead... and the network).
static void posicionarVarredura(Fio *f, double pos) {
  Ponto *p = &f->pontos[0];
  double alvo = pos - MKVASS_VARRE_ATRAS_SEG / 3.0, ts = -1.0;
  const Cob *c;
  Off byte, b = -1; int tent;
  if (f->varreTs >= 0.0 && f->varreTs >= pos - MKVASS_VARRE_ATRAS_SEG &&
      f->varreTs <= pos + MKVASS_VARRE_JANELA_SEG) return;
  // We already read the playhead's time: continues from the end of that stretch.
  c = cobNoTempo(f, pos);
  if (c) { p->cursor = c->b1; p->cursorTs = -1.0; f->varreTs = c->t1; return; }
  if (alvo <= 0.0) { p->cursor = f->primeiroCluster; p->cursorTs = -1.0; f->varreTs = 0.0; return; }
  if (f->varreDur <= 1.0 || f->segFim <= f->primeiroCluster) return;
  byte = f->primeiroCluster + (Off)((double)(f->segFim - f->primeiroCluster) * (alvo / f->varreDur));
  for (tent = 0; tent < 4; tent++) {
    if (byte < f->primeiroCluster) byte = f->primeiroCluster;
    if (byte >= f->segFim) byte = f->segFim - MKVASS_VARRE_CH;
    b = ressincronizar(f, byte, &ts);
    if (b < 0) return;
    // Accepts up to 60 s before the target (it costs scanning that) and never after it.
    if (ts <= alvo + 2.0 && ts >= alvo - 60.0) break;
    byte = b + (Off)((alvo - ts) * (double)(f->segFim - f->primeiroCluster) / f->varreDur);
    if (ts > alvo) byte -= MKVASS_VARRE_CH;   // overshot forward: back up a little more
  }
  if (b < 0) return;
  c = cobQueContem(f, b);
  if (c) { p->cursor = c->b1; f->varreTs = c->t1; }
  else   { p->cursor = b; f->varreTs = ts; }
  p->cursorTs = -1.0;
  f->varreSaltou = 1;
  printf("[mkvass] varredura saltou para %.0f s (byte %lld, alvo %.0f s, playhead %.0f s)\n",
         f->varreTs, p->cursor, alvo, pos);
  fflush(stdout);
}

// Scans the stretch of point i: from its Cluster to the Cluster of the next point (or only
// this Cluster, when the list came from the track itself). Reads in windows of
// MKVASS_VARRE_CH and SKIPS the blocks of other tracks that go past the window: the next
// request starts at the end of them, without downloading the video payload. Each block of
// the track goes into the body through the same lerBloco as the indexed path.
// STOPS when a Cluster starts after `tLim` (end of the media window), keeping the cursor to
// resume from there. Returns 1 when the stretch is finished, 3 when it stopped at the window
// (or a track switch interrupted it), 0 if the network failed, -2 on a short response.
// By the index: the block at offset `rel` of the data of Cluster `pos` already came in via
// the CueRelativePosition of another point. Reading the whole Cluster does not repeat it.
static int relJaColhido(const Fio *f, Off pos, long rel) {
  int k;
  if (f->varredura) return 0;
  for (k = 0; k < f->nPontos; k++)
    if (f->pontos[k].cluster == pos && f->pontos[k].rel == rel && f->pontos[k].colhido == 1) return 1;
  return 0;
}

static int varrerTrecho(Fio *f, int i, double tLim) {
  // The window LIVES in the Fio: the next stretch usually starts inside it (the tail of the
  // previous Range), and a local window per stretch would downgrade that.
  Janela *wp = &f->jan;
  Off ini = f->pontos[i].cursor > 0 ? f->pontos[i].cursor : f->pontos[i].cluster;
  Off o = ini, fim = varreFim(f, i); long t0 = agoraMs();
  unsigned long cueTempo = f->pontos[i].tempo;
  double tsIni = -1.0, tsFim = -1.0;
  int r = 3, clusters = 0, blocos = 0, terminou = 0;
  // The cursor's Cluster is already known and still outside the window: nothing to do, and no
  // network. Each idle poll cost a 512 KB window.
  if (f->pontos[i].cursor > 0 && f->pontos[i].cursorTs >= 0.0 && tLim > 0.0 &&
      f->pontos[i].cursorTs > tLim) return 3;
  while (fim <= 0 || o < fim) {
    const unsigned char *p; long disp, tam; Off dados, clFim; int ui = 0, ut = 0, g;
    unsigned long id; ClCache cl;
    if (!minhaVez(f)) goto sair;
    // No-Cues mode: what was already read (before a jump) is skipped.
    if (f->varreInteira && f->nCob) {
      const Cob *c = cobQueContem(f, o);
      if (c) {
        if (tsIni >= 0.0) cobAdicionar(f, ini, o, tsIni, tsFim);
        ini = o = c->b1; tsIni = tsFim = c->t1; f->varreTs = c->t1;
        if (c->t1 > tLim) goto sair;
        continue;
      }
    }
    g = garantir(f, wp, o, 16, fim, &p, &disp);
    if (g == 2) break;
    if (g != 1) { r = g; goto sair; }
    id = lerId(p, disp, &ui);
    if (!id) break;
    tam = lerTam(p + ui, disp - ui, &ut);
    if (tam == -1) break;
    if (id != ID_CLUSTER) {
      // By the index (colherCluster) the CueClusterPosition MUST be a Cluster; anything else is a
      // wrong index, and walking from there until one is found would read the file.
      if (!f->varredura) { f->trechoSemCluster = 1; break; }
      if (tam == -2) break;             // unknown size outside Cluster: no way to skip
      o += ui + ut + tam; continue;
    }
    dados = o + ui + ut;
    clFim = tam == -2 ? fim : dados + tam;
    if (fim > 0 && (clFim <= 0 || clFim > fim)) clFim = fim;
    cl.pos = o; cl.hdr = ui + ut; cl.ts = 0; cl.temTs = 0;
    // The Timestamp is the first child: it decides HERE whether the Cluster is still in the
    // window. Outside it, the cursor stays at the start of the Cluster and the thread sleeps.
    { long ctam2, cab2; int cui2 = 0, cut2 = 0;
      g = garantir(f, wp, dados, 16, clFim > 0 ? clFim : fim, &p, &disp);
      if (g == 1 && lerId(p, disp, &cui2) == ID_TIMESTAMP) {
        ctam2 = lerTam(p + cui2, disp - cui2, &cut2); cab2 = cui2 + cut2;
        if (ctam2 > 0 && ctam2 <= 8 && garantir(f, wp, dados, cab2 + ctam2, clFim > 0 ? clFim : fim, &p, &disp) == 1) {
          double ts = segundosDe(f, lerUint(p + cab2, ctam2));
          if (tLim > 0.0 && ts > tLim) {
            f->pontos[i].cursor = cl.pos; f->pontos[i].cursorTs = ts;
            goto sair;
          }
          f->varreTs = ts;
          if (tsIni < 0.0) tsIni = ts;
          tsFim = ts;
        }
      } else if (g != 1 && g != 2) { r = g; goto sair; } }
    clusters++;
    o = dados;
    while (clFim <= 0 || o < clFim) {
      long ctam, cab; Off cfim; int cui = 0, cut = 0; unsigned long cid;
      Off lim = clFim > 0 ? clFim : fim;
      if (!minhaVez(f)) goto sair;
      g = garantir(f, wp, o, 16, lim, &p, &disp);
      if (g == 2) { o = clFim > 0 ? clFim : o; if (clFim <= 0) fim = o; break; }
      if (g != 1) { r = g; goto sair; }
      cid = lerId(p, disp, &cui);
      if (!cid) { o = clFim > 0 ? clFim : o; if (clFim <= 0) fim = o; break; }
      ctam = lerTam(p + cui, disp - cui, &cut);
      if (ctam < 0) { o = clFim > 0 ? clFim : o; if (clFim <= 0) fim = o; break; }
      cab = cui + cut; cfim = o + cab + ctam;
      if (cid == ID_TIMESTAMP && ctam > 0 && ctam <= 8) {
        g = garantir(f, wp, o, cab + ctam, lim, &p, &disp);
        if (g == 1) { cl.ts = lerUint(p + cab, ctam); cl.temTs = 1; }
        else if (g != 2) { r = g; goto sair; }
      } else if ((cid == ID_SIMPLEBLOCK || cid == ID_BLOCKGROUP) && ctam > 0) {
        // Only the block's header decides whether it is the track's; the video payload stays where
        // it is.
        long peek = cab + ctam; if (peek > 40) peek = 40;
        g = garantir(f, wp, o, peek, lim, &p, &disp);
        if (g == 1 && ctam <= MKVASS_VARRE_BLOCO && blocoDaFaixa(f, p, disp) &&
            !relJaColhido(f, cl.pos, (long)(o - dados))) {
          g = garantir(f, wp, o, cab + ctam, lim, &p, &disp);
          if (g == 1) {
            if (lerBloco(f, p, cab + ctam, &cl, cueTempo) > 0) blocos++;
            // The first speech goes right away; the following ones at the pace of MKVASS_ENTREGA_MS.
            if (f->sujo && (!f->primeiraFala || agoraMs() - f->ultEntrega >= MKVASS_ENTREGA_MS))
              entregar(f);
          } else if (g != 2) { r = g; goto sair; }
        } else if (g != 1 && g != 2) { r = g; goto sair; }
      }
      o = cfim;
    }
    // Cluster inteiro lido: o cursor avanca (o ponto retoma daqui se parar).
    f->pontos[i].cursor = o; f->pontos[i].cursorTs = -1.0;
    if (!f->varreEncadeia) break;
  }
  // End of the stretch. In no-Cues mode it only counts as finished if the coverage is
  // continuous from the first Cluster to the end of the Segment (no gaps from jumps).
  if (f->varreInteira) {
    if (tsIni >= 0.0) cobAdicionar(f, ini, o, tsIni, tsFim);
    tsIni = -1.0;
    f->pontos[i].cursor = fim > 0 ? fim : o;
    terminou = cobCompleta(f);
  } else terminou = 1;
  r = terminou ? 1 : 3;
sair:
    if (f->varreInteira && tsIni >= 0.0) cobAdicionar(f, ini, o, tsIni, tsFim);
  if (terminou) {
    f->pontos[i].colhido = 1; f->nColhidos++;
    if (f->nColhidos <= 3 || blocos)
      printf("[mkvass] trecho %d/%d varrido: %d Cluster(s), %d bloco(s) da faixa, %ld ms\n",
             i + 1, f->nPontos, clusters, blocos, agoraMs() - t0);
  }
  return r;
}

// Next scan stretch INSIDE the window: the Cluster that contains the playhead always goes
// in; then those that start up to `janela` s ahead; behind, only up to MKVASS_VARRE_ATRAS_SEG.
// Beyond that: -1, and the thread sleeps. This is what stops the scan from downloading the
// whole file.
static int proximoVarre(const Fio *f, double pos) {
  int i, ult = -1;
  for (i = 0; i < f->nPontos; i++) {
    if (segundosDe(f, f->pontos[i].tempo) <= pos) ult = i; else break;
  }
  for (i = 0; i < f->nPontos; i++) {
    double t = segundosDe(f, f->pontos[i].tempo);
    if (f->pontos[i].colhido) continue;
    if (t > pos + (f->lateral ? MKVASS_LATERAL_SEG : MKVASS_VARRE_JANELA_SEG)) break;
    if (i != ult && t < pos - MKVASS_VARRE_ATRAS_SEG) continue;
    return i;
  }
  return -1;
}

static void dormir(Fio *f, long ms) {
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar) {
    struct timespec rt; clock_gettime(CLOCK_REALTIME, &rt);
    rt.tv_nsec += ms * 1000000L;
    while (rt.tv_nsec >= 1000000000L) { rt.tv_sec++; rt.tv_nsec -= 1000000000L; }
    pthread_cond_timedwait(&estadoDoFio(f)->sinal, &estadoDoFio(f)->trava, &rt);
  }
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
}

// --- pre-busca: adocao ------------------------------------------------------------

static void prebuscaFase(Fio *f, int fase) {
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao) estadoDoFio(f)->nColhidos = f->nColhidos;   // o player loga o que chegou
  if (f->g == estadoDoFio(f)->geracao && estadoDoFio(f)->prebuscaFase) estadoDoFio(f)->prebuscaFase = fase;
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
}

// Defined before lerTracks: when the track chosen in the pre-fetch is plain TEXT, the
// player is released right away (phase 2): the TV draws the native one while the cues arrive
// in the background. Collection proceeds normally.
static void prebuscaTextoSoltar(Fio *f) {
  prebuscaFase(f, 2);
  printf("[mkvass] pre-busca de texto: video solto, colheita segue em segundo plano\n");
  fflush(stdout);
}

// faixas.c asked for this same track (mkvass_iniciar_ordinal with the url and the pre-fetch's
// ordinal): the thread starts delivering this generation's subtitle, with what it already
// collected, without requesting anything new.
static void verAdocao(Fio *f) {
  int adotou = 0;
  if (!f->prebusca) return;
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar && estadoDoFio(f)->adotar) {
    f->prebusca = 0; f->legG = estadoDoFio(f)->adotarLegG;
    f->herdar = 0; f->segurar = 0; f->entregas = 0;
    estadoDoFio(f)->adotar = 0; estadoDoFio(f)->prebusca = 0;
    if (estadoDoFio(f)->prebuscaFase == 1) estadoDoFio(f)->prebuscaFase = 2;
    adotou = 1;
  }
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  if (!adotou) return;
  if (!f->texto) assrender_preaquecer();
  printf("[mkvass] pre-busca ADOTADA (ordinal %d): %d/%d blocos ja colhidos, %zu bytes de corpo, "
         "%ld ms desde a pre-busca\n", f->ordinal, f->nColhidos, f->nPontos, f->corpoTam, agoraMs() - f->t0);
  fflush(stdout);
  // "Desde a escolha" now counts from the adoption: that is what the person sees.
  f->t0 = agoraMs();
  if (f->corpo && f->corpoTam) f->sujo = 1;
}

// The pre-fetch has reached the end of what it had to read before the video: it releases the
// player (phase 2) and SLEEPS without touching the network until it is adopted (1) or
// switched/stopped (0).
static int esperarAdocao(Fio *f) {
  prebuscaFase(f, 2);
  while (minhaVez(f)) {
    verAdocao(f);
    if (!f->prebusca) return 1;
    dormir(f, 250);
  }
  return 0;
}

// The SCAN loop (separate from the indexed loop on purpose: that one collects the whole track
// in the background because each speech costs 1 KB; this one NEVER leaves the window because
// each second costs a second of video):
//   - only stretches in [pos - atras, pos + janela]; a seek moves the window, and the next
//     stretch is the one at the new position (in no-Cues mode, a bitrate jump);
//   - PAUSES while the video buffer ahead is < MKVASS_VARRE_FOLGA_SEG (the player reports it
//     through mkvass_folga; without information it does not pause);
//   - one line per minute with the bytes scanned.
// Returns 1 when it closed COMPLETE; 0 when it left (stop, switch, network).
static double alcanceFrente(const Fio *f);
static int varrerLaco(Fio *f) {
  long ultLog = agoraMs(), bytesMarca, pausas = 0;
  int pausado = 0;
  pthread_mutex_lock(&estadoDoFio(f)->trava); bytesMarca = estadoDoFio(f)->bytes; pthread_mutex_unlock(&estadoDoFio(f)->trava);
  while (minhaVez(f)) {
    double pos, folga; int i, ocioso = 0;
    verAdocao(f);
    pthread_mutex_lock(&estadoDoFio(f)->trava);
    pos = estadoDoFio(f)->pos; folga = estadoDoFio(f)->folga; estadoDoFio(f)->nColhidos = f->nColhidos;
    pthread_mutex_unlock(&estadoDoFio(f)->trava);
    avancarFontes(f, 0);
    if (folga >= 0.0 && folga < MKVASS_VARRE_FOLGA_SEG) {
      if (!pausado) {
        pausado = 1; pausas++;
        printf("[mkvass] varredura PAUSADA: buffer de video %.0f s a frente (< %.0f s)\n",
               folga, MKVASS_VARRE_FOLGA_SEG);
        fflush(stdout);
      }
      ocioso = 1;
    } else {
      if (pausado) {
        pausado = 0;
        printf("[mkvass] varredura retomada: buffer de video %.0f s a frente\n", folga);
        fflush(stdout);
      }
      if (f->varreInteira) posicionarVarredura(f, pos);
      i = proximoVarre(f, pos);
      // Pre-fetch: the window ahead of where the video will start has already been read.
      if (f->prebusca && (i < 0 || (f->pontos[i].cursorTs >= 0.0 &&
                                    f->pontos[i].cursorTs > pos + alcanceFrente(f)))) {
        entregar(f);
        printf("[mkvass] pre-busca pronta (varredura): cursor %.0f s, %ld ms\n", f->varreTs, agoraMs() - f->t0);
        fflush(stdout);
        if (!esperarAdocao(f)) return 0;
        entregar(f);
        continue;
      }
      if (i < 0) ocioso = 1;
      else if (f->pontos[i].cursor > 0 && f->pontos[i].cursorTs >= 0.0 &&
               f->pontos[i].cursorTs > pos + (f->lateral ? MKVASS_LATERAL_SEG : MKVASS_VARRE_JANELA_SEG)) ocioso = 1;
      else {
        int r;
        f->posRef = pos;
        r = varrerTrecho(f, i, pos + (f->lateral ? MKVASS_LATERAL_SEG : f->prebusca ? MKVASS_PREBUSCA_SEG : MKVASS_VARRE_JANELA_SEG));
        if (r == -2) {
          if (definirEstadoSeAtual(f, MKVASS_NOGO_REDE)) {
            printf("[mkvass] Range curto na varredura: desistindo\n"); fflush(stdout);
          }
          return 0;
        }
        if (r == 0) {
          if (f->restoRecusado) {
            if (definirEstadoSeAtual(f, MKVASS_NOGO_RESTO)) {
              printf("[mkvass] varredura: o servidor recusou o resto (HTTP %d, curl %d, %s)\n",
                     f->ultSt, f->ultErro, momentoVideo(f));
              fflush(stdout);
            }
            return 0;
          }
          if (f->falhas >= MKVASS_FALHAS_MAX) {
            if (definirEstadoSeAtual(f, f->definitivo ? MKVASS_NOGO_HTTP : MKVASS_NOGO_REDE)) {
              printf("[mkvass] %d Ranges falhados seguidos na varredura: parando esta tentativa "
                     "(HTTP %d, curl %d)\n", f->falhas, f->ultSt, f->ultErro);
              fflush(stdout);
            }
            return 0;
          }
          recuar(f);
        }
        if (r == 3) ocioso = 1;
      }
    }
    if (f->sujo && (!f->primeiraFala || ocioso || agoraMs() - f->ultEntrega >= MKVASS_ENTREGA_MS))
      entregar(f);
    if (agoraMs() - ultLog >= 60000L) {
      long bytes;
      pthread_mutex_lock(&estadoDoFio(f)->trava); bytes = estadoDoFio(f)->bytes; pthread_mutex_unlock(&estadoDoFio(f)->trava);
      printf("[mkvass] varredura: %ld KB no ultimo minuto, cursor %.0f s, playhead %.0f s, "
             "buffer %.0f s, %d/%d trechos, pausas %ld\n",
             (bytes - bytesMarca) / 1024, f->varreTs, pos, folga, f->nColhidos, f->nPontos, pausas);
      fflush(stdout);
      bytesMarca = bytes; ultLog = agoraMs();
    }
    if (f->nColhidos >= f->nPontos) {
      if (f->prebusca && !esperarAdocao(f)) return 0;
      if (avancarFontes(f, 2)) entregar(f);
      buscarFontesAdiadas(f);
      entregar(f);
      // Speech that did not fit the body (#384): what is there is not the whole track, and a
      // "completo" sidecar would repeat it on every reopening.
      if (!f->corpoCortou) gravarSidecar(f, 1, 0);
      pthread_mutex_lock(&estadoDoFio(f)->trava);
      if (f->g == estadoDoFio(f)->geracao) estadoDoFio(f)->nColhidos = f->nColhidos;
      pthread_mutex_unlock(&estadoDoFio(f)->trava);
      if (!definirEstadoSeAtual(f, MKVASS_COMPLETO)) return 0;
      printf("[mkvass] varredura completa: %d trecho(s), %ld Ranges, %ld ms desde a escolha (pausas %ld)\n",
             f->nPontos, estadoDoFio(f)->pedidos, agoraMs() - f->t0, pausas);
      fflush(stdout);
      return 1;
    }
    if (ocioso) { if (!pausado) buscarFontesAdiadas(f); dormir(f, 250); }
  }
  return 0;
}

// Point with no useful position (rel = -1): reads the WHOLE Cluster of the CueClusterPosition
// through the same reader as the scan, which skips video payload bigger than the window
// without downloading it, and takes every block of the track out of it. A single Cluster,
// not the chain of Clusters of the scan. Every pending point of the same Cluster goes out
// together. Returns like colherGrupo.
static int colherCluster(Fio *f, int i) {
  int k, r;
  f->trechoSemCluster = 0;
  r = varrerTrecho(f, i, 0.0);
  if (r == 3) return 1;                 // troca de faixa no meio: o laco ve
  if (r != 1) return r;
  if (f->trechoSemCluster) {
    // The index did not point to a Cluster: insisting does not help.
    f->pontos[i].colhido = 2; f->nColhidos--;
    return 1;
  }
  for (k = 0; k < f->nPontos; k++)
    if (k != i && f->pontos[k].cluster == f->pontos[i].cluster && f->pontos[k].colhido != 1) {
      f->pontos[k].colhido = 1; f->nColhidos++;
    }
  return 1;
}

// Collects the group of points [i..j] (same Cluster, close together) in a single Range.
// Marks each one as collected (1) or given up (2). Returns 1 if the network responded.
static int colherGrupo(Fio *f, int i, int j) {
  const ClCache *cl = NULL;
  Off ini; long n = 0, len; unsigned char *p; int k, r;
  // In the scan, whoever collects is varrerLaco; this path is the indexed one.
  if (f->pontos[i].rel < 0) return colherCluster(f, i);
  cl = clusterVisto(f, f->pontos[i].cluster);
  // The pre-fetch asked for the guess before another group taught this Cluster's header: it
  // uses what already came in, instead of requesting another Range.
  if (cl && temPre(f, f->pontos[i].cluster + 5 + f->pontos[i].rel,
                   7 + f->pontos[j].rel - f->pontos[i].rel + MKVASS_BLOCO)) cl = NULL;
  if (!cl) {
    r = colherPorPalpite(f, i, j);
    if (r != 2) return r;
    cl = cluster(f, f->pontos[i].cluster);
  }
  if (!cl) {
    // Range failed (NULL), or the cue does not point to a Cluster: in the second case the index
    // lies and insisting does not help.
    if (f->falhas) return 0;
    for (k = i; k <= j; k++) f->pontos[k].colhido = 2;
    return 1;
  }
  ini = f->pontos[i].cluster + cl->hdr + f->pontos[i].rel;
  // Same Cluster (grupoFim): the distance is that of the `rel`s, never of GBs.
  len = (long)(f->pontos[j].cluster + cl->hdr + f->pontos[j].rel + MKVASS_BLOCO - ini);
  p = range(f, ini, len, &n);
  if (!p) return 0;
  // A short 206 is not an invalid block: it is a truncated response. Do not turn it into
  // "given up", because the given-up ones count as complete and could close a sidecar without
  // the text. The worker converts the case into NOGO_REDE after the failure policy, preserving
  // the native fallback.
  if (n < len) { free(p); return -2; }
  r = colherDoBuffer(f, i, j, p, n, ini, cl);
  free(p);
  return r;
}

// Delivers the body to the overlay. legenda_definir_corpo REBUILDS the cue vector from
// scratch from the whole body, instead of an incremental "append". That is by choice: the
// vector needs to stay sorted, with the longest duration recalculated. Large documents cost
// more than a frame (#412), so the following batches do not hold the lock the player reads.
// Delivery is per BATCH (once per pass of the loop), not per block.
//
// On the FIRST delivery, S's mutex stays held. Checking the generation, releasing the mutex
// and only then calling legenda_definir_corpo let the track switch slip in the middle: the
// old thread published old cues after the new one was already current.
// legenda_definir_corpo only takes the subtitle's internal lock and does not call mkvass, so
// this order does not form a cycle with the callers.
// ONLY THE FIRST delivery passes the sources and loads from scratch. The following ones are
// the same document with more events: legenda_atualizar_corpo swaps the track in libass
// without erasing the frame on screen. Before, EVERY delivery (one per pass, every 1-2 s
// while collecting) erased the subtitle, turned libass off and resent the sources: the
// "pisca por lote" flicker.
// It serializes only the collectors: a resume may inherit legG, so the old batch must finish
// before the new collector's first publication.
static pthread_mutex_t entregaTrava = PTHREAD_MUTEX_INITIALIZER;
static int entregarCorpoSeAtual(Fio *f, const char *corpo) {
  int ok = 0, travado = 1;
  pthread_mutex_lock(&entregaTrava);
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar) {
    int i;
    if (!f->entregas && !(f->herdar && legenda_ligada_em(f->legG))) {
      // First load: only if the subtitle is still of the generation the choice left. Another owner
      // in between (external, another track, turned off) means this body is from a track that went away.
      if (legenda_geracao() == f->legG) {
        unsigned g;
        assrender_limpar_fontes();
        for (i = 0; i < f->nFontes; i++)
          assrender_adicionar_fonte(f->fontes[i].nome, f->fontes[i].dados,
                                    (size_t)f->fontes[i].tam);
        g = legenda_definir_corpo_se(corpo, f->legG);
        if (g) { f->legG = g; ok = 1; estadoDoFio(f)->fontesLegG = f->nFontes ? g : 0; }
      }
    } else {
      // #412: parsing/recreating the ASS can take more than 120 ms. The frame uses
      // estadoDoFio(f)->trava for step/margin/state; it does not wait for the whole document.
      // The subtitle's generation is checked atomically by *_corpo_se and by assrender. `f`
      // belongs only to this collector.
      pthread_mutex_unlock(&estadoDoFio(f)->trava);
      travado = 0;
      ok = legenda_atualizar_corpo_se(corpo, f->legG);
    }
    if (ok) f->entregas++;
    else if (f->entregas >= 0) {
      printf("[mkvass] lote da faixa %d DESCARTADO: a legenda trocou de dono (geracao %u)\n",
             f->faixa, f->legG);
      fflush(stdout);
      f->entregas = -1000000;     // logs once; never becomes the first again
    }
  }
  if (travado) pthread_mutex_unlock(&estadoDoFio(f)->trava);
  pthread_mutex_unlock(&entregaTrava);
  return ok;
}

static int contarEventos(const Fio *f) {
  int n = 0; const char *p = f->corpo;
  const char *marca = f->texto ? " --> " : "\nDialogue: ";
  size_t passo = strlen(marca);
  while (p && (p = strstr(p, marca)) != NULL) { n++; p += passo; }
  return n;
}

// ponytail: one snapshot per source, limited to the existing body. No new network cache.
static void guardarReferencia(Fio *f) {
  LegendaDocumento *doc = NULL;
  // Smaller tracks keep going through the usual full collector. This detour only covers the
  // index that already exceeds the legref/AutoSync cap of 7999 events.
  if (f->nPontos >= 8000 && f->corpo && !f->texto && !f->varredura && !f->indiceCortado &&
      !f->corpoCortou && !f->refInvalida) {
    int a = 0, melhor = 0, de = 0, ate = 0;
    // Largest sequence without gaps. Conservative cuts in the times of the neighbouring cues:
    // never includes an uncollected point (including one at the same time).
    for (int b = 0; b <= f->nPontos; b++) {
      if (b < f->nPontos && f->pontos[b].colhido == 1) continue;
      if (b - a > melhor) { melhor = b - a; de = a; ate = b; }
      a = b + 1;
    }
    if (melhor > 0) {
      LegendaDocumentoInfo info = { .flags = LEGENDA_DOC_COMPLETO | LEGENDA_DOC_JANELA };
      info.janelaInicio = de ? segundosDe(f, f->pontos[de - 1].tempo) + .01 : 0;
      info.janelaFim = ate < f->nPontos ? segundosDe(f, f->pontos[ate].tempo) - .01
                                     : segundosDe(f, f->pontos[ate - 1].tempo) + 15;
      if (info.janelaFim > info.janelaInicio) {
        snprintf(info.origem, sizeof info.origem, "Embedded");
        snprintf(info.identidade, sizeof info.identidade, "mkv-track:%d", f->faixa);
        LegendaDocumento *todo = legenda_documento_criar(f->corpo, &info);
        int n = 0, k = 0; const LegendaCue *v = legenda_documento_dados(todo, &n);
        if (todo && !(legenda_documento_info(todo)->flags & LEGENDA_DOC_COMPLETO)) n = 0;
        LegendaCue *rec = n > 0 ? malloc((size_t)n * sizeof *rec) : NULL;
        if (rec) {
          for (int i = 0; i < n; i++)
            if (v[i].inicio >= info.janelaInicio && v[i].fim <= info.janelaFim) rec[k++] = v[i];
          if (k > 0 && k < 8000) doc = legenda_documento_de_cues(rec, k, &info);
        }
        free(rec); legenda_documento_liberar(todo);
      }
    }
  }
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao) {
    legenda_documento_liberar(estadoDoFio(f)->referencia); estadoDoFio(f)->referencia = doc; doc = NULL;
    snprintf(estadoDoFio(f)->refUrl, sizeof estadoDoFio(f)->refUrl, "%s", f->urlOrig); estadoDoFio(f)->refFaixa = f->faixa;
  }
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  legenda_documento_liberar(doc);
}

static int contarDesistidos(const Fio *f);

// Decodes the pending blocks into the drawing store. The empty body only checks (and takes)
// the overlay's owner: if the subtitle changed owner, the batch disappears.
static void entregarImagens(Fio *f) {
  int i, n;
  PgsQuadro *dec;
  if (!f->nPend) return;
  // RLE + palette of a 1080p PGS takes more than a frame. The player's step also takes
  // S.trava; the decoding stays outside it. entregarCorpoSeAtual already takes the lock only
  // to check the owner.
  n = (f->entregas >= 0 && entregarCorpoSeAtual(f, "")) ? f->nPend : 0;
  dec = n ? calloc((size_t)n, sizeof *dec) : NULL;
  if (n && !dec) n = 0;
  for (i = 0; i < n; i++)
    if (!pgs_decodificar(f->pgs, f->pend[i].b, (size_t)f->pend[i].n, &dec[i])) dec[i].n = -1;
  for (i = 0; i < n; i++) {
    int publica;
    if (dec[i].n < 0) continue;
    pthread_mutex_lock(&estadoDoFio(f)->trava);
    publica = f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar;
    pthread_mutex_unlock(&estadoDoFio(f)->trava);
    if (publica) imgsub_por(f->legG, f->pend[i].ini, f->pend[i].fim, &dec[i]);
    else pgs_quadro_liberar(&dec[i]);
  }
  free(dec);
  soltarPendentes(f);
}

static void entregar(Fio *f) {
  int n;
  // The snapshot does not depend on the adoption or the overlay's owner, including in the pre-fetch.
  if (f->sujo && f->refColhidos != f->nColhidos && agoraMs() - f->refUltima >= MKVASS_ENTREGA_MS) {
    guardarReferencia(f); f->refUltima = agoraMs(); f->refColhidos = f->nColhidos;
  }
  // Non-adopted pre-fetch: collects, but the overlay is not yet this thread's.
  if (f->prebusca) { verAdocao(f); if (f->prebusca) return; }
  if (f->imagem) { entregarImagens(f); f->sujo = 0; return; }
  if (!f->sujo || !f->corpo) return;
  // TV drawing for now: only turns the overlay back on with a NEW speech (see
  // mkvass_retomar_segurando). The complete track always releases.
  if (f->segurar) {
    if (f->nColhidos <= f->colhidosIni && f->nColhidos + contarDesistidos(f) < f->nPontos) return;
    f->segurar = 0;
  }
  // Orphan (the subtitle changed owner): does not even reparse. Collection proceeds to the
  // sidecar, which the next choice of this track takes advantage of.
  if (f->entregas < 0) { f->sujo = 0; return; }
  if (!entregarCorpoSeAtual(f, f->corpo)) return;
  f->sujo = 0; f->ultEntrega = agoraMs();
  n = contarEventos(f);
  if (n > 0 && !f->primeiraFala) {
    f->primeiraFala = 1;
    printf("[mkvass] primeira entrega com fala: %d eventos, %ld ms desde a escolha (playhead %.1f s, %ld Ranges)\n",
           n, f->ultEntrega - f->t0, f->posRef, estadoDoFio(f)->pedidos);
    fflush(stdout);
  }
  f->eventosEntregues = n;
}

// Restores a partial sidecar: body and bits. Returns 1 if it served.
static int restaurarParcial(Fio *f, const char *sc) {
  const char *bits = sc + strlen(MARCA_PARCIAL), *nl = strchr(bits, '\n');
  int i;
  if (!nl || (int)(nl - bits) != f->nPontos) return 0;   // indice mudou: ignora
  free(f->corpo); f->corpo = NULL; f->corpoTam = f->corpoCap = 0;
  if (!corpoAnexar(f, nl + 1, strlen(nl + 1))) return 0;
  f->nColhidos = 0;
  for (i = 0; i < f->nPontos; i++) {
    f->pontos[i].colhido = bits[i] == '1' ? 1 : 0;
    if (bits[i] == '1') f->nColhidos++;
  }
  f->sujo = 1;
  return 1;
}

// Points the module gave up on (the index pointed to something that was not a block of this
// track). They count as done for "completo".
static int contarDesistidos(const Fio *f) {
  int i, n = 0;
  for (i = 0; i < f->nPontos; i++) if (f->pontos[i].colhido == 2) n++;
  return n;
}

// --- #384: body in a window ----------------------------------------------------
//
// The track of an anime with karaoke and frame-by-frame signs does not fit whole: in the
// report, the 8000 events of the OPENING were already 9.6 MB of body. While the body fits
// (MKVASS_CORPO_ALTO), nothing changes: the whole track is collected in the background and the
// sidecar closes complete. When it goes past, what is FAR from the playhead leaves the body and
// the corresponding points go back to the queue (collected = 0). From then on only what is
// around the playhead is collected, and a seek collects again what had left. "Complete" only
// happens if everything is collected at the same time. With the track in a window it does not
// happen, and it must not.
//
// Before, what did not fit was refused silently (corpoAnexar returned 0 and the point was marked
// as collected), from block N onwards.

// Start, in seconds, of a "Dialogue: Layer,H:MM:SS.cc,..." line of the body (the format that
// anexarEvento writes). < 0 when the line is not an event. It is parsed by hand and not with
// sscanf: some libcs measure the WHOLE string on every sscanf call, and here the string is
// the body, several MB long.
static double inicioDaLinha(const char *l, const char *fim) {
  const char *p; long v[4] = { 0, 0, 0, 0 }; int k = 0, dig = 0;
  if (fim - l < 20 || memcmp(l, "Dialogue: ", 10)) return -1.0;
  p = memchr(l + 10, ',', (size_t)(fim - l - 10));
  if (!p) return -1.0;
  for (p++; p < fim; p++) {
    if (*p >= '0' && *p <= '9') {
      if (v[k] > 1000000L) return -1.0;
      v[k] = v[k] * 10 + (*p - '0'); dig++;
    } else if (dig && ((*p == ':' && k < 2) || (*p == '.' && k == 2))) { k++; dig = 0; }
    else if (dig && *p == ',' && k == 3) return (double)v[0] * 3600.0 + (double)v[1] * 60.0 + (double)v[2] + (double)v[3] / 100.0;
    else return -1.0;
  }
  return -1.0;
}

// The points to keep for the window [a, b] s: the interval [*i0, *i1) of the index (sorted by
// time) and the cuts *ta / *tb in seconds. Each cut falls in the MIDDLE of a gap of at least
// MKVASS_DESPEJO_FOLGA_SEG between two points, walking OUTWARD until one is found. That way the
// line of a kept point is never read as outside (the start of the line is the point's, rounded
// to centiseconds), and no speech leaves the body with its point still marked, nor stays in the
// body with its point back in the queue (which would collect it twice).
static void limitesDaJanela(const Fio *f, double a, double b, int *i0, int *i1, double *ta, double *tb) {
  int n = f->nPontos, i, j;
  for (i = 0; i < n && segundosDe(f, f->pontos[i].tempo) < a; i++) {}
  while (i > 0 && i < n && segundosDe(f, f->pontos[i].tempo) -
                           segundosDe(f, f->pontos[i - 1].tempo) < MKVASS_DESPEJO_FOLGA_SEG) i--;
  for (j = i; j < n && segundosDe(f, f->pontos[j].tempo) <= b; j++) {}
  while (j > 0 && j < n && segundosDe(f, f->pontos[j].tempo) -
                           segundosDe(f, f->pontos[j - 1].tempo) < MKVASS_DESPEJO_FOLGA_SEG) j++;
  *i0 = i; *i1 = j;
  *ta = i <= 0 ? -1e300 : i >= n ? 1e300
      : (segundosDe(f, f->pontos[i - 1].tempo) + segundosDe(f, f->pontos[i].tempo)) / 2.0;
  *tb = j >= n ? 1e300 : j <= 0 ? -1e300
      : (segundosDe(f, f->pontos[j - 1].tempo) + segundosDe(f, f->pontos[j].tempo)) / 2.0;
}

// Bytes of events that stay with the cuts [ta, tb). A line that is not an event (or whose time
// cannot be read) always stays.
static size_t bytesNaJanela(const char *ev, const char *fim, double ta, double tb) {
  size_t fica = 0; const char *l = ev;
  while (l < fim) {
    const char *nl = memchr(l, '\n', (size_t)(fim - l)), *prox = nl ? nl + 1 : fim;
    double t = inicioDaLinha(l, prox);
    if (t < 0.0 || (t >= ta && t < tb)) fica += (size_t)(prox - l);
    l = prox;
  }
  return fica;
}

// Takes out of the body what is far from `pos` and returns the points to the queue. Only on the
// indexed ASS path: the scan has its own loop (already held to the window), and a plain-text
// track does not reach this size.
static void despejar(Fio *f, double pos) {
  double atras = MKVASS_MANTER_ATRAS_SEG, frente = MKVASS_MANTER_FRENTE_SEG, ta, tb;
  char *ev, *fim, *l, *w; size_t cab, antes = f->corpoTam;
  int i, i0, i1, saiu = 0;
  if (f->texto || f->varredura || !f->corpo || !f->nPontos) return;
  ev = strstr(f->corpo, CORPO_EVENTOS);
  if (!ev) return;
  ev += sizeof CORPO_EVENTOS - 1;
  cab = (size_t)(ev - f->corpo);
  fim = f->corpo + f->corpoTam;
  for (;;) {
    limitesDaJanela(f, pos - atras, pos + frente, &i0, &i1, &ta, &tb);
    if (cab + bytesNaJanela(ev, fim, ta, tb) <= (size_t)(MKVASS_CORPO_ALTO / 2) ||
        (atras <= MKVASS_ATRAS_SEG && frente <= MKVASS_URGENTE_SEG)) break;
    atras /= 2.0;  if (atras < MKVASS_ATRAS_SEG) atras = MKVASS_ATRAS_SEG;
    frente /= 2.0; if (frente < MKVASS_URGENTE_SEG) frente = MKVASS_URGENTE_SEG;
  }
  for (l = w = ev; l < fim; ) {
    char *nl = memchr(l, '\n', (size_t)(fim - l)), *prox = nl ? nl + 1 : fim;
    double t = inicioDaLinha(l, prox);
    if (t < 0.0 || (t >= ta && t < tb)) { if (w != l) memmove(w, l, (size_t)(prox - l)); w += prox - l; }
    l = prox;
  }
  f->corpoTam = (size_t)(w - f->corpo);
  f->corpo[f->corpoTam] = 0;
  for (i = 0; i < f->nPontos; i++)
    if ((i < i0 || i >= i1) && f->pontos[i].colhido == 1) { f->pontos[i].colhido = 0; saiu++; }
  f->nColhidos -= saiu; f->despejados += saiu; f->despejos++;
  // TV drawing for now (hold): a new speech still counts as "more than there is now", not "more
  // than there was before the eviction".
  if (f->colhidosIni > f->nColhidos) f->colhidosIni = f->nColhidos;
  f->janela = 1; f->manterFrente = frente; f->despejoPos = pos;
  if (f->corpoTam == antes) return;      // nothing far from the playhead: not even a log
  f->sujo = 1;
  // The first ten, then one every ten: while playing a dense opening, the eviction repeats every
  // minute or two.
  if (f->despejos <= 10 || f->despejos % 10 == 0) {
    printf("[mkvass] corpo em janela (despejo %ld, playhead %.0f s): de %zu para %zu KB, ficam %d/%d blocos "
           "entre %.0f e %.0f s — o resto da faixa volta quando o playhead chegar\n",
           f->despejos, pos, antes / 1024, f->corpoTam / 1024, f->nColhidos, f->nPontos,
           i0 < f->nPontos ? segundosDe(f, f->pontos[i0].tempo) : 0.0,
           i1 > 0 ? segundosDe(f, f->pontos[i1 - 1].tempo) : 0.0);
    fflush(stdout);
  }
}

// How far ahead of the playhead collection goes. In window mode, with the body already above the
// eviction's target (half of MKVASS_CORPO_ALTO), not beyond what the last eviction kept:
// collecting further would download what the next eviction throws away. Below the target there is
// room, and the usual window applies.
static double alcanceFrente(const Fio *f) {
  // O leitor lateral conserva a janela depois de adotado por faixas.c.
  double a = f->lateral ? MKVASS_LATERAL_SEG : f->prebusca ? MKVASS_PREBUSCA_SEG : MKVASS_JANELA_SEG;
  return f->janela && f->manterFrente < a && f->corpoTam >= (size_t)(MKVASS_CORPO_ALTO / 2)
         ? f->manterFrente : a;
}

// Next pending point by the loop's priority (see trabalhar). -1 when there is none. *noJanela says
// whether it is in [ini, fim]. With the body in a window (#384), only what is in [ini, fim] counts:
// the rest would be evicted.
static int proximoPendente(const Fio *f, double ini, double fim, int *noJanela) {
  int i, frente = -1, atras = -1;
  double pos = ini + MKVASS_ATRAS_SEG;
  int pausa = f->folgaJan >= 0.0 && f->folgaJan < MKVASS_VARRE_FOLGA_SEG;
  *noJanela = 0;
  for (i = 0; i < f->nPontos; i++) {
    double t;
    if (f->pontos[i].colhido) continue;
    t = segundosDe(f, f->pontos[i].tempo);
    // Whole-Cluster point (rel = -1): costs a VIDEO Cluster in bytes, so it follows the scan's rules,
    // only in the media window and with buffer margin. The rest of the track stays in the background.
    if (f->pontos[i].rel < 0 &&
        (pausa || t > pos + MKVASS_VARRE_JANELA_SEG || t < pos - MKVASS_VARRE_ATRAS_SEG)) continue;
    if (t >= ini && t <= fim) { *noJanela = 1; return i; }
    if (f->janela || f->lateral) { if (t > fim) break; continue; }
    if (t > fim) { if (frente < 0) frente = i; }
    else atras = i;               // the last one before ini: the nearest
  }
  return frente >= 0 ? frente : atras;
}

// End of the group that starts at i: neighbours of the same Cluster within MKVASS_JUNTAR. The SAME
// calculation in the loop and in the pre-fetch, otherwise the Range requested in advance would not
// match what colherGrupo requests.
static int grupoFim(const Fio *f, int i) {
  int j = i;
  while (j + 1 < f->nPontos && !f->pontos[j + 1].colhido &&
         f->pontos[j + 1].cluster == f->pontos[i].cluster &&
         f->pontos[j + 1].rel >= f->pontos[i].rel &&
         f->pontos[j + 1].rel - f->pontos[i].rel < MKVASS_JUNTAR &&
         (!f->lateral || segundosDe(f, f->pontos[j + 1].tempo) <= f->posRef + MKVASS_LATERAL_SEG)) j++;
  return j;
}

// Keeps up to MKVASS_PARALELOS Ranges in the air: the next groups by the loop's same priority
// (reserved with colhido = 3 only during the choice).
static void preBuscar(Fio *f, double pos) {
  int ii[MKVASS_PARALELOS], jj[MKVASS_PARALELOS], n, k, m, noAr = 0;
  f->posRef = pos;
  // Casa (2026-12-17): the player is being throttled by this host: no pre-fetch beside it.
  if (f->paralelos > 1 && freioExterno()) {
    f->paralelos = 1;
    printf("[mkvass] freio do player ativo: 1 conexao extra\n");
    fflush(stdout);
  }
  for (k = 0; k < MKVASS_PREBUSCA; k++) if (f->pre[k]) noAr++;
  for (n = 0; n < MKVASS_PARALELOS; n++) {
    int noJ, i = proximoPendente(f, pos - MKVASS_ATRAS_SEG,
                                 pos + alcanceFrente(f), &noJ);
    if (i < 0) break;
    ii[n] = i; jj[n] = grupoFim(f, i);
    for (m = ii[n]; m <= jj[n]; m++) f->pontos[m].colhido = 3;
  }
  for (k = 0; k < n; k++) for (m = ii[k]; m <= jj[k]; m++) f->pontos[m].colhido = 0;
  // A pre-fetch that serves none of the next groups (the playhead jumped, or the group was collected
  // by another path) goes out, so it does not occupy a slot.
  for (m = 0; m < MKVASS_PREBUSCA; m++) {
    int serve = 0;
    if (!f->pre[m]) continue;
    for (k = 0; k < n && !serve; k++) {
      Off ini; long len; rangeDoGrupo(f, ii[k], jj[k], &ini, &len);
      serve = f->pre[m]->ini == ini && f->pre[m]->n == len;
    }
    if (!serve && jobPronto(f->pre[m])) { long t; Job *j = f->pre[m]; f->pre[m] = NULL; free(colherJob(f, j, &t)); noAr--; }
  }
  // `paralelos` drops to 1 at the first CDN brake (see falhou): without any pre-fetch, the thread
  // requests one Range at a time and the server sees ONE connection beyond the video's. (With the
  // pre-fetch at 1, the Cluster header and the guess that the thread requests on its own still go out
  // in parallel.)
  for (k = 0; k < n && f->paralelos > 1 && foraDoTeto(f) && noAr < f->paralelos; k++) {
    Off ini; long len; int slot;
    rangeDoGrupo(f, ii[k], jj[k], &ini, &len);
    if (temPre(f, ini, len)) continue;
    for (slot = 0; slot < MKVASS_PREBUSCA && f->pre[slot]; slot++) {}
    if (slot >= MKVASS_PREBUSCA) break;
    f->pre[slot] = submeter(f, ini, len);
    if (f->pre[slot]) noAr++;
  }
}

// --- o fio -----------------------------------------------------------------------

static void *trabalhar(void *arg) {
  Fio *f = arg;
  char *sc;
  int r, fontesConfirmadas = 0;
  rede_lateral(1);

  // Waits for the previous thread to die: the two would write the same sidecar and deliver bodies to
  // the overlay out of order.
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  while (estadoDoFio(f)->vivos > 1 && f->g == estadoDoFio(f)->geracao) pthread_cond_wait(&estadoDoFio(f)->sinal, &estadoDoFio(f)->trava);
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  if (!minhaVez(f)) goto fim;

  // Pre-fetch: the track is only known after the header, and the sidecar's name depends on it. The
  // check comes further down.
  sc = NULL;
  if (!f->prebusca) {
    nomeSidecar(f->url, f->faixa, f->sidecar, sizeof f->sidecar);
    snprintf(f->sidecarFontes, sizeof f->sidecarFontes, "%s.fonts", f->sidecar);
    sc = lerSidecar(f, &fontesConfirmadas);
  }
  if (sidecarCompleto(sc)) {
    // Events and attachments use separate versions/markers. A body marker without a matching sources
    // cache cannot become a complete cache.
    if (fontesConfirmadas) {
      if (!entregarCorpoSeAtual(f, sidecarCompleto(sc))) { free(sc); goto fim; }
      if (!definirEstadoSeAtual(f, MKVASS_COMPLETO)) { free(sc); goto fim; }
      printf("[mkvass] sidecar completo %s: sem rede\n", f->sidecar);
      fflush(stdout);
      free(sc);
      goto fim;
    }
  }

  // New attempt of the same url: the final address that the previous one read.
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao && estadoDoFio(f)->urlFinal[0] && strcmp(estadoDoFio(f)->urlFinal, f->url)) {
    snprintf(f->url, sizeof f->url, "%s", estadoDoFio(f)->urlFinal);
    f->finalVisto = 1;
  }
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  if (f->finalVisto) {
    char a[120], b[120];
    printf("[mkvass] url final reaproveitada: %s -> %s\n",
           rede_url_publica(f->urlOrig, a, sizeof a), rede_url_publica(f->url, b, sizeof b));
    fflush(stdout);
  }

  r = lerCabecalho(f);
  if (!r && f->prebusca) {
    // The track chosen in the header: now the sidecar has a name, the SAME one that faixas.c's request
    // by ordinal would use (the requested url is -ordinal-1).
    // Complete: nothing more to read; just wait for adoption and deliver.
    char *c;
    nomeSidecar(f->urlOrig, -f->ordinal - 1, f->sidecar, sizeof f->sidecar);
    snprintf(f->sidecarFontes, sizeof f->sidecarFontes, "%s.fonts", f->sidecar);
    pthread_mutex_lock(&estadoDoFio(f)->trava);
    if (f->g == estadoDoFio(f)->geracao) estadoDoFio(f)->prebuscaOrdinal = f->ordinal;
    // Where the player will start: the pre-fetched window starts there.
    if (f->g == estadoDoFio(f)->geracao && f->fracIni > 0.0 && f->varreDur > 1.0) estadoDoFio(f)->pos = f->fracIni * f->varreDur;
    pthread_mutex_unlock(&estadoDoFio(f)->trava);
    c = lerSidecar(f, &fontesConfirmadas);
    const char *cc;
    if ((cc = sidecarCompleto(c)) != NULL && fontesConfirmadas) {
      printf("[mkvass] pre-busca: sidecar completo %s, sem mais rede\n", f->sidecar);
      fflush(stdout);
      if (!esperarAdocao(f) || !entregarCorpoSeAtual(f, cc) ||
          !definirEstadoSeAtual(f, MKVASS_COMPLETO)) { free(c); goto fim; }
      free(c);
      goto fim;
    }
    sc = c;
  }
  if (!r) r = lerCues(f);
  // Network failure with a definitive refusal: this is the code that goes to the sheet.
  if (r == MKVASS_NOGO_REDE && f->definitivo) r = MKVASS_NOGO_HTTP;
  if (r == MKVASS_NOGO_REDE && f->restoRecusado) r = MKVASS_NOGO_RESTO;
  // Pre-fetch with nothing to collect (no subtitle in the language, track not ASS, not MKV) or that
  // failed: not anyone's no-go, since faixas.c has not chosen anything yet. Returns to idle; the real
  // choice starts from scratch.
  if (r && f->prebusca) {
    printf("[mkvass] pre-busca sem colheita: %s (HTTP %d, curl %d, %ld ms)\n",
           r == MKVASS_NOGO_NAO_MKV ? "nao e MKV" : r == MKVASS_NOGO_FAIXA ? "nenhuma faixa de texto a colher"
           : r == MKVASS_NOGO_RESTO ? "o servidor recusou o resto" : "rede ou indice",
           f->ultSt, f->ultErro, agoraMs() - f->t0);
    fflush(stdout);
    definirEstadoSeAtual(f, MKVASS_OCIOSO);
    free(sc);
    goto fim;
  }
  if (r) {
    if (!definirEstadoSeAtual(f, r)) { free(sc); goto fim; }
    printf("[mkvass] no-go %d (faixa %d): %s (HTTP %d, curl %d)\n", r, f->faixa,
           r == MKVASS_NOGO_NAO_MKV ? "nao e MKV" :
           r == MKVASS_NOGO_SEM_RANGE ? "servidor sem Range" :
           r == MKVASS_NOGO_FAIXA ? "faixa nao e ASS" :
           r == MKVASS_NOGO_SEM_INDICE ? "sem CuePoint da faixa" :
           r == MKVASS_NOGO_SEM_REL ? "sem CueRelativePosition" :
           r == MKVASS_NOGO_HTTP ? "servidor recusou" :
           r == MKVASS_NOGO_RESTO ? "servidor recusou o resto" : "rede", f->ultSt, f->ultErro);
    fflush(stdout);
    free(sc);
    goto fim;
  }
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g != estadoDoFio(f)->geracao || estadoDoFio(f)->parar) { pthread_mutex_unlock(&estadoDoFio(f)->trava); free(sc); goto fim; }
  estadoDoFio(f)->nPontos = f->nPontos; estadoDoFio(f)->varredura = f->varredura;
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  if (f->varredura) {
    // The line that separates the #92 hypotheses in the log of whoever has no index: the app did NOT
    // hand the track to the TV, it is scanning.
    // No ';' inside the format: varredura-i18n walks back to the previous ';' to find the printf, and a
    // ';' in the text would leave it without context.
    printf("[mkvass] faixa %d: o indice nao aponta os blocos desta faixa — VARREDURA de %d trecho(s) "
           "(lista=%s, baixa os Clusters e nao so as falas, Segment ate %lld)\n",
           f->faixa, f->nPontos, f->varreEncadeia ? "cues-do-video" : "cues-da-faixa", f->segFim);
    fflush(stdout);
  }

  if (sc && !strncmp(sc, MARCA_PARCIAL, strlen(MARCA_PARCIAL)) && restaurarParcial(f, sc))
    printf("[mkvass] sidecar parcial: %d/%d blocos ja colhidos\n", f->nColhidos, f->nPontos);
  f->colhidosIni = f->nColhidos;
  free(sc);
  // #384: track bigger than what 2.0.2 collected whole. Only the playhead's window, through the same
  // reader (one connection, same Range cap, pause at the CDN brake). It never closes "completo", and
  // the sidecar comes out partial.
  if (!f->varredura && f->nPontos > MKVASS_PONTOS_INTEIRA) {
    f->janela = 1; f->manterFrente = MKVASS_MANTER_FRENTE_SEG;
    pthread_mutex_lock(&estadoDoFio(f)->trava); f->despejoPos = estadoDoFio(f)->pos; pthread_mutex_unlock(&estadoDoFio(f)->trava);
    printf("[mkvass] faixa %d: %d blocos, mais que os %d colhidos inteiros — colheita SO na janela do playhead "
           "(sem faixa inteira em segundo plano, sem sidecar completo)\n",
           f->faixa, f->nPontos, MKVASS_PONTOS_INTEIRA);
    fflush(stdout);
  }
  printf("[mkvass] faixa %d: %d blocos indexados, escala %lu ns, cabecalho %zu bytes "
         "(%ld ms desde a escolha, %ld Ranges, medio %ld ms, max %ld; fontes=%d)\n",
         f->faixa, f->nPontos, f->escala, f->corpoTam, agoraMs() - f->t0, f->redeN,
         f->redeN ? f->redeMs / f->redeN : 0, f->redeMaxMs,
         // sources: 1 requested from the pool (background), 3 read/no attachment, 0 nothing
         f->fontesPasso ? f->fontesPasso : f->fontesCompletas ? 3 : 0);
  fflush(stdout);
  entregar(f);
  if (!definirEstadoSeAtual(f, MKVASS_COLHENDO)) goto fim;

  // VARREDURA: laco proprio, preso a janela (ver varrerLaco).
  if (f->varredura) { if (varrerLaco(f)) goto fim; goto sair; }

  // The loop. Each choice takes the next pending point in this order: the window
  // [pos - atras, pos + janela] in time order; then the rest AHEAD; lastly what was left behind, from
  // nearest to farthest. This way the whole track arrives in the background (and the sidecar closes
  // complete), but the next scene's speech is always first in the queue. Before, only the window was
  // collected, and the thread slept when it ran out.
  { int janelaCheia = 0; double janelaDe = -1;
  while (minhaVez(f)) {
    double pos, ini, fim; int i, feitos = 0, colheuAlgo = 0;
    verAdocao(f);
    pthread_mutex_lock(&estadoDoFio(f)->trava);
    if (f->g != estadoDoFio(f)->geracao || estadoDoFio(f)->parar) { pthread_mutex_unlock(&estadoDoFio(f)->trava); goto sair; }
    // Publishes the collected so far, counting those the eviction returned to the queue (#384): faixas.c
    // measures progress by this number growing.
    pos = estadoDoFio(f)->pos; estadoDoFio(f)->nColhidos = f->nColhidos + (int)f->despejados; f->folgaJan = estadoDoFio(f)->folga;
    pthread_mutex_unlock(&estadoDoFio(f)->trava);
    while (feitos < MKVASS_RANGES_POR_SEG && minhaVez(f)) {
      double t; int j, noJanela;
      // #384: the body has gone past what the TV keeps. The playhead's window stays; what left goes back to
      // the queue and is collected again when the playhead arrives.
      // If not even the minimum window fit (`cheio`), nothing else enters until the playhead moves. Without
      // this, the loop would collect and evict the same stretch endlessly.
      if (f->corpoTam > (size_t)MKVASS_CORPO_ALTO) {
        if (!f->cheio || fabs(pos - f->despejoPos) >= 1.0) despejar(f, pos);
        f->cheio = f->corpoTam > (size_t)MKVASS_CORPO_ALTO;
        if (f->cheio) break;
      } else {
        f->cheio = 0;
        // Already in a window and the playhead has moved far away (seek, or minutes of playback): what remains
        // of the old stretch leaves, making room for the full window.
        if (f->janela && fabs(pos - f->despejoPos) > MKVASS_MANTER_FRENTE_SEG) despejar(f, pos);
      }
      ini = pos - MKVASS_ATRAS_SEG;
      fim = pos + alcanceFrente(f);
      i = proximoPendente(f, ini, fim, &noJanela);
      // Pre-fetch: the window of the first minutes is collected. Releases the video and waits for adoption
      // without network; the rest of the track comes later, adopted.
      if (f->prebusca && (i < 0 || !noJanela)) {
        printf("[mkvass] pre-busca pronta: janela %.0f-%.0f s, %d/%d blocos, %ld Ranges, %ld ms "
               "(fontes: %s)\n", ini, fim, f->nColhidos, f->nPontos, f->redeN, agoraMs() - f->t0,
               f->fontesCompletas ? "lidas" : f->fontesFalharam ? "indisponiveis"
               : f->fontesPasso >= 4 ? "adiadas" : "a caminho");
        fflush(stdout);
        if (!esperarAdocao(f)) goto sair;
        entregar(f);
        break;
      }
      if (i < 0) break;
      if (!noJanela && (!janelaCheia || janelaDe != pos)) {
        janelaCheia = 1; janelaDe = pos;
        printf("[mkvass] janela %.0f-%.0f s colhida: %ld ms desde a escolha, %d/%d blocos, %ld Ranges "
               "(medio %ld ms, max %ld), palpites %d (falhos %d), tarde %d, antes do playhead %d\n",
               ini, fim, agoraMs() - f->t0, f->nColhidos, f->nPontos, estadoDoFio(f)->pedidos,
               f->redeN ? f->redeMs / f->redeN : 0, f->redeMaxMs,
               f->palpites, f->palpitesFalhos, f->atrasados, f->perdidos);
        fflush(stdout);
        // Subtitle window collected: the deferred sources (single connection) come before the rest of the
        // track, which is truly background.
        if (buscarFontesAdiadas(f)) entregar(f);
      }
      t = segundosDe(f, f->pontos[i].tempo);
      // Joins neighbours of the same Cluster that fit in MKVASS_JUNTAR.
      f->posRef = pos;
      j = grupoFim(f, i);
      // The next groups already go to the pool while this one is read.
      preBuscar(f, pos);
      avancarFontes(f, 0);
      f->posRef = pos;
      { int colheu = colherGrupo(f, i, j);
      if (colheu == -2) {
        if (definirEstadoSeAtual(f, MKVASS_NOGO_REDE)) {
          printf("[mkvass] Range curto: desistindo sem completar a faixa\n");
          fflush(stdout);
        }
        goto sair;
      }
      if (!colheu) {
        if (f->restoRecusado) {
          if (definirEstadoSeAtual(f, MKVASS_NOGO_RESTO)) {
            printf("[mkvass] o servidor recusou o resto: parando esta tentativa (HTTP %d, curl %d, %s)\n",
                   f->ultSt, f->ultErro, momentoVideo(f));
            fflush(stdout);
          }
          goto sair;
        }
        // #308: curl 28, 429 and 5xx are the CDN asking for calm, not the end of the track. It PAUSES the side
        // read (10 s, doubling up to 60 s) instead of failing: the track does not go to the TV, and the video
        // keeps the connection to itself.
        // #385: a refused connection (curl 6/7/35) gets the same treatment, already on the first one.
        if (f->falhas >= MKVASS_FALHAS_MAX && !f->definitivo &&
            (f->ultErro == 28 || f->ultSt == 429 || f->ultSt >= 500 || conexaoRecusada(f->ultErro))) {
          f->pausaMs = f->pausaMs ? (f->pausaMs * 2 > MKVASS_PAUSA_CDN_MAX_MS ? MKVASS_PAUSA_CDN_MAX_MS : f->pausaMs * 2) : MKVASS_PAUSA_CDN_INI_MS;
          __atomic_add_fetch(&pausasCdn, 1, __ATOMIC_RELAXED);
          printf("[mkvass] CDN pediu calma (HTTP %d, curl %d): leitura da legenda em pausa %ld ms\n",
                 f->ultSt, f->ultErro, f->pausaMs);
          fflush(stdout);
          f->falhas = 1;
          esperarMs(f, f->pausaMs);
          continue;
        }
        if (f->falhas >= MKVASS_FALHAS_MAX) {
          if (definirEstadoSeAtual(f, f->definitivo ? MKVASS_NOGO_HTTP : MKVASS_NOGO_REDE)) {
            printf("[mkvass] %d Ranges falhados seguidos: parando esta tentativa (HTTP %d, curl %d)\n",
                   f->falhas, f->ultSt, f->ultErro);
            fflush(stdout);
          }
          goto sair;
        }
        recuar(f);
      } else { colheuAlgo = 1; f->pausaMs = 0; }
      }
      feitos++;
      // Speech of the current scene: to the overlay right away, without waiting for the pass.
      if (t < pos + MKVASS_URGENTE_SEG ||
          agoraMs() - f->ultEntrega >= (f->janela ? MKVASS_ENTREGA_JANELA_MS : MKVASS_ENTREGA_MS))
        entregar(f);
      // O playhead pode ter saltado (seek) durante o Range: reprioriza.
      pthread_mutex_lock(&estadoDoFio(f)->trava);
      pos = estadoDoFio(f)->pos;
      pthread_mutex_unlock(&estadoDoFio(f)->trava);
    }
    // In a window, the delivery at the end of the pass also waits (see MKVASS_ENTREGA_JANELA_MS). The
    // urgent one, above, does not.
    if (!f->janela || agoraMs() - f->ultEntrega >= MKVASS_ENTREGA_JANELA_MS) entregar(f);
    pthread_mutex_lock(&estadoDoFio(f)->trava);
    if (f->g != estadoDoFio(f)->geracao || estadoDoFio(f)->parar) { pthread_mutex_unlock(&estadoDoFio(f)->trava); goto sair; }
    estadoDoFio(f)->nColhidos = f->nColhidos + (int)f->despejados;
    pthread_mutex_unlock(&estadoDoFio(f)->trava);
    // #384: index cut, or a speech that did not fit = the track is NOT whole, even if every known point is
    // marked. It keeps collecting (idle).
    if (!f->indiceCortado && !f->corpoCortou &&
        f->nColhidos + contarDesistidos(f) >= f->nPontos) {
      soltarPrebusca(f);
      // Whole track collected still in the pre-fetch (short episode, good network): waits for adoption before
      // closing, otherwise the thread would die with everything and faixas.c would start another from scratch.
      if (f->prebusca && !esperarAdocao(f)) goto sair;
      // O sidecar completo exige as fontes: espera o pedido delas.
      if (avancarFontes(f, 2)) entregar(f);
      if (buscarFontesAdiadas(f)) entregar(f);
      // Everything the index had. The given-up ones (2) count as done: the index pointed to something that
      // was not a block of this track.
      gravarSidecar(f, 1, 0);
      if (!definirEstadoSeAtual(f, MKVASS_COMPLETO)) goto fim;
      printf("[mkvass] completo: %d/%d blocos, %ld Ranges, %ld ms desde a escolha "
             "(palpites %d, falhos %d; tarde %d, antes do playhead %d)\n",
             f->nColhidos, f->nPontos, estadoDoFio(f)->pedidos, agoraMs() - f->t0,
             f->palpites, f->palpitesFalhos, f->atrasados, f->perdidos);
      fflush(stdout);
      goto fim;
    }
    if (!feitos || !colheuAlgo) {
      // Idle with the window collected: time for the deferred sources.
      if (!feitos && buscarFontesAdiadas(f)) entregar(f);
      // Nothing pending that the network returned: waits for the position to move.
      pthread_mutex_lock(&estadoDoFio(f)->trava);
      if (f->g == estadoDoFio(f)->geracao && !estadoDoFio(f)->parar) {
        // CLOCK_MONOTONIC on the cond would require pthread_condattr_setclock, which webOS 4's sysroot does not
        // guarantee. A 250 ms timeout by REALTIME is slightly off, and the loop tolerates it.
        struct timespec rt; clock_gettime(CLOCK_REALTIME, &rt);
        rt.tv_nsec += 250L * 1000000L;
        if (rt.tv_nsec >= 1000000000L) { rt.tv_sec++; rt.tv_nsec -= 1000000000L; }
        pthread_cond_timedwait(&estadoDoFio(f)->sinal, &estadoDoFio(f)->trava, &rt);
      }
      pthread_mutex_unlock(&estadoDoFio(f)->trava);
    }
  } }
sair:
  // Left before the end (stop, track switch, network): keeps what there is for the next opening, so it does
  // not repeat the Ranges already paid for.
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao) estadoDoFio(f)->nColhidos = f->nColhidos + (int)f->despejados;
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  if (f->nColhidos > 0 && estadoDe(estadoDoFio(f)) != MKVASS_COMPLETO) gravarSidecar(f, 0, 1);

fim:
  guardarReferencia(f);
  soltarPrebusca(f);
  free(f->jan.p); f->jan.p = NULL;
  // The pre-fetch ended anyway: the player no longer waits for it.
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  if (f->g == estadoDoFio(f)->geracao) {
    if (estadoDoFio(f)->prebuscaFase == 1) estadoDoFio(f)->prebuscaFase = 2;
    if (f->prebusca) estadoDoFio(f)->prebusca = 0;
  }
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  if (f->jobFontes) { long t; free(colherJobDe(f, f->jobFontes, &t, 1)); f->jobFontes = NULL; }
  pthread_mutex_lock(&estadoDoFio(f)->trava);
  estadoDoFio(f)->vivos--;
  pthread_cond_broadcast(&estadoDoFio(f)->sinal);
  pthread_mutex_unlock(&estadoDoFio(f)->trava);
  soltarPendentes(f); free(f->pend); pgs_liberar(f->pgs);
  free(f->pontos); free(f->corpo); liberarFontes(f); soltarEstado(f->dono); free(f);
  return NULL;
}

// --- API ---------------------------------------------------------------------------

// `escolher` != NULL: PRE-BUSCA (numeroFaixa 0; a faixa sai do cabecalho).
static int iniciarFioDe(MkvassPreparo *s, const char *url, int numeroFaixa, int herdar, int segurar,
                      MkvassEscolher escolher, double fracIni) {
  Fio *f; pthread_t t;
  if (!url || !*url || (numeroFaixa == 0 && !escolher && !s->escolherCom)) return 0;
  // ADOPTION: faixas.c asks by ordinal for the track that this url's pre-fetch is already collecting. No new
  // thread: the live one starts delivering (verAdocao).
  if (!escolher && !s->isolado && !herdar && numeroFaixa < 0) {
    int adotou = 0, col = 0, tot = 0; long ped = 0;
    pthread_mutex_lock(&s->trava);
    if (s->prebusca && s->vivos > 0 && !s->parar && s->estado < MKVASS_NOGO &&
        s->prebuscaOrdinal == -numeroFaixa - 1 && !strcmp(s->url, url)) {
      s->adotar = 1; s->adotarLegG = legenda_geracao();
      s->faixa = numeroFaixa;
      col = s->nColhidos; tot = s->nPontos; ped = s->pedidos;
      pthread_cond_broadcast(&s->sinal);
      adotou = 1;
    }
    pthread_mutex_unlock(&s->trava);
    if (adotou) {
      printf("[mkvass] ordinal %d pedido: adota a pre-busca em curso (%d/%d blocos, %ld Ranges ja feitos)\n",
             -numeroFaixa - 1, col, tot, ped);
      fflush(stdout);
      return 1;
    }
  }
  f = calloc(1, sizeof *f);
  if (!f) return 0;
  f->dono = reterEstado(s);
  snprintf(f->url, sizeof f->url, "%s", url);
  snprintf(f->urlOrig, sizeof f->urlOrig, "%s", url);
  f->faixa = numeroFaixa;
  f->legG = legenda_geracao();
  f->herdar = herdar;
  f->segurar = segurar;
  f->t0 = agoraMs();
  f->ordinal = -1;
  f->prebusca = escolher != NULL || (numeroFaixa == 0 && s->escolherCom);
  f->lateral = f->prebusca;
  f->escolher = escolher;
  if (s->isolado && numeroFaixa == 0 && !escolher) {
    f->escolherCom = s->escolherCom;
    f->contextoEscolha = s->contextoEscolha;
    f->independente = 1;
  }
  f->fracIni = fracIni > 0.0 && fracIni < 1.0 ? fracIni : 0.0;
  pthread_mutex_lock(&s->trava);
  // New attempt of the SAME url (mkvass_retomar): inherits what it taught (final url, single connection,
  // smaller window). A new choice starts from scratch, EXCEPT the final url of the same url: the pre-fetch
  // already paid the redirect, and paying it again is one more request to the addon and to the CDN.
  if (!herdar || strcmp(s->url, url)) {
    if (strcmp(s->url, url)) s->urlFinal[0] = 0;
    s->paralelos = MKVASS_PARALELOS; s->varreCh = MKVASS_VARRE_CH;
    s->ultHttp = s->ultCurl = 0;
  }
  if (strcmp(s->refUrl, url) || !herdar) {
    legenda_documento_liberar(s->referencia); s->referencia = NULL; s->refUrl[0] = 0;
  }
  if (strcmp(s->cabUrl, url)) { free(s->cab); s->cab = NULL; s->cabN = 0; s->cabUrl[0] = 0; }
  // ADOPTION RACE: faixas.c chose before the pre-fetch published the ordinal (slow side header, for example
  // on the .tpk). The adoption above failed, and this thread replaces the side reader of the SAME url: it
  // keeps the 12 s side window instead of going back to collecting 90 s ahead.
  if (herdar || (s->prebusca && !strcmp(s->url, url))) f->lateral = s->lateral;
  s->lateral = f->lateral;
  f->paralelos = s->paralelos > 0 ? s->paralelos : MKVASS_PARALELOS;
  // Host that already cut a Range in this session (rede_corte_host): starts with ONE.
  if (rede_corte_host(url) > 0 || (s->urlFinal[0] && rede_corte_host(s->urlFinal) > 0))
    f->paralelos = 1;
  // Casa (2026-12-17): the player itself was just throttled with HTTP 429 (mkvass_freio_externo).
  if (freioExterno()) f->paralelos = 1;
  f->varreCh = s->varreCh > 0 ? s->varreCh : MKVASS_VARRE_CH;
  s->geracao++;
  f->g = s->geracao;
  snprintf(s->url, sizeof s->url, "%s", url);
  s->faixa = numeroFaixa;
  s->estado = MKVASS_PREPARANDO;
  s->parar = 0;
  s->pedidos = s->bytes = 0;
  s->nPontos = s->nColhidos = 0; s->varredura = 0; s->folga = -1.0;
  s->prebusca = f->prebusca; s->prebuscaFase = f->prebusca ? 1 : 0;
  s->prebuscaOrdinal = -1; s->adotar = 0;
  if (f->prebusca) s->pos = 0.0;
  s->vivos++;
  pthread_cond_broadcast(&s->sinal);   // acorda o fio antigo para ele ver a geracao nova
  pthread_mutex_unlock(&s->trava);
  imgsub_limpar();   // outside s->trava (see mkvass_parar); the newer owner already evicts the old frame
  if (pthread_create(&t, NULL, trabalhar, f) == 0) pthread_detach(t);
  else {
    pthread_mutex_lock(&s->trava);
    s->vivos--; s->estado = f->prebusca ? MKVASS_OCIOSO : MKVASS_NOGO_REDE;
    s->prebusca = 0; s->prebuscaFase = 0;
    pthread_mutex_unlock(&s->trava);
    soltarEstado(f->dono); free(f);
    return 0;
  }
  return 1;
}

static int iniciarFio(const char *url, int numeroFaixa, int herdar, int segurar,
                      MkvassEscolher escolher, double fracIni) {
  MkvassPreparo *s = reterAtivo();
  int ok = iniciarFioDe(s, url, numeroFaixa, herdar, segurar, escolher, fracIni);
  soltarEstado(s);
  return ok;
}

static void iniciarFaixa(const char *url, int numeroFaixa, int herdar, int segurar) {
  iniciarFio(url, numeroFaixa, herdar, segurar, NULL, 0.0);
}

void mkvass_iniciar(const char *url, int numeroFaixa) {
  if (numeroFaixa <= 0) return;
  iniciarFaixa(url, numeroFaixa, 0, 0);
}

void mkvass_iniciar_ordinal(const char *url, int ordinalFaixa) {
  if (ordinalFaixa < 0 || ordinalFaixa >= 64) return;
  iniciarFaixa(url, -ordinalFaixa - 1, 0, 0);
}

int mkvass_prebuscar(const char *url, MkvassEscolher escolher, double fracInicio) {
  if (!url || !*url || !escolher) return 0;
  printf("[mkvass] leitura lateral: cabecalho, fontes, Cues e janela de 12 s "
         "(inicio em %.0f %%)\n", fracInicio * 100.0);
  fflush(stdout);
  return iniciarFio(url, 0, 0, 0, escolher, fracInicio);
}

int mkvass_prebusca_fase(void) {
  MkvassPreparo *s = reterAtivo();
  int v;
  pthread_mutex_lock(&s->trava); v = s->prebuscaFase; pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
  return v;
}

int mkvass_cabecalho(const char *url, unsigned char **buf, long *n) {
  MkvassPreparo *s = reterAtivo();
  int ok = 0;
  if (!url) { soltarEstado(s); return 0; }
  if (buf) *buf = NULL;
  if (n) *n = 0;
  pthread_mutex_lock(&s->trava);
  if (s->cab && s->cabN > 0 && !strcmp(s->cabUrl, url)) {
    if (!buf || !n) ok = 1;          // so a pergunta "ha?"
    else {
      *buf = malloc((size_t)s->cabN);
      if (*buf) { memcpy(*buf, s->cab, (size_t)s->cabN); *n = s->cabN; ok = 1; }
    }
  }
  pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
  return ok;
}

LegendaDocumento *mkvass_referencia(const char *url, uint64_t sessao,
                                    const int *excluidas, int nExcluidas) {
  MkvassPreparo *s = reterAtivo();
  LegendaDocumento *d = NULL, *base = NULL;
  pthread_mutex_lock(&s->trava);
  int ok = url && !strcmp(url, s->refUrl);
  for (int i = 0; i < nExcluidas; i++) if (excluidas[i] == s->refFaixa) ok = 0;
  if (ok) base = legenda_documento_reter(s->referencia);
  pthread_mutex_unlock(&s->trava);
  if (base) {
    int n; const LegendaCue *v = legenda_documento_dados(base, &n);
    LegendaDocumentoInfo info = *legenda_documento_info(base); info.sessao = sessao;
    d = legenda_documento_de_cues(v, n, &info);
    legenda_documento_liberar(base);
  }
  soltarEstado(s);
  return d;
}

void mkvass_video_aberto(int aberto) {
  MkvassPreparo *s = reterAtivo();
  pthread_mutex_lock(&s->trava); s->videoAberto = aberto ? 1 : 0; pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
}

static void retomar(int segurar) {
  MkvassPreparo *s = reterAtivo();
  char url[sizeof s->url]; int faixa;
  pthread_mutex_lock(&s->trava);
  snprintf(url, sizeof url, "%s", s->url); faixa = s->faixa;
  pthread_mutex_unlock(&s->trava);
  iniciarFioDe(s, url, faixa, 1, segurar, NULL, 0.0);
  soltarEstado(s);
}

void mkvass_retomar(void) { retomar(0); }
void mkvass_retomar_segurando(void) { retomar(1); }

// TRANSIENT x DEFINITIVE. Network failures (timeout, 5xx, CDN brake, a Range failed in a row) and the server
// returning the whole file ONCE can pass: back-off of 2, 5, 15, 30 and then 60 s, without limit. The TV's
// network that dropped for a minute comes back, and the app's subtitle comes back with it. The rest is about
// the file (not MKV, track not ASS, no index) or the server (definitive HTTP refusal, Range refused again),
// and does not change by trying again.
long mkvass_pausas_cdn(void) { return __atomic_load_n(&pausasCdn, __ATOMIC_RELAXED); }

long mkvass_recuo_ms(int estado, int falhas, int recusasRange) {
  static const long recuo[] = { 2000L, 5000L, 15000L, 30000L, 60000L };
  // Resto recusado: 2 s e 5 s depois o CDN recusava igual (#92, v1.4.7).
  static const long longo[] = { 20000L, 30000L, 45000L, 60000L };
  const int n = (int)(sizeof recuo / sizeof recuo[0]);
  if (falhas < 0) falhas = 0;
  if (estado == MKVASS_NOGO_RESTO) return longo[falhas < 3 ? falhas : 3];
  if (falhas >= n) falhas = n - 1;
  if (estado == MKVASS_NOGO_REDE) return recuo[falhas];
  if (estado == MKVASS_NOGO_SEM_RANGE && recusasRange == 0) return recuo[falhas];
  return 0;
}

void mkvass_ultima_falha(int *http, int *curl) {
  MkvassPreparo *s = reterAtivo();
  pthread_mutex_lock(&s->trava);
  if (http) *http = s->ultHttp;
  if (curl) *curl = s->ultCurl;
  pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
}

void mkvass_passo(double posSeg) {
  MkvassPreparo *s = reterAtivo();
  pthread_mutex_lock(&s->trava);
  // Non-adopted pre-fetch: the window is the one from where the video WILL start. The 0 from the pipeline before
  // the resume would drag it to the start of the file.
  if (s->prebusca) { pthread_mutex_unlock(&s->trava); soltarEstado(s); return; }
  if (s->estado == MKVASS_COLHENDO || s->estado == MKVASS_PREPARANDO) {
    // Half a second of hysteresis: waking the thread on every frame for a 16 ms advance does not change the window
    // and only costs context switches.
    if (fabs(posSeg - s->pos) >= 0.5) { s->pos = posSeg; pthread_cond_broadcast(&s->sinal); }
  }
  pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
}

void mkvass_folga(double segundosAFrente) {
  MkvassPreparo *s = reterAtivo();
  pthread_mutex_lock(&s->trava);
  // Wakes the thread only when it crosses the pause threshold, in both directions.
  { int antes = s->folga >= 0.0 && s->folga < MKVASS_VARRE_FOLGA_SEG;
    int depois = segundosAFrente >= 0.0 && segundosAFrente < MKVASS_VARRE_FOLGA_SEG;
    s->folga = segundosAFrente;
    if (antes != depois) pthread_cond_broadcast(&s->sinal); }
  pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
}

void mkvass_parar(void) {
  imgsub_limpar();   // outside the lock: the drawing holds the imgsub lock between taking and releasing
  MkvassPreparo *s = reterAtivo();
  pararEstado(s);
  soltarEstado(s);
}

int mkvass_estado(void) {
  MkvassPreparo *s = reterAtivo();
  int e;
  pthread_mutex_lock(&s->trava); e = s->estado; pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
  return e;
}

int mkvass_nogo(void) { return mkvass_estado() >= MKVASS_NOGO; }

int mkvass_varredura(void) {
  MkvassPreparo *s = reterAtivo();
  int v;
  pthread_mutex_lock(&s->trava); v = s->varredura; pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
  return v;
}

int mkvass_ocupado(void) {
  MkvassPreparo *s = reterAtivo();
  int v;
  pthread_mutex_lock(&s->trava); v = s->vivos; pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
  return v > 0;
}

void mkvass_estatisticas(long *pedidos, long *bytes, int *colhidos, int *total) {
  MkvassPreparo *s = reterAtivo();
  pthread_mutex_lock(&s->trava);
  if (pedidos)  *pedidos  = s->pedidos;
  if (bytes)    *bytes    = s->bytes;
  if (colhidos) *colhidos = s->nColhidos;
  if (total)    *total    = s->nPontos;
  pthread_mutex_unlock(&s->trava);
  soltarEstado(s);
}

MkvassPreparo *mkvass_preparo_criar(const char *url, MkvassEscolherCom escolher,
                                  const void *contexto, size_t tamanhoContexto,
                                  double fracInicio) {
  MkvassPreparo *s;
  if (!url || !*url || strlen(url) >= sizeof estadoInicial.url || !escolher ||
      tamanhoContexto > 4096 || (tamanhoContexto && !contexto) ||
      !isfinite(fracInicio) || fracInicio < 0.0 || fracInicio >= 1.0) return NULL;
  s = calloc(1, sizeof *s);
  if (!s) return NULL;
  if (pthread_mutex_init(&s->trava, NULL)) { free(s); return NULL; }
  if (pthread_cond_init(&s->sinal, NULL)) { pthread_mutex_destroy(&s->trava); free(s); return NULL; }
  s->referencias = 1; s->isolado = 1; s->destruir = destruirEstado;
  // The initial state is static; it enables its cleanup only when the independent API can replace its owner.
  // Publishes once.
  void (*semDestrutor)(MkvassPreparo *) = NULL;
  __atomic_compare_exchange_n(&estadoInicial.destruir, &semDestrutor, destruirEstado,
                              0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
  s->estado = MKVASS_OCIOSO; s->folga = -1.0;
  s->escolherCom = escolher; s->fracPreparo = fracInicio;
  if (tamanhoContexto) {
    s->contextoEscolha = malloc(tamanhoContexto);
    if (!s->contextoEscolha) { soltarEstado(s); return NULL; }
    memcpy(s->contextoEscolha, contexto, tamanhoContexto);
    s->tamanhoContexto = tamanhoContexto;
  }
  if (!iniciarFioDe(s, url, 0, 0, 0, NULL, fracInicio)) { soltarEstado(s); return NULL; }
  return s;
}

int mkvass_preparo_fase(MkvassPreparo *s) {
  int fase = 0;
  if (!s) return 0;
  pthread_mutex_lock(&s->trava);
  if (!s->parar) fase = s->prebuscaFase;
  pthread_mutex_unlock(&s->trava);
  return fase;
}

int mkvass_preparo_adotar(MkvassPreparo **preparo, const char *url, double fracInicio) {
  MkvassPreparo *s, *antigo;
  int ok;
  if (!preparo || !(s = *preparo) || !url || !isfinite(fracInicio)) return 0;
  pthread_mutex_lock(&ativoTrava);
  antigo = estadoAtivo;
  pthread_mutex_lock(&antigo->trava);
  ok = !antigo->videoAberto;
  pthread_mutex_unlock(&antigo->trava);
  pthread_mutex_lock(&s->trava);
  ok = ok && s->isolado && !s->parar && !strcmp(s->url, url) &&
       fabs(s->fracPreparo - fracInicio) < 0.000001;
  if (ok) {
    pararEstado(antigo);
    s->isolado = 0;
    estadoAtivo = s; // transfers the handle's reference to the active API
    *preparo = NULL;
  }
  pthread_mutex_unlock(&s->trava);
  pthread_mutex_unlock(&ativoTrava);
  if (!ok) return 0;
  soltarEstado(antigo);
  return 1;
}

void mkvass_preparo_cancelar(MkvassPreparo **preparo) {
  MkvassPreparo *s;
  if (!preparo || !(s = *preparo)) return;
  *preparo = NULL;
  pararEstado(s);
  soltarEstado(s); // worker e jobs em voo guardam suas proprias referencias
}
