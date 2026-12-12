// Animated GIF of the collection covers (#29) and of the profile photos (#45).
// See gif.h for where it animates and why.
#include "gif.h"
#include "gfx.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef NV_WEBP_ANIM
#include <webp/demux.h>
#endif
// Samsung .tpk: the same C decoder as the Tizen web (1.4.7), without the
// browser: clock by clock_gettime and RAM from /proc/meminfo.
#if defined(__EMSCRIPTEN__) || defined(NV_TPK) || defined(NV_ANDROID)
#define NV_GIF_ANIMA 1
#endif
#if defined(NV_TPK) || defined(NV_ANDROID)
static double emscripten_get_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}
// Mesma pergunta do navigator.deviceMemory, em GB: MemTotal.
static double gif_js_memoria_gb(void) {
  FILE *f = fopen("/proc/meminfo", "r");
  char l[128];
  double gb = 0;
  if (!f) return 0;
  while (fgets(l, sizeof l, f)) {
    unsigned long kb;
    if (sscanf(l, "MemTotal: %lu kB", &kb) == 1) { gb = kb / (1024.0 * 1024.0); break; }
  }
  fclose(f);
  return gb;
}
#endif

// ---------------------------------------------------------------- structure
//
// IT WALKS THE FILE WITHOUT DECODING ANY PIXEL. Every GIF block is
// prefixed by its size, so each frame can be found by skipping the
// compressed data without touching the LZW. This serves two questions:
//   - "is this an animation or a still image?" (gif_animado)
//   - "where does each frame start and end?"      (gif_mapear, which the decoder uses)
//
// There is no size limit here on purpose: the function reads the whole file
// once, when the panel opens, and the largest cover GIF measured is ~1 MB. If
// that ever changes, the ceiling goes in the caller.

// Skips a chain of sub-blocks: each one starts with its own size, and the chain
// ends at a zero size. Returns the position after the terminator, or 0
// when the file ends in the middle (a truncated file does not become an infinite loop).
static size_t pularSubBlocos(const unsigned char *b, size_t n, size_t p) {
  while (p < n) {
    size_t len = b[p++];
    if (!len) return p;
    if (p + len > n) return 0;
    p += len;
  }
  return 0;
}

// Header + logical screen descriptor + global palette, in bytes. 0 if the
// file is not even a GIF.
static size_t cabecalhoN(const unsigned char *b, size_t n) {
  size_t p;
  if (n < 14 || memcmp(b, "GIF8", 4)) return 0;
  // 6 of the signature + 7 of the screen descriptor; bit 7 of the fifth byte of the
  // descriptor says whether there is a global palette, which takes 3 * 2^(N+1) bytes afterwards.
  p = 13;
  if (b[10] & 0x80) p += (size_t)3 << ((b[10] & 7) + 1);
  return p <= n ? p : 0;
}

