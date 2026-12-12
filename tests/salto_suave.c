// Smooth, held forward seek: the position that the bar, the written time and the
// Seekr thumbnail show, frame by frame (60 fps), with the key held at 100 ms.
// Reproduces the player loop: key -> salto_tecla; frame -> salto_quadro +
// anim_mola2(posVis). -DANTES reproduces 2.0.3 before the fix (whole step every
// 300 ms, time and thumbnail reading the raw position).
#include <stdio.h>
#include <math.h>
#include "../src/anim.h"
#include "../src/salto.h"

static int falhas;
#define CHECK(c, ...) do { if (!(c)) { printf("FALHA: " __VA_ARGS__); printf("\n"); falhas++; } } while (0)

#define BARRA_PX 1728.0f   // bar width in the OSD (1920 - 2*96)
#define MOLA 18.0f         // PLR_BUSCA_MOLA

// Returns the largest step of the displayed time in px/frame and the smallest
// step in the stable window (holding 2 s..5 s).
static void rodar(float dur, int dir, float *maxPx, float *minPx, float *mediaPx, float *fimSeg) {
  SaltoEst st = {0};
  float posSeg = dir > 0 ? 0.0f : dur, posVis = posSeg, v = 0.0f, ant = posSeg;
  const float dt = 1.0f / 60.0f;
  unsigned t0 = 1000u, hold = 6000u, proxTecla = 0;
  float soma = 0; int n = 0;
  *maxPx = 0; *minPx = 1e9f;
  for (unsigned q = 0; q * 1000u / 60u < hold + 1500u; q++) {
    unsigned ms = q * 1000u / 60u, agora = t0 + ms;
    if (ms <= hold && ms >= proxTecla) {
      float p = salto_tecla(&st, ms == 0, 0, agora, dur);
#ifdef ANTES
      posSeg += dir * p;
#else
      if (!st.rep) posSeg += dir * p;
#endif
      proxTecla = ms + 100u;
    }
#ifndef ANTES
    posSeg += salto_quadro(&st, dir, agora, dt, dur);
#endif
    posSeg = anim_clamp(posSeg, 0.0f, dur);
    posVis = anim_mola2(&v, posVis, posSeg, dt, MOLA);
#ifdef ANTES
    float exib = posSeg;   // tempo escrito e miniatura liam a posicao crua
#else
    float exib = posVis;
#endif
    float d = fabsf(exib - ant) / dur * BARRA_PX; ant = exib;
    if (ms > 100 && ms <= hold) {
      if (d > *maxPx) *maxPx = d;
      if (ms >= 4700 && ms <= 5900 && posSeg > 0 && posSeg < dur) {
        if (d < *minPx) *minPx = d; soma += d; n++;
      }
    }
    if (ms >= hold) { /* after release: only the spring settles */ }
    *fimSeg = posSeg;
  }
  *mediaPx = n ? soma / n : 0;
}

int main(void) {
  const float durs[] = { 1200.0f, 7200.0f, 10800.0f };
  for (int i = 0; i < 3; i++) {
    float mx, mn, md, fim;
    rodar(durs[i], 1, &mx, &mn, &md, &fim);
    printf("dur %5.0f s: max %.2f px/quadro  min %.2f  media %.2f  fim %.0f s\n", durs[i], mx, mn, md, fim);
    if (md > 0.5f) {
      CHECK(mx <= 8.0f, "dur %.0f: salto de %.1f px num quadro (limite 8)", durs[i], mx);
      CHECK(mn >= 0.5f * md, "dur %.0f: quadro parado/lento (%.2f px vs media %.2f)", durs[i], mn, md);
    } else {
      CHECK(mx <= 8.0f, "dur %.0f: salto de %.1f px num quadro", durs[i], mx);
    }
  }
  // Owner's speed preserved: what the old ramp (a step every 300 ms) covered in 6 s
  // of holding, the continuous seek also covers (+-10%). Values from 2.0.3 before
  // the fix, measured with -DANTES: 645 / 3345 / 4965 s.
  { const float durs2[] = { 1200.0f, 7200.0f, 10800.0f }, ref[] = { 645.0f, 3345.0f, 4965.0f };
    for (int i = 0; i < 3; i++) {
      float mx, mn, md, fim; rodar(durs2[i], 1, &mx, &mn, &md, &fim);
      CHECK(fabsf(fim - ref[i]) <= 0.1f * ref[i], "dur %.0f: andou %.0f s, esperado ~%.0f", durs2[i], fim, ref[i]); } }
  // Single tap = 10 s, with no drift afterwards.
  { SaltoEst st = {0}; float p = salto_tecla(&st, 1, 0, 1000, 7200.0f);
    CHECK(p == 10.0f && !st.rep, "toque 10 s");
    for (unsigned ms = 0; ms < 2000; ms += 16)
      CHECK(salto_quadro(&st, 1, 1000 + ms, 0.016f, 7200.0f) == 0.0f, "toque nao deriva"); }
  printf(falhas ? "%d falha(s)\n" : "OK\n", falhas);
  return falhas ? 1 : 0;
}
