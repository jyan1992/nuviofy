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

#endif
