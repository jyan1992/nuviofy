// MAXIMUM SIZE OF AN ADDON'S BASE URL: one number for the whole app (#201).
//
// The addon key is embedded in the PATH of the URL (addons.h), and some addons embed
// the WHOLE configuration: Comet's is a base64 of about 830 characters, and its URL
// goes past 870. While each module kept the base in its own `char[600]`, it was cut
// off silently as early as the account read, Comet received half a configuration and
// answered the manifest "❌ | Comet", with a single source. Nothing in the log said
// the URL had been cut.
//
// 2048 and not 1024: Comet's default configuration already takes 870, and each extra
// debrid service in the same configuration adds to it. 2048 is more than twice the
// measured case and still keeps <base> + path well under the 4096 that rede.c accepts.
//
// WHOEVER STORES THE BASE USES THIS NUMBER. Whoever builds a request (<base>/stream/...,
// <base>/catalog/...) uses NV_ADDON_PEDIDO_MAX and CHECKS the return of snprintf with
// NV_COUBE: a request that did not fit is not sent. A cut URL is not a worse URL, it is
// ANOTHER URL, and the addon answers it as if it were valid.
//
// WHO DOES NOT USE IT, AND WHY. Two secondary copies stay at 600 because widening them
// would cost too much memory for what they give, and both have the full base at hand
// through another path:
//   - ColSource.base (colecoes.h), 8192 sources: +12 MB. What does not fit is left
//     empty and the read falls back to addons_base_por_id(addonId);
//   - GCanal.base (guia.c), 3 x 900 channels: +3.9 MB. What does not fit is left empty,
//     which is the case "ask every addon for the source". Reminder, fontecache,
//     spotlight and the Live TV diagnostic receive the channel's base and inherit
//     this cap.
// In both, the rule is the same as here: empty yes, cut never.
//
// NEVER PRINT THE BASE. It carries the owner's debrid key; the log says the addon's
// name and the size, and nothing more.
#ifndef NV_ADDONURL_H
#define NV_ADDONURL_H

#define NV_ADDON_URL_MAX    2048
// Base plus a fully percent-encoded 1024-byte channel ID and resource path.
#define NV_ADDON_PEDIDO_MAX (NV_ADDON_URL_MAX + 3 * 1024 + 128)

// O snprintf que escreveu em `buf` coube inteiro? `w` e o retorno dele.
#define NV_COUBE(w, buf) ((w) >= 0 && (size_t)(w) < sizeof(buf))

#include <stdio.h>
#include <stddef.h>

// THE ENTRY POINT. Every addon URL that arrives (account, file, install from the TV)
// goes through here before it is stored. 1 = it fits. 0 = it does not fit, and the log
// line is the only notice the owner will have of it: the caller SKIPS the addon.
// `static inline` so the tests that compile a single module do not need one more file
// on the command line.
static inline int nv_addon_url_cabe(const char *nome, size_t len) {
  if (len < NV_ADDON_URL_MAX) return 1;
  printf("[addons] %s: URL de %lu caracteres nao cabe (maximo %d): addon ignorado\n",
         nome && *nome ? nome : "Addon", (unsigned long)len, NV_ADDON_URL_MAX - 1);
  fflush(stdout);
  return 0;
}

// THE REQUEST (<base>/stream/..., /catalog/..., /manifest.json) FIT IN THE BUFFER?
// `w` is the return of the snprintf that built it, `tam` the size of the buffer. With
// the base limited by NV_ADDON_URL_MAX and the buffer at NV_ADDON_PEDIDO_MAX this should
// never trigger; it exists so that, if an id or a path grows, the cut request does NOT
// GO OUT. The caller skips the request when it returns 0.
static inline int nv_addon_pedido_coube(const char *nome, int w, size_t tam) {
  if (w >= 0 && (size_t)w < tam) return 1;
  printf("[addons] %s: pedido de %d caracteres nao cabe (maximo %lu): pulado\n",
         nome && *nome ? nome : "Addon", w, (unsigned long)tam - 1);
  fflush(stdout);
  return 0;
}

