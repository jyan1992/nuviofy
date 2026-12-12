#include "trailerapple.h"
// The .tpk plays through the same media server as the .wgt (muse-server), and Apple's
// HLS master locks it ("[DEADLOCK] ... 90 second", see varianteMidia): there, the
// Samsung path applies, the playlist of ONE variant, and not the one reduced in
// file:// on LG (the player runs in another process, outside the app folder).
#if defined(__EMSCRIPTEN__) || defined(NV_TPK)
#define NV_TRAILER_SAMSUNG 1
#endif
// ANDROID: NV_TRAILER_SAMSUNG stays OFF on purpose. ExoPlayer plays the HLS
// master, but the LG branch (reduced to ONE variant in <dados>/trailer, delivered
// as file://) depends on nothing from webOS: only on dados_caminho and rede_baixar_com. That is
// what is wanted here: a fixed variant, with no ABR changing the frame
// size in the middle and invalidating the crop. NOT PROVEN on the device
// (video_android has to accept file:// for HLS).
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "ajustes.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>

#define TA_MAX 32
typedef struct {
  char imdb[16];
  char url[1024];       // master da Apple (ABR completo)
  char toca[600];       // LG: file:// of the master reduced to ONE variant; Samsung: URL of its media playlist (varianteMidia); or empty
  int  tocaQual;        // quality ceiling with which `toca` was built
  long expira;
  int  emVoo, respondeu;
} Entrada;
static Entrada tab[TA_MAX];
static int nTab, prox;
static SDL_mutex *mtx;

#define UTS_HOST "https://tv.apple.com/api/uts/v3"
#define UTS_QUERY "caller=web&sf=143441&v=76&pfm=appletv&locale=en-US&l=en&utsk=6e3013c6d6fae3c2::::::235656c069bb0efb"
static const char *const CABS[] = { "Accept: application/json", "Origin: https://tv.apple.com", NULL };

static void trancar(void)   { if (!mtx) mtx = SDL_CreateMutex(); SDL_LockMutex(mtx); }
static void destrancar(void){ SDL_UnlockMutex(mtx); }

static Entrada *achar(const char *imdb) {
  int i;
  for (i = 0; i < nTab; i++) if (!strcmp(tab[i].imdb, imdb)) return &tab[i];
  return NULL;
}
static Entrada *reservar(const char *imdb) {
  Entrada *e = achar(imdb);
  if (e) return e;
  if (nTab < TA_MAX) e = &tab[nTab++];
  else { e = &tab[prox]; prox = (prox + 1) % TA_MAX; }
  memset(e, 0, sizeof *e);
  snprintf(e->imdb, sizeof e->imdb, "%s", imdb);
  return e;
}

static void caminhoDisco(const char *imdb, char *dst, unsigned tam) {
  char pasta[512];
  dst[0] = 0;
  if (!dados_caminho(pasta, sizeof pasta, "trailer")) return;
  mkdir(pasta, 0755);
  snprintf(dst, tam, "%s/%s-apple", pasta, imdb);
}
static int lerDisco(Entrada *e) {
  char c[600], linha[1200];
  FILE *f;
  caminhoDisco(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "r"))) return 0;
  if (!fgets(linha, sizeof linha, f)) { fclose(f); return 0; }
  e->expira = atol(linha);
  e->url[0] = 0;
  if (fgets(linha, sizeof linha, f)) { linha[strcspn(linha, "\r\n")] = 0; if (strcmp(linha, "-")) snprintf(e->url, sizeof e->url, "%s", linha); }
#ifdef NV_TRAILER_SAMSUNG
  e->toca[0] = 0;
  if (fgets(linha, sizeof linha, f)) { linha[strcspn(linha, "\r\n")] = 0; if (strcmp(linha, "-")) snprintf(e->toca, sizeof e->toca, "%s", linha); }
