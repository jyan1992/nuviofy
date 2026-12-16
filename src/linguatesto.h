// Casa (2026-12-14): is this plot written in a language the person did not ask for?
//
// Add-ons and catalogs fill a missing translation with the ORIGINAL text, so an Italian app showed a Japanese plot in the
// highlight ("What Is Love?"). Here a plot is refused when it is neither in the metadata language nor in English; whoever
// calls treats it as missing, and the gap is filled by TMDB (the language first, then English).
//
// Two tests, both conservative (when in doubt the text stays):
//   1. the script: letters of a script that the language does not use;
//   2. for the big Latin-script languages, very common words, only when the wanted language is in the table too.
// Header only: many tests link a hand-written list of sources.
#ifndef NV_LINGUATESTO_H
#define NV_LINGUATESTO_H
#include <ctype.h>
#include <stdio.h>
#include <string.h>

enum { LT_LAT, LT_HAN, LT_KANA, LT_HANGUL, LT_CIR, LT_ARABE, LT_HEBR, LT_GREGO, LT_THAI, LT_INDI, LT_OUTRO, LT_N };

static inline int lt_classe(unsigned c) {
  if (c < 0x80) return isalpha((int)c) ? LT_LAT : -1;
  if (c == 0xD7 || c == 0xF7 || c < 0xC0) return -1;
  if (c <= 0x24F || (c >= 0x1E00 && c <= 0x1EFF)) return LT_LAT;
  if ((c >= 0x370 && c <= 0x3FF) || (c >= 0x1F00 && c <= 0x1FFF)) return LT_GREGO;
  if (c >= 0x400 && c <= 0x52F) return LT_CIR;
  if (c >= 0x590 && c <= 0x5FF) return LT_HEBR;
  if ((c >= 0x600 && c <= 0x6FF) || (c >= 0x750 && c <= 0x77F) || (c >= 0xFB50 && c <= 0xFDFF) ||
      (c >= 0xFE70 && c <= 0xFEFE)) return LT_ARABE;
  if (c >= 0x900 && c <= 0x97F) return LT_INDI;
  if (c >= 0xE00 && c <= 0xE7F) return LT_THAI;
  if ((c >= 0x3041 && c <= 0x30FA) || (c >= 0x31F0 && c <= 0x31FF) || (c >= 0xFF66 && c <= 0xFF9D)) return LT_KANA;
  if ((c >= 0xAC00 && c <= 0xD7A3) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3131 && c <= 0x318E)) return LT_HANGUL;
  if ((c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0x20000 && c <= 0x3FFFF)) return LT_HAN;
  if (c >= 0x980 && c <= 0x10FF) return LT_OUTRO;   // Bengali, Tamil, Georgian...
  return -1;
}

static inline const char *lt_prox(const char *s, unsigned *c) {
  const unsigned char *p = (const unsigned char *)s;
  int n = *p < 0x80 ? 1 : (*p >> 5) == 6 ? 2 : (*p >> 4) == 14 ? 3 : (*p >> 3) == 30 ? 4 : 1, i;
  *c = n == 1 ? (*p < 0x80 ? *p : 0) : n == 2 ? *p & 31u : n == 3 ? *p & 15u : *p & 7u;
  for (i = 1; i < n; i++) {
    if ((p[i] & 0xC0) != 0x80) { *c = 0; return s + i; }   // cut in the middle of a letter
    *c = (*c << 6) | (p[i] & 63u);
  }
  return s + n;
}

