#include "arteurl.h"
// "What this person was watching", under the profile in focus on the profile choice
// (2.0, variant B). It only chooses and describes the item; whoever draws is perfilsel.c.
//
// THE ITEM is the most recent local record not yet finished for that profile
// (progresso.c, prog_continuar_de_perfil), by the same limits as "Continue watching".
// It reads the disk only: no network to choose or to describe.
//
// TITLE AND COVER. The catalog in memory is the ACTIVE profile's, so the last item of
// ANOTHER person is almost never there. For that reason, whenever the catalog knows a
// profile's title, a minimal copy (title, cover, episode name) goes to perfilcont.txt;
// the profile choice uses that copy when the catalog does not have the title. Without
// either of the two the card does not appear: a loose "Film" under a face says nothing.
// The copy is erased on logout (perfilcont_esquecer, together with prog_esquecer_tudo).
//
// A PROFILE WITH A PIN SHOWS NOTHING. What someone watched is the profile's content,
// and the PIN exists so the device cannot be opened on its own. Card absent, and not a
// "Protected" line: the line would already warn that there is something to hide.
#ifndef NV_PERFILCONT_H
#define NV_PERFILCONT_H
#include "perfis.h"

typedef struct {
  char  titulo[160];
  char  poster[NV_ARTE_URL_MAX];     // vazio: cartao so de texto
  char  epNome[96];      // series only, and only when this episode's name is known
  int   serie, t, e;
  float progresso;       // 0..1
  int   restanteMin;
} PerfilCont;

// 1 and fills `saida` when there is a card for this profile.
int  perfilcont_de(const ContaPerfil *p, PerfilCont *saida);
// Keeps the minimal copy of the title of each profile that the catalog already knows.
// Call it when opening the profile choice (the catalog is the active profile's).
void perfilcont_registrar(void);
void perfilcont_esquecer(void);

#endif
