// Ver trailerytb.h.
#include "trailerytb.h"
#include "rede.h"
#include "js.h"
#include "dados.h"
#include "ajustes.h"
#include "extras.h"
#include "idiomacod.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#ifdef NV_ANDROID
#include "jpegrapido.h"
#include <SDL2/SDL_image.h>
#endif

#define YT_MAX 32
typedef struct {
  char yt[16];
  char toca[600];     // file:// of the reduced one, or empty
  long expira;        // epoch; resposta negativa vale YT_NEG_S
  float zoom;         // ver trailerytb_zoom
  float tarja;        // see trailerytb_tarja
  int  emVoo, respondeu, removido;   // removed: YouTube answered without a trailer (not network)
} Entrada;
static Entrada tab[YT_MAX];
static int nTab, prox;
static SDL_mutex *mtx;

#define YT_NEG_S     (30 * 60)        // sem trailer: tenta de novo em 30 min
#define YT_VISITOR_S (6 * 3600)       // visitor_data reaproveitado por 6 h
static char visitor[1024];
static long visitorEm;

static void trancar(void)   { if (!mtx) mtx = SDL_CreateMutex(); SDL_LockMutex(mtx); }
static void destrancar(void){ SDL_UnlockMutex(mtx); }

static Entrada *achar(const char *yt) {
  int i;
  for (i = 0; i < nTab; i++) if (!strcmp(tab[i].yt, yt)) return &tab[i];
  return NULL;
}
static Entrada *reservar(const char *yt) {
  Entrada *e = achar(yt);
  if (e) return e;
  if (nTab < YT_MAX) e = &tab[nTab++];
  else {
    // Round-robin, skipping whoever is still in flight (otherwise a second thread would
    // go out for the same id and both would write the same .m3u8).
    int k;
    for (k = 0; k < YT_MAX && tab[prox].emVoo; k++) prox = (prox + 1) % YT_MAX;
    e = &tab[prox]; prox = (prox + 1) % YT_MAX;
  }
  memset(e, 0, sizeof *e);
  snprintf(e->yt, sizeof e->yt, "%s", yt);
  return e;
}
static int valido(const Entrada *e) { return e->respondeu && e->expira > (long)time(NULL); }

static int idValido(const char *yt) {
  int i;
  if (!yt) return 0;
  for (i = 0; yt[i]; i++)
    if (!isalnum((unsigned char)yt[i]) && yt[i] != '-' && yt[i] != '_') return 0;
  return i == 11;
}

// The yt-dlp identities (INNERTUBE_CLIENTS), the same as ARC. Check them with each
// version: an old identity is refused.
typedef struct { const char *id, *versao, *ua, *contexto; } Cliente;
static const Cliente CLIENTES[] = {
  { "101", "1.02",
    "Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Safari/605.1.15",
    "\"clientName\":\"VISIONOS\",\"clientVersion\":\"1.02\",\"deviceMake\":\"Apple\","
    "\"deviceModel\":\"RealityDevice17,1\",\"osName\":\"visionOS\",\"osVersion\":\"26.5.23O471\"" },
  { "5", "21.26.4",
    "com.google.ios.youtube/21.26.4 (iPhone16,2; U; CPU iOS 18_3_2 like Mac OS X;)",
    "\"clientName\":\"IOS\",\"clientVersion\":\"21.26.4\",\"deviceMake\":\"Apple\","
    "\"deviceModel\":\"iPhone16,2\",\"osName\":\"iPhone\",\"osVersion\":\"18.3.2.22D82\",\"platform\":\"MOBILE\"" },
};

