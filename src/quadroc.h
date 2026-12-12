// FRAME CLOCK, zeroed on suspend (row 30 of the error map).
//
// The frame meter measures the time between two frames by the high-resolution
// clock. With the app suspended the loop STOPS in the middle and the clock keeps
// going: the first frame back reported the whole suspension as if it were ONE frame:
// 4191 s, 881 s, 54 s, 30 s in six records, and the triage started looking for jank
// that never existed. The 100 ms clamp held the ANIMATION, but `pior=` and `swap=`
// (measurement) leaked.
//
// Whoever suspends or resumes marks `zerar`; the next frame zeroes both clocks once
// and does not count the suspension. Without a mark, the behaviour is the usual one.
#ifndef NV_QUADROC_H
#define NV_QUADROC_H

#include <stdint.h>

typedef struct {
  uint64_t quadro;   // high-resolution clock of the last frame (0 = none)
  uint32_t relato;   // SDL_GetTicks do ultimo relatorio de 3 s
  int      zerar;    // 1 = o proximo quadro nao mede (suspendeu/voltou)
  double   ultimo;   // measured dt of the last frame, ms (for the test)
} QuadroRelogio;

// Suspended or returned from the background: the next frame does not measure.
static inline void quadroc_suspendeu(QuadroRelogio *q) { q->zerar = 1; }

// Marca o quadro e devolve o dt em ms. 0 quando a suspensao pediu a zerada.
static inline double quadroc_quadro(QuadroRelogio *q, uint64_t agora, double porMs,
                                    uint32_t ticks) {
  double dt;
  if (q->zerar) {
    q->zerar = 0;
    q->quadro = agora;
    q->relato = ticks;
    q->ultimo = 0.0;
    return 0.0;
  }
  if (!q->quadro) { q->quadro = agora; q->relato = ticks; q->ultimo = 0.0; return 0.0; }
  dt = (double)(agora - q->quadro) * 1000.0 / porMs;
  q->quadro = agora;
  if (dt < 0.0) dt = 0.0;
  q->ultimo = dt;
  return dt;
}

#endif
