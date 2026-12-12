#include "rede.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

// ONLY THIS FUNCTION, and in a file of its own on purpose.
//
// It is the credential redaction for the logs (see rede.h) and touches no network at all:
// there is no socket, no curl, no dlopen, no state. The rest of rede.c has all of that.
//
// WHAT THIS FIXES: tests/debrid.sh fakes the transport (it defines its own rede_postar_st and
// rede_baixar_st), so it CANNOT link rede.c: the symbols would collide. While this function
// lived there, the test simply did not link, and the obvious alternative, a stub in the
// test, would be the worst exit: the one place where debrid.c hides the /d/<chave>/ segment
// of the Real-Debrid link would become code that the test does NOT exercise, and a
// regression that leaked the key into the log would come out green.
//
// Whoever links src/*.c (Mac, ARM, Tizen: all three use a glob) notices no difference: it
// is the same function, in the same header.
const char *rede_url_publica(const char *url, char *dst, unsigned tam) {
  const char *e, *h, *at = NULL, *p;
  unsigned n;
  if (!dst || tam == 0) return "";
  dst[0] = 0;
  if (!url || !*url) return dst;
  e = strstr(url, "://");
  if (!e) { snprintf(dst, tam, "%.*s", (int)tam - 1, url); return dst; }
  h = e + 3;
  while (*h && *h != '/' && *h != '?' && *h != '#') h++;
  // The authority may also carry userinfo (common in IPTV add-ons). The path was already cut,
  // but leaving `usuario:senha@` before the host would still leak a credential into the log.
  // We keep scheme, host and port.
  for (p = e + 3; p < h; p++) if (*p == '@') at = p;
  { const char *inicio = at ? at + 1 : e + 3;
    n = (unsigned)(e + 3 - url);
    if (n >= tam) n = tam - 1;
    memcpy(dst, url, n);
    if (n < tam - 1) {
      unsigned restante = tam - 1 - n;
      unsigned autoridade = (unsigned)(h - inicio);
      if (autoridade > restante) autoridade = restante;
      memcpy(dst + n, inicio, autoridade);
      n += autoridade;
    }
    dst[n] = 0;
  }
  // The "/..." signals that there was a path: without it, a log with a bare host looks like a
  // request to the server's root, which is a wrong reading.
  if (*h && n + 4 < tam) { memcpy(dst + n, "/...", 4); dst[n + 4] = 0; }
  return dst;
}

// ---------------------------------------------------------------------------
// rede_url_log: see rede.h. Rule:
//   - scheme + host (userinfo removed) always stay;
//   - query and fragment become "?<redigido>" (the API key lives there);
//   - on a host that keeps the person's configuration IN THE PATH (list below), every
//     segment becomes <redigido>, except a last one that is a title id (tt123.jpg), which
//     says WHICH poster failed without saying whose;
//   - on any host, a "suspicious" segment becomes <redigido>: >= 24 chars, a uuid, the start
//     of a JWT/base64 JSON ("eyJ"), or one with = % : { | ~ , ; (serialised config). The
//     exception is only for the LAST segment when it looks like a media file (base
//     [A-Za-z0-9_-] up to 40 chars + a known extension): the TMDB file name is 27-32 chars
//     and is what says WHICH image failed.
#define RL_RED "<redigido>"

static int rl_hostChaveNoCaminho(const char *h, unsigned n) {
  static const char *const sufixos[] = {
    "btttr.cc", "elfhosted.com", "elfhosted.cc", "ratingposterdb.com",
    "top-streaming.stream", "top-posters.com", "toposters.com", NULL };
  static const char *const pedacos[] = {
    "aiometadata", "aiopostr", "betterposter", "postersplus", "posters-plus",
    "top-poster", "toposter", "rpdb", NULL };
  int i;
  for (i = 0; sufixos[i]; i++) {
    unsigned k = (unsigned)strlen(sufixos[i]);
    if (n >= k && !strncasecmp(h + n - k, sufixos[i], k) &&
        (n == k || h[n - k - 1] == '.')) return 1;
  }
  for (i = 0; pedacos[i]; i++) {
    unsigned k = (unsigned)strlen(pedacos[i]), j;
    for (j = 0; j + k <= n; j++) if (!strncasecmp(h + j, pedacos[i], k)) return 1;
  }
  return 0;
}

