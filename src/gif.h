// ANIMATED GIF on the collection covers.
//
// Collections that come from the PACKAGE animate through a sequence of numbered JPEGs
// (folder->frames + frameDir/001.jpg), played at ~15 fps in home.c. Those that come
// from the ACCOUNT deliver a GIF, and then no animation happened: the app sent every
// file to a decoder that returns ONE frame, so the cover became the first still image.
// That is issue #29.
//
// WHERE IT ANIMATES AND WHERE IT DOES NOT, and why:
//
//   Tizen  animates, and since 1.4.7 the GIF is decoded HERE, in C: LZW,
//            palette, disposal and reduction to the card's size on its own thread
//            (gif_fio_*). The browser decodes no frame at all; the main thread
//            only uploads the lines that changed to the texture. See the note
//            "why native" in gif.c (#84).
//
//   webOS  does NOT animate, and returns 0. The decoder here compiles and runs on
//            the LG (it is the same C, tested on the Mac), but turning the animation on there is another
//            change, not measured on the device: gif_pode_animar stays 0 and the caller draws the cover
//            still, as always.
#ifndef NV_GIF_H
#define NV_GIF_H
#include <stddef.h>
#include "gl_compat.h"

// THIS DEVICE ANIMATES GIF? 0 on webOS and on the Mac; on Tizen, 1 when the
// budget below is not zero (1 GB TV: 0, the still photo stays). It exists so that the
// CALLER pays nothing where the answer is no: without it, the poster in focus
// would ask for the GIF download on every focus, only for gif_textura to return 0 at the end,
// spending bandwidth and cache space on a file that will never be drawn.
int gif_pode_animar(void);

// ANIMATION BUDGET BY RAM (24/09/2026, 1 GB TV that died on the profiles
// screen and on the home). The cost of a GIF is the DECODE RATE (#141): bytes the
// decoder composes per second, frames x logical screen x 4 / loop in ms
// (gif_custo; loop 0 = 100 ms per frame). `memGB` is the
// navigator.deviceMemory (0 = the browser did not say). Returns bytes per
// second; 0 = does not animate; GIF_SEM_TETO = no limit (the behavior from
// before). The table, and where each number came from, is in gif.c. Pure
// arithmetic: tested on the Mac.
#define GIF_SEM_TETO ((size_t)-1)
size_t gif_orcamento_para(double memGB);
size_t gif_custo(int quadros, int telaW, int telaH, int nominalMs);
// Slowed-down camera to fit the budget (#589): 1.0 if it already fits (or no ceiling);
// cost/budget up to GIF_ESTICA_MAX; 0.0 = too heavy, the first frame stays.
#define GIF_ESTICA_MAX 2.0
double gif_estica(size_t custo, size_t orc);

// Call ONCE PER SCREEN FRAME (main.c). Releases the current animation
// when nobody has asked for gif_textura for more than NV_GIF_OCIOSO_MS: that is what
// ends the decode thread and frees the file and the buffers when the
// profiles screen closes or the focus leaves the poster. Before that they stayed
// held until the NEXT GIF. Outside Tizen it does nothing.
void gif_ocioso(void);

// Is the file a GIF with MORE THAN ONE frame? It reads only the block structure, which is
// all prefixed by size: it decodes no pixel at all.
int gif_animado(const char *caminho);
// ANIMATED WEBP (#141): the focusGif of some collections is WebP ("RIFF"). It animates
// by the same path as the GIF where the build has libwebp with demux
// (NV_WEBP_ANIM); gif_webp_suportado says whether this build has it. Are the bytes WebP
// with the animation bit of VP8X? (only the header, no pixel)
int gif_webp_suportado(void);
int gif_webp_animado_bytes(const unsigned char *b, size_t n);

// ONE FRAME LOCATED IN THE FILE, with no pixel decoded.
//
// `descarte` is the GIF's disposal method (field of the Graphic Control
// Extension), and it decides what is left on the screen BEFORE the next frame is
// drawn over it:
//   0/1 = leave as it is   2 = clear the area of this frame   3 = go back to the previous state
// Without honoring this, a GIF with partial frames (which is most animated GIFs,
// because only the part that changes goes in each frame) becomes accumulated garbage.
typedef struct {
  int atraso;                 // ms that this frame stays on the screen
  int descarte;               // 0..3, ver acima
  int esq, topo, larg, alt;   // rectangle of this frame inside the logical screen
  // BYTE ranges in the original file. Decoder use; do not interpret.
  size_t gce, gceN, ini, fim;
} GifQuadro;

// Walks the blocks of a GIF already read into memory and fills up to `max`
// frames. Returns how many it found (0 when it is not a GIF, or when the file
// ends before the first frame closes). It only counts a frame whose chain of
// sub-blocks CLOSED: a truncated file does not become a half frame.
int gif_mapear(const unsigned char *b, size_t n, GifQuadro *q, int max);

