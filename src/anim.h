// Animation by a critically damped spring, per property.
//
// Why a spring and not a fixed-duration easing: on the D-pad the target changes in the
// middle of the movement (the user holds the key), and a tween with a set duration has
// to restart on every change, which produces the typical "stutter". The spring just
// chases the new target from the current position, with no discontinuity.
#ifndef NV_ANIM_H
#define NV_ANIM_H
#include <math.h>

// REDUCED ANIMATION POLICY, in one place.
//
// Half of the screens (search, library, detail, menu, player, guide, notices...) called
// anim_mola without ever checking the setting: turning "Reduced" on changed nothing
// there, and the accessibility setting only applied to the home. Here the primitive
// itself obeys: with the flag on, the spring and the ramp go DIRECTLY to the target.
// Whoever already tested the setting at the call site keeps working the same way.
//
// The router (app_atualizar) turns it on, once per frame, from
// ajustes_animacoes_reduzidas(). It is `weak` so the header keeps working without a .c:
// the tests link subsets of src/ and the symbol cannot be missing from any of them.
__attribute__((weak)) int anim_politica_reduzida = 0;

// Framerate independent: uses exp(-k*dt), not a fixed step per frame.
static inline float anim_mola(float atual, float alvo, float dt, float rigidez) {
  if (anim_politica_reduzida) return alvo;
  return atual + (alvo - atual) * (1.0f - expf(-rigidez * dt));
}
// Casa (2026-12-14): the dt for a spring that lives in a draw function, which receives none.
// Steps of "x += d * 0.2f" per frame ran at half speed when the TV fell to 30 fps. After a
// pause (the panel was closed) it counts as one ordinary frame.
static inline float anim_dt(unsigned *ultimo, unsigned agora) {
  unsigned d = agora - *ultimo;
  *ultimo = agora;
  return d > 100u ? 1.0f / 60.0f : (float)d / 1000.0f;
}
static inline float anim_clamp(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}
static inline float anim_mistura(float a, float b, float t) { return a + (b - a) * t; }

// SECOND-ORDER SPRING, CRITICALLY DAMPED (position + velocity).
//
// WHY IT EXISTS, next to the one above. MEASURED on the reference (device video, frames
// with timestamps, RIGHT key on the "Continuar assistindo" row): the focus ring jumps to
// the new card in ONE frame, and it is the ROW that slides one card step under it. The
// slide reaches half way in ~180 ms, 83% at ~215 ms, and from there decays like an
// exponential with k ~= 12.5 /s until it settles around 450 ms.
//
// So it starts SLOWLY, speeds up, and ends with an exponential tail. The first-order
// anim_mola does the opposite: it starts at MAXIMUM speed and only slows down. Tuned to
// hit the middle (k=4.8), it would still be at 89% at 470 ms, where the reference is
// already at 99%; tuned to hit the tail (k=12.5), it crosses half way at 55 ms instead of
// 180. No single k serves, because the shape is different.
//
// The critically damped one has exactly that shape: p(t) = 1-(1+wt)e^-wt. Zero initial
// velocity (a soft start), tail e^-wt (the measured k), and ZERO overshoot: it does not
// "go past the point and come back", which is the defect the raw spring has on large
// blocks. And, like the first-order one, it CHASES the target: if the key is held and the
// target changes mid-flight, there is nothing to restart.
//
// `v` is the velocity, kept by the caller next to the position. `w` is the frequency in
// rad/s and equals the measured tail k.
static inline float anim_mola2(float *v, float atual, float alvo, float dt, float w) {
  // A lost frame (hidden tab, long decode) must not become a giant step. The closed form
  // avoids the overshoot of semi-implicit Euler and stays retargetable when the D-pad
  // changes the target during the movement.
  if (anim_politica_reduzida) { *v = 0.0f; return alvo; }
  if (dt <= 0.0f || w <= 0.0f) return atual;
  if (dt > 0.05f) dt = 0.05f;
  if ((alvo - atual) * (*v) < 0.0f) *v = 0.0f;
  float x = atual - alvo;
  float e = expf(-w * dt);
  float c = (*v + w * x) * dt;
  float novo = alvo + (x + c) * e;
  float nv = (*v - w * c) * e;
  if ((alvo > atual && novo > alvo) || (alvo < atual && novo < alvo)) {
    novo = alvo;
    nv = 0.0f;
  }
  *v = nv;
  return novo;
}

