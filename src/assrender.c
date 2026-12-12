#include "nuviofyrepo.h"
#include "assrender.h"
#include "legfontes.h"

#include <pthread.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

#include <dirent.h>
#include <sys/stat.h>

/* THE SYSTEM FONT FOLDER IS NOT ONLY FONTS. On the C9, /usr/share/fonts
 * carries firmware tables (arib_mrg_v5-10.bin and similar) next to the .ttf files.
 * ass_set_fonts_dir handed EVERYTHING to libass as an in-memory font, and each
 * file that is not a font became "[libass] Error opening memory font" in the log
 *: besides being read whole into memory for nothing. Here the folder is read
 * by the app, with the same criterion as libass (regular file, no dot at the
 * start, no descent into subfolders), but only passes what has a TrueType/OpenType
 * font signature: 00 01 00 00, "OTTO", "true", "typ1" or the "ttcf" collection. */
int assrender_bytes_sao_fonte(const void *dados, size_t n) {
  const unsigned char *p = (const unsigned char *)dados;
  if (!p || n < 4) return 0;
  return (p[0] == 0 && p[1] == 1 && p[2] == 0 && p[3] == 0) ||
         !memcmp(p, "OTTO", 4) || !memcmp(p, "true", 4) ||
         !memcmp(p, "typ1", 4) || !memcmp(p, "ttcf", 4);
}

