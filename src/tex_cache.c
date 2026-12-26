#include "tex_cache.h"
#include "marco.h"
#include "gif.h"
#include <dirent.h>
#include <sys/stat.h>
#include <utime.h>
#include <errno.h>
#include <time.h>
#include <math.h>
#ifndef __EMSCRIPTEN__
#include <pthread.h>
#include <sys/statvfs.h>
#include <sys/resource.h>
#include "cachedisco.h"
#ifdef __linux__
#include <sys/syscall.h>
#endif
static void podarSePreciso(long entrada, int forcar);
static void iniciarGravador(void);
#endif
#include "sdlcompat.h"
#ifdef NV_TEX_TEST_AFTER_POP
extern void NV_TEX_TEST_AFTER_POP(void);
#endif
#ifdef NV_TEX_TEST_BEFORE_DISK_LOCK
extern void NV_TEX_TEST_BEFORE_DISK_LOCK(void);
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <pthread.h>
#include "dados.h"
static void arqDiscoRegistrar(const char *dst);
static int arqDiscoTem(const char *dst);
#endif
#include "rede.h"
#include "gfx.h"
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include "layout.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include "webp.h"
#include "jpegrapido.h"
#include "corviva.h"
#include "artereserva.h"
#include "artetamanho.h"
#include "perfiltv.h"
#include "posterprov.h"
#include <stdint.h>
#include "cachearte.h"
#include "artefalta.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#define MAX_ITENS_ABS 512
#define MAX_FILA 128
#define NV_TEX_STALE_FRAMES 8
#define NV_TEX_STALE_MS 200
#ifndef NV_TEX_UPLOAD_BUDGET_MS
#define NV_TEX_UPLOAD_BUDGET_MS (cachePerfil().uploadMs)
#endif
// Short telemetry for one session: it only records waits that are already
// visible to whoever browses. The identifier is the FNV of the path; no URL
// enters the trace.
#define NV_TEX_TRACE_MS 250
#define NV_TEX_TRACE_UPLOAD_MS 16
typedef struct {
  Uint32 netMs;       // somente rede_baixar_bin, incluindo fallback(s)
  Uint32 resolveMs;   // arte_reserva_url (/find) before a fallback
  Uint32 cacheMs;     // cache read/lock before downloading
  Uint32 persistMs;   // LG: so enfileirar a gravacao (fila de fundo); Tizen: escrita/rename
  unsigned int netCalls;
} TexFetchTrace;
// Decode ceiling for CARD art; the note that justifies 640 is further down,
// next to the hero ceiling.
#ifdef NV_TIZEN3_LITE
#define NV_TEX_LARG_MAX 320
#define NV_TEX_HERO_LARG_MAX 640
#else
#define NV_TEX_LARG_MAX 640
// Hero ceiling; the note with the measurements (LG 1920, Tizen 1280) is further
// down.
#ifdef __EMSCRIPTEN__
#define NV_TEX_HERO_LARG_MAX 1280
#else
#define NV_TEX_HERO_LARG_MAX 1920
#endif
#endif

// FAILED is a real state, not the absence of one. Without it, a path that does
// not decode goes back to EMPTY, the draw asks again on the next frame and the
// cycle never ends: the item holds a slot in flight and a turn in the queue
// ahead of the good images, to fail again. With backoff, the second attempt only
// happens 2 s later, the third at 10 s, and then it gives up for the session.
typedef enum { VAZIO=0, PENDENTE, DECODIFICADO, PRONTO, FALHOU } Estado;

typedef struct {
  char caminho[NV_TEX_URL_MAX];
  unsigned long hash;  // FNV-1a of the path, to skip the strcmp in the lookup
  Estado estado;
  SDL_Surface *sup;   // filled by the thread; consumed in bombear
  GLuint tex;
  int w, h;
  // Requested width ceiling for this item. The full-screen hero needs 1920; a 212
  // poster does not. A single ceiling for both served them badly: at 960 the hero
  // was decoded at half the resolution and stretched to 1920 on screen, which is
  // the blur the owner saw.
  int limite;
  // Already requested below NV_TEX_MIP_LARG, that is, drawn as CARD. Promotion to
  // hero redoes the texture at 1280/1920; without a pyramid, the card that shares
  // the file with the hero changed look on focus (the "flicker in the art" on the
  // C9, tests/pisca3_shot.sh arte-promo).
  int card;
  // The pyramid of the CURRENT texture, decided at send time: returning the bytes
  // uses it, and not a decision redone after `card` changed.
  int mip;
  // The ceiling the CURRENT texture was actually decoded with, and the width of the
  // SOURCE that produced it.
  //
  // `limite` alone was no good for deciding promotion: it is written in the REQUEST
  // and the re-decode may not happen (the decode queue may be full at the moment of
  // the request, or the item may already be decoding with the old ceiling). When
  // that happened, `limite` stayed at 1920 with the texture still at 544, and the
  // condition `limite > itens[i].limite` was NEVER true again: the hero inherited
  // the poster's thumbnail for the rest of the session, stretched 3.5x. With the
  // ceiling ACTUALLY USED kept apart, the next request tries again on its own,
  // without anyone having to notice.
  int tetoUsado;
  int fonteW;
  // CEILING WITH WHICH THE SMALLER VARIANT WAS CHOSEN (artetamanho.h), 0 when the
  // download came from the item's URL. Written by the network thread, read by
  // decode: with it, decode finds the variant's file on disk, records `tetoUsado`
  // with the variant's ceiling and `fonteW` unknown. A card's w780 does not mean
  // "the source ran out", and the promotion to hero must still be possible.
  int limiteTamanho;
  // CEILING OF THE VARIANT TO DOWNLOAD when the request is from a FILE (tex_arquivo,
  // the warm-up of the highlight), 0 for the others. The warm-up asks for a 128 px
  // texture, and the network thread chose the variant by the item's `limite` at
  // THAT instant: w300 from TMDB, background/small from metahub, w780 from the
  // still. The highlight's request, in the same frame, raised the limit to 1920
  // too late: the small bytes arrived (~500 ms), decode published at 128, the
  // promotion went to the network AGAIN for the large variant (~1 s), and the
  // 600 ms deadline was exceeded: `pedido` twice for the same hash in the TCL log
  // (07/10). With this, the warmed file is already the highlight's one; decode
  // keeps to the request's ceiling (128, or 1920 if the highlight arrived first).
  int limiteArquivo;
  unsigned long uso;  // contador LRU
  // Average luminance of the OPAQUE pixels, 0..255; -1 while not known. Measured
  // once, in the decode thread. It serves the title logo: TMDB does not mark
  // light/dark anywhere (the ranking of the web app itself is only language +
  // vote_average), so the only way to know whether a logo is black is to LOOK at
  // the pixels.
  int lum;
  // 1 = EVERY pixel has alpha 255 (checked in full in the decode thread); 0 = there
  // is transparency or it is not known. See tex_opaca.
  int opaca;
  unsigned char cores[16*16*4]; // Spatial cover samples, 1 KiB per cache slot.
  CorvivaPaleta paleta; // Already extracted in decode; portraits publish on demand.
  // When to try again (ticks) and how many times it has already failed. See the
  // enum Estado.
  Uint32 tentarEm;
  int    falhas;
  unsigned long ultimoQuadro;
  Uint32 ultimoPedido;
  // Queue marks to separate waiting on network/decode/upload from CPU time. They
  // are only consumed by the telemetry; the cache policy does not depend on them.
  Uint32 filaRedeEm, filaDecEm, filaUploadEm;
  // Mean chroma: max(R,G,B) - min(R,G,B) of the same opaque pixels. It separates a
  // BLACK logo (achromatic, wrong TMDB variant) from a dark but colored BRAND logo
  // (red, wine), which must pass through intact.
  int croma;
  // LUMINANCE DEVIATION of the opaque pixels, one more field (0 = not measured yet;
  // the slot's memset zeroes everything, and zero cannot mean "single tone"). It
  // separates a BRAND in one single color (white, black or red silhouette) from a
  // TILE logo: a light rounded square with the dark brand inside, and a transparent
  // border. Both have a transparent border; only this number tells them apart, and
  // tinting the second as a brand paints a SOLID SQUARE (the "white logo" in the
  // guide on the C9, 25/09/2026). See tex_logo_tom_unico.
  int desvio1;
  // BACKGROUND COLOR of the art: the mean of the BORDER when it is opaque (logo with
  // its own background), -2 when the border is transparent (cut-out logo), -1 while
  // not known. See tex_cor_fundo.
  int corR, corG, corB;
  // JUMPS THE QUEUE. Art that FILLS THE SCREEN (the home hero, the detail
  // background) is a single item, it is the one the person is looking at, and it
  // went into the same FIFO queue as the row's posters. MEASURED on @rawldon's
  // device (#55): `pend=17` with the cache at the ceiling, and
  // `[hero] arte atrasada chegou em 12249 ms` against a 400 ms deadline. Twelve
  // seconds of empty background, because seventeen thumbnails were ahead.
  //
  // It goes back to 0 when the item completes (PRONTO or FALHOU). That way "urgent"
  // means "requested as full screen and still pending", not "was a hero once";
  // otherwise, after a few screens, half the queue would be urgent and the
  // preference would go back to FIFO among them.
  int urgente;
  // Casa (2026-12-18): 1 once the path was asked for as a title logo (pedidoLogo). Sticky, unlike `urgente`: the
  // decode crops the logo's transparent margin (apararMargemLogo) whenever it runs.
  int logo;
  // Package path or absolute local path: it does not go through the network thread.
  // When the decode queue is full, the request stays PENDING and the next frame
  // tries again; the draw thread never waits on condLivre.
  int localDireto;
  int naFilaDec;
  // PASSING ART: a frame of an animated sequence, worth 67 ms and never again. See
  // tex_obter_passageira and the note in despejar().
  int passageiro;
  int lookahead; // speculative request limited; does not expire before decode
  unsigned long adianteQuadro;   // Casa (2026-12-18): frame of a moving prefetch (tex_lookahead_pedir_mov), see despejar()
  int fileiraDistancia;
  unsigned long fileiraQuadro;
  // THE DOWNLOADED BYTES, in place of the cache file (20/09/2026, #72). On
  // Emscripten every file call made by a pthread is PROXIED to the main thread:
  // fopen/fwrite/rename/fread/remove of each art were synchronous trips through the
  // thread that draws, and the AU7000 log showed that thread stuck outside our code
  // (FPS=2 with pior=0) while 15 threads worked. The network thread leaves the bytes
  // here; the decode thread consumes them and frees them. Nothing survives decode:
  // what serves the re-decode is the browser's own HTTP cache, which already
  // existed. Only GIF still goes to a file, because gif.c reads by path.
  //
  // ALSO ON THE LG, since 22/09/2026: the network thread leaves the body here and
  // decode consumes it from memory; the cache file is written later, by the write
  // queue (filaGrav). Before, decode only got it through the file, so delivery
  // waited on fopen/fwrite/rename and on the folder scans under discoMtx. Measured
  // on the C9: net_ms=397 and persist_ms=4759 in the same fetch.
  unsigned char *bruto;
  long nBruto;
  int varianteCache;
  char urlCache[NV_TEX_URL_MAX];
  // THE FIRST 4 BYTES of what the network delivered (#141), and whether it is
  // already known. Who asks is the collection poster: "is the cover a GIF?" (to
  // animate the cover when the account did not send focusGifUrl) and "did the
  // focus GIF really come as GIF?". On Tizen only GIF goes to a file; the rest
  // lives in `bruto` and disappears in decode, so without keeping this here there
  // is no file to check against.
  unsigned char magica[4];
  int temMagica;
  // tex_arquivo already requested this GIF AGAIN once, because the file had vanished
  // from disk (pruning). Once per item: it is the guard against a download loop.
  int rebaixouGif;
} Item;

// Ceiling by which the network thread (and discoDireto) chooses the VARIANT: the
// larger of the one from decode and the one requested from the file. Called with
// the mutex held.
static int limiteDaVariante(const Item *it) {
  return it->limiteArquivo > it->limite ? it->limiteArquivo : it->limite;
}

#define NV_TEX_FIOS 2
// Network threads: 4 on the LG; 2 on Tizen, where each one's fetch goes through
// the main thread (see Item.bruto and the note on ADD_FIOS in addons.c).
#ifdef __EMSCRIPTEN__
#define NV_TEX_FIOS_REDE 2
#else
#define NV_TEX_FIOS_REDE 4
#endif
static SDL_Thread *thrs[NV_TEX_FIOS];
static SDL_Thread *thrsRede[NV_TEX_FIOS_REDE];
// ACTIVE NETWORK THREADS, adjustable at runtime (tex_definir_fios_rede). The
// NV_TEX_FIOS_REDE are created at startup and the surplus WAITS on the condition:
// creating and destroying a thread live would mean joining one that may be in the
// middle of a 6 s download. Parked on the condition it costs zero CPU. The initial
// number comes from ptv_padrao (perfiltv.c): 2 on the 1 GB LG, the maximum on the
// others.
static int fiosRedeAtivos = NV_TEX_FIOS_REDE;
static int fiosRedeCriados = 0;
static SDL_cond *cond;
// With threads parked on the condition, a Signal could wake exactly one of them,
// which goes back to sleep, and the request stays in the queue with nobody. Use
// Broadcast only in that case.
static void acordarRede(void) {
  if (fiosRedeAtivos < fiosRedeCriados) SDL_CondBroadcast(cond);
  else SDL_CondSignal(cond);
}
static Item itens[MAX_ITENS_ABS];
// Envio em faixas em curso (ver tex_bombear): o slot, a textura reservada, a
// superficie (que continua em itens[uplIdx].sup) e a proxima linha.
static int uplIdx = -1;
static GLuint uplTex;
static SDL_Surface *uplSup;
static int uplY;
// 1 = the CPU pyramid levels have already had their step (see tex_bombear).
static int uplNiveis;
// Frees the surface of an item with the CPU pyramid levels (below).
static void liberarSup(SDL_Surface *s);
// Downloaded bytes not yet consumed by decode (LG and Tizen).
static void soltarBruto(Item *it) {
  free(it->bruto); it->bruto = NULL; it->nBruto = 0; it->urlCache[0] = 0;
}
static int nMax = 64;
static unsigned long relogio = 1;

static SDL_mutex *mtx;
#ifndef __EMSCRIPTEN__
// The disk writer lives until the process exits. Its prune callback must finish
// before mtx/itens are destroyed, and must observe the next complete
// initialization. Order: vidaMtx, then mtx; never the reverse.
static pthread_mutex_t vidaMtx = PTHREAD_MUTEX_INITIALIZER;
#endif
static SDL_Thread *thr;
static int rodando = 0;

// How much memory the READY textures occupy. Without this count the cache only
// evicted when a SLOT was MISSING, and with 96 slots of 1920x1080 art that is
// 800 MB. With real art the app reached 104 MB and died with "double free or
// corruption" inside SDL: it was lack of memory, not a pointer bug.
static long bytesUsados = 0;
static long orcamento = 0;
static long decodeReservado;
static SDL_threadID uploadThread;
static SDL_GLContext uploadContext;
static long orcMemTotal;
static PtvCache cachePerfil(void) { return ptv_cache(ptv_plataforma(), orcMemTotal); }

/* Reserve before decode, including codec output, conversion and CPU mips.
 * Completed surfaces remain charged until the frame pump releases them. */
static int decodeCabe(void) {
  long bytes = decodeReservado;
  for (int i = 0; i < nMax; i++)
    for (SDL_Surface *s = itens[i].sup; s; s = s->userdata)
      bytes += (long)s->pitch * s->h;
  PtvCache c = cachePerfil();
  return bytes + (long)c.reservaDecodeMb * 1048576 <= (long)c.decodeMb * 1048576;
}
// Download cache folder. Declared here and not further down because noCache()
// needs it.
static char dirCache[512];
// ONLY MAY DELETE WHAT IS IN OUR DOWNLOAD CACHE.
//
// This function exists because I deleted art from the PACKAGE. The two removals I
// added in this round (the file that does not decode, and the MEMFS cache
// ceiling) ran over `caminho` without looking at where it came from, and icons
// and badges come from --preload-file, in /app/art/icones, which is not cache: it
// is the package. Deleted from there, the icon has NO WAY BACK, because there is
// no URL to re-download. The symptom was exactly that: "the icons stopped
// loading".
//
// The failure branch that already existed in the file always had this guard,
// with the comment "Only deletes what is in OUR cache". I wrote two new removals
// next to it and did not repeat it.
static int noCache(const char *caminho) {
  size_t n = strlen(dirCache);
  // /cache-pacote is not /cache: the decode cleanup must not delete local art just
  // because the folder name shares the prefix.
  return n && caminho && !strncmp(caminho, dirCache, n) &&
         (dirCache[n - 1] == '/' || caminho[n] == '/');
}
// Bytes written to the disk cache. On the Tizen target "disk" is MEMFS, that is
// RAM (the log shows idbfs=0/0.0ms), and nothing is ever deleted: each downloaded
// art stays in memory for the rest of the session. This did not show anywhere:
// neither in [mem], which measures the malloc heap, nor in the texture total,
// which measures the GPU. Without this number it cannot be said whether the
// slowdown after heavy use is the disk cache growing or something else.
static long cacheDiscoBytes = 0;
// The FPS report runs on the draw thread. The network path may be scanning or
// pruning hundreds of files under discoMtx; the report takes the last published
// sample instead of stopping to wait for I/O from another thread.
static long cacheDiscoSnapshot = 0;
/* On the LG the publisher is publicarDiscoNativo (index bytes); this one stays
 * for Tizen and for tests/texdisco.c. */
__attribute__((unused)) static void publicarCacheDisco(void) {
  __atomic_store_n(&cacheDiscoSnapshot, cacheDiscoBytes, __ATOMIC_RELEASE);
}
// DISK CACHE CEILING, only on the Tizen target.
//
// CORRECTION OF 17/09, and it matters because this comment led me to a mistake:
// the cache folder is NOT MEMFS. Measured on the QN85Q70AAGXZD with the inspector,
// `FS.lookupPath('/nuvio/cache').node.mount` answers **IDBFS**: IndexedDB, real
// storage, with its own quota, OUTSIDE the 256 MiB heap. The "280 MB of RAM" that
// justified this ceiling came from another folder, or from before /nuvio existed;
// the art never competed with the heap. The old text itself admitted that 48 MB
// "is NOT a measured number".
//
// The ceiling still exists, because IndexedDB also has a quota, and exceeding it
// makes the write FAIL. The symptom would be "card without art", which is worse
// than art that takes time. But the number is still unmeasured, and that is why
// what was fixed here was the POLICY, which was wrong regardless of the number:
// see the note in podarCacheDisco.
#define NV_CACHE_DISCO_MAX ((long)cachePerfil().discoMb * 1048576)
#ifndef __EMSCRIPTEN__
#define NV_CACHE_DISCO_RESERVA (128UL * 1024UL * 1024UL)
// PROPORTIONAL CEILING TO THE SPACE, on the LG (22/09/2026). A fixed 512 MB was
// more than half of what the C9 had: 497 MB of art in 3309 files on a 4.2 GB
// partition 82% full, with 772 MB free. The effective ceiling is the smaller of
// 512 MB and 15% of the space the cache COULD occupy (free + what it already
// occupies). Adding the cache itself stops the ceiling from shrinking as it grows
// and oscillating. On the C9 in that log: 15% of (772 + 497) = ~190 MB. A floor of
// 32 MB for a nearly full TV still keeps the home; the 128 MB free reserve still
// applies on top of that and forces pruning before the system runs out of space.
#define NV_CACHE_DISCO_FRACAO 15
#define NV_CACHE_DISCO_PISO (32L * 1024L * 1024L)
#endif
static unsigned long quadroAtual = 1;

// ITEM 4 OF THE PLX RESEARCH: refusal at the request point.
//
// The request is the LAST point where it is still possible to refuse for free:
// rate-limiting after decode and "one in flight" were measured by them and turned
// out WORSE than nothing ("pacing does not make the work accessible"). The grid
// declares here, once per frame, whether it is moving, and each card draw marks
// whether that art is OUTSIDE the visible window. The cache then refuses, before
// queuing network or decode, a NEW request for an art outside the window.
//
// TWO LEVELS, because the risk of a dark tile is not the same in the two cases:
//   1 = card AT THE EDGE (row cut off, still drawn in the fade): refuses only
//       while MOVING. When still, the neighbor at the edge is served. If it were
//       refused, it would stay dark forever, because when still it does not
//       scroll again.
//   2 = card COMPLETELY off screen: ALWAYS refuses (moving or still), because
//       there is no tile on screen to go dark, and requesting it while still is
//       exactly the speculative work that the item 1 lookahead limits.
// Art already known (ready, in flight or warmed) is NEVER refused: that is what
// avoids the dark tile they measured with the fixed refusal.
static int gradeMovendo;
static float gradeRolDir;
static int pedidoFora;
int tex_n_recusa = 0;

// Casa (2026-12-18): gradeMovendo is rewritten by every row drawn, so at upload time (start of the next frame) it only
// says whether the LAST row ran. movQuadro remembers the last frame in which ANY row ran, for tex_bombear.
static unsigned long movQuadro;
void tex_grade_movendo(int movendo) { gradeMovendo = movendo ? 1 : 0; if (movendo) movQuadro = quadroAtual; }
// RolDir in PEOPLE PER FRAME (card or row), with a sign: which side of the window
// receives the new art. The caller decides who enters; the cache only uses the
// sign to mark the art that enters as passing when it is evicted.
void tex_grade_velocidade(float passos) { gradeRolDir = passos; }
float tex_grade_direcao(void) { return gradeRolDir; }
void tex_pedido_fora(int nivel) { pedidoFora = nivel < 0 ? 0 : nivel; }

// The driver also allocates the mipmap pyramid. Counting only the base level let
// the cache exceed the real ceiling by about 33% on card art. CHARGE FOR THE
// PYRAMID ONLY WHEN IT EXISTS.
//
// The rule "w < 1024" was the right guess on the LG and WRONG on Tizen. There the
// Mali driver exposes OES_texture_npot and almost all art gets a pyramid. Here
// WebGL 1 REFUSES mipmaps on non-power-of-two textures (the TV panel confirms:
// WebGL/npot = false), so practically no card has a pyramid, and yet every one of
// them was charged for it.
//
// The effect is ~33% overcounting on each card texture: the cache judged itself
// at the 96 MB budget while being at ~72 MB real, and evicted far more than it
// needed. Measured on the TV: despejos=84, then 66, then 41 at 3 s intervals, with
// texturas=104. That means almost the whole cache was cycling, and each lap costs
// downloading, decoding and uploading again. This cycling is what shows up as FPS
// dropping to 2 now and then and recovering.
static long bytesTexturaMip(int w, int h, int comPiramide) {
  long total = (long)w * h * 4;
  int mw = w, mh = h;
  if (!comPiramide) return total;
  while (mw > 1 || mh > 1) {
    mw = (mw + 1) / 2;
    mh = (mh + 1) / 2;
    total += (long)mw * mh * 4;
  }
  return total;
}

// Same decision the send makes, so that the account and the charge do not diverge.
#define NV_TEX_MIP_LARG 1024
static int temPiramide(int w, int h, int card) {
  if (w >= NV_TEX_MIP_LARG && !card) return 0;
#ifdef __EMSCRIPTEN__
  { int lp = (w > 0) && ((w & (w - 1)) == 0);
    int ap = (h > 0) && ((h & (h - 1)) == 0);
    if (!lp || !ap) return 0; }
#endif
  return 1;
}

static long bytesTextura(const Item *it) {
  return bytesTexturaMip(it->w, it->h, it->mip);
}

// TWO QUEUES, and the separation is the fix.
//
// `fila` was the only one, and the download happened INSIDE the decode thread
// (garantirLocal, called from threadDecode). With two decode threads at low
// priority, each one was BLOCKED ON THE NETWORK for up to 8 s instead of decoding.
// With a cold cache, the art trickled in even with network to spare. That was
// exactly the report: "the internet is fast and the art takes a while".
//
// Now `fila` is the NETWORK queue (download to the disk cache) and `filaDec` the
// DECODE one. Network is I/O wait, not CPU work: you can have several threads
// without stealing frames from the drawing. Decode stays at two, at low priority,
// for the reason already measured.
static int fila[MAX_FILA];
static int filaIni = 0, filaFim = 0;
static int filaDec[MAX_FILA];
static int decIni = 0, decFim = 0;
static SDL_cond *condDec;

// Signaled by the decode threads when they FREE a place in the queue.
static SDL_cond *condLivre;

// Takes the next one from the circular queue, with URGENT jumping the order.
// Called with the mutex held.
//
// The scan is linear over at most MAX_FILA (128) integers and happens once per
// item taken, not once per frame. Reordering the whole queue would cost the same
// and would lose the arrival order of the rest, which is what makes the row
// appear from left to right instead of shuffled.
static int quente(const Item *it);
static int tirarFila(int *f, int *ini, int fim) {
  int p = *ini, achou = -1, idx, nivel = -1;
  // LEVEL 2 = TITLE LOGO, 1 = full screen, 0 = the rest. The first one with the
  // highest level wins; a tie stays in arrival order.
  while (p != fim) {
    int prioridade = quente(&itens[f[p]]) * 3 + itens[f[p]].urgente;
    if (prioridade > nivel) { achou = p; nivel = prioridade; }
    p = (p + 1) % MAX_FILA;
  }
  if (achou < 0) {
    idx = f[*ini]; *ini = (*ini + 1) % MAX_FILA; return idx;
  }
  idx = f[achou];
  // Closes the gap by pulling forward whoever was BEFORE it: the others keep their
  // relative order, and only the urgent one changes place.
  while (achou != *ini) {
    int ant = (achou - 1 + MAX_FILA) % MAX_FILA;
    f[achou] = f[ant];
    achou = ant;
  }
  *ini = (*ini + 1) % MAX_FILA;
  return idx;
}

// Queues for DECODE. Called with the mutex held, and WAITS when the queue is full.
//
// Dropping silently, which is what was here, left the item PENDING forever:
// nobody decoded it and nothing requeued it. MEASURED with a cold cache: the
// textures went up to 24 and STOPPED. Four network threads fill the queue faster
// than two decode threads empty it, so dropping became the rule and not the
// exception. Waiting here is what makes the network keep pace with decode instead
// of running over it.
static void paraDecode(int idx) {
  for (;;) {
    int prox = (decFim + 1) % MAX_FILA;
    if (prox != decIni) {
      filaDec[decFim] = idx; decFim = prox;
      itens[idx].naFilaDec = 1;
      itens[idx].filaDecEm = SDL_GetTicks();
      SDL_CondSignal(condDec);
      return;
    }
    if (!rodando) return;
    SDL_CondWait(condLivre, mtx);
  }
}

// Called with mtx held by the drawing thread. Local paths cannot wait for the
// decode queue: if it is full, they stay PENDING with no item in the queue, and
// the next tex_obter_* call tries again.
static int enfileirarDecodeSemEspera(int idx) {
  int prox = (decFim + 1) % MAX_FILA;
  if (!rodando || prox == decIni) return 0;
  filaDec[decFim] = idx;
  decFim = prox;
  itens[idx].naFilaDec = 1;
  itens[idx].filaDecEm = SDL_GetTicks();
  SDL_CondSignal(condDec);
  return 1;
}

static int caminhoLocal(const char *caminho) {
  return strncmp(caminho, "http://", 7) && strncmp(caminho, "https://", 8);
}

// FNV-1a of the path. The search below runs for each visible card on each frame,
// against up to 96 slots; comparing an integer first reduces the strcmp to only
// the candidates with the same hash (in practice, the item itself).
static unsigned long hashCaminho(const char *s) {
  unsigned long h = 2166136261UL;
  for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619UL; }
  return h;
}

unsigned long tex_hash_public(const char *caminho) {
  return caminho && *caminho ? hashCaminho(caminho) : 0;
}

int    tex_n_busca = 0;
unsigned tex_n_falta = 0;
double tex_ms_busca = 0.0;
int    tex_despejos = 0;
int    tex_despejos_quentes = 0;
static double texFreqMs = 0.0;

// HOT = requested in this frame or in the previous one, that is, IS ON SCREEN.
// It is the only art whose eviction produces a visible symptom: it vanishes, the
// draw asks again on the next frame, decode redoes it, it comes back, and the
// eviction picks another one from the same screen. That cycle is the "flicker":
// each lap costs 2 frames of grey placeholder and ~30 ms of CPU, and it never
// ends while the set on screen does not fit.
//
// Called with the mutex held. quadroAtual advances in tex_novo_quadro, which runs
// AFTER tex_bombear and BEFORE app_desenhar. Inside bombear, the frame that was
// just drawn is still `quadroAtual`; inside the drawing, it is `quadroAtual - 1`.
// Accepting both covers both phases.
static int quente(const Item *it) {
  return it->ultimoQuadro && quadroAtual - it->ultimoQuadro <= 1;
}

// UNDOES AN IN-FLIGHT REQUEST without losing what was already there.
//
// A PENDING item can have a valid `tex`. This is the PROMOTION (a poster requested
// later as hero, or a card that opened and asked for a larger width), in which the
// slot goes back to the queue keeping the small texture. The network and decode
// threads, when they gave up on an obsolete request, wrote EMPTY and zeroed the
// path, and the old texture was left orphaned on the GPU, with its bytes still
// summed in `bytesUsados`. Not even glDeleteTextures would fix it: there is no GL
// context in the threads.
//
// If there is a texture, the item GOES BACK TO BEING READY with it: the promotion
// simply did not happen, and the small version keeps serving. `limite` stays at
// the promoted value on purpose: with `w < limite` the next request falls into
// `fonteMenor` and does not redo the promotion every frame.
//
// THE DOWNLOADED BYTES GO OUT TOGETHER (24/09/2026, cards with the art of ANOTHER
// title on the C9: "Resident Evil" with the "Searching" logo, "Hokum" with the
// "Missing" one). The network thread leaves the body in Item.bruto and decode
// consumes it. If decode gave up first (obsolete request: the panel scrolled), the
// slot stayed EMPTY with the logo still in `bruto`. The next path to occupy the
// slot was a poster already on disk (the disk hit returns without touching
// `bruto`), and decode, which prefers the bytes to the file, published the logo
// under the poster's name. The decode's path guard does not catch it, because the
// item's path really is the poster's. tests/texbruto.c redoes the sequence.
static void desistir(int idx) {
  soltarBruto(&itens[idx]);
  itens[idx].filaRedeEm = 0;
  itens[idx].filaDecEm = 0;
  itens[idx].filaUploadEm = 0;
  if (itens[idx].tex) {
    itens[idx].estado = PRONTO;
    itens[idx].urgente = 0;
    // THE PROMOTION WAS TRIED AND DID NOT WORK: do not try again every frame.
    //
    // `tetoUsado` normally only changes when a decode finishes, and that is what makes
    // the next frame's request insist when the queue was full. Here it is the opposite
    // case: the re-decode HAPPENED and cannot be published (obsolete request, no slot,
    // no memory). Insisting would mean decoding in a loop to throw the result away in
    // a loop. The small version keeps serving, and the next request with a STILL
    // LARGER ceiling tries again.
    itens[idx].tetoUsado = itens[idx].limite;
    return;
  }
  itens[idx].estado = VAZIO;
  itens[idx].caminho[0] = 0;
}

static void amostrar(void);
// OBSOLETE REQUEST: nobody has drawn this item for 8 frames AND 200 ms. It is for
// the poster that left the screen while decode was running. Publishing that would
// spend a slot and memory on art that nobody will see.
//
// ALREADY DECODED ART IS NOT SUBJECT TO THIS RULE, and this was measured on the C9:
// an episode still at 3840x2160 takes 1.6 to 2.0 s to decode, and the hero's wait
// is 400 ms (NV_HERO_ESPERA_MS). So the draw gave up BEFORE decode finished, the
// result was discarded as an "obsolete request", and on the carousel's return the
// SAME art was decoded again: two times two seconds, for nothing. The log showed
// every heavy art decoded twice.
//
// Whoever already paid for the decode publishes. Keeping a ready surface costs one
// cache slot, and the LRU knows how to evict; throwing it away costs the whole
// decode again.
static int pedidoObsoleto(const Item *it) {
  Uint32 agora;
  // Only ultimoQuadro is sentinel: SDL_GetTicks may return 0 at startup, and a
  // real request at tick zero was treated as never requested (flaky abandon).
  if (!it->ultimoQuadro) return 0;
  if (it->sup || it->lookahead) return 0;   /* already decoded: do not throw away what it cost */
  agora = SDL_GetTicks();
  return quadroAtual > it->ultimoQuadro + NV_TEX_STALE_FRAMES &&
         (it->ultimoPedido > agora ||
          agora - it->ultimoPedido >= NV_TEX_STALE_MS);
}

