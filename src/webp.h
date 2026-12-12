// WebP through dlopen of the DEVICE's libwebp. The TV's SDL2_image was not built with WebP ("WEBP images are not supported"), but /usr/lib/libwebp.so.7 exists
// on the system. The account's collections come from the Xperience CDN in .webp, 149 of
// 169 folders, and without this the whole home of them was an empty card.
#ifndef NV_WEBP_H
#define NV_WEBP_H
#include <SDL2/SDL.h>
// New ABGR8888 surface (the caller frees it) or NULL when it is not WebP, the
// lib does not exist or the decoding failed. Never prints in the "not WebP" case.
SDL_Surface *webp_carregar(const char *caminho);
// The same thing ALREADY REDUCED to `largMax` width when the file is larger
// (0 = full size). `ow`/`oh` receive the size of the FILE, which is what
// tex_cache keeps in fonteW to decide promotion. On the LG the reduction happens
// inside libwebp (use_scaling); on Tizen, in the browser's canvas. In both
// the full-size RGBA block never exists, and that is what matters for a background of
// 3840x2160 (33 MB full, 8 MB at 1920).
SDL_Surface *webp_carregar_larg(const char *caminho, int largMax, int *ow, int *oh);
#include <stddef.h>
SDL_Surface *webp_carregar_larg_mem(const unsigned char *dados, size_t n, int largMax,
                                    int *ow, int *oh);

#ifdef __EMSCRIPTEN__
// THE BRIDGE TO THE BROWSER'S DECODER, for any format it reads (`mime`: image/png, image/webp, image/gif, the size comes from the
// header, so only these three; from GIF the first frame comes out; JPEG returns
// NULL). Blocks the calling thread
// (never the main one). Returns malloc'd RGBA with width <= largMax when
// largMax > 0, the reduction happens on the canvas, with the whole bitmap OUTSIDE the
// WASM heap; `ow`/`oh` receive the original size. See jpegrapido.c for
// the why: on Tizen the software IMG_Load of a 3840x2160 took 10-17 s and
// 33 MB of the 256 MiB heap (logs of #69/#68).
#include <stdint.h>
#include <stddef.h>
// Creates the decode Worker and the direct channel (decode thread -> Worker, without the
// main thread; see webp.c). Call on the main thread, at startup, before
// the first decode thread exists. Idempotent; from a pthread, it only schedules.
void navegador_iniciar(void);
uint8_t *navegador_decodificar(const unsigned char *dados, size_t n, const char *mime,
                               int largMax, int *lw, int *lh, int *ow, int *oh);
// Requests that passed the deadline and whose Worker has not finished yet: the C side
// frees none of them until then. Frees the ones already dropped and returns how many are left
// (tests/decodefila-tizen.sh checks that it reaches zero).
int navegador_abandonados_vivos(void);
#endif
#endif