int assrender_ler_pasta_fontes(const char *dir,
                               void (*cb)(const char *nome, const void *dados,
                                          size_t tam, void *u),
                               void *u, int *ignorados) {
  DIR *d;
  struct dirent *e;
  int lidas = 0, fora = 0;
  if (ignorados) *ignorados = 0;
  if (!dir || !*dir || !(d = opendir(dir))) return 0;
  while ((e = readdir(d)) != NULL) {
    char caminho[1024];
    struct stat st;
    unsigned char cab[4];
    FILE *f;
    char *buf;
    if (e->d_name[0] == '.') continue;
    snprintf(caminho, sizeof caminho, "%s/%s", dir, e->d_name);
    if (stat(caminho, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 4 ||
        (unsigned long long)st.st_size > (unsigned long long)INT_MAX) continue;
    f = fopen(caminho, "rb");
    if (!f) continue;
    if (fread(cab, 1, 4, f) != 4 || !assrender_bytes_sao_fonte(cab, 4)) {
      fclose(f); fora++; continue;
    }
    buf = malloc((size_t)st.st_size);
    if (buf && fseek(f, 0, SEEK_SET) == 0 &&
        fread(buf, 1, (size_t)st.st_size, f) == (size_t)st.st_size) {
      if (cb) cb(e->d_name, buf, (size_t)st.st_size, u);
      lidas++;
    }
    free(buf);
    fclose(f);
  }
  closedir(d);
  if (ignorados) *ignorados = fora;
  return lidas;
}

/* The app's font folder that libass reads (Noto Naskh included). `wasm` is
 * __EMSCRIPTEN__: there SDL_GetBasePath returns "/" and the fonts live in /app/fonts. */
void assrender_pasta_fontes_app(const char *base, int wasm, char *out, size_t n) {
  if (n == 0) return;
  out[0] = 0;
  if (wasm) { snprintf(out, n, "%s", "/app/fonts"); return; }
  if (base) snprintf(out, n, "%sfonts", base);
  if (access(out, R_OK)) snprintf(out, n, "%s", "deploy/app/fonts");
}

/* #369: libass does not fall back to "any font with the glyph" when the fonts are
 * the in-memory ones (no fontconfig: Android, .tpk, wasm): the Thai of an ASS track
 * with the "Arial"/Inter style came out as .notdef even with NotoSansThai already
 * delivered. Each run of Thai (U+0E00-0E7F, E0 B8/B9 xx) outside override tags
 * gets {\fnNoto Sans Thai} ... {\fn}, the same trick as the plain Arabic text
 * (plainass.c). It only runs if the font reached libass. */
static int ass_byte_tailandes(const unsigned char *p) {
  return p[0] == 0xE0 && (p[1] == 0xB8 || p[1] == 0xB9) && (p[2] & 0xC0) == 0x80;
}
char *assrender_marcar_tailandes(const char *txt) {
  static const char ini[] = "{\\fnNoto Sans Thai}", fim[] = "{\\fn}";
  size_t n = strlen(txt), cap = n + 1, i, o = 0;
  int achou = 0, chaves = 0, em = 0;
  char *out;
  for (i = 0; i + 2 < n; i++)
    if (ass_byte_tailandes((const unsigned char *)txt + i)) { achou = 1; cap += sizeof ini + sizeof fim; i += 2; }
  if (!achou) return NULL;
  if (!(out = (char *)malloc(cap))) return NULL;
  for (i = 0; i < n;) {
    if (txt[i] == '{') chaves = 1;
    if (txt[i] == '}') chaves = 0;
    if (!chaves && i + 2 < n && ass_byte_tailandes((const unsigned char *)txt + i)) {
      if (!em) { memcpy(out + o, ini, sizeof ini - 1); o += sizeof ini - 1; em = 1; }
      memcpy(out + o, txt + i, 3); o += 3; i += 3; continue;
    }
    if (em) { memcpy(out + o, fim, sizeof fim - 1); o += sizeof fim - 1; em = 0; }
    out[o++] = txt[i++];
  }
  if (em) { memcpy(out + o, fim, sizeof fim - 1); o += sizeof fim - 1; }
  out[o] = 0;
  return out;
}

#ifdef NV_ASS_LIBASS
#include <SDL2/SDL.h>
#include <ass/ass.h>
#include "gfx.h"
#include "bidi.h"

#define ASS_TEX_INICIAL 64

typedef struct {
  GLuint tex;
  int w, h;
} AssTex;

typedef struct {
  int x, y, w, h, stride, type;
  unsigned color;
  unsigned char *bitmap;
} AssCpuImage;

typedef struct {
  AssCpuImage *images;
  int count;
  unsigned generation, serial;
  size_t bytes;
  long long ms;          // instant (video clock) that this frame shows
  long long inicioMax;   // largest Start of the live events in ms; -1 no event
  float ox, oy;          // corner of the video area on screen when it was rendered
  int k;                 // target pixels per layout unit: the frame was rendered k times larger (#335)
} AssCpuFrame;

static pthread_mutex_t assTrava = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t assFilaTrava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t assFilaCond = PTHREAD_COND_INITIALIZER;
static pthread_t assWorker;
static int assWorkerCriado, assTrackAtivo, assWorkerParar, assPedidoPendente;
static int assTextoSimples;
static PlainAssStyle plainPed, plainApl;
static int plainPedValido, plainAplValido;
static ASS_Style *authoredStyles;
static int authoredStyleCount;

static void ass_authored_styles_free(void) {
  for (int i = 0; i < authoredStyleCount; i++) free(authoredStyles[i].FontName);
  free(authoredStyles); authoredStyles = NULL; authoredStyleCount = 0;
}
/* Protected by assTrava. Re-evaluate active cues only at a timing boundary
 * or after seeking, not on every video frame. */
static int plainTimingValid;
static long long plainLastTime, plainNextBoundary;
static uint64_t plainActiveSet;
static int assProntoValido, assAtualValido;
static double assPedidoMs;
static unsigned assPedidoGeracao, assPedidoSerial, assSerial;
static unsigned assEpoch;
static AssCpuFrame assPronto, assAtual;
static double assUltimoPedidoMs;
static unsigned assUltimoPedidoGeracao;
static int assTemUltimoPedido;
static int assEventos, assFontes, assResolucaoFonte;
static long long assCoberturaIni, assCoberturaFim;
static ASS_Library *assLib;
static ASS_Renderer *assRenderer;
static ASS_Track *assTrack;
static unsigned assTrackGeracao;
static AssTex *assTex;
static int assTexCap;
static int assTexResetar;
static int assFrameW, assFrameH;
/* VIDEO AREA. libass drew on a fixed 1920x1080 frame, as if the video filled the
 * whole screen: on a 4:3 a sign at \pos(64,48) fell at x=195,
 * INSIDE the black bar (the video starts at x=240); on a 2.39:1 it fell in the top
 * bar and 33 % bigger. The libass frame is now the rectangle in which the video
 * appears, and the storage is the size of the decoded frame: what mpv does
 * and what the web app's ass.js does with "video_height" resampling.
 * The graphics thread REQUESTS (layPed*, under assFilaTrava) and the worker APPLIES
 * before the next render (layApl*, under assTrava): the graphics thread never waits
 * for an ass_render_frame to change the layout. */
static float layPedX, layPedY;
static int layPedW = 1920, layPedH = 1080, layPedVW = 1920, layPedVH = 1080;
static double layPedEscala = 1.0;
static int layPedK = 1;
static int layAplW, layAplH, layAplVW, layAplVH;
static double layAplEscala;
static unsigned assGeracao;
static int assCorAtiva, assCorR, assCorG, assCorB;
static unsigned long long assUltimoRenderUs;
static size_t assBytesQuadro;
/* Frame PUBLISHED last (epoch + generation): with libass's `changed` at
 * zero, the new frame is identical to it and needs no copy, publication
 * nor resend to the GPU. */
static unsigned assProduzidoEpoch, assProduzidoGeracao;
static int assProduziu;
/* Texture: serial of the frame whose images are in the textures, and the color used.
 * Resending everything every frame (what used to be done) costs the RGBA conversion of
 * all the glyphs 60 times a second. */
static unsigned assTexSerial;
static int assTexCorChave = -1;
/* Medidas (#92): o dono ve "atrasada e piscando"; o log precisa dizer quanto. */
static struct {
  long quadros, trocas, renders, iguais, piscas, vaziosPisca, falas;
  unsigned long long renderSomaUs, renderMaxUs;
  long long atrasoSoma, atrasoMax;
  int textoAnterior, vazios;
  long long ultimoTextoMs, ultimoInicioLogado;
  double ultimoRelatorio;
} assMed;
static pthread_mutex_t assDiagTrava = PTHREAD_MUTEX_INITIALIZER;
static char assDiag[160] = "libass pronto";

static void ass_diag(const char *s) {
  pthread_mutex_lock(&assDiagTrava);
  snprintf(assDiag, sizeof assDiag, "%s", s ? s : "");
  pthread_mutex_unlock(&assDiagTrava);
}

static void ass_mensagem(int nivel, const char *fmt, va_list args, void *dados) {
  char linha[768];
  (void)dados;
  vsnprintf(linha, sizeof linha, fmt, args);
  if (strstr(linha, "fontselect:")) assResolucaoFonte++;
  /* Only up to MSGL_INFO (4), the same cut as libass's default callback (which
   * stops at 5). Levels 6-7 are per-frame and per-glyph debugging. */
  if (nivel > 4) return;
  fprintf(stderr, "[libass] %s\n", linha);
}

/* ATTACHED FONTS ALREADY DELIVERED TO libass (#92, crash on the C9 on 22/09/2026).
 *
 * libass does NOT accept emptying the font list and continuing to render.
 * ass_start_frame keeps how many fonts it has already passed to fontselect
 * (num_emfonts) and, when the library changes size, asserts that it only GREW:
 *   assert(library->num_fontdata > num_emfonts)
 * ass_clear_fonts zeroes num_fontdata and leaves num_emfonts as it was; the next
 * attached font (or none) makes the count smaller, and the following frame ABORTS the
 * app. MEASURED: tests/ass_fontes.sh reproduces it with the Homebrew libass 0.17.5, and
 * the C9 log dies at "ass_render.c:3069: ass_start_frame: Assertion" right
 * after the SECOND delivery of mkvass: which is the one calling
 * assrender_limpar_fontes on every batch.
 *
 * The fix "clear and call ass_set_fonts again" zeroes the count, but the new
 * fontselect rereads the font folder: on the C9 that is /usr/share/fonts, 106 MB and
 * 29 files loaded into memory: on every mkvass batch and every track
 * change. So the list ONLY GROWS: each font enters once (name + size + content
 * sample) and stays for the next tracks. Only when the accumulated set
 * passes the ceiling is the library restarted in full, with ass_set_fonts
 * right after ass_clear_fonts: the costly part stays in the rare case. */
typedef struct { char nome[96]; size_t tam; unsigned long long amostra; } AssFonteVista;
#define ASS_FONTES_MAX 192
#define ASS_FONTES_TETO_BYTES (96u * 1024u * 1024u)
static AssFonteVista assFontesVistas[ASS_FONTES_MAX];
static int assNFontesVistas;
static size_t assBytesFontesVistas;
static char assFallbackFont[768], assFonteLocal[768];
static int assFonteRegistrada;
#define ASS_ATUAIS_MAX 32
#define ASS_ATUAIS_BYTES (32u * 1024u * 1024u)
typedef struct { char nome[256]; unsigned char *dados; size_t tam; } AssFonteAtual;
static AssFonteAtual assFontesAtuais[ASS_ATUAIS_MAX];
static int assNFontesAtuais, assAtuaisCompletas = 1;
static size_t assBytesAtuais;
static void ass_atuais_limpar_locked(void) {
  for (int i = 0; i < assNFontesAtuais; i++) free(assFontesAtuais[i].dados);
  memset(assFontesAtuais, 0, sizeof assFontesAtuais);
  assNFontesAtuais = 0; assBytesAtuais = 0; assAtuaisCompletas = 1;
}
static void ass_atual_guardar_locked(const char *nome, const void *dados, size_t n) {
  if (!assAtuaisCompletas) return;
  for (int i = 0; i < assNFontesAtuais; i++) {
    const AssFonteAtual *f = &assFontesAtuais[i];
    if (f->tam == n && !strcmp(f->nome, nome) && !memcmp(f->dados, dados, n)) return;
  }
  unsigned char *copia = NULL;
  if (strlen(nome) < sizeof assFontesAtuais[0].nome && assNFontesAtuais < ASS_ATUAIS_MAX &&
      n <= ASS_ATUAIS_BYTES - assBytesAtuais) copia = malloc(n);
  if (!copia) {
    ass_atuais_limpar_locked(); assAtuaisCompletas = 0;
    return; /* Keep the original renderer path; never replay a partial batch. */
  }
  AssFonteAtual *f = &assFontesAtuais[assNFontesAtuais++];
  memcpy(copia, dados, n); f->dados = copia; f->tam = n;
  snprintf(f->nome, sizeof f->nome, "%s", nome); assBytesAtuais += n;
}
static unsigned char *ass_fonte_local_ler(const char *path, size_t *n) {
  struct stat st; *n = 0;
  if (lstat(path, &st) || !S_ISREG(st.st_mode) || st.st_size < 12 ||
      (unsigned long long)st.st_size > LEGFONTE_MAX_BYTES) return NULL;
  FILE *f = fopen(path, "rb"); if (!f) return NULL;
  unsigned char *b = malloc((size_t)st.st_size);
  if (b && fread(b, 1, (size_t)st.st_size, f) == (size_t)st.st_size &&
      fgetc(f) == EOF && !ferror(f) && assrender_bytes_sao_fonte(b, (size_t)st.st_size)) *n = (size_t)st.st_size;
  fclose(f);
  if (!*n) { free(b); b = NULL; }
  return b;
}

static unsigned long long ass_amostra_fonte(const unsigned char *p, size_t n) {
  unsigned long long h = 1469598103934665603ULL;
  size_t i, pedaco = n < 65536u ? n : 65536u;
  for (i = 0; i < pedaco; i++) { h ^= p[i]; h *= 1099511628211ULL; }
  for (i = n - pedaco; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; }
  return h;
}

/* The system font folder, read by assrender_ler_pasta_fontes instead of
 * ass_set_fonts_dir. Kept because ass_clear_fonts (the attached-font ceiling) removes
 * these along with the rest, and they need to come back before the next ass_set_fonts. */
static char assPastaFontes[640], assPastaFontesApp[640];
static int assUsaSistema;
static int assVistoNaskh;          /* NotoNaskhArabic-Regular chegou ao libass nesta carga */
static int assNaskhBold;           /* NotoNaskhArabic-Bold chegou ao libass nesta carga (#335) */
static int assVistoThai;           /* NotoSansThai-Regular chegou ao libass nesta carga (#369) */
static char assPastaExtra[640];    /* NV_TPK: pasta de fontes baixadas (dados/fontes) */
static void ass_fonte_da_pasta(const char *nome, const void *dados, size_t tam, void *u) {
  (void)u;
  if (!strcmp(nome, "NotoNaskhArabic-Regular.ttf")) assVistoNaskh = 1;
  if (!strcmp(nome, "NotoNaskhArabic-Bold.ttf")) assNaskhBold = 1;
  if (!strcmp(nome, "NotoSansThai-Regular.ttf")) assVistoThai = 1;
  /* The UI subset shares the family name but lacks mixed-script glyphs.
   * Plain subtitles use the verified complete face; leave UI selection intact. */
  if (!strcmp(nome, "NotoNaskhArabic-Subset.ttf")) return;
  ass_add_font(assLib, nome, (const char *)dados, (int)tam);
}
#ifdef NV_TPK
static int assNaskhFalhou;         /* the full one did not arrive: the interface cut is used */
static void ass_subset_naskh_locked(void) {
  /* Without the full one (no network, tag missing) the interface cut still has the
   * letters: no joining, but readable, instead of squares. */
  char r[700]; FILE *f; long n = 0; char *b;
  if (!assLib || !assPastaFontesApp[0]) return;
  snprintf(r, sizeof r, "%s/NotoNaskhArabic-Subset.ttf", assPastaFontesApp);
  if (!(f = fopen(r, "rb"))) return;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  if (n > 4 && n < (1L << 22) && (b = malloc((size_t)n))) {
    if (fread(b, 1, (size_t)n, f) == (size_t)n) {
      ass_add_font(assLib, "NotoNaskhArabic-Subset.ttf", b, (int)n);
      fprintf(stderr, "[libass] sem NotoNaskhArabic-Regular: usando o recorte da interface\n");
    }
    free(b);
  }
  fclose(f);
}
#endif
static void ass_carregar_pasta_locked(void) {
  int ignorados = 0, lidas;
  if (!assLib || !assPastaFontes[0]) return;
  assNaskhBold = 0;
  assVistoThai = 0;
  lidas = assUsaSistema ? assrender_ler_pasta_fontes(assPastaFontes, ass_fonte_da_pasta, NULL, &ignorados) : 0;
  assVistoNaskh = 0;
  if (assPastaFontesApp[0] && (!assUsaSistema || strcmp(assPastaFontesApp, assPastaFontes)))
    assrender_ler_pasta_fontes(assPastaFontesApp, ass_fonte_da_pasta, NULL, NULL);
#ifdef NV_TPK
  /* The .tpk's res/ is the one from the INSTALL (auto-update only swaps the .so), so
   * NotoNaskhArabic-Regular.ttf, new in 2.0.2, is missing for whoever updated from
   * inside the app: libass did not find "Noto Naskh Arabic" and fell back to Inter, which
   * has no Arabic (little squares). The copy downloaded from the tag goes to dados/fontes. */
  if (assPastaExtra[0]) assrender_ler_pasta_fontes(assPastaExtra, ass_fonte_da_pasta, NULL, NULL);
  if (!assVistoNaskh && assNaskhFalhou) ass_subset_naskh_locked();
#endif
  plainass_arabic_bold = assNaskhBold;
  fprintf(stderr, "[libass] pasta %s: %d fonte(s); %d arquivo(s) que nao sao fonte ignorado(s)\n",
          assPastaFontes, lidas, ignorados);
}

static void ass_aplicar_fontes_locked(void) {
  if (!assRenderer) return;
  ass_set_fonts(assRenderer, assFallbackFont[0] ? assFallbackFont : NULL, "Arial",
                ASS_FONTPROVIDER_AUTODETECT, NULL, 1);
}

// Explicit selection changes only. Routine packet delivery keeps the original
// font cache path; a full current batch lets us restore attachment precedence.
static void ass_fontes_reconstruir_locked(const unsigned char *selecionada, size_t n) {
  ass_clear_fonts(assLib);
  if (selecionada) ass_add_font(assLib, assFonteLocal, (const char *)selecionada, (int)n);
  assFonteRegistrada = selecionada != NULL;
  ass_carregar_pasta_locked();
  assNFontesVistas = 0; assBytesFontesVistas = 0;
  for (int i = 0; i < assNFontesAtuais; i++) {
    const AssFonteAtual *f = &assFontesAtuais[i];
    ass_add_font(assLib, f->nome, (const char *)f->dados, (int)f->tam);
    AssFonteVista *v = &assFontesVistas[assNFontesVistas++];
    snprintf(v->nome, sizeof v->nome, "%.95s", f->nome);
    v->tam = f->tam; v->amostra = ass_amostra_fonte(f->dados, f->tam);
    assBytesFontesVistas += f->tam;
  }
  ass_aplicar_fontes_locked();
}

static void ass_iniciar_locked(int sistema) {
  char fontDir[640] = "";
  char fallbackFont[768] = "";
  struct timespec t0, t1;
  if (assLib) {
    if (sistema && !assUsaSistema) {
      assUsaSistema = 1; ass_carregar_pasta_locked(); ass_aplicar_fontes_locked();
    }
    return;
  }
  assUsaSistema = sistema;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  assLib = ass_library_init();
  if (!assLib) { ass_diag("libass: falha ao iniciar biblioteca"); return; }
  ass_set_message_cb(assLib, ass_mensagem, NULL);
  ass_set_extract_fonts(assLib, 1);
  assRenderer = ass_renderer_init(assLib);
  if (!assRenderer) {
    ass_library_done(assLib); assLib = NULL;
    ass_diag("libass: falha ao iniciar renderer"); return;
  }
  ass_set_shaper(assRenderer, ASS_SHAPING_COMPLEX);
  /* Attached fonts still have priority. The platform folder helps
   * libass resolve installed families; Inter, shipped with the app,
   * avoids empty text when the requested family does not exist. */
#ifdef __EMSCRIPTEN__
  snprintf(fontDir, sizeof fontDir, "%s", "/usr/share/fonts");
  snprintf(fallbackFont, sizeof fallbackFont, "%s", "/app/fonts/InterDisplay-Regular.ttf");
  if (access(fontDir, R_OK) != 0) snprintf(fontDir, sizeof fontDir, "%s", "/app/fonts");
#else
  {
    char *base = SDL_GetBasePath();
    if (base) {
      snprintf(fontDir, sizeof fontDir, "%sfonts", base);
      snprintf(fallbackFont, sizeof fallbackFont, "%sfonts/InterDisplay-Regular.ttf", base);
      SDL_free(base);
    }
    if (access(fontDir, R_OK) != 0)
      snprintf(fontDir, sizeof fontDir, "%s", "deploy/app/fonts");
    if (access(fallbackFont, R_OK) != 0)
      snprintf(fallbackFont, sizeof fallbackFont, "%s", "deploy/app/fonts/InterDisplay-Regular.ttf");
#ifdef NV_ANDROID
    /* Android: the font folder is the one NuvioActivity extracted (<arte>/../fonts,
     * already found above). There is no /usr/share/fonts; the system only comes in
     * as a last resort for the fallback font. */
    {
      const char *env = getenv("NUVIO_ARTE");
      if (env && env[0]) {
        char r[512];
        snprintf(r, sizeof r, "%s/../fonts", env);
        if (access(r, R_OK) == 0) {
          snprintf(fontDir, sizeof fontDir, "%s", r);
          snprintf(fallbackFont, sizeof fallbackFont, "%s/InterDisplay-Regular.ttf", r);
        }
      }
    }
    if (access(fallbackFont, R_OK) != 0 && access("/system/fonts/Roboto-Regular.ttf", R_OK) == 0)
      snprintf(fallbackFont, sizeof fallbackFont, "%s", "/system/fonts/Roboto-Regular.ttf");
#elif defined(NV_TPK)
    /* .tpk (Samsung): SDL_GetBasePath is the .NET host's directory, not the
     * package's. The host passes the art in NUVIO_TPK_ARTE (src/tpk.c) and fonts/ sits
     * next to art/ (the same count as txt_iniciar). Without fontconfig and without a
     * system folder: the fonts are the app's, delivered to libass in memory. */
    {
      const char *env = getenv("NUVIO_TPK_ARTE");
      if (env && env[0]) {
        char r[640];
        snprintf(r, sizeof r, "%s/../fonts", env);
        if (access(r, R_OK) == 0) {
          snprintf(fontDir, sizeof fontDir, "%s", r);
          snprintf(fallbackFont, sizeof fallbackFont, "%s/InterDisplay-Regular.ttf", r);
        }
      }
    }
#else
    if (access("/usr/share/fonts", R_OK) == 0)
      snprintf(fontDir, sizeof fontDir, "%s", "/usr/share/fonts");
    if (access(fallbackFont, R_OK) != 0 && access("/usr/share/fonts/LG_Display-Regular.ttf", R_OK) == 0)
      snprintf(fallbackFont, sizeof fallbackFont, "%s", "/usr/share/fonts/LG_Display-Regular.ttf");
    if (access(fallbackFont, R_OK) != 0 && access("/usr/share/fonts/DroidSans.ttf", R_OK) == 0)
      snprintf(fallbackFont, sizeof fallbackFont, "%s", "/usr/share/fonts/DroidSans.ttf");
#endif
  }
#endif
  { char *base = SDL_GetBasePath();
#ifdef __EMSCRIPTEN__
    assrender_pasta_fontes_app(base, 1, assPastaFontesApp, sizeof assPastaFontesApp);
#else
    assrender_pasta_fontes_app(base, 0, assPastaFontesApp, sizeof assPastaFontesApp);
#endif
    if (base) SDL_free(base);
#ifdef NV_TPK
    if (fontDir[0] && strstr(fontDir, "/../fonts")) snprintf(assPastaFontesApp, sizeof assPastaFontesApp, "%s", fontDir);
#endif
  }
  snprintf(assPastaFontes, sizeof assPastaFontes, "%s", fontDir);
  if (assFonteLocal[0]) {
    size_t n; unsigned char *b = ass_fonte_local_ler(assFonteLocal, &n);
    if (b) { ass_add_font(assLib, assFonteLocal, (const char *)b, (int)n); assFonteRegistrada = 1; }
    else assFonteRegistrada = 0;
    free(b);
  }
  ass_carregar_pasta_locked();
  snprintf(assFallbackFont, sizeof assFallbackFont, "%s", fallbackFont);
  ass_aplicar_fontes_locked();
  assNFontesVistas = 0; assBytesFontesVistas = 0;
  ass_set_cache_limits(assRenderer, 0, 32);
  assFrameW = 1920; assFrameH = 1080;
  ass_set_frame_size(assRenderer, assFrameW, assFrameH);
  ass_set_storage_size(assRenderer, assFrameW, assFrameH);
  ass_set_font_scale(assRenderer, 1.0);
  ass_set_hinting(assRenderer, ASS_HINTING_LIGHT);   /* explicit: do not depend on the version's default */
  layAplW = layAplVW = assFrameW; layAplH = layAplVH = assFrameH; layAplEscala = 1.0;
  clock_gettime(CLOCK_MONOTONIC, &t1);
  /* Once per session; on the C9 the folder has 106 MB of fonts. */
  printf("[ass] libass iniciado em %ld ms (fontes de %s)\n",
         (long)((t1.tv_sec - t0.tv_sec) * 1000L + (t1.tv_nsec - t0.tv_nsec) / 1000000L),
         fontDir[0] ? fontDir : "-");
  fflush(stdout);
}

static void ass_frame_liberar(AssCpuFrame *frame) {
  int i;
  for (i = 0; i < frame->count; i++) free(frame->images[i].bitmap);
  free(frame->images);
  memset(frame, 0, sizeof *frame);
}

static int ass_frame_copiar(ASS_Image *im, AssCpuFrame *out) {
  ASS_Image *p;
  int n = 0, i = 0;
  size_t total = 0;
  memset(out, 0, sizeof *out);
  for (p = im; p; p = p->next) {
    if (p->bitmap && p->w > 0 && p->h > 0 && p->stride >= p->w) n++;
    if (n > 4096) return 0;
  }
  if (n) {
    out->images = calloc((size_t)n, sizeof *out->images);
    if (!out->images) return 0;
    out->count = n;
  }
  for (p = im; p; p = p->next) {
    AssCpuImage *dst;
    size_t bytes;
    int y;
    if (!p->bitmap || p->w <= 0 || p->h <= 0 || p->stride < p->w) continue;
    bytes = (size_t)p->w * (size_t)p->h;
    /* Keeps the CPU snapshot of each frame below 16 MiB. The current frame
     * and the ready one may coexist for a moment, so the total ceiling is 32 MiB. */
    if (bytes > 16u * 1024u * 1024u - total) {
      ass_frame_liberar(out); return 0;
    }
    dst = &out->images[i];
    dst->bitmap = malloc(bytes);
    if (!dst->bitmap) { ass_frame_liberar(out); return 0; }
    dst->x = p->dst_x; dst->y = p->dst_y;
    dst->w = p->w; dst->h = p->h; dst->stride = p->w;
    dst->type = p->type; dst->color = p->color;
    for (y = 0; y < p->h; y++)
      memcpy(dst->bitmap + (size_t)y * (size_t)p->w,
             p->bitmap + (size_t)y * (size_t)p->stride, (size_t)p->w);
    total += bytes; i++;
  }
  out->count = i; out->bytes = total;
  return 1;
}

static void ass_trilha_tailandes(ASS_Track *t) {
  int i;
  if (!assVistoThai) return;
  for (i = 0; i < t->n_events; i++) {
    char *novo;
    if (!t->events[i].Text || !(novo = assrender_marcar_tailandes(t->events[i].Text))) continue;
    free(t->events[i].Text); t->events[i].Text = novo;
  }
}

static void ass_plain_style_locked(const PlainAssStyle *p) {
  ASS_Style *s;
  if (!assTrack || !assTrack->n_styles) return;
  if (plainAplValido && !memcmp(p, &plainApl, sizeof *p)) return;
  if (!assTextoSimples) {
    if (!authoredStyles) {
      authoredStyles = calloc(assTrack->n_styles, sizeof *authoredStyles);
      if (!authoredStyles) return;
      for (int i = 0; i < assTrack->n_styles; i++) {
        authoredStyles[i] = assTrack->styles[i];
        authoredStyles[i].FontName = strdup(assTrack->styles[i].FontName);
        if (!authoredStyles[i].FontName) { ass_authored_styles_free(); return; }
        authoredStyleCount++;
      }
    }
    for (int i = 0; i < authoredStyleCount; i++) {
      ASS_Style *original = &authoredStyles[i];
      char *font = strdup(p->overrides & PLAIN_ASS_FONT ? p->font : original->FontName);
      if (!font) return;
      s = &assTrack->styles[i];
      free(s->FontName); *s = *original; s->FontName = font;
      if (p->overrides & PLAIN_ASS_COLOR) s->PrimaryColour = (uint32_t)p->rgb << 8;
      if (p->overrides & PLAIN_ASS_OUTLINE) s->OutlineColour = (uint32_t)p->outlineRgb << 8;
      if (p->overrides & PLAIN_ASS_BORDER) {
        s->BorderStyle = 1;
        s->Outline = p->border == 1 ? 2 : 0;
        s->Shadow = p->border == 2 ? 4 : 0;
      }
      if (p->overrides & PLAIN_ASS_BG) {
        s->BorderStyle = p->background ? 4 : 1;
        s->BackColour = p->background ? (unsigned)(255 - p->background * 255 * 16 / 100) : 46u;
      }
      // BackColour carries shadow RGB unless it is a background box.
      if ((p->overrides & PLAIN_ASS_OUTLINE) && s->BorderStyle == 1)
        s->BackColour = ((uint32_t)p->outlineRgb << 8) | (s->BackColour & 255u);
      if (p->overrides & PLAIN_ASS_POS) s->MarginV = p->marginV * assTrack->PlayResY / 1080;
      if (p->overrides & PLAIN_ASS_BOLD) s->Bold = p->bold;
    }
    /* Flush cached event layout after an explicit style change or reset. */
    ass_set_selective_style_override_enabled(assRenderer, ASS_OVERRIDE_BIT_MARGINS);
    ass_set_selective_style_override_enabled(assRenderer, 0);
    plainApl = *p; plainAplValido = 1;
    return;
  }
  s = &assTrack->styles[assTrack->default_style];
  if (!s->FontName || strcmp(s->FontName, p->font)) {
    char *name = strdup(p->font);
    if (!name) return;
    free(s->FontName); s->FontName = name;
  }
  s->FontSize = p->size;
  s->PrimaryColour = s->SecondaryColour = ((uint32_t)p->rgb << 8);
  s->OutlineColour = (uint32_t)p->outlineRgb << 8;
  // BorderStyle=4 uses BackColour for the existing black background box.
  // Without that box, BackColour is the shadow, at its original opacity.
  s->BackColour = p->background ? (unsigned)(255 - (p->background * 255 * 16 / 100))
                   : (p->border == 2 ? (uint32_t)p->outlineRgb << 8 : 0u) | 46u;
  s->Bold = p->bold ? 1 : 0;
  s->BorderStyle = p->background ? 4 : 1;
  s->Outline = p->border == 1 ? 2 : 0;
  s->Shadow = p->border == 2 ? 4 : 0;
  s->MarginV = p->marginV;
  s->MarginL = s->MarginR = 130;
  /* Direct style edits leave libass's per-event collision position cached.
   * A cue first rendered above player controls can stay raised after they
   * close. Apply margins through the public renderer setter and invalidate
   * layout even on older libass (0.17.1 doesn't invalidate in the setter).
   * This runs only when the user's/plain player style changes, not per frame. */
  ass_set_selective_style_override_enabled(assRenderer, 0);
  ass_set_selective_style_override(assRenderer, s);
  ass_set_selective_style_override_enabled(assRenderer, ASS_OVERRIDE_BIT_MARGINS);
  plainApl = *p; plainAplValido = 1;
}

static void ass_plain_reflow_locked(long long t) {
  long long next = LLONG_MAX;
  uint64_t active = UINT64_C(1469598103934665603);
  if (!assTextoSimples || !assTrack || !plainAplValido) return;
  if (plainTimingValid && t >= plainLastTime && t < plainNextBoundary) {
    plainLastTime = t;
    return;
  }
  for (int i = 0; i < assTrack->n_events; i++) {
    ASS_Event *e = &assTrack->events[i];
    long long end = e->Start + e->Duration;
    if (e->Start > t && e->Start < next) next = e->Start;
    if (end > t && end < next) next = end;
    if (e->Start <= t && end > t)
      active = (active ^ (uint64_t)(i + 1)) * UINT64_C(1099511628211);
  }
  if (plainTimingValid && active != plainActiveSet) {
    /* libass keeps a collided cue's old vertical shift even after the
     * other cues end. Plain captions must reflow from the current bottom,
     * like the existing text overlay; authored ASS keeps its semantics. */
    ass_set_selective_style_override_enabled(assRenderer, 0);
    ass_set_selective_style_override_enabled(assRenderer, ASS_OVERRIDE_BIT_MARGINS);
  }
  plainTimingValid = 1; plainLastTime = t;
  plainNextBoundary = next; plainActiveSet = active;
}

static void *ass_worker_loop(void *unused) {
  (void)unused;
  for (;;) {
    AssCpuFrame frame;
    unsigned generation, serial, epoch;
    double ms, esc;
    float ox, oy;
    int lw, lh, vw, vh, plainValid, k;
    PlainAssStyle plain;
    struct timespec a, b;
    ASS_Image *images = NULL;
    int changed = 0, pronto = 0, igual = 0;
    memset(&frame, 0, sizeof frame);
    pthread_mutex_lock(&assFilaTrava);
    while (!assWorkerParar && !assPedidoPendente)
      pthread_cond_wait(&assFilaCond, &assFilaTrava);
    if (assWorkerParar) { pthread_mutex_unlock(&assFilaTrava); break; }
    generation = assPedidoGeracao; serial = assPedidoSerial; epoch = assEpoch; ms = assPedidoMs;
    ox = layPedX; oy = layPedY; lw = layPedW; lh = layPedH; k = layPedK;
    lw *= k; lh *= k;   /* libass renders in target pixels, not in layout units */
    vw = layPedVW; vh = layPedVH; esc = layPedEscala;
    plain = plainPed; plainValid = plainPedValido;
    assPedidoPendente = 0;
    pthread_mutex_unlock(&assFilaTrava);

    clock_gettime(CLOCK_MONOTONIC, &a);
    pthread_mutex_lock(&assTrava);
    if (generation == __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE) &&
        generation == assTrackGeracao &&
        assTrack && assRenderer) {
      long long t = (long long)llround(ms);
      if (lw != layAplW || lh != layAplH) {
        ass_set_frame_size(assRenderer, lw, lh);
        assFrameW = layAplW = lw; assFrameH = layAplH = lh;
      }
      if (vw != layAplVW || vh != layAplVH) {
        ass_set_storage_size(assRenderer, vw, vh);
        layAplVW = vw; layAplVH = vh;
      }
      if (esc != layAplEscala) {
        ass_set_font_scale(assRenderer, esc);
        layAplEscala = esc;
      }
      if (plainValid) ass_plain_style_locked(&plain);
      ass_plain_reflow_locked(t);
      images = ass_render_frame(assRenderer, assTrack, t, &changed);
      /* Same as the published one: nothing to do, the frame on screen is still correct. */
      pthread_mutex_lock(&assFilaTrava);
      igual = !changed && assProduziu && assProduzidoEpoch == epoch &&
              assProduzidoGeracao == generation && epoch == assEpoch;
      pthread_mutex_unlock(&assFilaTrava);
      if (!igual) {
        pronto = ass_frame_copiar(images, &frame);
        frame.ms = t; frame.inicioMax = -1;
        frame.ox = ox; frame.oy = oy; frame.k = k;
        { int i;
          for (i = 0; i < assTrack->n_events; i++) {
            long long ini = assTrack->events[i].Start;
            if (ini <= t && ini + assTrack->events[i].Duration > t && ini > frame.inicioMax)
              frame.inicioMax = ini;
          } }
      }
    }
    pthread_mutex_unlock(&assTrava);
    clock_gettime(CLOCK_MONOTONIC, &b);

    pthread_mutex_lock(&assFilaTrava);
    { unsigned long long us = (unsigned long long)((b.tv_sec - a.tv_sec) * 1000000ll +
                              (b.tv_nsec - a.tv_nsec) / 1000ll);
      assMed.renders++; assMed.renderSomaUs += us;
      if (us > assMed.renderMaxUs) assMed.renderMaxUs = us;
      if (igual) assMed.iguais++;
      assUltimoRenderUs = us; }
    /* WITHOUT the old "fabs(assPedidoMs - ms) <= 50": with the interpolated clock the
     * request moves 16 ms per frame, and a render of more than 50 ms on the C9 threw
     * away EVERY frame: the subtitle never appeared. A 30 ms old frame is
     * better than none; the next request is already in the queue. */
    if (pronto && !assWorkerParar && epoch == assEpoch &&
        generation == __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE) &&
        generation == assPedidoGeracao) {
      ass_frame_liberar(&assPronto);
      frame.generation = generation; frame.serial = serial;
      assPronto = frame; memset(&frame, 0, sizeof frame);
      assProntoValido = 1;
      assProduziu = 1; assProduzidoEpoch = epoch; assProduzidoGeracao = generation;
      assBytesQuadro = assPronto.bytes;
    }
    ass_frame_liberar(&frame);
    pthread_mutex_unlock(&assFilaTrava);
  }
  return NULL;
}