// Le o arquivo inteiro. Devolve NULL (e nao deixa lixo) em qualquer falha.
static unsigned char *lerTudo(const char *caminho, size_t *n) {
  FILE *f;
  long tam;
  unsigned char *b;
  size_t lidos;
  *n = 0;
  if (!caminho || !caminho[0]) return NULL;
  f = fopen(caminho, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  tam = ftell(f);
  rewind(f);
  if (tam < 14) { fclose(f); return NULL; }
  b = (unsigned char *)malloc((size_t)tam);
  if (!b) { fclose(f); return NULL; }
  lidos = fread(b, 1, (size_t)tam, f);
  fclose(f);
  if (lidos != (size_t)tam) { free(b); return NULL; }
  *n = lidos;
  return b;
}

// ---------------------------------------------------------------- budget
//
// WHY THERE IS ONE (24/09/2026). Records 2340/2341/2351 (Tizen 6, deviceMemory
// 1): each avatar GIF that started to animate cost a 2.3 s frame
// (`des=2353`, `des=2342`, `des=2387`) and the Worker could not keep up with the pace ("went
// round the 35 frames in 4119 ms", a GIF of 1050 ms). On a TV that already spends
// seconds frozen on the home itself (`swap=` of 3 to 6 s with no GIF at all), animation
// is work it has nowhere to take from. It is not proven that the GIF brought the page down:
// the three sessions died on the home, 150 to 420 s after the last GIF. What is measured is the
// cost above.
//
// THE MEASURE IS THE PACE: composed bytes PER SECOND, logical screen x 4 x frames
// / duration of one loop (#141, 26/09/2026). Up to 1.5.0 it was what the GIF composes
// PER LOOP (frames x screen x 4), and that measures the LENGTH of the GIF, not the
// weight: the "Apple TV+" of the collections (241 frames 500x281) gave 129 MB and stayed
// frozen, while its load per second is that of a 21-frame GIF of the same
// size and cadence. The decoder keeps one composed frame at a time
// (see "decoder" below) and has run on its own thread since 1.4.7: what it has to bear
// is the pace, and a long loop only takes longer to repeat.
//
// MEASURED IN THE FIELD (Tizen, deviceMemory 2, 1.4.7 and 1.5.0, "went round" lines):
//   21x498x448 in 1050 ms = 17.8 MB/s -> real loop 1366-1382 ms (76% of the pace)
//   21x500x500 in 1470 ms = 14.3 MB/s -> 1474 ms
//   54x498x278 in 2700 ms = 11.0 MB/s -> 2754 ms
//   120x320x180 in 2500 ms = 11.1 MB/s -> 2522 ms
// The decode cost 0.04 to 0.31 us per pixel. The 2 GB ceiling sits just above the
// heaviest one that already animates (17.8): 20 MB/s. Above that the GIF would fall behind
// by more than the 24% of that one, and the animation would start to read as stuttering.
//
//   RAM <= 1 GB        0     does not animate: the first frame stays, frozen
//   1 GB < RAM < 4    20 MB/s
//   RAM >= 4 GB      no ceiling (what it always was)
//   no deviceMemory  20 MB/s the Chromium that does not report it and the oldest
//
// The 1 GB stays at zero for the same reason as before: 2.3 s frames on a TV
// that already spent seconds frozen on the home itself.
size_t gif_custo(int quadros, int telaW, int telaH, int nominalMs) {
  double porVolta;
  if (quadros < 1 || telaW < 1 || telaH < 1) return 0;
  // Loop with no declared delay: 100 ms per frame, as the browsers do.
  if (nominalMs <= 0) nominalMs = quadros * 100;
  porVolta = (double)quadros * (double)telaW * (double)telaH * 4.0;
  return (size_t)(porVolta * 1000.0 / (double)nominalMs);
}

size_t gif_orcamento_para(double memGB) {
  if (memGB <= 0.0) return (size_t)20 * 1024 * 1024;
  if (memGB <= 1.0) return 0;
  if (memGB < 4.0) return (size_t)20 * 1024 * 1024;
  return GIF_SEM_TETO;
}

// #589 (Tizen 6.5, 1.7 GB): the "Apple TV+" (241 frames 500x281 at 20 ms) costs
// 26.5 MB/s, 1.3x the ceiling, and it stayed frozen. Shrinking the OUTPUT does not lower the cost
// (LZW and composition run over the full screen; only the final filter uses the output), but
// stretching the clock does: the thread only decodes what the clock consumes, and with
// the loop `k` times longer the pace falls to cost/k. Up to GIF_ESTICA_MAX the
// GIF animates in slow motion within the same ceiling; above that, frozen.
double gif_estica(size_t custo, size_t orc) {
  double k;
  if (orc == GIF_SEM_TETO || custo <= orc) return 1.0;
  if (!orc) return 0.0;
  k = (double)custo / (double)orc;
  return k <= GIF_ESTICA_MAX ? k : 0.0;
}

#ifdef NV_GIF_ANIMA
#ifdef __EMSCRIPTEN__
EM_JS(double, gif_js_memoria_gb, (), {
  try {
    var m = (typeof navigator !== 'undefined') ? navigator.deviceMemory : 0;
    return (typeof m === 'number' && m > 0) ? m : 0;
  } catch (e) { return 0; }
});
#endif

// Decided once: the RAM does not change with the app open.
static size_t orcamento(void) {
  static int lido;
  static size_t orc;
  if (!lido) {
    double gb = gif_js_memoria_gb();
    lido = 1;
    orc = gif_orcamento_para(gb);
    if (orc == GIF_SEM_TETO)
      printf("[gif] orcamento de animacao: sem teto (deviceMemory=%g GB)\n", gb);
    else if (!orc)
      printf("[gif] orcamento de animacao: nenhum (deviceMemory=%g GB): GIF fica no primeiro quadro\n", gb);
    else
      printf("[gif] orcamento de animacao: %u MB/s por GIF (deviceMemory=%g GB)\n",
             (unsigned)(orc / (1024 * 1024)), gb);
    fflush(stdout);
  }
  return orc;
}

int gif_pode_animar(void) { return orcamento() != 0; }
#else
int gif_pode_animar(void) { return 0; }
#endif

int gif_mapear(const unsigned char *b, size_t n, GifQuadro *q, int max) {
  size_t p, gce = 0, gceN = 0;
  int achados = 0;
  if (!b || !q || max < 1) return 0;
  p = cabecalhoN(b, n);
  if (!p) return 0;

  while (p < n && achados < max) {
    unsigned char sep = b[p];
    if (sep == 0x3B) break;                       // fim do arquivo
    if (sep == 0x21) {                            // extensao: rotulo + blocos
      size_t ini = p, fimExt;
      if (p + 2 > n) break;
      fimExt = pularSubBlocos(b, n, p + 2);
      if (!fimExt) break;
      // THE GRAPHIC CONTROL APPLIES TO THE NEXT FRAME, and it is from there that the delay and the
      // disposal method come. Kept whole (and not just interpreted) because the decoder reads the transparent colour from it.
      if (b[p + 1] == 0xF9) { gce = ini; gceN = fimExt - ini; }
      p = fimExt;
      continue;
    }
    if (sep != 0x2C) break;                       // byte inesperado: desiste
    if (p + 10 > n) break;                        // separador + 9 do descritor
    {
      GifQuadro *d = &q[achados];
      unsigned char campos = b[p + 9];
      size_t dados = p + 10;
      d->esq  = b[p + 1] | (b[p + 2] << 8);
      d->topo = b[p + 3] | (b[p + 4] << 8);
      d->larg = b[p + 5] | (b[p + 6] << 8);
      d->alt  = b[p + 7] | (b[p + 8] << 8);
      if (campos & 0x80) dados += (size_t)3 << ((campos & 7) + 1);  // paleta local
      if (dados >= n) break;
      dados = pularSubBlocos(b, n, dados + 1);    // +1: tamanho minimo do codigo
      if (!dados) break;                          // chain not closed: not a frame
      d->ini = p; d->fim = dados;
      d->gce = gce; d->gceN = gceN;
      d->atraso = 100;
      d->descarte = 0;
      if (gceN >= 6) {
        d->descarte = (b[gce + 3] >> 2) & 7;
        d->atraso = (b[gce + 4] | (b[gce + 5] << 8)) * 10;
        // A DELAY OF 0 OR 1 HUNDREDTH BECOMES 100 ms. This is what every browser does
        // with old GIFs that recorded 0; without it a "0 ms" GIF
        // would try to change frame on every loop.
        if (d->atraso < 20) d->atraso = 100;
      }
      gce = 0; gceN = 0;
      achados++;
      p = dados;
    }
  }
  return achados;
}

int gif_animado(const char *caminho) {
  GifQuadro q[2];
  size_t n = 0;
  unsigned char *b = lerTudo(caminho, &n);
  int r;
  if (!b) return 0;
  // TWO ALREADY ANSWER THE QUESTION. Scanning a two-hundred-frame GIF to the end
  // just to say "yes" would be wasted work.
  r = gif_mapear(b, n, q, 2) > 1 || (gif_webp_suportado() && gif_webp_animado_bytes(b, n));
  free(b);
  return r;
}


// ---------------------------------------------------------------- decoder
//
// WHY NATIVE (#84, 1.4.7). Up to 1.4.6 each frame was reassembled as a single-frame
// GIF and handed to the BROWSER to decode (Worker with createImageBitmap, or <img>): copy to the Worker, async decode,
// composition and reduction in the OffscreenCanvas, ImageBitmap back to the main thread,
// its texImage2D. On the rawldon AU7000 (Tizen 6, 2 GB), from 1.4.1
// to 1.4.6: "went round the 198 frames in 27604 ms", ~7 frames per second.
//
// WHAT IS MEASURED AND WHAT IS NOT (tests/gifbanco-tizen.sh, Mac Chrome,
// GIFs of 35x512x512, 75x500x375 and 198x250x250):
//   - with the 67 ms step of the caller, 1.4.6 went round in 2.9 s,
//     6.2 s and 16.2 s against 1.05 s, 3 s and 9.9 s nominal. The step held
//     the GIF at 15 fps and still lost phase on every switch.
//   - without the step, the same 1.4.6 keeps up with the nominal ON THE MAC: the Worker delivers a
//     frame in 0.6 to 2 ms. Decoding this file (wasm) takes 0.9 to 3.8 ms.
//     In other words: on the Mac the browser is no slower than this.
//   - ON THE TV it is not known which part of the round trip costs the ~140 ms per frame
//     (Chromium 76: OffscreenCanvas, ImageBitmap for WebGL, postMessage with the
//     main thread busy). The native path takes ALL of them out of the way, and the
//     cost that remains is pure CPU, predictable and measured here per frame (the log
//     "decode X ms per frame").
//
// HERE THE WHOLE GIF IS C: LZW, palette, transparency, interlacing, disposal
// and the reduction to the card's size, on a pthread (gif_fio_*). The main thread
// only does glTexSubImage2D of the LINES THAT CHANGED. The browser does not come in.
//
// Written here, not imported: it is a few hundred lines on top of the
// gif_mapear that already existed, and the format is closed (GIF89a, CompuServe 1990).
// No third-party code, no new licence.
//
// MEMORY: one composed frame at a time (logical screen x 4), plus the copy of the area
// that disposal 3 restores (only if some frame uses it), plus the reduced output.
// The frames stay compressed in the file itself, which is held in memory.

typedef struct {
  const unsigned char *b;
  size_t n, p;            // end of the frame's band; next byte
  unsigned sub;           // bytes missing in the current sub-block
  int fim;                // the chain has ended (terminator or end of the band)
  uint32_t bits;
  int nbits;
} Leitor;

struct GifDec {
  unsigned char *b;
  size_t n;
  GifQuadro *q;
  int nq, telaW, telaH, saidaW, saidaH;
  int prox;               // proximo quadro a decodificar
  int anterior;           // ultimo quadro desenhado (-1 = nenhum)
  uint32_t *tela;         // RGBA composto, telaW*telaH
  uint32_t *salvo;        // copy for disposal 3, telaW*telaH (or NULL)
  unsigned char *idx;     // indices de um quadro, larg*alt
  size_t idxCap;
  uint32_t *saida;        // RGBA reduzido, saidaW*saidaH
  int *colX, *linY;       // where each column/row of the output starts on the screen
  // Tabela do LZW: 4096 codigos de ate 12 bits (ver lzw()).
  uint32_t pos[4096];
  uint16_t compr[4096];
#ifdef NV_WEBP_ANIM
  // ANIMATED WEBP (#141): libwebp composes each whole frame on its own screen, and
  // `tela` points to that buffer (it is not ours: it is not freed).
  WebPAnimDecoder *wdec;
  int *watraso;
#endif
};

static int lerByte(Leitor *l) {
  if (l->fim) return -1;
  while (!l->sub) {
    if (l->p >= l->n) { l->fim = 1; return -1; }
    l->sub = l->b[l->p++];
    if (!l->sub) { l->fim = 1; return -1; }
  }
  if (l->p >= l->n) { l->fim = 1; return -1; }
  l->sub--;
  return l->b[l->p++];
}

// GIF LZW: codes of variable width (minimum+1 up to 12 bits), least significant bit
// first, with CLEAR and END. Writes up to `total` indices into
// `dst` and returns how many it wrote. A code outside the table (corrupted file)
// STOPS the frame there: the rest of it is not drawn, as in Chromium.
//
// THE TABLE STORES WHERE EACH STRING IS ALREADY IN THE OUTPUT, and not the chain of
// prefixes: every new entry is "the string of the previous code + the first
// symbol of the current one", and that sequence has just been written to `dst` from
// where the previous one was written. Emitting a code becomes copying `compr` bytes
// from behind, as in LZ77, instead of walking the chain one byte at a time. In the
// KwKwK case (the requested code is the one being created) the copy overlaps the
// destination by one byte, and so it is done in order, byte by byte.
static size_t lzw(GifDec *d, Leitor *l, int minimo, unsigned char *dst, size_t total) {
  int clear, eoi, prox, larg, anterior = -1;
  size_t pos = 0, posAnt = 0;
  uint32_t mascara;
  if (minimo < 1 || minimo > 11) return 0;
  clear = 1 << minimo; eoi = clear + 1; prox = eoi + 1; larg = minimo + 1;
  mascara = (1u << larg) - 1;
  while (pos < total) {
    int cod;
    while (l->nbits < larg) {
      int c;
      if (l->sub && l->p < l->n) { l->sub--; c = l->b[l->p++]; }
      else if ((c = lerByte(l)) < 0) return pos;
      l->bits |= (uint32_t)c << l->nbits;
      l->nbits += 8;
    }
    cod = (int)(l->bits & mascara);
    l->bits >>= larg;
    l->nbits -= larg;
    if (cod < clear) {                        // root: a single symbol
      if (anterior >= 0 && prox < 4096) {
        d->pos[prox] = (uint32_t)posAnt;
        d->compr[prox] = (uint16_t)(d->compr[anterior] + 1);
        if (++prox == (1 << larg) && larg < 12) { larg++; mascara = (1u << larg) - 1; }
      }
      d->compr[cod] = 1;
      posAnt = pos;
      dst[pos++] = (uint8_t)cod;
      anterior = cod;
      continue;
    }
    if (cod == clear) {
      prox = eoi + 1; larg = minimo + 1; mascara = (1u << larg) - 1; anterior = -1;
      continue;
    }
    if (cod == eoi || anterior < 0 || cod > prox || (cod == prox && prox >= 4096)) break;
    if (prox < 4096) {
      d->pos[prox] = (uint32_t)posAnt;
      d->compr[prox] = (uint16_t)(d->compr[anterior] + 1);
      if (++prox == (1 << larg) && larg < 12) { larg++; mascara = (1u << larg) - 1; }
    }
    { size_t n = d->compr[cod], de = d->pos[cod], k;
      if (n > total - pos) n = total - pos;
      if (de + n <= pos) memcpy(dst + pos, dst + de, n);
      else for (k = 0; k < n; k++) dst[pos + k] = dst[de + k];
      posAnt = pos;
      pos += n;
    }
    anterior = cod;
  }
  return pos;
}

// Real line of the n-th decoded line of an interlaced frame: passes
// of every 8 (starting at 0), every 8 (from 4), every 4 (from 2), every 2 (from 1).
static int linhaEntrelacada(int n, int alt) {
  int p1 = (alt + 7) / 8, p2 = (alt + 3) / 8, p3 = (alt + 1) / 4;
  if (n < p1) return n * 8;
  n -= p1;
  if (n < p2) return 4 + n * 8;
  n -= p2;
  if (n < p3) return 2 + n * 4;
  n -= p3;
  return 1 + n * 2;
}

static void limparArea(uint32_t *px, int W, int x0, int y0, int x1, int y1) {
  int y;
  for (y = y0; y < y1; y++) memset(px + (size_t)y * W + x0, 0, (size_t)(x1 - x0) * 4);
}
static void copiarArea(uint32_t *dst, const uint32_t *src, int W, int x0, int y0, int x1, int y1) {
  int y;
  for (y = y0; y < y1; y++)
    memcpy(dst + (size_t)y * W + x0, src + (size_t)y * W + x0, (size_t)(x1 - x0) * 4);
}

// The frame's rectangle, clipped to the logical screen. 0 when nothing is left.
static int areaDe(const GifDec *d, const GifQuadro *q, int *x0, int *y0, int *x1, int *y1) {
  *x0 = q->esq < d->telaW ? q->esq : d->telaW;
  *y0 = q->topo < d->telaH ? q->topo : d->telaH;
  *x1 = q->esq + q->larg < d->telaW ? q->esq + q->larg : d->telaW;
  *y1 = q->topo + q->alt < d->telaH ? q->topo + q->alt : d->telaH;
  return *x1 > *x0 && *y1 > *y0;
}

// BOX AVERAGE: each output pixel is the average of the screen pixels that it
// covers. The colour is the average of the OPAQUE ones only (in GIF the alpha is 0 or 255, and adding
// the black of the transparent ones would darken the edge); the alpha is the opaque fraction.
// Recomputes only the rectangle [ox0,ox1) x [oy0,oy1) of the output.
static void reduzir(GifDec *d, int ox0, int oy0, int ox1, int oy1) {
  int ox, oy;
  if (d->saidaW == d->telaW && d->saidaH == d->telaH) {
    copiarArea(d->saida, d->tela, d->telaW, ox0, oy0, ox1, oy1);
    return;
  }
  for (oy = oy0; oy < oy1; oy++) {
    int sy0 = d->linY[oy], sy1 = d->linY[oy + 1];
    uint32_t *o = d->saida + (size_t)oy * d->saidaW;
    for (ox = ox0; ox < ox1; ox++) {
      int sx0 = d->colX[ox], sx1 = d->colX[ox + 1], sx, sy;
      unsigned r = 0, g = 0, bl = 0, cnt = 0, area = (unsigned)((sx1 - sx0) * (sy1 - sy0));
      for (sy = sy0; sy < sy1; sy++) {
        const uint32_t *s = d->tela + (size_t)sy * d->telaW;
        for (sx = sx0; sx < sx1; sx++) {
          uint32_t c = s[sx];
          if (c >> 24) { r += c & 0xFF; g += (c >> 8) & 0xFF; bl += (c >> 16) & 0xFF; cnt++; }
        }
      }
      if (!cnt) { o[ox] = 0; continue; }
      o[ox] = (r / cnt) | ((g / cnt) << 8) | ((bl / cnt) << 16) |
              ((cnt == area ? 255u : cnt * 255u / area) << 24);
    }
  }
}

void gif_tamanho_saida(int telaW, int telaH, int largAlvo, int *saidaW, int *saidaH) {
  int w = largAlvo, h;
  if (telaW < 1 || telaH < 1) { *saidaW = *saidaH = 0; return; }
  if (w < 1 || w > telaW) w = telaW;
  h = (int)((double)telaH * w / telaW + 0.5);
  if (h < 1) h = 1;
  if (h > telaH) h = telaH;
  *saidaW = w; *saidaH = h;
}

void gif_dec_fechar(GifDec *d) {
  if (!d) return;
#ifdef NV_WEBP_ANIM
  if (d->wdec) { WebPAnimDecoderDelete(d->wdec); d->tela = NULL; }
  free(d->watraso);
#endif
  free(d->b); free(d->q); free(d->tela); free(d->salvo); free(d->idx);
  free(d->saida); free(d->colX); free(d->linY);
  free(d);
}

// Ceiling of mapped frames. A GifQuadro is ~70 bytes: 4096 is 280 KB, and only
// during opening (afterwards it shrinks to the ones that exist).
#define NV_GIF_MAX_Q 4096

// --- ANIMATED WEBP (#141) ------------------------------------------------------
//
// The #141 log (Samsung) said 'poster "Prime" does not animate: the file is not a GIF
// (magic 52494646)': the collection's focusGif is an animated WebP ("RIFF"). The rest
// of the path (thread, queue, budget by pace, reduction to the card) is the same as
// for the GIF; only the composition of the frame comes from libwebp. It exists only where libwebp with
// demux is part of the build (NV_WEBP_ANIM): Tizen .wgt via tools/build-webp-wasm.sh.
// Without it, gif_webp_animado answers 0 and the photo stays still, as before.
int gif_webp_animado_bytes(const unsigned char *b, size_t n) {
  // RIFF....WEBPVP8X, and the animation bit (0x02) in the VP8X flags.
  return n >= 30 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBPVP8X", 8) && (b[20] & 0x02);
}
#ifdef NV_WEBP_ANIM
int gif_webp_suportado(void) { return 1; }
static GifDec *webpAbrir(unsigned char *b, size_t n, int saidaW, int saidaH) {
  WebPData dado;
  WebPAnimDecoderOptions op;
  WebPAnimInfo info;
  WebPDemuxer *dmx;
  WebPIterator it;
  GifDec *d;
  int i;
  dado.bytes = b; dado.size = n;
  if (!WebPAnimDecoderOptionsInit(&op)) { free(b); return NULL; }
  op.color_mode = MODE_RGBA;   // bytes R,G,B,A: the same uint32 that the GIF composes
  op.use_threads = 0;          // ja estamos num fio proprio
  d = (GifDec *)calloc(1, sizeof *d);
  if (!d) { free(b); return NULL; }
  d->b = b; d->n = n; d->anterior = -1;
  d->wdec = WebPAnimDecoderNew(&dado, &op);
  if (!d->wdec || !WebPAnimDecoderGetInfo(d->wdec, &info) || info.frame_count < 2 ||
      info.canvas_width < 1 || info.canvas_height < 1 ||
      (long)info.canvas_width * info.canvas_height > GIF_TELA_MAX ||
      saidaW < 1 || saidaH < 1 || saidaW > (int)info.canvas_width || saidaH > (int)info.canvas_height) {
    gif_dec_fechar(d);
    return NULL;
  }
  d->telaW = (int)info.canvas_width; d->telaH = (int)info.canvas_height;
  d->nq = (int)info.frame_count;
  d->saidaW = saidaW; d->saidaH = saidaH;
  // The duration of each frame comes from the demux: the decoder only reads it frame
  // by frame, and the budget (gif_custo) needs the whole loop BEFORE.
  d->watraso = (int *)malloc(sizeof(int) * (size_t)d->nq);
  dmx = WebPDemux(&dado);
  if (!d->watraso || !dmx) { if (dmx) WebPDemuxDelete(dmx); gif_dec_fechar(d); return NULL; }
  for (i = 0; i < d->nq; i++) d->watraso[i] = 100;
  if (WebPDemuxGetFrame(dmx, 1, &it)) {
    i = 0;
    do {
      // 0 means "as fast as possible": the browser treats it as 100 ms, as in the GIF.
      if (i < d->nq) d->watraso[i++] = it.duration > 10 ? it.duration : 100;
    } while (WebPDemuxNextFrame(&it));
    WebPDemuxReleaseIterator(&it);
  }
  WebPDemuxDelete(dmx);
  d->saida = (uint32_t *)calloc((size_t)saidaW * saidaH, 4);
  d->colX = (int *)malloc(sizeof(int) * (size_t)(saidaW + 1));
  d->linY = (int *)malloc(sizeof(int) * (size_t)(saidaH + 1));
  if (!d->saida || !d->colX || !d->linY) { gif_dec_fechar(d); return NULL; }
  for (i = 0; i <= saidaW; i++) d->colX[i] = (int)((long)i * d->telaW / saidaW);
  for (i = 0; i <= saidaH; i++) d->linY[i] = (int)((long)i * d->telaH / saidaH);
  return d;
}
static int webpProximo(GifDec *d, int *y0s, int *y1s) {
  uint8_t *buf = NULL;
  int ts = 0, i;
  if (!WebPAnimDecoderHasMoreFrames(d->wdec)) { WebPAnimDecoderReset(d->wdec); d->prox = 0; }
  if (!WebPAnimDecoderGetNext(d->wdec, &buf, &ts) || !buf) return -1;
  d->tela = (uint32_t *)(void *)buf;   // composed screen, from the decoder
  i = d->prox;
  d->anterior = i;
  d->prox = (i + 1) % d->nq;
  reduzir(d, 0, 0, d->saidaW, d->saidaH);
  *y0s = 0; *y1s = d->saidaH;
  return i;
}
#else
int gif_webp_suportado(void) { return 0; }
#endif

static GifDec *decAbrir(unsigned char *b, size_t n, int saidaW, int saidaH,
                        int primeiro) {
  GifDec *d;
  GifQuadro *q;
  int nq, telaW, telaH, i, precisaSalvo = 0;
  if (!b) return NULL;
#ifdef NV_WEBP_ANIM
  if (gif_webp_animado_bytes(b, n)) return webpAbrir(b, n, saidaW, saidaH);
#endif
  if (n < 14 || memcmp(b, "GIF8", 4)) { free(b); return NULL; }
  telaW = b[6] | (b[7] << 8);
  telaH = b[8] | (b[9] << 8);
  // THE SCREEN HAS A CEILING: the app runs with ABORTING_MALLOC on Tizen, and a header
  // of 65535x65535 would ask for 17 GB. No cover or avatar gets anywhere near that.
  if (telaW < 1 || telaH < 1 || (long)telaW * telaH > GIF_TELA_MAX ||
      saidaW < 1 || saidaH < 1 || saidaW > telaW || saidaH > telaH) { free(b); return NULL; }
  q = (GifQuadro *)malloc(sizeof *q * (primeiro ? 1 : NV_GIF_MAX_Q));
  if (!q) { free(b); return NULL; }
  nq = gif_mapear(b, n, q, primeiro ? 1 : NV_GIF_MAX_Q);
  if (nq < (primeiro ? 1 : 2)) { free(q); free(b); return NULL; }
  { GifQuadro *menor = (GifQuadro *)realloc(q, sizeof *q * (size_t)nq); if (menor) q = menor; }
  d = (GifDec *)calloc(1, sizeof *d);
  if (!d) { free(q); free(b); return NULL; }
  d->b = b; d->n = n; d->q = q; d->nq = nq;
  d->telaW = telaW; d->telaH = telaH; d->saidaW = saidaW; d->saidaH = saidaH;
  d->anterior = -1;
  for (i = 0; i < nq; i++) if (q[i].descarte == 3) precisaSalvo = 1;
  d->tela = (uint32_t *)calloc((size_t)telaW * telaH, 4);
  d->salvo = precisaSalvo ? (uint32_t *)calloc((size_t)telaW * telaH, 4) : NULL;
  d->saida = (uint32_t *)calloc((size_t)saidaW * saidaH, 4);
  d->colX = (int *)malloc(sizeof(int) * (size_t)(saidaW + 1));
  d->linY = (int *)malloc(sizeof(int) * (size_t)(saidaH + 1));
  if (!d->tela || !d->saida || !d->colX || !d->linY || (precisaSalvo && !d->salvo)) {
    gif_dec_fechar(d);
    return NULL;
  }
  for (i = 0; i <= saidaW; i++) d->colX[i] = (int)((long)i * telaW / saidaW);
  for (i = 0; i <= saidaH; i++) d->linY[i] = (int)((long)i * telaH / saidaH);
  return d;
}

GifDec *gif_dec_abrir(unsigned char *b, size_t n, int saidaW, int saidaH) {
  return decAbrir(b, n, saidaW, saidaH, 0);
}

unsigned char *gif_primeiro_rgba(const unsigned char *b, size_t n, int largMax,
                                 int *w, int *h, int *originalW, int *originalH) {
  int ow, oh, sw, sh, y0, y1;
  unsigned char *copia, *rgba = NULL;
  GifDec *d;
  if (w) *w = 0;
  if (h) *h = 0;
  if (originalW) *originalW = 0;
  if (originalH) *originalH = 0;
  if (!b || n < 14 || n > 32u * 1024u * 1024u || memcmp(b, "GIF8", 4)) return NULL;
  ow = b[6] | (b[7] << 8); oh = b[8] | (b[9] << 8);
  if (ow < 1 || oh < 1 || (long)ow * oh > GIF_TELA_MAX) return NULL;
  gif_tamanho_saida(ow, oh, largMax > 0 ? largMax : ow, &sw, &sh);
  copia = malloc(n);
  if (!copia) return NULL;
  memcpy(copia, b, n);
  d = decAbrir(copia, n, sw, sh, 1);
  if (!d) return NULL;
  if (gif_dec_proximo(d, &y0, &y1) == 0) {
    size_t bytes = (size_t)sw * sh * 4;
    rgba = malloc(bytes);
    if (rgba) {
      memcpy(rgba, gif_dec_saida(d), bytes);
      if (w) *w = sw;
      if (h) *h = sh;
      if (originalW) *originalW = ow;
      if (originalH) *originalH = oh;
    }
  }
  gif_dec_fechar(d);
  return rgba;
}

int gif_dec_quadros(const GifDec *d) { return d ? d->nq : 0; }
void gif_dec_tela(const GifDec *d, int *w, int *h) { *w = d ? d->telaW : 0; *h = d ? d->telaH : 0; }
int gif_dec_atraso(const GifDec *d, int i) {
  if (!d || i < 0 || i >= d->nq) return 100;
#ifdef NV_WEBP_ANIM
  if (d->watraso) return d->watraso[i];
#endif
  return d->q[i].atraso;
}
const unsigned char *gif_dec_saida(const GifDec *d) { return d ? (const unsigned char *)d->saida : NULL; }
const unsigned char *gif_dec_composta(const GifDec *d) { return d ? (const unsigned char *)d->tela : NULL; }

int gif_dec_proximo(GifDec *d, int *y0s, int *y1s) {
  const GifQuadro *q;
  const unsigned char *b, *cores;
  size_t p, total, feitos = 0;
  uint32_t pal[256];
  int i, k, palN = 0, transp = -1, entrel, larg, alt, campos;
  int x0, y0, x1, y1, dx0 = 0, dy0 = 0, dx1 = 0, dy1 = 0, tem;
  if (!d || !y0s || !y1s) return -1;
#ifdef NV_WEBP_ANIM
  if (d->wdec) return webpProximo(d, y0s, y1s);
#endif
  i = d->prox;
  q = &d->q[i];
  b = d->b;
  tem = areaDe(d, q, &x0, &y0, &x1, &y1);

  // WHAT CHANGES ON THE SCREEN: the area of this frame plus what the disposal of the previous one
  // touches. Frame 0 (also on the loop's wrap-around) starts from a clean screen.
  if (i == 0 || d->anterior < 0) {
    memset(d->tela, 0, (size_t)d->telaW * d->telaH * 4);
    dx1 = d->telaW; dy1 = d->telaH;
  } else {
    const GifQuadro *a = &d->q[d->anterior];
    int ax0, ay0, ax1, ay1;
    if (tem) { dx0 = x0; dy0 = y0; dx1 = x1; dy1 = y1; }
    if ((a->descarte == 2 || (a->descarte == 3 && d->salvo)) &&
        areaDe(d, a, &ax0, &ay0, &ax1, &ay1)) {
      if (a->descarte == 2) limparArea(d->tela, d->telaW, ax0, ay0, ax1, ay1);
      else copiarArea(d->tela, d->salvo, d->telaW, ax0, ay0, ax1, ay1);
      if (!tem) { dx0 = ax0; dy0 = ay0; dx1 = ax1; dy1 = ay1; }
      else {
        if (ax0 < dx0) dx0 = ax0;
        if (ay0 < dy0) dy0 = ay0;
        if (ax1 > dx1) dx1 = ax1;
        if (ay1 > dy1) dy1 = ay1;
      }
    }
  }
  if (q->descarte == 3 && d->salvo && tem) copiarArea(d->salvo, d->tela, d->telaW, x0, y0, x1, y1);

  // PALETTE: the frame's local one, otherwise the global one. A file with neither, or an index
  // beyond the palette, does not draw. gif_mapear already checked that the local one fits.
  campos = b[q->ini + 9];
  entrel = (campos & 0x40) != 0;
  p = q->ini + 10;
  if (campos & 0x80) {
    palN = 1 << ((campos & 7) + 1);
    cores = b + p;
    p += (size_t)palN * 3;
  } else {
    if (b[10] & 0x80) palN = 1 << ((b[10] & 7) + 1);
    cores = b + 13;
  }
  for (k = 0; k < palN; k++)
    pal[k] = cores[k * 3] | ((uint32_t)cores[k * 3 + 1] << 8) |
             ((uint32_t)cores[k * 3 + 2] << 16) | 0xFF000000u;
  if (q->gceN >= 7 && (b[q->gce + 3] & 1)) transp = b[q->gce + 6];

  larg = q->larg; alt = q->alt;
  total = (size_t)larg * (size_t)alt;
  if (tem && total && p < q->fim) {
    if (total > d->idxCap) {
      unsigned char *novo = (unsigned char *)realloc(d->idx, total);
      if (novo) { d->idx = novo; d->idxCap = total; }
    }
    if (total <= d->idxCap) {
      Leitor l;
      memset(&l, 0, sizeof l);
      l.b = b; l.n = q->fim; l.p = p + 1;
      feitos = lzw(d, &l, b[p], d->idx, total);
    }
  }
  // Composes the lines that the LZW delivered (the last one may come half done).
  if (feitos) {
    int n, linhas = (int)((feitos + (size_t)larg - 1) / (size_t)larg);
    for (n = 0; n < linhas; n++) {
      int y = q->topo + (entrel ? linhaEntrelacada(n, alt) : n), x, xmax = larg;
      const unsigned char *s = d->idx + (size_t)n * larg;
      uint32_t *o;
      if (y < y0 || y >= y1) continue;
      o = d->tela + (size_t)y * d->telaW;
      if ((size_t)(n + 1) * larg > feitos) xmax = (int)(feitos - (size_t)n * larg);
      if (q->esq + xmax > x1) xmax = x1 - q->esq;
      for (x = 0; x < xmax; x++) {
        int c = s[x];
        if (c == transp || c >= palN) continue;
        o[q->esq + x] = pal[c];
      }
    }
  }
  d->anterior = i;
  d->prox = (i + 1) % d->nq;

  // Lines (and columns) of the OUTPUT that the dirty area touches.
  if (dx1 <= dx0 || dy1 <= dy0) { *y0s = *y1s = 0; return i; }
  { int oy0 = 0, oy1 = d->saidaH, ox0 = 0, ox1 = d->saidaW;
    while (oy0 < d->saidaH && d->linY[oy0 + 1] <= dy0) oy0++;
    while (oy1 > oy0 && d->linY[oy1 - 1] >= dy1) oy1--;
    while (ox0 < d->saidaW && d->colX[ox0 + 1] <= dx0) ox0++;
    while (ox1 > ox0 && d->colX[ox1 - 1] >= dx1) ox1--;
    reduzir(d, ox0, oy0, ox1, oy1);
    *y0s = oy0; *y1s = oy1; }
  return i;
}

// ---------------------------------------------------------------- decode thread
//
// ONE PTHREAD PER ANIMATING GIF (and only one GIF animates at a time: the focus one). It
// decodes GIF_FILA frames ahead and sleeps when the queue fills; the main thread
// takes a ready band without waiting for anything. Each queue slot has
// its own buffer, and ownership passes through an atomic (`cheio`): 0 = the decode
// thread's, 1 = the consumer's. No lock, no Atomics.wait on the main thread
// (on Tizen that freezes the page).
//
// WHO FREES AND WHO LEAVES LAST (`refs`): gif_fio_fechar does not wait for the thread
// to finish: it only signals. The thread finishes the frame it is doing and releases everything.

struct GifFio {
  GifDec *dec;
  int saidaW, saidaH, nq, nominal;
  unsigned char *faixa[GIF_FILA];
  int quadro[GIF_FILA], atraso[GIF_FILA], y0[GIF_FILA], y1[GIF_FILA];
  atomic_int cheio[GIF_FILA];
  atomic_int parar;
  atomic_int refs;
  int leit;                       // so o consumidor mexe
  atomic_int medQuadros;
  atomic_llong medUs;
};

static double agoraMs(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void soltarFio(GifFio *f) {
  int i;
  if (atomic_fetch_sub(&f->refs, 1) != 1) return;
  gif_dec_fechar(f->dec);
  for (i = 0; i < GIF_FILA; i++) free(f->faixa[i]);
  free(f);
}

static void *fioDecode(void *arg) {
  GifFio *f = (GifFio *)arg;
  int escr = 0;
  size_t linha = (size_t)f->saidaW * 4;
  while (!atomic_load(&f->parar)) {
    int y0, y1, k;
    double t0;
    if (atomic_load_explicit(&f->cheio[escr], memory_order_acquire)) {
      // Full queue: the nearest frame only wins after a whole delay has passed
      // (20 ms at minimum), so a 4 ms nap delays nothing.
      struct timespec z = { 0, 4 * 1000 * 1000 };
      nanosleep(&z, NULL);
      continue;
    }
    t0 = agoraMs();
    k = gif_dec_proximo(f->dec, &y0, &y1);
    if (k < 0) break;
    if (y1 > y0)
      memcpy(f->faixa[escr], gif_dec_saida(f->dec) + (size_t)y0 * linha, (size_t)(y1 - y0) * linha);
    f->quadro[escr] = k;
    f->atraso[escr] = gif_dec_atraso(f->dec, k);
    f->y0[escr] = y0;
    f->y1[escr] = y1;
    atomic_fetch_add(&f->medQuadros, 1);
    atomic_fetch_add(&f->medUs, (long long)((agoraMs() - t0) * 1000.0));
    atomic_store_explicit(&f->cheio[escr], 1, memory_order_release);
    escr = (escr + 1) % GIF_FILA;
  }
  soltarFio(f);
  return NULL;
}

GifFio *gif_fio_abrir(unsigned char *b, size_t n, int saidaW, int saidaH) {
  GifFio *f;
  pthread_t t;
  int i;
  GifDec *d = gif_dec_abrir(b, n, saidaW, saidaH);
  if (!d) return NULL;
  f = (GifFio *)calloc(1, sizeof *f);
  if (!f) { gif_dec_fechar(d); return NULL; }
  f->dec = d;
  f->saidaW = saidaW; f->saidaH = saidaH; f->nq = gif_dec_quadros(d);
  for (i = 0; i < f->nq; i++) f->nominal += gif_dec_atraso(d, i);
  atomic_init(&f->refs, 2);
  atomic_init(&f->parar, 0);
  for (i = 0; i < GIF_FILA; i++) {
    atomic_init(&f->cheio[i], 0);
    f->faixa[i] = (unsigned char *)malloc((size_t)saidaW * saidaH * 4);
    if (!f->faixa[i]) break;
  }
  if (i < GIF_FILA || pthread_create(&t, NULL, fioDecode, f) != 0) {
    atomic_store(&f->refs, 1);
    soltarFio(f);
    return NULL;
  }
  pthread_detach(t);
  return f;
}

void gif_fio_tamanho(const GifFio *f, int *saidaW, int *saidaH, int *quadros) {
  if (saidaW) *saidaW = f ? f->saidaW : 0;
  if (saidaH) *saidaH = f ? f->saidaH : 0;
  if (quadros) *quadros = f ? f->nq : 0;
}

int gif_fio_nominal(const GifFio *f) { return f ? f->nominal : 0; }

int gif_fio_pegar(GifFio *f, GifFaixa *s) {
  int i;
  if (!f || !s) return 0;
  i = f->leit;
  if (!atomic_load_explicit(&f->cheio[i], memory_order_acquire)) return 0;
  s->quadro = f->quadro[i];
  s->atraso = f->atraso[i];
  s->y0 = f->y0[i];
  s->y1 = f->y1[i];
  s->px = f->faixa[i];
  return 1;
}

void gif_fio_devolver(GifFio *f) {
  if (!f) return;
  atomic_store_explicit(&f->cheio[f->leit], 0, memory_order_release);
  f->leit = (f->leit + 1) % GIF_FILA;
}

void gif_fio_fechar(GifFio *f) {
  if (!f) return;
  atomic_store(&f->parar, 1);
  soltarFio(f);
}

void gif_fio_medida(const GifFio *f, int *quadros, double *ms) {
  if (quadros) *quadros = f ? atomic_load(&((GifFio *)f)->medQuadros) : 0;
  if (ms) *ms = f ? (double)atomic_load(&((GifFio *)f)->medUs) / 1000.0 : 0.0;
}

// ---------------------------------------------------------------- animacao
#ifdef NV_GIF_ANIMA

// THE APP KEEPS THE TIME, NOT THE BROWSER (#49): the clock is here, and the
// frame only changes when the GIF's own `atraso` expires. Since 1.4.7 the decoder is
// the app too (see "why native" above).
//
// THE ARTWORK NO LONGER HOLDS THE GIF BACK. 1.4.6 held the switch at >= 400 ms while
// there was artwork in the cache queue on TVs under 4 GB, because each frame was a decode
// by the BROWSER competing for the main thread and the image Worker with the artworks
// (FPS of the profiles screen from 32-36 to 21-24 with the GIF animating). Now the
// decode is an app pthread and the main thread only does the glTexSubImage2D of the
// lines that changed. On the bench (tests/gifbanco-tizen.sh, Mac Chrome) the
// main thread spends 0.09 to 0.22 ms per frame of the GIF, with no screen frame
// above 50 ms because of it; the rule went out with its cause.
// NOT MEASURED: what the decode thread (1 to 4 ms per frame on the Mac, several
// times that on the TV's CPU) takes from the artworks on the other cores. If the TV shows artwork
// lagging while a GIF animates, that is where to go back.

static GLuint tex;
static char   preso[512];
static int    texW, texH;
static GifFio *fio;
static int    fioW, fioH, fioQ, telaW, telaH, nominal;
static int    mostrou;            // the texture already has a frame of this GIF
static double proxTroca;          // instant (ms) at which the frame on screen expires
// THE FULL LOOP, a single log line: it is what says whether the GIF keeps to its
// pace (#84 is exactly this line, "198 frames in 27604 ms").
static double inicioVolta;
static int    contouVolta;
// The stuck GIF went over budget: gif_textura returns 0 without rereading the file
// until the path changes (or gif_parar/gif_ocioso releases it).
static int    recusado;
// Slow-motion factor (gif_estica) of the stuck GIF: 1 = at the file's pace.
static double estica = 1.0;
// Last time anyone requested gif_textura (ms). It is what gif_ocioso looks at.
static double ultimoUso;
#ifndef NV_GIF_OCIOSO_MS
#define NV_GIF_OCIOSO_MS 1500
#endif
// A delay greater than this (the decode thread did not keep up with the GIF) is not paid
// back by running after it: the clock realigns to now.
#define NV_GIF_REALINHA_MS 250.0

static void soltarFioAtual(void) {
  if (fio) gif_fio_fechar(fio);
  fio = NULL;
  mostrou = 0;
}

// Opens the decode thread for `caminho` on a card of `largAlvo`. Leaves `fio`
// NULL when the GIF does not animate (and `recusado` when it is because of the budget).
static void abrir(const char *caminho, int largAlvo) {
  size_t n = 0, custo, orc;
  unsigned char *b = lerTudo(caminho, &n);
  GifQuadro q0[2];
  if (!b) return;
  if (gif_webp_suportado() && gif_webp_animado_bytes(b, n)) {
    // VP8X screen: width-1 and height-1 in 24-bit LE, in bytes 24 and 27.
    telaW = 1 + (b[24] | b[25] << 8 | b[26] << 16);
    telaH = 1 + (b[27] | b[28] << 8 | b[29] << 16);
  } else {
    if (gif_mapear(b, n, q0, 2) < 2) { free(b); return; }
    telaW = b[6] | (b[7] << 8);
    telaH = b[8] | (b[9] << 8);
  }
#ifdef NV_ANDROID
  /* Low-RAM TVs keep the same first-frame artwork without an animation worker. */
  if (gif_js_memoria_gb() < 3.0) {
    free(b); recusado = 1; return;
  }
#endif
  gif_tamanho_saida(telaW, telaH, largAlvo, &fioW, &fioH);
  fio = gif_fio_abrir(b, n, fioW, fioH);      // dono de `b` daqui em diante
  if (!fio) {
    printf("[gif] %dx%d: decodificador nao abriu (tela acima de %d px ou sem memoria): fica a foto\n",
           telaW, telaH, GIF_TELA_MAX);
    fflush(stdout);
    recusado = 1;
    return;
  }
  gif_fio_tamanho(fio, NULL, NULL, &fioQ);
  nominal = gif_fio_nominal(fio);
  // O ORCAMENTO continua valendo, agora por RITMO (#141): recusado, fica a
  // foto parada.
  custo = gif_custo(fioQ, telaW, telaH, nominal);
  orc = orcamento();
  estica = gif_estica(custo, orc);
  if (estica == 0.0) {
    printf("[gif] %d quadros %dx%d em %d ms = %.1f MB/s, acima de %.0fx o orcamento de %u MB/s: fica o primeiro quadro\n",
           fioQ, telaW, telaH, nominal, custo / (1024.0 * 1024.0), (double)GIF_ESTICA_MAX, (unsigned)(orc / (1024 * 1024)));
    fflush(stdout);
    soltarFioAtual();
    recusado = 1;
    return;
  }
  if (estica > 1.0) {
    printf("[gif] %d quadros %dx%d em %d ms = %.1f MB/s, acima do orcamento de %u MB/s: anima %.2fx mais lento\n",
           fioQ, telaW, telaH, nominal, custo / (1024.0 * 1024.0), (unsigned)(orc / (1024 * 1024)), estica);
    fflush(stdout);
  }
  texW = texH = 0;
  proxTroca = 0.0;
  inicioVolta = 0.0;
  contouVolta = 0;
  printf("[gif] %d quadros %dx%d -> %dx%d, %d ms por volta: decode nativo em fio proprio\n",
         fioQ, telaW, telaH, fioW, fioH, nominal);
  fflush(stdout);
}

static void subir(const GifFaixa *f) {
  glBindTexture(GL_TEXTURE_2D, tex);
  if (texW != fioW || texH != fioH) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, fioW, fioH, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    texW = fioW; texH = fioH;
  }
  // ONLY THE LINES THAT CHANGED. Whole lines are contiguous in the buffer, so
  // a band is a single glTexSubImage2D (WebGL 1 has no UNPACK_ROW_LENGTH).
  if (f->y1 > f->y0) {
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, f->y0, fioW, f->y1 - f->y0,
                    GL_RGBA, GL_UNSIGNED_BYTE, f->px);
    gfx_vidro_sujar();   // same name, another image: the glass hash does not see it
  }
}

