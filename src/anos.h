// THE YEAR OF A TITLE, read from the catalog's meta line ("2022 · 3 temporadas").
//
// This header holds only one inline function: the collection page (vertudo.c) and the
// "Linha do tempo" row on the home (home.c) sort by the same number, and a rule
// repeated in two files diverges on the first "1999-2004" that shows up.
// 0 = no year. Four loose digits between 1880 and 2099; the first one wins
// ("2008-2013" is 2008, the premiere).
#ifndef NV_ANOS_H
#define NV_ANOS_H
#include <stdlib.h>

static inline int nv_ano_meta(const char *p) {
  for (; p && p[0]; p++)
    if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9' &&
        p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9' &&
        !(p[4] >= '0' && p[4] <= '9')) {
      int a = atoi(p);
      if (a > 1880 && a < 2100) return a;
      p += 3;
    }
  return 0;
}
#endif