static int ass_worker_iniciar(void) {
  int ok = 1;
  pthread_mutex_lock(&assFilaTrava);
  if (!assWorkerCriado) {
    assWorkerParar = 0;
    if (pthread_create(&assWorker, NULL, ass_worker_loop, NULL) == 0) {
      pthread_detach(assWorker);
      __atomic_store_n(&assWorkerCriado, 1, __ATOMIC_RELEASE);
    } else ok = 0;
  }
  pthread_mutex_unlock(&assFilaTrava);
  return ok;
}

static void ass_apagar_texturas_locked(void) {
  int i;
  for (i = 0; i < assTexCap; i++) {
    if (assTex[i].tex) {
      gfx_tex_esquecer(assTex[i].tex);
      glDeleteTextures(1, &assTex[i].tex);
      assTex[i].tex = 0;
    }
    assTex[i].w = assTex[i].h = 0;
  }
  free(assTex); assTex = NULL; assTexCap = 0;
  assTexSerial = 0;
}

static int ass_reservar_texturas_locked(int slot) {
  int nc, i;
  AssTex *nv;
  if (slot < assTexCap) return 1;
  nc = assTexCap ? assTexCap : ASS_TEX_INICIAL;
  while (nc <= slot) {
    if (nc > 4096) { nc = slot + 1; break; }
    nc *= 2;
  }
  nv = realloc(assTex, (size_t)nc * sizeof *nv);
  if (!nv) return 0;
  for (i = assTexCap; i < nc; i++) { nv[i].tex = 0; nv[i].w = nv[i].h = 0; }
  assTex = nv; assTexCap = nc;
  return 1;
}

