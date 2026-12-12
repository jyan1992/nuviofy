#include "jpegrapido.h"
#include "sdlcompat.h"
#include <stdio.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
// ---------------------------------------------------------------- Tizen ----
//
// SOFTWARE AGAIN, ON PURPOSE (20/09/2026, #72, log entry 10 of the AU7000).
//
// 1.3.2 sent the decode to the browser (createImageBitmap + canvas) and 1.3.3 moved that to a Worker. Both choke the screen in the same
// way: the log shows `swap=3279 ms` with FIVE live threads and ZERO files: the main thread stuck in WebGL's SwapWindow while art is being
// decoded. The reading that closes it all: canvas and getImageData on this TV go through the GPU process, the SAME one our WebGL waits on;
// every art readback serialises with the frame. 1.0.26, which the person remembers as "fast", decoded in software (IMG_Load): slow art,
// fluid screen.
//
// So JPEG goes back to software, but not to a full-size IMG_Load (13 s on a 4K, #69): the libjpeg of the Emscripten port with
// scale_denom, the same trick as the native branch below. PNG and WebP go to the browser (webp.c): createImageBitmap + canvas returns the
// pixels ALREADY at the requested size, and the full bitmap stays out of the WASM heap. There is no port of libpng or libwebp for
// Emscripten here.
//
// PNG WENT TO THE BROWSER ON 21/09/2026 (log entry 1106, D1): a 3840x2160 PNG from the collections CDN (cdn.jsdelivr.net/gh/luckynumb3rs/...)
// was going through a full-size IMG_Load: 33 MB in the fixed 256 MiB heap, a 1.5 to 3.5 s decode repeated 81 times in the same session,
// the screen frozen meanwhile. The browser already reduced WebP this way; only PNG was missing from the same bridge (navegador_decodificar,
// generic mime: the Worker only passes it on to the Blob). If the Worker does not come up, it falls back to the usual IMG_Load_RW.
#include "webp.h"
#include <stdlib.h>
#include <setjmp.h>
#include <SDL2/SDL_image.h>
#include <jpeglib.h>

typedef struct { struct jpeg_error_mgr pub; jmp_buf salto; } ErroSalto;
static void erroSai(j_common_ptr cinfo) {
  ErroSalto *e = (ErroSalto *)cinfo->err;
  { char msg[JMSG_LENGTH_MAX];
    (*cinfo->err->format_message)(cinfo, msg);
    printf("[jpeg] %s\n", msg); fflush(stdout); }
  longjmp(e->salto, 1);
}
static void semSaida(j_common_ptr cinfo) { (void)cinfo; }

static SDL_Surface *jpegEscalado(const unsigned char *dados, size_t n, int largMax,
                                 int *larguraOriginal, int *alturaOriginal) {
  struct jpeg_decompress_struct cinfo;
  ErroSalto erro;
  SDL_Surface * volatile s = NULL;
  unsigned char * volatile linha = NULL;
  memset(&cinfo, 0, sizeof cinfo);
  cinfo.err = jpeg_std_error(&erro.pub);
  erro.pub.error_exit = erroSai;
  erro.pub.output_message = semSaida;
  if (setjmp(erro.salto)) {
    jpeg_destroy_decompress(&cinfo);
    free(linha);
    if (s) SDL_FreeSurface(s);
    return NULL;
  }
  jpeg_create_decompress(&cinfo);
  jpeg_mem_src(&cinfo, (unsigned char *)dados, (unsigned long)n);
  jpeg_read_header(&cinfo, TRUE);
  if (larguraOriginal) *larguraOriginal = (int)cinfo.image_width;
  if (alturaOriginal) *alturaOriginal = (int)cinfo.image_height;
  // The largest reduction that still covers the request, the same as the native branch.
  cinfo.scale_num = 1; cinfo.scale_denom = 1;
  if (largMax > 0)
    while (cinfo.scale_denom < 8 &&
           (int)((cinfo.image_width + cinfo.scale_denom * 2 - 1) / (cinfo.scale_denom * 2)) >= largMax)
      cinfo.scale_denom *= 2;
  // The port's libjpeg 9 has no JCS_EXT_RGBA (that is turbo): it comes out as RGB and the line gets the alpha here.
  cinfo.out_color_space = JCS_RGB;
  if (cinfo.scale_denom > 1) { cinfo.dct_method = JDCT_IFAST; cinfo.do_fancy_upsampling = FALSE; }
  jpeg_calc_output_dimensions(&cinfo);
  s = nv_superficie(0, (int)cinfo.output_width, (int)cinfo.output_height, 32, SDL_PIXELFORMAT_ABGR8888);
  linha = malloc((size_t)cinfo.output_width * 3);
  if (!s || !linha) { jpeg_destroy_decompress(&cinfo); free(linha); if (s) SDL_FreeSurface(s); return NULL; }
  jpeg_start_decompress(&cinfo);
  if (cinfo.output_components != 3) { jpeg_destroy_decompress(&cinfo); free(linha); SDL_FreeSurface(s); return NULL; }
  while (cinfo.output_scanline < cinfo.output_height) {
    unsigned char *dst = (unsigned char *)s->pixels + (size_t)cinfo.output_scanline * (size_t)s->pitch;
    JSAMPROW l = (JSAMPROW)linha;
    unsigned x;
    jpeg_read_scanlines(&cinfo, &l, 1);
    for (x = 0; x < cinfo.output_width; x++) {
      dst[x * 4] = linha[x * 3]; dst[x * 4 + 1] = linha[x * 3 + 1];
      dst[x * 4 + 2] = linha[x * 3 + 2]; dst[x * 4 + 3] = 255;
    }
  }
  jpeg_finish_decompress(&cinfo);
  jpeg_destroy_decompress(&cinfo);
  free(linha);
  return s;
}