GLuint gif_textura(const char *caminho, int largAlvo) {
  double agora;
  int k;
  if (!caminho || !caminho[0] || largAlvo < 8) return 0;
  agora = emscripten_get_now();
  ultimoUso = agora;
  if (!orcamento()) return 0;

  if (strcmp(preso, caminho)) {
    soltarFioAtual();
    recusado = 0;
    snprintf(preso, sizeof preso, "%s", caminho);
    abrir(caminho, largAlvo);
  } else if (fio && largAlvo > fioW + fioW / 4 && fioW < telaW) {
    // THE CARD GREW (focus enlarges the avatar): the small output would
    // look blurred. It reopens larger; until the first new frame whoever calls
    // keeps holding the texture it already has.
    soltarFioAtual();
    abrir(caminho, largAlvo);
  }
  if (recusado || !fio) return 0;
  if (!tex) {
    glGenTextures(1, &tex);
    if (!tex) return 0;
  }

  // Uploads what has expired. More than one band per call when whoever draws
  // fell behind (TV at 20 fps, GIF at 30): the bands add up, none may be skipped.
  for (k = 0; k < GIF_FILA; k++) {
    GifFaixa f;
    if (mostrou && agora < proxTroca) break;
    if (!gif_fio_pegar(fio, &f)) break;
    subir(&f);
    gif_fio_devolver(fio);
    if (!mostrou) {
      mostrou = 1;
      proxTroca = agora + f.atraso * estica;
      inicioVolta = agora;
      continue;
    }
    // Clock anchored to the PREVIOUS expiry, not to `agora`: arriving 20 ms
    // late at a frame does not push all the following ones back.
    proxTroca += f.atraso * estica;
    if (f.quadro == 0 && !contouVolta) {
      int nq = 0; double ms = 0.0;
      contouVolta = 1;
      gif_fio_medida(fio, &nq, &ms);
      printf("[gif] deu a volta nos %d quadros em %.0f ms (nominal %d ms; decode %.1f ms por quadro)\n",
             fioQ, agora - inicioVolta, nominal, nq ? ms / nq : 0.0);
      fflush(stdout);
    }
  }
  if (mostrou && agora - proxTroca > NV_GIF_REALINHA_MS) proxTroca = agora;
  return mostrou ? tex : 0;
}

