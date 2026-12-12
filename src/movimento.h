// THE ISLAND'S MOTION PATTERN, in one place.
//
// The clock island (ilha.c), the Control Centre born from it and the Social panel
// (salvospainel.c) all move on the SAME spring: under-damped, with a short bounce
// only in the shape ("the Dynamic Island bounce"), never in the text. The owner
// (07/10): "the island animation has to keep a pattern; the Social panel is too
// fast and the tab switch has no smoothness".
//
//   MOV_PILULA  w 10.0  zeta 0.72   the small shape and the indicators (~0.45 s)
//   MOV_MODAL   w  7.5  zeta 0.80   the large shape: modal, panel (~0.7 s)
//   MOV_CORPO   w 10.0  zeta 1.00   text and content: same speed, no bounce
//
// Reduced animations (setting or policy in anim.h): goes straight to the target.
#ifndef NV_MOVIMENTO_H
#define NV_MOVIMENTO_H
#include <math.h>
#include "anim.h"
#include "ajustes.h"

#define MOV_PILULA_W 10.0f
#define MOV_PILULA_Z 0.72f
#define MOV_MODAL_W   7.5f
#define MOV_MODAL_Z  0.80f
#define MOV_CORPO_W  10.0f
#define MOV_CORPO_Z   1.00f

// Mola de 2a ordem (posicao x, velocidade *v), integrada em 4 subpassos.
static inline float mov_mola(float *v, float x, float alvo, float dt, float w, float z) {
  int k;
  if (anim_politica_reduzida || ajustes_animacoes_reduzidas()) { *v = 0.0f; return alvo; }
  if (dt > 0.05f) dt = 0.05f;
  for (k = 0; k < 4; k++) {
    float h = dt * 0.25f, ac = w * w * (alvo - x) - 2.0f * z * w * (*v);
    *v += ac * h;
    x += *v * h;
  }
  return x;
}
// Like mov_mola, but settles for good (the exponential tail never gets there, and a
// panel cannot be "animating" forever).
static inline float mov_mola_assenta(float *v, float x, float alvo, float dt, float w, float z) {
  x = mov_mola(v, x, alvo, dt, w, z);
  if (fabsf(alvo - x) < 0.0015f && fabsf(*v) < 0.02f) { *v = 0.0f; return alvo; }
  return x;
}
#endif