// visitor_data da pagina de um video. Sem ele o player responde
// LOGIN_REQUIRED ("Sign in to confirm you're not a bot").
static void pegarVisitor(char *dst, unsigned tam) {
  static const char *const cabs[] = {
    "Accept-Language: en-US,en;q=0.9",
    "User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36",
    NULL };
  char *corpo;
  const char *p;
  long agora = (long)time(NULL);
  trancar();
  if (visitor[0] && agora - visitorEm < YT_VISITOR_S) { snprintf(dst, tam, "%s", visitor); destrancar(); return; }
  destrancar();
  dst[0] = 0;
  corpo = rede_baixar_com("https://www.youtube.com/watch?v=dQw4w9WgXcQ&hl=en", 15, cabs);
  if (corpo && (p = strstr(corpo, "\"VISITOR_DATA\":")) != NULL) {
    p += 15;
    while (*p == ' ') p++;
    if (*p == '"') js_cadeia(p, dst, tam);
  }
  free(corpo);
  if (dst[0]) { trancar(); snprintf(visitor, sizeof visitor, "%s", dst); visitorEm = agora; destrancar(); }
}

/* hl/gl of the request to the YouTube player: language of the trailer, or of the interface. */
static void ytPlayerLocale(char *hl, unsigned hlN, char *gl, unsigned glN) {
  static const struct { const char *iso, *hl, *gl; } T[] = {
    { "it", "it", "IT" }, { "en", "en", "US" }, { "pt", "pt", "BR" },
    { "es", "es", "ES" }, { "fr", "fr", "FR" }, { "de", "de", "DE" },
    { "nl", "nl", "NL" }, { "pl", "pl", "PL" }, { "ro", "ro", "RO" },
    { "uk", "uk", "UA" }, { "ru", "ru", "RU" }, { "tr", "tr", "TR" },
    { "ja", "ja", "JP" }, { "ko", "ko", "KR" }, { "zh", "zh", "CN" },
    { "ar", "ar", "SA" }, { "vi", "vi", "VN" }, { "sv", "sv", "SE" },
    { "da", "da", "DK" }, { "no", "no", "NO" }, { "cs", "cs", "CZ" },
    { "sk", "sk", "SK" }, { "sl", "sl", "SI" }, { "hu", "hu", "HU" },
    { "el", "el", "GR" }, { "bg", "bg", "BG" }, { "sr", "sr", "RS" },
    { "bs", "bs", "BA" }, { "lt", "lt", "LT" }, { "id", "id", "ID" },
    { 0, 0, 0 }
  };
  const char *iso = ajustes_trailer_audio();
  int i;
  if (!iso || !iso[0] || iso[0] == '~') iso = idioma_iso(ajustes_idioma());
  snprintf(hl, hlN, "en");
  snprintf(gl, glN, "US");
  if (!iso || !iso[0]) return;
  if (!strncmp(iso, "pt", 2) && (iso[2] == '-' || iso[2] == '_') &&
      (iso[3] | 32) == 'p' && (iso[4] | 32) == 't') {
    snprintf(hl, hlN, "pt"); snprintf(gl, glN, "PT"); return;
  }
  if (!strncmp(iso, "zh", 2) && (iso[2] == '-' || iso[2] == '_') &&
      (iso[3] | 32) == 't') {
    snprintf(hl, hlN, "zh-TW"); snprintf(gl, glN, "TW"); return;
  }
  for (i = 0; T[i].iso; i++)
    if (!strncmp(iso, T[i].iso, 2)) {
      snprintf(hl, hlN, "%s", T[i].hl);
      snprintf(gl, glN, "%s", T[i].gl);
      return;
    }
}