static void podar(void);
static void soltarCpu(int falhas);
static int pressaoAtiva(void);
static int pressaoSevera(void);
static volatile int pressaoPlay = 100;   // tex_pressao_reproducao (abaixo)
static int pressaoPlayLigada;
// webOS/.tpk: floor band of the playback reserve, fed by the 3 s report
// (tex_memoria_livre). 100 = spare memory, no floor. Android does not use it:
// there the floor is fixed by MemTotal (tex_pressao_play_pct).
static volatile int pressaoPlayMin = 100;

void tex_novo_quadro(void) {
  tex_n_busca = 0;
  tex_ms_busca = 0.0;
  (void)texFreqMs;
  if (!mtx) return;
  SDL_LockMutex(mtx);
  quadroAtual++;
  amostrar();
  // A decoded item that is never drawn again must not occupy memory or block the
  // art that came onto the screen. PENDING requests are cancelled by the queue
  // consumer, so that the slot index is not reused before the queue removes it.
  for (int i = 0; i < nMax; i++) {
    if (itens[i].estado == DECODIFICADO && pedidoObsoleto(&itens[i])) {
      liberarSup(itens[i].sup);
      itens[i].sup = NULL;
      // A promotion that was decoded and never drawn: the small texture stays, not an
      // EMPTY slot with an orphaned texture (see desistir).
      desistir(i);
    }
  }
  // MEMORY PRESSURE (tex_pressao_memoria): the warning arrives from another thread,
  // which has no GL context and cannot evict textures. The one that evicts is this
  // frame. soltarCpu only at the HARD level (<=25%%, <150 MB free). In the 50%% band
  // (150-300 MB, where the G4 stays for minutes), killing every DECODED item each
  // frame would put the OSD/posplay art into a decode->kill->decode loop for the
  // whole window. Pruning alone is enough at 50%% (rev #415).
  if (pressaoSevera()) soltarCpu(0);
  // The playback floor (pressaoPlay) only evicts via pruning: soltarCpu here would
  // kill every DECODED item that the pump has not yet picked up, and OSD/posplay art
  // would enter decode->kill->decode for the WHOLE session (rev #415).
  if (pressaoAtiva() || pressaoPlay < 100) podar();
  SDL_UnlockMutex(mtx);
}

// Wraps LOCK + search with a CPU clock. Only the callers on the DRAWING THREAD pass
// through here. The decode thread uses the raw acharIndice, otherwise the two
// threads would add up on the same counter and the number would stop describing
// the frame.
//
// THE LOCK COUNTS IN THE BUDGET, not only the search. The decode threads run at
// LOW priority and take this same mutex: a decode thread preempted WHILE HOLDING
// the mutex makes the drawing thread wait for it, the classic priority inversion.
// Measuring only acharIndice would hide exactly that cost, which is the only path
// through which decode can steal the frame.
//
// RESULT, so the calculation is not redone: with 192 slots and ~70 searches per
// frame on the home screen, lock + linear search added up to 0.04 to 0.12 ms PER
// FRAME, less than 1% of a 20 ms frame. The linear search and the priority
// inversion were on the list of suspects for the 22 ms frame, and both were
// DISCARDED BY MEASUREMENT. It is not worth swapping this for a hash table. The
// clock sits behind NV_PERF_FINO because it cost two reads per query.
#ifdef NV_PERF_FINO
#define BUSCA_MEDIDA(idx, cam, h) do { \
  if (texFreqMs == 0.0) texFreqMs = 1000.0 / (double)SDL_GetPerformanceFrequency(); \
  Uint64 t0_ = SDL_GetPerformanceCounter(); \
  SDL_LockMutex(mtx); \
  (idx) = acharIndice((cam), (h)); \
  tex_ms_busca += (double)(SDL_GetPerformanceCounter() - t0_) * texFreqMs; \
  tex_n_busca++; \
} while (0)
#else
#define BUSCA_MEDIDA(idx, cam, h) do { \
  SDL_LockMutex(mtx); \
  (idx) = acharIndice((cam), (h)); \
  tex_n_busca++; \
} while (0)
#endif

static int acharIndice(const char *caminho, unsigned long h) {
  for (int i = 0; i < nMax; i++)
    if (itens[i].estado != VAZIO && itens[i].hash == h &&
        strcmp(itens[i].caminho, caminho) == 0) return i;
  return -1;
}

// Picks an LRU victim among the READY ones. Never discards what is in flight,
// otherwise the thread would write on top of a reused slot.
// How many requests can be IN FLIGHT at the same time.
//
// Without a ceiling, a full screen of new art requests ~90 images at once. The
// slots fill with PENDING, and slotLivre starts discarding READY textures to make
// room for more pending ones. The screen GOES BLANK and does not come back,
// because what finishes is thrown away before it appears.
//
// It only shows up with a COLD disk cache (first run, or right after reinstalling
// the app, which also erases art/cache). That is how it appeared here: I had just
// erased the cache by hand, and the owner saw the home screen with no posters at
// all.
//
// One third of the slots keeps the decode thread busy and still leaves two thirds
// for what is already on screen.
static int emVoo(void) {
  int n = 0;
  for (int i = 0; i < nMax; i++)
    if (itens[i].estado == PENDENTE || itens[i].estado == DECODIFICADO) n++;
  return n;
}

static int fileiraFoco;
void tex_residencia_inicio(int foco) { fileiraFoco = foco; }
int tex_residencia_fileiras(void) { return cachePerfil().fileiras; }
void tex_residencia_marcar(const char *url, int fileira) {
  if (!mtx || !url || !*url) return;
  SDL_LockMutex(mtx);
  int i = acharIndice(url, hashCaminho(url));
  if (i >= 0) {
    int d = abs(fileira - fileiraFoco);
    if (itens[i].fileiraQuadro != quadroAtual || d < itens[i].fileiraDistancia)
      itens[i].fileiraDistancia = d;
    itens[i].fileiraQuadro = quadroAtual;
  }
  SDL_UnlockMutex(mtx);
}
static int distancia(const Item *it) {
  if (!it->fileiraQuadro || quadroAtual - it->fileiraQuadro > 1) return 1000000;
  return it->fileiraDistancia;
}
static int residente(const Item *it) {
  return !pressaoAtiva() && pressaoPlay == 100 &&
         distancia(it) <= cachePerfil().fileiras;
}
static int despejar(int forcar);
static int slotLivre(void) {
  if (emVoo() >= (ptv_plataforma() == PTV_ANDROID && nMax / 3 > 8 ? 8 : nMax / 3)) return -1;   // pede de novo no proximo quadro
  // Casa (2026-12-18): a slot emptied by desistir() kept falhas, tentarEm, lookahead, the GIF magic and the
  // ceilings of the old URL, and the new art inherited them (wrong backoff, never judged obsolete). It is cleared like
  // the reused FALHOU slot below; desistir() only empties slots without a texture, so there is nothing to release.
  for (int i = 0; i < nMax; i++)
    if (itens[i].estado == VAZIO) {
      soltarBruto(&itens[i]);
      memset(&itens[i], 0, sizeof(Item));
      itens[i].lum = -1; itens[i].corR = -1;
      return i;
    }
  // A slot that has already given up is worth more as a free place than a READY one
  // in use: reuse it before evicting art that is on screen.
  for (int i = 0; i < nMax; i++)
    if (itens[i].estado == FALHOU && itens[i].falhas >= 3) {
      soltarBruto(&itens[i]);
      memset(&itens[i], 0, sizeof(Item));
      itens[i].lum = -1; itens[i].corR = -1;
      return i;
    }
  // The picker keeps GLuints from update until draw. A new request must
  // wait for a cold slot rather than invalidate artwork still in use.
  return despejar(0);
}

// LRU VICTIM AMONG THE READY ONES, COLD FIRST. Returns the already cleaned slot,
// or -1.
//
// Plain LRU chose the smallest `uso`, and with the cache at the ceiling that
// INCLUDES art on screen: the cards are drawn in order, so the first card of the
// first row is always the one with the smallest `uso` among the visible ones.
// MEASURED on the LG (log of 16/09): texturas=152 at 95.9 MB of 96 in almost every
// 3 s sample. The cache LIVES at the ceiling, and each art that comes in evicts
// one that is there.
//
// Both slotLivre() and podar() preserve hot artwork. Requests retry when
// a slot becomes cold; evicting a hot texture can invalidate a GLuint
// already returned to the picker for the current draw.
//
// HOT HEROES BEYOND THESE GO BEFORE ANY POSTER.
//
// MEASURED on the LG (16/09): tex-despejos=46 in 3 s while walking through ONE row,
// with the cache at the ceiling. Each card that gains focus requests the
// background art at 1920 (8.3 MB), and for it to fit, twelve 660 KB posters leave.
// Twelve focus cards and the whole cache has gone around: the row above is no
// longer there, and going back to it means seeing it load again. The heroes, for
// their part, only serve while the focus is on them, so the one three cards back
// will never be drawn again.
//
// Two and not one: the current hero and the previous one, which the crossfade
// still draws.
//
// "Hero" here is what was requested with the full-screen ceiling: tex_obter_hero
// and tex_obter_larg with full width, which is where the cap saturates. It is not
// the `urgente` line (cap > 640): on a retina Mac a 410 card already passes it, and
// the preliminary rule would evict posters that the TV does not evict.
//
// THE SEQUENCE FRAME is of the same family, for the opposite reason: small, but
// there are about NINETY of them. The collection poster in focus requests a new
// frame every 67 ms (home.c), and each one is valid for that instant only.
// MEASURED on the LG with the focus stopped on one of them: tex-despejos=45 every
// 3 s with the screen THE SAME, 15 textures per second coming in, and plain LRU
// throwing away, for each one, the oldest poster from the rows above. One minute
// standing there and the whole cache is swapped for animation frames. Going up one
// row means seeing it load from scratch. Whoever requests a frame says it is
// passing (tex_obter_passageira), and it leaves before any poster.
//
// THREE and not two, because of the PREFETCHED frame: home.c requests the next one
// together with the current one, and it stays cold (requested once, drawn 4 frames
// later) until its turn. With the crossfade's previous hero and the frame that just
// left, there are three legitimate cold ones at the same time.
#define NV_TEX_PASSAGEIROS_FRIOS 3
// Hero is whoever was requested at the full-screen ceiling IN FORCE. With the
// profile ceiling at 1280 on the LG (Performance mode, 1 GB TV), a hero has limit
// 1280, and the raw comparison with 1920 would treat it as a poster: it would no
// longer be evicted before the others.
static int tetoDoHeroi(void);
static int ehHero(const Item *it) {
  int t = tetoDoHeroi();
  return it->limite >= (t < NV_TEX_HERO_LARG_MAX ? t : NV_TEX_HERO_LARG_MAX);
}
static int dePassagem(const Item *it) { return it->passageiro || ehHero(it); }

// Casa (2026-12-15): WARM ART STAYS. The owner still saw Home cards flicker (moving between The Grinch
// and Home Alone in the Top 10). The new [tex-despejo] lines showed posters evicted with frio-ha=2..8:
// art that was on screen a few frames ago (a transition, the Details page opening over the Home, a card
// that skipped its request for a frame) and is drawn again right after, so it comes back grey and
// reloads. Outside real memory pressure, art requested in the last NV_TEX_MORNO frames is not a victim:
// a NEW request waits a few frames for a slot instead (slotLivre returns -1 and the draw asks again),
// which shows as a card loading, never as a card on screen vanishing.
#define NV_TEX_MORNO 20
// Casa (2026-12-18): how long a moving prefetch is kept from eviction before its card shows (~1.5 s at 60 fps).
#define NV_TEX_ADIANTE_Q 90
// semPressao is computed once per despejar() call: pressaoAtiva() reads the clock and may update state.
static int morno(const Item *it, int semPressao) {
  return semPressao && it->ultimoQuadro && quadroAtual - it->ultimoQuadro <= NV_TEX_MORNO;
}
// Casa (2026-12-15): a ring of the last evictions, so a request for art that left moments ago is logged
// as [tex-volta]: that pair (evicted, asked again) is the flicker itself, measured instead of guessed.
#define NV_TEX_VOLTA_N 32
static unsigned long voltaHash[NV_TEX_VOLTA_N], voltaQuadro[NV_TEX_VOLTA_N];
static int voltaPos;
static unsigned long voltaJanela; static int voltaLogs;

static int despejar(int forcar) {
  int melhor = -1; unsigned long menor = ~0UL;
  int frio = 0;
  const int semPressao = !pressaoAtiva() && pressaoPlay == 100;
  { int nPf = 0, lru = -1; unsigned long m = ~0UL;
    for (int i = 0; i < nMax; i++) {
      if (itens[i].estado != PRONTO || quente(&itens[i]) || residente(&itens[i]) || !dePassagem(&itens[i])) continue;
      nPf++;
      if (itens[i].uso < m) { m = itens[i].uso; lru = i; }
    }
    if (nPf > NV_TEX_PASSAGEIROS_FRIOS) { melhor = lru; frio = 1; goto sai; } }
  for (int i = 0; i < nMax; i++) {
    if (itens[i].estado != PRONTO || residente(&itens[i])) continue;
    if (!dePassagem(&itens[i]) && morno(&itens[i], semPressao)) continue;   // Casa (2026-12-15): see morno()
    // Casa (2026-12-18): a moving prefetch not yet on screen is about to be: the next prefetch must not evict it.
    if (semPressao && itens[i].lookahead && itens[i].adianteQuadro &&
        quadroAtual - itens[i].adianteQuadro <= NV_TEX_ADIANTE_Q) continue;
    if (quente(&itens[i])) { if (frio) continue; }
    else if (!frio) { frio = 1; melhor = -1; menor = ~0UL; }
    if (melhor < 0 || distancia(&itens[i]) > distancia(&itens[melhor]) ||
        (distancia(&itens[i]) == distancia(&itens[melhor]) && itens[i].uso < menor)) {
      menor = itens[i].uso; melhor = i;
    }
  }
sai:
  if (melhor < 0) return -1;
  (void)forcar;
  if (!frio) return -1;
  tex_despejos++; tex_despejos_total++;
  if (!frio) { tex_despejos_quentes++; tex_despejos_quentes_total++; }
  // Casa (2026-12-15): the owner saw posters on the Home flicker with the screen still, and the
  // log only said "tex-despejos=110 every 3 s". Each eviction now says which art left and why it
  // was a candidate, capped per window so a thrash cannot flood logcat.
  if (tex_despejos <= 24) {
    const Item *v = &itens[melhor];
    printf("[tex-despejo] hash=%08lx %dx%d lim=%d frio-ha=%lu dist=%d pass=%d hero=%d urg=%d\n",
           v->hash, v->w, v->h, v->limite,
           v->ultimoQuadro ? (unsigned long)(quadroAtual - v->ultimoQuadro) : 0UL,
           distancia(v), v->passageiro, ehHero(v), v->urgente);
  }
  voltaHash[voltaPos] = itens[melhor].hash; voltaQuadro[voltaPos] = quadroAtual;
  voltaPos = (voltaPos + 1) % NV_TEX_VOLTA_N;
  if (itens[melhor].tex) { gfx_tex_esquecer(itens[melhor].tex); glDeleteTextures(1, &itens[melhor].tex); }
  bytesUsados -= bytesTextura(&itens[melhor]);
  if (bytesUsados < 0) bytesUsados = 0;
  soltarBruto(&itens[melhor]);
  memset(&itens[melhor], 0, sizeof(Item));
  itens[melhor].lum = -1;   // 0 seria "preto"; o desconhecido e -1
  itens[melhor].corR = -1;
  return melhor;
}

// Evicts the least used until it fits the budget. Called with the mutex locked.
// Stops when only hot or in-flight art is left: see despejar().
//
// SYSTEM MEMORY PRESSURE (Android onTrimMemory). A texture upload once took 16 s
// with the low-memory killer active (HANDOFF-PERFORMANCE, item 4): the app kept
// asking for memory while the system tried to take it back. Under a warning, the
// effective ceiling drops for a few seconds, and podar() evicts COLD art until it
// fits: never the hot one nor the one in flight (see despejar). Once the deadline
// passes, the ceiling returns on its own: onTrimMemory warns on the transition,
// not for as long as it lasts. Written by the JNI thread, read by the drawing
// thread; a 32-bit int, no lock.
#define NV_TEX_PRESSAO_MS 30000u
static volatile int pressaoPct = 100;
static int pressaoLivrePct = 100; // Sampled MemAvailable pressure lasts until recovery.
static volatile Uint32 pressaoAte;
// ANDROID PLAYBACK: the trim (below) expires after 30 s, because onTrimMemory
// warns on the transition, while the video plays for hours and the home art stays
// resident the whole time. With a persistent full-screen ceiling, gpu-cache +
// player buffer + parallel chunks + preload of the next title blew up a 2.4 GB TV
// (PSS ~575 MB, lmkd killed the app). During playback the effective ceiling stays
// at this fraction, until the video session closes. On Android it turns on with
// the video; on webOS/.tpk only when the TV is out of memory (tex_memoria_livre).
// `pressaoPlay` is declared next to the forward declarations (pruning reads it).
static int pressaoAtiva(void) {
  if (pressaoPct >= 100) return pressaoLivrePct < 100;
  if ((int)(SDL_GetTicks() - pressaoAte) >= 0) {
    pressaoPct = pressaoPct <= 25 ? 50 : pressaoPct <= 50 ? 75 : 100;
    pressaoAte = SDL_GetTicks() + 5000u;
    printf("[tex] timed memory trim recovering: %d%%\n", pressaoPct);
    fflush(stdout);
    return pressaoPct < 100 || pressaoLivrePct < 100;
  }
  return 1;
}
static int pressaoSevera(void) {
  return pressaoAtiva() && (pressaoPct <= 25 || pressaoLivrePct <= 25);
}
static long limiteBytes(void) {
  (void)pressaoAtiva(); // Expire timed trims before combining the caps.
  int pct = pressaoPct < pressaoLivrePct ? pressaoPct : pressaoLivrePct;
  long lim = pct < 100 ? orcamento / 100 * pct : orcamento;
  if (pressaoPlay < 100 && orcamento / 100 * pressaoPlay < lim)
    lim = orcamento / 100 * pressaoPlay;
  // Pressure must never make the current screen exceed its own cap.
  if (lim < orcamento) {
    long tela = 0;
    for (int i = 0; i < nMax; i++)
      if (quente(&itens[i])) tela += bytesTextura(&itens[i]);
    if (tela > lim) lim = tela < orcamento ? tela : orcamento;
  }
  return lim;
}
// % of the ceiling that stays while a video is open (playing or not: closing the
// session, not pausing, is what releases it). Number from the RAM measured on the
// 2.4 GB TV: 217 MB of texture + ~160 MB of player/setup brought the app down;
// with <= 96 MB of texture the sum fits. The home decodes again on return; the
// disk cache is still there.
int tex_pressao_play_pct(void) {
#ifdef NV_ANDROID
  if (!orcMemTotal) return 50;
  if (orcMemTotal < 3000) return 40;
  return 75;
#else
  // webOS/.tpk: the floor is NOT unconditional. The rule is "smaller caps only under
  // low memory". The band comes from the 3 s report (pressaoPlayMin, in
  // tex_memoria_livre): a TV with headroom (C9 with GBs free) keeps the whole cache
  // during playback; the tight G4 drops to the floor measured in #415.
  return pressaoPlayMin;
#endif
}
void tex_pressao_reproducao(int ligada) {
  pressaoPlayLigada = ligada;
  int pct = ligada ? tex_pressao_play_pct() : 100;
  if (pct == pressaoPlay) return;
  pressaoPlay = pct;
  printf("[tex] reproducao %s: teto a %d%% enquanto o video durar\n",
         ligada ? "aberta" : "fechada", pct);
  fflush(stdout);
}
// ComponentCallbacks2.onTrimMemory levels -> fraction of the ceiling that stays.
// 5/10/15 are with the app in the foreground (MODERATE/LOW/CRITICAL); 20 is the UI
// hidden; 40+ is the app in the background; 60/80 the process at the top of the
// killer's list. An unknown level or < 5 changes nothing.
int tex_pressao_pct(int nivel) {
  if (nivel >= 60) return 25;
  if (nivel >= 20) return 50;
  if (nivel >= 15) return 40;
  if (nivel >= 10) return 60;
  if (nivel >= 5) return 80;
  return 100;
}
void tex_pressao_memoria(int nivel) {
  int pct = tex_pressao_pct(nivel);
  if (pct >= 100) return;
  /* A weaker warning does not loosen a stronger one that is still in force. */
  if (pressaoAtiva() && pressaoPct < pct) pct = pressaoPct;
  pressaoPct = pct;
  pressaoAte = SDL_GetTicks() + NV_TEX_PRESSAO_MS;
  printf("[tex] pressao de memoria (trim %d): teto a %d%% por %u s\n", nivel, pct, NV_TEX_PRESSAO_MS / 1000u);
  fflush(stdout);
}
#ifdef NV_ANDROID
#include <jni.h>
JNIEXPORT void JNICALL
Java_casa_nuviofy_tv_NuvioActivity_nativeTrimMemoria(JNIEnv *env, jobject act, jint nivel) {
  (void)env; (void)act;
  tex_pressao_memoria((int)nivel);
}
#endif

// UNDER PRESSURE: CPU memory that podar() does not reach. The decoded surface
// (`sup`) and the downloaded bytes (`bruto`) stay outside bytesUsados. Without
// this pass, a warning in the middle of a decode would take down only the GPU
// side, and the live buffers would keep holding the heap, and malloc_trim does
// not release what is allocated. The request dies with it (desistir): with the TV
// at the floor, keeping a ready decode for "maybe drawing later" is what filled
// the G4 in #415.
// `falhas` = also clears the FAILED slots (tex_aliviar, before the pipeline is
// reopened); in the frame scan the failed slot stays, keeping its backoff.
static void soltarCpu(int falhas) {
  for (int i = 0; i < nMax; i++) {
    if (!falhas && quente(&itens[i])) continue;
    if (itens[i].estado == DECODIFICADO && itens[i].sup) {
      if (uplSup == itens[i].sup) uplSup = NULL;   // envio em curso revalida pelo idx
      liberarSup(itens[i].sup);
      itens[i].sup = NULL;
      desistir(i);
    } else if ((itens[i].estado == PENDENTE && !itens[i].naFilaDec &&
                !itens[i].filaRedeEm) ||
               (falhas && itens[i].estado == FALHOU)) {
      // The idx of a PENDING ALREADY IN A QUEUE (network or decode) cannot become EMPTY
      // here: the queue is a ring of indices, and it would return the number to the next
      // slot that occupies it. It gives up by itself when it is taken out; the `bruto`
      // is released anyway.
      desistir(i);
    } else if (itens[i].estado == FALHOU || itens[i].bruto) {
      soltarBruto(&itens[i]);
    }
  }
}

static void podar(void) {
  long lim = limiteBytes();
  while (bytesUsados > lim)
    if (despejar(0) < 0) break;
}

// webOS/.tpk has no onTrimMemory: the 3 s report (main.c) passes MemAvailable.
// #415 (LG G4, webOS 9, MemTotal 1965 MB): 127 MB of resident art with the 4K
// video full screen (tela=0), and webOS closed the app with 92 MB free.
// The 150/300 MiB thresholds scale down below 1965 MiB RAM; recovery needs
// another 60 MiB (also scaled). Sampled pressure does not use the trim timer.
// The same report arms the playback floor band (pressaoPlayMin): opening a video
// on a tight TV already starts with the cache at the floor. The allocation peak
// of the pipeline happens BEFORE memory drops for good, and waiting would have
// left the whole cache alive during startup. The band also tightens a floor that
// is already on; it only loosens on close (an open video does not recover art
// under intermittent pressure). The home decodes from disk again on return.
void tex_memoria_livre(long livreMb) {
  if (livreMb < 0) return;
  long ram = orcMemTotal > 0 && orcMemTotal < 1965 ? orcMemTotal : 1965;
  long duro = 150 * ram / 1965, baixo = 300 * ram / 1965;
  long folga = 60 * ram / 1965;
  int pct = livreMb < duro ? 25 : livreMb < baixo ? 50 : 100;
  // Stay in each band until available memory clears its recovery margin.
  if (pressaoLivrePct == 25 && livreMb < duro + folga) pct = 25;
  else if (pressaoLivrePct < 100 && pct == 100 && livreMb < baixo + folga) pct = 50;
  if (pct != pressaoLivrePct) {
    pressaoLivrePct = pct;
    printf("[tex] MemAvailable=%ld MB: texture cap at %d%%\n", livreMb, pct);
    fflush(stdout);
  }
  pressaoPlayMin = pct == 25 ? 20 : pct == 50 ? (orcMemTotal >= 3500 ? 35 : 20) : 100;
  if (pressaoPlayLigada && pressaoPlayMin < pressaoPlay) pressaoPlay = pressaoPlayMin;
}
void tex_aliviar(void) {
  tex_pressao_memoria(80);
  if (!mtx) return;
  SDL_LockMutex(mtx);
  soltarCpu(1);
  podar();
  SDL_UnlockMutex(mtx);
}

// Directory where the downloaded images stay. Once downloaded, an image is valid
// forever: movie art does not change. Without this, each return to the home would
// redo dozens of downloads.
// Texture width ceiling.
//
// 960 and not 1280. The math: the art card measures 410 px and the large detail
// card 684; only the hero and the full-screen art go past that, and in those two
// the image already looks blurred or covered with text. At 1280 the cache lived
// PRESSED against the 72 MB ceiling (measured: 71.4 MB with 29 textures), evicting
// and downgrading non-stop, which shows up as 30 fps with jank on every frame
// after a few minutes of use. At 960 the same scene fits comfortably.
// Decode ceiling for CARD art.
//
// It was 960 for everything, and the largest card art the screen draws is the
// episode thumbnail, at 640 (NV_DETP_EP_W). A poster 212 wide was decoded at
// 960x1440 and cost 5 MB of texture: twenty of them already exceed the whole
// 96 MB budget.
//
// This is what the owner saw: moving through the rows, and mainly when OPENING A
// MOVIE (which asks for the 1920 backdrop plus episode thumbnails, related posters
// and cast photos all at once), the total blew past the limit and podar() evicted
// everything on screen: it turned grey and did not come back.
//
// 640 covers the largest card art with no spare room and divides the cost by 2.25:
// the same poster now costs 2.2 MB. The hero keeps its own 1920 ceiling, through
// promotion. (The #define is at the top of the file: despejar() needs it first.)
// HERO CEILING: 1920 on webOS, 1280 on Tizen. Both numbers are measured, and they
// measure different things because the two TVs behave in opposite ways.
//
//   LG C9      despejos=0      average wait 287 ms    overruns 3 in 18
//   Samsung    despejos=31 to 56 per 3 s sample, average wait 399 ms,
//   AU7000     overruns 18 in 24: three out of four hero swaps
//              show the placeholder instead of the art
//
// On Tizen the cache LIVES PRESSED against the ceiling (texturas=94, 94.4 MB of 96)
// and cycles almost entirely every few seconds. Each lap costs downloading,
// decoding and uploading again, and that is what shows up as FPS 22-28 with 35
// janks. A 1920x1080x4 hero is 8.3 MB; at 1280 it is 3.7 MB: 55% less, and decode
// drops along with it, which is what the 400 ms wait measures.
//
// WHY NOT PRE-FETCH THE NEIGHBORS, which was the request in #21: pre-fetching ADDS
// two hero textures to a cache that is already evicting. What would leave are the
// posters, and the same reporter says the posters are slow too. That would trade
// a slow background for everything being slow.
//
// The LG stays at 1920 because there is no problem to solve there, and cutting
// quality where there is no defect is only a loss.
// (The #define of NV_TEX_HERO_LARG_MAX is at the top of the file.)

// PER-USE CEILING: the 640 above is the default, and it is TOO LARGE for most art.
// It was sized by the LARGEST card art (the episode thumbnail, 640), but it applies
// to all of them: a poster drawn 212 wide was decoded at 640x960 and cost 2.4 MB.
// With the 96 MB budget that gives ~40 textures. MEASURED on the device, with the
// home scrolling, the log showed `texturas=40 pend=32 92.3MB`: the queue was
// jammed, and the cache was already evicting what was still on screen to fit what
// was coming in.
//
// That is the "loads things as you pass" effect: not slow network or decode, but
// the cache hitting the ceiling and re-decoding what it has just evicted.
//
// Here each caller requests by the WIDTH IT IS DRAWN AT, and the math becomes
// width * buffer scale * margin. On the TV the scale is 1 (drawable=1920x1080,
// measured), and a poster now costs ~420 KB instead of 2.4 MB: almost six times
// more art in the same budget. On a retina Mac the scale is 2 and the Mac preview
// stays sharp.
//
// The MARGIN of 1.25 covers the card that grows when it receives focus (scale
// ~1.08), and avoids resampling at the exact limit, which jags.
#define NV_TEX_FOLGA 1.25f
// IMAGE QUALITY, chosen on the Settings screen: 0 low, 1 default, 2 high.
//
// WHAT IT CHANGES IS THE DECODE CEILING, and only that: the drawing is the same at
// any level. The margin over the drawing width exists for the card that grows on
// focus and for art that scales up on a larger screen. Raising the margin means
// asking for more source pixels for the SAME drawing, which is literally the
// definition of image quality here.
//
//   low      1.00  art arrives at the drawing size; it is the one that loads
//                  first, and it fits a 2016 TV with 624 MB of RAM
//   default  1.25  what it always was
//   high     1.60  ~64% more pixels per art; memory rises with it (area)
//
// THE HERO CEILING follows: on low it drops to 1280, which is what most sources
// deliver, and full-screen art stops costing 8 MB per swap.
//
// No reload: it applies to the art that ENTERS from now on. Re-decoding the whole
// cache on the switch would be a few seconds of stutter on the Settings screen,
// and what is already decoded is not wrong: it just does not improve until it is
// evicted.
static int qualidadeImg = 1;
void tex_qualidade(int nivel) {
  if (nivel >= 0 && nivel <= 2) { qualidadeImg = nivel; arte_tamanho_qualidade(nivel); }
}
static float folgaDaQualidade(void) {
  return qualidadeImg == 0 ? 1.00f : qualidadeImg == 2 ? 1.60f : NV_TEX_FOLGA;
}
// TOTAL RAM measured at startup: declared at the top (pressaoPlay uses it).
// PROFILE HERO CEILING (tex_definir_teto_heroi): 0 = no ceiling of its own, only
// the quality rule below. It is a CEILING, never a floor: 1920 here does not raise
// Tizen above 1280 without High quality, and Low quality stays at 1280.
static int tetoHeroiPerfil = 0;
static int tetoDoHeroiQualidade(void);
static int tetoDoHeroi(void) {
  int t = tetoDoHeroiQualidade();
  // Utgard (.tpk, #286): 960 also applies to the recorded/diagnostic profile, which
  // ptv_limitar never lets go below 1280, and to High quality.
  if (ptv_gpu_utgard_atual() && t > 960) t = 960;
  return tetoHeroiPerfil >= 640 && tetoHeroiPerfil < t ? tetoHeroiPerfil : t;
}
static int tetoDoHeroiQualidade(void) {
#ifdef NV_TIZEN3_LITE
  return NV_TEX_HERO_LARG_MAX;
#endif
  if (qualidadeImg == 0 || (orcMemTotal > 0 && orcMemTotal <= 1300)) return 1280;
#ifdef __EMSCRIPTEN__
  // SAMSUNG: 1280 is the factory ceiling (fixed 256 MiB heap, see the note on the
  // measurements), and on a 4K TV that is a background stretched 1.5x: "the artwork
  // looks kind of pixelated" (owner, 21/09/2026, Tizen 10 emulator). Whoever chose
  // HIGH quality on a TV with 2 GB or more gets the hero at 1920, which costs the
  // same as on the LG (8 MB per art). With 1 GB it stays at 1280, where the heap is
  // tight (D1 record 1193: 5.7 MiB free at startup).
  if (qualidadeImg == 2 && orcMemTotal >= 2000) return 1920;
#endif
  return NV_TEX_HERO_LARG_MAX;
}
static float escalaBuf = 1.0f;
// Budget scale. On a TV the MB are physical RAM: a 4K drawable (escala 2) must
// not multiply them by 4 (128 MB became 512 and the TCL hit the LMK at 720 MB).
// Only the desktop preview (Mac retina) scales, so it mirrors the TV scene.
static float escalaOrc(void) {
#if defined(NV_ANDROID) || defined(NV_TPK) || defined(NV_WEBOS)
  return 1.0f;
#else
  return escalaBuf > 0.1f ? escalaBuf : 1.0f;
#endif
}