// THE ADDON URL'S QUERY TRAVELS IN EVERY REQUEST (parity with the official Nuvio).
//
// The Nuvio web (addonRepository.canonicalizeUrl, buildStreamUrl, buildSubtitlesUrl,
// buildManifestUrl) separates "<caminho>?<query>" from the installed URL and builds
// "<caminho>/stream/<tipo>/<id>.json?<query>": the query goes into EVERY request. This
// app was throwing the query away (baseNormalizada, #24), and an addon that keeps its
// configuration in it (?apikey=..., ?config=...) received here a request with no
// configuration, which works there.
//
// Rule: the stored BASE keeps the query; whoever builds a request uses nv_addon_url,
// which puts the path BEFORE the query. `fmt` is the path with the leading slash
// ("/stream/%s/%s.json"). It returns the size the request would have (like snprintf),
// to check with nv_addon_pedido_coube/NV_COUBE; a request that did not fit comes out
// as "", never a cut URL.
#include <stdarg.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static inline int nv_addon_url(char *dst, size_t n, const char *base, const char *fmt, ...) {
  char caminho[NV_ADDON_PEDIDO_MAX];
  const char *q;
  int lb, wp, w;
  va_list ap;
  if (!base) base = "";
  q = strchr(base, '?');
  lb = (int)(q ? (size_t)(q - base) : strlen(base));
  while (lb > 0 && base[lb - 1] == '/') lb--;
  va_start(ap, fmt);
  wp = vsnprintf(caminho, sizeof caminho, fmt, ap);
  va_end(ap);
  if (wp < 0 || (size_t)wp >= sizeof caminho) { if (dst && n) dst[0] = 0; return wp < 0 ? -1 : lb + wp; }
  if (!dst || !n) return -1;
  w = snprintf(dst, n, "%.*s%s%s", lb, base, caminho, q ? q : "");
  if (w < 0 || (size_t)w >= n) dst[0] = 0;
  return w;
}

// THE ID IN THE PATH (/stream/<tipo>/<id>.json, /meta/..., /subtitles/...).
// The Nuvio web passes the id through encodeURIComponent (buildStreamUrl, buildMetaUrl,
// encodeSubtitleId); here it went in raw. An id with a space, "/", "#", "?", "%" or an
// accent (an IPTV channel, an id that is a URL) became another path or an invalid
// request. It encodes what is not a "pchar" in RFC 3986 and leaves the rest as it is:
// ":" included, which is what every addon already gets from this app ("tt123:1:2") and
// what the Nuvio web sends in subtitles. A common id comes out the same.
// Returns 1 if it fit; 0 leaves `dst` empty.
static inline int nv_addon_id(char *dst, size_t n, const char *id) {
  static const char HEX[] = "0123456789ABCDEF";
  const unsigned char *p = (const unsigned char *)(id ? id : "");
  size_t k = 0;
  if (!dst || !n) return 0;
  for (; *p; p++) {
    int livre = isalnum(*p) || (*p && strchr("-._~:@!$&'()*+,;=", *p));
    if (*p >= 0x80) livre = 0;
    if (k + (livre ? 1 : 3) >= n) { dst[0] = 0; return 0; }
    if (livre) dst[k++] = (char)*p;
    else { dst[k++] = '%'; dst[k++] = HEX[*p >> 4]; dst[k++] = HEX[*p & 15]; }
  }
  dst[k] = 0;
  return 1;
}

// THE NORMALIZATION OF THE INSTALLED URL, one for the whole app (addons, guide, collections).
// The same as the official Nuvio (canonicalizeUrl + normalizeAddonUrl):
//   - spaces around it removed; "stremio://" becomes "https://";
//   - "/manifest.json" at the end of the PATH is removed, case-insensitive ("/Manifest.json");
//   - the trailing slash of the path is removed ("<base>//stream" is another URL for some);
//   - the QUERY STAYS (see nv_addon_url); a lone "?" is not a query.
// What does not fit in `tam` comes out as "" (empty yes, cut never).
static inline void nv_addon_base(const char *url, char *dst, size_t tam) {
  const char *ini, *fim, *q;
  size_t k;
  int w;
  if (!dst || !tam) return;
  dst[0] = 0;
  if (!url) return;
  ini = url;
  while (*ini && isspace((unsigned char)*ini)) ini++;
  fim = ini + strlen(ini);
  while (fim > ini && isspace((unsigned char)fim[-1])) fim--;
  q = memchr(ini, '?', (size_t)(fim - ini));
  if (!q) q = fim;
  w = !strncasecmp(ini, "stremio://", 10)
      ? snprintf(dst, tam, "https://%.*s", (int)(q - ini - 10), ini + 10)
      : snprintf(dst, tam, "%.*s", (int)(q - ini), ini);
  if (w < 0 || (size_t)w >= tam) { dst[0] = 0; return; }
  k = (size_t)w;
  while (k && dst[k - 1] == '/') dst[--k] = 0;
  if (k > 14 && !strcasecmp(dst + k - 14, "/manifest.json")) { k -= 14; dst[k] = 0; }
  while (k && dst[k - 1] == '/') dst[--k] = 0;
  if (fim - q > 1) {
    w = snprintf(dst + k, tam - k, "%.*s", (int)(fim - q), q);
    if (w < 0 || (size_t)w >= tam - k) dst[0] = 0;
  }
}

