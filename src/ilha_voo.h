// Cheap geometry of the flight from the frame to the mini cover. Shared with the
// limits/timing regression; no drawing or texture state here.
//
// CURVE: critically damped spring (response ~0.5 s, the default of Apple's
// transitions), evaluated in closed form by the clock and not summed by dt: a
// late frame does not turn into a jump, it just skips to where the spring would be.
// Starts still (no jolt), decelerates until it lands without overshooting the target.
// Normalized to be exactly 1 at NV_ILHA_VOO_MS (the spring's leftover there is
// 1.5% of the path; without normalizing, the end would be a ~6 px step).
//
// SHAPE: the frame keeps its SOURCE PROPORTION (that of the video, 16:9 or 2.39:1)
// shrinking; only in the last third does the rectangle change from the video's
// proportion to the cover's, and whoever draws uses forced cover (crops, never stretches).
#ifndef NV_ILHA_VOO_H
#define NV_ILHA_VOO_H
#include "gfx.h"
#include <math.h>

#define NV_ILHA_VOO_MS 560u
#define NV_ILHA_VOO_W  11.0f    // rad/s; 2*pi/11 = resposta de ~0,57 s
#define NV_ILHA_PULSO_MS 320u   // the pill "receives" the frame after landing

static inline float ilha_voo_fracao(unsigned decorrido) {
  float t, T, x, xT;
  if (decorrido >= NV_ILHA_VOO_MS) return 1.0f;
  t = (float)decorrido / 1000.0f;
  T = (float)NV_ILHA_VOO_MS / 1000.0f;
  x = 1.0f - (1.0f + NV_ILHA_VOO_W * t) * expf(-NV_ILHA_VOO_W * t);
  xT = 1.0f - (1.0f + NV_ILHA_VOO_W * T) * expf(-NV_ILHA_VOO_W * T);
  x /= xT;
  return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
}

static inline float ilha_voo_suave(float a, float b, float x) {
  float t = (x - a) / (b - a);
  t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  return t * t * (3.0f - 2.0f * t);
}

// `de` = where the frame was on screen (the video rectangle; full screen in the
// still). `asp` = image proportion (<= 0: that of `de`).
static inline GfxRect ilha_voo_rect_de(GfxRect de, float asp, GfxRect alvo, float t, float *f) {
  float u = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  float aDe = asp > 0.05f ? asp : (de.h > 1.0f ? de.w / de.h : 1.7777778f);
  float aAlvo = alvo.h > 1.0f ? alvo.w / alvo.h : 1.0f;
  float m = ilha_voo_suave(0.62f, 1.0f, u);
  // Proportion on a logarithmic scale: the 16:9 -> 2:3 change does not "rush" at the end.
  float a = expf(logf(aDe) + (logf(aAlvo) - logf(aDe)) * m);
  // The starting height is that of the frame in its proportion inside `de`.
  float h0 = de.w / de.h > aDe ? de.h : de.w / aDe;
  float h = h0 + (alvo.h - h0) * u, w = h * a;
  float cx = de.x + de.w * .5f + (alvo.x + alvo.w * .5f - de.x - de.w * .5f) * u;
  float cy = de.y + de.h * .5f + (alvo.y + alvo.h * .5f - de.y - de.h * .5f) * u;
  if (u >= 1.0f) { w = alvo.w; h = alvo.h; }
  *f = u;
  return (GfxRect){cx - w * .5f, cy - h * .5f, w, h};
}

static inline GfxRect ilha_voo_rect(GfxRect alvo, float t, float W0, float H0, float *f) {
  return ilha_voo_rect_de((GfxRect){0, 0, W0, H0}, W0 / H0, alvo, t, f);
}

// Pill scale after landing: rises ~6% and settles, with no bounce below 1.
static inline float ilha_voo_pulso(unsigned desdePouso) {
  float s;
  if (desdePouso >= NV_ILHA_PULSO_MS) return 1.0f;
  s = (float)desdePouso / (float)NV_ILHA_PULSO_MS;
  return 1.0f + 0.06f * sinf(3.14159265f * s) * (1.0f - s * 0.35f);
}

// HOME LOAD SILENCE DURING THE FLIGHT (owner request, 03/10: "when a movie closes the
// movie animation going to the island breaks because the continue watching row loads").
// The activity has priority over the card in the pill (ilha.c), so "Carregando fileiras…"
// in the middle of the flight changes the pill's shape and the frame lands on a cover
// that is not there (tests/ilha_voo_cw.sh: 428 px of pill at landing against 543 for
// the card). Whoever feeds the island with the load (app.c) asks here: it stays quiet
// while flying and for NV_ILHA_VOO_SILENCIO_MS after landing (so the pulse and the card settle).
#define NV_ILHA_VOO_SILENCIO_MS 1200u
typedef struct { int voava; unsigned pousou; } IlhaVooSilencio;
static inline int ilha_voo_silencio(IlhaVooSilencio *s, int voando, unsigned agora) {
  if (voando) { s->voava = 1; s->pousou = 0; return 1; }
  if (s->voava) { s->voava = 0; s->pousou = agora ? agora : 1u; }
  if (s->pousou && agora - s->pousou < NV_ILHA_VOO_SILENCIO_MS) return 1;
  s->pousou = 0;
  return 0;
}
#endif
