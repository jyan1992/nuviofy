#include "idioma.h"
#include "idiomacod.h"
#include "ajustes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- table
//
// SORTED BY KEY, and the order is checked at run time on first use (see conferirOrdem). An unsorted table
// would make the binary search fail SILENTLY: some texts would translate, others would not, and the pattern
// would look random. No test catches this better than the search itself.
typedef struct { const char *pt, *en; } Par;

static const Par TAB[] = {
#include "idioma_tab.h"
};
#define TAB_N ((int)(sizeof TAB / sizeof *TAB))

// OTHER LANGUAGES live in PARALLEL tables, one per language, with one entry per line of idioma_tab.h and in
// the SAME order. The binary search runs ONCE, on the Portuguese key, and returns the index; the index serves any
// language. For that reason the cost per drawn line is the same as before there were 5 languages, and the cache
// below does not need to know which language is on (switching language does not invalidate it). In the idioma_XX.h
// files each line is T("pt key", "translation"): the macro throws the key away. It only exists so the reviewer can
// read the whole line, and so that tools/idiomas.py can check that the alignment did not slip.
#define T(chave, traducao) traducao
static const char *const TAB_RO[] = {
#include "idioma_ro.h"
};
static const char *const TAB_UK[] = {
#include "idioma_uk.h"
};
static const char *const TAB_RU[] = {
#include "idioma_ru.h"
};
static const char *const TAB_FR[] = {
#include "idioma_fr.h"
};
static const char *const TAB_DE[] = {
#include "idioma_de.h"
};
static const char *const TAB_ES[] = {
#include "idioma_es.h"
};
static const char *const TAB_IT[] = {
#include "idioma_it.h"
};
static const char *const TAB_NL[] = {
#include "idioma_nl.h"
};
static const char *const TAB_PL[] = {
#include "idioma_pl.h"
};
static const char *const TAB_TR[] = {
#include "idioma_tr.h"
};
static const char *const TAB_PTPT[] = {
#include "idioma_ptpt.h"
};
static const char *const TAB_SV[] = {
#include "idioma_sv.h"
};
static const char *const TAB_DA[] = {
#include "idioma_da.h"
};
static const char *const TAB_NO[] = {
#include "idioma_no.h"
};
static const char *const TAB_CS[] = {
#include "idioma_cs.h"
};
static const char *const TAB_SK[] = {
#include "idioma_sk.h"
};
static const char *const TAB_SL[] = {
#include "idioma_sl.h"
};
static const char *const TAB_HU[] = {
#include "idioma_hu.h"
};
static const char *const TAB_LT[] = {
#include "idioma_lt.h"
};
static const char *const TAB_BS[] = {
#include "idioma_bs.h"
};
static const char *const TAB_SR[] = {
#include "idioma_sr.h"
};
static const char *const TAB_BG[] = {
#include "idioma_bg.h"
};
static const char *const TAB_EL[] = {
#include "idioma_el.h"
};
static const char *const TAB_ID[] = {
#include "idioma_id.h"
};
static const char *const TAB_VI[] = {
#include "idioma_vi.h"
};
static const char *const TAB_JA[] = {
#include "idioma_ja.h"
};
static const char *const TAB_ZHCN[] = {
#include "idioma_zhcn.h"
};
static const char *const TAB_ZHTW[] = {
#include "idioma_zhtw.h"
};
static const char *const TAB_AR[] = {
#include "idioma_ar.h"
};
#undef T
// A table with the wrong number of lines would misalign ALL the translations after it: a compile failure, not a
// silent failure on screen.
_Static_assert(sizeof TAB_RO / sizeof *TAB_RO == sizeof TAB / sizeof *TAB,
               "idioma_ro.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_UK / sizeof *TAB_UK == sizeof TAB / sizeof *TAB,
               "idioma_uk.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_RU / sizeof *TAB_RU == sizeof TAB / sizeof *TAB,
               "idioma_ru.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_FR / sizeof *TAB_FR == sizeof TAB / sizeof *TAB,
               "idioma_fr.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_DE / sizeof *TAB_DE == sizeof TAB / sizeof *TAB,
               "idioma_de.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_ES / sizeof *TAB_ES == sizeof TAB / sizeof *TAB,
               "idioma_es.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_IT / sizeof *TAB_IT == sizeof TAB / sizeof *TAB,
               "idioma_it.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_NL / sizeof *TAB_NL == sizeof TAB / sizeof *TAB,
               "idioma_nl.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_PL / sizeof *TAB_PL == sizeof TAB / sizeof *TAB,
               "idioma_pl.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_TR / sizeof *TAB_TR == sizeof TAB / sizeof *TAB,
               "idioma_tr.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_PTPT / sizeof *TAB_PTPT == sizeof TAB / sizeof *TAB,
               "idioma_ptpt.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_SV / sizeof *TAB_SV == sizeof TAB / sizeof *TAB,
               "idioma_sv.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_DA / sizeof *TAB_DA == sizeof TAB / sizeof *TAB,
               "idioma_da.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_NO / sizeof *TAB_NO == sizeof TAB / sizeof *TAB,
               "idioma_no.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_CS / sizeof *TAB_CS == sizeof TAB / sizeof *TAB,
               "idioma_cs.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_SK / sizeof *TAB_SK == sizeof TAB / sizeof *TAB,
               "idioma_sk.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_SL / sizeof *TAB_SL == sizeof TAB / sizeof *TAB,
               "idioma_sl.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_HU / sizeof *TAB_HU == sizeof TAB / sizeof *TAB,
               "idioma_hu.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_LT / sizeof *TAB_LT == sizeof TAB / sizeof *TAB,
               "idioma_lt.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_BS / sizeof *TAB_BS == sizeof TAB / sizeof *TAB,
               "idioma_bs.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_SR / sizeof *TAB_SR == sizeof TAB / sizeof *TAB,
               "idioma_sr.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_BG / sizeof *TAB_BG == sizeof TAB / sizeof *TAB,
               "idioma_bg.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_EL / sizeof *TAB_EL == sizeof TAB / sizeof *TAB,
               "idioma_el.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_ID / sizeof *TAB_ID == sizeof TAB / sizeof *TAB,
               "idioma_id.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_VI / sizeof *TAB_VI == sizeof TAB / sizeof *TAB,
               "idioma_vi.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_JA / sizeof *TAB_JA == sizeof TAB / sizeof *TAB,
               "idioma_ja.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_ZHCN / sizeof *TAB_ZHCN == sizeof TAB / sizeof *TAB,
               "idioma_zhcn.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_ZHTW / sizeof *TAB_ZHTW == sizeof TAB / sizeof *TAB,
               "idioma_zhtw.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");