__attribute__((unused)) static int arquivoCacheImagem(const char *nome) {
  const char *p = nome;
  while (isxdigit((unsigned char)*p)) p++;
  if (p - nome < 8 || p - nome > 16) return 0;
  return !strcmp(p, ".jpg") || !strcmp(p, ".jpeg") || !strcmp(p, ".png") ||
         !strcmp(p, ".webp") || !strcmp(p, ".gif");
}

void tex_escala(float e) {
  if (e > 0.1f && e < 8.0f) escalaBuf = e;
}


void tex_cache_dir(const char *dir) {
  if (!dir || !*dir) return;
  snprintf(dirCache, sizeof dirCache, "%s", dir);
  mkdir(dirCache, 0777);
#ifndef __EMSCRIPTEN__
  cachearte_nativo_configurar_diretorio(dirCache);
#endif
#ifdef __EMSCRIPTEN__
  /* Artwork has its own lazy IndexedDB database. Do not put these bodies in
   * /nuvio IDBFS: syncfs would hydrate the complete image collection at boot. */
  cachearte_iniciar();
  cachearte_limite_bytes(NV_CACHE_DISCO_MAX);
#endif
  // THE FOLDER MAY EXIST AND NOT BE WRITABLE, and this has already happened:
  // tools/arm.sh sends art/ in a tar made on the Mac, and the tar, extracted as root
  // on the TV, stamps the owner with the Mac's uid (13888160) and mode 755. The app
  // runs as uid 5152, so after EVERY deploy the folder stayed read-only.
  //
  // The effect was invisible: garantirLocal downloaded the image, the fopen of the
  // temporary failed, it returned 0 without saying anything, and the only symptom
  // was "card without art". Measured: 91 "decode falhou" in one browse, with ZERO
  // network errors: the images arrived and were thrown away. Each one is requested
  // again up to the third backoff, so the two decode threads stay busy downloading
  // what can never be saved.
  //
  // The app cannot fix it (a chmod by a non-owner fails), but it MUST say so.
  // Without this line the defect has no way to be attributed to its cause.
  if (access(dirCache, W_OK) != 0)
    printf("[tex] PASTA DE CACHE SEM ESCRITA: %s — toda imagem baixada sera"
           " descartada (confira o dono, o deploy carimba o uid do Mac)\n",
           dirCache);

  // WHAT IS ALREADY ON DISK ALSO COUNTS. cacheDiscoBytes started at 0 on every
  // startup and only added what the session added, so the NV_CACHE_DISCO_MAX ceiling
  // never saw the total from previous sessions: the folder grew without limit over
  // the days, and the log said "cache-disco=0.0MB" with art recorded inside.
  //
  // MEASURED on 17/09 on the QN85Q70AAGXZD: 147 files and 23.3 MB in /nuvio/cache,
  // while the report for the whole session printed 0.0MB. The ceiling is 48 MB, so
  // the counter was off by nearly as much as what it measures.
  //
  // The scan runs once per startup, with the folder already open, and what it costs
  // is one stat per file.
  //
  // ON THE LG THE SCAN LEFT HERE (22/09/2026): it became the in-memory index of
  // cachearte.c, read once by the write thread when it starts (iniciarGravador),
  // without holding anything that the drawing or the network threads wait on. With
  // 3309 files on the eMMC, it is not a cheap "one stat per file".
#ifdef __EMSCRIPTEN__
  { DIR *d = opendir(dirCache);
    struct dirent *e;
    long total = 0;
    int n = 0;
    if (d) {
      while ((e = readdir(d)) != NULL) {
        char caminho[768];
        struct stat st;
        if (!arquivoCacheImagem(e->d_name)) continue;
        snprintf(caminho, sizeof caminho, "%s/%s", dirCache, e->d_name);
        if (lstat(caminho, &st) == 0 && S_ISREG(st.st_mode)) {
          total += st.st_size; n++;
          arqDiscoRegistrar(caminho);
        }
      }
      closedir(d);
      cacheDiscoBytes = total;
      publicarCacheDisco();
      if (n)
        printf("[tex] cache de disco ja tinha %d arquivo(s), %.1f MB\n",
               n, total / 1048576.0);
    } }
#else
  iniciarGravador();
#endif
  fflush(stdout);
}

#ifdef __EMSCRIPTEN__
// MARKS USE, so that pruning really is by LESS USED.
//
// podarCacheDisco sorts by mtime, and without this call the mtime is the date of
// the WRITE. The effect would be the opposite of what is intended: the MOST read
// art (the home's, written weeks ago and served from disk since then) has the
// oldest mtime and would be the first to leave, while a poster opened once
// yesterday would stay. Touching the mtime on a cache hit turns "write date" into
// "last use date", which is what the sort needs.
//
// On IDBFS the mtime is an in-memory field; it does not cost a trip to disk.
static void marcarUso(const char *caminho) { utime(caminho, NULL); }

// PRUNES THE OLDEST, not the newly arrived one.
//
// The previous version did the opposite: past the ceiling, it deleted the file
// that had JUST been downloaded ("the newest does not stay"). That is the worst
// possible policy: it guarantees that the art on screen right now never stays in
// cache, and that it is downloaded again the next time it appears. The "hot" set
// it meant to preserve is exactly what it was throwing away.
//
// The defect only became VISIBLE on 17/09, when cacheDiscoBytes started counting
// what was already on disk (before, it started at 0 on every startup, the ceiling
// was never reached and the branch never ran). Fixing the counter switched on a
// path that had been wrong since it was written.
//
// Now it sorts by modification date and deletes from the oldest to the newest
// until it fits again, with a 25% margin so that it does not prune on every new
// file.
static void podarCacheDisco(void) {
  struct { char nome[64]; long tam; time_t quando; } lista[512];
  int n = 0, i, j;
  long alvo = NV_CACHE_DISCO_MAX - NV_CACHE_DISCO_MAX / 4;
  DIR *d = opendir(dirCache);
  struct dirent *e;
  if (!d) return;
  while ((e = readdir(d)) != NULL && n < (int)(sizeof lista / sizeof *lista)) {
    char caminho[768];
    struct stat st;
    if (e->d_name[0] == '.') continue;
    snprintf(caminho, sizeof caminho, "%s/%s", dirCache, e->d_name);
    if (stat(caminho, &st) != 0 || !S_ISREG(st.st_mode)) continue;
    snprintf(lista[n].nome, sizeof lista[n].nome, "%s", e->d_name);
    lista[n].tam = (long)st.st_size;
    lista[n].quando = st.st_mtime;
    n++;
  }
  closedir(d);
  // Insertion: there are hundreds of entries, and this runs when the ceiling
  // overflows, not per frame. A qsort here would only add a comparator to read.
  for (i = 1; i < n; i++) {
    int k = i;
    while (k > 0 && lista[k - 1].quando > lista[k].quando) {
      char nm[64]; long tm; time_t qd;
      snprintf(nm, sizeof nm, "%s", lista[k - 1].nome); tm = lista[k - 1].tam; qd = lista[k - 1].quando;
      lista[k - 1] = lista[k];
      snprintf(lista[k].nome, sizeof lista[k].nome, "%s", nm); lista[k].tam = tm; lista[k].quando = qd;
      k--;
    }
  }
  for (j = 0; j < n && cacheDiscoBytes > alvo; j++) {
    char caminho[768];
    snprintf(caminho, sizeof caminho, "%s/%s", dirCache, lista[j].nome);
    if (remove(caminho) != 0) continue;
    cacheDiscoBytes -= lista[j].tam;
    if (cacheDiscoBytes < 0) cacheDiscoBytes = 0;
  }
  printf("[tex] cache de disco podado: %d arquivo(s) antigos, agora %.1f MB\n",
         j, cacheDiscoBytes / 1048576.0);
  fflush(stdout);
}
#endif

// Stable file name from the URL. A simple hash (FNV-1a) and not the URL itself,
// because URLs carry slashes, query strings and characters that do not fit in a
// file name, and because two different URLs need different files.
static void nomeDeCache(const char *url, char *dst, size_t tam) {
  unsigned long h = 2166136261UL;
  const char *p = url, *ponto = strrchr(url, '.');
  char ext[8] = ".jpg";
  for (; *p; p++) { h ^= (unsigned char)*p; h *= 16777619UL; }
  if (ponto && strlen(ponto) <= 5 && !strchr(ponto, '/'))
    snprintf(ext, sizeof ext, "%s", ponto);
  snprintf(dst, tam, "%s/%08lx%s", dirCache, h, ext);
}

#ifdef __EMSCRIPTEN__
// FILES ALREADY IN THE CACHE FOLDER (Tizen, 24/09/2026). On Tizen only GIF goes to
// a file (gif.c reads by path); the rest lives in Item.bruto. But the network
// thread only found out it was a GIF AFTER downloading the whole body into memory,
// and then threw the bytes away and called garantirLocal, which either found the
// file (download wasted) or downloaded EVERYTHING AGAIN. D1 records from the
// rawldon TV: the 1 MB GIF avatar (a1edacf2, 498x448) was downloaded 4 times in
// session 2262 (1.4.3: 2929+761+473+377 ms), 3 times in 2512 (1.4.4) and 2 times in
// 1839 (1.4.1), with the file already in /nuvio/cache since the previous session
// ("cache de disco ja tinha 2 arquivo(s), 2.1 MB"). In 2565 (1.4.5), without the
// file, the first request downloaded TWICE (`image_requests=2 net_ms=3169`). It
// stalled one of the TWO art network threads for 0.4 to 3 s per request, while the
// home was already asking for the posters, and they waited behind it
// (`fila-rede wait=2706`). With this record, a request for a file that already
// exists goes straight to garantirLocal (one fopen, no network).
//
// Names only, in memory: the startup scan (tex_cache_dir) already read the folder,
// and garantirLocal records what it writes. A name that pruning deleted stays here
// harmlessly: garantirLocal checks the file and downloads it if it is missing.
#define NV_ARQ_DISCO_MAX 128
static unsigned long arqDisco[NV_ARQ_DISCO_MAX];
static int nArqDisco, proxArqDisco;
static pthread_mutex_t arqDiscoMtx = PTHREAD_MUTEX_INITIALIZER;
static void arqDiscoRegistrar(const char *dst) {
  unsigned long h = hashCaminho(dst);
  int i;
  pthread_mutex_lock(&arqDiscoMtx);
  for (i = 0; i < nArqDisco && arqDisco[i] != h; i++) {}
  if (i == nArqDisco) {
    if (nArqDisco < NV_ARQ_DISCO_MAX) arqDisco[nArqDisco++] = h;
    else { arqDisco[proxArqDisco] = h; proxArqDisco = (proxArqDisco + 1) % NV_ARQ_DISCO_MAX; }
  }
  pthread_mutex_unlock(&arqDiscoMtx);
}
static int arqDiscoTem(const char *dst) {
  unsigned long h = hashCaminho(dst);
  int i, achou = 0;
  pthread_mutex_lock(&arqDiscoMtx);
  for (i = 0; i < nArqDisco && !achou; i++) achou = arqDisco[i] == h;
  pthread_mutex_unlock(&arqDiscoMtx);
  return achou;
}
#endif

#ifndef __EMSCRIPTEN__
/* Never removes the file between the network delivery and the read by the decoder.
 * Lock order: s_native_mtx (cachearte) and mtx are taken separately, never one
 * inside the other. */
static int discoProtegido(const char *caminho, void *ctx) {
  int i, protegido = 0;
  (void)ctx;
  if (cachearte_nativo_protegido(caminho)) return 1;
  pthread_mutex_lock(&vidaMtx);
  if (!mtx) { pthread_mutex_unlock(&vidaMtx); return 0; }
#ifdef NV_TEX_TEST_BEFORE_DISK_LOCK
  NV_TEX_TEST_BEFORE_DISK_LOCK();
#endif
  SDL_LockMutex(mtx);
  for (i = 0; i < nMax; i++) {
    char local[600];
    if (itens[i].estado != PENDENTE) continue;
    nomeDeCache(itens[i].caminho, local, sizeof local);
    if (!strcmp(local, caminho)) { protegido = 1; break; }
  }
  SDL_UnlockMutex(mtx);
  pthread_mutex_unlock(&vidaMtx);
  return protegido;
}
static void publicarDiscoNativo(void) {
  __atomic_store_n(&cacheDiscoSnapshot, cachearte_nativo_indice_bytes(), __ATOMIC_RELEASE);
}
/* Ver NV_CACHE_DISCO_FRACAO. Um statvfs, microssegundos: roda por gravacao. */
static long tetoDisco(void) {
  struct statvfs fs;
  long teto = NV_CACHE_DISCO_MAX;
  if (dirCache[0] && statvfs(dirCache, &fs) == 0) {
    if ((double)fs.f_bavail * fs.f_frsize < 300.0 * 1048576.0)
      return NV_CACHE_DISCO_PISO;
    double possivel = (double)fs.f_bavail * (double)fs.f_frsize +
                      (double)cachearte_nativo_indice_bytes();
    double prop = possivel * NV_CACHE_DISCO_FRACAO / 100.0;
    if (prop < (double)teto) teto = (long)prop;
  }
  if (teto < NV_CACHE_DISCO_PISO) teto = NV_CACHE_DISCO_PISO;
  return teto;
}
static void podarSePreciso(long entrada, int forcar) {
  cachearte_nativo_podar(entrada, tetoDisco(), NV_CACHE_DISCO_RESERVA, forcar,
                         discoProtegido, NULL);
  publicarDiscoNativo();
}

/* Writes `dst` via a temporary file + rename, WITHOUT fsync: it is cache, and a
 * file lost in a power cut only costs downloading it again (the atomic rename
 * guarantees that a half-written file never gets the final name). ENOSPC/EDQUOT
 * on the first attempt forces pruning and tries again with the SAME bytes,
 * without going back to the network. It holds no lock during the I/O. */
static int gravarArquivo(const char *dst, const char *sufixo,
                         const unsigned char *corpo, long n) {
  char tmp[640];
  int tentativa, ok = 0, erro = 0;
  FILE *f;
  snprintf(tmp, sizeof tmp, "%s%s", dst, sufixo);
  podarSePreciso(n, 0);
  for (tentativa = 0; tentativa < 2; tentativa++) {
    size_t esc = 0;
    int fim = 0;
    errno = 0;
    f = fopen(tmp, "wb");
    if (f) {
      esc = fwrite(corpo, 1, (size_t)n, f);
      erro = errno;
      fim = fclose(f);
      if (fim != 0 && !erro) erro = errno;
      if (esc == (size_t)n && fim == 0) {
        if (rename(tmp, dst) == 0) { ok = 1; break; }
        erro = errno;
      }
    } else erro = errno;
    if (!erro) erro = EIO;
    printf("[tex] gravacao incompleta (%zu de %ld B, erro %d: %s): %.70s\n",
           esc, n, erro, strerror(erro), dst);
    fflush(stdout);
    remove(tmp);
    if (tentativa == 0 && (erro == ENOSPC || erro == EDQUOT)) {
      podarSePreciso(n, 1);
      continue;
    }
    break;
  }
  if (ok) cachearte_nativo_indice_registrar(dst, n);
  cachearte_nativo_gravacao(ok);
  publicarDiscoNativo();
  return ok;
}

/* BACKGROUND WRITE QUEUE (22/09/2026).
 *
 * The download hands the bytes to decode RIGHT AWAY (Item.bruto), and the copy
 * to disk enters here. One thread only, nice 19 on Linux: the TV's eMMC is a
 * single resource, and several writers would just fight over the same
 * controller queue. BOUNDED (entries and bytes): if the disk cannot keep up, the
 * new write is DISCARDED. The cache is an optimization, and the worst
 * consequence of discarding is downloading again next time. Never block the
 * network thread.
 *
 * While the file does not exist yet, the same request finds the bytes here
 * (gravacaoPendente) and does not go back to the network. */
#define NV_GRAV_MAX 32
#define NV_GRAV_BYTES (24L * 1024L * 1024L)
typedef struct { char dst[600]; unsigned char *b; long n; int cancelada; } Grav;
static pthread_mutex_t gravMtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gravCond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t gravVazia = PTHREAD_COND_INITIALIZER;
static Grav filaGrav[NV_GRAV_MAX];
static Grav gravAtual;            /* the one being written, still queryable */
static int gravIni, gravN, gravIniciado;
static long gravBytes;
static long gravDescartes;

static void limparCacheEnvenenado(void);
static void *fioGravador(void *arg) {
  (void)arg;
#ifdef __linux__
  /* Prioridade por fio: no Linux o nice vale por tid. */
  setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 19);
#endif
  /* The ONLY read of the folder in the session. It happens here, outside any lock
 * that another thread waits on. The first prune (art accumulated above the new
 * ceiling) also runs here, in the background. */
  limparCacheEnvenenado();
  cachearte_nativo_indice_construir();
  publicarDiscoNativo();
  cachearte_estatisticas_pedir();
  podarSePreciso(0, 0);
  for (;;) {
    char descartar[600] = "";
    pthread_mutex_lock(&gravMtx);
    while (!gravN) { pthread_cond_broadcast(&gravVazia); pthread_cond_wait(&gravCond, &gravMtx); }
    gravAtual = filaGrav[gravIni];
    filaGrav[gravIni].b = NULL;
    gravIni = (gravIni + 1) % NV_GRAV_MAX; gravN--;
    pthread_mutex_unlock(&gravMtx);
    if (gravAtual.b) gravarArquivo(gravAtual.dst, ".fila", gravAtual.b, gravAtual.n);
    pthread_mutex_lock(&gravMtx);
    // The decode may refuse the body while fwrite is still in progress.
    // It does not free the writer's buffer; it removes the file after the rename.
    if (gravAtual.cancelada) {
      snprintf(descartar, sizeof descartar, "%s", gravAtual.dst);
      pthread_mutex_unlock(&gravMtx);
      if (remove(descartar) == 0) {
        cachearte_nativo_indice_remover(descartar);
        publicarDiscoNativo();
      }
      pthread_mutex_lock(&gravMtx);
    }
    gravBytes -= gravAtual.n;
    free(gravAtual.b); gravAtual.b = NULL; gravAtual.dst[0] = 0; gravAtual.n = 0;
    gravAtual.cancelada = 0;
    pthread_mutex_unlock(&gravMtx);
  }
  return NULL;
}
// ONE-TIME CLEANUP OF 1.4.3. With the connection reuse of 1.4.2, the TV could write
// to the cache the bytes of ANOTHER image under the name of a poster (see
// soltarHandleR in rede.c), and the wrong file came back on every opening. The
// first time, here, in the background thread and before the index, the art cache
// is emptied; the mark prevents repeating it. Art is only cache: it is downloaded
// again on demand.
static void limparCacheEnvenenado(void) {
  char marca[600], cam[1100];
  DIR *d;
  struct dirent *e;
  long n = 0;
  FILE *f;
  if (!dirCache[0]) return;
  snprintf(marca, sizeof marca, "%s/.limpo-143", dirCache);
  if (access(marca, F_OK) == 0) return;
  d = opendir(dirCache);
  if (d) {
    while ((e = readdir(d)) != NULL) {
      if (e->d_name[0] == '.') continue;
      snprintf(cam, sizeof cam, "%s/%s", dirCache, e->d_name);
      if (remove(cam) == 0) n++;
    }
    closedir(d);
  }
  f = fopen(marca, "w");
  if (f) { fputs("1\n", f); fclose(f); }
  printf("[tex] cache de arte limpo uma vez (1.4.3): %ld arquivo(s)\n", n);
  fflush(stdout);
}
static void iniciarGravador(void) {
  pthread_t t;
  pthread_mutex_lock(&gravMtx);
  if (!gravIniciado && pthread_create(&t, NULL, fioGravador, NULL) == 0) {
    pthread_detach(t); gravIniciado = 1;
  }
  pthread_mutex_unlock(&gravMtx);
}
/* Copies the bytes: the original goes to decode, which frees it. 1 if it went in. */
static int enfileirarGravacao(const char *dst, const unsigned char *b, long n) {
  unsigned char *copia;
  int ok = 0;
  if (!dst || !b || n <= 0) return 0;
  pthread_mutex_lock(&gravMtx);
  if (gravIniciado && gravN < NV_GRAV_MAX && gravBytes + n <= NV_GRAV_BYTES &&
      (copia = (unsigned char *)malloc((size_t)n)) != NULL) {
    Grav *g = &filaGrav[(gravIni + gravN) % NV_GRAV_MAX];
    memcpy(copia, b, (size_t)n);
    snprintf(g->dst, sizeof g->dst, "%s", dst);
    g->b = copia; g->n = n; g->cancelada = 0;
    gravN++; gravBytes += n; ok = 1;
    pthread_cond_signal(&gravCond);
  } else {
    gravDescartes++;
    if (gravDescartes == 1 || gravDescartes % 50 == 0)
      printf("[tex] fila de gravacao cheia (%d, %.1f MB): %ld gravacao(oes) descartadas\n",
             gravN, gravBytes / 1048576.0, gravDescartes);
  }
  pthread_mutex_unlock(&gravMtx);
  return ok;
}
/* Copy of the bytes of `dst` not yet written, if any. */
static int gravacaoPendente(const char *dst, unsigned char **b, long *n) {
  int i, ok = 0;
  pthread_mutex_lock(&gravMtx);
  for (i = -1; i < gravN && !ok; i++) {
    Grav *g = i < 0 ? &gravAtual : &filaGrav[(gravIni + i) % NV_GRAV_MAX];
    if (g->b && !g->cancelada && !strcmp(g->dst, dst) &&
        (*b = (unsigned char *)malloc((size_t)g->n)) != NULL) {
      memcpy(*b, g->b, (size_t)g->n); *n = g->n; ok = 1;
    }
  }
  pthread_mutex_unlock(&gravMtx);
  return ok;
}
/* The decode refused the bytes: do not let the queue write poison into the cache. */
static void cancelarGravacao(const char *dst) {
  int i;
  pthread_mutex_lock(&gravMtx);
  if (gravAtual.b && !strcmp(gravAtual.dst, dst)) gravAtual.cancelada = 1;
  for (i = 0; i < gravN; i++) {
    Grav *g = &filaGrav[(gravIni + i) % NV_GRAV_MAX];
    if (g->b && !strcmp(g->dst, dst)) { gravBytes -= g->n; free(g->b); g->b = NULL; g->n = 0; }
  }
  pthread_mutex_unlock(&gravMtx);
}
/* Testes: espera a fila esvaziar (a gravacao em curso inclusive). */
void tex_cache_esperar_gravacoes(void) {
  pthread_mutex_lock(&gravMtx);
  while (gravIniciado && (gravN || gravAtual.b)) pthread_cond_wait(&gravVazia, &gravMtx);
  pthread_mutex_unlock(&gravMtx);
}
#endif

#ifdef __EMSCRIPTEN__
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif
#endif

// Downloads ONE url and returns the body only if it is an image; NULL, with the
// reason in the log. Separate from garantirLocal so that the TMDB reserve goes
// through the same filter (signature, size) as the original url.
// POSTER PROVIDER URLS NEVER GO TO THE LOG WITH WHAT COMES AFTER THE HOST: the
// SpatialPosters token and the RPDB key live in the query/path (posterprov.h).
// ALL OTHERS ALSO go through redaction (rede_url_log): the poster that a meta addon
// returns (btttr.cc from BetterPosters/PostersPlus, AioMetadata, RPDB,
// top-posters) carries the person's config in the PATH, and up to 1.6.4 it went
// whole into the log in "[tex] corpo curto"/"download falhou".
static const char *urlLog(const char *url, char *buf, size_t n) {
  return posterprov_e_provedor(url) ? posterprov_redigir(url, buf, n)
                                    : rede_url_log(url, buf, (unsigned)n);
}

static void logoOrigem(const char *url, const char *fonte, Uint32 ms) {
  char msg[320];
  const char *host = strstr(url, "://");
  host = host ? host + 3 : "local";
  size_t nHost = strcspn(host, "/?#");
  const char *at = memchr(host, '@', nHost);
  if (at) { nHost -= (size_t)(at + 1 - host); host = at + 1; }
  snprintf(msg, sizeof msg, "logo: origem hash=%08lx fonte=%s host=%.*s total_ms=%u",
           hashCaminho(url), fonte, (int)nHost, host, (unsigned)ms);
  marco(msg);
}

// ART THAT DOES NOT EXIST DOES NOT GO AROUND AGAIN (05/10/2026, B3).
//
// MEASURED in the D1 records (364 people since 22/09): `[tex] download falhou` in
// 94 people on the LG, 38 on the TPK, 33 on the WGT: almost all 404s from metahub
// (images/episodes/live) and from bingecat for ids without art, plus curl 28 at
// ~8.5 s. The per-item backoff (2 s/10 s/60 s, FALHOU) is only valid while the
// slot exists: once the slot is evicted, the failure goes with it, and the next
// opening of the screen downloads the SAME 404 again, occupying one of the art
// network threads while the visible art waits in the queue (fila-rede
// p50/p90/p99 0.6/2.4/10 s on the LG).
//
// Here the memory per URL lives outside the slot: 404/410 is valid for 24 h and
// survives a restart (file .arte-negativa in the cache folder, native only: the
// Tizen MEMFS does not persist, and there the XHR does not give the status here).
// An expired deadline is valid for 30 s only in RAM, because it comes from the
// network and not from the title. The key is the FNV of the URL actually
// requested (the size variant has its own).
//
// The 8 s DEADLINE DID NOT FALL: the SUCCESSFUL download on the LG has a p99 of
// 6.0 s (D1, 8,486 requests). A 5 s deadline would turn art that arrives today
// into failures. The cost of the long deadline was repeating the same dead host,
// and this memory is what cuts that.
#define NV_NEG_N 512
#define NV_NEG_404_S (24 * 3600)
#define NV_NEG_FALHA_S 30
typedef struct { unsigned long h; long ate; int fixa; } NegArte;
static NegArte negArte[NV_NEG_N];
static pthread_mutex_t negMtx = PTHREAD_MUTEX_INITIALIZER;
// pthread_once and not a loose flag (#203, TSAN: negTem x negTem on two download
// threads). With the flag, the second thread saw 1 before the first one finished
// reading the disk, and consulted the empty table; and both could load together.
static pthread_once_t negCarregada = PTHREAD_ONCE_INIT;
static int negAcertos;   // pedidos que a memoria poupou nesta sessao
static void negCaminho(char *dst, size_t tam) {
  snprintf(dst, tam, "%s/.arte-negativa", dirCache);
}
static void negCarregar(void) {
#ifndef __EMSCRIPTEN__
  char cam[600];
  FILE *f;
  long agora = (long)time(NULL);
  int i = 0;
  if (!dirCache[0]) return;
  negCaminho(cam, sizeof cam);
  f = fopen(cam, "rb");
  if (!f) return;
  pthread_mutex_lock(&negMtx);
  { unsigned long h; long ate;
    while (i < NV_NEG_N && fread(&h, sizeof h, 1, f) == 1 && fread(&ate, sizeof ate, 1, f) == 1)
      if (ate > agora && ate - agora <= NV_NEG_404_S) {
        negArte[i].h = h; negArte[i].ate = ate; negArte[i].fixa = 1; i++;
      } }
  pthread_mutex_unlock(&negMtx);
  fclose(f);
  if (i) { printf("[tex] arte negativa: %d url(s) sem arte lembradas do disco\n", i); fflush(stdout); }
#endif
}
static void negGravar(void) {
#ifndef __EMSCRIPTEN__
  // Casa (2026-12-18): two network threads hitting a 404 at once both wrote the same ".parcial" file and renamed
  // it, mixing or losing records. Writes are serialized by their own lock (negMtx stays short, for the lookups).
  static pthread_mutex_t negGravMtx = PTHREAD_MUTEX_INITIALIZER;
  char cam[600], tmp[620];
  FILE *f;
  long agora = (long)time(NULL);
  int i;
  if (!dirCache[0]) return;
  negCaminho(cam, sizeof cam);
  snprintf(tmp, sizeof tmp, "%s.parcial", cam);
  pthread_mutex_lock(&negGravMtx);
  f = fopen(tmp, "wb");
  if (!f) { pthread_mutex_unlock(&negGravMtx); return; }
  pthread_mutex_lock(&negMtx);
  for (i = 0; i < NV_NEG_N; i++)
    if (negArte[i].fixa && negArte[i].ate > agora) {
      fwrite(&negArte[i].h, sizeof negArte[i].h, 1, f);
      fwrite(&negArte[i].ate, sizeof negArte[i].ate, 1, f);
    }
  pthread_mutex_unlock(&negMtx);
  if (fclose(f) == 0) rename(tmp, cam); else remove(tmp);
  pthread_mutex_unlock(&negGravMtx);
#endif
}
static int negTem(const char *url) {
  unsigned long h = hashCaminho(url);
  long agora = (long)time(NULL);
  int i, r = 0;
  pthread_once(&negCarregada, negCarregar);
  pthread_mutex_lock(&negMtx);
  for (i = 0; i < NV_NEG_N; i++)
    if (negArte[i].h == h && negArte[i].ate > agora) { r = 1; negAcertos++; break; }
  pthread_mutex_unlock(&negMtx);
  return r;
}
__attribute__((unused)) static void negPor(const char *url, int segundos, int fixa) {
  unsigned long h = hashCaminho(url);
  long agora = (long)time(NULL);
  int i, alvo = 0;
  pthread_mutex_lock(&negMtx);
  for (i = 0; i < NV_NEG_N; i++) {
    if (negArte[i].h == h) { alvo = i; break; }
    if (negArte[i].ate < negArte[alvo].ate) alvo = i;   // vencida/livre primeiro
  }
  negArte[alvo].h = h; negArte[alvo].ate = agora + segundos; negArte[alvo].fixa = fixa;
  pthread_mutex_unlock(&negMtx);
  if (fixa) negGravar();
}
int tex_negativas_poupadas(void) { return negAcertos; }

