// THE LABEL OF THE PRIMARY DETAIL BUTTON when there is no target episode (movie, or a
// series with no episode to resume): "Retomar" or "Reproduzir". Pure, so the test
// (tests/detrotulo.sh) does not need the whole drawing of detail.c.
// `concluido` is the watched percentage (Percentual assistido, ajustes_cw_concluido, 90 by default).
#ifndef NV_DETROTULO_H
#define NV_DETROTULO_H

static inline const char *det_rotulo_primario(int progresso, int concluido) {
  // The SAME CUT AS THE PLAYER (player.c, retomarPct) and of temInicio: from the
  // watched percentage on, the movie counts as watched and plays from the start.
  return progresso > 0 && progresso < concluido ? "Retomar" : "Reproduzir";
}

#endif
