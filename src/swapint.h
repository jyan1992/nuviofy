// REAL INTERVAL BETWEEN SWAPS. The loop assumed 60 Hz (16.7 ms) in two places by
// convention: the jank limit (33 ms = 2 frames at 60 Hz) and the log reading. On a TV
// locked at 30 Hz every normal frame became "jank". Here the time between two returns of
// SDL_GL_SwapWindow is measured: vsync wait, compositor and driver count, which the CPU
// phase clock does not see.
//
// Idea from heartbeat.rs of plx-native (real swap interval); our own implementation.
#ifndef NV_SWAPINT_H
#define NV_SWAPINT_H

typedef struct {
  double ult;        // stamp of the last swap (ms), 0 = none
  double ema;        // periodo medido (ms), 0 = sem amostra
  double soma, pior; // janela de relatorio
  int    n;
  int    lentos;     // amostras lentas seguidas fora do periodo
} SwapInt;

// Above this the interval is suspension/a stop, not the screen's rhythm.
#define SWAPINT_MAX_MS 250.0
// Consecutive slow frames that count as a change of cadence.
#define SWAPINT_TROCA_N 8

// Call right after each swap, with the clock in ms.
static inline void swapint_marca(SwapInt *s, double agora_ms) {
  double d = agora_ms - s->ult;
  int tinha = s->ult > 0.0;
  s->ult = agora_ms;
  if (!tinha || d <= 0.0 || d > SWAPINT_MAX_MS) return;
  // A stutter (> 1.5 periods) counts as jank but does not enter the period; only a run of
  // consecutive slow ones is a change of the screen's rhythm (60 -> 30 Hz).
  if (s->ema <= 0.0) s->ema = d;
  else if (d <= s->ema * 1.5) { s->ema += (d - s->ema) * 0.1; s->lentos = 0; }
  else if (++s->lentos >= SWAPINT_TROCA_N) { s->ema = d; s->lentos = 0; }
  s->soma += d; s->n++;
  if (d > s->pior) s->pior = d;
}

// Measured period; 16.7 while there is no sample.
static inline double swapint_periodo(const SwapInt *s) { return s->ema > 0.0 ? s->ema : 16.7; }

// A frame above this counts as jank: two periods, never less than 33 ms (without vsync the
// period is ~1 ms and the floor keeps the earlier criterion).
static inline double swapint_limite_jank(const SwapInt *s) {
  double l = swapint_periodo(s) * 2.0;
  return l < 33.0 ? 33.0 : l;
}

// Fecha a janela: media e pior intervalo; devolve quantas amostras, e zera.
static inline int swapint_colher(SwapInt *s, double *med, double *pior) {
  int n = s->n;
  *med = n ? s->soma / n : 0.0; *pior = s->pior;
  s->soma = s->pior = 0.0; s->n = 0;
  return n;
}
#endif