static char *baixarImagem(const char *url, long *n, TexFetchTrace *trace) {
  char urlLogBuf[160];
  char *corpo;
  // VIRTUAL SOURCE URL (artereserva.h): the TMDB/Trakt background of an item that
  // only brought the catalog's. It resolves here, on the network thread, and
  // downloads the real one. The caller keeps writing under the virtual one, so the
  // lookup is not repeated.
  // -1 = there is no such art: it fails like a 404, and the drawing falls to the
  // next one.
  { char real[NV_TEX_URL_MAX];
    int r;
    Uint32 t = SDL_GetTicks();
    r = arte_fonte_resolver(url, real, sizeof real);
    if (trace) trace->resolveMs += SDL_GetTicks() - t;
    if (r < 0) {
      printf("[tex] fonte sem fundo para: %s\n", urlLog(url, urlLogBuf, sizeof urlLogBuf));
      fflush(stdout);
      return NULL;
    }
    if (r > 0) return baixarImagem(real, n, trace);
  }
  // It is already known that this URL has no art (see negTem): it fails right away,
  // without occupying the thread. The drawing falls to the next source, as with a 404.
  if (negTem(url)) return NULL;
  long tetoAnterior = rede_teto;
  rede_teto = (long)cachePerfil().corpoMb * 1048576;
  // 8 s and not 25: this is an IMAGE. With 25 s, two dead URLs held the two decode
  // threads for almost a minute, and the whole screen stopped receiving art,
  // repeatedly, because nothing remembers the failure.
  { Uint32 t = SDL_GetTicks();
#ifdef __EMSCRIPTEN__
    // SAMSUNG (#112): the Tizen Chromium blocks EVERY `http://` that leaves the app
    // (D1 log 1647: the channel icons from 24horas.cc, http, never arrived). The
    // recommendations service (https) fetches for us and only returns if the server
    // says image/* (see servidor/recomendacoes/src/xtream.js). The cache key remains
    // `url` (the caller writes it): only the network path changes. Without NV_REC_URL
    // in the build, it goes direct as before. The url goes in the POST BODY: some
    // panels put user/password in the icon's path, and the worker itself logs the
    // incoming url (see xtream.js).
    if (NV_REC_URL[0] && !strncmp(url, "http://", 7))
      corpo = rede_postar_bin(NV_REC_URL "/v1/xtream", 8, url, n);
    else
#endif
    if (posterprov_e_provedor(url)) {
      // POSTER PROVIDER (posterprov.h): at most PP_SIMULT at the same time, and a 20 s
      // deadline, because a cold poster is RENDERED on the server (measured: ~3 s on the
      // public instance, up to 30 s at its limit). The gate is only around the download;
      // waiting for a slot does not spend the deadline.
      posterprov_portao_entrar();
      corpo = rede_baixar_bin(url, 20, n);
      posterprov_portao_sair();
    } else {
#if !defined(__EMSCRIPTEN__) && !defined(rede_baixar_bin)
      // (The tests replace rede_baixar_bin with a stand-in: no status there.)
      // With the STATUS in hand (rede_baixar_bin only returns NULL): it is what separates
      // the 404 for a title without art (24 h) from a network that failed (2 min).
      RedeMedida md;
      memset(&md, 0, sizeof md);
      corpo = rede_baixar_bin_medido_controle(url, 8, NULL, NULL, n, &md);
      if (corpo && (md.status < 200 || md.status >= 300)) {
        char seg[120];
        printf("[rede] HTTP %d em %s\n", md.status, rede_url_publica(url, seg, sizeof seg));
        free(corpo); corpo = NULL; *n = 0;
      }
      if (!corpo && (md.status == 404 || md.status == 410)) negPor(url, NV_NEG_404_S, 1);
      // Expired deadline (no response, almost the whole deadline): the host is dead
      // RIGHT NOW. 30 s, and no more: the item's backoff (2/10/60 s) still gets the
      // 60 s attempt if the network comes back.
      else if (!corpo && md.status == 0 && md.ms >= 6000) negPor(url, NV_NEG_FALHA_S, 0);
      // "SUCCESS" WITHOUT A BODY (2xx with 0 B): the server responded, but what came back
      // is not art: a body aborted or a connection cut that the transfer counts as ok.
      // With no backoff, the same URL came back on every item, forever.
      else if (!corpo && md.status >= 200 && md.status < 300) negPor(url, NV_NEG_FALHA_S, 0);
#else
      corpo = rede_baixar_bin(url, 8, n);
#endif
    }
    if (trace) {
      trace->netMs += SDL_GetTicks() - t;
      trace->netCalls++;
    } }
  rede_teto = tetoAnterior;
  // THIS BRANCH WAS SILENT. Measured in a home browse: 93 "decode falhou" with ZERO
  // "[rede] falha" in the log. All the failures went through here, with curl
  // reporting success and a body too short to be an image. Without this line there
  // was no way to tell "server refused" from "cache without write permission" from
  // "empty response". It does not repeat the case of HTTP >= 400, which rede.c now
  // names by itself.
  if (!corpo || *n <= 512) {
    // The printf WAS INSIDE `if (corpo)`, which silenced precisely the most common
    // case: rede_baixar_bin returning NULL. MEASURED on the Tizen target: 151 downloads
    // attempted, ZERO log lines and zero texture, with the comment just above claiming
    // this branch was no longer silent. Since nothing remembers the failure, every
    // frame asked for the same URLs again, forever.
    if (corpo) printf("[tex] corpo curto (%ld B): %s\n", *n, urlLog(url, urlLogBuf, sizeof urlLogBuf));
    else       printf("[tex] download falhou (sem corpo): %s\n", urlLog(url, urlLogBuf, sizeof urlLogBuf));
    fflush(stdout);
    // #205: body too short to be an image (0 B included) and a response that "succeeded":
    // FAILS WITH BACKOFF. Without this the URL was refetched on every item, forever.
    // On the Android path the body arrived whole and measured 0 B.
    if (corpo) negPor(url, NV_NEG_FALHA_S, 0);
    free(corpo);
    return NULL;
  }
  // IMAGE SIGNATURE. rede.c does not check the HTTP status, so a 404 with an error
  // page of more than 512 bytes was written as an "image" and stayed in the disk
  // cache FOREVER: the item would never have art again, even after the server came
  // back. Accepts JPEG (FF D8), PNG (89 50 4E 47), GIF and RIFF/WEBP.
  { const unsigned char *b0 = (const unsigned char *)corpo;
    int ok = (*n > 4) && (
       (b0[0] == 0xFF && b0[1] == 0xD8) ||
       (b0[0] == 0x89 && b0[1] == 0x50 && b0[2] == 0x4E && b0[3] == 0x47) ||
       (b0[0] == 'G'  && b0[1] == 'I'  && b0[2] == 'F') ||
       (b0[0] == 'R'  && b0[1] == 'I'  && b0[2] == 'F'  && b0[3] == 'F' &&
        *n > 12 && b0[8] == 'W' && b0[9] == 'E' && b0[10] == 'B' && b0[11] == 'P'));
    if (!ok) {
      printf("[tex] resposta nao e imagem (%ld B): %s\n", *n, urlLog(url, urlLogBuf, sizeof urlLogBuf));
      fflush(stdout);
      free(corpo);
      return NULL;
    } }
  // Byte signature: "did the hero download the same image as the card?"
  // (artereserva.h, arte_mesma_imagem). An FNV of the body, which is already in hand.
  arte_bytes_registrar(url, corpo, *n);
  return corpo;
}

static int resolverReserva(const char *url, char *saida, size_t tam,
                           TexFetchTrace *trace) {
  Uint32 t = SDL_GetTicks();
  int ok = arte_reserva_url(url, saida, tam);
  if (trace) trace->resolveMs += SDL_GetTicks() - t;
  return ok;
}

// Downloads the URL to the cache, if it is not there yet. Returns 1 if there is a
// usable file at the end. Runs on the decode thread, so blocking here costs no
// frame at all.
#ifdef __EMSCRIPTEN__
// Grava `corpo` em `dst` por temporario + rename. 1 se o arquivo ficou.
static int gravarLocal(const char *dst, const char *corpo, long n,
                       TexFetchTrace *trace) {
  char tmp[600];
  Uint32 persistEm = SDL_GetTicks();
  int ok = 0, erro = 0;
  long anterior = 0;
  struct stat st;
  size_t esc = 0;
  int fim = 0;
  FILE *f;
  snprintf(tmp, sizeof tmp, "%s.parcial", dst);
  if (stat(dst, &st) == 0) anterior = (long)st.st_size;
  errno = 0;
  f = fopen(tmp, "wb");
  if (f) {
    esc = fwrite(corpo, 1, (size_t)n, f);
    erro = errno;
    fim = fclose(f);
    if (fim != 0 && !erro) erro = errno;
    if (esc == (size_t)n && fim == 0) {
      if (rename(tmp, dst) == 0) ok = 1;
      else erro = errno;
    }
  } else erro = errno;
  if (!ok) {
    if (!erro) erro = EIO;
    printf("[tex] gravacao incompleta (%zu de %ld B, erro %d: %s): %.70s\n",
           esc, n, erro, strerror(erro), dst);
    fflush(stdout);
    remove(tmp);
  } else {
    cacheDiscoBytes += n - anterior;
    publicarCacheDisco();
    arqDiscoRegistrar(dst);
  }
  if (trace) trace->persistMs += SDL_GetTicks() - persistEm;
  return ok;
}

static int garantirLocal(const char *url, char *dst, size_t tam, int *foiRede,
                         TexFetchTrace *trace) {
  FILE *f;
  char *corpo;
  long n = 0;
  if (foiRede) *foiRede = 0;
  if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) {
    snprintf(dst, tam, "%s", url);
    return 1;
  }
  if (!dirCache[0]) return 0;
  nomeDeCache(url, dst, tam);
  Uint32 cacheEm = SDL_GetTicks();
  f = fopen(dst, "rb");
  if (f) { fseek(f, 0, SEEK_END); n = ftell(f); fclose(f);
    if (n > 512) {
      unsigned char sig[12] = {0};
      FILE *check = fopen(dst, "rb");
      size_t got = check ? fread(sig, 1, sizeof sig, check) : 0;
      if (check) fclose(check);
      { int valid = got >= 4 && (
          (sig[0] == 0xFF && sig[1] == 0xD8) ||
          (sig[0] == 0x89 && sig[1] == 0x50 && sig[2] == 0x4E && sig[3] == 0x47) ||
          (sig[0] == 'G' && sig[1] == 'I' && sig[2] == 'F') ||
          (sig[0] == 'R' && sig[1] == 'I' && sig[2] == 'F' && sig[3] == 'F' &&
           got >= 12 && sig[8] == 'W' && sig[9] == 'E' && sig[10] == 'B' && sig[11] == 'P'));
        if (valid) {
          marcarUso(dst);   // sem isto a poda vira o contrario de LRU; ver a nota
          arqDiscoRegistrar(dst);
          if (trace) trace->cacheMs += SDL_GetTicks() - cacheEm;
          return 1;
        }
      }
    } }
  if (trace) trace->cacheMs += SDL_GetTicks() - cacheEm;
  if (foiRede) *foiRede = 1;
  corpo = baixarImagem(url, &n, trace);
  // METAHUB DOWN IS NOT A GREY CARD: the same image exists on TMDB by the IMDb id.
  // Only after the original fails is it written under the original URL: for the rest
  // of the app it is as if metahub had answered.
  if (!corpo) {
    char alt[400];
    if (resolverReserva(url, alt, sizeof alt, trace)) corpo = baixarImagem(alt, &n, trace);
  }
  if (!corpo) return 0;
  if (!gravarLocal(dst, corpo, n, trace)) { free(corpo); return 0; }
  free(corpo);
  return 1;
}

#else
// DISK HIT WITHOUT A GLOBAL LOCK (22/09/2026). One fopen, 12 bytes of signature,
// and the size. Before, this took discoMtx, the same lock that another thread's
// download held during the write and the two folder scans. On the C9 a hit once
// waited 11719 ms (`phase=disk-cache cache_ms=11719`), and decode, which calls
// garantirLocal to translate the URL, inherited the wait as `ler 4479`. The prune
// does not delete the file of a PENDING item (discoProtegido), so the file found
// here stays there until decode reads it.
static int acertoDisco(const char *dst, TexFetchTrace *trace) {
  Uint32 cacheEm = SDL_GetTicks();
  unsigned char sig[12] = {0};
  size_t got = 0;
  long n = 0;
  int valido = 0;
  FILE *f = fopen(dst, "rb");
  if (f) {
    got = fread(sig, 1, sizeof sig, f);
    if (!fseek(f, 0, SEEK_END)) n = ftell(f);
    fclose(f);
    valido = n > 512 && got >= 4 && (
        (sig[0] == 0xFF && sig[1] == 0xD8) ||
        (sig[0] == 0x89 && sig[1] == 0x50 && sig[2] == 0x4E && sig[3] == 0x47) ||
        (sig[0] == 'G' && sig[1] == 'I' && sig[2] == 'F') ||
        (sig[0] == 'R' && sig[1] == 'I' && sig[2] == 'F' && sig[3] == 'F' &&
         got >= 12 && sig[8] == 'W' && sig[9] == 'E' && sig[10] == 'B' && sig[11] == 'P'));
    if (valido) {
      cachearte_nativo_hit();
      cachearte_nativo_indice_tocar(dst);
      /* Avoids a metadata write for each card/frame: the mtime is the LRU across
 * sessions, the index is this session's LRU. */
      { struct stat st;
        if (!stat(dst, &st) && time(NULL) - st.st_mtime >= 60) utime(dst, NULL); }
    } else {
      remove(dst);
      cachearte_nativo_indice_remover(dst);
      publicarDiscoNativo();
    }
  }
  if (!valido) cachearte_nativo_miss();
  if (trace) trace->cacheMs += SDL_GetTicks() - cacheEm;
  return valido;
}

static int garantirLocal(const char *url, char *dst, size_t tam, int *foiRede,
                         TexFetchTrace *trace) {
  char *corpo;
  long n = 0;
  int ok;
  if (foiRede) *foiRede = 0;
  if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) {
    snprintf(dst, tam, "%s", url);
    return 1;
  }
  if (!dirCache[0]) return 0;
  nomeDeCache(url, dst, tam);
  if (acertoDisco(dst, trace)) return 1;
  if (foiRede) *foiRede = 1;
  corpo = baixarImagem(url, &n, trace);
  // METAHUB DOWN IS NOT A GREY CARD: the same image exists on TMDB by the IMDb id.
  // Only after the original fails is it written under the original URL: for the rest
  // of the app it is as if metahub had answered.
  if (!corpo) {
    char alt[400];
    if (resolverReserva(url, alt, sizeof alt, trace)) corpo = baixarImagem(alt, &n, trace);
  }
  if (!corpo) return 0;
  // SYNCHRONOUS on purpose, and only here: this path is the GIF one (gif.c reads by
  // path, so the file has to exist when it returns) and the decode fallback. The hot
  // path on the LG is baixarParaItem, which hands over from memory.
  { Uint32 persistEm = SDL_GetTicks();
    ok = gravarArquivo(dst, ".parcial", (const unsigned char *)corpo, n);
    if (trace) trace->persistMs += SDL_GetTicks() - persistEm; }
  free(corpo);
  return ok;
}

#endif

// WHAT THE NETWORK THREAD HANDS TO DECODE. Art downloaded now: the bytes go into
// the item itself (Item.bruto), on both platforms. On the LG, art that was already
// in the disk cache: the file. GIF and local paths still go through the file.
// THE BYTES ONLY GO INTO THE ITEM IF IT IS STILL THE SAME REQUEST (23/09/2026,
// #116). The download runs without the lock for seconds; if in that meantime the
// slot is forgotten and reused by another path (a local icon, for example), writing
// the old bytes into it would make decode draw the WRONG image in place of the
// icon, and it would stay in the texture cache under the icon's name. Called with
// the mutex locked. `pedido` is the path that the thread took off the queue.
static int mesmoPedido(int idx, const char *pedido) {
  return itens[idx].estado == PENDENTE && pedido &&
         !strcmp(itens[idx].caminho, pedido);
}

// Under mtx: transfer ownership only to an idle consumer of the exact URL.
static int salvarPedidoMovido(const char *pedido, const char *url, int limite,
                              unsigned char *corpo, long n, int variante) {
  for (int i = 0; i < nMax; i++) {
    Item *it = &itens[i];
    if (!mesmoPedido(i, pedido) || it->naFilaDec || !it->filaRedeEm ||
        it->bruto || limiteDaVariante(it) != limite) continue;
    if (!enfileirarDecodeSemEspera(i)) return 0;
    it->bruto = corpo; it->nBruto = n;
    it->limiteTamanho = strcmp(url, pedido) ? limite : 0;
    it->varianteCache = variante;
    snprintf(it->urlCache, sizeof it->urlCache, "%s", url);
    return 1;
  }
  return 0;
}

static int baixarParaItem(int idx, const char *url, char *dst, size_t tam, int *foiRede,
                          TexFetchTrace *trace) {
  const char *pedido = url;   // the item's path; `url` can become the variant
  char certo[NV_TEX_URL_MAX];
  int limitePedido;
  SDL_LockMutex(mtx); limitePedido = limiteDaVariante(&itens[idx]); SDL_UnlockMutex(mtx);
#ifdef __EMSCRIPTEN__
  if (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8)) {
    long n = 0;
    unsigned char *corpo;
    char menor[600];
    int variante = NV_CACHE_ARTE_MEDIUM;
    // THE CARD DOES NOT NEED THE 1920 BACKGROUND (20/09/2026, #72). metahub serves
    // /background/small/ at 480x270 and 12 KB, against 1920x1080 and 600 KB for
    // /medium/. The header of artehero.c measured medium/big/large/original as equal,
    // but did not measure small. A landscape card draws 416 (768 on focus), and on
    // this TV each medium was 600 KB of network plus an HD JPEG to decode in software.
    // Only here, only on Tizen, and only when the request is for a card (limite <=
    // 640): the item keeps the medium URL as its key, and the promotion to hero
    // downloads the medium again, which is what it already did.
    { int limite = limitePedido;
      if (arte_tamanho_fundo_pequeno(limite, qualidadeImg == 2)) {
        variante = NV_CACHE_ARTE_SMALL;
        const char *m = strstr(url, "images.metahub.space/background/medium/");
        if (m) {
          snprintf(menor, sizeof menor, "%.*simages.metahub.space/background/small/%s",
                   (int)(m - url), url, m + strlen("images.metahub.space/background/medium/"));
          url = menor;
        }
      } }
    // THE REST OF THE LADDER (TMDB, metahub still): artetamanho.h.
    if (arte_tamanho_url(url, limitePedido, certo, sizeof certo)) url = certo;
    SDL_LockMutex(mtx);
    if (mesmoPedido(idx, pedido)) itens[idx].limiteTamanho = url != pedido ? limitePedido : 0;
    SDL_UnlockMutex(mtx);
    // ALREADY IN THE FOLDER (a GIF from an earlier time or from this session): the file
    // serves, with no network. See arqDiscoRegistrar.
    { char arq[600];
      nomeDeCache(url, arq, sizeof arq);
      if (dirCache[0] && arqDiscoTem(arq)) return garantirLocal(url, dst, tam, foiRede, trace); }
    /* The exact URL, including its query string, remains the key. `variante`
     * is a second dimension so a small response can never satisfy a hero. */
    corpo = NULL;
    if (cachearte_buscar(url, variante, &corpo, &n)) {
      if (foiRede) *foiRede = 0;
    } else {
      if (foiRede) *foiRede = 1;
      corpo = (unsigned char *)baixarImagem(url, &n, trace);
    }
    if (!corpo) {
      char alt[400];
      if (resolverReserva(url, alt, sizeof alt, trace)) corpo = (unsigned char *)baixarImagem(alt, &n, trace);
    }
    if (!corpo) return 0;
    if (n >= 6 && !memcmp(corpo, "GIF8", 4)) {
      // gif.c reads by path: this one keeps going to a file. WITH THE BYTES THAT ALREADY
      // CAME: up to 1.4.5 they were thrown away and garantirLocal downloaded the whole
      // GIF again (see arqDiscoRegistrar).
      int ok;
      if (!dirCache[0]) { free(corpo); return 0; }
      nomeDeCache(url, dst, tam);
      ok = gravarLocal(dst, (const char *)corpo, n, trace);
      free(corpo);
      return ok;
    }
    // ANIMATED WEBP (#141): besides the still texture as always (the Worker reads the
    // first frame), the file lets gif.c animate it. It reads by path, like the GIF
    // above. Only when this build animates WebP; otherwise nothing changes.
    if (gif_webp_suportado() && gif_webp_animado_bytes(corpo, (size_t)n) && dirCache[0]) {
      char arq[600];
      nomeDeCache(url, arq, sizeof arq);
      gravarLocal(arq, (const char *)corpo, n, trace);
    }
    /* JPEG/PNG/WebP bytes are already compressed. Persist the response as-is;
     * decoding remains the existing worker path and no raw RGBA is stored. */
    if (foiRede && *foiRede) cachearte_salvar(url, variante, corpo, n, 0);
    SDL_LockMutex(mtx);
    if (!mesmoPedido(idx, pedido)) {
      int salvo = salvarPedidoMovido(pedido, url, limitePedido, corpo, n, variante);
      SDL_UnlockMutex(mtx);
      if (!salvo) free(corpo);
      return -1;
    }
    free(itens[idx].bruto);
    itens[idx].bruto = corpo;
    itens[idx].nBruto = n;
    itens[idx].varianteCache = variante;
    snprintf(itens[idx].urlCache, sizeof itens[idx].urlCache, "%s", url);
    SDL_UnlockMutex(mtx);
    snprintf(dst, tam, "%s", url);
    return 1;
  }
#else
  // LG: THE ART DOES NOT WAIT FOR THE DISK (22/09/2026). New order:
  //   1. file in the cache -> decode reads the file (no global lock);
  //   2. bytes still in the write queue -> copy, no network;
  //   3. network -> the bytes go to Item.bruto and decode starts right away; the copy
  //      to disk goes into the background queue (enfileirarGravacao).
  // Before, step 3 wrote, ran two folder scans, and only then returned. On the C9,
  // `net_ms=962 persist_ms=8786` in the same fetch, and the hero gave up at 613 ms
  // with the image already in memory.
  // GIF stays synchronous through garantirLocal: gif.c reads by path.
  if (dirCache[0] && (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8))) {
    unsigned char *corpo = NULL;
    long n = 0;
    // THE DRAWING SIZE VARIANT (artetamanho.h), before the cache name: the file on disk
    // is the variant's, and the promotion to hero, with a larger ceiling, looks for
    // another name and downloads the larger one.
    { int usar = arte_tamanho_url(url, limitePedido, certo, sizeof certo);
      if (usar) url = certo;
      SDL_LockMutex(mtx);
      if (mesmoPedido(idx, pedido)) itens[idx].limiteTamanho = usar ? limitePedido : 0;
      SDL_UnlockMutex(mtx); }
    nomeDeCache(url, dst, tam);
    if (foiRede) *foiRede = 0;
    if (acertoDisco(dst, trace)) return 1;
    if (!gravacaoPendente(dst, &corpo, &n)) {
      if (foiRede) *foiRede = 1;
      corpo = (unsigned char *)baixarImagem(url, &n, trace);
      if (!corpo) {
        char alt[400];
        if (resolverReserva(url, alt, sizeof alt, trace))
          corpo = (unsigned char *)baixarImagem(alt, &n, trace);
      }
      if (!corpo) return 0;
      if (n >= 6 && !memcmp(corpo, "GIF8", 4)) {
        Uint32 persistEm = SDL_GetTicks();
        int ok = gravarArquivo(dst, ".parcial", corpo, n);
        if (trace) trace->persistMs += SDL_GetTicks() - persistEm;
        free(corpo);
        return ok;
      }
      { Uint32 persistEm = SDL_GetTicks();
        enfileirarGravacao(dst, corpo, n);
        if (trace) trace->persistMs += SDL_GetTicks() - persistEm; }
    }
    SDL_LockMutex(mtx);
    // Backpressure compressed responses too; at most the network workers keep
    // one bounded response each while waiting for the decode queue to drain.
    while (rodando && mesmoPedido(idx, pedido)) {
      long pending = n;
      for (int i = 0; i < nMax; i++) pending += itens[i].nBruto;
      // Casa (2026-12-18): one body larger than a quarter of a small budget alone never got below it, so the
      // worker spun here every 20 ms for good; with nothing else queued it goes on.
      if (pending <= orcamento / 4 || pending == n) break;
      SDL_CondWaitTimeout(condLivre, mtx, 20);
    }
    if (!rodando) { SDL_UnlockMutex(mtx); free(corpo); return 0; }
    if (!mesmoPedido(idx, pedido)) {
      int salvo = salvarPedidoMovido(pedido, url, limitePedido, corpo, n, NV_CACHE_ARTE_MEDIUM);
      SDL_UnlockMutex(mtx);
      if (!salvo) free(corpo);
      return -1;
    }
    free(itens[idx].bruto);
    itens[idx].bruto = corpo;
    itens[idx].nBruto = n;
    snprintf(itens[idx].urlCache, sizeof itens[idx].urlCache, "%s", url);
    SDL_UnlockMutex(mtx);
    return 1;
  }
#endif
  return garantirLocal(url, dst, tam, foiRede, trace);
}

// NETWORK THREAD: takes from the queue, makes sure the file is in the disk cache,
// and passes it on to decoding. It touches no pixels at all, so it can run at
// normal priority and in several threads: what it does is WAIT.
static int threadRede(void *arg) {
  int meu = (int)(intptr_t)arg;
  for (;;) {
    int idx;
    char caminho[NV_TEX_URL_MAX], local[600];
    Uint32 filaEm = 0, filaWait = 0;
    int urgente = 0;
    SDL_LockMutex(mtx);
    while (rodando && (filaIni == filaFim || meu >= fiosRedeAtivos)) SDL_CondWait(cond, mtx);
    if (!rodando) { SDL_UnlockMutex(mtx); return 0; }
    idx = tirarFila(fila, &filaIni, filaFim);
    if (itens[idx].naFilaDec || itens[idx].estado != PENDENTE || pedidoObsoleto(&itens[idx])) {
      if (!itens[idx].naFilaDec && itens[idx].estado == PENDENTE) desistir(idx);
      SDL_UnlockMutex(mtx);
      continue;
    }
    strncpy(caminho, itens[idx].caminho, sizeof caminho - 1);
    caminho[sizeof caminho - 1] = 0;
    filaEm = itens[idx].filaRedeEm;
    itens[idx].filaRedeEm = 0;
    urgente = itens[idx].urgente;
    SDL_UnlockMutex(mtx);

    if (filaEm) {
      filaWait = SDL_GetTicks() - filaEm;
      if (urgente == 2 || filaWait >= NV_TEX_TRACE_MS)
        printf("[tex-trace] fila-rede hash=%08lx wait=%u urgente=%d\n",
               hashCaminho(caminho), (unsigned)filaWait, urgente);
    }

    // A local path returns right away; only a URL goes out to the network.
    SDL_LockMutex(mtx);
    if (itens[idx].estado != PENDENTE || pedidoObsoleto(&itens[idx])) {
      if (itens[idx].estado == PENDENTE) desistir(idx);
      SDL_UnlockMutex(mtx);
      continue;
    }
    SDL_UnlockMutex(mtx);

    { Uint32 redeEm = SDL_GetTicks();
      int foiRede = 0;
      TexFetchTrace trace = {0, 0, 0, 0, 0};
      int baixou = baixarParaItem(idx, caminho, local, sizeof local, &foiRede, &trace);
      Uint32 redeMs = SDL_GetTicks() - redeEm;
      if (urgente == 2) logoOrigem(caminho, foiRede ? "rede" : "disco", redeMs);
      if (!baixou || urgente == 2 || redeMs >= NV_TEX_TRACE_MS)
        printf("[tex-trace] fetch hash=%08lx phase=%s total_ms=%u net_ms=%u resolve_ms=%u cache_ms=%u persist_ms=%u image_requests=%u ok=%d urgente=%d\n",
               hashCaminho(caminho), foiRede ? "http" : "disk-cache",
               (unsigned)redeMs, (unsigned)trace.netMs, (unsigned)trace.resolveMs,
               (unsigned)trace.cacheMs, (unsigned)trace.persistMs, trace.netCalls,
               baixou, urgente);
      // -1: the original slot changed; bytes were transferred or freed.
      // The replacement slot is never touched.
      if (baixou < 0) continue;
      if (!baixou) {
      // The download failed. Marks it as failed HERE so the backoff applies. Before, decode
      // was the one that marked it, and until then the item stayed PENDING, occupying a slot.
      SDL_LockMutex(mtx);
      if (itens[idx].estado != PENDENTE || pedidoObsoleto(&itens[idx])) {
        if (itens[idx].estado == PENDENTE) desistir(idx);
        SDL_UnlockMutex(mtx);
        continue;
      }
      // Promotion that did not download: the small texture is still valid. Marking it
      // FAILED here would remove from the screen an art that exists.
      if (itens[idx].tex) { desistir(idx); SDL_UnlockMutex(mtx); continue; }
      itens[idx].estado = FALHOU;
      itens[idx].urgente = 0;
      itens[idx].falhas++;
      itens[idx].tentarEm = SDL_GetTicks() +
          (itens[idx].falhas == 1 ? 2000 : (itens[idx].falhas == 2 ? 10000 : 60000));
      SDL_UnlockMutex(mtx);
      continue;
      }
    }
    // The MAGIC of what arrived (see Item.magica). From the bytes when they came into
    // memory; from the file when what arrived was a file (GIF, and on the LG the disk
    // hit). Read OUTSIDE the lock: it is one fopen.
    { unsigned char mag[4] = {0, 0, 0, 0};
      int temArq = 0;
      FILE *g;
      SDL_LockMutex(mtx);
      temArq = !(itens[idx].bruto && itens[idx].nBruto >= 4);
      SDL_UnlockMutex(mtx);
      if (temArq && (g = fopen(local, "rb")) != NULL) {
        temArq = fread(mag, 1, 4, g) == 4 ? 2 : 0;
        fclose(g);
      }
      SDL_LockMutex(mtx);
      if (itens[idx].estado == PENDENTE && !pedidoObsoleto(&itens[idx])) {
        if (itens[idx].bruto && itens[idx].nBruto >= 4) {
          memcpy(itens[idx].magica, itens[idx].bruto, 4); itens[idx].temMagica = 1;
        } else if (temArq == 2) {
          memcpy(itens[idx].magica, mag, 4); itens[idx].temMagica = 1;
        }
      }
      SDL_UnlockMutex(mtx); }
    SDL_LockMutex(mtx);
    if (itens[idx].estado != PENDENTE || pedidoObsoleto(&itens[idx])) {
      if (itens[idx].estado == PENDENTE) desistir(idx);
      SDL_UnlockMutex(mtx);
      continue;
    }
    paraDecode(idx);
    SDL_UnlockMutex(mtx);
  }
}

// AREA-AVERAGE REDUCTION. Each destination pixel is the average of ALL the source
// pixels that fall in its cell, weighted by alpha (a logo with a transparent border
// does not get a dark fringe).
//
// It exists because SDL_BlitScaled does NOT average neighbors, contrary to what the
// comment that was here said: SDL_UpperBlitScaled calls the path with
// SDL_ScaleModeNearest (SDL_surface.c, checked in 2.32.10), and the nearest
// neighbor DISCARDS whole columns and rows. A 1920 backdrop for the 1280 ceiling
// lost one column in every three and came out jagged; the GPU stretched it back
// with GL_LINEAR, and the result was jagged AND blurred: the "washed out, low
// quality" of #54. The same happens with the posters (342 or 500 for 212).
//
// The format conversion is done BY BAND of rows, not on the whole image: the
// full-size intermediate copy was what blew the 256 MiB heap of Tizen with
// 3840x2160 backdrops (33 MB each). Here the peak is the source plus a band of a
// few rows.
// REDUCTION UP TO 2x BY BILINEAR, in fixed point, directly on ABGR8888.
//
// MEASURED on the C9 on 19/09: the area average (below) took 1,212 ms to take
// 2560x1440 down to 1920x1080, 330 ns per source pixel, with 64-bit accumulators
// on a 32-bit ARM, and 100 to 190 ms for 960x540 -> 544. With the scaled decode
// (jpegrapido.c) almost every reduction became less than 2x, and in that range
// four samples per OUTPUT pixel give the same result to the eye and cost a
// fraction: 2 million output pixels at ~30 cycles instead of 3.7 million source
// pixels at 360. The area average remains the path for larger ratios (large PNG,
// webp), where bilinear would skip pixels and jag.
static SDL_Surface *reduzirBilinear(SDL_Surface *src, int lw, int lh) {
  SDL_Surface *conv = NULL, *dst;
  const unsigned char *sp; int spitch, sw = src->w, sh = src->h;
  unsigned fx, fy, ox, oy;
  if (src->format->format != SDL_PIXELFORMAT_ABGR8888) {
    conv = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ABGR8888, 0);
    if (!conv) return NULL;
    src = conv;
  }
  dst = nv_superficie(0, lw, lh, 32, SDL_PIXELFORMAT_ABGR8888);
  if (!dst) { if (conv) SDL_FreeSurface(conv); return NULL; }
  if (SDL_MUSTLOCK(src)) SDL_LockSurface(src);
  sp = src->pixels; spitch = src->pitch;
  // Step in 16.16. The sample falls at the CENTER of the output pixel mapped onto the
  // source (the -0.5 on both sides), as bilinear requires.
  fx = (unsigned)(((unsigned long long)sw << 16) / (unsigned)lw);
  fy = (unsigned)(((unsigned long long)sh << 16) / (unsigned)lh);
  for (oy = 0; oy < (unsigned)lh; oy++) {
    unsigned char *out = (unsigned char *)dst->pixels + (size_t)oy * (size_t)dst->pitch;
    long long syf = (long long)oy * fy + (fy >> 1) - 32768; if (syf < 0) syf = 0;
    unsigned sy = (unsigned)(syf >> 16), wy = (unsigned)(syf & 0xFFFF) >> 8;
    unsigned sy1 = sy + 1 < (unsigned)sh ? sy + 1 : sy;
    const unsigned char *r0 = sp + (size_t)sy * (size_t)spitch, *r1 = sp + (size_t)sy1 * (size_t)spitch;
    for (ox = 0; ox < (unsigned)lw; ox++) {
      long long sxf = (long long)ox * fx + (fx >> 1) - 32768; if (sxf < 0) sxf = 0;
      unsigned sx = (unsigned)(sxf >> 16), wx = (unsigned)(sxf & 0xFFFF) >> 8;
      unsigned sx1 = sx + 1 < (unsigned)sw ? sx + 1 : sx;
      const unsigned char *a = r0 + sx * 4, *b = r0 + sx1 * 4, *c = r1 + sx * 4, *d = r1 + sx1 * 4;
      unsigned w00 = (256 - wx) * (256 - wy), w10 = wx * (256 - wy), w01 = (256 - wx) * wy, w11 = wx * wy;
      unsigned k;
      for (k = 0; k < 4; k++)
        out[ox * 4 + k] = (unsigned char)((a[k] * w00 + b[k] * w10 + c[k] * w01 + d[k] * w11 + 32768) >> 16);
    }
  }
  if (SDL_MUSTLOCK(src)) SDL_UnlockSurface(src);
  if (conv) SDL_FreeSurface(conv);
  return dst;
}