_Static_assert(sizeof TAB_AR / sizeof *TAB_AR == sizeof TAB / sizeof *TAB,
               "idioma_ar.h: uma linha por entrada de idioma_tab.h (tools/idiomas.py --sincronizar)");

// The translation of entry `i` in language `lg` (never IDIOMA_PT). An empty value falls back to English: a new
// entry still without a translation shows up in English, not blank.
static const char *traduzida(int i, int lg) {
  const char *r = NULL;
  switch (lg) {
    case IDIOMA_RO: r = TAB_RO[i]; break;
    case IDIOMA_UK: r = TAB_UK[i]; break;
    case IDIOMA_RU: r = TAB_RU[i]; break;
    case IDIOMA_FR: r = TAB_FR[i]; break;
    case IDIOMA_DE: r = TAB_DE[i]; break;
    case IDIOMA_ES: r = TAB_ES[i]; break;
    case IDIOMA_IT: r = TAB_IT[i]; break;
    case IDIOMA_NL: r = TAB_NL[i]; break;
    case IDIOMA_PL: r = TAB_PL[i]; break;
    case IDIOMA_TR: r = TAB_TR[i]; break;
    case IDIOMA_PTPT: r = TAB_PTPT[i]; break;
    case IDIOMA_SV: r = TAB_SV[i]; break;
    case IDIOMA_DA: r = TAB_DA[i]; break;
    case IDIOMA_NO: r = TAB_NO[i]; break;
    case IDIOMA_CS: r = TAB_CS[i]; break;
    case IDIOMA_SK: r = TAB_SK[i]; break;
    case IDIOMA_SL: r = TAB_SL[i]; break;
    case IDIOMA_HU: r = TAB_HU[i]; break;
    case IDIOMA_LT: r = TAB_LT[i]; break;
    case IDIOMA_BS: r = TAB_BS[i]; break;
    case IDIOMA_SR: r = TAB_SR[i]; break;
    case IDIOMA_BG: r = TAB_BG[i]; break;
    case IDIOMA_EL: r = TAB_EL[i]; break;
    case IDIOMA_ID: r = TAB_ID[i]; break;
    case IDIOMA_VI: r = TAB_VI[i]; break;
    case IDIOMA_JA: r = TAB_JA[i]; break;
    case IDIOMA_ZHCN: r = TAB_ZHCN[i]; break;
    case IDIOMA_ZHTW: r = TAB_ZHTW[i]; break;
    case IDIOMA_AR: r = TAB_AR[i]; break;
    default: break;
  }
  return r && *r ? r : TAB[i].en;
}

