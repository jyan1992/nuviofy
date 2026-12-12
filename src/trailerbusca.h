#ifndef TRAILERBUSCA_H
#define TRAILERBUSCA_H
#include <stddef.h>
#include <string.h>

// TRAILER IN THE CHOSEN LANGUAGE DIRECTLY FROM YOUTUBE (Casa, 01/12/2026).
//
// TMDB often only lists the trailer in English (The Diplomat: one video, "Official
// Trailer"; From: none in Italian), but the platform's Italian channel publishes the dubbed
// one ("The Diplomat | Trailer ufficiale | Netflix Italia", "FROM 4 | Trailer Ufficiale ITA |
// Paramount+"). This search uses the same internal YouTube API (youtubei) as trailerytb.c,
// with no key.
//
// Only "it" for now: the language markers ("ufficiale", "italiano", "ITA", a "... Italia"
// channel) are per language. Another language returns 0 with no network.
//
// `nome` is the localised TMDB title, `original` the original one (can be "").
// Accepts only a video whose title contains one of the two as whole words, has a language
// marker and lasts up to 5 minutes; discards clip, recensione, reaction and the like.
// Blocking (network): call it from the extras thread. Result kept in memory per title,
// negative included, so the search is not repeated.
// `ano` is the release year of a movie (0 = unknown): a title with another year is skipped.
// Returns 1 with `yt` (11 chars) and `titulo` (for the row) filled in.
int trailerbusca_yt(const char *nome, const char *original, const char *iso,
                    int serie, int ano, char *yt, size_t capYt, char *titulo, size_t capTit);

// Casa (2026-12-11): the owner wants dubbed trailers first. Italian channels
// often upload the original audio with burnt-in subtitles, so the title words
// are the only hint: 1 = says dubbed, -1 = says subtitled, 0 = says nothing.
// Header-only so the test harnesses that build extras.c alone still link.
// `nt` is normalised: lowercase ASCII, words between single spaces, a space at
// both ends.
static inline int trailerbusca_marca_norm(const char *nt) {
  static const char *const DUB[] = { " doppiato ", " doppiata ", " doppiaggio ",
    " dublado ", " dublada ", " doblado ", " doblada ", " castellano ", " vf ",
    " synchronisiert ", NULL };
  static const char *const SUB[] = { " sub ", " subs ", " sottotitolato ",
    " sottotitolata ", " sottotitoli ", " legendado ", " legendada ",
    " subtitulado ", " subtitulada ", " vostfr ", " vost ", " omu ",
    " versione originale ", NULL };
  int i;
  for (i = 0; SUB[i]; i++) if (strstr(nt, SUB[i])) return -1;
  for (i = 0; DUB[i]; i++) if (strstr(nt, DUB[i])) return 1;
  return 0;
}

// The same for a raw title (TMDB or YouTube).
static inline int trailerbusca_marca(const char *titulo) {
  char nt[200];
  size_t n = 0;
  int esp = 1;
  if (!titulo || !titulo[0]) return 0;
  nt[n++] = ' ';
  for (; *titulo && n + 2 < sizeof nt; titulo++) {
    unsigned char c = (unsigned char)*titulo;
    // Typographic dashes and quotes (U+2010..U+201F) separate words, as in trailerbusca.c.
    if (c == 0xE2 && (unsigned char)titulo[1] == 0x80 && (unsigned char)titulo[2] >= 0x90 &&
        (unsigned char)titulo[2] <= 0x9F) {
      if (!esp) { nt[n++] = ' '; esp = 1; }
      titulo += 2;
      continue;
    }
    int an = c >= 0x80 || (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z');
    if (an) { nt[n++] = (char)(c < 0x80 && c >= 'A' && c <= 'Z' ? c | 32 : c); esp = 0; }
    else if (!esp) { nt[n++] = ' '; esp = 1; }
  }
  if (!esp) nt[n++] = ' ';
  nt[n] = 0;
  return trailerbusca_marca_norm(nt);
}

#endif
