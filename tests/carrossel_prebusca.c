// The carousel's neighbours already have meta/episode list BEFORE the focus arrives, and
// going back to a title already seen in the session requests nothing new.
//
// C9 of the owner, 2.0.3 (build e5b54bc4): "[carrossel] titulo N/12" was followed by
// "[meta] series/tt...: catalogo do Nuvio" and "[desc] ... in N episodes", everything
// requested on ARRIVAL, with no pre-fetch of the neighbours. (2.0.2 did the same: app.c
// requested on arrival and looked no further ahead; this is not a regression.)
// Before the fix, checks 1 and 3 fail.
//
// Includes detail.c to arm the carousel directly (without the home in Dynamic).
#include "catalogo.h"
#include "descoberta.h"
#include "home.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../src/detail.c"

#define NT 6

static CatItem fazItem(const char *imdb, const char *titulo, const char *tipo) {
  CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "%s", imdb);
  snprintf(c.titulo, sizeof c.titulo, "%s", titulo);
  snprintf(c.tipo, sizeof c.tipo, "%s", tipo);
  return c;
}

static void quadros(int n) {
  int i;
  for (i = 0; i < n; i++) detail_atualizar(0.016f, SDL_GetTicks());
}

// Waits for the episodes thread to let go (network with no reply for these ids).
static void espera(void) {
  int k, i, vivo;
  for (k = 0; k < 800; k++) {
    vivo = 0;
    for (i = 0; i < NT; i++) if (desc_episodios_carregando(i)) vivo = 1;
    if (!vivo) return;
    quadros(1);
    SDL_Delay(25);
  }
}

static void publica(int i) {
  CatEp e[3];
  int k;
  memset(e, 0, sizeof e);
  for (k = 0; k < 3; k++) { e[k].temporada = 1; e[k].episodio = k + 1; }
  cat_definir_episodios(i, e, 3);
}

int main(void) {
  CatItem v[NT];
  HomeItem hi;
  int i, falhas = 0;
  for (i = 0; i < NT; i++) {
    char id[24], nome[24];
    snprintf(id, sizeof id, "tt99999%02d", i);
    snprintf(nome, sizeof nome, "Serie %d", i);
    v[i] = fazItem(id, nome, "series");
  }
  cat_definir_tudo(v, NT, NULL, 0);

  // Opens series 0 and arms the carousel by hand: row 0..5, position 0.
  memset(&hi, 0, sizeof hi);
  hi.indice = 0;
  detail_abrir(&hi);
  carro = 1; carN = NT; carPos = carAplicado = 0; cartao = 1.0f; carOff = 0.0f;
  for (i = 0; i < NT; i++) carIdx[i] = i;
  quadros(1);
  espera();
  publica(0);
  quadros(5);

  // 1) STOPPED ON TITLE 0, THE NEIGHBOUR ON THE RIGHT HAS ALREADY BEEN REQUESTED.
  if (!desc_episodios_carregando(1)) {
    printf("FALHA 1: vizinho +1 do carrossel nao foi pre-buscado\n");
    falhas++;
  } else printf("ok 1: vizinho +1 pre-buscado\n");
  espera();
  publica(1);

  // 2) ARRIVES AT TITLE 1: nothing to request for it (it is already ready).
  carPasso(1);
  carOff = 1.0f;
  quadros(3);
  if (desc_episodios_carregando(1)) {
    printf("FALHA 2: chegou a um vizinho ja pronto e pediu de novo\n");
    falhas++;
  } else printf("ok 2: chegada ao vizinho pronto nao pede nada\n");

  // 3) FROM TITLE 1 THE NEXT ONE (2) HAS ALREADY BEEN REQUESTED.
  if (!desc_episodios_carregando(2)) {
    printf("FALHA 3: vizinho +1 do titulo 1 nao foi pre-buscado\n");
    falhas++;
  } else printf("ok 3: vizinho +1 do titulo 1 pre-buscado\n");
  espera();
  publica(2);

  // 4) BACK TO 0 (ALREADY SEEN): no new request, from anyone.
  carPasso(-1);
  carOff = 0.0f;
  quadros(10);
  for (i = 0; i < NT; i++)
    if (desc_episodios_carregando(i) && i != 3) {
      printf("FALHA 4: voltar a titulo visto pediu a lista de %d\n", i);
      falhas++;
    }
  if (!falhas) printf("ok 4: voltar a titulo visto nao pede nada\n");
  printf(falhas ? "FALHOU\n" : "FIM\n");
  fflush(stdout);
  _exit(falhas ? 1 : 0);
}