// ---------------------------------------------------------------- register
//
// Survey of the live strings. It remembers what it has already seen so as not to rewrite the same line on every
// frame: that is ~200 lines per frame at 60fps.
#define REG_MAX 1024
static char *vistos[REG_MAX];
static int   nVistos;
static FILE *arqReg;
static int   regTentado;

void idioma_registrar(const char *s) {
  int i;
  if (!s || !*s) return;
  if (!regTentado) {
    const char *caminho = getenv("NUVIO_TEXTO_DUMP");
    regTentado = 1;
    if (caminho && *caminho) arqReg = fopen(caminho, "w");
  }
  if (!arqReg || nVistos >= REG_MAX) return;
  for (i = 0; i < nVistos; i++) if (!strcmp(vistos[i], s)) return;
  vistos[nVistos] = strdup(s);
  if (!vistos[nVistos]) return;
  nVistos++;
  fprintf(arqReg, "%s\n", s);
  fflush(arqReg);
}

// ---------------------------------------------------------------- traducao

const char *idioma_mes_data(int mes, const char *nomePt) {
  static const char *UK[12] = {
    "січня", "лютого", "березня", "квітня", "травня", "червня",
    "липня", "серпня", "вересня", "жовтня", "листопада", "грудня"
  };
  static const char *RU[12] = {
    "января", "февраля", "марта", "апреля", "мая", "июня",
    "июля", "августа", "сентября", "октября", "ноября", "декабря"
  };
  // GENITIVE in the languages that decline the month in a written date: "21 września", "21. září", "rugsėjo 21 d.",
  // "21 Σεπτεμβρίου". The calendar ("Wrzesień 2026") still asks for the nominative, which is the key's translation.
  // Bulgarian does not decline the month ("21 септември"), and neither do Hungarian, Turkish and Vietnamese: they keep
  // the table's form. Japanese and Chinese do not even pass through here (their date is numeric, see
  // idioma_data_asiatica).
  static const char *PL[12] = {
    "stycznia", "lutego", "marca", "kwietnia", "maja", "czerwca",
    "lipca", "sierpnia", "września", "października", "listopada", "grudnia"
  };
  static const char *CS[12] = {
    "ledna", "února", "března", "dubna", "května", "června",
    "července", "srpna", "září", "října", "listopadu", "prosince"
  };
  static const char *SK[12] = {
    "januára", "februára", "marca", "apríla", "mája", "júna",
    "júla", "augusta", "septembra", "októbra", "novembra", "decembra"
  };
  static const char *SL[12] = {
    "januarja", "februarja", "marca", "aprila", "maja", "junija",
    "julija", "avgusta", "septembra", "oktobra", "novembra", "decembra"
  };
  static const char *LT[12] = {
    "sausio", "vasario", "kovo", "balandžio", "gegužės", "birželio",
    "liepos", "rugpjūčio", "rugsėjo", "spalio", "lapkričio", "gruodžio"
  };
  static const char *BS[12] = {
    "januara", "februara", "marta", "aprila", "maja", "juna",
    "jula", "augusta", "septembra", "oktobra", "novembra", "decembra"
  };
  static const char *SR[12] = {
    "januara", "februara", "marta", "aprila", "maja", "juna",
    "jula", "avgusta", "septembra", "oktobra", "novembra", "decembra"
  };
  static const char *EL[12] = {
    "Ιανουαρίου", "Φεβρουαρίου", "Μαρτίου", "Απριλίου", "Μαΐου", "Ιουνίου",
    "Ιουλίου", "Αυγούστου", "Σεπτεμβρίου", "Οκτωβρίου", "Νοεμβρίου", "Δεκεμβρίου"
  };
  int lg = ajustes_idioma();
  if (mes >= 1 && mes <= 12) {
    switch (lg) {
      case IDIOMA_UK: return UK[mes - 1];
      case IDIOMA_RU: return RU[mes - 1];
      case IDIOMA_PL: return PL[mes - 1];
      case IDIOMA_CS: return CS[mes - 1];
      case IDIOMA_SK: return SK[mes - 1];
      case IDIOMA_SL: return SL[mes - 1];
      case IDIOMA_LT: return LT[mes - 1];
      case IDIOMA_BS: return BS[mes - 1];
      case IDIOMA_SR: return SR[mes - 1];
      case IDIOMA_EL: return EL[mes - 1];
      default: break;
    }
  }
  return i18n(nomePt);
}