// COMMON PNG/WEBP BRIDGE: sends it to the browser (navegador_decodificar, in webp.c) and builds the SDL_Surface the way both formats need:
// same build, only the mime changes. NULL when the Worker did not answer (did not come up, or the 8 s of the futex ran out): the caller falls
// back to the local decoder.
static SDL_Surface *viaNavegador(const unsigned char *dados, size_t n, const char *mime, int largMax,
                                 int *larguraOriginal, int *alturaOriginal) {
  int w = 0, h = 0, ow = 0, oh = 0; uint8_t *px; SDL_Surface *s;
  px = navegador_decodificar(dados, n, mime, largMax > 0 ? largMax : 0, &w, &h, &ow, &oh);
  if (!px) return NULL;
  s = nv_superficie(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
  if (s) { int y; for (y = 0; y < h; y++) memcpy((char *)s->pixels + y * s->pitch, px + (size_t)y * w * 4, (size_t)w * 4); }
  free(px);
  if (larguraOriginal) *larguraOriginal = ow > 0 ? ow : w;
  if (alturaOriginal) *alturaOriginal = oh > 0 ? oh : h;
  return s;
}

SDL_Surface *jpeg_rapido_carregar_mem(const unsigned char *dados, size_t n, int largMax,
                                      int *larguraOriginal, int *alturaOriginal) {
  if (larguraOriginal) *larguraOriginal = 0;
  if (alturaOriginal) *alturaOriginal = 0;
  if (!dados || n < 16 || n > 32L * 1024 * 1024) return NULL;
  if (dados[0] == 0xFF && dados[1] == 0xD8)
    return jpegEscalado(dados, n, largMax, larguraOriginal, alturaOriginal);
  if (dados[0] == 0x89 && dados[1] == 'P' && dados[2] == 'N' && dados[3] == 'G') {
    // SMALL PNG DOES NOT GO TO THE BROWSER (22/09/2026). The bridge exists for the 3840x2160 PNG (33 MB full on the heap); a 128x128 icon is
    // 64 KB and SDL_image's libpng decodes it in 0.07 to 0.21 ms (measured on Node/WASM, audio/menu_home/play/legenda.png, 50 rounds). Through
    // the bridge, on the Samsung 1.4.1, the same icons took 8 to 17 s in the Worker's queue, and it was with them on that path that the player
    // showed a white square and the NBC logo in place of the icon. The C/JS bridge does not change pixels under test (tests/decodefila-tizen.sh),
    // so what remains suspect is the TV browser's own canvas. Up to 256x256 (IHDR) stays here: no queue, no canvas, no deadline, identical to the LG.
    SDL_Surface *s;
    if (n >= 24 && !memcmp(dados + 12, "IHDR", 4)) {
      unsigned long w = ((unsigned long)dados[16] << 24) | ((unsigned long)dados[17] << 16) | ((unsigned long)dados[18] << 8) | dados[19];
      unsigned long h = ((unsigned long)dados[20] << 24) | ((unsigned long)dados[21] << 16) | ((unsigned long)dados[22] << 8) | dados[23];
      if (w > 0 && h > 0 && w <= 256 && h <= 256) {
        SDL_RWops *rw = SDL_RWFromConstMem(dados, (int)n);
        s = rw ? IMG_Load_RW(rw, 1) : NULL;
        if (s) { if (larguraOriginal) *larguraOriginal = s->w; if (alturaOriginal) *alturaOriginal = s->h; }
        return s;
      }
    }
    // Large: browser first (already reduced, outside the WASM heap); full-size IMG_Load_RW only when the Worker did not answer.
    s = viaNavegador(dados, n, "image/png", largMax, larguraOriginal, alturaOriginal);
    if (s) return s;
    { SDL_RWops *rw = SDL_RWFromConstMem(dados, (int)n);
      s = rw ? IMG_Load_RW(rw, 1) : NULL;
      if (s) { if (larguraOriginal) *larguraOriginal = s->w; if (alturaOriginal) *alturaOriginal = s->h; }
      return s; }
  }
  if (!memcmp(dados, "RIFF", 4) && !memcmp(dados + 8, "WEBP", 4))
    return viaNavegador(dados, n, "image/webp", largMax, larguraOriginal, alturaOriginal);
  // GIF: THE FIRST FRAME, STILL (24/09/2026). Tizen's SDL_image does not read GIF ("Unsupported image format", magic 47494638): the profile
  // picture .gif out of focus stayed only on the start screen, and the cache tried again at every step back (log entries 2340/2351: the same
  // 3.4 MB GIF read and refused every 3 s). createImageBitmap of an animated GIF returns the first frame; that is the one that stays when
  // gif.c does not animate (out of focus, or outside the RAM budget).
  if (!memcmp(dados, "GIF8", 4))
    return viaNavegador(dados, n, "image/gif", largMax, larguraOriginal, alturaOriginal);
  return NULL;   // o resto: IMG_Load de sempre
}

SDL_Surface *jpeg_rapido_carregar(const char *caminho, int largMax,
                                  int *larguraOriginal, int *alturaOriginal) {
  FILE *f; long n; unsigned char *dados; SDL_Surface *s;
  if (larguraOriginal) *larguraOriginal = 0;
  if (alturaOriginal) *alturaOriginal = 0;
  if (!caminho) return NULL;
  f = fopen(caminho, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
  if (n < 16 || n > 32L * 1024 * 1024) { fclose(f); return NULL; }
  dados = malloc((size_t)n);
  if (!dados || fread(dados, 1, (size_t)n, f) != (size_t)n) { free(dados); fclose(f); return NULL; }
  fclose(f);
  s = jpeg_rapido_carregar_mem(dados, (size_t)n, largMax, larguraOriginal, alturaOriginal);
  free(dados);
  return s;
}
#elif defined(NV_ANDROID)
// BitmapFactory inSampleSize works without the optional libjpeg shared library.
#include <jni.h>
#include <android/bitmap.h>
#include <stdlib.h>

SDL_Surface *jpeg_rapido_carregar_mem(const unsigned char *dados, size_t n, int largMax,
                                      int *ow, int *oh) {
  if (ow) *ow = 0;
  if (oh) *oh = 0;
  if (!dados || n < 16 || n > 8u * 1024 * 1024 || largMax < 1) return NULL;
  JNIEnv *env = SDL_AndroidGetJNIEnv();
  jobject act = SDL_AndroidGetActivity();
  if (!env || !act) return NULL;
  SDL_Surface *s = NULL;
  jclass cls = (*env)->GetObjectClass(env, act);
  jmethodID method = (*env)->GetMethodID(env, cls, "decodeArtwork", "([BI[I)Landroid/graphics/Bitmap;");
  jbyteArray bytes = (*env)->NewByteArray(env, (jsize)n);
  jobject bitmap = NULL;
  jintArray original = (*env)->NewIntArray(env, 2);
  if (method && bytes && original) {
    (*env)->SetByteArrayRegion(env, bytes, 0, (jsize)n, (const jbyte *)dados);
    bitmap = (*env)->CallObjectMethod(env, act, method, bytes, largMax, original);
  }
  if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); bitmap = NULL; }
  /* Bounds remain available when the codec rejects pixels or runs out of
   * memory, so fallback decoders can enforce the same allocation ceiling. */
  if (original && !(*env)->ExceptionCheck(env)) {
    jint dims[2];
    (*env)->GetIntArrayRegion(env, original, 0, 2, dims);
    if (ow) *ow = dims[0];
    if (oh) *oh = dims[1];
  }
  AndroidBitmapInfo info;
  void *pixels = NULL;
  if (bitmap && AndroidBitmap_getInfo(env, bitmap, &info) == 0 &&
      info.format == ANDROID_BITMAP_FORMAT_RGBA_8888 &&
      AndroidBitmap_lockPixels(env, bitmap, &pixels) == 0) {
    s = nv_superficie(0, info.width, info.height, 32, SDL_PIXELFORMAT_ABGR8888);
    if (s) for (unsigned y = 0; y < info.height; y++)
      memcpy((char *)s->pixels + (size_t)y * s->pitch,
             (char *)pixels + (size_t)y * info.stride, (size_t)info.width * 4);
    AndroidBitmap_unlockPixels(env, bitmap);
  }
  if (bitmap) {
    jclass bc = (*env)->GetObjectClass(env, bitmap);
    jmethodID recycle = (*env)->GetMethodID(env, bc, "recycle", "()V");
    if (recycle) (*env)->CallVoidMethod(env, bitmap, recycle);
    (*env)->DeleteLocalRef(env, bc);
    (*env)->DeleteLocalRef(env, bitmap);
  }
  if (original) (*env)->DeleteLocalRef(env, original);
  if (bytes) (*env)->DeleteLocalRef(env, bytes);
  (*env)->DeleteLocalRef(env, cls);
  (*env)->DeleteLocalRef(env, act);
  return s;
}