static GLuint ass_textura_locked(int slot, const AssCpuImage *im) {
  int x, y;
  unsigned char *rgba;
  unsigned color = im->color;
  unsigned r = (color >> 24) & 255u;
  unsigned g = (color >> 16) & 255u;
  unsigned b = (color >> 8) & 255u;
  unsigned opacidade = 255u - (color & 255u);
  size_t bytes = (size_t)im->w * (size_t)im->h * 4u;

  if (assCorAtiva && im->type == IMAGE_TYPE_CHARACTER) {
    r = (unsigned)assCorR; g = (unsigned)assCorG; b = (unsigned)assCorB;
  }

  if (slot < 0 || !im->bitmap || !im->w || !im->h ||
      !ass_reservar_texturas_locked(slot)) return 0;
  if (!assTex[slot].tex) glGenTextures(1, &assTex[slot].tex);
  rgba = (unsigned char *)malloc(bytes);
  if (!rgba) return 0;
  for (y = 0; y < im->h; y++) {
    const unsigned char *src = im->bitmap + (size_t)y * (size_t)im->stride;
    for (x = 0; x < im->w; x++) {
      unsigned a = ((unsigned)src[x] * opacidade + 127u) / 255u;
      unsigned char *dst = rgba + ((size_t)y * (size_t)im->w + (size_t)x) * 4u;
      dst[0] = (unsigned char)r;
      dst[1] = (unsigned char)g;
      dst[2] = (unsigned char)b;
      dst[3] = (unsigned char)a;
    }
  }
  glBindTexture(GL_TEXTURE_2D, assTex[slot].tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im->w, im->h, 0,
               GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);
  free(rgba);
  assTex[slot].w = im->w; assTex[slot].h = im->h;
  return assTex[slot].tex;
}