// hlsManifestUrl of a client, or 0. `motivo` receives the playabilityStatus status
// for the log.
static int perguntar(const Cliente *cl, const char *yt, const char *vis,
                     char *hls, unsigned tam, char *motivo, unsigned tamM) {
  char corpoPost[1600], cabUa[300], cabNome[64], cabVer[64], cabVis[1100];
  char hl[8], gl[8], cabAl[64];
  const char *cabs[8];
  char *resp;
  const char *p;
  int n = 0;
  hls[0] = 0; motivo[0] = 0;
  ytPlayerLocale(hl, sizeof hl, gl, sizeof gl);
  snprintf(corpoPost, sizeof corpoPost,
           "{\"videoId\":\"%s\",\"contentCheckOk\":true,\"racyCheckOk\":true,"
           "\"context\":{\"client\":{%s,\"hl\":\"%s\",\"gl\":\"%s\"%s%s%s}},"
           "\"playbackContext\":{\"contentPlaybackContext\":{\"html5Preference\":\"HTML5_PREF_WANTS\"}}}",
           yt, cl->contexto, hl, gl, vis[0] ? ",\"visitorData\":\"" : "", vis, vis[0] ? "\"" : "");
  snprintf(cabUa, sizeof cabUa, "User-Agent: %s", cl->ua);
  snprintf(cabNome, sizeof cabNome, "X-YouTube-Client-Name: %s", cl->id);
  snprintf(cabVer, sizeof cabVer, "X-YouTube-Client-Version: %s", cl->versao);
  cabs[n++] = "Content-Type: application/json";
  cabs[n++] = "Origin: https://www.youtube.com";
  snprintf(cabAl, sizeof cabAl, "Accept-Language: %s-%s,%s;q=0.9", hl, gl, hl);
  cabs[n++] = cabAl; cabs[n++] = cabUa; cabs[n++] = cabNome; cabs[n++] = cabVer;
  if (vis[0]) { snprintf(cabVis, sizeof cabVis, "X-Goog-Visitor-Id: %s", vis); cabs[n++] = cabVis; }
  cabs[n] = NULL;
  resp = rede_postar("https://www.youtube.com/youtubei/v1/player?prettyPrint=false", 15, cabs, corpoPost);
  if (!resp) { snprintf(motivo, tamM, "sem resposta"); return 0; }
  if ((p = strstr(resp, "\"playabilityStatus\"")) != NULL) {
    const char *s = strstr(p, "\"status\":");
    if (s && s - p < 200) { s += 9; while (*s == ' ') s++; if (*s == '"') js_cadeia(s, motivo, tamM); }
  }
  if ((p = strstr(resp, "\"hlsManifestUrl\":")) != NULL) {
    p += 17;
    while (*p == ' ') p++;
    if (*p == '"') js_cadeia(p, hls, tam);
  }
  free(resp);
  return hls[0] != 0;
}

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

// Casa (2026-12-15): YouTube now adds automatic dubs to many videos, and then NO track of the
// group is DEFAULT=YES: the first one won, which on an Italian trailer was the English dub (owner:
// "why is the Piedone trailer in English?"). Track in the wanted language first (original, then
// dubbed by people, then automatic), then the original voice, then the default, then any.
static int pontosFaixaAudio(const char *linha, const char *iso) {
  char lg[24], nm[96], id[48];
  size_t n;
  int orig, aut, pt;
  atributo(linha, "LANGUAGE", lg, sizeof lg);
  atributo(linha, "NAME", nm, sizeof nm);
  atributo(linha, "YT-EXT-AUDIO-CONTENT-ID", id, sizeof id);
  n = strlen(id);
  orig = strstr(nm, "original") != NULL || (n > 2 && !strcmp(id + n - 2, ".4"));
  aut  = strstr(nm, "dubbed-auto") != NULL || (n > 3 && !strcmp(id + n - 3, ".10"));
  pt = strstr(linha, "DEFAULT=YES") ? 1 : 0;
  if (orig) pt += 4;
  if (iso && iso[0] && !strncmp(lg, iso, 2) && (!lg[2] || lg[2] == '-')) pt += aut ? 8 : 12;
  return pt;
}