SDL_Surface *jpeg_rapido_carregar(const char *path, int largMax, int *ow, int *oh) {
  if (ow) *ow = 0;
  if (oh) *oh = 0;
  FILE *f = path ? fopen(path, "rb") : NULL;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  rewind(f);
  if (n < 16 || n > 8L * 1024 * 1024) { fclose(f); return NULL; }
  unsigned char *bytes = malloc((size_t)n);
  SDL_Surface *s = NULL;
  if (bytes && fread(bytes, 1, (size_t)n, f) == (size_t)n)
    s = jpeg_rapido_carregar_mem(bytes, (size_t)n, largMax, ow, oh);
  free(bytes); fclose(f);
  return s;
}
#else

#include <dlfcn.h>
#include <setjmp.h>
#include <pthread.h>
#include <stddef.h>
// THE RIGHT HEADER FOR EACH LIBRARY. On the TV the .so.62 has layout 6b, and the vendored header says JPEG_LIB_VERSION 62; on the Mac the
// brew libjpeg is API 8 and the header is brew's own. Swapping one for the other gives "Wrong JPEG library version" in
// jpeg_CreateDecompress, which this module catches and answers with NULL, without bringing anything down.
#ifdef __APPLE__
#include <jpeglib.h>
#else
#include "vendor/jpeg62/jpeglib.h"
#endif

