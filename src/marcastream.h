#ifndef NV_MARCASTREAM_H
#define NV_MARCASTREAM_H
#include <ctype.h>
#include <string.h>
// STREAMING SERVICE BRANDING on the collections (owner's request, 13/10): the large
// wordmark in place of the title, and the highlight gradient in the brand colour.
// This part is pure (table + name matching); the TMDB logo lives in marcastream_logo.c.
typedef struct {
  const char *chave;   // how the service appears in the folder title
  long rede;           // network id on TMDB (/network/{id}/images); 0 = no logo
  float r, g, b;       // gradient colour, already dark: white text goes above 4.5:1
} MarcaStream;

// URL of the wordmark ("" while TMDB has not answered, or without key/network).
// Triggers the lookup on the first call; from the drawing thread.
const char *marca_stream_logo(const MarcaStream *m);

// Colours: the brand colour times ~0.55 (WCAG: white on it >= 4.5:1).
// Matches the service name in the title (whole word, case-insensitive), or NULL.
// "HBO Max" and "Max" fall on the same entry. Everything here is inline: the pure
// collection tests do not need to link anything new.
static const MarcaStream MARCAS[] = {
  { "netflix",      213,  .52f, .035f, .065f },
  { "prime video",  1024, .025f, .32f, .58f },
  { "amazon",       1024, .025f, .32f, .58f },
  { "disney",       2739, .10f, .13f, .46f },
  { "hbo",          49,   .27f, .12f, .44f },
  { "max",          3186, .27f, .12f, .44f },
  { "apple tv",     2552, .16f, .17f, .20f },
  { "hulu",         453,  .03f, .28f, .17f },
  { "paramount",    4330, .0f, .20f, .60f },
  { "peacock",      3353, .10f, .10f, .13f },
  { "crunchyroll",  1112, .62f, .27f, .02f },
  { "globoplay",    0,    .55f, .08f, .10f },
};

static inline const MarcaStream *marca_stream(const char *titulo) {
  size_t i;
  if (!titulo) return NULL;
  for (i = 0; i < sizeof MARCAS / sizeof *MARCAS; i++) {
    const char *t = titulo;
    size_t n = strlen(MARCAS[i].chave);
    for (; *t; t++) {
      size_t j = 0;
      while (j < n && t[j] && tolower((unsigned char)t[j]) == MARCAS[i].chave[j]) j++;
      if (j == n && !isalnum((unsigned char)t[n]) && (t == titulo || !isalnum((unsigned char)t[-1])))
        return &MARCAS[i];
    }
  }
  return NULL;
}
#endif