// The whole master would make the player start at 144p and climb (the poster crop is
// computed on the first frame): reduced to ONE avc1 variant, the largest that fits the
// ceiling in Settings (Android: at most 1080p), with its audio group.
static int montarReduzido(const char *yt, const char *master, char *saida, unsigned tam) {
  char pasta[512], cr[600], inf[8192] = "", uri[4096] = "", aud[128] = "";
  int melhorH = 0, teto = ajustes_trailer_qualidade();
  const char *p = master;
  FILE *g;
  if (!teto || teto > 1080) teto = 1080;
  while ((p = strstr(p, "#EXT-X-STREAM-INF:")) != NULL) {
    // YouTube URLs go past 1 KB (signature in the path): cut, the signature does not match
    // and googlevideo answers 403. Too large, it skips.
    char linha[8192], res[32], cod[128], a[128], u[4096];
    const char *fl = strchr(p, '\n'), *fu;
    size_t n;
    int h;
    if (!fl) break;
    n = (size_t)(fl - p); if (n >= sizeof linha) { p = fl; continue; }
    memcpy(linha, p, n); linha[n] = 0;
    fu = strchr(fl + 1, '\n'); if (!fu) fu = fl + 1 + strlen(fl + 1);
    n = (size_t)(fu - (fl + 1)); if (n >= sizeof u) { p = fl + 1; continue; }
    memcpy(u, fl + 1, n); u[n] = 0; u[strcspn(u, "\r")] = 0;
    p = fl + 1;
    atributo(linha, "RESOLUTION", res, sizeof res);
    atributo(linha, "CODECS", cod, sizeof cod);
    atributo(linha, "AUDIO", a, sizeof a);
    h = strchr(res, 'x') ? atoi(strchr(res, 'x') + 1) : 0;
    if (h <= 0 || h > teto || !strstr(cod, "avc1") || strncmp(u, "http", 4)) continue;
    if (h > melhorH) {
      melhorH = h;
      snprintf(inf, sizeof inf, "%s\n", linha);
      snprintf(uri, sizeof uri, "%s", u);
      snprintf(aud, sizeof aud, "%s", a);
    }
  }
  if (!melhorH || !dados_caminho(pasta, sizeof pasta, "trailer")) return 0;
  snprintf(cr, sizeof cr, "%s/yt-%s-play.m3u8", pasta, yt);
  // Audio: the track in the trailer language (see pontosFaixaAudio); with none from the group,
  // the variant does not play.
  {
    char linha[8192], grp[128], esc[8192] = "", alvo[4] = "";
    int melhor = -1;
    extras_trailer_audio_iso(alvo);
    for (p = master; aud[0] && (p = strstr(p, "#EXT-X-MEDIA:")) != NULL; p++) {
      const char *fl = strchr(p, '\n');
      size_t n = fl ? (size_t)(fl - p) : strlen(p);
      if (n >= sizeof linha) continue;
      memcpy(linha, p, n); linha[n] = 0;
      linha[strcspn(linha, "\r")] = 0;
      if (!strstr(linha, "TYPE=AUDIO")) continue;
      atributo(linha, "GROUP-ID", grp, sizeof grp);
      if (strcmp(grp, aud)) continue;
      { int pt = pontosFaixaAudio(linha, alvo);
        if (pt > melhor) { melhor = pt; snprintf(esc, sizeof esc, "%s", linha); } }
    }
    if (melhor > 1) {
      char nm[96] = "";
      atributo(esc, "NAME", nm, sizeof nm);
      printf("[trailer] youtube %s: audio '%s' (lingua %s)\n", yt, nm, alvo[0] ? alvo : "original");
    }
    if (aud[0] && !esc[0]) return 0;
    if (!(g = fopen(cr, "w"))) return 0;
    fprintf(g, "#EXTM3U\n#EXT-X-INDEPENDENT-SEGMENTS\n");
    if (esc[0]) fprintf(g, "%s\n", esc);
  }
  fputs(inf, g);
  fprintf(g, "%s\n", uri);
  fclose(g);
  printf("[trailer] youtube %s: variante %dp avc1 (teto %d)\n", yt, melhorH, teto);
  fflush(stdout);
  snprintf(saida, tam, "file://%s", cr);
  return 1;
}

static long expiraDe(const char *url) {
  const char *p = strstr(url, "/expire/");
  long t = p ? atol(p + 8) : 0;
  return t > 0 ? t - 300 : (long)time(NULL) + 3 * 3600;
}