// --- DECODER (pure C, no GL nor browser) --------------------------
//
// A whole GIF in memory becomes a sequence of frames ALREADY COMPOSED (logical screen
// with disposal honored) and REDUCED to saidaW x saidaH. Only one composed frame
// exists at a time: memory = logical screen x 4 (x 2 with disposal 3) +
// output x 4, and not frames x screen.
typedef struct GifDec GifDec;

// Output size for a card of `largAlvo` px: never larger than the logical
// screen (scaling up is GPU work, for free), proportion of the logical screen.
void gif_tamanho_saida(int telaW, int telaH, int largAlvo, int *saidaW, int *saidaH);

// GifDec now OWNS `b` (coming from malloc) and frees it in
// gif_dec_fechar, and it already frees it when gif_dec_abrir fails. NULL when it is not a GIF with
// 2+ frames or the screen goes past GIF_TELA_MAX pixels.
#define GIF_TELA_MAX (1280 * 1280)
GifDec *gif_dec_abrir(unsigned char *b, size_t n, int saidaW, int saidaH);
// Photo of a GIF, including one frame, without SDL_image nor animation.
// Returns reduced RGBA (freed by the caller), or NULL. Keeps GIF_TELA_MAX.
unsigned char *gif_primeiro_rgba(const unsigned char *b, size_t n, int largMax,
                                 int *w, int *h, int *originalW, int *originalH);
int  gif_dec_quadros(const GifDec *d);
void gif_dec_tela(const GifDec *d, int *w, int *h);
// Decodes the NEXT frame (back to 0 at the end). Returns its index and the output
// lines that changed, [*y0, *y1): frame 0 always changes everything.
// Returns -1 only if the GifDec is invalid. Corrupt LZW data does not fail: the
// frame keeps what could be read, as in the browser.
int  gif_dec_proximo(GifDec *d, int *y0, int *y1);
int  gif_dec_atraso(const GifDec *d, int quadro);   // ms
const unsigned char *gif_dec_saida(const GifDec *d); // RGBA, saidaW*saidaH*4
const unsigned char *gif_dec_composta(const GifDec *d); // RGBA of the logical screen
void gif_dec_fechar(GifDec *d);

// --- DECODE THREAD ------------------------------------------------------------
//
// The GifDec running on its own pthread, GIF_FILA frames ahead. Whoever consumes
// (the main thread) never waits: gif_fio_pegar returns 0 when the
// next frame is not ready yet. Each frame arrives as a BAND of whole
// lines of the output (contiguous in memory: they go up with a single
// glTexSubImage2D), and the bands must be consumed IN ORDER: summed
// over the previous frame, they rebuild the output.
#define GIF_FILA 3
typedef struct GifFio GifFio;
typedef struct {
  int quadro, atraso;         // index and ms that it stays on the screen
  int y0, y1;                 // linhas [y0, y1) da saida
  const unsigned char *px;    // (y1 - y0) * saidaW * 4 bytes, linha y0 primeiro
} GifFaixa;
// Owner of `b`, like gif_dec_abrir. NULL on failure (and `b` has already been freed).
GifFio *gif_fio_abrir(unsigned char *b, size_t n, int saidaW, int saidaH);
void gif_fio_tamanho(const GifFio *f, int *saidaW, int *saidaH, int *quadros);
int  gif_fio_nominal(const GifFio *f);            // ms of one loop, from the file
int  gif_fio_pegar(GifFio *f, GifFaixa *faixa);   // 1 = ha faixa; nao bloqueia
void gif_fio_devolver(GifFio *f);                 // depois de subir a faixa
// Does not block: the thread ends by itself and frees everything. `f` is no longer valid.
void gif_fio_fechar(GifFio *f);
// Medida (bancada, registro): quadros decodificados e ms de CPU gastos neles.
void gif_fio_medida(const GifFio *f, int *quadros, double *ms);

// Texture with the frame that the animation is showing NOW, or 0 when the target
// does not animate, the file is not an animated GIF, the GIF goes past the budget above (and then
// returns 0 forever, without rereading the file), or the frame has not decoded yet. In all these cases the
// caller draws the still photo.
// The texture is reused between calls: it is always the same, with the content
// swapped. Only one poster animates at a time (the one in focus), and it is on this that this
// function relies so as not to keep any frame at all.
//
// THE CLOCK IS HERE, and not in the caller's hands: call it ON EVERY DRAW. With no new
// frame due the call uploads nothing (a comparison and an atomic load); with a due frame it uploads only
// the lines that changed. Whoever called it every 67 ms
// held the GIF at 15 fps, below the pace of the file itself.
GLuint gif_textura(const char *caminho, int largAlvo);

// Releases whatever is held on the current path. Call it when the focus leaves.
void gif_parar(void);

// Has gif_textura ALREADY GIVEN UP on this path (budget, or the decoder
// did not open)? 1 only for the path held right now. It exists so that the collection
// poster (#141) can say in the log WHY it does not animate: without it, "refused" and "the
// first frame has not decoded yet" are the same 0 returned by gif_textura.
// Outside Tizen, 0.
int gif_recusou(const char *caminho);

#endif
