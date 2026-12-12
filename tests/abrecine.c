// CINEMA OPENING (#205): the rule of the premium opening screen, no GL.
//  - Cinema default; the Detailed setting opens straight on the card;
//  - Up/Down on Cinema shows the Detailed (only during the opening);
//  - the delay line only after ABRECINE_DEMORA_MS;
//  - the crossfade only starts with the first real frame (the .tpk/LG hole);
//  - reduced animations: the artwork's pullback and exit without the spring.
#include "abrecine.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  AbreCine a;
  Uint32 t = 1000;
  float dt = 1.0f / 60.0f;
  int i;

  // Cinema default: opening, the cinema screen covers, no delay line.
  memset(&a, 0, sizeof a);
  abrecine_passo(&a, 1, 0, 0, t, dt, 0);
  assert(abrecine_cinema(&a) && a.veu == 1.0f && a.foco < 0.2f);
  assert(!abrecine_demorando(&a, t + ABRECINE_DEMORA_MS - 1));
  assert(abrecine_demorando(&a, t + ABRECINE_DEMORA_MS));
  // The artwork's pullback nears the end in ~1.5 s.
  for (i = 0; i < 90; i++) abrecine_passo(&a, 1, 0, 0, t + 16u * i, dt, 0);
  assert(a.foco > 0.95f);

  // Key: Up turns it into Detailed; any other key does not.
  assert(!abrecine_tecla(&a, SDLK_RETURN) && abrecine_cinema(&a));
  assert(abrecine_tecla(&a, SDLK_UP) && !abrecine_cinema(&a));
  assert(!abrecine_tecla(&a, SDLK_DOWN));   // already Detailed: the key belongs to the card

  // A new opening returns to the default (Cinema), and Down also toggles.
  abrecine_passo(&a, 0, 1, 0, t, dt, 0);
  abrecine_passo(&a, 1, 0, 0, t + 5000, dt, 0);
  assert(abrecine_cinema(&a) && a.desde == t + 5000 && a.foco < 0.2f);
  assert(abrecine_tecla(&a, SDLK_DOWN) && a.detalhada);

  // Ajuste Detalhada: nasce detalhada, nada de cinema.
  memset(&a, 0, sizeof a);
  abrecine_passo(&a, 1, 0, 1, t, dt, 0);
  assert(!abrecine_cinema(&a) && a.detalhada);

  // Crossfade: without a real frame the screen holds the whole time, for however long it takes.
  memset(&a, 0, sizeof a);
  abrecine_passo(&a, 1, 0, 0, t, dt, 0);
  for (i = 0; i < 240; i++) abrecine_passo(&a, 0, 0, 0, t + 16u * i, dt, 0);
  assert(a.veu == 1.0f && abrecine_cinema(&a));   // 3,8 s sem quadro: segura
  assert(!abrecine_tecla(&a, SDLK_UP));   // a abertura acabou: a tecla e do player
  // Primeiro quadro: o veu cai aos poucos (crossfade), nao num corte.
  abrecine_passo(&a, 0, 1, 0, t, dt, 0);
  assert(a.veu > 0.5f && a.veu < 1.0f);
  for (i = 0; i < 120; i++) abrecine_passo(&a, 0, 1, 0, t + 16u * i, dt, 0);
  assert(a.veu == 0.0f && !abrecine_cinema(&a));
  // No frame ever (audio only, silent host): releases at the cap, does not stay on the artwork.
  memset(&a, 0, sizeof a);
  abrecine_passo(&a, 1, 0, 0, t, dt, 0);
  abrecine_passo(&a, 0, 0, 0, t + 100, dt, 0);
  abrecine_passo(&a, 0, 0, 0, t + 100 + ABRECINE_SEGURA_MS - 1, dt, 0);
  assert(a.veu == 1.0f);
  abrecine_passo(&a, 0, 0, 0, t + 100 + ABRECINE_SEGURA_MS, dt, 0);
  assert(a.veu < 1.0f);

  // Reduced animations: pulls back at once and exits in a cut, still with the image only.
  memset(&a, 0, sizeof a);
  abrecine_passo(&a, 1, 0, 0, t, dt, 1);
  assert(a.foco == 1.0f);
  abrecine_passo(&a, 0, 0, 0, t, dt, 1);
  assert(a.veu == 1.0f);
  abrecine_passo(&a, 0, 1, 0, t, dt, 1);
  assert(a.veu == 0.0f);

  // Linha de estado: resolvendo ate a URL chegar, depois carregando o video.
  assert(abrecine_etapa(1) == ABRECINE_RESOLVENDO);
  assert(abrecine_etapa(0) == ABRECINE_CARREGANDO);

  // OSD silent: from the opening until the first key with the source open, also in a DV
  // that starts paused (the opening ends and nobody presses anything).
  memset(&a, 0, sizeof a);
  abrecine_passo(&a, 1, 0, 0, t, dt, 0);
  assert(abrecine_osd_calado(&a));
  abrecine_acordou(&a, 1);                       // key with the source opening: does not count
  assert(abrecine_osd_calado(&a));
  abrecine_passo(&a, 0, 0, 0, t + 100, dt, 0);   // fonte aberta, DV pausado, sem imagem
  assert(abrecine_osd_calado(&a));
  abrecine_passo(&a, 0, 1, 0, t + 200, dt, 0);   // first frame: smooth, still without OSD
  for (i = 0; i < 120; i++) abrecine_passo(&a, 0, 1, 0, t + 16u * i, dt, 0);
  assert(!abrecine_cinema(&a) && abrecine_osd_calado(&a));
  abrecine_acordou(&a, 0);                       // OK/setas: o OSD aparece
  assert(!abrecine_osd_calado(&a));
  abrecine_passo(&a, 0, 1, 0, t, dt, 0);         // and it stays (only a new opening silences it again)
  assert(!abrecine_osd_calado(&a));
  abrecine_passo(&a, 1, 0, 0, t + 9000, dt, 0);
  assert(abrecine_osd_calado(&a));

  puts("PASS: abrecine: padrao Cinema, tecla, demora, crossfade so com quadro real e OSD calado ate a tecla");
  return 0;
}