static int ass_carregar(const char *corpo, size_t tamanho, unsigned geracao, int manter, int simples) {
  ASS_Track *track;
  char *copia;
  if (!corpo || !tamanho) return 0;
  pthread_mutex_lock(&assTrava);
  if (geracao != __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE)) {
    pthread_mutex_unlock(&assTrava); return 0;
  }
  ass_iniciar_locked(!simples);
  if (!assLib || !assRenderer) { pthread_mutex_unlock(&assTrava); return 0; }
  copia = (char *)malloc(tamanho + 1u);
  if (!copia) { ass_diag("libass: memoria insuficiente para documento"); pthread_mutex_unlock(&assTrava); return 0; }
  memcpy(copia, corpo, tamanho); copia[tamanho] = 0;
  track = ass_read_memory(assLib, copia, tamanho, "UTF-8");
  free(copia);
  if (!track || track->n_events <= 0) {
    if (track) ass_free_track(track);
    ass_diag("libass: documento ASS invalido ou incompleto");
    pthread_mutex_unlock(&assTrava); return 0;
  }
  if (simples) {
    /* Converted plain text follows Unicode layout, not VSFilter's legacy
     * per-style-run layout. Keep authored ASS compatibility unchanged. */
    ass_track_set_feature(track, ASS_FEATURE_WHOLE_TEXT_LAYOUT, 1);
    ass_track_set_feature(track, ASS_FEATURE_BIDI_BRACKETS, 1);
  }
  if (geracao != __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE)) {
    ass_free_track(track);
    pthread_mutex_unlock(&assTrava); return 0;
  }
  ass_authored_styles_free();
  if (assTrack) ass_free_track(assTrack);
  assTrack = track;
  ass_trilha_tailandes(track);
  plainTimingValid = 0;
  /* Authored ASS retains its own margins after a converted plain track. */
  ass_set_selective_style_override_enabled(assRenderer, 0);
  __atomic_store_n(&assTextoSimples, simples, __ATOMIC_RELEASE);
  plainAplValido = 0;
  assEventos = track->n_events;
  assResolucaoFonte = 0;
  assCoberturaIni = LLONG_MAX; assCoberturaFim = LLONG_MIN;
  { int i;
    for (i = 0; i < track->n_events; i++) {
      long long ini = track->events[i].Start;
      long long fim = ini + track->events[i].Duration;
      if (ini < assCoberturaIni) assCoberturaIni = ini;
      if (fim > assCoberturaFim) assCoberturaFim = fim;
    } }
  __atomic_store_n(&assTrackGeracao, geracao, __ATOMIC_RELEASE);
  __atomic_store_n(&assTrackAtivo, 1, __ATOMIC_RELEASE);
  ass_diag(simples ? "libass: texto RTL simples ativo" : "libass: ASS completo ativo");
  pthread_mutex_unlock(&assTrava);
  if (!ass_worker_iniciar()) {
    pthread_mutex_lock(&assTrava);
    if (assTrack == track) { ass_authored_styles_free(); ass_free_track(assTrack); assTrack = NULL; }
    assEventos = 0;
    __atomic_store_n(&assTrackAtivo, 0, __ATOMIC_RELEASE);
    ass_diag("libass: worker de render indisponivel");
    pthread_mutex_unlock(&assTrava);
    return 0;
  }
  pthread_mutex_lock(&assFilaTrava);
  if (manter) {
    /* Same track, more events (mkvass delivered a batch). The frame on screen
     * STAYS: erasing it here was the other "flicker", one per batch collected. Only
     * the request is redone, so the worker sees the new document even while paused. */
    assTemUltimoPedido = 0;
  } else {
    assPedidoPendente = 0; ++assEpoch; ++assSerial; assPedidoSerial = assSerial;
    ass_frame_liberar(&assPronto); assProntoValido = 0;
    ass_frame_liberar(&assAtual); assAtualValido = 0;
    assTemUltimoPedido = 0; assUltimoRenderUs = 0; assBytesQuadro = 0;
    assTexResetar = 1;
  }
  pthread_mutex_unlock(&assFilaTrava);
  return 1;
}