#ifdef NV_ANDROID
// Casa (2026-12-12): many trailers are 16:9 files with the cinema bars drawn inside. YouTube
// keeps three real frames of every video (mq1..3.jpg, 320x180, about 5 KB each): the bar is
// measured there, before the trailer opens, so the picture never changes size while it plays.
// Returns the bar height in rows (top and bottom alike), -1 when the frame is of no use.
static int barraDoQuadro(const char *yt, int k) {
  char url[96];
  long n = 0;
  char *b;
  SDL_Surface *s, *c;
  int w0 = 0, h0 = 0, x, y, cima, baixo, r = -1;
  snprintf(url, sizeof url, "https://i.ytimg.com/vi/%s/mq%d.jpg", yt, k);
  b = rede_baixar_bin(url, 3, &n);
  if (!b) return -1;
  s = n > 0 ? jpeg_rapido_carregar_mem((const unsigned char *)b, (size_t)n, 1 << 20, &w0, &h0) : NULL;
  if (!s && n > 0) { SDL_RWops *rw = SDL_RWFromConstMem(b, (int)n); s = rw ? IMG_Load_RW(rw, 1) : NULL; }
  free(b);
  if (!s) return -1;
  c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0);
  SDL_FreeSurface(s);
  if (!c) return -1;
  if (c->h == 180 && c->w >= 160) {
    for (cima = baixo = -1, y = 0; y < c->h; y++) {
      const unsigned char *l = (const unsigned char *)c->pixels + (size_t)y * (size_t)c->pitch;
      for (x = 0; x < c->w; x++, l += 4) if (l[0] > 34 || l[1] > 34 || l[2] > 34) break;
      if (x < c->w) { if (cima < 0) cima = y; baixo = c->h - 1 - y; }
    }
    // A frame that is nearly all black (a title card, a fade) proves nothing.
    if (cima >= 0 && c->h - cima - baixo >= 90) r = cima < baixo ? cima : baixo;
  }
  SDL_FreeSurface(c);
  return r;
}
static float medirZoom(const char *yt, float *tarja) {
  int b[3], n = 0, k, i, barra;
  for (k = 1; k <= 3; k++) {
    int v = barraDoQuadro(yt, k);
    if (v < 0) continue;
    for (i = n; i > 0 && b[i - 1] > v; i--) b[i] = b[i - 1];
    b[i] = v; n++;
  }
  if (!n) return 0.0f;
  barra = n == 3 ? b[1] : b[0];   // median of three, else the most cautious
  printf("[trailer] youtube %s: tarja %d de 180 (%d quadros)\n", yt, barra, n);
  fflush(stdout);
  if (barra < 3) return 1.0f;
  barra++;                         // the soft edge of the bar
  *tarja = (float)barra / 180.0f;
  // Casa (2026-12-14): the zoom that removes the bars of a cinema-format trailer completely is ~1.35: it cuts a
  // quarter of the picture at the sides and blows a 720p video up until it is grainy (owner: "too zoomed, some
  // grainy"). It stops at 1.20; what is left of the bars is a thin band behind the top bar and the rows.
  // Seen on the Mi Box: a 2.2:1 trailer needs 1.25, and stopping it at 1.20 left two slivers of 15 px that look
  // like a mistake. Up to 1.27 the bars go away completely; the cap is only for the wider formats.
  { float z = 180.0f / (180.0f - 2.0f * (float)barra); return z > 1.27f ? 1.20f : z; }
}
#endif

