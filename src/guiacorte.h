// Caps of the channel guide and the COUNT OF WHAT WAS LEFT OUT.
//
// The guide keeps at most GUIACORTE_MAX_CANAL channels in GUIACORTE_MAX_CAT categories,
// in the order the server sends them. A provider with thousands of channels was cut
// without warning and the person only saw the start of the list (a Shield user thought
// the app only had the UK and the USA). Here we count who got in and who did not, and
// why, so the screen can say "Showing N of M".
#ifndef NV_GUIACORTE_H
#define NV_GUIACORTE_H
#include <stdio.h>

// TV: 900 channels / 48 categories (GCanal is ~2.4 KB and the guide keeps three vectors
// of it: 900 x 2.4 KB x 3 = ~6.5 MB, on a 2016 TV that still keeps a texture cache).
// Android TV: 3000 / 128. The vectors are static (BSS) and Linux only allocates the page
// that is touched: it costs ~2.4 KB x channels read x 3, and at the cap 3000 x 2.4 KB x
// 3 = ~21.6 MB, on devices with 2 GB or more. The guide's disk cache has the same size
// (~7 MB at the cap).
#ifdef NV_ANDROID
#define GUIACORTE_MAX_CANAL 3000
#define GUIACORTE_MAX_CAT    128
#else
#define GUIACORTE_MAX_CANAL  900
#define GUIACORTE_MAX_CAT     48
#endif

typedef struct {
  int porCanais;   // perdidos porque o teto de canais encheu
  int porCats;     // perdidos porque o teto de categorias encheu
} GuiaCorte;

// A channel arrives: `nAtual` already stored, `catOk` = its category fit. Returns 1 if
// it gets in; if not, adds to the lost ones for the right reason.
static inline int guiacorte_entra(GuiaCorte *k, int nAtual, int catOk) {
  if (nAtual >= GUIACORTE_MAX_CANAL) { k->porCanais++; return 0; }
  if (!catOk) { k->porCats++; return 0; }
  return 1;
}
// Channels the source had but the source's cut already discarded (Xtream counts the
// total the server sent beyond what fit in the request).
static inline void guiacorte_perdeu_canais(GuiaCorte *k, int n) { if (n > 0) k->porCanais += n; }

static inline int guiacorte_por_canais(const GuiaCorte *k) { return k->porCanais > 0; }
static inline int guiacorte_por_cats(const GuiaCorte *k)   { return k->porCats > 0; }
static inline int guiacorte_cortou(const GuiaCorte *k)     { return k->porCanais + k->porCats > 0; }
static inline int guiacorte_total(const GuiaCorte *k, int guardados) {
  return guardados + k->porCanais + k->porCats;
}
// For the log: "canais", "categorias", "canais+categorias" or "nenhum".
static inline const char *guiacorte_motivo(const GuiaCorte *k) {
  return k->porCanais && k->porCats ? "canais+categorias"
       : k->porCanais ? "canais" : k->porCats ? "categorias" : "nenhum";
}
// "Mostrando %d de %d canais ..." (kept verbatim) with the model already translated (two %d).
static inline void guiacorte_linha(const GuiaCorte *k, int guardados, const char *modelo,
                                   char *dst, size_t n) {
  snprintf(dst, n, modelo, guardados, guiacorte_total(k, guardados));
}
#endif