int assrender_carregar(const char *corpo, size_t tamanho, unsigned geracao) {
  return ass_carregar(corpo, tamanho, geracao, 0, 0);
}

#ifdef NV_TPK
#include <sys/stat.h>
#include "dados.h"
#include "rede.h"
#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
/* Ensures the complete Arabic font for plain RTL text (see ass_carregar_pasta_locked).
 * Called outside assTrava, on the thread that downloaded the subtitle: ~175 KB, once per install. */
static void ass_garantir_naskh(void) {
  static int pronto, tentativas;
  const char *arte = getenv("NUVIO_TPK_ARTE"), *v;
  char caminho[700], pasta[640], url[320], tmp[720];
  char *buf; long n = 0; FILE *f;
  if (pronto || tentativas >= 1) return;
  if (arte && arte[0]) {
    snprintf(caminho, sizeof caminho, "%s/../fonts/NotoNaskhArabic-Regular.ttf", arte);
    if (access(caminho, R_OK) == 0) { pronto = 1; return; }
  }
  if (!dados_dir() || !dados_dir()[0]) return;
  if (!dados_caminho(pasta, sizeof pasta, "fontes")) goto falhou;
  snprintf(caminho, sizeof caminho, "%s/NotoNaskhArabic-Regular.ttf", pasta);
  if (access(caminho, R_OK) != 0) {
    if (NV_VERSAO[0] < '0' || NV_VERSAO[0] > '9') { pronto = 1; return; }
    for (v = NV_VERSAO; *v; v++) if (!((*v >= '0' && *v <= '9') || *v == '.')) { pronto = 1; return; }
    tentativas++;
    mkdir(pasta, 0755);
    snprintf(url, sizeof url, NV_REPO_RAW_TAG "%s/deploy/app/fonts/NotoNaskhArabic-Regular.ttf", NV_VERSAO);
    buf = rede_baixar_bin(url, 20, &n);
    if (!buf || n < 100000 || n > 400000 || !assrender_bytes_sao_fonte((const unsigned char *)buf, 4)) {
      fprintf(stderr, "[libass] NotoNaskhArabic-Regular nao veio da tag v%s (%ld bytes)\n", NV_VERSAO, buf ? n : -1L);
      free(buf); goto falhou;
    }
    snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
    f = fopen(tmp, "wb");
    if (!f || fwrite(buf, 1, (size_t)n, f) != (size_t)n) { if (f) fclose(f); free(buf); remove(tmp); goto falhou; }
    fclose(f); free(buf);
    if (rename(tmp, caminho) != 0) { remove(tmp); goto falhou; }
    fprintf(stderr, "[libass] NotoNaskhArabic-Regular baixada da tag v%s (%ld bytes)\n", NV_VERSAO, n);
    /* Real bold (#335), as a courtesy: without it libass falls back to "no bold"
     * for tracks with Arabic, which is the old safe behavior. */
    snprintf(url, sizeof url, NV_REPO_RAW_TAG "%s/deploy/app/fonts/NotoNaskhArabic-Bold.ttf", NV_VERSAO);
    snprintf(caminho, sizeof caminho, "%s/NotoNaskhArabic-Bold.ttf", pasta);
    buf = rede_baixar_bin(url, 20, &n);
    if (buf && n > 100000 && n < 400000 && assrender_bytes_sao_fonte((const unsigned char *)buf, 4)) {
      snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
      f = fopen(tmp, "wb");
      if (f && fwrite(buf, 1, (size_t)n, f) == (size_t)n) { fclose(f); if (rename(tmp, caminho)) remove(tmp); }
      else { if (f) fclose(f); remove(tmp); }
    }
    free(buf);
  }
  pronto = 1;
  pthread_mutex_lock(&assTrava);
  snprintf(assPastaExtra, sizeof assPastaExtra, "%s", pasta);
  if (assLib) {
    /* The library already started without it: only this folder comes in (does not duplicate the other
     * fonts) and the selector is rebuilt with the full list. */
    assrender_ler_pasta_fontes(assPastaExtra, ass_fonte_da_pasta, NULL, NULL);
    ass_aplicar_fontes_locked();
  }
  pthread_mutex_unlock(&assTrava);
  return;
falhou:
  pthread_mutex_lock(&assTrava);
  assNaskhFalhou = 1;
  if (assLib) { ass_subset_naskh_locked(); ass_aplicar_fontes_locked(); }
  pthread_mutex_unlock(&assTrava);
}
#endif

int assrender_fonte_local_transacao(const char *caminho, int (*confirmar)(void *), void *u) {
  if (!caminho) caminho = "";
  if (strlen(caminho) >= sizeof assFonteLocal) return 0;
  pthread_mutex_lock(&assTrava);
  int mudou = strcmp(assFonteLocal, caminho) != 0 || (assLib && caminho[0] && !assFonteRegistrada);
  if (mudou && assLib && !assAtuaisCompletas) { pthread_mutex_unlock(&assTrava); return 0; }
  size_t n = 0; unsigned char *b = NULL;
  if (mudou && caminho[0]) {
    b = ass_fonte_local_ler(caminho, &n);
    if (!b) { pthread_mutex_unlock(&assTrava); return 0; }
  }
  if (confirmar && !confirmar(u)) { free(b); pthread_mutex_unlock(&assTrava); return 0; }
  if (mudou) {
    snprintf(assFonteLocal, sizeof assFonteLocal, "%s", caminho);
    if (assLib) ass_fontes_reconstruir_locked(b, n);
    else assFonteRegistrada = 0;
  }
  free(b);
  pthread_mutex_unlock(&assTrava);
  if (mudou) {
    pthread_mutex_lock(&assFilaTrava);
    assPedidoPendente = 0; ++assEpoch; assTemUltimoPedido = 0;
    ass_frame_liberar(&assPronto); assProntoValido = 0;
    ass_frame_liberar(&assAtual); assAtualValido = 0; assTexResetar = 1;
    pthread_mutex_unlock(&assFilaTrava);
  }
  return 1;
}
int assrender_fonte_local_ativa(const char *caminho) {
  pthread_mutex_lock(&assTrava);
  int ativa = caminho && caminho[0] && assFonteRegistrada && !strcmp(assFonteLocal, caminho);
  pthread_mutex_unlock(&assTrava);
  return ativa;
}

int assrender_carregar_texto(const char *corpo, size_t tamanho, unsigned geracao) {
#ifdef NV_TPK
  ass_garantir_naskh();
#endif
  return ass_carregar(corpo, tamanho, geracao, 0, 1);
}

int assrender_texto_simples(void) {
  return assrender_ativo() && __atomic_load_n(&assTextoSimples, __ATOMIC_ACQUIRE);
}

void assrender_definir_texto_estilo(const PlainAssStyle *style) {
  if (!style) return;
  pthread_mutex_lock(&assFilaTrava);
  if (!plainPedValido || memcmp(style, &plainPed, sizeof *style)) {
    plainPed = *style; plainPedValido = 1;
    ++assEpoch; assTemUltimoPedido = 0;
  }
  pthread_mutex_unlock(&assFilaTrava);
}

int assrender_atualizar(const char *corpo, size_t tamanho, unsigned geracao) {
  int mesma;
  pthread_mutex_lock(&assTrava);
  mesma = assTrack && assTrackGeracao == geracao;
  pthread_mutex_unlock(&assTrava);
  return ass_carregar(corpo, tamanho, geracao, mesma, 0);
}

void assrender_limpar(void) {
  pthread_mutex_lock(&assTrava);
  ass_authored_styles_free();
  if (assTrack) { ass_free_track(assTrack); assTrack = NULL; }
  assEventos = 0;
  assCoberturaIni = assCoberturaFim = 0;
  __atomic_store_n(&assTrackGeracao, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&assTrackAtivo, 0, __ATOMIC_RELEASE);
  ass_diag("libass: sem faixa");
  pthread_mutex_unlock(&assTrava);
  pthread_mutex_lock(&assFilaTrava);
  assPedidoPendente = 0; ++assEpoch; ++assSerial; assPedidoSerial = assSerial;
  ass_frame_liberar(&assPronto); assProntoValido = 0;
  ass_frame_liberar(&assAtual); assAtualValido = 0;
  assTemUltimoPedido = 0; assUltimoRenderUs = 0; assBytesQuadro = 0;
  assTexResetar = 1;
  pthread_mutex_unlock(&assFilaTrava);
}

void assrender_limpar_fontes(void) {
  pthread_mutex_lock(&assTrava);
  ass_atuais_limpar_locked();
  ass_authored_styles_free();
  if (assTrack) { ass_free_track(assTrack); assTrack = NULL; }
  assEventos = 0; assFontes = 0; assResolucaoFonte = 0;
  assCoberturaIni = assCoberturaFim = 0;
  __atomic_store_n(&assTrackGeracao, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&assTrackAtivo, 0, __ATOMIC_RELEASE);
  if (assLib && assFonteLocal[0]) {
    size_t n; unsigned char *b = ass_fonte_local_ler(assFonteLocal, &n);
    ass_fontes_reconstruir_locked(b, n); free(b);
  }
  /* WITHOUT ass_clear_fonts: see the note on assFontesVistas. The fonts of the previous
   * track stay in the library; they are only used if the next one asks for the same
   * name. assFontes (diagnostics) again counts the ones from this track. */
  pthread_mutex_unlock(&assTrava);
  pthread_mutex_lock(&assFilaTrava);
  assPedidoPendente = 0; ++assEpoch; ++assSerial; assPedidoSerial = assSerial;
  ass_frame_liberar(&assPronto); assProntoValido = 0;
  ass_frame_liberar(&assAtual); assAtualValido = 0;
  assTemUltimoPedido = 0; assUltimoRenderUs = 0; assBytesQuadro = 0;
  assTexResetar = 1;
  pthread_mutex_unlock(&assFilaTrava);
}

