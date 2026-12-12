// Row 30 (mapa-erros-logs): the frame meter was counting the SUSPENDED time.
// `[quadro] pior=` came out as 4191 s, 881 s, 54 s and 30 s in six records, and the
// triage started looking for jank that never existed. The clock has to reset when
// the app suspends or comes back.
#include "quadroc.h"
#include <assert.h>
#include <stdio.h>

#define FREQ 1000000000.0   // 1 GHz: counts in ns, the same role as the real counter

int main(void) {
  QuadroRelogio q = { 0, 0, 0, 0.0 };
  double dt;

  // Normal frames: dt comes from the clock, as before.
  dt = quadroc_quadro(&q, 1000.0 * FREQ / 1000.0, FREQ, 1000);
  assert(dt == 0.0);   // primeiro quadro: sem anterior
  dt = quadroc_quadro(&q, 1016.0 * FREQ / 1000.0, FREQ, 1016);
  assert(dt > 15.0 && dt < 17.0);

  // SUSPENDED for 4191 s (the worst case on the map). Without the reset, the next frame
  // would return 4191000 ms and become `pior=4191000.0ms`.
  quadroc_suspendeu(&q);
  dt = quadroc_quadro(&q, 4191000.0 * FREQ / 1000.0, FREQ, 4191000);
  assert(dt == 0.0);   // does not measure: the suspension is not a frame

  // The NEXT frame measures normally again (16 ms), without carrying the suspension.
  dt = quadroc_quadro(&q, 4191000.0 * FREQ / 1000.0 + 16 * FREQ / 1000.0, FREQ, 4191016);
  assert(dt > 15.0 && dt < 17.0);

  // The mark is valid for ONE frame only.
  quadroc_suspendeu(&q);
  dt = quadroc_quadro(&q, 5000.0 * FREQ / 1000.0, FREQ, 5000);
  assert(dt == 0.0);
  dt = quadroc_quadro(&q, 5016.0 * FREQ / 1000.0, FREQ, 5016);
  assert(dt > 15.0 && dt < 17.0);

  // Without the mark, nothing changes: 30 s of a REALLY stuck frame still shows up
  // (it is not a suspension, it is jank).
  dt = quadroc_quadro(&q, 3016.0 * FREQ / 1000.0, FREQ, 3016);
  assert(dt > 30000.0);

  puts("quadroc: PASS");
  return 0;
}
