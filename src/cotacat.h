// WHICH CATALOGUES OF AN ADDON THE QUOTA READS (issue #126).
//
// The per-addon quota in descoberta.c lets each addon declare up to N
// catalogues. Up to 1.4.5, the N were the FIRST ones in the manifest, and the
// Ultra MAX from the report declares 174 with a quota of 32: the catalogue the
// person wanted was among the 142 cut, and nothing the person did on the TV or
// the account brought it back.
//
// Here is only the RULE, pure (no network, no fileiras.c, no catordem.c), so it
// can be tested on its own in tests/cotacat.sh. Who knows the level of each
// catalogue is descoberta.c (prioCatalogo); who decides which ones enter is this
// function.
#ifndef NV_COTACAT_H
#define NV_COTACAT_H

// Priority level of a catalogue, from strongest to weakest. It is the same
// precedence the home is built with (ordenarCandidatos).
enum {
  COTA_ESCOLHIDO_TV = 0,   // on, and on the home through the choice made ON THE TV
  COTA_ORDEM_CONTA,        // in the account's catalogue order, at its position
  COTA_ORDEM_LOCAL,        // in the order of the old fileiras.txt
  COTA_MANIFESTO,          // nenhuma escolha: a ordem do manifesto
  COTA_DESLIGADO           // off in one of the choices: only what is left
};

typedef struct {
  int nivel;   // COTA_*
  int pos;     // position within the level (the one from the choice); 0 when there is none
} CotaPrio;

// Marks in `escolhido[i]` (1/0) the `max` catalogues the quota reads, out of the
// `n` ELIGIBLE ones in manifest order. A tie in level and position keeps the
// manifest order. With n <= max it marks all of them. Returns how many of the
// marked ones are beyond position `max` of the manifest: the ones the old rule
// would have cut.
int cota_escolher(const CotaPrio *pr, int n, int max, char *escolhido);

// A GUARANTEED SLOT ON THE HOME FOR THE NEW ADDON (#37), and ONLY for it.
//
// The #37 rule was "an addon with zero rows in the window takes the second row
// slot of one that has two". It applied to ANY addon, and in the owner's C9
// (24/09) it pulled rows into positions 11-13 from Pluto TV, Minha TV, FrostView
// and Fenix TV (addons that were OFF on the account), and from Meu Futebol, which
// he had removed from the home on the TV, on top of a custom order. The report:
// "a minha ordem nao e seguida; tiro as fileiras e elas voltam" ("my order is not
// followed; I remove the rows and they come back").
//
// Owner's decision, and this is the rule here:
//   - with a CUSTOM ORDER (the person moved something on the TV) there is no
//     guaranteed slot at all: the person's order wins in full;
//   - without it, only the NEW addon gets a slot: on in the account, that this
//     profile has never seen on this TV and about which the person has decided
//     nothing (none of its rows is off, on the TV or the account). Whoever decides
//     `novo` is the caller (descoberta.c, with fileiras.c and catordem.c);
//   - the row that enters is never an off one.
//
// `ordem` is the `nOrdem` candidates (indices) in final order; `addonDe[c]` is the
// addon of candidate c (-1 without an addon) and `desligado[c]` says whether it is
// out by choice. `janela` is how many positions the home asks for. It changes
// `ordem` in place and writes, for the log, the addon and the candidate of each
// slot given in `vagaAddon`/`vagaCand` (up to `maxVagas`; they may be NULL).
// Returns how many.
typedef struct { int ativo, novo; } CotaAddon;
int cota_vaga_garantida(int *ordem, int nOrdem, const int *addonDe,
                        const char *desligado, const CotaAddon *ad, int nAd,
                        int janela, int ordemPropria,
                        int *vagaAddon, int *vagaCand, int maxVagas);

#endif
