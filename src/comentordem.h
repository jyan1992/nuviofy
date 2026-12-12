// Order of the Trakt comments: those written in the interface language come first.
//
// The text of a comment is from a PERSON and is not translated; what can be done is not to bury
// the ones the person can read. Trakt marks each comment with `language` (ISO 639-1, "en", "pt"),
// and the /comments/likes route has no language filter, so the list arrives all mixed up and the
// ordering lives here, over the eight that have already been requested. NO extra request.
//
// STABLE: within each group the Trakt likes order stays. Without `language` (old comment) it
// counts as "don't know" and stays in the group of the interface language: better than demoting
// what may be readable.
#ifndef NV_COMENTORDEM_H
#define NV_COMENTORDEM_H

#include <string.h>

typedef struct {
  char u[40]; char *t; int c, nota; char l[4];
  char data[40]; int spoiler, respostas;
} ComentAchado;

// 1 = `lingua` (from Trakt, may be "" or "pt-br") and the interface language `iso`.
static inline int coment_mesmo_idioma(const char *lingua, const char *iso) {
  if (!lingua || !lingua[0]) return 1;
  return iso && lingua[0] == iso[0] && lingua[1] == iso[1];
}

// Reorders `v[0..n)` in place: interface language first, then the rest. Returns how many stayed
// in the first group.
static inline int coment_ordenar(ComentAchado *v, int n, const char *iso) {
  ComentAchado tmp[16];
  int i, k = 0, m = 0;
  if (n < 2 || n > 16) {
    for (i = 0, k = 0; i < n; i++) k += coment_mesmo_idioma(v[i].l, iso);
    return k;
  }
  for (i = 0; i < n; i++)
    if (coment_mesmo_idioma(v[i].l, iso)) tmp[m++] = v[i];
  k = m;
  for (i = 0; i < n; i++)
    if (!coment_mesmo_idioma(v[i].l, iso)) tmp[m++] = v[i];
  memcpy(v, tmp, sizeof(ComentAchado) * (size_t)n);
  return k;
}

#endif