// #415: on the memory warning, empties the libass caches: the loop
// "Glyph not found -> selecting one more font" filled ~190 MB on the G4 without
// gpu-cache or textures showing it. ass_set_cache_limits does NOT help:
// 0 becomes the default and the cut only happens lazily on the next
// ass_render_frame. What dumps it right away is ass_reconfigure inside
// ass_set_fonts (bitmap/composite/outline/font/metrics + fontselect
// rebuilt, which also ends the fallback loop). It costs a reread
// of the font folder; acceptable because it only runs on the warning.
void assrender_aliviar(void) {
  pthread_mutex_lock(&assTrava);
  if (assRenderer) ass_aplicar_fontes_locked();
  pthread_mutex_unlock(&assTrava);
}

int assrender_adicionar_fonte(const char *nome, const void *dados, size_t tamanho) {
  if (!nome || !*nome || !dados || !tamanho || tamanho > (size_t)INT_MAX) return 0;
  pthread_mutex_lock(&assTrava);
  ass_iniciar_locked(1);
  if (assLib) {
    ass_atual_guardar_locked(nome, dados, tamanho);
    unsigned long long am = ass_amostra_fonte((const unsigned char *)dados, tamanho);
    int i, visto = 0;
    for (i = 0; i < assNFontesVistas; i++)
      if (assFontesVistas[i].tam == tamanho && assFontesVistas[i].amostra == am &&
          !strncmp(assFontesVistas[i].nome, nome, sizeof assFontesVistas[i].nome - 1)) { visto = 1; break; }
    if (!visto) {
      /* CEILING: episodes in sequence with DIFFERENT fonts would make
       * the list grow without end. Past it, everything restarts: and only then ass_set_fonts
       * right after ass_clear_fonts, which is the pair that keeps the
       * ass_start_frame count coherent. There is no track being drawn with an old font:
       * adding a font only happens before the document is loaded. */
      if (assNFontesVistas >= ASS_FONTES_MAX ||
          assBytesFontesVistas + tamanho > ASS_FONTES_TETO_BYTES) {
        ass_clear_fonts(assLib);
        // ass_clear_fonts removes every memory face, including the imported
        // device-local selection. Restore it before attachments and system
        // fonts so the selection keeps the same precedence after rollover.
        if (assFonteLocal[0]) {
          size_t localN = 0;
          unsigned char *local = ass_fonte_local_ler(assFonteLocal, &localN);
          if (local) ass_add_font(assLib, assFonteLocal, (const char *)local, (int)localN);
          assFonteRegistrada = local != NULL;
          free(local);
        } else assFonteRegistrada = 0;
        ass_carregar_pasta_locked();
        ass_aplicar_fontes_locked();
        assNFontesVistas = 0; assBytesFontesVistas = 0;
      }
      ass_add_font(assLib, nome, (const char *)dados, (int)tamanho);
      { AssFonteVista *v = &assFontesVistas[assNFontesVistas++];
        snprintf(v->nome, sizeof v->nome, "%s", nome);
        v->tam = tamanho; v->amostra = am; }
      assBytesFontesVistas += tamanho;
    }
    assFontes++;
  }
  { int ok = assLib != NULL; pthread_mutex_unlock(&assTrava); return ok; }
}

/* #335: the app's layout is always 1920x1080. With the interface at 4K the target is
 * 3840x2160, and a libass frame made at 1920x1080 was stretched 2x with a linear
 * filter: the ASS subtitle came out soft. Now libass renders at the REAL target
 * size (k = pixels per unit, 1 or 2) and the frame is drawn back 1:1.
 * Whoever draws reports it (player.c); without a report, k = 1. */
static int layPxUnid = 1;
void assrender_pixels_por_unidade(float f) { layPxUnid = f >= 1.5f ? 2 : 1; }

void assrender_definir_layout(float x, float y, float w, float h,
                              int videoW, int videoH, double escalaFonte) {
  int lw = (int)lroundf(w), lh = (int)lroundf(h), k;
  if (lw < 16 || lh < 16) return;
  if (videoW < 2 || videoH < 2) { videoW = lw; videoH = lh; }
  if (!(escalaFonte > 0.1 && escalaFonte < 4.0)) escalaFonte = 1.0;
  k = layPxUnid;
  pthread_mutex_lock(&assFilaTrava);
  if (lw != layPedW || lh != layPedH || videoW != layPedVW || videoH != layPedVH ||
      k != layPedK || escalaFonte != layPedEscala || fabsf(x - layPedX) > 0.5f || fabsf(y - layPedY) > 0.5f) {
    layPedX = x; layPedY = y; layPedW = lw; layPedH = lh;
    layPedVW = videoW; layPedVH = videoH; layPedEscala = escalaFonte; layPedK = k;
    /* The frame on screen stays until the new one arrives (no flicker), but nothing
     * rendered with the old layout can be published after this, and the
     * next draw requests a render even with the video paused. */
    ++assEpoch;
    assTemUltimoPedido = 0;
  }
  pthread_mutex_unlock(&assFilaTrava);
}

void assrender_definir_cor(int enabled, int r, int g, int b) {
  pthread_mutex_lock(&assFilaTrava);
  assCorAtiva = !!enabled;
  assCorR = r < 0 ? 0 : r > 255 ? 255 : r;
  assCorG = g < 0 ? 0 : g > 255 ? 255 : g;
  assCorB = b < 0 ? 0 : b > 255 ? 255 : b;
  pthread_mutex_unlock(&assFilaTrava);
}

void assrender_aplicar_invalidacao(void) {
  pthread_mutex_lock(&assFilaTrava);
  if (assTexResetar) {
    assTexResetar = 0;
    ass_apagar_texturas_locked();
  }
  pthread_mutex_unlock(&assFilaTrava);
}