SDL_Surface *tex_reduzir(SDL_Surface *src, int lw, int lh) {
  SDL_Surface *dst;
  int sw = src->w, sh = src->h;
  if (lw <= 0 || lh <= 0 || sw <= 0 || sh <= 0) return NULL;
  if (sw <= 2 * lw && sh <= 2 * lh && !SDL_ISPIXELFORMAT_INDEXED(src->format->format))
    return reduzirBilinear(src, lw, lh);
  if (SDL_ISPIXELFORMAT_INDEXED(src->format->format)) {
    // SDL_ConvertPixels does not carry the palette. Indexed image and small PNG (logo):
    // converting the whole thing here costs nothing.
    SDL_Surface *c = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ABGR8888, 0);
    if (!c) return NULL;
    dst = tex_reduzir(c, lw, lh);
    SDL_FreeSurface(c);
    return dst;
  }
  dst = nv_superficie(0, lw, lh, 32, SDL_PIXELFORMAT_ABGR8888);
  if (!dst) return NULL;
  // FRACTIONAL COVERAGE, in weights from 0 to 256. With ratio 1.5 (1920 -> 1280), a
  // whole cell of pixels would give 1 source pixel in a quarter of the cells, and
  // those would come out with no averaging at all. The source pixel that the cell
  // cuts in half enters with half the weight, and then every destination pixel is a
  // true average.
  //
  // Horizontal step in 32 bits per source row (255*255*256 per pixel, times the cell
  // width: fits up to cells of about 65 pixels). Vertical step in 64 bits, because it
  // sums rows that are already summed, times another weight.
  int faixaH = sh / lh + 3;
  size_t faixaPitch = (size_t)sw * 4;
  unsigned char *faixa = (unsigned char *)malloc(faixaPitch * (size_t)faixaH);
  unsigned *lin = (unsigned *)malloc(sizeof(unsigned) * (size_t)lw * 5);
  unsigned long long *acc =
      (unsigned long long *)malloc(sizeof(unsigned long long) * (size_t)lw * 5);
  // Per destination column: x0, x1 (exclusive), weight of the first, weight of the last.
  int *cx = (int *)malloc(sizeof(int) * (size_t)lw * 4);
  if (!faixa || !lin || !acc || !cx) {
    free(faixa); free(lin); free(acc); free(cx);
    SDL_FreeSurface(dst);
    return NULL;
  }
  int ox, oy;
  for (ox = 0; ox < lw; ox++) {
    double ini = (double)ox * sw / lw, fim = (double)(ox + 1) * sw / lw;
    int x0 = (int)ini, x1 = (int)(fim + 0.999999);
    if (x1 <= x0) x1 = x0 + 1;
    if (x1 > sw) x1 = sw;
    double p0 = ((x0 + 1 < fim ? x0 + 1 : fim) - ini);
    double p1 = (fim - (x1 - 1 > ini ? x1 - 1 : ini));
    if (x1 - x0 == 1) p0 = p1 = fim - ini;
    cx[ox * 4] = x0; cx[ox * 4 + 1] = x1;
    cx[ox * 4 + 2] = (int)(p0 * 256.0 + 0.5);
    cx[ox * 4 + 3] = (int)(p1 * 256.0 + 0.5);
  }
  int precisaLock = SDL_MUSTLOCK(src);
  if (precisaLock) SDL_LockSurface(src);
  for (oy = 0; oy < lh; oy++) {
    double ini = (double)oy * sh / lh, fim = (double)(oy + 1) * sh / lh;
    int y0 = (int)ini, y1 = (int)(fim + 0.999999);
    if (y1 <= y0) y1 = y0 + 1;
    if (y1 > sh) y1 = sh;
    int n = y1 - y0, yy;
    if (n > faixaH) n = faixaH;
    SDL_ConvertPixels(sw, n, src->format->format,
                      (const unsigned char *)src->pixels + (size_t)y0 * src->pitch,
                      src->pitch, SDL_PIXELFORMAT_ABGR8888, faixa, (int)faixaPitch);
    memset(acc, 0, sizeof(unsigned long long) * (size_t)lw * 5);
    for (yy = 0; yy < n; yy++) {
      const unsigned char *ln = faixa + (size_t)yy * faixaPitch;
      int y = y0 + yy;
      double py = (y + 1 < fim ? y + 1 : fim) - (y > ini ? y : ini);
      unsigned wy = (unsigned)(py * 256.0 + 0.5);
      if (!wy) continue;
      for (ox = 0; ox < lw; ox++) {
        unsigned *a = lin + ox * 5;
        int x, x0 = cx[ox * 4], x1 = cx[ox * 4 + 1];
        a[0] = a[1] = a[2] = a[3] = a[4] = 0;
        for (x = x0; x < x1; x++) {
          const unsigned char *q = ln + (size_t)x * 4;   // ABGR8888: R,G,B,A
          unsigned w = x == x0 ? (unsigned)cx[ox * 4 + 2]
                     : x == x1 - 1 ? (unsigned)cx[ox * 4 + 3] : 256u;
          unsigned al = q[3] * w;
          a[0] += q[0] * al; a[1] += q[1] * al; a[2] += q[2] * al;
          a[3] += al; a[4] += w;
        }
      }
      for (ox = 0; ox < lw * 5; ox++) acc[ox] += (unsigned long long)lin[ox] * wy;
    }
    unsigned char *out = (unsigned char *)dst->pixels + (size_t)oy * dst->pitch;
    for (ox = 0; ox < lw; ox++) {
      const unsigned long long *a = acc + ox * 5;
      unsigned char *q = out + (size_t)ox * 4;
      if (a[3] > 0) {
        q[0] = (unsigned char)((a[0] + a[3] / 2) / a[3]);
        q[1] = (unsigned char)((a[1] + a[3] / 2) / a[3]);
        q[2] = (unsigned char)((a[2] + a[3] / 2) / a[3]);
        q[3] = (unsigned char)((a[3] + a[4] / 2) / a[4]);
      } else {
        q[0] = q[1] = q[2] = q[3] = 0;
      }
    }
  }
  if (precisaLock) SDL_UnlockSurface(src);
  free(faixa); free(lin); free(acc); free(cx);
  return dst;
}

// CPU PYRAMID (#201, 06/10/2026). Report: TCL 55P6K, Android 12 (I think Mali-G57,
// not confirmed): the cast photo, studio logo, the IMDb logo and the stacked
// collection posters come out with garbage blocks; a large poster, drawn close to
// its decoded size, comes out perfect. What breaks is only what is drawn SMALLER
// than the texture, that is, what samples a level > 0 of the pyramid made by
// glGenerateMipmap. The Mac, the C9 (Mali-G71) and the owner's TCL (Mali-G52) show
// nothing. The suspicion (NOT proven) is that the driver generates garbage in
// glGenerateMipmap for an NPOT texture. The upload of level 0 was checked and has
// no apparent defect (RGBA/RGBA, pitch = w*4, alignment irrelevant at 4 bytes per
// pixel, a single context, main thread).
//
// Instead of relying on the driver, the decode thread builds the whole pyramid with
// tex_reduzir (2x per level, down to 1x1, at the size GL expects:
// max(1, floor(n/2))), and the upload sends each level with glTexImage2D. The levels
// are chained in `userdata` of the base surface: SDL does not use that field and
// does not free it, so EVERY surface release of the item goes through liberarSup.
//
// Default: CPU on Android (NV_ANDROID), GPU everywhere else (LG/Tizen/Mac as
// always). NUVIO_TEX_MIP=cpu|gpu switches it on any target, for diagnosis.
static int mipCpu = -1;

static int mipCpuAtivo(void) {
  if (mipCpu < 0) {
    const char *e = getenv("NUVIO_TEX_MIP");
    if (e && !strcmp(e, "cpu")) mipCpu = 1;
    else if (e && !strcmp(e, "gpu")) mipCpu = 0;
    else {
#ifdef NV_ANDROID
      mipCpu = 1;
#else
      mipCpu = 0;
#endif
      // Utgard (.tpk, #286, UA40N5300): glGenerateMipmap cost ~64 ms per poster on the
      // main thread (gl_ms 55-73 for 0 to 900 KB, against 20 ms for a 3.6 MB hero without
      // a mip), one whole GPU frame per upload. The pyramid now comes out on the decode
      // thread and goes up only as glTexImage2D.
      if (ptv_gpu_utgard_atual()) {
        mipCpu = 1;
        printf("[tex] mip=cpu (Utgard)\n"); fflush(stdout);
      }
    }
  }
  return mipCpu;
}

static void liberarSup(SDL_Surface *s) {
  while (s) {
    SDL_Surface *prox = (SDL_Surface *)s->userdata;
    s->userdata = NULL;
    SDL_FreeSurface(s);
    s = prox;
  }
}

// Builds levels 1..n under `base` (ABGR8888). Returns how many levels it created;
// 0 if none was needed (1x1) or if memory ran out, in which case nothing is left
// hanging and the upload falls back to the usual glGenerateMipmap.
int tex_piramide_cpu(SDL_Surface *base) {
  SDL_Surface *ant = base;
  int n = 0;
  if (!base || base->userdata || base->format->format != SDL_PIXELFORMAT_ABGR8888)
    return 0;
  while (ant->w > 1 || ant->h > 1) {
    int lw = ant->w > 1 ? ant->w / 2 : 1, lh = ant->h > 1 ? ant->h / 2 : 1;
    SDL_Surface *nv = tex_reduzir(ant, lw, lh);
    if (!nv || nv->w != lw || nv->h != lh || nv->pitch != lw * 4) {
      if (nv) SDL_FreeSurface(nv);
      liberarSup((SDL_Surface *)base->userdata);
      base->userdata = NULL;
      return 0;
    }
    ant->userdata = nv;
    ant = nv;
    n++;
  }
  return n;
}

void tex_piramide_liberar(SDL_Surface *base) { liberarSup(base); }

// Uploads levels 1..n chained to `base` into the bound texture. Returns how many
// bytes it uploaded (for tex_upl_bytes).
static long subirNiveis(SDL_Surface *base) {
  long bytes = 0;
  int nivel = 1;
  SDL_Surface *s;
  for (s = (SDL_Surface *)base->userdata; s; s = (SDL_Surface *)s->userdata, nivel++) {
    glTexImage2D(GL_TEXTURE_2D, nivel, GL_RGBA, s->w, s->h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, s->pixels);
    bytes += (long)s->w * s->h * 4;
  }
  return bytes;
}

