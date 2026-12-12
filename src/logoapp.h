// APP LOGO (2.0, N1): the symbol that Nuvio draws as its own brand.
//
// Two choices, both in Settings > Appearance > "Logo and opening", for everyone
// (without the supporter lock of the icon) and LOCAL to this TV (logoAppLocal):
//   Novo     = the rounded play button in a gradient (art/marcas/logo-novo-*.png), default;
//   Classico = the classic retro TV (art/marcas/abertura.jpg on the opening,
//              logo-classico.png in the thumbnails, nuvio_wordmark.png in About).
//
// WHAT THIS IS NOT: the launcher/package icon (appinfo.json, config.xml, the .tpk
// manifest, Android aliases) and the supporters' gallery (iconeapp.h). Those stay as they
// are; an alternative supporter icon in use TAKES PRIORITY over the logo on the entry
// screens (logoapp_marca).
#ifndef NV_LOGOAPP_H
#define NV_LOGOAPP_H
#include "gfx.h"

enum { LOGO_NOVO = 0, LOGO_CLASSICO = 1, LOGO_N = 2 };
// Qual arquivo de cada logo.
enum {
  LOGO_F_SIMBOLO,     // only the symbol (thumbnail, corners of the entry screens)
  LOGO_F_MARCA,       // simbolo + nome empilhados (abertura)
  LOGO_F_HORIZONTAL   // simbolo + nome lado a lado (Sobre)
};

void logoapp_iniciar(const char *dirArte);
// O logo EM VIGOR (ajustes_logo_app()).
int  logoapp_atual(void);
// Name in the list of values ("Novo", "Clássico"); "" outside the range.
const char *logoapp_nome(int logo);
// Caminho absoluto da arte (buffer proprio por logo/forma).
const char *logoapp_caminho(int logo, int forma);
// Square thumbnail of the logo in `r` (the 64 px selector). `ladrilho` = 1 paints the
// same dark rounded background as the icon gallery. 0 while the texture has not arrived.
int  logoapp_miniatura(int logo, GfxRect r, int ladrilho, float alpha);
// The own brand on the entry screens (login, profiles, "preparing"): the alternative
// supporter icon if there is one; otherwise the symbol of the Novo logo; with Classico
// nothing (as it was). Returns 1 if it drew.
int  logoapp_marca(GfxRect r, float alpha);
#endif
