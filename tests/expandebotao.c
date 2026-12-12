// The "Watch from the start" button on the detail page (grouped mode) opens the pill and
// only then shows the label. Owner's rule: the text must NOT come in cut off by the
// growing width, "the text is kind of being written on the fly". Here it is the rule of
// anim_expande (src/anim.h): the label is 0 while the width has not reached the end;
// on close, the label leaves before the width shrinks. The drawing of the WHOLE label
// (txt_linha, without txt_linha_corta) is checked by the .sh in the detail.c code.
#include <assert.h>
#include <stdio.h>
#include "../src/anim.h"

// Um quadro de TV: 60 fps.
#define DT 0.016f

static void passo(float *larg, float *rot, float alvo, int n) {
  for (int i = 0; i < n; i++)
    anim_expande(larg, rot, alvo, DT, 160.0f, 120.0f);
}

int main(void) {
  // OPEN: the label is 0 while the width has not reached the end.
  float larg = 0.0f, rot = 0.0f;
  int rotuloViuLarguraMenor = 0, larguraAntesDoRotulo = 0;
  for (int q = 0; q < 40 && (larg < 1.0f || rot < 1.0f); q++) {
    anim_expande(&larg, &rot, 1.0f, DT, 160.0f, 120.0f);
    if (rot > 0.0f) {
      if (larg < 1.0f) rotuloViuLarguraMenor = 1;
      if (!larguraAntesDoRotulo) larguraAntesDoRotulo = q + 1;
    }
  }
  assert(!rotuloViuLarguraMenor);            // rotulo 0 com largura < final
  assert(larg == 1.0f && rot == 1.0f);       // chegou aos dois
  // The width ends before the label: ~160 ms (~10 frames) against 160+120.
  assert(larguraAntesDoRotulo >= 10 && larguraAntesDoRotulo <= 12);

  // CLOSE: the label leaves first; the width only shrinks once the label is already gone.
  int larguraEncolheuComRotulo = 0, larguraPrimeiroQuadro = -1;
  for (int q = 0; q < 40 && (larg > 0.0f || rot > 0.0f); q++) {
    anim_expande(&larg, &rot, 0.0f, DT, 160.0f, 120.0f);
    if (rot > 0.0f && larg < 1.0f) larguraEncolheuComRotulo = 1;
    if (larg < 1.0f && larguraPrimeiroQuadro < 0) larguraPrimeiroQuadro = q + 1;
  }
  assert(!larguraEncolheuComRotulo);
  assert(larg == 0.0f && rot == 0.0f);
  assert(larguraPrimeiroQuadro >= 8);        // ~120 ms of label before the width

  // INTERRUPTION 1: close halfway through the label and reopen. The width was already at
  // the end and STAYS there; the label goes back up from where it stopped.
  larg = 1.0f; rot = 1.0f;
  passo(&larg, &rot, 0.0f, 4);               // label midway through the fade (~0.47)
  assert(larg == 1.0f && rot > 0.3f && rot < 1.0f);
  passo(&larg, &rot, 1.0f, 12);
  assert(larg == 1.0f && rot == 1.0f);

  // INTERRUPTION 2: reopen midway through the width. The label stays at 0.
  larg = 0.5f; rot = 0.0f;
  passo(&larg, &rot, 0.0f, 3);
  assert(larg < 0.5f + 0.01f && larg > 0.0f && rot == 0.0f);
  passo(&larg, &rot, 1.0f, 20);
  assert(larg == 1.0f && rot == 1.0f);

  // REDUCED MOTION: straight to the target, no interpolation.
  anim_politica_reduzida = 1;
  larg = 0.0f; rot = 0.0f;
  anim_expande(&larg, &rot, 1.0f, DT, 160.0f, 120.0f);
  assert(larg == 1.0f && rot == 1.0f);
  anim_expande(&larg, &rot, 0.0f, DT, 160.0f, 120.0f);
  assert(larg == 0.0f && rot == 0.0f);
  anim_politica_reduzida = 0;

  puts("ok #205: expanding pill shows the label only at full width, unclipped");
  return 0;
}