#ifndef __EMSCRIPTEN__
// Some webOS SDL_image builds do not include GIF. The photo uses the C decoder that
// is already embedded: one frame, limited, with no animation started and no extra
// thread.
static SDL_Surface *gifFotoMem(const unsigned char *b, size_t n, int limite,
                              int *ow, int *oh) {
  int w, h, y;
  unsigned char *px = gif_primeiro_rgba(b, n, limite, &w, &h, ow, oh);
  SDL_Surface *s;
  if (!px) return NULL;
  s = nv_superficie(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
  if (s)
    for (y = 0; y < h; y++)
      memcpy((char *)s->pixels + y * s->pitch, px + (size_t)y * w * 4, (size_t)w * 4);
  free(px);
  return s;
}

static SDL_Surface *gifFotoArquivo(const char *caminho, int limite, int *ow, int *oh) {
  unsigned char magic[4], *b;
  long n;
  SDL_Surface *s = NULL;
  FILE *f = fopen(caminho, "rb");
  if (!f) return NULL;
  if (fread(magic, 1, sizeof magic, f) != sizeof magic || memcmp(magic, "GIF8", 4) ||
      fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 14 || n > 32L * 1024 * 1024 ||
      fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
  b = malloc((size_t)n);
  if (b && fread(b, 1, (size_t)n, f) == (size_t)n)
    s = gifFotoMem(b, (size_t)n, limite, ow, oh);
  free(b);
  fclose(f);
  return s;
}
#endif

// Casa (2026-12-14): BLACK BARS BAKED INTO A 16:9 STILL ARE CUT OFF HERE (owner: the Minerva card "looks smaller"
// than its neighbours in Continue watching). Some episode stills are a cinema frame saved inside a 16:9 image; the
// card then shows two black bands and the art reads as a different format. With the bands gone the texture simply
// is wider, and every screen that draws it (card, episode list, hero) fills its frame through the normal cover
// crop. Only when it is unmistakable: a 16:9 image, a band of near-black rows at the top AND at the bottom, of the
// same height, each between 3% and 20% of the image. A dark scene has no reason to be symmetric to the row.
static int linhaPreta(const SDL_Surface *s, int y) {
  const Uint8 *p = (const Uint8 *)s->pixels + (size_t)y * (size_t)s->pitch;
  int passo = s->w / 96 > 0 ? s->w / 96 : 1, x;
  for (x = 0; x < s->w; x += passo) {
    const Uint8 *q = p + (size_t)x * 4u;
    if (q[0] > 22 || q[1] > 22 || q[2] > 22 || q[3] < 250) return 0;   // a transparent margin (logo) is not a bar
  }
  return 1;
}
// Casa (2026-12-18): a TITLE LOGO WITH A TRANSPARENT CANVAS. Some logo sources (fanart.tv style clearlogos) put
// the lettering in the middle of a fixed 800x310 transparent canvas; every place sizes a logo by its aspect, so
// The Diplomat came out 7 px tall in Opera's compact hero after a cold start (that logo), and 47 px after the
// details had swapped in the tight TMDB one. Cropping the margin at decode makes every logo measure its lettering.
// Two transparent pixels are kept on each side, so the border stays transparent for tex_cor_fundo (-2) and for
// linear filtering. Untouched when the lettering already fills ~all of it or nothing is opaque.
static SDL_Surface *apararMargemLogo(SDL_Surface *s) {
  int x0, y0, x1 = -1, y1 = -1, x, y, nw, nh;
  SDL_Surface *n;
  if (!s || !s->format || s->format->format != SDL_PIXELFORMAT_ABGR8888 || !s->pixels || s->w < 8 || s->h < 8) return s;
  x0 = s->w; y0 = s->h;
  for (y = 0; y < s->h; y++) {
    const Uint8 *p = (const Uint8 *)s->pixels + (size_t)y * (size_t)s->pitch;
    for (x = 0; x < s->w; x++)
      if (p[(size_t)x * 4u + 3u] > 8) {
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        y1 = y;
      }
  }
  if (x1 < 0) return s;
  x0 = x0 > 2 ? x0 - 2 : 0; y0 = y0 > 2 ? y0 - 2 : 0;
  x1 = x1 + 2 < s->w ? x1 + 2 : s->w - 1; y1 = y1 + 2 < s->h ? y1 + 2 : s->h - 1;
  nw = x1 - x0 + 1; nh = y1 - y0 + 1;
  if (nw * 100 >= s->w * 97 && nh * 100 >= s->h * 97) return s;
  n = SDL_CreateRGBSurfaceWithFormat(0, nw, nh, 32, SDL_PIXELFORMAT_ABGR8888);
  if (!n) return s;
  for (y = 0; y < nh; y++)
    memcpy((Uint8 *)n->pixels + (size_t)y * (size_t)n->pitch,
           (const Uint8 *)s->pixels + (size_t)(y + y0) * (size_t)s->pitch + (size_t)x0 * 4u, (size_t)nw * 4u);
  SDL_FreeSurface(s);
  return n;
}
static SDL_Surface *apararTarjas(SDL_Surface *s) {
  int topo = 0, base = 0, teto, folga, y, nh;
  SDL_Surface *n;
  if (!s || !s->format || s->format->format != SDL_PIXELFORMAT_ABGR8888 || !s->pixels) return s;
  if (s->w < 160 || s->h < 90 || s->w * 100 < s->h * 165 || s->w * 100 > s->h * 190) return s;
  teto = s->h / 5;
  while (topo <= teto && linhaPreta(s, topo)) topo++;
  while (base <= teto && linhaPreta(s, s->h - 1 - base)) base++;
  folga = s->h * 3 / 200 > 2 ? s->h * 3 / 200 : 2;
  if (topo > teto || base > teto || topo * 100 < s->h * 3 || base * 100 < s->h * 3 || abs(topo - base) > folga) return s;
  topo++; base++;                 // the soft edge of each band
  nh = s->h - topo - base;
  n = SDL_CreateRGBSurfaceWithFormat(0, s->w, nh, 32, SDL_PIXELFORMAT_ABGR8888);
  if (!n) return s;
  for (y = 0; y < nh; y++)
    memcpy((Uint8 *)n->pixels + (size_t)y * (size_t)n->pitch,
           (const Uint8 *)s->pixels + (size_t)(y + topo) * (size_t)s->pitch, (size_t)s->w * 4u);
  SDL_FreeSurface(s);
  return n;
}

/* Android fallbacks allocate the full source before resizing. Only allow
 * sources within the codec's pixel ceiling; unknown bounds fail closed.
 * Both paths run under threadDecode's existing 48 MiB reservation. */
static int fallbackCabe(int w, int h) {
#ifdef NV_ANDROID
  return w > 0 && h > 0 && (uint64_t)w * (uint64_t)h <= 2u * 1024 * 1024;
#else
  (void)w; (void)h;
  return 1;
#endif
}

static SDL_Surface *decodeArteMem(const unsigned char *b, size_t n, int limite,
                                  int *ow, int *oh) {
  SDL_Surface *s = jpeg_rapido_carregar_mem(b, n, limite, ow, oh);
#ifndef __EMSCRIPTEN__
  if (!s && fallbackCabe(*ow, *oh)) {
    s = webp_carregar_larg_mem(b, n, limite, ow, oh);
    if (!s) {
      SDL_RWops *rw = n <= (size_t)SDL_MAX_SINT32 ? SDL_RWFromConstMem(b, (int)n) : NULL;
      s = rw ? IMG_Load_RW(rw, 1) : NULL;
      if (s) { *ow = s->w; *oh = s->h; }
    }
    if (!s) s = gifFotoMem(b, n, limite, ow, oh);
  }
#endif
  return s;
}

static SDL_Surface *decodeArteArquivo(const char *caminho, int limite,
                                      int *ow, int *oh) {
  SDL_Surface *s = jpeg_rapido_carregar(caminho, limite, ow, oh);
  if (!s && fallbackCabe(*ow, *oh)) {
    s = webp_carregar_larg(caminho, limite, ow, oh);
    if (!s) {
      s = IMG_Load(caminho);
      if (s) { *ow = s->w; *oh = s->h; }
    }
#ifndef __EMSCRIPTEN__
    if (!s) s = gifFotoArquivo(caminho, limite, ow, oh);
#endif
  }
  return s;
}

static int threadDecode(void *arg) {
  (void)arg;
  // LOW PRIORITY, and this is not a detail.
  //
  // Measured: during browsing the worst frame stuck at 42 ms, and the jank hit
  // EXACTLY when `pend>0`, that is, with this thread working. It decodes JPEG and
  // reduces the image with SDL_BlitScaled, all on the CPU, and on this TV there are
  // four weak cores: at equal priority, it steals the frame from the drawing. Art
  // that appears a moment later nobody notices; the stutter, yes.
  // NORMAL and not LOW since 19/09, MEASURED EXPERIMENT: with LOW (nice 19) the thread
  // got ~1.5% of the CFS weight against the drawing thread and the network ones, and a
  // 1920 JPEG took 250 ms to read on a CPU that decodes it in ~80. The jank that
  // justified LOW came from the WHOLE decode + area average. With the scaled decode
  // and bilinear, the work per art dropped 5x, and the TV has four cores. If the
  // worst frame climbs back to 40 ms with pend>0, LOW comes back.
  SDL_SetThreadPriority(SDL_THREAD_PRIORITY_NORMAL);
  for (;;) {
    SDL_LockMutex(mtx);
    while (rodando && (decIni == decFim || !decodeCabe()))
      SDL_CondWaitTimeout(condDec, mtx, 20);
    if (!rodando) { SDL_UnlockMutex(mtx); return 0; }
    int idx = tirarFila(filaDec, &decIni, decFim);
    // The marker also covers the decode in progress. Clearing it here would open a
    // window in which the drawing sees PENDING and queues the same item again, while
    // this thread is still reading/reducing the pixels.
    SDL_CondSignal(condLivre);   // a slot opened: releases a waiting network thread
    if (itens[idx].estado != PENDENTE || pedidoObsoleto(&itens[idx])) {
      if (itens[idx].estado == PENDENTE) desistir(idx);
      itens[idx].naFilaDec = 0;
      SDL_UnlockMutex(mtx);
      continue;
    }
    long reserva = (long)cachePerfil().reservaDecodeMb * 1048576;
    decodeReservado += reserva;
    char caminho[NV_TEX_URL_MAX];
    int limite, card;
    Uint32 filaEm = 0, filaWait = 0;
    int localDireto = 0;
    strncpy(caminho, itens[idx].caminho, sizeof caminho - 1);
    caminho[sizeof caminho - 1] = 0;
    char urlOrig[NV_TEX_URL_MAX];
    strncpy(urlOrig, caminho, sizeof urlOrig - 1);
    urlOrig[sizeof urlOrig - 1] = 0;
    // Copied UNDER THE MUTEX: the item may be promoted to hero while this thread decodes,
    // and reading the field afterward would be an unlocked read.
    limite = itens[idx].limite > 0 ? itens[idx].limite : NV_TEX_LARG_MAX;
    card = itens[idx].card;
    // Vivid color (corviva.h) only for FULL-SCREEN art: it is what the highlight, the
    // detail and the player ask for (tex_obter_hero), and only it decides the color. A
    // row poster would pass through here by the hundreds and push the art that matters
    // out of the 256-entry ring.
    int heroiPedido = ehHero(&itens[idx]);
    int logoPedido = itens[idx].urgente == 2;
    const int logoAparar = itens[idx].logo;   // Casa (2026-12-18): see apararMargemLogo
    filaEm = itens[idx].filaDecEm;
    itens[idx].filaDecEm = 0;
    localDireto = itens[idx].localDireto;
    int limTam = localDireto ? 0 : itens[idx].limiteTamanho;
    // THE BYTES LEAVE THE ITEM HERE, under the mutex, and become this thread's.
    unsigned char *bruto = itens[idx].bruto;
    long nBruto = itens[idx].nBruto;
    int daMemoria = bruto != NULL;
#ifdef __EMSCRIPTEN__
    int varianteCache = itens[idx].varianteCache;
#endif
    char urlCache[NV_TEX_URL_MAX];
    snprintf(urlCache, sizeof urlCache, "%s", itens[idx].urlCache);
    itens[idx].bruto = NULL; itens[idx].nBruto = 0;
    itens[idx].urlCache[0] = 0;
    SDL_UnlockMutex(mtx);
    if (filaEm) {
      filaWait = SDL_GetTicks() - filaEm;
      if (logoPedido || filaWait >= NV_TEX_TRACE_MS)
        printf("[tex-trace] fila-decode hash=%08lx wait=%u kind=%s limite=%d\n",
               hashCaminho(urlOrig), (unsigned)filaWait,
               localDireto ? "local" : "remote", limite);
    }
#ifdef NV_TEX_TEST_AFTER_POP
    NV_TEX_TEST_AFTER_POP();
#endif

    Uint32 t0 = SDL_GetTicks(), tLoad;
    unsigned char magDec[4] = {0, 0, 0, 0};
    int temMagDec = 0;
    int srcW = 0, srcH = 0;
    SDL_Surface *bruta = NULL;
    SDL_Surface *conv = NULL;
    if (bruto) {
      bruta = decodeArteMem(bruto, (size_t)nBruto, limite, &srcW, &srcH);
      free(bruto);
    } else
    {
    // The DOWNLOAD ALREADY HAPPENED on the network thread. Here garantirLocal only
    // translates the URL into the cache path, without touching the network.
    // With a variant (limiteTamanho), the file on disk is that variant's.
    { char local[600], certo[NV_TEX_URL_MAX];
      const char *fonte = caminho;
      if (limTam > 0 && arte_tamanho_url(caminho, limTam, certo, sizeof certo)) fonte = certo;
      if (garantirLocal(fonte, local, sizeof local, NULL, NULL))
        snprintf(caminho, sizeof caminho, "%s", local);
    }
    // The file's MAGIC (Item.magica): whoever came straight from disk (discoDireto) did
    // not go through the network thread, which is what read it.
#ifndef __EMSCRIPTEN__
    { FILE *g = fopen(caminho, "rb");
      if (g) { temMagDec = fread(magDec, 1, 4, g) == 4; fclose(g); } }
#endif
    // JPEG COMES OUT OF THE DECODER ALREADY REDUCED (jpegrapido.h): 1/2, 1/4 or 1/8
    // inside the DCT, which covers the request. srcW/srcH keep the size of the FILE,
    // which is what `fonteW` stores to decide promotion, and not that of the output.
    // Fallbacks preserve the Android allocation ceiling.
    bruta = decodeArteArquivo(caminho, limite, &srcW, &srcH);
    }
    tLoad = SDL_GetTicks();
    if (bruta && !srcW) { srcW = bruta->w; srcH = bruta->h; }
    if (bruta) {
      // REDUCE DIRECTLY FROM THE RAW BYTES when they are larger than the ceiling, instead
      // of converting to full size and only reducing afterward.
      //
      // WHY THIS MATTERS, measured on the Samsung TV: the old path kept `bruta` and `conv`
      // ALIVE AT THE SAME TIME, both at full size. A 3840x2160 backdrop in ABGR8888 costs
      // 33 MB, so the peak was 66 MB per image, and with NV_TEX_FIOS equal to 2, 132 MB of
      // peak in decoding alone, over ~60 MB of steady use. On a FIXED 256 MiB heap (the TV
      // accepts reserving, but refuses to grow later) that ended in "Cannot enlarge memory
      // arrays to size 295014400 bytes (OOM)" with the home already drawn and 38 fps.
      //
      // tex_reduzir CONVERTS THE FORMAT BAND BY BAND while it reduces, so the full-size
      // intermediate copy never needs to exist: the destination is born already 640 wide
      // and in the final format. The peak drops from 2x to 1x the size of the source.
      if (bruta->w > limite) {
        int lw = limite;
        int lh = bruta->h * lw / bruta->w;
        // Media de area, nao SDL_BlitScaled: ver tex_reduzir.
        conv = tex_reduzir(bruta, lw, lh > 0 ? lh : 1);
      }
      // Source already small, or the reduced surface cannot be created: the old path still
      // applies.
      // The Emscripten PNG/WebP bridge already builds the surface in the final ABGR8888
      // format. Do not convert it again: besides being an unnecessary copy,
      // SDL_ConvertSurfaceFormat is a sensitive alpha boundary in the old SDL builds of
      // the Tizen target. The upload below reads exactly those four bytes (R,G,B,A), and
      // the mask comes from the surface's own format. For any decoder that delivers
      // another format, we keep the normal conversion.
      if (!conv && bruta && bruta->format &&
          bruta->format->format == SDL_PIXELFORMAT_ABGR8888) {
        conv = bruta;
        bruta = NULL;
      }
      if (!conv && bruta) conv = SDL_ConvertSurfaceFormat(bruta, SDL_PIXELFORMAT_ABGR8888, 0);
      if (bruta) SDL_FreeSurface(bruta);
      conv = apararTarjas(conv);   // Casa (2026-12-14): see apararTarjas
      if (logoAparar) conv = apararMargemLogo(conv);   // Casa (2026-12-18)
    }
#ifdef __EMSCRIPTEN__
    // THE DISK CACHE FILE DIES HERE, on the Tizen target and only there.
    //
    // MEASURED ON THE TV: 99 MB of cache-disco from just opening lists. It is RAM (the
    // Emscripten "disk" is MEMFS), nothing was ever deleted, and that usage showed up in
    // no counter: [mem] measures the malloc heap and the texture total measures the GPU.
    // Added to the FIXED 256 MiB heap, it is what makes the app stutter and freeze after
    // some browsing.
    //
    // The disk cache exists so that the same art is not downgraded when the texture is
    // evicted. Here it does NOT NEED TO EXIST: the download passes through the browser's
    // own HTTP stack, which already keeps a cache on REAL DISK, with its own quota and
    // its own eviction, outside our budget. Keeping the file in MEMFS was duplicating
    // the Chromium cache inside our RAM.
    //
    // The file remains the meeting point between the network thread and the decode
    // thread; it just stops surviving it. Art requested again after eviction is
    // downloaded again, and that return is cheap because the browser serves it from its
    // cache.
    //
    // Emscripten only: on the LG the cache is real disk, and deleting there would trade
    // a local read for a network one.
    // DELETE ONLY WHEN IT GOES PAST THE CEILING, and not always.
    //
    // The previous version deleted the file after EVERY decode, and that was a
    // REGRESSION: the disk cache exists precisely so the art is not downgraded when the
    // texture is evicted, and without it every eviction became a new download. With the
    // 2 s/10 s/60 s backoff on failure, the art vanished for a long time: the owner saw
    // the home loading "very nice and fast" in v10 and broken afterward. Trading 200 MB
    // of RAM for art that does not appear is not a good trade.
    //
    // The real defect was never storing: it was storing WITHOUT A CEILING. Now it keeps
    // up to NV_CACHE_DISCO_MAX and, past that, prunes the OLDEST until it fits again.
    // The just-downloaded one, which is the one on screen, is exactly what stays. The
    // previous policy discarded it; see the note in podarCacheDisco.
    if (conv && cacheDiscoBytes > NV_CACHE_DISCO_MAX) podarCacheDisco();
#endif
    // WIDTH CEILING. Before, the art came from the package already reduced; now it comes
    // from the network at whatever size the server has, and a 1920 backdrop costs 8 MB
    // DECODED. Half a dozen of them blow the budget, and the cache starts evicting and
    // downgrading in circles, which shows up as FPS drops and 100 ms frames. Reducing
    // here applies to any source, present or future.
    if (conv && conv->w > limite) {
      int lw = limite;
      int lh = conv->h * lw / conv->w;
      SDL_Surface *menor = tex_reduzir(conv, lw, lh > 0 ? lh : 1);
      if (menor) {
        SDL_FreeSurface(conv);
        conv = menor;
      }
    }

    // WHERE THE SHARPNESS COMES FROM, for when someone complains that the art is blurry.
    //
    // Three numbers and one URL per decode: the source the server sent, the ceiling the
    // request imposed, and the size that became the texture. Without them, "the art is
    // pixelated" has three possible explanations (small URL, low ceiling, or a promotion
    // that did not happen) and no measurement to tell them apart. It sits behind an
    // environment variable because there are hundreds of lines per session.
    // SLOW DECODE ALWAYS SHOWS, with no environment variable. 250 ms on a low-priority
    // thread is already art the person is waiting for. It is the only number that
    // separates "the internet is slow" from "this image has too many pixels for this
    // core". Without it, the answer to "why is the art slow" is opinion.
    { Uint32 dt = SDL_GetTicks() - t0;
      if (conv && (logoPedido || dt >= 250)) {
        // In two parts: reading the file (IMG_Load) and reducing it (tex_reduzir + the
        // conversion). It is what separates "libjpeg is slow" from "area averaging is slow",
        // two answers with opposite fixes.
        { char lb[160];
          printf("[tex] decode %s: %u ms (ler %u, reduzir %u) para %dx%d (saiu %dx%d) %s\n",
                 dt >= 250 ? "lento" : "logo", (unsigned)dt, (unsigned)(tLoad - t0), (unsigned)(SDL_GetTicks() - tLoad),
                 srcW, srcH, conv->w, conv->h, urlLog(urlOrig, lb, sizeof lb)); }
        if (limTam > 0) printf("[tex] (variante do tamanho, teto %d)\n", limTam);
        printf("[tex-trace] decode hash=%08lx kind=%s queue=%u total=%u load=%u reduce=%u src=%dx%d out=%dx%d\n",
               hashCaminho(urlOrig), localDireto ? "local" : "remote",
               (unsigned)filaWait, (unsigned)dt, (unsigned)(tLoad - t0),
               (unsigned)(SDL_GetTicks() - tLoad), srcW, srcH, conv->w, conv->h);
        fflush(stdout);
      } }
    if (getenv("NUVIO_TEX_LOG") && conv)
      { char lb[160];
        printf("[tex-nitidez] fonte=%dx%d teto=%d final=%dx%d %s\n",
               srcW, srcH, limite, conv->w, conv->h, urlLog(urlOrig, lb, sizeof lb)); }

    // LUMINANCE MEASUREMENT, here and not in the drawing: this thread already has the
    // pixels in hand and runs at low priority. It samples every 4th pixel on both axes:
    // 1/16 of the pixels is enough to tell whether an art is dark, and the full
    // calculation on a 700x271 logo would be work with no return.
    int lumMedia = -1, cromaMedia = 0, desvio1 = 0;
    int corR = -1, corG = 0, corB = 0, opaca = 0;
    // OPAQUE END TO END? Checked pixel by pixel (it stops at the first alpha < 255). This
    // is what lets the drawing skip the full-screen layer that would otherwise sit
    // entirely behind this art (gfx_arte_opaca_atual). One sample is not enough: a single
    // lost transparent pixel would show the wrong background. About 2 M reads on a
    // 1920x1080 hero, on this low-priority thread.
    if (conv && conv->format->BytesPerPixel == 4 && conv->w > 0 && conv->h > 0) {
      int yy, xx;
      opaca = 1;
      for (yy = 0; yy < conv->h && opaca; yy++) {
        const unsigned char *ln = (const unsigned char *)conv->pixels + (size_t)yy * conv->pitch;
        for (xx = 0; xx < conv->w; xx++) if (ln[(size_t)xx * 4 + 3] != 255) { opaca = 0; break; }
      }
    }
    if (conv && conv->format->BytesPerPixel == 4) {
      const unsigned char *px = (const unsigned char *)conv->pixels;
      long soma = 0, somaC = 0, n = 0;
      double soma2 = 0.0;
      int yy, xx;
      for (yy = 0; yy < conv->h; yy += 4) {
        const unsigned char *ln = px + (size_t)yy * conv->pitch;
        for (xx = 0; xx < conv->w; xx += 4) {
          const unsigned char *q = ln + (size_t)xx * 4;   // ABGR8888: R,G,B,A
          if (q[3] < 200) continue;                       // only what is opaque
          { int lu = (q[0] * 299 + q[1] * 587 + q[2] * 114) / 1000;
            soma += lu; soma2 += (double)lu * (double)lu; }
          { int mx = q[0] > q[1] ? q[0] : q[1]; if (q[2] > mx) mx = q[2];
            int mn = q[0] < q[1] ? q[0] : q[1]; if (q[2] < mn) mn = q[2];
            somaC += mx - mn; }
          n++;
        }
      }
      if (n > 0) {
        double m = (double)soma / (double)n, v = soma2 / (double)n - m * m;
        lumMedia = (int)(soma / n); cromaMedia = (int)(somaC / n);
        desvio1 = (int)(v > 0.0 ? sqrt(v) : 0.0) + 1;
      }
      // BACKGROUND COLOR: the mean of the image's BORDER (a 1 px frame on each side). A
      // logo with its own background (the grey square of Disney+) has an opaque border of
      // a single color. A cut-out logo has a transparent border, and then there is NO
      // background to copy: whoever draws it uses its own tile. It exists so that the
      // guide can paint the focused card with the color behind the logo, and not with the
      // brand's mean (which, for a black and white logo, gives a grey that belongs to no one).
      { long br = 0, bg = 0, bb = 0, bn = 0, bt = 0;
        int W = conv->w, H = conv->h;
        for (xx = 0; xx < W; xx += 2) {
          const unsigned char *q0 = px + (size_t)xx * 4;
          const unsigned char *q1 = px + (size_t)(H - 1) * conv->pitch + (size_t)xx * 4;
          bt += 2;
          if (q0[3] >= 200) { br += q0[0]; bg += q0[1]; bb += q0[2]; bn++; }
          if (q1[3] >= 200) { br += q1[0]; bg += q1[1]; bb += q1[2]; bn++; }
        }
        for (yy = 0; yy < H; yy += 2) {
          const unsigned char *q0 = px + (size_t)yy * conv->pitch;
          const unsigned char *q1 = q0 + (size_t)(W - 1) * 4;
          bt += 2;
          if (q0[3] >= 200) { br += q0[0]; bg += q0[1]; bb += q0[2]; bn++; }
          if (q1[3] >= 200) { br += q1[0]; bg += q1[1]; bb += q1[2]; bn++; }
        }
        if (bt > 0 && bn * 10 >= bt * 8) { corR = (int)(br / bn); corG = (int)(bg / bn); corB = (int)(bb / bn); }
        else corR = -2; }
    }

    // VIVID COLOR: the palette comes OUT HERE, from the pixels this thread already has:
    // no read back from the GPU, no extra decode. corviva_extrair samples a 32x18 grid
    // (576 points) and allocates nothing. The cost goes to the log ONCE, on the first
    // art, so that the C9 measurement exists without flooding the log. It runs on EVERY
    // art (~15 us), but ONLY ANNOTATES the full-screen one and the one with transparency:
    // the title LOGO ("Cor da logo"), which is decoded at the drawing width, never at the
    // highlight's ceiling. A row poster is opaque and small: it stays in the slot, without
    // pushing anyone out of the ring. Portraits can publish this palette on demand,
    // without decoding again.
    CorvivaPaleta pal = {0};
    if (conv && conv->format->BytesPerPixel == 4) {
      static int medido;
      Uint64 c0 = SDL_GetPerformanceCounter();
      corviva_extrair((const unsigned char *)conv->pixels, conv->w, conv->h,
                      conv->pitch, &pal);
      // Troca atomica: dois fios de decodificacao chegavam juntos (TSAN).
      if (!__atomic_exchange_n(&medido, 1, __ATOMIC_RELAXED)) {
        printf("[cor] extracao: %.0f us (%dx%d, %s)\n",
               (double)(SDL_GetPerformanceCounter() - c0) * 1e6 /
                 (double)SDL_GetPerformanceFrequency(),
               conv->w, conv->h, pal.ok ? "com cor" : "sem cor");
        fflush(stdout);
      }
      if (heroiPedido || pal.transparente) corviva_anotar(urlOrig, &pal);
    }

    // THE FAILURE MUST SHOW. Without a log, an image that never decodes becomes a silent
    // loop: the drawing asks every frame, the thread tries every frame, and the only
    // symptom is "this card has no art". That is how the metahub WEBP went unnoticed.
    // CPU PYRAMID, here and not at upload: this thread is low priority and already has
    // the pixels. Same decision (temPiramide) as the byte accounting. See tex_piramide_cpu.
    if (conv && mipCpuAtivo() && temPiramide(conv->w, conv->h, card))
      tex_piramide_cpu(conv);

    int falhou = 0;
    SDL_LockMutex(mtx);
    decodeReservado -= reserva;
    // IS THE SLOT STILL THIS REQUEST? (23/09/2026, cards with the art of ANOTHER title.)
    // The decode runs without the lock. If the slot was evicted and reused by another
    // path in the meantime, it is PENDING again, but for ANOTHER image. Publishing
    // `conv` there put one title's horizontal background on another's poster ("The
    // Boys" with the Slime scene), and the texture stayed in the cache under the wrong
    // name. Same guard as the download (mesmoPedido): if it is not the same path, the
    // surface goes to the trash.
    if (strcmp(itens[idx].caminho, urlOrig)) {
      if (conv) liberarSup(conv);
      { char lb[160]; printf("[tex] decode descartado: o slot virou outro pedido (%s)\n", urlLog(urlOrig, lb, sizeof lb)); }
      fflush(stdout);
      SDL_UnlockMutex(mtx);
      continue;
    }
    if (temMagDec && !itens[idx].temMagica) {
      memcpy(itens[idx].magica, magDec, 4); itens[idx].temMagica = 1;
    }
    if (itens[idx].estado == PENDENTE && !conv && pedidoObsoleto(&itens[idx])) {
      // The image finished after the card left the screen AND DID NOT DECODE: do not
      // turn it into a failure, since another card may reuse the cold slot.
      //
      // BEFORE, THIS ALSO THREW AWAY READY DECODE, and that was the costly defect. A
      // 3840x2160 still takes 1.6 to 2.0 s on this TV (measured), and the hero's wait is
      // 400 ms: the drawing gave up, the ready surface went to the trash, and the same
      // art was decoded again on the carousel's return. The log showed every heavy art
      // decoded twice. Whoever already paid for the decode publishes; the LRU evicts
      // later if nobody uses it.
      desistir(idx);
    } else if (itens[idx].estado == PENDENTE && !conv && itens[idx].tex) {
      // Promotion that did not decode: the small version stays, without FALHOU. FALHOU
      // would return 0 to the drawing, and the art would vanish from the screen.
      desistir(idx);
      falhou = 1;
    } else if (itens[idx].estado == PENDENTE) {
      itens[idx].lum = lumMedia;
      itens[idx].opaca = opaca;
      itens[idx].paleta = pal;
      if (conv && conv->format->BytesPerPixel == 4)
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
          unsigned sum[4] = {0};
          for (int dy = 0; dy < 4; dy++) for (int dx = 0; dx < 4; dx++) {
            int sx = (x * 4 + dx) * conv->w / 64, sy = (y * 4 + dy) * conv->h / 64;
            const unsigned char *q = (unsigned char *)conv->pixels + sy * conv->pitch + sx * 4;
            for (int c = 0; c < 4; c++) sum[c] += q[c];
          }
          for (int c = 0; c < 4; c++) itens[idx].cores[(y*16+x)*4+c] = sum[c] / 16;
        }
      itens[idx].croma = cromaMedia;
      itens[idx].desvio1 = desvio1;
      itens[idx].corR = corR; itens[idx].corG = corG; itens[idx].corB = corB;
      itens[idx].sup = conv;
      if (conv) {
        itens[idx].estado = DECODIFICADO;
        itens[idx].filaUploadEm = SDL_GetTicks();
        // WHAT CAME OUT, not what was requested: this is the pair that the promotion reads.
        itens[idx].tetoUsado = limite;
        itens[idx].fonteW = srcW;
        // SMALLER VARIANT: the ceiling it covers, and the source of truth is not known.
        // Without this, a w1280 decoded at 1280 recorded fonteW=1280 and the promotion to
        // 1920 was blocked; and a w780 downloaded at 704 but decoded after the ceiling rose
        // to 1920 recorded tetoUsado=1920.
        if (limTam > 0) {
          if (limTam < limite) itens[idx].tetoUsado = limTam;
          itens[idx].fonteW = 0;
        }
      } else {
        // KEEPS the path: it is what identifies the slot on the next lookup and allows
        // answering "not yet, try later" instead of requeuing. Zeroing the path, as it was,
        // also erased the memory of the failure.
        static const Uint32 RECUO[3] = { 2000, 10000, 60000 };
        int k = itens[idx].falhas;
        itens[idx].estado = FALHOU;
        itens[idx].urgente = 0;
        itens[idx].falhas = k + 1;
        itens[idx].tentarEm = SDL_GetTicks() + RECUO[k < 3 ? k : 2];
        falhou = 1;
      }
    } else if (conv) {
      liberarSup(conv);  // the slot was reused in the meantime
    }
    // Only now can the item be requeued by a request for a later frame.
    itens[idx].naFilaDec = 0;
    SDL_UnlockMutex(mtx);

    if (falhou) {
      // THE SIZE AND THE FIRST BYTES, not just the SDL_image message.
      //
      // "Unsupported image format" is what it answers for anything no reader recognizes,
      // and the possible causes call for different fixes: a 0-byte file (the write did
      // not happen), a short file with a good signature (truncated, the known MEMFS case
      // under pressure, see the comment in garantirLocal), or an HTML/JSON signature (the
      // server answered with an error page and status 200). Without these two numbers the
      // three things reach the log identically, and it was for lack of them that this
      // defect already consumed two wrong hypotheses: webp (metahub delivers jpeg) and
      // progressive jpeg (the emcc SDL_image does decode it).
      long tam = -1; unsigned char mag[4] = {0,0,0,0};
      { FILE *g = fopen(caminho, "rb");
        if (g) { fseek(g, 0, SEEK_END); tam = ftell(g); rewind(g);
                 if (fread(mag, 1, 4, g) != 4) { }
                 fclose(g); } }
      { char lb[160];
      printf("[tex] decode falhou (%s) tam=%ld magica=%02x%02x%02x%02x: %.70s\n",
             IMG_GetError(), tam, mag[0], mag[1], mag[2], mag[3], urlLog(caminho, lb, sizeof lb)); }
      // A WHOLE GIF IS NOT A POISONED FILE: IT IS A FILE FOR ANOTHER READER.
      //
      // Issue #49, and the two photos from the @rawldon log close the chain: the Tizen
      // target's SDL_image does not read GIF ("Unsupported image format", magic
      // 47494638 = "GIF8"), this branch DELETED the file, and the one who really uses it
      // is gif.c, which animates the cover through the browser's <img>. With the file
      // deleted, tex_arquivo() returns NULL again, home.c falls back to the still cover,
      // the cache downloads the GIF AGAIN (its disk cache went 1.2 -> 2.2 -> 3.2 MB, one
      // megabyte per lap), the cover animates for a moment, the decode fails again and
      // deletes again. That is the "plays for a second, flickers and freezes" from the
      // report, with the 2 s and 10 s backoff of this same cache setting the rhythm.
      //
      // A GIF with the right signature and the size of a GIF is not corrupted: it is only
      // in the wrong reader. It stays on disk (for gif.c), and the item here stays FAILED,
      // without downloading again.
      { int ehGif = (mag[0] == 'G' && mag[1] == 'I' && mag[2] == 'F' && mag[3] == '8');
        if (!ehGif) {
#ifdef __EMSCRIPTEN__
          /* The decoder is authoritative: signature checks cannot detect a
           * truncated JPEG with a valid SOI. Remove that exact persistent
           * variant so the retry can refill it from HTTP. */
          if (daMemoria && urlCache[0]) cachearte_invalidar(urlCache, varianteCache);
#else
          /* Bytes from memory that the decoder refused: a copy of them may still be in
 * the write queue; do not let it become a poisoned file. */
          if (daMemoria) {
            char local[600];
            // The item's key may be /original/, but the downloaded bytes and the write belong
            // to /w780/ or /w1280/. Invalidates that URL.
            nomeDeCache(urlCache[0] ? urlCache : urlOrig, local, sizeof local);
            cancelarGravacao(local);
            if (remove(local) == 0) { cachearte_nativo_indice_remover(local); publicarDiscoNativo(); }
          }
#endif
          // DELETES the file that does not decode. It can only have reached the cache
          // corrupted (the signature was checked on download), and keeping it means this art
          // NEVER loads again, even after the problem that truncated it has passed. Deleting
          // it, the next request downloads it again. Only deletes what is in OUR cache.
          // DEDUCTS FROM THE COUNTER. Without this, each failed decode left phantom bytes in
          // cacheDiscoBytes until the next startup, and the log had already recorded runs of
          // 91-93 failures in one browse. About 48 MB of them is enough for the pruning to
          // start deleting everything and never be satisfied, leaving the cache empty for good.
          if (noCache(caminho)) {
#ifdef __EMSCRIPTEN__
            long tamAnt = 0;
            FILE *g = fopen(caminho, "rb");
            if (g) { fseek(g, 0, SEEK_END); tamAnt = ftell(g); fclose(g); }
            if (remove(caminho) == 0) {
              cacheDiscoBytes -= tamAnt;
              if (cacheDiscoBytes < 0) cacheDiscoBytes = 0;
              publicarCacheDisco();
            }
#else
            if (remove(caminho) == 0) { cachearte_nativo_indice_remover(caminho); publicarDiscoNativo(); }
#endif
          }
        } else {
          printf("[tex] e um GIF: fica no disco para gif.c, sem baixar de novo\n");
        }
        fflush(stdout); }
    }
  }
}

// TOTAL DEVICE RAM, in MB. On the LG TV it comes from /proc/meminfo. On Tizen there
// is no /proc: it comes from navigator.deviceMemory, which the browser rounds to
// 0.25/0.5/1/2/4/8 GB and which not every Chromium exposes. Without it, the value is
// 0 and the budget falls to the default in layout.h (96 MB), which is what it always was.
static long memTotalMB(void) {
#ifdef AJUSTES_TESTE
  const char *ram = getenv("NUVIO_SHOT_RAM_MB");
  if (ram && atol(ram) > 0) return atol(ram);
#endif
#ifdef __EMSCRIPTEN__
  double gb = EM_ASM_DOUBLE({
    try {
      var m = (typeof navigator !== 'undefined') ? navigator.deviceMemory : 0;
      return (typeof m === 'number' && m > 0) ? m : 0;
    } catch (e) { return 0; }
  });
  return (long)(gb * 1024.0 + 0.5);
#else
  FILE *f = fopen("/proc/meminfo", "r");
  char linha[128];
  long kb = 0;
  if (!f) return 0;
  while (fgets(linha, sizeof linha, f))
    if (sscanf(linha, "MemTotal: %ld kB", &kb) == 1) break;
  fclose(f);
  return kb / 1024;
#endif
}

// THE BUDGET IS DECIDED AT STARTUP, BY THE TV'S RAM, and not by a build for each model.
//
// One single band does not serve everyone: the C9 (2.2 GB) has comfortable room at
// 128 MB, and a 2016 webOS 3 (1 to 1.5 GB) does not have that room. A TV with 3 GB or
// more holds double without feeling it. Three IPKs would be three packages to
// maintain, and the person would have to know how much RAM their TV has. MemTotal
// already says so.
//
//   < 800 MB   48 MB    webOS 3 from 2016: a report of 624 MB TOTAL, ~300 MB
//                       free (README, webOS 3 section). A GUESS from the RAM size,
//                       not measured: there is no such device here. The `rss=`
//                       and the `tela=` of the FPS report confirm or correct it.
//   < 1.2 GB   64 MB    webOS 3/4 with 1 GB, same guess
//   < 2 GB     96 MB    smaller webOS 4/5
//   < 3 GB    128 MB    C9: measured, home uses 44-50 MB when warm, RSS 255-278
//   >= 3 GB   192 MB    C1/C2/C3 and newer
//
// ON TIZEN THE TABLE IS DIFFERENT AND SHORTER, because the number measures something
// else: navigator.deviceMemory is the device's RAM as seen by the browser, and the
// textures live in the GPU process, outside the wasm's fixed 256 MiB heap. Without a
// Samsung here, the steps are a conservative GUESS: <= 1 GB -> 64, 2 GB -> 96 (what
// it was), >= 4 GB -> 128. Without deviceMemory -> 96. The `rss=` does not exist
// there; the [mem] and the log panel (red key) are what confirm it.
//
// Two overrides on top of the table:
//   NV_TEX_MB_FIXO   compile-time -D: it is the "high cache" build (tools/arm.sh
//                    --alto-cache, 300 MB) for those with a TV with lots of RAM who
//                    want the whole cache of a session resident.
//   NUVIO_TEX_MB     environment variable, to measure one number on a TV without
//                    recompiling. Valid between 16 and 1024.
//
// Tizen stays on NV_TEX_ORCAMENTO_MB in layout.h: there the heap is fixed at 256
// MiB, and the browser's MemTotal says nothing about it.
static int  orcMB = 0;        // what was decided, for tex_orcamento_info
static int  orcFixo = 0;      // 1 = NV_TEX_MB_FIXO, 2 = NUVIO_TEX_MB, 3 = Ajustes
static int  orcAuto = 0;      // what orcamentoMB decided, to go back to it
static int orcamentoMB(void) {
  long mem = memTotalMB();
  int mb;
  const char *porque;
#ifdef NV_TEX_MB_FIXO
  mb = NV_TEX_MB_FIXO; porque = "NV_TEX_MB_FIXO"; orcFixo = 1;
#  ifdef __EMSCRIPTEN__
  // THE FIXED CEILING IS NOT WORTH IT ON TIZEN, and this limit exists because of a
  // MEASUREMENT.
  //
  // 17/09, QN85Q70AAGXZD (2 GB): the large cache variant asks for 300 MB and came out
  // SLOWER than the normal 96 MB one. Same art, same output: the metahub background
  // 1920x1080 reduced to 1280x720 took 1481 ms on the normal one and 3575 ms on the
  // 300 MB one. The worst frame went from 465 ms to 1475 ms.
  //
  // IT IS NOT EVICTION: with 300 MB the eviction counter stays at ZERO for the whole
  // session, while the normal one evicts (180, 68, 48...). AND IT IS NOT THE HEAP: the
  // [mem] of both shows malloc at 22-31 MiB with 32-40 MiB free inside the 256 MiB. I
  // did NOT PROVE the mechanism. What is proven is that the larger number makes it
  // worse, and that nobody measured a larger number that helps on this TV.
  //
  // On the LG the fixed ceiling still holds: there it is 2.2 GB of native RAM, and the
  // measurement was in its favor. Here the texture lives in the browser's GPU process,
  // within the same 2 GB that the whole TV uses, and 300 MB is a guess.
  //
  // The cap is the very value the automatic rule would pick: whoever passes a high
  // -DNV_TEX_MB_FIXO on the Tizen target ends up at it, and the log says why.
  { int aut = ptv_tex_auto_mb(PTV_TIZEN, mem);
    if (mb > aut) {
      printf("[tex] NV_TEX_MB_FIXO=%d ignorado no Tizen: %d MB e o que a TV "
             "suporta (medido: teto maior decodifica mais devagar)\n", mb, aut);
      mb = aut; porque = "NV_TEX_MB_FIXO > teto Tizen"; orcFixo = 0;
    } }
#  else
  // ON THE LG THE FIXED CEILING OBEYS THE RAM (20/09/2026, record 15 of the warnings
  // service): a 1350 MB TV (Mali-G31) installed the highcache and received 300 MB of
  // texture, double what the automatic rule gives at 2 GB. The name of the variant
  // promises "large cache for a TV with RAM to spare", not "300 on any TV". The ceiling
  // is the same one Settings uses (tetoPermitidoMB): 64 below 1.2 GB, 160 below 2 GB,
  // 300 below 3 GB, 512 above.
  // (ptv_plataforma: on the LG it is the usual PTV_LG; in the .tpk, the PTV_TPK table.)
  { int teto = ptv_tex_teto_mb(ptv_plataforma(), mem);
    if (mb > teto) {
      printf("[tex] NV_TEX_MB_FIXO=%d acima do que %ld MB de RAM permitem: fica em %d MB\n", mb, mem, teto);
      mb = teto; porque = "NV_TEX_MB_FIXO limitado pela RAM";
    } }
#  endif
#else
  // The ladder lives in perfiltv.c (ptv_tex_auto_mb), next to the other per-device
  // defaults; the steps and the numbers are the ones that were here.
  mb = ptv_tex_auto_mb(ptv_plataforma(), mem);
  porque = !mem ? "RAM desconhecida: NV_TEX_ORCAMENTO_MB" : "perfiltv.c (RAM)";
#endif
  { const char *env = getenv("NUVIO_TEX_MB");
    if (env && *env) {
      int v = atoi(env);
      if (v >= 16 && v <= 1024) { mb = v; porque = "NUVIO_TEX_MB"; orcFixo = 2; }
    } }
#ifdef NV_ANDROID
  { int cap = ptv_tex_teto_mb(PTV_ANDROID, mem);
    if (mb > cap) mb = cap; }
#endif
  printf("[tex] orcamento de texturas: %d MB (%s; MemTotal=%ld MB)\n", mb, porque, mem);
  fflush(stdout);
  orcMB = mb; orcMemTotal = mem; orcAuto = mb;
  return mb;
}

// CEILING CHOSEN IN SETTINGS (ajustes_tex_mb), applied live. See the note on V_TEX_MB
// in ajustes.c. `mb` = 0 goes back to what orcamentoMB decided.
//
// THE LOCK IS BY RAM, not by wish: a 1 GB TV with 300 MB of textures trades eviction
// for OOM, and OOM on webOS is the app vanishing with no card at all. The permitted
// ceiling follows the same ladder as orcamentoMB, one step above the automatic one:
// < 1.2 GB -> 96, < 2 GB -> 160, < 3 GB -> 300 (the only high value MEASURED, on the
// 2.2 GB C9), >= 3 GB -> 512 (C1/C2/C3: a guess from the RAM, no device here; the
// `rss=` of the FPS report is what confirms it). On Tizen the ceiling is the
// automatic one itself (measured: more is slower, see above).
static int tetoPermitidoMB(void) {
#ifdef NV_TIZEN3_LITE
  return 32;
#endif
  return ptv_tex_teto_mb(ptv_plataforma(), orcMemTotal);
}
int tex_teto_ram_mb(void) { return tetoPermitidoMB(); }
void tex_definir_orcamento_mb(int mb) {
  int teto = tetoPermitidoMB(), aplicado;
  if (!mtx) return;
  if (mb <= 0) { aplicado = orcAuto; }
  else {
    aplicado = mb > teto ? teto : mb;
    if (mb > teto)
      printf("[tex] teto de %d MB pedido em Ajustes; esta TV suporta %d MB (RAM %ld MB)\n", mb, teto, orcMemTotal);
  }
  SDL_LockMutex(mtx);
  { float e = escalaOrc();
    orcamento = (long)(aplicado * e * e) * 1024L * 1024L; }
  // Slots only GROW live: shrinking with items beyond the new nMax would leave live
  // textures out of the LRU's reach. The absolute ceiling still holds.
  { int porBytes = aplicado * 3 / 2;
    if (porBytes > nMax) nMax = porBytes > MAX_ITENS_ABS ? MAX_ITENS_ABS : porBytes; }
  orcMB = aplicado; orcFixo = mb > 0 ? 3 : (orcFixo == 3 ? 0 : orcFixo);
  SDL_UnlockMutex(mtx);
  printf("[tex] orcamento de texturas: %d MB (%s)\n", aplicado, mb > 0 ? "escolhido em Ajustes" : "automatico de novo");
  fflush(stdout);
}

// THE AUTOMATIC SETTING BECOMES THE PROFILE APPROVED by the diagnosis. It is not the
// same as choosing in Settings: the Settings "Automatic" goes back to THIS value,
// and a number chosen in Settings (orcFixo 3), burned into the build (1, alto-cache)
// or set in the environment (2) still takes precedence. The profile only changes the
// default underneath.
void tex_definir_orcamento_auto_mb(int mb) {
  int teto = tetoPermitidoMB();
  if (!mtx) return;
  if (mb <= 0) mb = ptv_tex_auto_mb(ptv_plataforma(), orcMemTotal);
  if (mb > teto) mb = teto;
  if (mb < 16) mb = 16;
  if (orcFixo == 1 || orcFixo == 2) {
    printf("[tex] perfil automatico de %d MB ignorado: orcamento cravado (%s)\n",
           mb, orcFixo == 1 ? "NV_TEX_MB_FIXO" : "NUVIO_TEX_MB");
    return;
  }
  orcAuto = mb;
  if (orcFixo == 0) tex_definir_orcamento_mb(0);
}

int tex_orcamento_auto_mb(void) { return orcAuto; }

void tex_definir_fios_rede(int n) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (n < 1) n = 1;
  if (n > NV_TEX_FIOS_REDE) n = NV_TEX_FIOS_REDE;
  fiosRedeAtivos = n;
  // Whoever was waiting and is now valid wakes up and takes the queue it was waiting for.
  SDL_CondBroadcast(cond);
  SDL_UnlockMutex(mtx);
  printf("[tex] fios de rede ativos: %d de %d\n", n, fiosRedeCriados);
  fflush(stdout);
}

int tex_fios_rede(void) {
  return fiosRedeAtivos < fiosRedeCriados ? fiosRedeAtivos : fiosRedeCriados;
}

void tex_definir_teto_heroi(int larg) {
  // The ceiling never goes above what the build decodes for full screen on Tizen with
  // High (1920), nor drops below the card cut (640).
  if (larg > 1920) larg = 1920;
  tetoHeroiPerfil = larg >= 640 ? larg : 0;
  printf("[tex] teto do heroi: %d px (perfil %d)\n", tetoDoHeroi(), tetoHeroiPerfil);
  fflush(stdout);
}

int tex_teto_heroi(void) { return tetoDoHeroi(); }
int tex_teto_heroi_perfil(void) { return tetoHeroiPerfil; }

// Forgets ONE ready art: texture, bytes and the failure record. Only from the drawing
// thread (it deletes the GL texture). In-flight art stays: the thread would write
// into the slot.
int tex_esquecer(const char *caminho) {
  int i, ok = 0;
  unsigned long h;
  if (!caminho || !*caminho || !mtx) return 0;
  h = hashCaminho(caminho);
  BUSCA_MEDIDA(i, caminho, h);
  if (i >= 0 && (itens[i].estado == PRONTO || itens[i].estado == FALHOU) &&
      !itens[i].naFilaDec) {
    if (itens[i].tex) {
      gfx_tex_esquecer(itens[i].tex);
      glDeleteTextures(1, &itens[i].tex);
      bytesUsados -= bytesTextura(&itens[i]);
      if (bytesUsados < 0) bytesUsados = 0;
    }
    soltarBruto(&itens[i]);
    memset(&itens[i], 0, sizeof(Item));
    itens[i].lum = -1;
    itens[i].corR = -1;
    ok = 1;
  }
  SDL_UnlockMutex(mtx);
  return ok;
}

void tex_orcamento_info(int *mb, long *memTotal, int *fixo, int *slots) {
  if (mb) *mb = orcMB;
  if (memTotal) *memTotal = orcMemTotal;
  if (fixo) *fixo = orcFixo;
  if (slots) *slots = nMax;
}

void tex_threads_info(int *usadas, int *disponiveis) {
  int u = 0;
  int i;
  if (mtx) {
    SDL_LockMutex(mtx);
    for (i = 0; i < NV_TEX_FIOS; i++) if (thrs[i]) u++;
    for (i = 0; i < NV_TEX_FIOS_REDE && i < fiosRedeAtivos; i++) if (thrsRede[i]) u++;
    SDL_UnlockMutex(mtx);
  }
  if (usadas) *usadas = u;
  if (disponiveis) *disponiveis = NV_TEX_FIOS + NV_TEX_FIOS_REDE;
}

// OCCUPANCY HISTORY, one sample per second, for the Settings graph. Ring of
// NV_TEX_HIST samples; whoever reads it receives them from oldest to newest.
#define NV_TEX_HIST 120
static long   hist[NV_TEX_HIST];
static int    histN = 0, histFim = 0;
static Uint32 histEm = 0;
long tex_despejos_total = 0;
// Casa (2026-12-15): companion of the eviction trace above. When the cache is churning, list the
// largest textures it holds, so the log shows who keeps the memory the screen is fighting for.
void tex_diag_maiores(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  int usados[12]; int n = 0;
  for (int k = 0; k < 12; k++) {
    int best = -1; long bb = -1;
    for (int i = 0; i < nMax; i++) {
      if (itens[i].estado != PRONTO) continue;
      int ja = 0; for (int j = 0; j < n; j++) if (usados[j] == i) ja = 1;
      if (ja) continue;
      long b = bytesTextura(&itens[i]);
      if (b > bb) { bb = b; best = i; }
    }
    if (best < 0) break;
    usados[n++] = best;
    const Item *v = &itens[best];
    printf("[tex-maior] %d hash=%08lx %dx%d %.1fMB lim=%d quente=%d res=%d dist=%d pass=%d hero=%d\n",
           k, v->hash, v->w, v->h, bb / 1048576.0, v->limite, quente(v), residente(v),
           distancia(v), v->passageiro, ehHero(v));
  }
  SDL_UnlockMutex(mtx);
}
long tex_despejos_quentes_total = 0;

static void amostrar(void) {
  Uint32 agora = SDL_GetTicks();
  if (histEm && agora - histEm < 1000) return;
  histEm = agora;
  hist[histFim] = bytesUsados;
  histFim = (histFim + 1) % NV_TEX_HIST;
  if (histN < NV_TEX_HIST) histN++;
}

int tex_historico(long *saida, int max) {
  int n, i, ini;
  if (!mtx) return 0;
  SDL_LockMutex(mtx);
  n = histN < max ? histN : max;
  ini = (histFim - n + NV_TEX_HIST) % NV_TEX_HIST;
  for (i = 0; i < n; i++) saida[i] = hist[(ini + i) % NV_TEX_HIST];
  SDL_UnlockMutex(mtx);
  return n;
}

// What posterprov needs to know about a provider URL: -1 failed (HTTP, deadline,
// a body that is not an image, decode), 1 already has a texture, 0 still on the way.
static int estadoPoster(const char *url) {
  if (tex_falhou(url)) return -1;
  return tex_aspecto(url) > 0.0f ? 1 : 0;
}