// Reduced motion is a policy, not a detail of each screen.
static inline float anim_reduzida(float atual, float alvo, int reduzida) {
  return reduzida ? alvo : atual;
}
static inline float anim_mola2_reduzida(float *v, float atual, float alvo,
                                        float dt, float w, int reduzida) {
  if (reduzida) { *v = 0.0f; return alvo; }
  return anim_mola2(v, atual, alvo, dt, w);
}

// Symmetric acceleration and deceleration, for animation with its own clock.
static inline float anim_suave(float t) {
  t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
  return t * t * (3.0f - 2.0f * t);
}

// Starts fast and settles slowly, without overshooting the target (ease-out cubic). For
// displacements with their own clock that must arrive at a set time, like the sliding
// change of the highlight: no bounce, which reads as an error on a carousel.
static inline float anim_saida(float t) {
  t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
  t = 1.0f - t;
  return 1.0f - t * t * t;
}

// Progress 0..1 with its OWN CLOCK: advances `dt` seconds toward `alvo` spending `ms` on
// the whole path. Used where the time has to match a measurement (the menu veil), not
// just "settle quickly".
static inline float anim_rampa(float p, float alvo, float dt, float ms) {
  if (anim_politica_reduzida) return alvo;
  // Casa (2026-12-13): after a hitch dt can be huge and the ramp jumped to its end.
  if (dt > 0.05f) dt = 0.05f;
  float passo = dt * (1000.0f / ms);
  if (alvo > p) { p += passo; if (p > alvo) p = alvo; }
  else          { p -= passo; if (p < alvo) p = alvo; }
  return p;
}

// OPENING PILL: two ORDERED channels, width and label. OPENING, the width goes first and
// the label only comes in once it is ready; CLOSING, the label leaves first and the width
// shrinks after. The label is drawn WHOLE, never cut by the growing width, which made the
// text arrive word by word, as if typed (detail.c, "Assistir do comeco"). *rotulo is 0
// while *largura has not reached 1: that is what prevents the cut.
static inline void anim_expande(float *largura, float *rotulo, float alvo,
                                float dt, float msLargura, float msRotulo) {
  if (anim_politica_reduzida) { *largura = alvo; *rotulo = alvo; return; }
  if (alvo > 0.5f) {
    if (*largura < 1.0f)
      *largura = anim_rampa(*largura, 1.0f, dt, msLargura);
    else
      *rotulo = anim_rampa(*rotulo, 1.0f, dt, msRotulo);
  } else {
    if (*rotulo > 0.0f)
      *rotulo = anim_rampa(*rotulo, 0.0f, dt, msRotulo);
    else
      *largura = anim_rampa(*largura, 0.0f, dt, msLargura);
  }
}

// EDGE BOUNCE: the arrow that hits the end (last card, top of the page) does not move the
// focus, and with no response at all the control looks like it failed. Here a short
// displacement in the direction of the key, which returns to zero with a spring.
//
// TWO PHASES, because anim_mola2 zeroes the velocity moving away from the target and a
// pure "impulse" would not move at all: the outward leg chases `alvo` (= amplitude) with
// the first-order spring, which starts fast like a knock; when it gets close, the target
// becomes zero and the return is critically damped, with no overshoot.
//
// Idle (x == 0 and alvo == 0) the step leaves at the first comparison. With the reduced
// policy there is no movement at all: a bump does not arm anything, and the step is zeroed.
typedef struct { float x, v, alvo; } AnimBorda;
#define ANIM_BORDA_IDA   32.0f   // rigidez da ida: ~90% em 70 ms
#define ANIM_BORDA_VOLTA 11.5f   // the return's w, the same NV_MOLA2_SCROLL as the slide
static inline void anim_borda_bater(AnimBorda *b, float amplitude) {
  if (anim_politica_reduzida) return;
  b->alvo = amplitude;
  b->v = 0.0f;
}
// 1 enquanto ha deslocamento a desenhar.
static inline int anim_borda_passo(AnimBorda *b, float dt, int reduzida) {
  if (b->x == 0.0f && b->alvo == 0.0f) return 0;
  if (reduzida || anim_politica_reduzida) { b->x = b->v = b->alvo = 0.0f; return 0; }
  if (b->alvo != 0.0f) {
    b->x = b->x + (b->alvo - b->x) * (1.0f - expf(-ANIM_BORDA_IDA * dt));
    if (fabsf(b->x) >= fabsf(b->alvo) * 0.9f) { b->alvo = 0.0f; b->v = 0.0f; }
    return 1;
  }
  b->x = anim_mola2(&b->v, b->x, 0.0f, dt, ANIM_BORDA_VOLTA);
  if (fabsf(b->x) < 0.25f) { b->x = b->v = 0.0f; return 0; }
  return 1;
}

#endif
