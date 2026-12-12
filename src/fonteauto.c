#include "fonteauto.h"
#include "fonteregra.h"
#include <stddef.h>

static int naFila(const int *fila, int n, int i) {
  int j;
  for (j = 0; j < n; j++) if (fila[j] == i) return 1;
  return 0;
}

static int foraDoGrupo(const signed char *grupo, int i, int g) {
  return grupo ? grupo[i] != g : g != 0;
}

// Rank of the addon of source i (0 = first in the order); without an order, all equal.
static int rankDe(const int *rank, int i) { return rank ? rank[i] : 0; }
// Quality band of the score: floor(p / FONTEAUTO_FAIXA). The resolution steps and the
// cache/cap/origin penalties are multiples of this, so two sources in the same band are "the same quality" for the tie-break.
static long faixaDe(long p) { return p >= 0 ? p / FONTEAUTO_FAIXA : -((-p + FONTEAUTO_FAIXA - 1) / FONTEAUTO_FAIXA); }

int fonteauto_fila_o(int modo, int total, int preferida, const long *pontos,
                     const unsigned char *acimaTeto, const unsigned char *excluida,
                     const signed char *grupo, const int *rank, int ordemUso,
                     int max, int *fila) {
  int n = 0, g;
  if (!fila || max < 1 || total < 1) return 0;
  if (!rank) ordemUso = 0;

  // THE PREFERRED ONE GOES FIRST in both modes: it is the source the person chose
  // by hand for this title (issues #56 and #57). It remains ONE candidate: in the
  // FIRST mode it is the only one checked, and no other is touched.
  // It counts for MORE than the regex (the owner: "reuse last link" is the priority):
  // the regex only orders the others. Out of scope it already arrives as -1 from
  // streams.c (posPref), never from here.
  if (preferida >= 0 && preferida < total && !(excluida && excluida[preferida]))
    fila[n++] = preferida;

  for (g = 0; g < FONTEAUTO_GRUPOS && n < max; g++) {
    // Strict order: within the cap before outside it (the cap is a preference,
    // not a filter, see cabeNoTeto in streams.c), and only then the order of the
    // addons. In the other uses the BEST leaves the cap to the score.
    int passos = (modo == FONTEAUTO_PRIMEIRA || ordemUso == FR_ORDEM_ESTRITA) ? 2 : 1, passo;
    for (passo = 0; passo < passos && n < max; passo++) {
      // The next candidate of this (group, step): the best by the key of the mode.
      while (n < max) {
        int melhor = -1, i;
        for (i = 0; i < total; i++) {
          int acima = acimaTeto && acimaTeto[i];
          if (passos == 2 && (passo == 0) == acima) continue;
          if ((excluida && excluida[i]) || foraDoGrupo(grupo, i, g) || naFila(fila, n, i)) continue;
          if (melhor < 0) { melhor = i; continue; }
          if (modo == FONTEAUTO_PRIMEIRA) {
            // Addon order; with the order on, the addon earlier in the order
            // comes first (within it, the order in which it sent them).
            if (ordemUso && rankDe(rank, i) < rankDe(rank, melhor)) melhor = i;
          } else {
            long pi = pontos ? pontos[i] : 0, pm = pontos ? pontos[melhor] : 0;
            if (ordemUso == FR_ORDEM_ESTRITA) {
              int ri = rankDe(rank, i), rm = rankDe(rank, melhor);
              if (ri < rm || (ri == rm && pi > pm)) melhor = i;
            } else if (ordemUso == FR_ORDEM_DESEMPATE) {
              long fi = faixaDe(pi), fm = faixaDe(pm);
              int ri = rankDe(rank, i), rm = rankDe(rank, melhor);
              if (fi > fm || (fi == fm && (ri < rm || (ri == rm && pi > pm)))) melhor = i;
            } else if (pi > pm) melhor = i;   // `>` and not `>=`: a tie keeps the first on the list
          }
        }
        if (melhor < 0) break;
        fila[n++] = melhor;
      }
    }
  }
  return n;
}

int fonteauto_fila_g(int modo, int total, int preferida, const long *pontos,
                     const unsigned char *acimaTeto, const unsigned char *excluida,
                     const signed char *grupo, int max, int *fila) {
  return fonteauto_fila_o(modo, total, preferida, pontos, acimaTeto, excluida, grupo,
                          NULL, FR_ORDEM_NAO, max, fila);
}

int fonteauto_fila(int modo, int total, int preferida, const long *pontos,
                   const unsigned char *acimaTeto, const unsigned char *excluida,
                   int max, int *fila) {
  return fonteauto_fila_g(modo, total, preferida, pontos, acimaTeto, excluida, NULL, max, fila);
}

int fonteauto_tentativas(int modo, int pedidas) {
  if (modo == FONTEAUTO_PRIMEIRA) return 1;
  return pedidas < 1 ? 1 : pedidas;
}

int fonteauto_primeira(const int *fila, int n, FonteVerificar verificar,
                       FonteFalhou falhou, void *u, int *tocadas) {
  int q, conta = 0, escolhida = -1;
  if (fila && verificar)
    for (q = 0; q < n; q++) {
      conta++;
      if (verificar(fila[q], u)) { escolhida = fila[q]; break; }
      if (falhou) falhou(fila[q], u);
    }
  if (tocadas) *tocadas = conta;
  return escolhida;
}

int fonteauto_pode_decidir(const FonteautoParcial *p) {
  int fila[1], nf, c, q, temCand = 0;
  if (!p || p->total < 1) return 0;
  for (q = 0; q < p->total; q++)
    if (!(p->excluida && p->excluida[q]) && !(p->grupo && p->grupo[q] < 0)) { temCand = 1; break; }
  if (!temCand) return 0;
  if (!p->algumPendente) return 1;
  if (p->esperaTodos) return 0;      // "Todos os add-ons": falta um, espera
  if (p->preferida >= 0 && p->preferida < p->total &&
      !(p->excluida && p->excluida[p->preferida])) return 1;
  if (p->prefPendente) return 0;
  if (p->prazoPassou) return 1;
  nf = fonteauto_fila_o(p->modo, p->total, -1, p->pontos, p->acimaTeto,
                        p->excluida, p->grupo, p->rank, p->ordemUso, 1, fila);
  if (nf < 1) return 0;
  c = fila[0];
  // An addon that has not yet replied may bring a better group (the allowed one):
  // waits for it until the deadline.
  if (p->grupo && p->pendenteGrupoMin < p->grupo[c]) return 0;
  if (p->instantaneo) return 1;
  // STRICT ORDER: the choice comes out as soon as the earliest addon in the order that already
  // has a valid source has replied, without waiting for the later ones. Only waiting for an
  // addon that is BEFORE it in the order remains (or, if the candidate is not in the order, an
  // addon from the order). A source above the cap waits for the deadline, as in FIRST.
  if (p->ordemUso == FR_ORDEM_ESTRITA && p->rank) {
    int rc = p->rank[c];
    if (p->pendenteRankMin <= rc && p->pendenteRankMin < FR_ORDEM_SEM) return 0;
    if (rc < FR_ORDEM_SEM) return !(p->acimaTeto && p->acimaTeto[c]);
  }
  if (p->modo == FONTEAUTO_PRIMEIRA) {
    if (p->pendenteAntes && p->addon && p->pendenteAntes(p->addon[c], p->u)) return 0;
    return !(p->acimaTeto && p->acimaTeto[c]);
  }
  return p->boa && p->boa[c];
}