int tex_iniciar(int max_itens) {
  uploadThread = SDL_ThreadID();
  uploadContext = SDL_GL_GetCurrentContext();
  int mb = orcamentoMB();
  mipCpuAtivo();  // decides before the decode threads (NUVIO_TEX_MIP)
  posterprov_hook_estado(estadoPoster);
  int fiosDecode = NV_TEX_FIOS, fiosRede = NV_TEX_FIOS_REDE;
  // The other two per-device defaults (active threads and hero ceiling) come from the
  // SAME table as the budget. See perfiltv.c.
  { PtvPerfil pf;
    ptv_padrao(ptv_plataforma(), orcMemTotal, &pf);
    fiosRedeAtivos = pf.fiosRede;
    tetoHeroiPerfil = pf.heroiLarg;
    printf("[tex] padrao do aparelho: %d MB, %d fios de rede, heroi %d px (RAM %ld MB)\n",
           mb, pf.fiosRede, pf.heroiLarg, orcMemTotal); }
#ifdef __EMSCRIPTEN__
  /* Recover IDBFS/account data before spending bandwidth on speculative art. */
  if (dados_modo_recuperacao()) fiosDecode = fiosRede = 1;
#endif
  nMax = max_itens > 0 && max_itens <= MAX_ITENS_ABS ? max_itens : 64;
  // THE SLOTS FOLLOW THE BUDGET. 192 slots were sized for 96-128 MB (~660 KB per C9
  // poster): with 300 MB the cache would fill with slots long before it filled with
  // bytes, and the LRU would go back to evicting for LACK OF A SLOT with two thirds of
  // the budget unused. One and a half slots per MB covers the real mix of poster,
  // logo and hero. The absolute ceiling is MAX_ITENS_ABS.
  { int porBytes = mb * 3 / 2;
    if (porBytes > nMax) nMax = porBytes > MAX_ITENS_ABS ? MAX_ITENS_ABS : porBytes; }
  // THE BUDGET SCALES WITH THE BUFFER. The MB are the TV's accounting, where the scale
  // is 1. On a retina Mac the scale is 2, and the SAME scene needs 4x the pixels: with
  // a fixed ceiling the preview lived pressed against the limit, evicting visible art
  // and showing a defect the device does not have. A preview that lies is worse than
  // having no preview.
  //
  // On the TV the factor is 1 and nothing changes; that is exactly why the calculation
  // can stay this way and not be a larger hardcoded number.
  { float e = escalaOrc();
    orcamento = (long)(mb * e * e) * 1024L * 1024L; }
#ifndef __EMSCRIPTEN__
  pthread_mutex_lock(&vidaMtx);
#endif
  bytesUsados = 0;
  memset(itens, 0, sizeof itens);
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  condDec = SDL_CreateCond(); condLivre = SDL_CreateCond();
  rodando = 1;
#ifndef __EMSCRIPTEN__
  pthread_mutex_unlock(&vidaMtx);
#endif
  // TWO decode threads, not one. The queue is taken under the mutex and each thread
  // takes its own index, so more consumers is safe with no other change.
  //
  // One thread was the real limit of "loads as you pass": with 32 items in flight (the
  // slotLivre ceiling) and ~30 ms per image on this TV, the queue took a second to
  // drain. Two threads cut that in half.
  //
  // No more than two: these are four weak cores, and both run at LOW priority precisely
  // so as not to steal the frame from the drawing. The note above, in threadDecode,
  // records that at equal priority the stutter hit exactly with `pend>0`. Four threads
  // would compete with the drawing even at low priority.
  { int k;
    for (k = 0; k < fiosDecode; k++)
      thrs[k] = SDL_CreateThread(threadDecode, "nv-decode", NULL);
    // FOUR network threads, and they are NOT like the decode ones: they touch no pixels,
    // they just wait on I/O. They can run at normal priority and in greater number
    // without competing with the drawing: a thread parked on a socket costs zero CPU.
    // Four covers the four posters that come onto the screen at once.
    for (k = 0; k < fiosRede; k++)
      thrsRede[k] = SDL_CreateThread(threadRede, "nv-rede", (void *)(intptr_t)k);
    fiosRedeCriados = fiosRede;
    thr = thrs[0]; }
  return thr != NULL;
}

void tex_encerrar(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx); rodando = 0;
  SDL_CondBroadcast(cond); SDL_CondBroadcast(condDec);
  SDL_CondBroadcast(condLivre);
  SDL_UnlockMutex(mtx);
  // Waits for BOTH threads. Waiting only for the first left the other one decoding
  // into itens[] while the loop below was already freeing the surfaces.
  { int k;
    for (k = 0; k < NV_TEX_FIOS; k++)
      if (thrs[k]) { SDL_WaitThread(thrs[k], NULL); thrs[k] = NULL; }
    for (k = 0; k < NV_TEX_FIOS_REDE; k++)
      if (thrsRede[k]) { SDL_WaitThread(thrsRede[k], NULL); thrsRede[k] = NULL; }
    thr = NULL; }
#ifndef __EMSCRIPTEN__
  // No SDL mutex is held here: the callback in progress may finish it, and the
  // following ones only see mtx NULL after this complete shutdown.
  pthread_mutex_lock(&vidaMtx);
#endif
  if (uplTex) glDeleteTextures(1, &uplTex);
  uplTex = 0; uplIdx = -1; uplSup = NULL; uplY = 0; uplNiveis = 0;
  for (int i = 0; i < nMax; i++) {
    if (itens[i].tex) glDeleteTextures(1, &itens[i].tex);
    if (itens[i].sup) liberarSup(itens[i].sup);
    soltarBruto(&itens[i]);
  }
  memset(itens, 0, sizeof itens);
  filaIni = filaFim = decIni = decFim = 0;
  bytesUsados = 0; fiosRedeCriados = 0;
  SDL_DestroyCond(condLivre); SDL_DestroyCond(condDec);
  SDL_DestroyCond(cond); SDL_DestroyMutex(mtx);
  condLivre = condDec = cond = NULL; mtx = NULL;
#ifndef __EMSCRIPTEN__
  pthread_mutex_unlock(&vidaMtx);
#endif
}

// See tex_obter_larg_qualquer: 1 during this call, and the smaller texture that
// already exists is delivered while the larger one is reprocessed.
static int aceitaMenor;
// Pending TITLE LOGO request (see tex_obter_logo_larg): raises the item to level 2
// of the queue, ahead even of the full-screen background.
static int pedidoLogo;
static int pedidoPalco;
// Pedido de ARQUIVO em curso (tex_arquivo): o teto da variante a baixar. Ver
// Item.limiteArquivo.
static int pedidoArquivo;
// A PATH THAT IS NOT TEXT DOES NOT BECOME A REQUEST. A guard, not a fix: the case
// that brought it up (binary garbage as the path, "[tex] decode falhou (Couldn't open
// ���̑C)") was a pointer to a catalog block already freed, fixed in catalogo.c (see
// cat_quadro). This only stops the next defect of the same family from taking a
// slot, entering the decode queue and writing garbage to the log on each attempt.
// A URL and a file path here always start with visible ASCII ("http", "/", "."); a
// control byte in any position is refused too. An accent in the MIDDLE (UTF-8)
// still passes.
static int caminhoInvalido(const char *c) {
  const unsigned char *s = (const unsigned char *)c;
  if (*s <= 0x20 || *s >= 0x7f) return 1;
  for (; *s; s++) if (*s < 0x20 || *s == 0x7f) return 1;
  return 0;
}

int tex_disco_direto = 0;
// ART ALREADY ON DISK DOES NOT ENTER THE NETWORK QUEUE (05/10/2026, B3).
//
// MEASURED on the C9 (logs of 04 and 05/10, read): of the 389 `fila-rede` waits
// above 250 ms, 328 were for requests whose fetch did NOT appear as slow: disk hits
// (one fopen) that waited, adding up to 150 s, behind the four busy threads doing
// downloads of 0.6-2 s (net_ms p50 650, p90 1.5-2.1 s) and source lookups of 1.5 s.
// In other words, art the TV already had was waiting for the internet of the OTHER
// posters. This is the "on the C9 the art takes a while to appear" with the disk
// cache full (1,300+ files).
//
// Here the drawing thread asks the disk cache INDEX (names in RAM, no I/O) whether
// the file of the right variant exists. If it exists, the item goes straight to the
// DECODE queue, which already reads from the file (garantirLocal only translates the
// URL). A file that pruning deleted along the way falls through to garantirLocal in
// decode, which downloads as before. If the decode queue is full or the index is not
// built yet: network queue, as it always was.
static int discoDireto(int idx) {
#ifndef __EMSCRIPTEN__
  char certo[NV_TEX_URL_MAX], dst[600];
  int usar;
  if (!dirCache[0] || !itens[idx].caminho[0]) return 0;
  { int lim = limiteDaVariante(&itens[idx]);
    usar = arte_tamanho_url(itens[idx].caminho, lim, certo, sizeof certo);
    nomeDeCache(usar ? certo : itens[idx].caminho, dst, sizeof dst);
    if (!cachearte_nativo_indice_tem(dst)) return 0;
    itens[idx].limiteTamanho = usar ? lim : 0; }
  if (!enfileirarDecodeSemEspera(idx)) return 0;
  tex_disco_direto++;
  if (itens[idx].urgente == 2) logoOrigem(itens[idx].caminho, "disco-direto", 0);
  return 1;
#else
  (void)idx;
  return 0;
#endif
}

#ifdef NV_TPK
// PACKAGED ART THAT IS MISSING (#290): see artefalta.h. The .tpk self-update replaces
// only the .so; res/art stays as installed. A res/art file that does not exist
// becomes the URL of the same tag on GitHub and goes through the network queue and
// the disk cache like any remote art. access() runs ONCE per path: the answer stays
// in a hash table (the request would repeat on every frame).
#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
#define ARTE_VISTA_N 512
static unsigned long arteVistaH[ARTE_VISTA_N];
static unsigned char arteVistaE[ARTE_VISTA_N];   // 0 livre, 1 existe, 2 falta
static int arteFaltas;
static const char *artePacoteOuRemota(const char *caminho, char *buf, size_t tam) {
  unsigned long h;
  int k, slot = -1, estado = 0;
  if (!caminhoLocal(caminho) || !strstr(caminho, ARTE_RAIZ_PACOTE)) return caminho;
  h = hashCaminho(caminho);
  for (k = 0; k < 8; k++) {
    int j = (int)((h + (unsigned long)k) % ARTE_VISTA_N);
    if (arteVistaE[j] && arteVistaH[j] == h) { estado = arteVistaE[j]; break; }
    if (!arteVistaE[j]) { slot = j; break; }
  }
  if (!estado) {
    estado = access(caminho, R_OK) == 0 ? 1 : 2;
    if (slot >= 0) { arteVistaH[slot] = h; arteVistaE[slot] = (unsigned char)estado; }
    if (estado == 2 && arteFaltas < 64) {
      // One line per file (the table remembers): it is what says in the log which art the
      // new .so asks for that the installed package does not have.
      arteFaltas++;
      printf("[arte] falta no pacote (%d): %s -> tag v%s\n", arteFaltas,
             strstr(caminho, ARTE_RAIZ_PACOTE) + strlen(ARTE_RAIZ_PACOTE), NV_VERSAO);
      fflush(stdout);
    }
  }
  if (estado != 2) return caminho;
  return arte_url_remota(caminho, NV_VERSAO, buf, tam) ? buf : caminho;
}
#endif

static GLuint tex_obter_limite(const char *caminho, int limite, int urgente,
                               int passageiro) {
#ifdef NV_TIZEN3_LITE
  if (limite > NV_TEX_HERO_LARG_MAX) limite = NV_TEX_HERO_LARG_MAX;
#endif
  if (!caminho || !*caminho || strlen(caminho) >= NV_TEX_URL_MAX) return 0;
#ifdef NV_TPK
  char arteRemota[NV_TEX_URL_MAX];
  caminho = artePacoteOuRemota(caminho, arteRemota, sizeof arteRemota);
#endif
  if (pedidoLogo) urgente = 2;
  if (caminhoInvalido(caminho)) {
    static int avisos;
    if (avisos < 3) {
      const unsigned char *b = (const unsigned char *)caminho;
      char hex[3 * 12 + 1];
      int k, p = 0;
      avisos++;
      // The bytes in hex and not the string: it is what says where the garbage came from
      // (an allocator pointer, a JPEG header, text from another field).
      for (k = 0; k < 12 && b[k]; k++)
        p += snprintf(hex + p, sizeof hex - (size_t)p, "%02x ", b[k]);
      hex[p] = 0;
      printf("[tex] caminho recusado: nao e texto (%s)\n", hex);
      fflush(stdout);
    }
    return 0;
  }
  GLuint saida = 0;
  unsigned long h = hashCaminho(caminho);
  int i; BUSCA_MEDIDA(i, caminho, h);
  // ITEM 4: REFUSAL BEFORE THE FETCH. It only applies to a NEW request (the slot does
  // not exist yet): art already in the cache, in flight or warmed passes, and it is
  // what serves the visible window. Level 2 (off screen) always refuses; level 1 (at
  // the edge) only while moving; the lookahead (item 1) warms the neighborhood at rest.
  // BUSCA_MEDIDA took the mutex: leaving without releasing it froze network and decode
  // (posters and icons vanished on the C9/TCL, tests/plx_recusa_trava.sh).
  //
  // LEVEL 3: OFF SCREEN ON THE SIDE THE SCROLL IS COMING FROM. The drawing's cut band
  // leaves about 1.5 cards beyond the edge, and the art on that side is requested a few
  // frames ahead. Refusing it is the "the poster loads in front of me" defect. It
  // passes as PASSING: if the scroll reverses first, it leaves first and never evicts a
  // visible poster.
  if (i < 0 && pedidoFora && pedidoFora != 3 &&
      (pedidoFora >= 2 || gradeMovendo)) {
    tex_n_recusa++; SDL_UnlockMutex(mtx); return 0;
  }
  if (i >= 0 && pedidoFora == 3) itens[i].passageiro = 1;
  if (i >= 0 && pedidoLogo) itens[i].logo = 1;   // Casa (2026-12-18): see apararMargemLogo
  if (i >= 0 && itens[i].estado == FALHOU) {
    itens[i].ultimoQuadro = quadroAtual;
    itens[i].ultimoPedido = SDL_GetTicks();
    if (urgente > itens[i].urgente) itens[i].urgente = urgente;
    // ALREADY FAILED: it only goes back into the queue when the BACKOFF expires, and at
    // most FOUR times. Without the wait the request came back on every frame, and broken
    // art took precedence over good art. Without the cap something worse happens, and it
    // was MEASURED on the Samsung TV.
    //
    // The count was off by one: the guard was `falhas < 3`, and the backoff is
    // RECUO[] = {2 s, 10 s, 60 s}, indexed by `falhas` BEFORE the increment. So the third
    // failure recorded tentarEm for 60 s ahead, and the guard no longer let that deadline
    // be used: the 60 s were dead code.
    //
    // I FIXED THAT BY REMOVING THE CAP, AND IT WAS WORSE. The cap does not exist to limit
    // requests: it is what returns the slot. slotLivre() reuses, BEFORE evicting art on
    // screen, precisely the slot that has given up (`FALHOU && falhas >= 3`). Without a
    // cap, an item that never decodes goes back to PENDENTE forever, never satisfies that
    // condition, and slotLivre falls back to LRU eviction: it starts throwing away GOOD
    // texture to make room for art that will never decode. MEASURED on the TV panel:
    // pend=99, despejos=218 in a 3 s window, FPS 54-57 with janks, and the SAME five files
    // reappearing in the log every 2 s (the 2 s backoff of an item recreated from scratch,
    // because eviction wipes the failure memory with it).
    //
    // `< 4` and not `< 3`: four attempts in total, which is what the backoff table always
    // described. The 60 s deadline stops being dead code, and the slot becomes recyclable again.
    if (itens[i].falhas < 4 && SDL_GetTicks() >= itens[i].tentarEm) {
      itens[i].estado = PENDENTE;
      itens[i].uso = ++relogio;
      if (itens[i].localDireto) {
        (void)enfileirarDecodeSemEspera(i);
      } else {
        int prox = (filaFim + 1) % MAX_FILA;
      if (prox != filaIni) {
          fila[filaFim] = i; filaFim = prox;
          itens[i].filaRedeEm = SDL_GetTicks();
          acordarRede();
        } else {
          itens[i].estado = FALHOU;
        }
      }
    }
    // Failed but will try again: it is art that may still arrive, and the still background
    // of the Saved panel needs to know (see spainel_fundo).
    if (itens[i].falhas < 4) tex_n_falta++;
    SDL_UnlockMutex(mtx);
    return 0;
  }
  if (i >= 0) {
    itens[i].ultimoQuadro = quadroAtual;
    itens[i].lookahead = 0;
    itens[i].ultimoPedido = SDL_GetTicks();
    itens[i].uso = ++relogio;
    if (pedidoArquivo > itens[i].limiteArquivo) itens[i].limiteArquivo = pedidoArquivo;
    if (itens[i].localDireto && itens[i].estado == PENDENTE && !itens[i].naFilaDec)
      (void)enfileirarDecodeSemEspera(i);
    // It marks even whoever is ALREADY in the queue: hero art has usually been requested
    // before, as a row poster, and that is exactly the item that needs to jump the queue now.
    if (urgente && itens[i].estado != PRONTO) {
      if (urgente > itens[i].urgente) {
        printf("[tex-trace] pedido hash=%08lx role=%s limite=%d\n", h,
               urgente > 1 ? "logo" : "hero", limite);
        // DEDUP: the urgent request hitched a ride on an item already on its way (warm-up,
        // prefetch or the row poster). It is not a new download. `aquecido`=1: the variant
        // is already the highlight's one.
        if (itens[i].estado == PENDENTE || itens[i].estado == DECODIFICADO)
          printf("[tex-trace] dedup hash=%08lx role=%s estado=%s aquecido=%d\n", h,
                 urgente > 1 ? "logo" : "hero",
                 itens[i].estado == DECODIFICADO ? "decodificado"
                   : (itens[i].tex ? "promocao" : "em-voo"),
                 itens[i].limiteArquivo >= limite);
      }
      if (urgente > itens[i].urgente) itens[i].urgente = urgente;
    }
    // PROMOTION: the same art can be requested as a poster (960) and then as hero (1920).
    // If the new ceiling is larger and the ready texture ended up smaller than it, it is
    // redone. Otherwise the hero inherits, forever, the small version the card asked for
    // first, and the blur comes back with no visible explanation.
    if (pedidoPalco || limite > itens[i].limite) itens[i].limite = limite;
    if (limite < NV_TEX_MIP_LARG && !pedidoArquivo) itens[i].card = 1;
    // PROMOTION BY THE CEILING ACTUALLY USED, and not by the request.
    //
    // `w < limite` IS NOT ENOUGH: a Cinemeta poster has 250 px of source, and asking for it
    // at 320 redoes the decode only to return the same 250. Pure work, plus grey while it
    // redoes. `fonteW` answers that with the number measured in decode: it is only worth
    // re-decoding if the SOURCE has more pixels than the current texture.
    //
    // And the condition is reevaluated on EVERY request while the texture is below the
    // ceiling. Before, it depended on `limite` rising, and `limite` rose even when the
    // enqueue failed. It was enough for the decode queue to be full in that frame (which,
    // at startup with 32 items in flight, is the common case) for the hero to stay stuck
    // on the poster's thumbnail until the item was evicted. With the 128 MB budget and the
    // on-screen art protected from eviction, "until it is evicted" can mean the whole session.
    //
    // `fonteW` UNKNOWN (0) DOES NOT BLOCK. Promotion is only blocked when it is KNOWN that
    // the source is exhausted: a measured source smaller than or equal to the texture
    // already in hand. Some texture is published by paths that do not go through decode
    // (the GIF frame that goes up GPU->GPU, and any item assembled by hand), and treating
    // "don't know" as "exhausted" would freeze those on the first small version that appeared.
    //
    // WITH A 25% MARGIN, otherwise the promotion becomes the dominant cost of browsing.
    // MEASURED on the C9 on 19/09 (a log with the owner opening a movie): the SAME jpeg
    // decoded at 736 and again at 768 (the focused card is 4% larger), and the same logo
    // at 480, 512 and 640 as the detail's entry animation drew it bigger. Each decode took
    // 300 to 500 ms on this CPU, for a difference the eye does not see at 3 m. The person
    // sees the art "reload" two or three times (the grey between one version and the next).
    // Promote only when the request is at least a quarter larger: the card (928) that
    // becomes hero (1920) still promotes; the focus and the animation do not.
    if (itens[i].estado == PRONTO &&
        ((pedidoPalco && itens[i].w > limite) ||
         (itens[i].tetoUsado < limite &&
          limite >= itens[i].tetoUsado + itens[i].tetoUsado / 4 &&
          (itens[i].fonteW <= 0 || itens[i].fonteW > itens[i].w)))) {
      if (itens[i].localDireto) {
        itens[i].estado = PENDENTE;
        (void)enfileirarDecodeSemEspera(i);
      } else if ((itens[i].estado = PENDENTE, discoDireto(i))) {
        /* from disk, no network */
      } else {
        int prox = (filaFim + 1) % MAX_FILA;
        itens[i].estado = PRONTO;
        if (prox != filaIni) {
          itens[i].estado = PENDENTE;
          fila[filaFim] = i; filaFim = prox;
          itens[i].filaRedeEm = SDL_GetTicks();
          acordarRede();
        }
      }
      // Queue full: nothing to do here. `tetoUsado` stays at the old value, so the next
      // frame's request returns to this same point.
    }
    // THE OLD TEXTURE SERVES DURING THE PROMOTION, when it has at least HALF the requested
    // width. The card that opens at 16:9 and asks for 544 already has the 288 poster:
    // returning 0 here would swap art for grey for a few frames on each focus, and the
    // grey is the "flicker". A new request has tex == 0 and takes the same path as always.
    //
    // The half is the guard against the opposite case: home.c warms the hero file with
    // tex_arquivo, which is a 128 px request. Without the guard, the hero would receive
    // that thumbnail stretched to 1920, a full-screen blur for ~100 ms at each swap,
    // instead of waiting for the large one, which its crossfade already knows how to do.
    saida = (itens[i].estado == PRONTO || itens[i].w * 2 >= limite || aceitaMenor)
              ? itens[i].tex : 0;
    // A larger Current/Detail cache entry must finish resizing before Stage uses it.
    if (pedidoPalco && itens[i].w > limite) saida = 0;
  } else {
    // Casa (2026-12-15): evicted art asked again within ~5 s = a visible reload (see voltaHash).
    if (quadroAtual - voltaJanela > 180) { voltaJanela = quadroAtual; voltaLogs = 0; }
    for (int v = 0; v < NV_TEX_VOLTA_N && voltaLogs < 16; v++)
      if (voltaHash[v] == h && voltaQuadro[v] && quadroAtual - voltaQuadro[v] < 300) {
        printf("[tex-volta] hash=%08lx despejada ha %lu quadros lim=%d usados=%ldMB lim=%ldMB\n", h,
               quadroAtual - voltaQuadro[v], limite, bytesUsados >> 20, limiteBytes() >> 20);
        voltaQuadro[v] = 0; voltaLogs++;
        break;
      }
    int novo = slotLivre();
    if (novo >= 0) {
      // A new slot inherits no bytes from anyone (see desistir): whatever is in `bruto`
      // belongs to another path, and decode would prefer it to the file.
      soltarBruto(&itens[novo]);
      strncpy(itens[novo].caminho, caminho, sizeof itens[novo].caminho - 1);
      itens[novo].hash = h;
      itens[novo].limite = limite;
      itens[novo].card = limite < NV_TEX_MIP_LARG && !pedidoArquivo;
      itens[novo].limiteTamanho = 0;
      itens[novo].limiteArquivo = pedidoArquivo;
      itens[novo].estado = PENDENTE;
      itens[novo].uso = ++relogio;
      itens[novo].ultimoQuadro = quadroAtual;
      itens[novo].ultimoPedido = SDL_GetTicks();
      itens[novo].urgente = urgente;
      itens[novo].logo = pedidoLogo;   // Casa (2026-12-18): see apararMargemLogo
      itens[novo].passageiro = passageiro || pedidoFora == 3 ? 1 : 0;
      itens[novo].localDireto = caminhoLocal(caminho);
      if (itens[novo].localDireto) {
        // A full queue does not turn a local path into a network wait, nor freeze the UI.
        // The PENDENTE state will be requeued on the next request.
        (void)enfileirarDecodeSemEspera(novo);
      } else if (discoDireto(novo)) {
        /* from disk, no network */
      } else {
        int prox = (filaFim + 1) % MAX_FILA;
        if (prox != filaIni) {
          fila[filaFim] = novo; filaFim = prox;
          itens[novo].filaRedeEm = SDL_GetTicks();
          if (urgente)
            printf("[tex-trace] pedido hash=%08lx role=%s limite=%d\n", h,
                   urgente > 1 ? "logo" : "hero", limite);
          acordarRede();
        }
        else { itens[novo].estado = VAZIO; itens[novo].caminho[0] = 0; } // fila cheia
      }
    }
  }
  if (!saida) tex_n_falta++;
  SDL_UnlockMutex(mtx);
  return saida;
}

GLuint tex_obter(const char *caminho) {
  return tex_obter_limite(caminho, NV_TEX_LARG_MAX, 0, 0);
}

// Decode ceiling from the DRAWING width. Shared by tex_obter_larg and
// tex_obter_passageira, so that the same file requested by both paths falls under the
// same ceiling and is not promoted for nothing.
static int capDeLargura(float largLayout) {
  int cap;
  // Convert layer coordinates to output pixels before choosing URL/decode size.
  // Keep layer scale out of escalaBuf: it must not inflate the byte budget.
  cap = (int)(largLayout * gfx_escala() * escalaBuf * folgaDaQualidade() + 0.5f);
  // Rounds to a multiple of 32: without this, each drawing width becomes its own
  // ceiling, and the same art requested from two places a few pixels apart was promoted
  // and RE-DECODED with no visible gain.
  cap = ((cap + 31) / 32) * 32;
  if (cap < 128) cap = 128;
  if (cap > tetoDoHeroi()) cap = tetoDoHeroi();
  return cap;
}

void tex_cache_marcar_larg(int grupo, const char *url, float largLayout,
                           int essencial, int emUso) {
  char urlReal[NV_TEX_URL_MAX];
  int cap = largLayout <= 1.0f ? NV_TEX_LARG_MAX : capDeLargura(largLayout);
  int variante = NV_CACHE_ARTE_MEDIUM;
  if (!url || !*url) return;
  snprintf(urlReal, sizeof urlReal, "%s", url);
#ifdef __EMSCRIPTEN__
  if (arte_tamanho_fundo_pequeno(cap, qualidadeImg == 2)) {
    variante = NV_CACHE_ARTE_SMALL;
    const char *m = strstr(url, "images.metahub.space/background/medium/");
    if (m) {
      snprintf(urlReal, sizeof urlReal, "%.*simages.metahub.space/background/small/%s",
               (int)(m - url), url,
               m + strlen("images.metahub.space/background/medium/"));
    }
  }
#endif
  cachearte_marcar_grupo(grupo, urlReal, variante, essencial, emUso);
}

GLuint tex_obter_larg(const char *caminho, float largLayout) {
  int cap;
  if (largLayout <= 1.0f) return tex_obter(caminho);
  cap = capDeLargura(largLayout);
  // Full screen jumps the queue; a row card does not (see `urgente` in Item).
  return tex_obter_limite(caminho, cap, cap > NV_TEX_LARG_MAX, 0);
}

int tex_lookahead_parado(TexLookahead *s, float scroll) {
  float delta = scroll - s->scroll;
  if (!s->quadro || fabsf(delta) > 0.25f || s->quadro + 1 != quadroAtual) {
    s->parados = 0;
    if (fabsf(delta) > 0.25f) s->direcao = delta > 0 ? 1 : -1;
  } else if (s->parados < 2) s->parados++;
  s->scroll = scroll; s->quadro = quadroAtual;
  return s->parados >= 2;
}

// MOVING VERSION of the lookahead. At rest the window does not change, and the
// neighborhood is covered by the path above. While scrolling, though, "at rest" never
// fires (the position changes every frame), and the edge that ENTERS is what needs
// art: if it is only requested when it appears, the person sees the skeleton (the
// report of the poster that "loads in front of me"). Returns the scroll sign (+1/-1)
// once per frame per caller; 0 = no direction, or already used this frame. The caller
// translates the sign into the next card at the edge and requests it
// (tex_lookahead_pedir, which while moving does not wait for an empty queue).
int tex_lookahead_mover(TexLookahead *s) {
  if (s->quadro == quadroAtual) return 0;
  s->quadro = quadroAtual;
  return gradeRolDir > 0.0f ? 1 : gradeRolDir < 0.0f ? -1 : 0;
}

// Casa (2026-12-18): set only for the duration of tex_lookahead_pedir_mov: the moving gate below applies to the row's
// prefetch ahead of the movement, not to the other speculative callers (neighbours, rows above and below, the library).
static int pedidoMov;
int tex_lookahead_pedir(const char *caminho, float largura) {
  static unsigned long pedidoQuadro;
  const int mov = pedidoMov && gradeMovendo;
  // While moving, one request every TWO frames: whoever enters the window is demand, not
  // speculation, and waiting for rest is the defect to correct.
  if (!mtx || !caminho || !*caminho ||
      (pedidoQuadro &&
       quadroAtual - pedidoQuadro < (gradeMovendo ? 2u : 1u))) return 0;
  SDL_LockMutex(mtx);
  int i = acharIndice(caminho, hashCaminho(caminho));
  // It does not promote nor evict art to speculate. "In flight" includes work that the
  // consumers have already taken off the queues but have not yet published.
  int livre = 0, adiante = 0;
  for (int j = 0; j < nMax; j++) {
    if (itens[j].estado == VAZIO) livre++;
    if (itens[j].lookahead) adiante++;
  }
  // At rest: it only speculates with an idle cache (it never delays demand). MOVING:
  // demand always exists (the queues never empty), so the criterion is just not to
  // saturate the slots or the memory. The art requested will be demand right after, and
  // it enters already at the right width.
  // Casa (2026-12-18): MOVING, the cache usually lives full (Mi Box, Opera: every slot taken, budget past 3/4), so
  // the prefetch never ran and fast scrolling showed grey cards for ~3 s. While the row runs, the card about to enter
  // is near-certain demand: it may take the slot of COLD art (slotLivre -> despejar: never resident, hot or warm art)
  // even with the budget at its ceiling (podar() after the upload trims cold art back under it; at most 1/16 over while
  // nothing cold is left). The ceiling stays the memory limit. It keeps room in flight for the demand.
  int pode = i < 0 && (livre > 0 || mov) && adiante < 30 &&
             !pressaoAtiva() && bytesUsados < (mov ? orcamento + orcamento / 16 : orcamento * 3 / 4) &&
             (mov ? emVoo() < (nMax / 3 - 2 < 4 ? nMax / 3 - 2 : 4)   // Android's slotLivre stops at 8: 4 stay for demand
                 : gradeMovendo ? emVoo() < nMax / 3 - 2
                           // Casa (2026-12-12): empty queues, but up to two in flight: waiting for
                           // zero let only one landscape in five arrive before its card opened.
                           : (emVoo() < 3 && filaIni == filaFim && decIni == decFim));
  SDL_UnlockMutex(mtx);
  if (!pode) return 0;
  pedidoQuadro = quadroAtual;
  // The request is SPECULATIVE by definition: the `pedidoFora` mark that the drawing
  // left on the last card must not apply to it, otherwise the prefetch itself would be refused.
  int foraAntes = pedidoFora; pedidoFora = 0;
  (void)tex_obter_larg(caminho, largura);
  pedidoFora = foraAntes;
  SDL_LockMutex(mtx);
  i = acharIndice(caminho, hashCaminho(caminho));
  if (i >= 0) {
    itens[i].lookahead = 1;
    itens[i].ultimoQuadro = 0; // does not count as a visible/hot card
    itens[i].adianteQuadro = mov ? quadroAtual : 0;
  }
  SDL_UnlockMutex(mtx);
  return 1;
}
int tex_lookahead_pedir_mov(const char *caminho, float largura) {
  int r;
  pedidoMov = 1;
  r = tex_lookahead_pedir(caminho, largura);
  pedidoMov = 0;
  return r;
}

// Casa (2026-12-18): WHOLE SHORT ROW. Scrolling Continue watching fast on the Mi Box still showed grey cards: the
// moving prefetch only reaches a few cards ahead and the decode/upload cannot keep up at full speed. A row of a few
// dozen cards costs little enough to load whole at the card's width while the person reads it: one request per frame,
// at most two decodes in flight (demand keeps the rest of the slots), never past the budget, and no promotion
// or eviction of art in use (slotLivre only takes empty or cold slots). The cards stay resident through
// homeResidencia while the row has the focus; when it loses it they are ordinary art again.
int tex_precarga_fila(const char *caminho, float largura) {
  static unsigned long pedidoQuadro;
  int i, pode;
  if (!mtx) return 0;
  if (!caminho || !*caminho) return -1;   // a card without art must not stop the cards beyond it
  SDL_LockMutex(mtx);
  i = acharIndice(caminho, hashCaminho(caminho));
  if (i >= 0 && itens[i].estado != FALHOU) { SDL_UnlockMutex(mtx); return -1; }
  // Up to the budget, not 3/4 of it: on the Mi Box the cache usually lives past 3/4 with cold art, and slotLivre
  // replaces that cold art (never resident, hot or warm art); podar() trims back under the ceiling after the upload.
  pode = i < 0 && pedidoQuadro != quadroAtual && !pressaoAtiva() && pressaoPlay == 100 &&
         bytesUsados < orcamento && emVoo() < 2;
  SDL_UnlockMutex(mtx);
  if (i >= 0) return -1;   // failed art: its own backoff retries it, the row goes on
  if (!pode) return 0;
  pedidoQuadro = quadroAtual;
  { int foraAntes = pedidoFora; pedidoFora = 0;
    (void)tex_obter_larg(caminho, largura);
    pedidoFora = foraAntes; }
  SDL_LockMutex(mtx);
  i = acharIndice(caminho, hashCaminho(caminho));
  if (i >= 0) itens[i].ultimoQuadro = 0;   // not a visible/hot card yet
  SDL_UnlockMutex(mtx);
  return 1;
}

