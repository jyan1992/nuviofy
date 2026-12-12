// THE BACKGROUND ART OF THE PROFILE CHOICE SCREEN, coming from the catalog (issue #90).
//
// The profile screen already had an art layer, but it is ANOTHER THING: it comes from
// `profile_background_url` on the account (`perfis.h:fundoUrl`). Most accounts
// do not have that field, and for them the screen is plain black, which is literally the
// complaint in the issue. This module is the SECOND source: given the catalog that is already
// in memory when the screen opens, it returns a stable list of art URLs.
//
// IT DOES NOT MAKE NETWORK CALLS AND DOES NOT TOUCH DISK. The profile screen opens in the first second of
// the app, competing with sync_iniciar() and the manifests; the rule here is to use
// only what `cat_ler_cache` already put in memory (the order is documented in
// catalogo.c: home_iniciar runs inside app_iniciar, before
// TELA_ESCOLHA_PERFIL). Empty catalog = empty list = the screen stays as it was.
//
// IT DUPLICATES THE DRAW of home.c (heroMontarSet) on purpose. Extracting the function
// here would be right, but `src/home.c` is being edited in parallel and the
// extraction would become a guaranteed conflict. Unification is left for its own commit,
// when that file stabilizes.
#ifndef NV_PSFUNDO_H
#define NV_PSFUNDO_H

// Ten, the same HOME_HERO_LISTA as the home: how much different art a profile choice
// session can show before someone presses OK.
#define PSFUNDO_MAX 10

// Builds the list if it does not exist yet, or if the catalog/source changed.
// `fonte` has the same meaning as `fil_hero_fonte()`:
//   ""   the first ones of the catalog
//   "*"  a draw from the catalog
//   ...  the key (`CatFileira.chave`) of a row
// `semente` is used only in the draw; 0 = the list comes out in catalog order, which
// keeps the module deterministic for the tests.
void psfundo_garantir(const char *fonte, unsigned semente);

// Quantas artes a lista tem (0..PSFUNDO_MAX).
int psfundo_n(void);

// Full-screen art URL at position `pos`, or NULL outside the range / without art.
// The buffer belongs to this module and survives the next call to artehero_*.
const char *psfundo_url(int pos);

// Catalog index at position `pos`, or -1. For anyone who wants the title.
int psfundo_indice(int pos);

// WHICH POSITION THE ROTATION SHOWS at the instant `agoraMs`, having started at
// `inicioMs` with a step of `intervaloMs`. PURE function, exported on purpose:
// it is the only way to test the rotation without GL and without a TV.
// Returns 0 when `n` <= 0 or the interval is invalid.
int psfundo_pos_no_tempo(unsigned agoraMs, unsigned inicioMs,
                         unsigned intervaloMs, int n);

// Forgets the list (the screen calls it on start; the next ensure rebuilds it).
void psfundo_limpar(void);

#endif