typedef struct jpeg_error_mgr *(*FnStdError)(struct jpeg_error_mgr *);
typedef void (*FnCreate)(j_decompress_ptr, int, size_t);
typedef void (*FnStdioSrc)(j_decompress_ptr, FILE *);
typedef int  (*FnReadHeader)(j_decompress_ptr, boolean);
typedef boolean (*FnStart)(j_decompress_ptr);
typedef JDIMENSION (*FnScanlines)(j_decompress_ptr, JSAMPARRAY, JDIMENSION);
typedef boolean (*FnFinish)(j_decompress_ptr);
typedef void (*FnDestroy)(j_decompress_ptr);
typedef void (*FnCalc)(j_decompress_ptr);

static struct {
  void *h;
  FnStdError stdError; FnCreate create; FnStdioSrc stdioSrc; FnReadHeader readHeader;
  FnStart start; FnScanlines scanlines; FnFinish finish; FnDestroy destroy; FnCalc calc;
  int tentado, ok;
} lib;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

static void *sym(const char *n) { return lib.h ? dlsym(lib.h, n) : NULL; }

static int abrir(void) {
  pthread_mutex_lock(&trava);
  if (!lib.tentado) {
    static const char *NOMES[] = {
#ifdef __APPLE__
      "/opt/homebrew/lib/libjpeg.8.dylib", "libjpeg.8.dylib", "libjpeg.dylib",
#elif defined(NV_ANDROID)
      "libjpeg.so",   // embedded in the APK (jniLibs); without it, it falls back to IMG_Load
#else
      "libjpeg.so.62", "/usr/lib/libjpeg.so.62",
#endif
      NULL };
    int i;
    lib.tentado = 1;
    for (i = 0; NOMES[i] && !lib.h; i++) lib.h = dlopen(NOMES[i], RTLD_NOW | RTLD_LOCAL);
    if (lib.h) {
      lib.stdError   = (FnStdError)sym("jpeg_std_error");
      lib.create     = (FnCreate)sym("jpeg_CreateDecompress");
      lib.stdioSrc   = (FnStdioSrc)sym("jpeg_stdio_src");
      lib.readHeader = (FnReadHeader)sym("jpeg_read_header");
      lib.start      = (FnStart)sym("jpeg_start_decompress");
      lib.scanlines  = (FnScanlines)sym("jpeg_read_scanlines");
      lib.finish     = (FnFinish)sym("jpeg_finish_decompress");
      lib.destroy    = (FnDestroy)sym("jpeg_destroy_decompress");
      lib.calc       = (FnCalc)sym("jpeg_calc_output_dimensions");
      lib.ok = lib.stdError && lib.create && lib.stdioSrc && lib.readHeader &&
               lib.start && lib.scanlines && lib.finish && lib.destroy && lib.calc;
    }
    printf("[jpeg] decode escalado: %s\n", lib.ok ? "libjpeg do sistema aberta" : "sem libjpeg, fica o IMG_Load");
    fflush(stdout);
  }
  pthread_mutex_unlock(&trava);
  return lib.ok;
}