#endif
  fclose(f);
  return 1;
}
static void gravarDisco(const Entrada *e) {
  char c[600];
  FILE *f;
  caminhoDisco(e->imdb, c, sizeof c);
  if (!c[0] || !(f = fopen(c, "w"))) return;
  // Third line: the Samsung media variant ("-" on LG, which builds the
  // reduced one from the master on disk). An old cache without it is rebuilt (see
  // trailerapple_pedir).
  fprintf(f, "%ld\n%s\n%s\n", e->expira, e->url[0] ? e->url : "-", e->toca[0] && strncmp(e->toca, "file://", 7) ? e->toca : "-");
  fclose(f);
  dados_marcar_sujo(1);   // IDBFS (Samsung): cache re-obtivel, descarga leve
}
static int valido(const Entrada *e) { return e->respondeu && e->expira > (long)time(NULL); }

static void caminhoMaster(const char *imdb, char *dst, unsigned tam, const char *sufixo) {
  char pasta[512];
  dst[0] = 0;
  if (!dados_caminho(pasta, sizeof pasta, "trailer")) return;
  snprintf(dst, tam, "%s/%s-apple%s", pasta, imdb, sufixo);
}

// ONE VARIANT, NOT THE ABR. Measured on the C9 (20/09/2026): given the whole
// master, uMS starts with the lowest variant (556x232) and climbs gradually,
// and each switch changes the frame size, which invalidates the source crop
// computed in the previous videoInfo. A master reduced to one variant (with
// its audio group) plays fixed at the definition chosen from the first
// frame. Choice: the largest width that fits in the Settings ceiling, without Dolby
// Vision (dvh1/dvhe: a muted trailer in the background is not the place to switch the
// TV's mode), avc1 preferred over hvc1 at the same width (decodes on any LG).
static int atributo(const char *linha, const char *nome, char *dst, unsigned tam) {
  const char *p = linha;
  size_t n = strlen(nome);
  unsigned k = 0;
  while ((p = strstr(p, nome)) != NULL) {
    if ((p == linha || p[-1] == ',' || p[-1] == ':') && p[n] == '=') {
      p += n + 1;
      if (*p == '"') { p++; while (*p && *p != '"' && k + 1 < tam) dst[k++] = *p++; }
      else while (*p && *p != ',' && *p != '\r' && *p != '\n' && k + 1 < tam) dst[k++] = *p++;
      dst[k] = 0;
      return 1;
    }
    p += n;
  }
  dst[0] = 0;
  return 0;
}

#ifndef NV_TRAILER_SAMSUNG   /* so a LG monta o reduzido em disco */
static int montarReduzido(const char *imdb, int teto, char *saida, unsigned tam) {
  char cm[600], cr[600], linha[2048];
  char melhorInf[2048] = "", melhorUri[1024] = "", melhorAudio[128] = "";
  int melhorW = 0, melhorAvc = 0;
  FILE *f, *g;
#ifdef NV_ANDROID
  // ANDROID: "Máxima" becomes 1080p. On the TCL Smart TV Pro (Mali-G52) the
  // 3840px hvc1 variant froze the interface for 8 s and then for 20 s when opening the
  // background trailer (log of 30/09: clr=19535 ms). The trailer plays behind the
  // page text; 1080p already fills the screen.
  if (!teto || teto > 1080) teto = 1080;
#endif
  caminhoMaster(imdb, cm, sizeof cm, ".m3u8");
  caminhoMaster(imdb, cr, sizeof cr, "-play.m3u8");
  if (!cm[0] || !(f = fopen(cm, "r"))) return 0;
  // Passo 1: escolher a variante.
  while (fgets(linha, sizeof linha, f)) {
    char res[32], cod[128], aud[128], uri[1024];
    int w = 0, avc;
    if (strncmp(linha, "#EXT-X-STREAM-INF:", 18)) continue;
    atributo(linha, "RESOLUTION", res, sizeof res);
    atributo(linha, "CODECS", cod, sizeof cod);
    atributo(linha, "AUDIO", aud, sizeof aud);
    w = atoi(res);
    if (w <= 0) continue;
    if (strstr(cod, "dvh1") || strstr(cod, "dvhe")) continue;
    if (teto && w > (teto >= 1080 ? 1920 : teto >= 720 ? 1280 : 864)) continue;
    avc = strstr(cod, "avc1") != NULL;
    if (!fgets(uri, sizeof uri, f)) break;
    uri[strcspn(uri, "\r\n")] = 0;
    if (uri[0] == '#' || strncmp(uri, "http", 4)) continue;
    if (w > melhorW || (w == melhorW && avc && !melhorAvc)) {
      melhorW = w; melhorAvc = avc;
      snprintf(melhorInf, sizeof melhorInf, "%s", linha);
      snprintf(melhorUri, sizeof melhorUri, "%s", uri);
      snprintf(melhorAudio, sizeof melhorAudio, "%s", aud);
    }
  }
  if (!melhorW) { fclose(f); return 0; }
  // Step 2: write the reduced one with the audio group of the variant.
  g = fopen(cr, "w");
  if (!g) { fclose(f); return 0; }
  fprintf(g, "#EXTM3U\n#EXT-X-VERSION:6\n#EXT-X-INDEPENDENT-SEGMENTS\n");
  rewind(f);
  while (fgets(linha, sizeof linha, f)) {
    char grp[128];
    if (strncmp(linha, "#EXT-X-MEDIA:", 13)) continue;
    if (!strstr(linha, "TYPE=AUDIO")) continue;
    atributo(linha, "GROUP-ID", grp, sizeof grp);
    if (melhorAudio[0] && !strcmp(grp, melhorAudio)) { fputs(linha, g); break; }
  }
  fputs(melhorInf, g);
  fprintf(g, "%s\n", melhorUri);
  fclose(g); fclose(f);
  printf("[trailer] apple %s: variante %dpx %s (teto %d)\n", imdb, melhorW, melhorAvc ? "avc1" : "hvc1", teto);
  fflush(stdout);
  snprintf(saida, tam, "file://%s", cr);
  return 1;
}
#endif  /* !NV_TRAILER_SAMSUNG */