// Like tex_obter_larg, but DELIVERS WHAT ALREADY EXISTS: if the file was decoded
// smaller (the card's logo when opened, ~370 px) and the request is larger, the small
// texture comes back right away, enlarged, while the large one is reprocessed, instead
// of a hole until it arrives. For art that is the same in two places (the title logo
// on the card and in the detail).
GLuint tex_obter_larg_qualquer(const char *caminho, float largLayout) {
  GLuint t;
  aceitaMenor = 1;
  t = tex_obter_larg(caminho, largLayout);
  aceitaMenor = 0;
  return t;
}

// TITLE LOGO: a PNG of tens of KB that the person waits for next to the name.
// MEASURED on the C9 (logcat of 04/10): the network queue is FIFO, and the logo,
// requested as card art, waited 0.5 to 0.85 s behind posters and row backgrounds
// (fila-rede wait=..., urgente=0) before starting to download. The decode (two
// threads, 3840x2160 backgrounds at 300-500 ms) is the same queue. Level 2 jumps both.
GLuint tex_obter_logo_larg(const char *caminho, float largLayout) {
  GLuint t;
  pedidoLogo = 1;
  t = tex_obter_larg(caminho, largLayout);
  pedidoLogo = 0;
  return t;
}

GLuint tex_obter_logo_larg_qualquer(const char *caminho, float largLayout) {
  GLuint t;
  pedidoLogo = 1;
  t = tex_obter_larg_qualquer(caminho, largLayout);
  pedidoLogo = 0;
  return t;
}

GLuint tex_obter_passageira(const char *caminho, float largLayout) {
  int cap = largLayout <= 1.0f ? NV_TEX_LARG_MAX : capDeLargura(largLayout);
  return tex_obter_limite(caminho, cap, 0, 1);
}

// Art that fills the whole screen: the home hero, the detail backdrop and the player's
// art. 1920 is the width of the panel: asking for more would only spend memory, and
// asking for less means enlarging later.
GLuint tex_obter_hero(const char *caminho) {
  return tex_obter_limite(caminho, tetoDoHeroi(), 1, 0);
}

GLuint tex_obter_palco(const char *caminho) {
  int cap = tetoDoHeroi();
  pedidoPalco = 1;
  GLuint t = tex_obter_limite(caminho, cap < 1280 ? cap : 1280, 1, 0);
  pedidoPalco = 0;
  return t;
}

// THE SAME HERO, WITHOUT JUMPING THE QUEUE: the carousel's neighbor that is not yet in
// scene. Same ceiling and same item as tex_obter_hero (its arrival promotes the request
// to urgent, and tirarFila pulls it forward). It only does not take the place of
// whoever is already waiting as full screen.
GLuint tex_obter_hero_quente(const char *caminho) {
  return tex_obter_limite(caminho, tetoDoHeroi(), 0, 0);
}

// THE FILE, and not the texture. See the note in tex_cache.h.
//
// EVERYTHING HERE IS REUSE, on purpose. The download, the stable URL name, the atomic
// write to .parcial, the signature check, the backoff on failure and the deduplication
// already exist in garantirLocal and in the network thread. Writing a second download
// alongside them would repeat six defects already fixed. The only cost is the texture
// of ONE frame that decode produces as a bonus, requested here with the smallest
// possible ceiling: the LRU evicts it like any other.
//
// KNOWN LIMIT, on the Tizen target: past NV_CACHE_DISCO_MAX the decode thread DELETES
// the cache file right after decoding (see the long note further down, about MEMFS).
// When that happens, this function never finds the file and returns NULL forever: the
// poster stays still, which is today's behavior. It does not become a download loop:
// the item is already READY, and the request below only touches the LRU.
const char *tex_arquivo(const char *url) {
  static char local[600];
  FILE *f;
  long n = 0;
  if (!url || !*url) return NULL;
  // It is already a file: this is the case of the package folders, whose path comes from disk.
  if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) return url;
  if (!dirCache[0]) return NULL;
  nomeDeCache(url, local, sizeof local);
  f = fopen(local, "rb");
  if (f) { fseek(f, 0, SEEK_END); n = ftell(f); fclose(f); }
  // Same floor as garantirLocal: below this it is an error page, not a file.
  if (n > 512) return local;
  // THE FILE VANISHED, BUT IT WAS A GIF (#141): the "known limit" in the note above.
  // Pruning (podarCacheDisco) deletes the file, and the item stays READY with the texture
  // of a frame. The request further down would only touch the LRU, and the poster would
  // stay still forever. It requests the file again ONCE per item (rebaixouGif): what just
  // arrived is the newest in the folder, and pruning deletes from the oldest, so it stays.
  // The old texture stays on screen during the download (the same promotion rule as in
  // tex_obter_limite).
  if (mtx) {
    unsigned long h = hashCaminho(url);
    int i;
    BUSCA_MEDIDA(i, url, h);
    if (i >= 0 && itens[i].estado == PRONTO && itens[i].temMagica &&
        !memcmp(itens[i].magica, "GIF8", 4) && !itens[i].rebaixouGif &&
        !itens[i].naFilaDec && !itens[i].localDireto) {
      int prox = (filaFim + 1) % MAX_FILA;
      if (prox != filaIni) {
        itens[i].rebaixouGif = 1;
        itens[i].estado = PENDENTE;
        fila[filaFim] = i; filaFim = prox;
        itens[i].filaRedeEm = SDL_GetTicks();
        acordarRede();
        printf("[tex] GIF saiu do cache de disco (poda): pedindo o arquivo de novo, uma vez\n");
        fflush(stdout);
      }
    }
    SDL_UnlockMutex(mtx);
  }
  // 128 is the MINIMUM ceiling that tex_obter_limite accepts on the normal path. What
  // matters is the side effect, which is the file on disk.
  pedidoArquivo = tetoDoHeroi();
  tex_obter_limite(url, 128, 0, 0);
  pedidoArquivo = 0;
  return NULL;
}

int tex_cores(const char *caminho, unsigned char out[16*16*4]) {
  int tem = 0;
  if (!mtx || !caminho) return 0;
  SDL_LockMutex(mtx);
  for (int i = 0; i < nMax; i++) if (!strcmp(itens[i].caminho, caminho) &&
      (itens[i].estado == PRONTO || itens[i].estado == DECODIFICADO)) {
    memcpy(out, itens[i].cores, sizeof itens[i].cores); tem = 1; break;
  }
  SDL_UnlockMutex(mtx);
  return tem;
}

void tex_publicar_paleta(const char *caminho) {
  CorvivaPaleta pal;
  int i, tem = 0;
  if (!mtx || !caminho || !*caminho || corviva_paleta(caminho, &pal)) return;
  BUSCA_MEDIDA(i, caminho, hashCaminho(caminho));
  if (i >= 0 && (itens[i].estado == DECODIFICADO || itens[i].estado == PRONTO)) {
    pal = itens[i].paleta;
    tem = 1;
  }
  SDL_UnlockMutex(mtx);
  if (tem) corviva_anotar(caminho, &pal);
}

int tex_magica(const char *caminho, unsigned char magica[4]) {
  int tem = 0, i;
  unsigned long h;
  if (!caminho || !*caminho || !mtx) return 0;
  h = hashCaminho(caminho);
  BUSCA_MEDIDA(i, caminho, h);
  if (i >= 0 && itens[i].temMagica) { memcpy(magica, itens[i].magica, 4); tem = 1; }
  SDL_UnlockMutex(mtx);
  return tem;
}

int tex_falhou(const char *caminho) {
  int falhou = 0;
  unsigned long h;
  int i;
  if (!caminho || !*caminho) return 0;
  h = hashCaminho(caminho);
  BUSCA_MEDIDA(i, caminho, h);
  if (i >= 0) falhou = (itens[i].estado == FALHOU);
  SDL_UnlockMutex(mtx);
  return falhou;
}

int tex_largura_fonte(const char *caminho) {
  int w = 0, i;
  unsigned long h;
  if (!caminho || !*caminho) return 0;
  h = hashCaminho(caminho);
  BUSCA_MEDIDA(i, caminho, h);
  // Casa (05/12/2026): only the true source width. A reduced variant has
  // fonteW = 0 and its decoded width says nothing about the original, so it
  // reads as unknown (0) instead of "small".
  if (i >= 0 && itens[i].tex) w = itens[i].fonteW > 0 ? itens[i].fonteW : 0;
  SDL_UnlockMutex(mtx);
  return w;
}

float tex_aspecto(const char *caminho) {
  if (!caminho || !*caminho) return 0.0f;
  float a = 0.0f;
  unsigned long h = hashCaminho(caminho);
  int i; BUSCA_MEDIDA(i, caminho, h);
  if (i >= 0 && itens[i].tex && itens[i].h > 0)
    a = (float)itens[i].w / (float)itens[i].h;
  SDL_UnlockMutex(mtx);
  return a;
}

int tex_opaca(const char *caminho) {
  int r = 0;
  unsigned long h;
  int i;
  if (!caminho || !*caminho) return 0;
  h = hashCaminho(caminho);
  BUSCA_MEDIDA(i, caminho, h);
  if (i >= 0 && itens[i].tex) r = itens[i].opaca;
  SDL_UnlockMutex(mtx);
  return r;
}

int tex_luminancia(const char *caminho) {
  int r = -1;
  unsigned long h;
  int i;
  if (!caminho || !*caminho) return -1;
  h = hashCaminho(caminho);
  BUSCA_MEDIDA(i, caminho, h);
  if (i >= 0 && itens[i].tex) r = itens[i].lum;
  SDL_UnlockMutex(mtx);
  return r;
}

int tex_cor_fundo(const char *caminho, float *r, float *g, float *b) {
  int ok = 0;
  unsigned long h;
  int i;
  if (!caminho || !*caminho) return 0;
  h = hashCaminho(caminho);
  BUSCA_MEDIDA(i, caminho, h);
  if (i >= 0 && itens[i].tex) {
    if (itens[i].corR >= 0) {
      if (r) *r = itens[i].corR / 255.0f;
      if (g) *g = itens[i].corG / 255.0f;
      if (b) *b = itens[i].corB / 255.0f;
      ok = 1;
    } else if (itens[i].corR == -2) ok = 2;
  }
  SDL_UnlockMutex(mtx);
  return ok;
}

int tex_logo_tom_unico(const char *caminho) {
  int r = -1;
  unsigned long h;
  int i;
  if (!caminho || !*caminho) return -1;
  h = hashCaminho(caminho);
  BUSCA_MEDIDA(i, caminho, h);
  if (i >= 0 && itens[i].tex && itens[i].desvio1 > 0)
    r = (itens[i].desvio1 - 1) <= NV_LOGO_TOM_UNICO_DESVIO;
  SDL_UnlockMutex(mtx);
  return r;
}

int tex_marca_escura(const char *caminho) {
  int r = 0;
  unsigned long h;
  int i;
  if (!caminho || !*caminho) return 0;
  h = hashCaminho(caminho);
  BUSCA_MEDIDA(i, caminho, h);
  // lum < 0 means "not measured yet": it answers NO, so as not to tint art that is
  // still coming. Erring on the side of not touching it.
  if (i >= 0 && itens[i].tex && itens[i].lum >= 0)
    // Casa (2026-12-12): a dark logo with its own white parts (Dune: white letters, black disc)
    // reads by itself; tinting the silhouette turned the disc into a blank white ball.
    r = (itens[i].lum < NV_LOGO_LUM_MIN && itens[i].croma < NV_LOGO_CROMA_MAX &&
         itens[i].desvio1 - 1 <= NV_LOGO_DOIS_TONS_DESVIO);
  SDL_UnlockMutex(mtx);
  return r;
}

int    tex_upl_n;
long   tex_upl_bytes;

// UPLOAD IN BANDS (05/10/2026, B3). Texture above NV_TEX_FAIXA_BYTES goes up in
// pieces of rows, one frame budget at a time, instead of in a single glTexImage2D.
//
// MEASURED on the C9 (logs of 04 and 05/10, read): the 1920x1080 hero (8.3 MB) costs
// gl_ms 14-58 per upload (p50 ~21). 38 hero uploads were recorded, each one a whole
// lost frame (or two) on the drawing thread, and the rest of the cost shows up in the
// glClear of the next frame. The 4 ms per-frame budget (NV_TEX_UPLOAD_BUDGET_MS) never
// worked for it: the first upload of the frame always passes, and it was a single upload.
//
// With 2 MB bands, the same hero becomes 4 pieces of ~270 rows. The texture is only
// PUBLISHED (READY) when the last band goes up. Until then, whoever draws sees what it
// already saw (the grey/crossfade, or the smaller version on promotion), never a half
// texture. On a fast device the loop below uploads several bands in the same frame,
// while the budget allows, and nothing changes. The surface stays on the item (`sup`)
// during the upload, so tex_novo_quadro does not treat it as an obsolete request, and
// no other path touches a DECODED item.
#define NV_TEX_FAIXA_BYTES ((long)cachePerfil().uploadKiB * 1024)
// Trace of the band upload: the same numbers as upload-total.
static Uint32 uplEm, uplGlMs, uplFila;
static char uplPath[512];

// A failed allocation/stripe/mipmap is not publishable. Keep the old artwork
// on promotion; first uploads use the existing failure backoff.
static int envioFalhou(int alvo, GLuint t, SDL_Surface *sup) {
  GLenum erro = glGetError();
  if (erro == GL_NO_ERROR) return 0;
  printf("[tex] upload failed hash=%08lx GL=%#x; keeping previous artwork\n",
         hashCaminho(itens[alvo].caminho), (unsigned)erro);
  while (glGetError() != GL_NO_ERROR) { }
  gfx_tex_esquecer(t);
  gfx_tex_esquecer(0);  // upload binds bypass gfx_rect, including failed uploads
  glDeleteTextures(1, &t);
  if (uplIdx == alvo) {
    uplTex = 0; uplIdx = -1; uplSup = NULL; uplY = 0; uplNiveis = 0;
  }
  SDL_LockMutex(mtx);
  if (itens[alvo].sup == sup) itens[alvo].sup = NULL;
  if (itens[alvo].tex) desistir(alvo);
  else {
    itens[alvo].estado = FALHOU;
    itens[alvo].urgente = 0;
    itens[alvo].falhas++;
    itens[alvo].tentarEm = SDL_GetTicks() +
        (itens[alvo].falhas == 1 ? 2000 : (itens[alvo].falhas == 2 ? 10000 : 60000));
  }
  SDL_UnlockMutex(mtx);
  liberarSup(sup);
  return 1;
}

// Publishes the texture `t` (with all its pixels) to the item `alvo`. Called without
// the lock; `sup` has already left the item.
static int publicarEnvio(int alvo, GLuint t, SDL_Surface *sup, Uint32 uploadEm,
                          Uint32 glMs, Uint32 filaWait, const char *uploadPath) {
    // Mipmaps serve two things: reducing jaggies when art appears smaller than the
    // original, and, the reason they came in just now, allowing the blurred background
    // of the detail page. In GLES2 there is no cheap blur; sampling a small level of the
    // pyramid with a bias is the blur.
    // MIPMAP ONLY FOR WHAT SHRINKS ON SCREEN. The pyramid costs +33% GPU memory over the
    // texture, and `bytesUsados` does NOT count it. With the budget at 96 MB, real usage
    // came close to 128 MB, and the driver was what decided what to evict.
    //
    // Full-screen art (hero, backdrop) is drawn 1:1 or ENLARGED: the smaller level of the
    // pyramid is never sampled, so there the pyramid is pure cost. The cards, yes, appear
    // smaller than the decoded size and need it.
    //
    // Without a mipmap the filter MUST be GL_LINEAR: with MIPMAP_NEAREST on a texture
    // without a pyramid, sampling is undefined and the texture comes out BLACK.
    // temPiramide() is the single source of this decision: the byte accounting uses the
    // same function, so charging and generation never diverge.
  int comMip = temPiramide(sup->w, sup->h, itens[alvo].card);
#ifdef __EMSCRIPTEN__
  // WEBGL 1 REFUSES MIPMAP ON A NON-POWER-OF-TWO TEXTURE, and the price is the BLACK
  // card. glGenerateMipmap on an NPOT returns GL_INVALID_OPERATION and generates no
  // pyramid at all. The MIN_FILTER right below still asks for GL_LINEAR_MIPMAP_NEAREST,
  // the texture stays INCOMPLETE, and an incomplete texture samples black. There is no
  // error in C and no error in the app's log. The only clue is in the browser console,
  // "GL_INVALID_OPERATION: glGenerateMipmap: The texture is a non-power-of-two texture",
  // which the owner was the one to open and see.
  //
  // On webOS this WORKS, because the Mali driver exposes OES_texture_npot, which lifts
  // the restriction. WebGL 1 does not expose that extension at all. That is why the guard
  // applies only to the Emscripten target: changing the behavior on the LG would cost the
  // NPOT art's pyramid there, which today serves the blur of the detail page and has no
  // defect at all.
  //
  // Consistent with what the comment above already warned: "without a mipmap the filter
  // MUST be GL_LINEAR". Accepted consequence: on Tizen the NPOT art has no pyramid, so
  // the detail page's blur is weaker there.
  { int lp = (sup->w > 0) && ((sup->w & (sup->w - 1)) == 0);
    int ap = (sup->h > 0) && ((sup->h & (sup->h - 1)) == 0);
    if (!lp || !ap) comMip = 0; }
#endif
  // CPU mip allocation failure must not schedule GPU generation on the
  // render thread. A linear base texture remains complete and usable.
  if (comMip && mipCpuAtivo() && !sup->userdata) comMip = 0;
  if (envioFalhou(alvo, t, sup)) return 0;
  Uint32 mipEm = SDL_GetTicks();
  glBindTexture(GL_TEXTURE_2D, t);
  // CPU-built levels (tex_piramide_cpu) were already uploaded in tex_bombear: the driver
  // generates nothing. Without them, the usual glGenerateMipmap.
  if (comMip && !sup->userdata) glGenerateMipmap(GL_TEXTURE_2D);
  // MIPMAP_NEAREST and not _LINEAR: trilinear reads TWO pyramid levels per sample, and on
  // this GPU that doubles the texture cost on every pixel of every card. The visual
  // difference is a step at the transition between levels, which would only show up in
  // a continuous zoom animation, and the app does not do that.
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                  comMip ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);  // the upload bind went outside gfx_rect
  if (envioFalhou(alvo, t, sup)) return 0;
  Uint32 mipMs = SDL_GetTicks() - mipEm;
  Uint32 warmEm = SDL_GetTicks();
  gfx_tex_aquecer(t);
  if (envioFalhou(alvo, t, sup)) return 0;
  Uint32 warmMs = SDL_GetTicks() - warmEm;
  if (glMs >= NV_TEX_TRACE_UPLOAD_MS || mipMs >= NV_TEX_TRACE_UPLOAD_MS ||
      warmMs >= NV_TEX_TRACE_UPLOAD_MS)
    printf("[tex-trace] upload-stages hash=%08lx pixels_ms=%u mip_ms=%u warm_ms=%u\n",
           hashCaminho(uploadPath), (unsigned)glMs, (unsigned)mipMs, (unsigned)warmMs);
  glMs += SDL_GetTicks() - mipEm;

  SDL_LockMutex(mtx);
    // LEAKED PROMOTION. When the same art is requested with a larger ceiling (a poster at
    // 288 and then the hero at 1920), the item goes back to PENDING and passes through here
    // again. This line overwrote `tex` WITHOUT deleting the old texture, and ADDED the new
    // bytes without subtracting the old ones.
    //
    // Two consequences, both silent: an orphaned texture stayed on the GPU at each
    // promotion, and `bytesUsados` only grew, with phantom bytes. With the budget inflated,
    // podar() started evicting earlier and earlier, even evicting art that was on screen,
    // one frame after it went up. It was one more source of "the poster disappears".
  if (itens[alvo].tex) {
    gfx_tex_esquecer(itens[alvo].tex);
    glDeleteTextures(1, &itens[alvo].tex);
    bytesUsados -= bytesTextura(&itens[alvo]);
    if (bytesUsados < 0) bytesUsados = 0;
  }
  int logoPedido = itens[alvo].urgente == 2;
  itens[alvo].tex = t; itens[alvo].w = sup->w; itens[alvo].h = sup->h;
  itens[alvo].mip = comMip;
  itens[alvo].estado = PRONTO;
  itens[alvo].urgente = 0;
  itens[alvo].falhas = 0;
  bytesUsados += bytesTextura(&itens[alvo]);
  podar();
  SDL_UnlockMutex(mtx);
  { long uploadBytes = (long)sup->w * sup->h * 4;
    Uint32 uploadMs = SDL_GetTicks() - uploadEm;
    liberarSup(sup);
    if (logoPedido || uploadMs >= NV_TEX_TRACE_UPLOAD_MS || glMs >= NV_TEX_TRACE_UPLOAD_MS)
      printf("[tex-trace] upload-total hash=%08lx total_ms=%u gl_ms=%u bytes=%ld mip=%d queue=%u\n",
             hashCaminho(uploadPath), (unsigned)uploadMs, (unsigned)glMs,
             uploadBytes, comMip, (unsigned)filaWait); }
  return 1;
}

// Conservative initial costs of the plx research (ms). The worst observed in this GL
// context, including mip and warm-up, only grows during the session.
static double uplPiorMs[3] = { 2.5, 1.0, 6.0 }; // cartaz, logo, residencia SOLO
static void medirEnvio(int classe, Uint64 inicio) {
  double ms = (SDL_GetPerformanceCounter() - inicio) * 1000.0 /
              SDL_GetPerformanceFrequency();
  if (ms > uplPiorMs[classe]) uplPiorMs[classe] = ms;
}

static void uplAbortar(void) {
  if (uplTex) glDeleteTextures(1, &uplTex);
  uplTex = 0; uplIdx = -1; uplSup = NULL; uplY = 0; uplNiveis = 0;
}

int tex_bombear(int max_por_quadro) {
  // Bind once for standalone cache users too; never create a shared GL worker.
  if (!uploadThread) {
    uploadThread = SDL_ThreadID(); uploadContext = SDL_GL_GetCurrentContext();
  }
  if (SDL_ThreadID() != uploadThread || !uploadContext ||
      SDL_GL_GetCurrentContext() != uploadContext) return 0;
  int subiu = 0, trabalhou = 0, porClasse[3] = {0};
  unsigned char blocked[MAX_ITENS_ABS] = {0};
  // ONE LINE PER SESSION with the pyramid path and the GPU: it is what separates, in a
  // user's log, "garbage with mip=gpu" from "garbage with mip=cpu".
  { static int logado;
    if (!logado) {
      const char *r = (const char *)glGetString(GL_RENDERER);
      const char *v = (const char *)glGetString(GL_VERSION);
      logado = 1;
      printf("[tex] mip=%s GL_RENDERER=%s GL_VERSION=%s\n",
             mipCpuAtivo() ? "cpu" : "gpu", r ? r : "?", v ? v : "?");
      fflush(stdout);
    } }
  Uint64 inicio = SDL_GetPerformanceCounter();
  double freq = (double)SDL_GetPerformanceFrequency();
  // Casa (2026-12-18): scrolling a row fast on the Mi Box held 56-57 fps: frames that took up to three uploads (5 ms
  // budget, plus the mip and the driver's copy that lands in the next glClear) went past 16.7 ms. While a row runs,
  // ONE upload per frame, a 3 ms budget and half-size bands: 60 uploads a second still outrun the cards that enter,
  // and the short focused row is loaded before the scroll anyway (tex_precarga_fila).
  const int rolando = movQuadro && quadroAtual - movQuadro <= 2;
  const double orcMs = rolando && NV_TEX_UPLOAD_BUDGET_MS > 3 ? 3.0 : (double)NV_TEX_UPLOAD_BUDGET_MS;
  if (rolando && max_por_quadro > 1) max_por_quadro = 1;
  for (int passo = 0; passo < max_por_quadro + nMax + 16; passo++) {
    if (trabalhou &&
        (double)(SDL_GetPerformanceCounter() - inicio) * 1000.0 / freq >= orcMs)
      break;
    if (subiu >= max_por_quadro) break;

    // 1. Ha um envio em faixas em curso: a proxima faixa.
    if (uplIdx >= 0) {
      if (trabalhou) break;  // residencia ocupa o quadro sozinha
      Uint64 passoEm = SDL_GetPerformanceCounter();
      int ok, alvo = uplIdx;
      if (SDL_TryLockMutex(mtx) != 0) break;
      ok = itens[alvo].estado == DECODIFICADO && itens[alvo].sup == uplSup &&
           !strcmp(itens[alvo].caminho, uplPath);
      SDL_UnlockMutex(mtx);
      if (!ok) { uplAbortar(); continue; }
      { SDL_Surface *sup = uplSup;
        int linhas = (int)(NV_TEX_FAIXA_BYTES / ((long)sup->w * (rolando ? 8 : 4)));   // Casa (2026-12-18): half bands while scrolling
        Uint32 em = SDL_GetTicks();
        if (linhas < 16) linhas = 16;
        // Attribute errors to this upload, not the preceding render frame.
        while (glGetError() != GL_NO_ERROR) { }
        glBindTexture(GL_TEXTURE_2D, uplTex);
        if (uplY < sup->h) {
          if (uplY + linhas > sup->h) linhas = sup->h - uplY;
          glTexSubImage2D(GL_TEXTURE_2D, 0, 0, uplY, sup->w, linhas, GL_RGBA, GL_UNSIGNED_BYTE,
                          (const unsigned char *)sup->pixels + (size_t)uplY * sup->pitch);
          tex_upl_bytes += (long)sup->w * linhas * 4;
          uplY += linhas;
        } else {
          // CPU pyramid levels: a step of their own after the last band, so that they enter the
          // same per-frame budget (added together, a third of level 0).
          tex_upl_bytes += subirNiveis(sup);
        }
        gfx_tex_esquecer(0);
        if (envioFalhou(alvo, uplTex, sup)) { trabalhou = 1; break; }
        uplGlMs += SDL_GetTicks() - em;
        trabalhou = 1;
        if (uplY < sup->h) { medirEnvio(2, passoEm); break; }
        if (sup->userdata && !uplNiveis) { uplNiveis = 1; medirEnvio(2, passoEm); break; }
        // Ultima faixa: a textura esta inteira, publica.
        { GLuint t = uplTex;
          SDL_LockMutex(mtx);
          itens[alvo].sup = NULL;
          SDL_UnlockMutex(mtx);
          uplTex = 0; uplIdx = -1; uplSup = NULL; uplY = 0; uplNiveis = 0;
          tex_upl_n++;
          subiu += publicarEnvio(alvo, t, sup, uplEm, uplGlMs, uplFila, uplPath); }
      }
      medirEnvio(2, passoEm);
      break;
    }

    // 2. The next decoded one: LOGO (2) and FULL SCREEN (1) before the rest, ties in slot
    //    order (the usual one). A poster that arrives first does not hold up the hero,
    //    which is what the person is looking at.
    SDL_Surface *sup = NULL; int alvo = -1, nivel = -1, classe = 0;
    Uint32 filaEm = 0, filaWait = 0;
    char uploadPath[512] = "";
    // Defer queued work if a network/decode worker holds the cache lock.
    if (SDL_TryLockMutex(mtx) != 0) break;
    for (int i = 0; i < nMax; i++)
      if (!blocked[i] && itens[i].estado == DECODIFICADO && itens[i].sup && itens[i].urgente > nivel) {
        alvo = i; nivel = itens[i].urgente;
        if (nivel >= 2) break;
      }
    if (alvo >= 0) {
      SDL_Surface *s = itens[alvo].sup;
      classe = (long)s->w * s->h * 4 > 1024L * 1024 ? 2 : nivel == 2 ? 1 : 0;
      double gasto = (SDL_GetPerformanceCounter() - inicio) * 1000.0 / freq;
      // An expensive step may exceed the SOLO ceiling (8 ms), but it never blocks the queue.
      // After the first step, it only admits the next one if its worst case fits.
      if (porClasse[classe] >= 3 ||
          (trabalhou && (classe == 2 || gasto + uplPiorMs[classe] > orcMs))) {
        SDL_UnlockMutex(mtx);
        break;
      }
      // Pruning cannot free current/last-frame artwork. Reserve room before
      // allocating on the GPU; keep the decoded result queued if only hot
      // textures remain, so drawing never triggers another download/decode.
      long extra = bytesTexturaMip(s->w, s->h,
                                  temPiramide(s->w, s->h, itens[alvo].card));
      // The previous texture remains live until publication; charge both.
      // Publication releases the old texture only after allocating the new one.
      // Charge both on every platform, including promotions.
      long lim = limiteBytes();
      while (bytesUsados + extra > lim)
        if (despejar(0) < 0) break;
      if (bytesUsados + extra > lim) {
        blocked[alvo] = 1;  // Retry next frame; smaller uploads may still fit.
        SDL_UnlockMutex(mtx);
        continue;
      }
      sup = s;
      filaEm = itens[alvo].filaUploadEm; itens[alvo].filaUploadEm = 0;
      snprintf(uploadPath, sizeof uploadPath, "%s", itens[alvo].caminho);
      // Large: the surface STAYS on the item during the band upload.
      if ((long)sup->w * sup->h * 4 <= NV_TEX_FAIXA_BYTES) itens[alvo].sup = NULL;
    }
    SDL_UnlockMutex(mtx);
    if (!sup) break;

    if (filaEm) {
      filaWait = SDL_GetTicks() - filaEm;
      if (filaWait >= NV_TEX_TRACE_MS)
        printf("[tex-trace] fila-upload hash=%08lx wait=%u\n",
               hashCaminho(uploadPath), (unsigned)filaWait);
    }

    Uint64 passoEm = SDL_GetPerformanceCounter();
    Uint32 uploadEm = SDL_GetTicks();
    while (glGetError() != GL_NO_ERROR) { }
    GLuint t = 0; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    if ((long)sup->w * sup->h * 4 > NV_TEX_FAIXA_BYTES) {
      // Only reserves; the bands come in step 1 (this frame, if budget is left, or in the
      // following frames).
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, sup->w, sup->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
      gfx_tex_esquecer(0);
      if (envioFalhou(alvo, t, sup)) { trabalhou = 1; break; }
      uplIdx = alvo; uplTex = t; uplSup = sup; uplY = 0; uplNiveis = 0;
      uplEm = uploadEm; uplGlMs = SDL_GetTicks() - uploadEm; uplFila = filaWait;
      snprintf(uplPath, sizeof uplPath, "%s", uploadPath);
      medirEnvio(2, passoEm);
      if ((SDL_GetPerformanceCounter() - inicio) * 1000.0 / freq >= 8.0) break;
      continue;
    }
    tex_upl_n++;
    tex_upl_bytes += (long)sup->w * sup->h * 4;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, sup->w, sup->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, sup->pixels);
    if (sup->userdata) tex_upl_bytes += subirNiveis(sup);
    trabalhou = 1;
    subiu += publicarEnvio(alvo, t, sup, uploadEm, SDL_GetTicks() - uploadEm, filaWait, uploadPath);
    medirEnvio(classe, passoEm);
    porClasse[classe]++;
    if (classe == 2) break;
  }
  return subiu;
}

void tex_estatisticas(int *nItens, int *nPend, long *bytes,
                      int *nQuentes, long *bytesQuentes) {
  int a=0, p=0, q=0; long b=0, bq=0;
  SDL_LockMutex(mtx);
  for (int i = 0; i < nMax; i++) {
    if (itens[i].tex) {
      long t = bytesTextura(&itens[i]);
      a++; b += t;
      if (quente(&itens[i])) { q++; bq += t; }
    }
    if (itens[i].estado == PENDENTE || itens[i].estado == DECODIFICADO) p++;
  }
  SDL_UnlockMutex(mtx);
  if (nItens) *nItens = a;
  if (nPend) *nPend = p;
  if (bytes) *bytes = b;
  if (nQuentes) *nQuentes = q;
  if (bytesQuentes) *bytesQuentes = bq;
}

long tex_cache_disco_bytes(void) {
#ifndef __EMSCRIPTEN__
  return __atomic_load_n(&cacheDiscoSnapshot, __ATOMIC_ACQUIRE);
#else
  return cacheDiscoBytes;
#endif
}
long tex_orcamento_bytes(void) { return orcamento; }