// THE libjpeg ERROR IS longjmp, as the manual says: error_exit cannot return. The jmp_buf lives next to the cinfo, one per decode, so two
// decode threads do not trample each other.
typedef struct { struct jpeg_error_mgr pub; jmp_buf salto; } ErroSalto;
static void erroSai(j_common_ptr cinfo) {
  ErroSalto *e = (ErroSalto *)cinfo->err;
  // The message goes to the log once per file: it is the only clue that an art fell onto the slow path. No credential at all in an art URL.
  { char msg[JMSG_LENGTH_MAX];
    (*cinfo->err->format_message)(cinfo, msg);
    printf("[jpeg] %s\n", msg); fflush(stdout); }
  longjmp(e->salto, 1);
}
static void semSaida(j_common_ptr cinfo) { (void)cinfo; }   // avisos: silencio

static SDL_Surface *carregarDeFILE(FILE *f, int largMax,
                                   int *larguraOriginal, int *alturaOriginal) {
  struct jpeg_decompress_struct cinfo;
  ErroSalto erro;
  SDL_Surface * volatile s = NULL;   /* volatile: sobrevive ao longjmp */
  unsigned char magia[2];
  // Only JPEG gets in: PNG and WebP keep going through the usual readers.
  if (fread(magia, 1, 2, f) != 2 || magia[0] != 0xFF || magia[1] != 0xD8) { fclose(f); return NULL; }
  rewind(f);

  memset(&cinfo, 0, sizeof cinfo);
  cinfo.err = lib.stdError(&erro.pub);
  erro.pub.error_exit = erroSai;
  erro.pub.output_message = semSaida;
  if (setjmp(erro.salto)) {
    lib.destroy(&cinfo);
    fclose(f);
    if (s) SDL_FreeSurface(s);
    return NULL;
  }
  lib.create(&cinfo, JPEG_LIB_VERSION, sizeof(struct jpeg_decompress_struct));
  lib.stdioSrc(&cinfo, f);
  lib.readHeader(&cinfo, TRUE);
  if (larguraOriginal) *larguraOriginal = (int)cinfo.image_width;
  if (alturaOriginal) *alturaOriginal = (int)cinfo.image_height;

  // THE LARGEST REDUCTION THAT STILL COVERS THE REQUEST: 1/2 while half of it is >= largMax, and so on down to 1/8. A 1920 requested at 736
  // comes out 960; requested at 1920 it comes out whole; a 500 requested at 256 comes out whole (250 would not cover it).
  cinfo.scale_num = 1; cinfo.scale_denom = 1;
  while (cinfo.scale_denom < 8 &&
         (int)((cinfo.image_width + cinfo.scale_denom * 2 - 1) / (cinfo.scale_denom * 2)) >= largMax)
    cinfo.scale_denom *= 2;
  // Bytes R,G,B,A in memory = SDL_PIXELFORMAT_ABGR8888, the format of every texture in the app: nothing to convert afterwards. JCS_EXT_RGBA
  // has existed in turbo since 1.1: the TV's .so.62 is 1.5.
  cinfo.out_color_space = JCS_EXT_RGBA;
  // Cheaper where it is not seen: the fast DCT and simple upsampling cost less, and the difference disappears in an art that is going to be
  // reduced anyway. At 1:1 scale (the 1920 hero) the usual decode stays, pixel by pixel.
  if (cinfo.scale_denom > 1) { cinfo.dct_method = JDCT_IFAST; cinfo.do_fancy_upsampling = FALSE; }
  lib.calc(&cinfo);

  s = nv_superficie(0, (int)cinfo.output_width, (int)cinfo.output_height, 32,
                    SDL_PIXELFORMAT_ABGR8888);
  if (!s) { lib.destroy(&cinfo); fclose(f); return NULL; }
  lib.start(&cinfo);
  if (cinfo.output_components != 4) {   // a biblioteca recusou o RGBA: nao arrisca
    lib.destroy(&cinfo); fclose(f); SDL_FreeSurface(s); return NULL;
  }
  while (cinfo.output_scanline < cinfo.output_height) {
    JSAMPROW linha = (JSAMPROW)((unsigned char *)s->pixels + (size_t)cinfo.output_scanline * (size_t)s->pitch);
    lib.scanlines(&cinfo, &linha, 1);
  }
  lib.finish(&cinfo);
  lib.destroy(&cinfo);
  fclose(f);
  return s;
}