#ifdef NV_TRAILER_SAMSUNG
// SAMSUNG: NEVER THE MASTER IN the <video>. Proven on the Tizen 10 emulator (winpc,
// 22/09/2026, klog of muse-server): given Apple's master (93 to 165
// #EXT-X-STREAM-INF, three CDN "pathways", content steering), the Samsung
// HLS engine (STREAMING_ENGINE, inside muse-server, the SYSTEM's media server,
// not the app's) sometimes builds the wrong variant table ("total streams are = 4" for the same master that another time gave 7) and, on the
// first ABR switch ("Bitrate Change: 0 -> 3"), requests variant 3 with a
// garbage memory URL (".../MZPlayLocal.woa/hls/%A5%DE%96..."). From then on it repeats the request every 10 ms forever; the closing of the element
// gets stuck on it and muse-server reports "[DEADLOCK] player ... does not return
// value within (90) second" and restarts. Meanwhile NO <video> plays:
// it is the owner's "played a trailer and then none plays anymore", and the total silence
// of log 1646 (no error, no playing).
//
// The remedy is the same as the LG reduced one, by another path: the MEDIA playlist of a single variant (video only, avc1, at the ceiling width). Without
// a master there is no table, no ABR switch, and no corrupted URL. Measured on the
// same emulator, four titles in a row creating and destroying the element:
// `playing` in 1.1 to 3.2 s, at the definition chosen from the first frame
// (the master took 10.5 s and started at 556x232). The price: no audio. Apple delivers the audio in a
// separate playlist, and an <audio> beside the <video> froze the video on the emulator (two
// players at once). In the background the trailer is muted, and so is the full screen (owner, 22/09/2026: "trailer stays muted": nothing
// switches to YouTube because of sound; see trailerfonte.h).
//
// Choice: the same as montarReduzido (largest width that fits in the ceiling, no Dolby
// Vision), but avc1 MANDATORY when it exists: it decodes on any Samsung
// and it is what the emulator proved. hvc1 only when the title has no avc1. The URIs
// of the master are absolute; a relative one is discarded (resolving it against the master
// would be redoing exactly what the Samsung engine gets wrong).
static int varianteMidia(const char *master, int teto, char *dst, unsigned tam) {
  const char *p = master;
  char melhorUri[1024] = "";
  int melhorW = 0, melhorAvc = 0;
  if (!master) return 0;
  while ((p = strstr(p, "#EXT-X-STREAM-INF:")) != NULL) {
    char linha[2048], res[32], cod[128], uri[1024];
    const char *fimLinha = strchr(p, '\n'), *u, *fimU;
    size_t n;
    int w, avc;
    if (!fimLinha) break;
    n = (size_t)(fimLinha - p);
    if (n >= sizeof linha) n = sizeof linha - 1;
    memcpy(linha, p, n); linha[n] = 0;
    u = fimLinha + 1;
    fimU = strchr(u, '\n');
    n = fimU ? (size_t)(fimU - u) : strlen(u);
    if (n >= sizeof uri) n = sizeof uri - 1;
    memcpy(uri, u, n); uri[n] = 0;
    uri[strcspn(uri, "\r")] = 0;
    p = fimLinha;
    atributo(linha, "RESOLUTION", res, sizeof res);
    atributo(linha, "CODECS", cod, sizeof cod);
    w = atoi(res);
    if (w <= 0 || strncmp(uri, "http", 4)) continue;
    if (strstr(cod, "dvh1") || strstr(cod, "dvhe")) continue;
    if (teto && w > (teto >= 1080 ? 1920 : teto >= 720 ? 1280 : 864)) continue;
    avc = strstr(cod, "avc1") != NULL;
    if ((avc && !melhorAvc) || (avc == melhorAvc && w > melhorW)) {
      melhorW = w; melhorAvc = avc;
      snprintf(melhorUri, sizeof melhorUri, "%s", uri);
    }
  }
  if (!melhorW) return 0;
  snprintf(dst, tam, "%s", melhorUri);
  printf("[trailer] apple: variante de midia %dpx %s (teto %d), sem master\n", melhorW, melhorAvc ? "avc1" : "hvc1", teto);
  fflush(stdout);
  return 1;
}
#endif