// ADDON URL TOO LARGE FOR THE FIXED BUFFERS (#203).
//
// 19 people had an addon with a URL of 2 to 8 KB (AIOLists, StremioLabAR) that was
// IGNORED. Raising NV_ADDON_URL_MAX to 8 KB would cost tens of MB in row/channel/list
// vectors, so the large URL lives in a table on the heap (one malloc per large addon)
// and the rest of the app stores a short ALIAS:
//   <esquema>://<host>/~nv<16 hex of the URL's hash>
// The host is there on purpose: per-host logging, grouping and rede_url_publica keep
// working. The alias is DETERMINISTIC (hash of the URL), so a disk cache that stores it
// stays valid at the next startup.
// Whoever talks to the network (rede.c, at the single curl OPT_URL point) EXPANDS the
// alias back into the full URL: normalized, with the request path in the right place
// and the addon's query at the end. Whoever sends the list to the account (sync.c)
// swaps the alias for the EXACT URL that arrived.
//
// The table is global and sits outside `static` via a weak symbol: this header goes into
// several translation units and all of them need to see the same table.
#include <pthread.h>
#include <stdlib.h>
#include <stdint.h>

#define NV_LONGA_MAX 128
typedef struct {
  pthread_mutex_t m; int n;
  char *bruto[NV_LONGA_MAX], *norm[NV_LONGA_MAX], apelido[NV_LONGA_MAX][96];
} NvLonga;
__attribute__((weak)) NvLonga nv_longa = { PTHREAD_MUTEX_INITIALIZER, 0, {0}, {0}, {{0}} };

// Registers `bruto` (any size) and writes the alias into `dst`.
// 0 = failed (no scheme, table full, collision, `dst` too small).
static inline int nv_longa_registrar(const char *bruto, char *dst, size_t n) {
  size_t lb = strlen(bruto), host;
  const char *ini, *e;
  char *norm, apelido[96];
  uint64_t h = 1469598103934665603ULL;
  int i, ok = 0;
  size_t k;
  norm = (char *)malloc(lb + 16);
  if (!norm) return 0;
  nv_addon_base(bruto, norm, lb + 16);
  ini = strstr(norm, "://");
  if (!ini) { free(norm); return 0; }
  e = ini + 3; e += strcspn(e, "/?#"); host = (size_t)(e - norm);
  for (k = 0; k < lb; k++) { h ^= (unsigned char)bruto[k]; h *= 1099511628211ULL; }
  if (host > 60 || snprintf(apelido, sizeof apelido, "%.*s/~nv%016llx", (int)host, norm,
                            (unsigned long long)h) >= (int)sizeof apelido ||
      strlen(apelido) >= n) { free(norm); return 0; }
  pthread_mutex_lock(&nv_longa.m);
  for (i = 0; i < nv_longa.n; i++)
    if (!strcmp(nv_longa.apelido[i], apelido)) { ok = !strcmp(nv_longa.bruto[i], bruto); break; }
  if (i == nv_longa.n && i < NV_LONGA_MAX) {
    nv_longa.bruto[i] = (char *)malloc(lb + 1);
    if (nv_longa.bruto[i]) {
      memcpy(nv_longa.bruto[i], bruto, lb + 1);
      nv_longa.norm[i] = norm; norm = NULL;
      snprintf(nv_longa.apelido[i], sizeof nv_longa.apelido[i], "%s", apelido);
      nv_longa.n++; ok = 1;
    }
  }
  pthread_mutex_unlock(&nv_longa.m);
  free(norm);
  if (ok) snprintf(dst, n, "%s", apelido);
  return ok;
}

// The entry point of every addon URL: if it fits NV_ADDON_URL_MAX it stays as it is;
// otherwise it becomes an alias. 0 = failed (the caller SKIPS and logs).
static inline int nv_addon_url_guardar(const char *nome, const char *url, char *dst, size_t n) {
  if (strlen(url) < NV_ADDON_URL_MAX && strlen(url) < n) { memcpy(dst, url, strlen(url) + 1); return 1; }
  if (nv_longa_registrar(url, dst, n)) {
    printf("[addons] %s: URL de %lu caracteres guardada fora dos buffers fixos\n",
           nome && *nome ? nome : "Addon", (unsigned long)strlen(url));
    fflush(stdout);
    return 1;
  }
  printf("[addons] %s: URL de %lu caracteres nao coube na tabela de URLs grandes: addon ignorado\n",
         nome && *nome ? nome : "Addon", (unsigned long)strlen(url));
  fflush(stdout);
  return 0;
}

