// ISSUE #513, request side: with "Choose the source when playing" on, a short press on the
// episode card asks for the source sheet AND LOCKS the card's episode. The sheet steals the
// keyboard focus: without the lock, the choice in it read detail_ep_foco AFTER the focus had
// already left the episode row, and the player built the target of the episode IN PROGRESS
// (ci->temporada/episodio), not of the card the person had pressed.
//
//   1. short press on the card of episode 3 (progress on 2): asks for the SHEET and locks
//      T1E3, not playback and not the episode in progress;
//   2. detail_pediu_fontes consumes the lock ONCE and clears it (without leaking into the next
//      sheet, the one for the title);
//   3. with the setting off, the same press asks for PLAYBACK and locks nothing.
//
// No window and no network: the same recipe as tests/detail_epcard.c.
#include "nvtmp.h"
#include "dados.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/detail.c"

static char dir[NVT_MAX], caminho[700];
static void gravar(const char *txt) {
  FILE *f = fopen(caminho, "w");
  assert(f);
  fputs(txt, f);
  fclose(f);
  ajustes_dir(dir);
}

static void okCurto(void) {
  SDL_Event e = {0};
  e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN;
  detail_evento(&e);
  e.type = SDL_KEYUP;
  detail_evento(&e);   // released at the same instant: short press
}

int main(void) {
  CatItem c;
  CatEp eps[4];
  int i, t, e;

  nvt_set(dir, sizeof dir, "/nuvio-detail-epfoco-XXXXXX");
  assert(mkdtemp(dir));
  assert(setenv("NUVIO_DADOS", dir, 1) == 0);
  dados_iniciar(dir);
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);

  // Series in "Continue watching": the progress points to T1E2; the person
  // pressed on the card of T1E3.
  memset(&c, 0, sizeof c);
  snprintf(c.tipo, sizeof c.tipo, "series");
  snprintf(c.titulo, sizeof c.titulo, "Série de Ensaio");
  snprintf(c.imdb, sizeof c.imdb, "tt0000513");
  c.progresso = 40; c.temporada = 1; c.episodio = 2;
  c.temporadas[0] = 1; c.nTemporadas = 1;
  cat_definir_tudo(&c, 1, NULL, 0); idx = 0;
  memset(eps, 0, sizeof eps);
  for (i = 0; i < 4; i++) {
    eps[i].temporada = 1;
    eps[i].episodio = i + 1;
    snprintf(eps[i].nome, sizeof eps[i].nome, "Episódio %d", i + 1);
  }
  cat_definir_episodios(0, eps, 4);

  // "Escolher a fonte ao reproduzir" LIGADO (V_LIGA 0).
  gravar("escolherFonteManual 0\n");
  assert(ajustes_fonte_manual());

  aberto = 1; saindo = 0; nivel = 1;
  foco.fileira = SEC_EPISODIOS; foco.coluna = 2;   // card do T1E3
  for (i = 0; i < 30; i++) detail_atualizar(1.0f / 60.0f, 1000 + i * 16);
  assert(foco.nColunas[SEC_EPISODIOS] == 4);

  // 1. Short press on T1E3: sheet, with the card's episode locked.
  okCurto();
  assert(pedFontes && !pedReproduzir);
  assert(detail_pediu_fontes());
  foco.fileira = SEC_TEMPORADAS;
  assert(detail_ep_foco(&t, &e) && t == 1 && e == 2);
  assert(detail_pediu_fontes_ep(&t, &e));
  assert(t == 1 && e == 3);

  // 2. Consumed: the second read (the title's sheet, with no card behind it)
  //    does not inherit the old lock.
  assert(!detail_pediu_fontes_ep(&t, &e) || (t == 0 && e == 0));
  t = e = 0;
  assert(!detail_pediu_fontes_ep(&t, &e));
  assert(t == 0 && e == 0);
  puts("ok: sheet request latches the card's episode, once");

  // 3. With the setting on automatic, the same press still "always plays" and
  //    locks no episode.
  gravar("escolherFonteManual 1\n");
  assert(!ajustes_fonte_manual());
  foco.fileira = SEC_EPISODIOS; foco.coluna = 2;
  okCurto();
  assert(!pedFontes && pedReproduzir);
  assert(detail_pediu_reproduzir());
  t = e = -1;
  assert(!detail_pediu_fontes_ep(&t, &e));
  assert(t == 0 && e == 0);
  puts("ok: auto mode still plays, no latch");

  puts("detail_ep_fonte_foco: episode card latches T/E into the sheet request");
  return 0;
}