// NORMALIZATION the same as tvOS: lowercase, no accents (only the two-byte Latin block,
// which is what film titles have), "&" becomes " and ", everything that is not a letter or digit becomes
// a space, spaces collapsed. Articles STAY: "The
// Batman" and "Batman" are different films.
static void normalizar(const char *s, char *dst, unsigned tam) {
  static const char *const acent = "ÀÁÂÃÄÅàáâãäåÈÉÊËèéêëÌÍÎÏìíîïÒÓÔÕÖØòóôõöøÙÚÛÜùúûüÝýÿÑñÇç";
  static const char *const base  = "AAAAAAaaaaaaEEEEeeeeIIIIiiiiOOOOOOooooooUUUUuuuuYyyNnCc";
  unsigned k = 0;
  int espaco = 1;
  const unsigned char *p = (const unsigned char *)s;
  while (*p && k + 2 < tam) {
    int c = -1;
    if (*p == '&') { c = ' '; /* " and " abaixo */
      if (!espaco && k + 1 < tam) dst[k++] = ' ';
      if (k + 4 < tam) { memcpy(dst + k, "and ", 4); k += 4; }
      espaco = 1; p++; continue; }
    if (*p < 0x80) { c = *p++; }
    else if ((*p & 0xE0) == 0xC0 && p[1]) {
      const char *q = acent; int i = 0; c = ' ';
      while (*q) { if ((unsigned char)q[0] == p[0] && (unsigned char)q[1] == p[1]) { c = base[i]; break; } q += 2; i++; }
      p += 2;
    } else { c = ' '; while ((*p & 0xC0) == 0x80 || *p >= 0xC0) { p++; if (!*p) break; if ((*p & 0xC0) != 0x80) break; } }
    if (isalnum(c)) { dst[k++] = (char)tolower(c); espaco = 0; }
    else if (!espaco) { dst[k++] = ' '; espaco = 1; }
  }
  while (k && dst[k - 1] == ' ') k--;
  dst[k] = 0;
}

static int anoDe(const char *meta) {
  const char *p = meta;
  while (p && *p) {
    if (isdigit((unsigned char)p[0]) && isdigit((unsigned char)p[1]) && isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3]) &&
        !isdigit((unsigned char)p[4])) { int a = atoi(p); if (a > 1880 && a < 2100) return a; }
    p++;
  }
  return 0;
}