// Alias -> the EXACT URL that arrived. NULL = not a known alias. The pointer is valid
// until the process ends (the table never frees).
static inline const char *nv_longa_bruto(const char *u) {
  const char *r = NULL;
  int i;
  if (!u || !strstr(u, "/~nv")) return NULL;
  pthread_mutex_lock(&nv_longa.m);
  for (i = 0; i < nv_longa.n; i++)
    if (!strcmp(nv_longa.apelido[i], u)) { r = nv_longa.bruto[i]; break; }
  pthread_mutex_unlock(&nv_longa.m);
  return r;
}

// Request (<alias>/stream/...) -> full URL, in new memory (free it). NULL = `u` does not
// start with a known alias: use `u` as it is.
static inline char *nv_longa_expandir(const char *u) {
  const char *e, *p, *resto, *qr, *qn;
  char *out = NULL, *norm = NULL;
  size_t la, lp, lq, lr, lrp;
  int i, k;
  if (!u || !(e = strstr(u, "://"))) return NULL;
  e += 3; e += strcspn(e, "/?#");
  if (strncmp(e, "/~nv", 4)) return NULL;
  for (k = 0; k < 16; k++) if (!isxdigit((unsigned char)e[4 + k])) return NULL;
  p = e + 20; la = (size_t)(p - u);
  pthread_mutex_lock(&nv_longa.m);
  for (i = 0; i < nv_longa.n; i++)
    if (strlen(nv_longa.apelido[i]) == la && !strncmp(nv_longa.apelido[i], u, la)) {
      norm = nv_longa.norm[i]; break;
    }
  pthread_mutex_unlock(&nv_longa.m);   // `norm` is never freed: safe outside the lock
  if (!norm) return NULL;
  resto = p;
  qn = strchr(norm, '?');
  lp = qn ? (size_t)(qn - norm) : strlen(norm);
  lq = qn ? strlen(qn + 1) : 0;
  qr = strchr(resto, '?');
  lrp = qr ? (size_t)(qr - resto) : strlen(resto);
  lr = strlen(resto);
  out = (char *)malloc(lp + lr + lq + 4);
  if (!out) return NULL;
  memcpy(out, norm, lp); memcpy(out + lp, resto, lrp); k = (int)(lp + lrp);
  if (lq) {
    out[k++] = '?'; memcpy(out + k, qn + 1, lq); k += (int)lq;
    if (qr && qr[1]) { out[k++] = '&'; memcpy(out + k, qr + 1, strlen(qr + 1)); k += (int)strlen(qr + 1); }
  } else if (qr) { memcpy(out + k, qr, strlen(qr)); k += (int)strlen(qr); }
  out[k] = 0;
  return out;
}

// WHICH ADDON THIS IS, to detect duplicates (B4, #458). ALWAYS the same hash of the
// NORMALIZED URL (scheme and host lowercased), whether it comes LITERAL or as an ALIAS of a
// large URL. The literal used the whole URL and the large one the hash of what the alias
// stores, and at the NV_ADDON_URL_MAX threshold the SAME addon arrived by both forms (a base
// of 2040 stays literal, the same plus "/manifest.json" goes past the limit and becomes an
// alias) and the dedupe counted it twice. One key, hash on both paths: whoever only compares
// (jaNaLista, sync.c) does not even need the full URL.
static inline void nv_addon_chave(const char *url, char *dst, size_t tam) {
  const char *norm = NULL, *b = nv_longa_bruto(url);
  char base[NV_ADDON_URL_MAX];
  int i;
  if (b) {
    pthread_mutex_lock(&nv_longa.m);
    for (i = 0; i < nv_longa.n; i++)
      if (nv_longa.bruto[i] == b) { norm = nv_longa.norm[i]; break; }
    pthread_mutex_unlock(&nv_longa.m);   // `norm` nunca e liberado
  }
  if (!norm) { nv_addon_base(url, base, sizeof base); norm = base; }
  if (!norm[0]) { if (dst && tam) dst[0] = 0; return; }
  {
    const char *e = strstr(norm, "://");
    size_t k, inicioHost = e ? (size_t)(e + 3 - norm) : 0;
    size_t fimHost = inicioHost + (e ? strcspn(e + 3, "/?#") : 0);
    uint64_t h = 1469598103934665603ULL;
    // Userinfo is case-sensitive: only the scheme and the host may become lowercase.
    for (k = inicioHost; k < fimHost; k++)
      if (norm[k] == '@') inicioHost = k + 1;
    for (k = 0; norm[k]; k++) {
      int semCaixa = e && (k < (size_t)(e - norm) || (k >= inicioHost && k < fimHost));
      h ^= (unsigned char)(semCaixa ? tolower((unsigned char)norm[k]) : norm[k]);
      h *= 1099511628211ULL;
    }
    snprintf(dst, tam, "~nv%016llx", (unsigned long long)h);
  }
}

#endif
