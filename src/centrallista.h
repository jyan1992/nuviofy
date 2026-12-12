// THE SHORTCUTS OF THE CONTROL CENTRE (central.h): which Settings options become a button
// on the centre, and in which order. No SDL and no file: tests/central.sh.
//
// THE CATALOGUE is a list of KEYS from ajustes.txt ("dolbyVision") and the icon for
// each one. The label, the values and what changes when switched stay in ajustes.c
// (ajustes_rapido_*): there is no copy of any value here. A key that the build does not
// have on the Settings screen is left out by itself (ajustes_rapido_op = -1).
//
// The person's LIST lives in central-p<N>.txt (per profile, on this TV), one key per line,
// in button order. "-" alone = an empty list on purpose (without the file the factory ones
// apply). An unknown key is skipped: a file from a newer version does not break an older one.
#ifndef NV_CENTRALLISTA_H
#define NV_CENTRALLISTA_H
#include <stddef.h>

#define CENTRAL_MAX 27   // One slot per catalog tile; checked against CATALOGO.

// `curto`: the name on the button (the full Settings label does not fit on a ~120 px
// button; the full one stays in the edit list). Key in Portuguese, i18n.
typedef struct { const char *chave, *icone, *curto; } CentralItem;
typedef struct { int n; int item[CENTRAL_MAX]; } CentralLista;   // indices do catalogo

int  central_catalogo_n(void);
const CentralItem *central_catalogo(int i);
int  central_catalogo_achar(const char *chave);   // -1 if it is not in the catalogue

void centrallista_padrao(CentralLista *l);
// Reads the text of the file. NULL or empty = the factory ones.
void centrallista_ler(CentralLista *l, const char *texto);
void centrallista_escrever(const CentralLista *l, char *dst, size_t n);
int  centrallista_tem(const CentralLista *l, int item);
// Puts it at the end or removes it. 1 = added, 0 = removed, -1 = full (nothing changes).
int  centrallista_alternar(CentralLista *l, int item);

#endif
