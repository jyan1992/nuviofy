// SEARCH NORMALIZATION (#176): the search only understood a-z and Latin-1. A term in
// Cyrillic or with ș/ț/ă turned into spaces (which matched any title) and the
// "apagar" cut UTF-8 in the middle of a byte.
//
//   bash tests/buscanorm.sh
#include "../src/buscanorm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void igual(const char *entrada, const char *esperado) {
  char d[128];
  busca_normalizar(entrada, d, sizeof d);
  if (strcmp(d, esperado)) {
    printf("FALHOU: \"%s\" -> \"%s\" (esperado \"%s\")\n", entrada, d, esperado);
    assert(0);
  }
}

int main(void) {
  // Latino: o de sempre.
  igual("The Invite", "the invite");
  igual("Funda\xc3\xa7\xc3\xa3o", "fundacao");
  igual("A\xc3\xa7\xc3\xa3o \xc3\x89 Caf\xc3\xa9", "acao e cafe");
  puts("ok  latino de sempre (Latin-1) continua dobrando");

  // Romanian: with comma (ș ț), with cedilla (ş ţ) and ă â î.
  igual("\xc8\x98tefan \xc8\x9a\xc4\x83r\xc4\x83", "stefan tara");       /* Ștefan Țără */
  igual("\xc5\x9f\xc5\xa3 \xc3\xa2\xc3\xae \xc4\x82", "st ai a");        /* ş ţ â î Ă */
  igual("Pl\xc4\x83" "ce\xc8\x9b" "i", "placeti");
  puts("ok  romeno (ă â î ș ț, virgula e cedilha) dobra para ASCII");

  // Cirilico: minusculo, sem virar espaco; ё -> е.
  igual("\xd0\x94\xd1\x80\xd1\x83\xd0\xb7\xd1\x8c\xd1\x8f",              /* Друзья */
        "\xd0\xb4\xd1\x80\xd1\x83\xd0\xb7\xd1\x8c\xd1\x8f");
  igual("\xd0\x81\xd0\xbb\xd0\xba\xd0\xb0", "\xd0\xb5\xd0\xbb\xd0\xba\xd0\xb0");   /* Ёлка -> елка */
  igual("\xd2\x90\xd0\xb0\xd0\xbd\xd0\xb3", "\xd2\x91\xd0\xb0\xd0\xbd\xd0\xb3");   /* Ґанг -> ґанг */
  igual("\xd0\x86\xd0\xb3\xd0\xbe\xd1\x80", "\xd1\x96\xd0\xb3\xd0\xbe\xd1\x80");   /* Ігор */
  { char d[64];
    busca_normalizar("\xd0\x94\xd1\x80\xd1\x83\xd0\xb7\xd1\x8c\xd1\x8f", d, sizeof d);
    assert(strchr(d, ' ') == NULL);   /* antes: 12 espacos */ }
  puts("ok  cirilico: minusculo, ё=е, nunca vira espaco");

  // Outras escritas passam como vieram; byte invalido vira espaco.
  igual("\xe6\x97\xa5\xe6\x9c\xac", "\xe6\x97\xa5\xe6\x9c\xac");
  igual("a\xff" "b", "a b");
  igual("", "");
  puts("ok  outras escritas passam; byte invalido vira espaco");

  // Does not cut in the middle of a sequence when the destination is short.
  { char d[4];
    busca_normalizar("\xd0\x90\xd0\x91\xd0\x92", d, sizeof d);   /* 3 letras, 6 bytes */
    assert(strlen(d) == 2 && !strcmp(d, "\xd0\xb0"));            /* cabe 1 (2 bytes) */ }
  puts("ok  destino curto: para na fronteira de caractere");

  assert(busca_codepoints("abc") == 3);
  assert(busca_codepoints("\xd0\xb0\xd0\xb1") == 2);
  assert(busca_codepoints("") == 0);
  { char s[16] = "ab\xc8\x99";
    size_t n = busca_apagar_ultimo(s, strlen(s));
    assert(n == 2 && !strcmp(s, "ab"));
    n = busca_apagar_ultimo(s, n);
    assert(n == 1 && !strcmp(s, "a"));
    n = busca_apagar_ultimo(s, n); n = busca_apagar_ultimo(s, n);
    assert(n == 0 && s[0] == 0); }
  puts("ok  contagem por caractere e apagar tira um caractere inteiro");
  // Casa (2026-12-14): the score that picks the best result.
  assert(busca_pontuar("dune", "dune") == 5);
  assert(busca_pontuar("the diplomat", "diplomat") == 5);
  assert(busca_pontuar("il padrino", "padrino ") == 5);
  assert(busca_pontuar("dune: part two", "dune") == 4);
  assert(busca_pontuar("dunkirk", "dun") == 3);
  assert(busca_pontuar("children of dune", "dune") == 2);
  assert(busca_pontuar("children of dune", "dun") == 2);
  assert(busca_pontuar("undune", "dune") == 1);
  assert(busca_pontuar("arrival", "dune") == 0);
  assert(busca_pontuar("dune", "") == 0 && busca_pontuar(NULL, "x") == 0);
  assert(busca_pontuar("a", "a") == 5 && busca_pontuar("the", "the") == 5);
  puts("ok  pontuacao: igual, comeco, palavra, dentro, fora");
  // Casa (2026-12-14): the same work published by two addons, for the unified grid.
  assert(busca_ano("2021 \xc2\xb7 2h 35m") == 2021 && busca_ano("2023-2025") == 2023);
  assert(busca_ano("") == 0 && busca_ano(NULL) == 0 && busca_ano("12345") == 0 && busca_ano("S1 E2 1984") == 1984);
  assert(busca_ano("0007") == 0 && busca_ano("3 temporadas") == 0);
  #define MO(ia, ta, ma, na, aa, ib, tb, mb, nb, ab) busca_mesma_obra(ia, ta, ma, na, aa, ib, tb, mb, nb, ab)
  assert( MO("tt1160419", "movie", 0, "dune", 2021, "tt1160419", "movie", 0, "dune", 2021));     /* same id */
  assert( MO("tt1160419", "movie", 0, "dune", 2021, "tmdb:438631", "movie", 0, "dune", 2021));   /* two addons */
  assert( MO("tmdb:438631", "movie", 0, "dune", 2021, "tt1160419", "movie", 0, "dune", 2021));   /* either order */
  assert(!MO("tt1160419", "movie", 0, "dune", 2021, "tt0087182", "movie", 0, "dune", 1984));     /* 2021 and 1984 */
  assert(!MO("tmdb:438631", "movie", 0, "dune", 2021, "tmdb:841", "movie", 0, "dune", 1984));
  assert(!MO("tt1160419", "movie", 0, "dune", 2021, "tmdb:1", "series", 0, "dune", 2021));       /* film and series */
  assert(!MO("tt1", "movie", 0, "dune", 2021, "tt2", "movie", 0, "dune", 2021));                 /* two IMDb ids */
  assert(!MO("tt1160419", "movie", 0, "dune", 2021, "tmdb:438631", "movie", 0, "dune", 0));      /* year unknown */
  assert(!MO("tmdb:1", "movie", 0, "dune", 0, "tmdb:2", "movie", 0, "dune", 0));
  assert(!MO("tt1160419", "movie", 0, "dune", 2021, "tmdb:693134", "movie", 0, "dune: part two", 2021));
  assert( MO("tt1", "movie", 438631, "dune", 2021, "tmdb:438631", "movie", 438631, "duna", 0));  /* same TMDB number */
  assert(!MO("tt1", "movie", 438631, "dune", 2021, "x:1", "movie", 841, "dune", 2021));          /* TMDB differs */
  assert( MO("kitsu:1", "anime", 0, "naruto", 2002, "tt0409591", "series", 0, "naruto", 2002));  /* anime = series */
  assert( MO("cs:channel:a", "channel", 0, "rai 1", 0, "cs:channel:a", "channel", 0, "rai 1", 0));
  assert(!MO("cs:channel:a", "channel", 0, "rai 1", 2020, "cs:channel:b", "channel", 0, "rai 1", 2020));
  assert(!MO("", "movie", 0, "", 2021, "", "movie", 0, "", 2021) && !MO(NULL, NULL, 0, NULL, 0, NULL, NULL, 0, NULL, 0));
  puts("ok  mesma obra: junta so com certeza (id, TMDB, ou titulo + ano + tipo)");
  puts("buscanorm: tudo ok");
  return 0;
}
