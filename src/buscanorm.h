// Normalisation of the SEARCH text, with no screen dependency.
//
// It lives outside busca.c so it can be tested on its own (tests/buscanorm.sh) and because
// it decides what LOCAL search treats as equal, not what goes to the addons (those receive
// the term as the person typed it; see refiltrar).
#ifndef NV_BUSCANORM_H
#define NV_BUSCANORM_H
#include <stddef.h>

// Copies `s` into `destino` without case and without accents, as UTF-8:
//   - ASCII: lowercase;
//   - Latin with accents (Latin-1, Latin Extended-A and the Romanian commas
//     ș/ț): the base letter, ASCII;
//   - Cyrillic (Russian, Ukrainian, Belarusian, Bulgarian, Serbian): lowercase, with
//     "ё" folded into "е";
//   - any other script passes through as it came (it used to become a space, and a term
//     in Cyrillic or Greek became a run of spaces that matched any title).
// An invalid byte becomes a space. Always ends in NUL, without cutting a UTF-8 sequence in half.
void busca_normalizar(const char *s, char *destino, size_t tam);

// Quantos caracteres (pontos de codigo) tem `s`.
int busca_codepoints(const char *s);

// Removes the last CHARACTER of `s` (not the last byte): the "delete" key must not leave
// half a UTF-8 sequence in the field. Returns the new size in bytes.
size_t busca_apagar_ultimo(char *s, size_t n);

// Casa (2026-12-14): how well a title answers what was typed, both already normalised.
// 5 = the same text (also behind a leading article), 4 = the title starts with it and the
// word ends there ("dune" in "dune: part two"), 3 = the title starts with it, 2 = a later
// word starts with it, 1 = it is somewhere inside, 0 = not in the title (the addon matched
// on something else). Search uses it to pick the best result and to order the unified grid.
int busca_pontuar(const char *titulo, const char *alvo);

// Casa (2026-12-14): the year of a "2021 · 2h 35m" / "2023-2025" meta line: the first run of exactly four digits
// between 1880 and 2100. 0 = no year there.
int busca_ano(const char *meta);

// Casa (2026-12-14): is this the SAME work published twice (two addons, two ids)? Used only by the unified grid of
// Search, and it is deliberately cautious: a false "yes" hides a real title, a false "no" only repeats a poster.
//   - film and series are never the same ("series" and "anime" count as one kind; an unknown kind only matches by id);
//   - the same id, or the same TMDB number, is the same work;
//   - two different IMDb ids ("tt...") or two different TMDB numbers are two works, whatever the title says;
//   - otherwise the same normalised title AND the same known year. A missing year never merges (Dune 1984 / 2021).
// `titulo*` already normalised (busca_normalizar). NULL strings count as empty.
int busca_mesma_obra(const char *idA, const char *tipoA, long tmdbA, const char *tituloA, int anoA,
                     const char *idB, const char *tipoB, long tmdbB, const char *tituloB, int anoB);

#endif
