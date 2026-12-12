#include "arteurl.h"
// EACH PROFILE'S WALL on the "Filmes" background of the profile choice (2.0).
//
// The profile screen opens BEFORE the sync, with the catalogue of the last profile
// used, so other people's posters are not in memory. That is why every time the
// screen opens, the posters of the ACTIVE profile (what they watched last, then the
// list, then the start of their Home) go to perfilparede.txt, and each profile's wall
// comes out of that copy. A profile that has never been opened on this TV, or that
// has a PIN, has no wall of its own: the screen uses the catalogue's mural.
//
// Reads and writes only the local disk; no network. Deleted on logout.
#ifndef NV_PSPAREDE_H
#define NV_PSPAREDE_H

#define PSPAREDE_MAX   12   // cartazes guardados por perfil
#define PSPAREDE_URL NV_ARTE_URL_MAX   // same ceiling as CatItem.poster

// Keeps the active profile's wall from the catalogue and the progress.
void psparede_registrar(void);
// Quantos cartazes o perfil `indice` (profile_index) tem guardados.
int  psparede_n(int indice);
const char *psparede_url(int indice, int k);
void psparede_esquecer(void);

// PURE (test): joins `n` candidate URLs into a list without repeats and without
// empties, up to `max`. Returns how many went into `saida`.
int  psparede_juntar(const char *const *cand, int n, char saida[][PSPAREDE_URL], int max);

#endif
