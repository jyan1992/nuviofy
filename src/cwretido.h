// ONE TITLE, ONE PLACE (owner, 03/10: "what is in continue playing cannot be in
// continue watching; it only goes there when it leaves that row" and "either it is
// on the island, or it is in resume playing, or in continue watching").
//
// When leaving the player midway, the title goes to the ISLAND CARD (clock on,
// ilhacart.c) or to the "Resume now" strip (clock off, home.c FILEIRA_RETORNO).
// While one of them holds it, the home's "Continue watching" row (and the
// "Continue" section of Saved) does NOT show it. When the card/strip releases it
// (dismissed, 30 min without a key, another title in its place, account changed,
// title finished, clock changed), it counts again in the row, and app.c puts it
// at the FRONT (desc_continuar_otimista).
//
// DISPLAY ONLY. The published catalog keeps the item (progress, Trakt, account and
// the "Resume now" strip read from it); whoever draws the row skips the held
// identity. Same identity as cwfrente/montarContinuar: the base id (idbase.h):
// in a series, any episode of the work gets out.
//
// Drawing thread only (app.c defines; home.c and salvospainel.c read).
#ifndef NV_CWRETIDO_H
#define NV_CWRETIDO_H
#include "idbase.h"

// Who holds it now: with the clock, the island card; without it, the strip.
static inline const char *cw_retido_escolher(int relogio, const char *vivo, const char *retomar) {
  const char *s = relogio ? vivo : retomar;
  return s ? s : "";
}

// 1 quando a identidade retida mudou (e a revisao andou).
int cw_retido_definir(const char *imdb);
// The retained base id ("" when none).
const char *cw_retido(void);
unsigned cw_retido_rev(void);
// 1 when `imdb` is the same work as the retained one (always 0 with "also in
// Continue watching" on: the island/strip hold it and the row shows it).
int cw_retido_exclui(const char *imdb);
// Settings -> Home -> "Also in Continue watching". Advances the revision when it
// changes, so the home and Saved rebuild the row.
void cw_retido_tambem_definir(int ligado);
#endif
