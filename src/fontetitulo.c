// Casa (2026-12-18): see fontetitulo.h.
#include "fontetitulo.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

// Latin-1 letters as UTF-8 (C3 80..C3 BF) folded to ASCII; 0 = separator.
static const char *dobra(unsigned char b) {
  static const char *const t[64] = {
    "a","a","a","a","a","a","ae","c","e","e","e","e","i","i","i","i",
    "d","n","o","o","o","o","o",0,"o","u","u","u","u","y",0,"ss",
    "a","a","a","a","a","a","ae","c","e","e","e","e","i","i","i","i",
    "d","n","o","o","o","o","o",0,"o","u","u","u","u","y",0,"y"
  };
  return b >= 0x80 && b <= 0xBF ? t[b - 0x80] : 0;
}

// `separa`: an apostrophe splits the word instead of joining it ("d'Amelie" -> "d amelie").
static int normalizar(const char *in, char *out, size_t cap, int separa) {
  size_t k = 0;
  int palavras = 0, dentro = 0;
  if (!out || !cap) return 0;
  out[0] = 0;
  if (!in) return 0;
  for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
    const char *add = NULL;
    char um[2] = {0, 0};
    if (*p == '\'' || *p == '`') { if (separa) dentro = 0; continue; }   // Grey's -> greys
    if (p[0] == 0xE2 && p[1] == 0x80 && (p[2] == 0x98 || p[2] == 0x99)) { p += 2; if (separa) dentro = 0; continue; }
    if (isalnum(*p) && *p < 128) { um[0] = (char)tolower(*p); add = um; }
    else if (*p == 0xC3 && p[1]) { add = dobra(p[1]); p++; }
    else if (*p == '&') add = "and";
    else if (*p >= 0x80) {                                       // other UTF-8: a separator, skip its bytes
      while ((p[1] & 0xC0) == 0x80) p++;
    }
    if (add && *p != '&') {
      if (!dentro && palavras) { if (k + 1 < cap) out[k++] = ' '; }
      if (!dentro) palavras++;
      dentro = 1;
      for (; *add && k + 1 < cap; add++) out[k++] = *add;
    } else if (add) {                                            // "&" is a word of its own
      if (palavras && k + 1 < cap) out[k++] = ' ';
      palavras++;
      for (; *add && k + 1 < cap; add++) out[k++] = *add;
      dentro = 0;
    } else dentro = 0;
  }
  out[k] = 0;
  return palavras;
}
int fontetitulo_normalizar(const char *in, char *out, size_t cap) { return normalizar(in, out, cap, 0); }

// Words a release name puts after the title. Anything with a digit passes on its own.
static int tecnica(const char *w, size_t n) {
  static const char *const T[] = {
    "hdr","hdrip","sdr","uhd","fhd","hd","sd","dv","dovi","hlg","imax","remux","bluray","blu","ray",
    "bdrip","brrip","bdremux","web","webdl","webrip","dl","rip","dvdrip","dvd","hdtv","tvrip","hevc","avc",
    "xvid","divx","mkv","mp4","avi","m2ts","iso","proper","repack","rerip","extended","unrated","uncut",
    "directors","director","cut","dc","remastered","restored","theatrical","special","edition","criterion",
    "complete","completa","completo","season","seasons","stagione","stagioni","temporada","temporadas",
    "saison","staffel","serie","series","ep","episode","episodio","episodes","dual","audio","sub","subs",
    "subbed","dubbed","dub","multisub","ac3","dts","ddp","dd","aac","atmos","truehd","eac3","opus","flac",
    "internal","limited","ita","eng","en","it","multi","italian","english","french","spanish","german",
    "latino","castellano","vostfr","vost","vo","fre","ger","spa","jpn","kor","chi","rus","hin","hindi",
    "japanese","korean","chinese","russian","portuguese","por","pt","br","nf","amzn","dsnp","hmax","atvp",
    "hulu","pcok","itaeng","engita","cam","hdcam","ts","hdts","telesync","tc","telecine","scr","screener",
    "sample","mux","x","h","www",
    // Casa (2026-12-18): review, country tags of remakes and release words seen right after the title.
    "us","uk","au","nz","ca","hybrid","open","matte","hr","final","ultimate","collection","fs","ws", NULL
  };
  for (size_t i = 0; i < n; i++) if (isdigit((unsigned char)w[i])) return 1;
  for (int i = 0; T[i]; i++) if (strlen(T[i]) == n && !strncmp(T[i], w, n)) return 1;
  return 0;
}

// Next word of a normalized string: *p moves past it. Returns its length (0 at the end).
static size_t palavra(const char **p, const char **ini) {
  const char *s = *p;
  while (*s == ' ') s++;
  *ini = s;
  while (*s && *s != ' ') s++;
  *p = s;
  return (size_t)(s - *ini);
}