static double ass_mono(void) {
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

/* Measures per drawn frame, under assFilaTrava. `agora` is the video clock
 * in ms (the same one requested from libass). */
static void ass_medir_locked(long long agora, int temTexto, long long inicioMax) {
  double m = ass_mono();
  assMed.quadros++;
  if (temTexto) {
    if (!assMed.textoAnterior && assMed.ultimoTextoMs &&
        agora - assMed.ultimoTextoMs < 300 && agora >= assMed.ultimoTextoMs) {
      /* Text -> empty -> text in less than 300 ms: that is the "flicker". A line
       * that ends and another that starts do not pass through here, unless
       * the file itself has that gap (rare: fansubs stick the lines together). */
      assMed.piscas++; assMed.vaziosPisca += assMed.vazios;
    }
    if (inicioMax >= 0 && inicioMax > assMed.ultimoInicioLogado) {
      long long atraso = agora - inicioMax;
      assMed.ultimoInicioLogado = inicioMax;
      assMed.falas++; assMed.atrasoSoma += atraso;
      if (atraso > assMed.atrasoMax) assMed.atrasoMax = atraso;
      /* One line per line that comes in: Start of the event, when it appeared on
       * the video clock, and the difference. It is the measure of "late". */
      printf("[ass] fala %lld.%03lld apareceu em %lld.%03lld (%+lld ms)\n",
             inicioMax / 1000, inicioMax % 1000, agora / 1000, agora % 1000, atraso);
    }
    assMed.ultimoTextoMs = agora; assMed.vazios = 0;
  } else assMed.vazios++;
  assMed.textoAnterior = temTexto;
  if (m - assMed.ultimoRelatorio >= 10.0) {
    if (assMed.ultimoRelatorio > 0)
      printf("[ass] 10s: quadros=%ld trocas=%ld renders=%ld iguais=%ld render medio=%.1fms max=%.1fms "
             "piscas=%ld (vazios=%ld) falas=%ld atraso medio=%lldms max=%lldms eventos=%d\n",
             assMed.quadros, assMed.trocas, assMed.renders, assMed.iguais,
             assMed.renders ? assMed.renderSomaUs / 1000.0 / assMed.renders : 0.0,
             assMed.renderMaxUs / 1000.0, assMed.piscas, assMed.vaziosPisca, assMed.falas,
             assMed.falas ? assMed.atrasoSoma / assMed.falas : 0, assMed.atrasoMax, assEventos);
    fflush(stdout);
    assMed.quadros = assMed.trocas = assMed.renders = assMed.iguais = 0;
    assMed.piscas = assMed.vaziosPisca = assMed.falas = 0;
    assMed.renderSomaUs = assMed.renderMaxUs = 0;
    assMed.atrasoSoma = 0; assMed.atrasoMax = 0;
    assMed.ultimoRelatorio = m;
  }
}

int assrender_desenhar(double posSeg, int atrasoMs, float alpha,
                       float x, float y, float w, float h) {
  unsigned generation;
  int i, n = 0, reset, corChave, reenviar;
  long long agora;
  (void)w; (void)h;
  if (alpha <= 0.001f) return 0;
  generation = __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE);
  agora = (long long)llround(posSeg * 1000.0) + (long long)atrasoMs;
  pthread_mutex_lock(&assFilaTrava);
  if (!assWorkerCriado) { pthread_mutex_unlock(&assFilaTrava); return 0; }
  /* REAL jump (seek): the old frame shows another scene and goes out. It WAS 200
   * ms: and the C9's currentTime moves 197..247 ms per event, 77 % above 200
   * (log from 23/09): the subtitle was erased on every event and flickered 2-4 times
   * a second. With the interpolated clock the step is one frame; 1.5 s only
   * catches a jump. Otherwise the current frame stays until the next one is ready. */
  if (assTemUltimoPedido && assUltimoPedidoGeracao == generation &&
      fabs((double)agora - assUltimoPedidoMs) > 1500.0) {
    ass_frame_liberar(&assPronto); assProntoValido = 0;
    ass_frame_liberar(&assAtual); assAtualValido = 0;
    ++assEpoch;
    ++assSerial;
  }
  if (!assTemUltimoPedido || assUltimoPedidoGeracao != generation ||
      fabs((double)agora - assUltimoPedidoMs) >= 5.0) {
    assUltimoPedidoMs = (double)agora;
    assUltimoPedidoGeracao = generation;
    assTemUltimoPedido = 1;
    assPedidoMs = (double)agora;
    assPedidoGeracao = generation;
    assPedidoSerial = ++assSerial;
    assPedidoPendente = 1;
    pthread_cond_signal(&assFilaCond);
  }

  if (assAtualValido && assAtual.generation != generation) {
    ass_frame_liberar(&assAtual); assAtualValido = 0;
  }
  if (assProntoValido) {
    if (assPronto.generation == generation) {
      ass_frame_liberar(&assAtual);
      assAtual = assPronto; memset(&assPronto, 0, sizeof assPronto);
      assAtualValido = 1;
      assMed.trocas++;
    } else ass_frame_liberar(&assPronto);
    assProntoValido = 0;
  }
  reset = assTexResetar; assTexResetar = 0;
  if (reset) ass_apagar_texturas_locked();
  if (!assAtualValido) {
    ass_medir_locked(agora, 0, -1);
    pthread_mutex_unlock(&assFilaTrava); return 0;
  }
  corChave = assCorAtiva ? (int)(((unsigned)assCorR << 16) | ((unsigned)assCorG << 8) | (unsigned)assCorB) : -1;
  reenviar = assAtual.serial != assTexSerial || corChave != assTexCorChave;
  for (i = 0; i < assAtual.count; i++) {
    const AssCpuImage *im = &assAtual.images[i];
    GLuint tex = reenviar ? ass_textura_locked(i, im)
                          : (i < assTexCap ? assTex[i].tex : 0);
    if (!tex) continue;
    /* libass works in the same coordinate system as the file: the point
     * (0,0) is the top-left corner. The texture holds only the glyph's box and
     * can be composited directly by the text shader. */
    gfx_tex_aspect_atual = 0.0f;
    { float kk = assAtual.k > 1 ? (float)assAtual.k : 1.0f;
      /* Origin rounded to the target pixel: 1:1, with no half-pixel filtering. */
      float dx = roundf((x + assAtual.ox) * kk) / kk + (float)im->x / kk;
      float dy = roundf((y + assAtual.oy) * kk) / kk + (float)im->y / kk;
      gfx_rect((GfxRect){ dx, dy, (float)im->w / kk, (float)im->h / kk }, tex, GFX_TEXTO,
               0, 0, 0, 0, 1, 1, 1, alpha); }
  }
  if (reenviar) { assTexSerial = assAtual.serial; assTexCorChave = corChave; }
  gfx_tex_aspect_atual = 0.0f;
  n = assAtual.count;
  ass_medir_locked(agora, n > 0, assAtual.inicioMax);
  pthread_mutex_unlock(&assFilaTrava);
  return n;
}

/* SYNCHRONOUS frame, without GL and without the worker: only for testing and diagnostics
 * (tests/ass_fontes.sh). It goes through the same ass_render_frame: and it is there, in
 * ass_start_frame, that the assertion that brought down the C9 lives. */
int assrender_quadro_cpu(double posSeg) {
  int n = -1, mudou = 0;
  pthread_mutex_lock(&assTrava);
  if (assTrack && assRenderer) {
    ASS_Image *im = ass_render_frame(assRenderer, assTrack, (long long)llround(posSeg * 1000.0), &mudou);
    for (n = 0; im; im = im->next) n++;
  }
  pthread_mutex_unlock(&assTrava);
  return n;
}

int assrender_ativo(void) {
  unsigned geracao = __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE);
  int ativo = __atomic_load_n(&assTrackAtivo, __ATOMIC_ACQUIRE) &&
              __atomic_load_n(&assTrackGeracao, __ATOMIC_ACQUIRE) == geracao &&
              __atomic_load_n(&assWorkerCriado, __ATOMIC_ACQUIRE);
  return ativo;
}

const char *assrender_diagnostico(void) {
  static char texto[256];
  char base[sizeof assDiag];
  unsigned long long renderUs;
  size_t memoria;
  int eventos, fontes, resolucoes;
  long long coberturaIni, coberturaFim;
  pthread_mutex_lock(&assDiagTrava);
  snprintf(base, sizeof base, "%s", assDiag);
  pthread_mutex_unlock(&assDiagTrava);
  pthread_mutex_lock(&assFilaTrava);
  renderUs = assUltimoRenderUs; memoria = assBytesQuadro;
  pthread_mutex_unlock(&assFilaTrava);
  pthread_mutex_lock(&assTrava);
  eventos = assEventos; fontes = assFontes; resolucoes = assResolucaoFonte;
  coberturaIni = assCoberturaIni; coberturaFim = assCoberturaFim;
  pthread_mutex_unlock(&assTrava);
  snprintf(texto, sizeof texto,
           "%s; eventos=%d fontes=%d fontselect=%d cobertura=%lld-%lldms render=%lluus quadro=%zuB",
           base, eventos, fontes, resolucoes,
           coberturaIni == LLONG_MAX ? 0 : coberturaIni,
           coberturaFim == LLONG_MIN ? 0 : coberturaFim, renderUs, memoria);
  return texto;
}

static void *ass_preaquecer_fio(void *u) {
  (void)u;
  pthread_mutex_lock(&assTrava);
  ass_iniciar_locked(1);
  pthread_mutex_unlock(&assTrava);
  return NULL;
}

void assrender_preaquecer(void) {
  static int pedido;
  pthread_t t;
  if (__atomic_exchange_n(&pedido, 1, __ATOMIC_ACQ_REL)) return;
  if (pthread_create(&t, NULL, ass_preaquecer_fio, NULL) == 0) pthread_detach(t);
  else __atomic_store_n(&pedido, 0, __ATOMIC_RELEASE);
}

void assrender_geracao(unsigned geracao) {
  __atomic_store_n(&assGeracao, geracao, __ATOMIC_RELEASE);
  pthread_mutex_lock(&assFilaTrava);
  assPedidoPendente = 0; ++assEpoch; ++assSerial; assPedidoSerial = assSerial;
  ass_frame_liberar(&assPronto); assProntoValido = 0;
  ass_frame_liberar(&assAtual); assAtualValido = 0;
  assTemUltimoPedido = 0; assUltimoRenderUs = 0; assBytesQuadro = 0;
  assTexResetar = 1;
  pthread_mutex_unlock(&assFilaTrava);
}

#else

static char assDiag[96] = "libass: backend nao compilado";
static unsigned assGeracao;

int assrender_carregar_texto(const char *corpo, size_t tamanho, unsigned geracao) { (void)corpo; (void)tamanho; (void)geracao; return 0; }
int assrender_texto_simples(void) { return 0; }
int assrender_fonte_local_transacao(const char *caminho, int (*confirmar)(void *), void *u) {
  (void)caminho; return confirmar ? confirmar(u) : 1;
}
int assrender_fonte_local_ativa(const char *caminho) { (void)caminho; return 0; }
void assrender_definir_texto_estilo(const PlainAssStyle *style) { (void)style; }
int assrender_carregar(const char *corpo, size_t tamanho, unsigned geracao) { (void)corpo; (void)tamanho; (void)geracao; return 0; }
int assrender_atualizar(const char *corpo, size_t tamanho, unsigned geracao) { (void)corpo; (void)tamanho; (void)geracao; return 0; }
void assrender_limpar(void) { assGeracao++; }
void assrender_limpar_fontes(void) {}
void assrender_aliviar(void) {}
int assrender_adicionar_fonte(const char *nome, const void *dados, size_t tamanho) {
  (void)nome; (void)dados; (void)tamanho; return 0;
}
void assrender_definir_cor(int enabled, int r, int g, int b) {
  (void)enabled; (void)r; (void)g; (void)b;
}
void assrender_aplicar_invalidacao(void) {}
int assrender_desenhar(double posSeg, int atrasoMs, float alpha,
                       float x, float y, float w, float h) {
  (void)posSeg; (void)atrasoMs; (void)alpha; (void)x; (void)y; (void)w; (void)h; return 0;
}
void assrender_definir_layout(float x, float y, float w, float h,
                              int videoW, int videoH, double escalaFonte) {
  (void)x; (void)y; (void)w; (void)h; (void)videoW; (void)videoH; (void)escalaFonte;
}
void assrender_pixels_por_unidade(float f) { (void)f; }
int assrender_ativo(void) { return 0; }
int assrender_quadro_cpu(double posSeg) { (void)posSeg; return -1; }
const char *assrender_diagnostico(void) { return assDiag; }
void assrender_geracao(unsigned geracao) { assGeracao = geracao; }
void assrender_preaquecer(void) {}

#endif
