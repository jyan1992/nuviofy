// Casa (2026-12-18): THE GREEN THUMB, one number for "how much people liked it" (owner: "di base solo il pollice delle
// votazioni, che alla fine è una media tra i vari provider scelti"). It is the average of the ratings the app has for the
// title, each one first brought to 0..100 (nf_norm100), and it is the only rating shown by default on the home hero, on the
// title page and on the episode cards; IMDb, Trakt, Rotten Tomatoes... become opt-in marks next to it.
//
// The ratings land one after the other (catalog IMDb at once, Trakt in a second, MDBList later), and a plain average
// would change the figure on screen each time ("62%" -> "68%" -> "71%"). So the number is FROZEN per title for the
// session: it shows once the sources are in (or after a short wait with what arrived) and does not change afterwards.
// The same frozen value serves the home hero and the title page, so the two never disagree.
//
// Main thread only (it is called while drawing). Pure on purpose: the time comes in as an argument (tests/polegar.c).
#ifndef NV_POLEGAR_H
#define NV_POLEGAR_H
#include "extras.h"

// How long a title waits for its sources before the thumb shows with what has arrived.
#define POLEGAR_ESPERA_MS 2500u

// Average 0..100 of the title ratings `cru` (as extras_nota: native x 10, 0 = none). The sources the person hid
// (mdblist_show_*) stay out, and so do the niche ones (Metacritic users onwards) unless turned on for the title line,
// because only then are they fetched at all. 0 = no rating.
int polegar_media(const int cru[EX_NFONTES]);
// Average 0..100 of episode ratings given in tenths of 10 (72 = 7.2); zeros are skipped. 0 = none.
int polegar_media_decimos(const int *decimos, int n);
// The value to draw for `chave` (title id, or "id:s:e" for an episode): the frozen one if any, otherwise `media` becomes
// the frozen value when `completo` is 1 or the title has waited POLEGAR_ESPERA_MS since it was first asked for. 0 = draw
// nothing yet. A title not asked for over a second starts its wait again, so a hero passed by long ago does not freeze
// on a half answer when it comes back.
int polegar_valor(const char *chave, int media, int completo, unsigned agoraMs);
// The frozen value, without starting a wait. 0 = none yet.
int polegar_fixo(const char *chave);
// Casa (2026-12-18): 1 while the thumb of `chave` may still land, so a line can keep a fixed EMPTY slot for it instead
// of moving when it shows: not frozen, `completo` still 0 and less than POLEGAR_SLOT_MS since its wait began (or not
// asked for yet). 0 once it is frozen (it shows) or can no longer come (complete with nothing, or offline too long):
// then the empty slot closes. Call it after polegar_valor for the same key.
#define POLEGAR_SLOT_MS 8000u
int polegar_espera(const char *chave, int completo, unsigned agoraMs);
// Forgets every frozen value (tests; a change of sources).
void polegar_esquecer(void);
#endif