// The name with what precedes the title taken off: [group] / (site) / {tag} blocks, a leading
// "www.site.tld" and the separators after it. Kept in `out`.
static void semPrefixo(const char *nome, char *out, size_t cap) {
  const char *p = nome;
  for (;;) {
    while (*p == ' ' || *p == '-' || *p == '_' || *p == '.' || *p == '|') p++;
    if (*p == '[' || *p == '(' || *p == '{') {
      char fecha = *p == '[' ? ']' : *p == '(' ? ')' : '}';
      const char *f = strchr(p, fecha);
      if (!f) break;
      // Casa (2026-12-18): review, a block of digits only is part of the title: "(500) Days of Summer".
      { const char *q = p + 1; while (q < f && isdigit((unsigned char)*q)) q++;
        if (q == f && f > p + 1) break; }
      p = f + 1; continue;
    }
    if (!strncasecmp(p, "www.", 4)) {
      while (*p && *p != ' ' && *p != '-' && *p != '_') p++;
      continue;
    }
    // Emoji or other non-ASCII markers before the name (Comet's "📄").
    if ((unsigned char)*p >= 0xF0) { p++; while (((unsigned char)*p & 0xC0) == 0x80) p++; continue; }
    break;
  }
  snprintf(out, cap, "%s", p);
}

// tt + 7..9 digits in the raw name; copies it to `id`. 0 when there is none.
static int idImdb(const char *s, char *id, size_t cap) {
  for (const char *p = s; *p; p++) {
    if ((p[0] == 't' || p[0] == 'T') && (p[1] == 't' || p[1] == 'T') && (p == s || !isalnum((unsigned char)p[-1]))) {
      size_t d = 0;
      while (isdigit((unsigned char)p[2 + d])) d++;
      if (d >= 7 && d <= 9 && !isalnum((unsigned char)p[2 + d])) {
        snprintf(id, cap, "tt%.*s", (int)d, p + 2);
        return 1;
      }
    }
  }
  return 0;
}

// "the" at the start is optional on both sides ("The Thing" / "Thing.2011").
static const char *semArtigo(const char *s) { return !strncmp(s, "the ", 4) ? s + 4 : s; }

// Length of title `t` at the start of `a` (word boundary), 0 if it is not there.
static size_t prefixo(const char *a, const char *t) {
  size_t n = strlen(t);
  return n && !strncmp(a, t, n) && (!a[n] || a[n] == ' ') ? n : 0;
}
// Does the normalized name start with one of the titles, followed by the end, a word with digits or
// a technical word? Another of the titles may follow first: Italian releases often write both,
// "Il Diplomatico (The Diplomat) S01".
static int casa(const char *nome, char tn[][400], int nt) {
  const char *a = semArtigo(nome);
  for (int volta = 0; volta < 3; volta++) {
    size_t melhor = 0;
    while (*a == ' ') a++;
    for (int i = 0; i < nt; i++) {
      size_t k = tn[i][0] ? prefixo(a, semArtigo(tn[i])) : 0;
      if (!k && tn[i][0]) k = prefixo(a, tn[i]);
      if (k > melhor) melhor = k;
    }
    if (!melhor) break;
    a += melhor;
    const char *p = a, *w;
    size_t len = palavra(&p, &w);
    if (!len || tecnica(w, len)) return 1;
    a = semArtigo(w);                                            // maybe the other title follows
  }
  return 0;
}

int fontetitulo_confere(const char *nome, const char *const *titulos, int nt, const char *imdb) {
  char limpo[640], nn[640], id[16], base[16];
  int util = 0;
  if (!nome || !*nome) return -1;
  if (imdb && !strncasecmp(imdb, "tt", 2) && idImdb(nome, id, sizeof id)) {
    size_t k = strcspn(imdb, ":");
    snprintf(base, sizeof base, "%.*s", (int)(k < sizeof base ? k : sizeof base - 1), imdb);
    return !strcasecmp(id, base);
  }
  semPrefixo(nome, limpo, sizeof limpo);
  if (!fontetitulo_normalizar(limpo, nn, sizeof nn)) return -1;
  // A name made only of digits and technical words ("E01.mkv", "1080p WEB-DL") has no title in it.
  { const char *p = nn, *w; size_t len; int temTitulo = 0;
    while ((len = palavra(&p, &w)) > 0) if (!tecnica(w, len)) { temTitulo = 1; break; }
    if (!temTitulo) return -1; }
  // Each title twice when it has an apostrophe: joined ("greys") and split ("d amelie"), the two
  // ways release names write it.
  { char tn[FT_TITULOS_MAX * 2][400];
    int k = 0;
    for (int i = 0; i < nt && i < FT_TITULOS_MAX; i++) {
      if (!titulos[i] || !normalizar(titulos[i], tn[k], sizeof tn[k], 0)) continue;
      k++;
      if (normalizar(titulos[i], tn[k], sizeof tn[k], 1) && strcmp(tn[k], tn[k - 1])) k++;
    }
    util = k > 0;
    if (util && casa(nn, tn, k)) return 1; }
  return util ? 0 : -1;
}
