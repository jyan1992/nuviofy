// Casa (2026-12-18): exact-word title check of a release name, the rule Debrid Stream uses before
// it lets a source play by itself. "Alien Romulus 2024" is another film when the title is "Alien":
// after the title only a word with digits (year, S01E02, 1080p), a known technical word (hdr,
// bluray, x265, ita, multi, mkv...) or the end of the name may follow.
#ifndef NV_FONTETITULO_H
#define NV_FONTETITULO_H
#include <stddef.h>

#define FT_TITULOS_MAX 8

// Lowercase words separated by one space: accents folded, apostrophes joined ("Grey's" ->
// "greys"), "&" read as "and", every other sign a separator. Returns the number of words.
int fontetitulo_normalizar(const char *in, char *out, size_t cap);
// 1 = the name is this title, 0 = it is another title, -1 = cannot tell (no usable name, no usable
// title, or a name that carries no title at all, such as "E01.mkv"). An IMDb id (tt1234567) in the
// name decides by itself when `imdb` is given.
int fontetitulo_confere(const char *nome, const char *const *titulos, int nt, const char *imdb);

#endif