// Scripts the language uses, as bits. 0 = language unknown to this table: nothing is refused.
static inline unsigned lt_permitidas(const char *l) {
  static const char LATINAS[] = " en it es pt fr de nl sv no nb nn da fi is pl cs sk sl hr bs hu ro lt lv et tr id ms vi ca gl eu sq ga cy af tl ";
  char p[5];
  if (!l || !l[0] || !l[1]) return 0;
  snprintf(p, sizeof p, " %c%c ", tolower((unsigned char)l[0]), tolower((unsigned char)l[1]));
  if (strstr(LATINAS, p)) return 1u << LT_LAT;
  if (strstr(" ru uk bg mk be sr kk ", p)) return 1u << LT_LAT | 1u << LT_CIR;
  if (strstr(" ja ", p)) return 1u << LT_LAT | 1u << LT_HAN | 1u << LT_KANA;
  if (strstr(" ko ", p)) return 1u << LT_LAT | 1u << LT_HAN | 1u << LT_HANGUL;
  if (strstr(" zh ", p)) return 1u << LT_LAT | 1u << LT_HAN;
  if (strstr(" ar fa ur ", p)) return 1u << LT_LAT | 1u << LT_ARABE;
  if (strstr(" he iw ", p)) return 1u << LT_LAT | 1u << LT_HEBR;
  if (strstr(" el ", p)) return 1u << LT_LAT | 1u << LT_GREGO;
  if (strstr(" th ", p)) return 1u << LT_LAT | 1u << LT_THAI;
  if (strstr(" hi mr ", p)) return 1u << LT_LAT | 1u << LT_INDI;
  return 0;
}

// Words that only one of these languages uses often (a word shared by two of them is left out on purpose).
static const struct { char l[3]; const char *p; } LT_COMUNS[] = {
  {"en", " the and of to with his her their who is for from when an by that they "},
  {"it", " il di che gli della del nel nella alla sono suo loro \xc3\xa8 dei delle degli dal dalla anche "},
  {"fr", " le les des et est dans une du aux pour avec qui sur ses leur elle au "},
  {"es", " el los las y del una su sus con para por en pero m\xc3\xa1s cuando se "},
  {"pt", " o os do da dos das em uma n\xc3\xa3o seu sua com para ao \xc3\xa9 mais quando "},
  {"de", " der die das und ist ein eine mit den dem von f\xc3\xbcr sich auf nicht im zu "},
};
#define LT_NCOMUNS ((int)(sizeof LT_COMUNS / sizeof LT_COMUNS[0]))

// 1 = the text is in a language nobody asked for (`lingua` such as "it-IT"; English is always accepted).
static inline int lt_estrangeiro(const char *txt, const char *lingua) {
  unsigned ok = lt_permitidas(lingua), c;
  int n[LT_N] = {0}, total = 0, fora = 0, i, quero = -1;
  const char *p;
  if (!txt || !txt[0] || !ok) return 0;
  for (p = txt; *p;) {
    int k;
    p = lt_prox(p, &c);
    if ((k = lt_classe(c)) < 0) continue;
    n[k]++; total++;
    if (!(ok >> k & 1u)) fora++;
  }
  if (!total) return 0;
  // An ideogram says much more than a letter: a third of the text is enough, and a name between brackets is not.
  if (fora * 3 >= total) return 1;
  // Chinese text with some kana is already out above (kana is not allowed in zh); ideograms only, with the app in
  // Japanese or Korean, are Chinese.
  if (n[LT_HAN] * 3 >= total && ((ok >> LT_KANA & 1u && !n[LT_KANA]) || (ok >> LT_HANGUL & 1u && !n[LT_HANGUL])))
    return n[LT_HAN] > 20;
  if (ok != 1u << LT_LAT) return 0;
  for (i = 0; i < LT_NCOMUNS; i++) if (!strncmp(lingua, LT_COMUNS[i].l, 2)) quero = i;
  if (quero < 0) return 0;
  { int pts[6] = {0}, melhor = 0, meu;
    char pal[24]; size_t k = 1;
    pal[0] = ' ';
    for (p = txt;; p++) {
      unsigned char ch = (unsigned char)*p;
      if (ch >= 0x80 || isalpha(ch)) {
        if (k + 2 < sizeof pal) pal[k] = (char)(ch < 0x80 ? tolower(ch) : ch);
        k++;
        continue;
      }
      if (k > 1 && k + 1 < sizeof pal) {
        pal[k] = ' '; pal[k + 1] = 0;
        for (i = 0; i < LT_NCOMUNS; i++) if (strstr(LT_COMUNS[i].p, pal)) pts[i]++;
      }
      k = 1;
      if (!ch) break;
    }
    for (i = 1; i < LT_NCOMUNS; i++) if (pts[i] > pts[melhor]) melhor = i;
    meu = pts[quero] > pts[0] ? pts[quero] : pts[0];
    return melhor != quero && melhor != 0 && pts[melhor] >= 5 && pts[melhor] >= 3 * (meu + 1); }
}
#endif