SDL_Surface *jpeg_rapido_carregar(const char *caminho, int largMax,
                                  int *larguraOriginal, int *alturaOriginal) {
  FILE *f;
  if (larguraOriginal) *larguraOriginal = 0;
  if (alturaOriginal) *alturaOriginal = 0;
  if (!caminho || largMax < 1) return NULL;
  if (!abrir()) return NULL;
  f = fopen(caminho, "rb");
  if (!f) return NULL;
  return carregarDeFILE(f, largMax, larguraOriginal, alturaOriginal);
}

// THE DOWNLOAD BYTES, WITHOUT GOING THROUGH THE DISK (22/09/2026). On the LG the network thread now hands the body to the decode at once,
// and the write to the cache goes to a background thread (tex_cache.c, filaGrav). fmemopen and not jpeg_mem_src: the TV's .so.62 is ABI 6b,
// where jpeg_mem_src is not guaranteed; the usual stdio_src reads from the memory FILE just as it reads from a file. JPEG only: PNG and WebP
// have their own readers in memory (IMG_Load_RW, webp_carregar_larg_mem).
SDL_Surface *jpeg_rapido_carregar_mem(const unsigned char *dados, size_t n, int largMax,
                                      int *larguraOriginal, int *alturaOriginal) {
  FILE *f;
  if (larguraOriginal) *larguraOriginal = 0;
  if (alturaOriginal) *alturaOriginal = 0;
  if (!dados || n < 16 || largMax < 1 || dados[0] != 0xFF || dados[1] != 0xD8) return NULL;
  if (!abrir()) return NULL;
  f = fmemopen((void *)dados, n, "rb");
  if (!f) return NULL;
  return carregarDeFILE(f, largMax, larguraOriginal, alturaOriginal);
}
#endif