static int ordemOk = -1;
static void conferirOrdem(void) {
  int i;
  ordemOk = 1;
  for (i = 1; i < TAB_N; i++) {
    if (strcmp(TAB[i - 1].pt, TAB[i].pt) >= 0) {
      // Worth stating once more: an out-of-order table does not break the app, it translates HALF of it. That is the worst
      // possible defect, because it looks like a choice.
      printf("[idioma] TABELA FORA DE ORDEM em %d: \"%s\" antes de \"%s\"\n",
             i, TAB[i - 1].pt, TAB[i].pt);
      fflush(stdout);
      ordemOk = 0;
      return;
    }
  }
}

// SEARCH CACHE. text.c calls i18n on EVERY drawn line, every frame; with English on, each call was a binary search of
// ~11 strcmp over 1500 entries. Measured on the Mac (CDP profile, 35 s of home): 268 ms inside i18n, the second most
// expensive function of the main thread after main, and on the Samsung the same work costs several times more. Direct
// table of 1024 positions keyed by the FNV-1a hash of the text: a hit = 1 pass over the text + 1 strcmp (positive) or
// 0 strcmp (negative, trusted by the 64-bit hash plus the length). Film titles and synopsis fragments also get in: they
// are precisely the negatives that used to pay for the whole search.
#define I18N_CACHE 1024
static struct { unsigned long long h; unsigned n; int idx; } cache[I18N_CACHE];

const char *i18n(const char *s) {
  int lo = 0, hi = TAB_N - 1;
  unsigned long long h = 1469598103934665603ull;
  unsigned n = 0, slot;
  const unsigned char *p;
  int lg;
  idioma_registrar(s);
  if (!s || !*s) return s;
  lg = ajustes_idioma();
  if (lg == IDIOMA_PT) return s;
  if (ordemOk < 0) conferirOrdem();
  if (!ordemOk) return s;
  for (p = (const unsigned char *)s; *p; p++, n++) { h ^= *p; h *= 1099511628211ull; }
  slot = (unsigned)(h % I18N_CACHE);
  if (cache[slot].h == h && cache[slot].n == n && (cache[slot].idx < 0 || !strcmp(s, TAB[cache[slot].idx].pt)))
    return cache[slot].idx < 0 ? s : traduzida(cache[slot].idx, lg);
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    int c = strcmp(s, TAB[m].pt);
    if (c == 0) { cache[slot].h = h; cache[slot].n = n; cache[slot].idx = m; return traduzida(m, lg); }
    if (c < 0) hi = m - 1; else lo = m + 1;
  }
  cache[slot].h = h; cache[slot].n = n; cache[slot].idx = -1;
  // DON'T BOTHER COMPLAINING HERE: I tried. text.c calls i18n on each DRAWN line, so this function also sees film titles,
  // synopses and each line-break fragment. A 25 s measurement on the Mac produced 96 warnings (the Fallout synopsis word by
  // word, loose letters of the clock) and filled the cap before any interface text appeared. The real signal would be buried
  // in the log of whoever reports it. Separating interface from content here would need the same Portuguese heuristic that
  // already failed three times in the static scan, and it errs the same way on "Detalhes" and "Cartazes".
  return s;
}