static void urlEncode(const char *s, char *dst, unsigned tam) {
  static const char hex[] = "0123456789ABCDEF";
  unsigned k = 0;
  for (; *s && k + 4 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') dst[k++] = (char)c;
    else { dst[k++] = '%'; dst[k++] = hex[c >> 4]; dst[k++] = hex[c & 15]; }
  }
  dst[k] = 0;
}

static int anoDeEpoca(double ms) {
  time_t t = (time_t)(ms / 1000.0);
  struct tm tmv;
  if (ms <= 0) return 0;
  gmtime_r(&t, &tmv);
  return tmv.tm_year + 1900;
}

// THE KEY AT THE TOP LEVEL of the object, not the first occurrence: a search item carries genres[0].type="Genre" and genres[0].id BEFORE its own
// type/id, and js_texto (which finds the first) returned the genre. It walks the
// object skipping each whole nested value. It returns the pointer to the key
// (so that js_texto/js_num can read from there) or NULL.
static const char *chaveTopo(const char *obj, const char *fim, const char *chave) {
  const char *p = obj;
  size_t n = strlen(chave);
  if (!p || *p != '{') return NULL;
  p++;
  while (p < fim && *p) {
    const char *k;
    while (p < fim && (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
    if (p >= fim || *p == '}') return NULL;
    if (*p != '"') return NULL;
    k = p + 1;
    p = k;
    while (p < fim && *p && *p != '"') { if (*p == '\\') p++; p++; }
    if (p >= fim) return NULL;
    if ((size_t)(p - k) == n && !strncmp(k, chave, n)) return k - 1;
    p++;
    while (p < fim && (*p == ' ' || *p == ':')) p++;
    if (*p == '{' || *p == '[') p = js_fim(p);
    else if (*p == '"') { p++; while (p < fim && *p && *p != '"') { if (*p == '\\') p++; p++; } if (p < fim) p++; }
    else while (p < fim && *p && *p != ',' && *p != '}') p++;
  }
  return NULL;
}

// THE ART THE SAME SEARCH ALREADY BRINGS (23/09/2026). Each search item comes with
// images.shelfImageBackground: the title's key art, 3840x2160, WITHOUT the name
// written on it (checked on Dune: Part Two, two figures against the sunset,
// no lettering), served by mzstatic at any size through the template
// "{w}x{h}.{f}". MEASURED on the C9: 1920x1080.jpg = 300 KB in 0.25-0.29 s with a
// new connection (mzstatic is at 30 ms; TMDB at 150). It is the "Apple TV" source
// of the highlight: no extra request when the trailer already searched the title.
static void arteDoItem(const char *it, const char *ie, char *arte, unsigned tam) {
  const char *b = strstr(it, "\"shelfImageBackground\"");
  if (!arte || !tam) return;
  arte[0] = 0;
  if (!b || b > ie) return;
  if (!js_texto(b, ie, "url", arte, tam) || !strstr(arte, "{w}x{h}") ||
      strncmp(arte, "https://", 8)) arte[0] = 0;
}

// Search: a single id of the right type, same normalized title and year +-1.
// Two distinct candidates = none (a remake from the same year is the case where guessing goes wrong).
// No network: `corpo` is the response of /search.
static int escolherNaBusca(const char *corpo, const char *titulo, int ano, int serie,
                           char *id, unsigned tam, char *arte, unsigned tamArte) {
  char norm[256], achado[80] = "", arteAchada[600] = "";
  const char *fim, *shelves, *sh;
  int n = 0, anoAchado = 0;
  if (arte && tamArte) arte[0] = 0;
  normalizar(titulo, norm, sizeof norm);
  if (!norm[0] || !corpo) return 0;
  fim = corpo + strlen(corpo);
  shelves = js_array(corpo, fim, "shelves");
  for (sh = shelves; sh; sh = js_prox(js_fim(sh))) {
    const char *she = js_fim(sh), *it;
    for (it = js_array(sh, she, "items"); it; it = js_prox(js_fim(it))) {
      const char *ie = js_fim(it);
      char tipo[16] = "", iid[80], tit[256], tn[256];
      const char *kt = chaveTopo(it, ie, "type"), *ki = chaveTopo(it, ie, "id"),
                 *kn = chaveTopo(it, ie, "title"), *kd = chaveTopo(it, ie, "releaseDate");
      int a;
      if (kt) js_texto(kt, ie, "type", tipo, sizeof tipo);
      if (strcmp(tipo, serie ? "Show" : "Movie")) continue;
      if (!ki || !kn || !js_texto(ki, ie, "id", iid, sizeof iid) || !js_texto(kn, ie, "title", tit, sizeof tit)) continue;
      normalizar(tit, tn, sizeof tn);
      if (strcmp(tn, norm)) continue;
      a = kd ? anoDeEpoca(js_num(kd, ie, "releaseDate", 0)) : 0;
      if (!a || abs(a - ano) > 1) continue;
      if (achado[0] && strcmp(achado, iid)) { n = 2; break; }
      if (!achado[0]) {
        snprintf(achado, sizeof achado, "%s", iid); n = 1; anoAchado = a;
        arteDoItem(it, ie, arteAchada, sizeof arteAchada);
      }
    }
    if (n > 1) break;
  }
  printf("[arte-apple] busca titulo=%.160s ano=%d tipo=%s candidatos=%d id=%s ano_encontrado=%d arte=%d\n",
         titulo, ano, serie ? "Show" : "Movie", n,
         n == 1 ? achado : "-", n == 1 ? anoAchado : 0, n == 1 && arteAchada[0] != 0);
  if (n != 1) return 0;
  snprintf(id, tam, "%s", achado);
  if (arte && tamArte) snprintf(arte, tamArte, "%s", arteAchada);
  return 1;
}

static int buscarId(const char *titulo, int ano, int serie, char *id, unsigned tam,
                    char *arte, unsigned tamArte) {
  char norm[256], enc[768], url[1100];
  char *corpo;
  int r;
  normalizar(titulo, norm, sizeof norm);
  if (!norm[0]) return 0;
  urlEncode(titulo, enc, sizeof enc);
  snprintf(url, sizeof url, UTS_HOST "/search?" UTS_QUERY "&searchTerm=%s", enc);
  corpo = rede_baixar_com(url, 12, CABS);
  if (!corpo) return -1;
  r = escolherNaBusca(corpo, titulo, ano, serie, id, tam, arte, tamArte);
  free(corpo);
  return r;
}

// ART BY IMDb + year + type, including the one seeded by the trailer: a search
// with a corrected type must not contaminate art requests of the original type.
#define TA_ARTE_MAX 64
typedef struct { char imdb[16]; char modelo[600]; int sabida, ano, serie; } ArteApple;
static ArteApple tabArte[TA_ARTE_MAX];
static int proxArte;
// Its OWN static lock: trailerapple_arte runs on the network threads of
// tex_cache, which can arrive before any trailerapple_pedir, and the
// SDL_mutex of trancar() is created lazily, with no protection against two threads.
static pthread_mutex_t arteTrava = PTHREAD_MUTEX_INITIALIZER;
static void guardarArte(const char *imdb, int ano, int serie, const char *modelo) {
  int i;
  ArteApple *a = NULL;
  for (i = 0; i < TA_ARTE_MAX; i++) if (tabArte[i].sabida && tabArte[i].ano == ano && tabArte[i].serie == serie && !strcmp(tabArte[i].imdb, imdb)) { a = &tabArte[i]; break; }
  if (!a) { a = &tabArte[proxArte]; proxArte = (proxArte + 1) % TA_ARTE_MAX; }
  snprintf(a->imdb, sizeof a->imdb, "%s", imdb);
  snprintf(a->modelo, sizeof a->modelo, "%s", modelo ? modelo : "");
  a->sabida = 1; a->ano = ano; a->serie = serie;
}

int trailerapple_arte(const char *imdb, const char *titulo, int ano, int serie,
                      char *modelo, size_t n) {
  char id[80], arte[600] = "";
  int i, r;
  if (!imdb || !imdb[0] || !titulo || !titulo[0] || ano <= 0 || !modelo || !n) return 0;
  pthread_mutex_lock(&arteTrava);
  for (i = 0; i < TA_ARTE_MAX; i++)
    if (tabArte[i].sabida && tabArte[i].ano == ano && tabArte[i].serie == serie && !strcmp(tabArte[i].imdb, imdb)) {
      snprintf(modelo, n, "%s", tabArte[i].modelo);
      pthread_mutex_unlock(&arteTrava);
      return modelo[0] ? 1 : 0;
    }
  pthread_mutex_unlock(&arteTrava);
  r = buscarId(titulo, ano, serie, id, sizeof id, arte, sizeof arte);
  // Art requires the requested type; trying the opposite can accept a homonym.
  if (r < 0) return -1;
  pthread_mutex_lock(&arteTrava);
  guardarArte(imdb, ano, serie, r > 0 ? arte : "");
  pthread_mutex_unlock(&arteTrava);
  snprintf(modelo, n, "%s", r > 0 ? arte : "");
  return modelo[0] ? 1 : 0;
}

// backgroundVideo first (it is the loop that Apple itself plays behind the title and
// brings the 4K more often), movieClips after. canvas.shelves NOT: it is "more like
// this", the trailer of ANOTHER film.
static int hlsDe(const char *id, int serie, char *url, unsigned tam) {
  char u[1100];
  char *corpo;
  const char *fim, *data, *content, *bg, *assets, *pl;
  int ok = 0;
  snprintf(u, sizeof u, UTS_HOST "/%s/%s?" UTS_QUERY, serie ? "shows" : "movies", id);
  corpo = rede_baixar_com(u, 12, CABS);
  if (!corpo) return -1;
  fim = corpo + strlen(corpo);
  data = strstr(corpo, "\"data\"");
  content = data ? strstr(data, "\"content\"") : NULL;
  bg = content ? strstr(content, "\"backgroundVideo\"") : NULL;
  assets = bg ? strstr(bg, "\"assets\"") : NULL;
  if (assets && js_texto(assets, fim, "hlsUrl", url, tam) && url[0]) ok = 1;
  if (!ok) {
    pl = data ? strstr(data, "\"playables\"") : NULL;
    if (pl) { const char *mc = strstr(pl, "\"movieClips\"");
      if (mc && js_texto(mc, fim, "hlsUrl", url, tam) && url[0]) ok = 1; }
  }
  free(corpo);
  return ok;
}

typedef struct { char imdb[16], titulo[200], meta[96]; int serie; } Pedido;

static void *buscar(void *arg) {
  Pedido *p = arg;
  char id[80], url[1024] = "";
  int ano = anoDe(p->meta), r = 0, semResposta = 0;
  Entrada *e;
  if (ano) {
    int serie = p->serie;
    char arte[600] = "";
    r = buscarId(p->titulo, ano, serie, id, sizeof id, arte, sizeof arte);
    // The catalog does not always label the type (an item from "continue watching"
    // without `tipo`, a collection): without matching as requested, it tries the other type. A
    // film and a series with the same name and year is a rare case; not finding the
    // trailer of an Apple series for lack of a label was the common case.
    if (r == 0) { serie = !serie; r = buscarId(p->titulo, ano, serie, id, sizeof id, arte, sizeof arte); }
    if (r >= 0) { pthread_mutex_lock(&arteTrava); guardarArte(p->imdb, ano, serie, r > 0 ? arte : ""); pthread_mutex_unlock(&arteTrava); }
    if (r < 0) semResposta = 1;
    else if (r == 1) { r = hlsDe(id, serie, url, sizeof url); if (r < 0) semResposta = 1; }
  }
#ifdef NV_TRAILER_SAMSUNG
  char midia[600] = "";
  if (url[0]) {
    // Samsung: the master is only READ here, never delivered to the <video> (see
    // varianteMidia). Without a usable variant, Apple counts as "no
    // trailer" and the caller falls back to YouTube.
    char *m = rede_baixar_com(url, 12, NULL);
    if (!m) semResposta = 1;
    else if (!varianteMidia(m, ajustes_trailer_qualidade(), midia, sizeof midia)) url[0] = 0;
    free(m);
  }
#else
  if (url[0]) {
    // The master goes to disk: the reduced one of a variant comes out of it.
    // (On Samsung the master does not go to the <video>: see varianteMidia.)
    char cm[600];
    char *m = rede_baixar_com(url, 12, CABS);
    caminhoMaster(p->imdb, cm, sizeof cm, ".m3u8");
    if (m && cm[0]) { FILE *g = fopen(cm, "w"); if (g) { fputs(m, g); fclose(g); } }
    free(m);
  }
#endif
  printf("[trailer] apple %s (%s %d): %s\n", p->imdb, p->titulo, ano,
         semResposta ? "sem resposta" : url[0] ? "HLS" : !ano ? "sem ano" : "sem trailer");
  fflush(stdout);
  trancar();
  e = reservar(p->imdb);
  e->emVoo = 0; e->respondeu = 1;
  snprintf(e->url, sizeof e->url, "%s", url);
  e->toca[0] = 0; e->tocaQual = -1;
#ifdef NV_TRAILER_SAMSUNG
  // The variant is valid for the ceiling at the time of the search. Changing the ceiling in Settings
  // only takes effect on the next search (a hit lasts 1 h): keeping the whole master per
  // title to redo the choice would cost ~80 KB x TA_MAX of heap on the TV.
  if (url[0]) { snprintf(e->toca, sizeof e->toca, "%s", midia); e->tocaQual = ajustes_trailer_qualidade(); }
#endif
  e->expira = semResposta ? 0 : (long)time(NULL) + (url[0] ? 3600 : 12 * 3600);
  if (!semResposta) gravarDisco(e);
  destrancar();
  free(p);
  return NULL;
}

void trailerapple_pedir(const char *imdb, const char *titulo, const char *meta, int serie) {
  Entrada *e;
  Pedido *p;
  pthread_t f;
  if (!imdb || !imdb[0] || !titulo || !titulo[0]) return;
  trancar();
  e = reservar(imdb);
  if (!e->respondeu && !e->emVoo && lerDisco(e)) {
    // A disk response is only valid with the master alongside: without it there is no reduced one,
    // and the whole master (ABR) is not usable: the frame changes size in the middle
    // and the crop comes out wrong.
    char cm[600];
    struct stat st;
    caminhoMaster(imdb, cm, sizeof cm, ".m3u8");
#ifdef NV_TRAILER_SAMSUNG
    // Cache from before this version keeps only the master: without a media variant
    // it is not usable (the master no longer goes to the <video>), so search again.
    (void)st; (void)cm; e->respondeu = !e->url[0] || e->toca[0];
#else
    e->respondeu = !e->url[0] || (cm[0] && stat(cm, &st) == 0);
#endif
  }
  if (e->emVoo || valido(e)) { destrancar(); return; }
  e->emVoo = 1; e->respondeu = 0;
  destrancar();
  p = calloc(1, sizeof *p);
  if (!p) return;
  snprintf(p->imdb, sizeof p->imdb, "%s", imdb);
  snprintf(p->titulo, sizeof p->titulo, "%s", titulo);
  snprintf(p->meta, sizeof p->meta, "%s", meta ? meta : "");
  p->serie = serie;
  if (pthread_create(&f, NULL, buscar, p) == 0) pthread_detach(f);
  else { free(p); trancar(); e->emVoo = 0; destrancar(); }
}

const char *trailerapple_url(const char *imdb) {
  Entrada *e;
  const char *r = NULL;
  if (!imdb || !imdb[0]) return NULL;
  trancar();
  e = achar(imdb);
  if (e && valido(e) && e->url[0]) {
#ifdef NV_TRAILER_SAMSUNG
    r = e->toca[0] ? e->toca : NULL;
#else
    int teto = ajustes_trailer_qualidade();
    if (e->tocaQual != teto) {
      e->tocaQual = teto;
      if (!montarReduzido(imdb, teto, e->toca, sizeof e->toca)) e->toca[0] = 0;
    }
    // Without a reduced one, no Apple: the caller falls back to IMDb.
    r = e->toca[0] ? e->toca : NULL;
#endif
  }
  destrancar();
  return r;
}

int trailerapple_respondeu(const char *imdb) {
  Entrada *e;
  int r;
  if (!imdb || !imdb[0]) return 1;
  trancar();
  e = achar(imdb);
  r = !e || e->respondeu;
  destrancar();
  return r;
}
