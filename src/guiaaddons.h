// WHICH TV ADD-ONS APPEAR IN THE GUIDE (#283). Only the guide: the add-on stays on in
// the rest of the app (home, search, sources). The default is that ALL appear; what is
// stored, per profile, is the list of the ones the person HID, by the add-on's base
// (URL), the same key the channel carries in GCanal.base.
//
// Module with no network and no screen: text <-> list, so it can be tested without the TV.
#ifndef NV_GUIAADDONS_H
#define NV_GUIAADDONS_H
#include <stddef.h>

#define GUIAADDONS_MAX 16   /* same ceiling as the guide's add-on panel */

typedef struct {
  int n;
  char base[GUIAADDONS_MAX][2048];
} GuiaAddonsOcultos;

// One base per line. Empty, repeated or beyond-ceiling lines are ignored.
void guiaaddons_ler(GuiaAddonsOcultos *o, const char *texto);
// Returns the written size (0 if `dst` is too small for everything).
size_t guiaaddons_texto(const GuiaAddonsOcultos *o, char *dst, size_t n);
int  guiaaddons_oculto(const GuiaAddonsOcultos *o, const char *base);
// Flips the state; returns 1 if it is now HIDDEN. When the list is full it does not
// hide one more (returns 0).
int  guiaaddons_alternar(GuiaAddonsOcultos *o, const char *base);
// "guia-addons-p<perfil>.txt": per profile, like the guide cache.
const char *guiaaddons_arquivo(int perfil, char *dst, size_t n);

#endif
