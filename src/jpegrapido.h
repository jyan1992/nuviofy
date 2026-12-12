// JPEG DECODE AT THE SIZE THAT WILL BE USED, and not at the size of the file.
//
// WHY: MEASURED on the C9 on 19/09/2026, a 736 px card made from a
// 1920x1080 background cost 400 to 700 ms on the decode thread: IMG_Load read the 2
// million pixels whole and tex_reduzir went over all of them again. libjpeg can decode at 1/2, 1/4 and 1/8
// INSIDE the DCT (scale_num/denom): a 1920 requested at 736 comes out at 960x540 straight from the
// decoder, with a quarter of the pixels to read and to reduce. It is not "skipping pixels": it is the same data
// from the transform, only without rebuilding what is going to be thrown away.
//
// LINKED BY dlopen, and not -ljpeg: the webOS SDK ships libjpeg.so.8 (turbo
// 2.1.5, API 8) and the TV only has libjpeg.so.62 (turbo 1.5.0, ABI 6b): linking
// against the SDK would die at startup. The binary opens the .so.62 at run time
// with the header vendored in src/vendor/jpeg62 (the turbo one with
// JPEG_LIB_VERSION 62, which is the 6b layout). On the Mac it opens the brew libjpeg
// with the brew header. Without a library, without the symbol or with "parameter
// struct mismatch", it returns NULL and the caller falls back to the usual IMG_Load:
// this module only shortens the path, it never closes it.
//
// It does not exist on the Tizen target (Emscripten): there the decode is the browser's.
#ifndef NV_JPEGRAPIDO_H
#define NV_JPEGRAPIDO_H
#include <SDL2/SDL.h>

// Decodes `caminho` into an SDL_Surface ABGR8888 with width >= largMax when
// the source allows (the largest DCT reduction that still covers the request).
// `larguraOriginal`/`alturaOriginal` receive the size of the FILE, not of
// what came out: this is what tex_cache keeps in fonteW to decide promotion. NULL
// when it is not a JPEG, the library is not there, or the decode failed.
SDL_Surface *jpeg_rapido_carregar(const char *caminho, int largMax,
                                  int *larguraOriginal, int *alturaOriginal);

// From bytes already in memory. Tizen: JPEG, PNG and WebP; NULL for GIF and the
// rest. LG: JPEG only (fmemopen), NULL for the rest: the caller tries the other
// readers. See the note in jpegrapido.c.
#include <stddef.h>
SDL_Surface *jpeg_rapido_carregar_mem(const unsigned char *dados, size_t n, int largMax,
                                      int *larguraOriginal, int *alturaOriginal);
#endif