void gif_parar(void) {
  if (!preso[0]) return;
  soltarFioAtual();
  preso[0] = 0;
  texW = texH = 0;
  proxTroca = 0.0;
  inicioVolta = 0.0;
  contouVolta = 0;
  recusado = 0;
}

// The texture `tex` is NOT released: it is small (the size of the card) and whoever calls keeps its
// name between samples; deleting it would leave that name pointing at nothing.
void gif_ocioso(void) {
  double agora;
  if (!preso[0]) return;
  agora = emscripten_get_now();
  if (agora - ultimoUso < NV_GIF_OCIOSO_MS) return;
  if (!recusado) {
    printf("[gif] ninguem desenha o GIF ha %.0f ms: animacao solta\n", agora - ultimoUso);
    fflush(stdout);
  }
  gif_parar();
}

int gif_recusou(const char *caminho) {
  return caminho && preso[0] && recusado && !strcmp(preso, caminho);
}

#else   /* webOS e Mac: sem animacao. Ver o cabecalho de gif.h. */

GLuint gif_textura(const char *caminho, int largAlvo) {
  (void)caminho; (void)largAlvo;
  return 0;
}
void gif_parar(void) {}
void gif_ocioso(void) {}
int gif_recusou(const char *caminho) { (void)caminho; return 0; }

#endif