static int rl_ehHex(char c) { return isxdigit((unsigned char)c) != 0; }

static int rl_uuid(const char *s, unsigned n) {
  unsigned i;
  if (n != 36) return 0;
  for (i = 0; i < 36; i++) {
    if (i == 8 || i == 13 || i == 18 || i == 23) { if (s[i] != '-') return 0; }
    else if (!rl_ehHex(s[i])) return 0;
  }
  return 1;
}

static int rl_arquivoMidia(const char *s, unsigned n) {
  static const char *const ext[] = { "jpg", "jpeg", "png", "webp", "gif", "svg",
                                     "avif", "bmp", NULL };
  unsigned p, i;
  for (p = n; p > 0 && s[p - 1] != '.'; p--) {}
  if (p < 2 || p - 1 > 40) return 0;           // no dot, empty base or long base
  for (i = 0; i + 1 < p; i++)
    if (!isalnum((unsigned char)s[i]) && s[i] != '_' && s[i] != '-') return 0;
  for (i = 0; ext[i]; i++)
    if (n - p == strlen(ext[i]) && !strncasecmp(s + p, ext[i], n - p)) return 1;
  return 0;
}

// Last segment on a host with a key in the path: it only stays if it is a title id (tt123,
// 12345, tmdb-123, with or without extension). Anything else may be the configuration itself.
static int rl_idTitulo(const char *s, unsigned n) {
  unsigned i = 0, dig = 0;
  if (n >= 2 && s[0] == 't' && s[1] == 't') i = 2;
  else if (n >= 5 && !strncasecmp(s, "tmdb", 4) && (s[4] == '-' || s[4] == '_')) i = 5;
  for (; i < n && isdigit((unsigned char)s[i]); i++) dig++;
  if (!dig || dig > 12) return 0;
  if (i == n) return 1;
  if (s[i] != '.' || n - i - 1 < 2 || n - i - 1 > 5) return 0;
  for (i++; i < n; i++) if (!isalnum((unsigned char)s[i])) return 0;
  return 1;                                     // tt123.jpg, tt123.json
}

int rede_segmento_suspeito(const char *s, unsigned n) {
  unsigned i;
  if (n >= 24) return 1;
  if (rl_uuid(s, n)) return 1;
  if (n >= 3 && !strncmp(s, "eyJ", 3)) return 1;
  for (i = 0; i < n; i++)
    if (strchr("=%:{}|~,;", s[i])) return 1;
  return 0;
}

const char *rede_url_log(const char *url, char *dst, unsigned tam) {
  const char *e, *h, *a, *p, *fimHost;
  unsigned n = 0;
  int chaveNoCaminho;
  if (!dst || tam == 0) return "";
  dst[0] = 0;
  if (!url || !*url) return dst;
#define RL_POE(s, k) do { unsigned _k = (unsigned)(k); \
    if (_k > tam - 1 - n) { _k = tam - 1 - n; } memcpy(dst + n, (s), _k); n += _k; dst[n] = 0; } while (0)
  e = strstr(url, "://");
  if (!e) { snprintf(dst, tam, "%s", url); return dst; }
  h = e + 3;
  for (fimHost = h; *fimHost && *fimHost != '/' && *fimHost != '?' && *fimHost != '#'; fimHost++) {}
  for (a = h, p = h; p < fimHost; p++) if (*p == '@') a = p + 1;
  RL_POE(url, h - url);
  RL_POE(a, fimHost - a);
  chaveNoCaminho = rl_hostChaveNoCaminho(a, (unsigned)(fimHost - a));
  p = fimHost;
  while (*p == '/') {
    const char *s = p + 1, *f = s;
    int ultimo, red;
    while (*f && *f != '/' && *f != '?' && *f != '#') f++;
    ultimo = *f != '/';
    RL_POE("/", 1);
    if (f > s) {
      unsigned k = (unsigned)(f - s);
      if (chaveNoCaminho) red = !(ultimo && rl_idTitulo(s, k));
      else if (ultimo && rl_arquivoMidia(s, k)) red = 0;
      else red = rede_segmento_suspeito(s, k);
      if (red) RL_POE(RL_RED, sizeof RL_RED - 1);
      else RL_POE(s, k);
    }
    p = f;
  }
  if (*p == '?' || *p == '#') RL_POE("?" RL_RED, sizeof RL_RED);
#undef RL_POE
  return dst;
}
