// RATING SOURCES: the table of what the app knows how to show, the conversion of each native scale to 0..100, the colors and the
// fit of the title line.
//
// PURE, on purpose: nothing here opens a window, texture or network. The title screen (notasui.c) only draws what these functions
// decide, and so the rule can be tested without GL (tests/notasfontes.c).
//
// The INPUT value is the one from extras_nota(): the source's NATIVE number times 10 (imdb 7.8 -> 78, tomatoes 87% -> 870,
// letterboxd 3.9 of 5 -> 39). The native scale varies per source and is the one used by the site that owns the rating - which is
// why the title line shows "87%" next to "7.8" and not everything in 0..10.
#ifndef NV_NOTASFONTES_H
#define NV_NOTASFONTES_H
#include <stddef.h>
#include "extras.h"

// Who rates: the "critics x audience" comparison only makes sense with both sides, and the MDBList aggregate rating is neither of them.
typedef enum { NF_PUBLICO, NF_CRITICA, NF_AGREGADA } NfGrupo;

// How many sources fit in the title line (all in the enum, except those the title never shows - today none).
#define NF_MAX EX_NFONTES

// FIXED position of the source in the line (0 = first on the left). The order is the reading order of whoever chooses: IMDb and the critics
// first, the audience afterwards, the niche ones last. Trakt before TMDB so that today's line (IMDb, Rotten Tomatoes, Trakt) keeps the same
// order when the other two get connected.
int  nf_posicao(int fonte);
// Source that occupies position `pos` of the line (0..EX_NFONTES-1), or -1.
int  nf_na_posicao(int pos);

// Same as nf_na_posicao, but with `letterFirst` Letterboxd opens the line and the others follow in the usual order.
int  nf_na_posicao_ord(int pos, int letterFirst);
// Letterboxd survives late IMDb/RT loads regardless of display order.
// The legacy order argument is retained for callers testing both presets.
int  nf_prioridade_ord(int fonte, int letterFirst);

// PRIORITY when the line does not fit: 0 goes out last. It is not the line's order - Metacritic survives Popcornmeter in a squeeze even
// though it appears later.
int  nf_prioridade(int fonte);

// Does the source enter the line by FACTORY default? Only what the line already showed before the choice existed: IMDb, Rotten Tomatoes
// (critics) and Trakt.
int  nf_padrao_titulo(int fonte);

// 1 when the rating only exists with the MDBList key (everything except IMDb, which comes from the catalog, and Trakt, which the app queries directly).
int  nf_precisa_mdblist(int fonte);

NfGrupo nf_grupo(int fonte);

// Display name (each brand's own, not translated) and the group label.
const char *nf_nome(int fonte);

// Maior valor da escala nativa (10, 100, 5, 4).
int  nf_escala_max(int fonte);

// Rating 0..100 comparable between sources. `cru` is the one from extras_nota() (native x10); 0 = no rating. A value ABOVE the native scale is
// read as a percentage - the api already returned the same provider in both forms, and hardcoding the scale would turn Letterboxd's 78 into 1560.
int  nf_norm100(int fonte, int cru);

// Rating text on the NATIVE scale. `longo` adds the "/5" for whoever is not obvious (letterboxd, ebert) - the heatmap uses it, the title line does not.
// `virgula` switches the decimal separator (Portuguese). Metacritic and the MDBList rating come out as a plain integer, with no "%" or "/100": that
// is how the site writes it.
int nf_cru(int fonte, double v);
void nf_texto(int fonte, int cru, int virgula, int longo, char *dst, size_t cap);

// --- cores (0..1) ------------------------------------------------------------
// Rampa viridis, perceptualmente uniforme e segura para daltonismo. t 0..1.
void nf_viridis(float t, float *r, float *g, float *b);
// Cell color for a rating 0..100: viridis over the useful range [floor..100] - below the floor it locks to dark, because the difference between 12 and
// 30 informs nobody. It returns in `tinta` 0 (dark text) or 1 (light) which make the number legible over the cell.
void nf_cor_nota(int norm100, int piso, float *r, float *g, float *b, float *tinta);
// Color of the Metacritic square (the site's own bands for films: green 61+, yellow 40-60, red below).
void nf_cor_metacritic(int score, float *r, float *g, float *b);
// Episode grid cell: rating in TENTHS (72 = 7.2), 0 = no rating (returns 0 and paints nothing). Range 5.0..10.0: a series episode almost never falls
// below 5, and a wider range would waste half the ramp where nothing lives.
int  nf_cor_episodio(int decimos, float *r, float *g, float *b);

// --- resumo -------------------------------------------------------------------
typedef struct {
  int n;                // sources that went into the count (without the aggregate)
  int media;            // 0..100
  int min, max;         // 0..100
  int fonteMin, fonteMax;
  int criticos;         // 0..100 average of the critics sources; -1 if none
  int publico;          // idem
  int diff;             // audience - critics, only with both sides (otherwise 0)
  int temDiff;
} NfResumo;
// `fontes[i]` e `norm[i]` (0..100) descrevem as notas presentes.
void nf_resumo(const int *fontes, const int *norm, int n, NfResumo *r);

// --- fit of the title line -----------------------------------------------
// `larg[i]` is the width of each item (already with the gap that precedes it), `prio[i]` its priority (nf_prioridade). Removes, one at a time, the one with the
// LOWEST priority (highest number; on a tie the rightmost) until the sum is <= `disp`. `manter[i]` comes out 1 or 0. Returns how many were kept. It never
// overflows `disp`: with nothing fitting it returns 0.
int  nf_encaixar(const float *larg, const int *prio, int n, float disp,
                 unsigned char *manter);

// --- episode grid --------------------------------------------------------
// Cell size for `nt` seasons x `maxEps` columns inside dispW x dispH. The cell is always a rectangle wider than it is tall, with a ceiling and a floor;
// `linhaH` is the vertical step. Returns 0 if not even the floor fits.
int  nf_grade_celula(int nt, int maxEps, float dispW, float dispH,
                     float *cw, float *ch);

#endif
