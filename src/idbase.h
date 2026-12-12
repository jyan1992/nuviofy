// Identity of a title: where the "base" id ends and the episode begins.
//
// WHY THIS EXISTS. The whole app assumed "tt1234567" (IMDb) and cut at the FIRST ':' to separate the id from ":season:episode". That holds for IMDb and only for it: an anime title from a catalog add-on arrives as "kitsu:123", "mal:456", "anilist:789" or "xperience:abc", and cutting at the first ':' reduced them to "kitsu"/"mal"/"anilist": the same progress key, source preference and art for ALL the animes of the same add-on (the leak that #37 had already found in the channels, "cs:channel:<hash>").
//
// THE RULE, one and named: an IMDb id ("tt...") is cut at the first ':'; every other id is "<prefix>:<id>" and is cut at the SECOND ':' ("tmdb:t1399", "kitsu:41370"). Same rule that arteesc_chave (arteescolha.c) already used alone.
//
// LIMIT, stated: an id with more than two segments that is NOT an episode ("cs:channel:hash") would be cut to "cs:channel". Channels do not pass through here (ehCanal), and no known catalog add-on uses a title id like that.
//
// Static functions only in the header: whoever needs the rule does not need to link one more module (some tests compile pieces of the app without the rest).
#ifndef NV_IDBASE_H
#define NV_IDBASE_H
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// 1 when the id is an IMDb one.
static inline int idbase_e_imdb(const char *id) {
  return id && id[0] == 't' && id[1] == 't';
}

// Size of the BASE id (without ":season:episode"). 0 for a null id.
static inline size_t idbase_len(const char *id) {
  size_t n;
  if (!id) return 0;
  n = strcspn(id, ":");
  if (!idbase_e_imdb(id) && id[n] == ':') n += 1 + strcspn(id + n + 1, ":");
  return n;
}

// O id base copiado para `dst`.
static inline void idbase_copiar(const char *id, char *dst, size_t tam) {
  size_t n = idbase_len(id);
  if (!tam) return;
  if (n >= tam) n = tam - 1;
  if (n) memcpy(dst, id, n);
  dst[n] = 0;
}

// The episode the id carries, if it carries one. `*t`/`*e` stay 0 without an episode.
//   "tt1:2:5"       -> t=2 e=5
//   "kitsu:41370:5" -> t=-1 e=5  (absent season; explicit season 0 is Specials)
//   "kitsu:1:2:5"   -> t=2 e=5
static inline void idbase_episodio(const char *id, int *t, int *e) {
  const char *p;
  int a = -1, b = -1, n;
  if (t) *t = 0;
  if (e) *e = 0;
  if (!id) return;
  p = id + idbase_len(id);
  if (*p != ':') return;
  n = sscanf(p + 1, "%d:%d", &a, &b);
  if (n == 2) { if (t) *t = a; if (e) *e = b; }
  else if (n == 1) {
    if (idbase_e_imdb(id)) { if (t) *t = a; }     // as it always was for IMDb
    else { if (t) *t = -1; if (e) *e = a; }
  }
}

// O id ja carrega episodio?
static inline int idbase_tem_episodio(const char *id) {
  return id && id[idbase_len(id)] == ':';
}

#endif
