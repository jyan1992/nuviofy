// Ver plrguia.h.
#include "plrguia.h"
#include "parental.h"
#include "ajustes.h"
#include "anim.h"
#include "idioma.h"
#include "text.h"
#include "gfx.h"
#include "layout.h"
#define NV_ESCALA_TELA   // draws on the virtual screen (escala.h)
#include "escala.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// Measures of NuvioTV ARC (ParentalGuideOverlay.kt) in 1080p pixels, a
// bit larger: the owner finds the player's letters small (01/12).
// Casa (2026-12-15): 40 instead of 64, and 8 s of reading instead of 5 (asked by the owner).
#define PG_X        40.0f
#define PG_Y        56.0f
#define PG_LINHA_W   6.0f
#define PG_LISTA_X  20.0f   // da barra ate o texto
#define PG_ITEM_H   42.0f
#define PG_GAP       6.0f
#define PG_SEP      10.0f   // on each side of the " · "

// StaggeredOverlayTimeline.kt, em segundos. So as transicoes; a espera e
// tempo real.
#define T_CONT_IN   0.30f
#define T_LIN_IN    0.40f
#define T_ITEM_IN   0.20f
#define T_ITEM_OUT  0.15f
#define T_LIN_OUT   0.30f
#define T_CONT_OUT  0.20f
#define T_ESPERA    8.00f

static float mostrado(int n)  { return T_CONT_IN + T_LIN_IN + n * (0.08f + T_ITEM_IN); }
static float fimEspera(int n) { return mostrado(n) + T_ESPERA; }
static float linSai(int n)    { return fimEspera(n) + n * (0.06f + T_ITEM_OUT) + 0.10f; }
static float contSai(int n)   { return linSai(n) + T_LIN_OUT + 0.20f; }

float plrguia_total(void) {
  int n = parental_n();
  return n > 0 ? contSai(n) + T_CONT_OUT : 0.0f;
}

// Entra de 0 a 1 em [ini, ini+dur] e volta a 0 em [sai, sai+durSai].
static float fase(float t, float ini, float dur, float sai, float durSai) {
  if (t < sai) return t < ini ? 0.0f : anim_saida((t - ini) / dur);
  return 1.0f - anim_saida((t - sai) / durSai);
}

void plrguia_pedir(float tg, float osd, const char *classificacao) {
  int i, n = parental_n();
  float cont, lin, h, ar, ag, ab;
  (void)classificacao;
  if (n < 1) return;
  if (n > PG_MAX) n = PG_MAX;
  cont = fase(tg, 0.0f, T_CONT_IN, contSai(n), T_CONT_OUT);
  // With the controls on screen, the top corner and the format row: the guide
  // gives way and comes back when they disappear, without stopping its own clock.
  cont *= 1.0f - anim_clamp(osd, 0.0f, 1.0f);
  if (cont <= 0.004f) return;
  lin = fase(tg, T_CONT_IN, T_LIN_IN, linSai(n), T_LIN_OUT);
  h = n * PG_ITEM_H + (n - 1) * PG_GAP;
  // Casa (05/12/2026): bar always red (#E50914) and no faded veil in the
  // corner, which looked like a dirty rectangle; a tight shadow under each
  // line of text replaces it.
  ar = 229 / 255.0f; ag = 9 / 255.0f; ab = 20 / 255.0f;
  ESCALA_INI();
  if (lin > 0.004f)
    gfx_cor((GfxRect){ PG_X, PG_Y, PG_LINHA_W, h * lin },   // raio em fracao da ALTURA (3 px)
            PG_LINHA_W * 0.5f / fmaxf(h * lin, PG_LINHA_W), ar, ag, ab, cont);
  for (i = 0; i < n; i++) {
    float ini = T_CONT_IN + T_LIN_IN + 0.08f + i * (0.08f + T_ITEM_IN);
    float sai = fimEspera(n) + 0.06f + (n - 1 - i) * (0.06f + T_ITEM_OUT);
    float a = cont * fase(tg, ini, T_ITEM_IN, sai, T_ITEM_OUT);
    float x = PG_X + PG_LINHA_W + PG_LISTA_X, y = PG_Y + i * (PG_ITEM_H + PG_GAP);
    TxtLinha lr, ls, lg;
    if (a <= 0.004f) continue;
    lr = txt_linha(TXT_ILHA_NOME, i18n(parental_rotulo(i)), 255, 255, 255, 235);
    ls = txt_linha(TXT_ILHA_CORPO, "\xc2\xb7", 255, 255, 255, 140);   // o texto apara espacos: a folga vai em PG_SEP
    lg = txt_linha(TXT_ILHA_CORPO, i18n(parental_gravidade(i)), 255, 255, 255, 190);
    { TxtLinha sr = txt_linha(TXT_ILHA_NOME, i18n(parental_rotulo(i)), 0, 0, 0, 255);
      TxtLinha sg = txt_linha(TXT_ILHA_CORPO, i18n(parental_gravidade(i)), 0, 0, 0, 255);
      float xs = x + (float)lr.w + PG_SEP + (float)ls.w + PG_SEP;
      txt_desenhar_alpha(sr, x + 2, y + (PG_ITEM_H - (float)sr.h) * 0.5f + 2, 0.55f * a);
      txt_desenhar_alpha(sg, xs + 2, y + (PG_ITEM_H - (float)sg.h) * 0.5f + 2, 0.55f * a); }
    txt_desenhar_alpha(lr, x, y + (PG_ITEM_H - (float)lr.h) * 0.5f, a);
    x += (float)lr.w + PG_SEP;
    txt_desenhar_alpha(ls, x, y + (PG_ITEM_H - (float)ls.h) * 0.5f, a);
    x += (float)ls.w + PG_SEP;
    txt_desenhar_alpha(lg, x, y + (PG_ITEM_H - (float)lg.h) * 0.5f, a);
  }
  ESCALA_FIM();
}