static void *buscar(void *arg) {
  char yt[16], vis[1024], hls[8192], motivo[48], toca[600] = "";
  char *master = NULL;
  long expira = 0, neg = YT_NEG_S;
  float zoom = 0.0f, tarja = 0.0f;
  unsigned i;
  Entrada *e;
  snprintf(yt, sizeof yt, "%s", (const char *)arg);
  free(arg);
  pegarVisitor(vis, sizeof vis);
  for (i = 0; i < sizeof CLIENTES / sizeof *CLIENTES; i++) {
    if (perguntar(&CLIENTES[i], yt, vis, hls, sizeof hls, motivo, sizeof motivo)) break;
    if (!strcmp(motivo, "sem resposta")) neg = 60;   // rede, nao o video: tenta logo de novo
    printf("[trailer] youtube %s: cliente %s sem HLS (%s)\n", yt, CLIENTES[i].id, motivo[0] ? motivo : "?");
    fflush(stdout);
  }
  if (hls[0]) {
    master = rede_baixar(hls, 15);
    if (!master) neg = 60;
    if (master && montarReduzido(yt, master, toca, sizeof toca)) expira = expiraDe(hls);
    else { printf("[trailer] youtube %s: master sem variante avc1\n", yt); fflush(stdout); }
    free(master);
  }
#ifdef NV_ANDROID
  if (toca[0]) zoom = medirZoom(yt, &tarja);
#endif
  trancar();
  e = reservar(yt);
  snprintf(e->toca, sizeof e->toca, "%s", toca);
  e->zoom = zoom;
  e->tarja = tarja;
  e->expira = toca[0] ? expira : (long)time(NULL) + neg;
  e->removido = !toca[0] && neg != 60;
  e->respondeu = 1; e->emVoo = 0;
  destrancar();
  return NULL;
}

void trailerytb_pedir(const char *yt) {
  Entrada *e;
  pthread_t t;
  char *arg;
  if (!idValido(yt)) return;
  trancar();
  e = achar(yt);
  if (e && (e->emVoo || valido(e))) { destrancar(); return; }
  e = reservar(yt);
  e->emVoo = 1; e->respondeu = 0; e->removido = 0; e->toca[0] = 0;
  destrancar();
  arg = strdup(yt);
  if (!arg || pthread_create(&t, NULL, buscar, arg) != 0) {
    free(arg);
    trancar(); e = reservar(yt); e->emVoo = 0; e->respondeu = 1; e->expira = (long)time(NULL) + 60; destrancar();
    return;
  }
  pthread_detach(t);
}

// Copy made under the lock: a thread that ends may reuse the entry right after. Only
// the main thread calls (home and detail), so one buffer is enough.
const char *trailerytb_url(const char *yt) {
  static char copia[600];
  Entrada *e;
  const char *r = NULL;
  if (!idValido(yt)) return NULL;
  trancar();
  e = achar(yt);
  if (e && valido(e) && e->toca[0]) { snprintf(copia, sizeof copia, "%s", e->toca); r = copia; }
  destrancar();
  return r;
}

float trailerytb_zoom(const char *fonte) {
  float z = 0.0f;
  int i;
  if (!fonte || !fonte[0]) return 0.0f;
  trancar();
  for (i = 0; i < nTab; i++) if (tab[i].toca[0] && !strcmp(tab[i].toca, fonte)) { z = tab[i].zoom; break; }
  destrancar();
  return z;
}

// Casa (2026-12-14): the measured bar itself, as a fraction of the frame height (one bar). The zoom
// above is capped, so it cannot give the bar back; the page needs it to slide the frame up instead.
float trailerytb_tarja(const char *fonte) {
  float t = 0.0f;
  int i;
  if (!fonte || !fonte[0]) return 0.0f;
  trancar();
  for (i = 0; i < nTab; i++) if (tab[i].toca[0] && !strcmp(tab[i].toca, fonte)) { t = tab[i].tarja; break; }
  destrancar();
  return t;
}

int trailerytb_respondeu(const char *yt) {
  Entrada *e;
  int r;
  if (!idValido(yt)) return 1;
  trancar();
  e = achar(yt);
  r = e && e->respondeu;
  destrancar();
  return r;
}

// 1 only when YouTube said the video does not serve (removed, private, no HLS). A
// network error does not count: the video may exist and is requested again in 60 s.
int trailerytb_removido(const char *yt) {
  Entrada *e;
  int r;
  if (!idValido(yt)) return 0;
  trancar();
  e = achar(yt);
  r = e && valido(e) && e->removido && !e->toca[0];
  destrancar();
  return r;
}
