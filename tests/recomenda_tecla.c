// A recommendation that ARRIVES must not eat the key of whoever is navigating.
//
//   bash tests/recomenda_tecla.sh
//
// Before: app.c called recomenda_mostrar_se_houver() on every frame with the home screen
// standing and, when "[recomenda] N nova(s)" arrived, the card opened RIGHT THEN over the
// home; app_evento delivered every key to recomenda_evento, which only accepted OK and Back.
// The arrows of whoever was scrolling the row were discarded.
//
// This test does what app.c does: with a new recommendation in the cache, it runs the
// per-frame hook and then delivers the key through the same door of app_evento
// (recomenda_tecla). If the card took the key, the home did not receive it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NV_REC_URL "http://127.0.0.1:8799"
#include "../src/recomenda.c"

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHOU: " __VA_ARGS__); printf("\n"); } } while (0)

static SDL_Event tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  return e;
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  SDL_Event e;
  int i;
  if (!dir || !dir[0]) { printf("recomenda_tecla: NUVIO_DADOS ausente\n"); return 2; }
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) { printf("recomenda_tecla: dados_dir diferente\n"); return 2; }
  if (!mtx) mtx = SDL_CreateMutex();

  // A new (unseen) recommendation has just arrived.
  memset(itens, 0, sizeof itens);
  itens[0].id = 9001;
  itens[0].visto = 0;
  snprintf(itens[0].imdb, sizeof itens[0].imdb, "tt0111161");
  snprintf(itens[0].titulo, sizeof itens[0].titulo, "Um Sonho de Liberdade");
  snprintf(itens[0].deNome, sizeof itens[0].deNome, "Ana");
  nItens = 1;
  CONFERE(recomenda_n_novas() == 1, "a recomendacao devia contar como nova (%d)", recomenda_n_novas());

  // Several frames with the home standing, and an arrow in the middle: it has to arrive.
  for (i = 0; i < 5; i++) recomenda_mostrar_se_houver();
  e = tecla(SDLK_RIGHT);
  CONFERE(!recomenda_aberta(), "a chegada de uma recomendacao nao pode abrir modal sozinha");
  CONFERE(!recomenda_tecla(&e), "a seta DIREITA foi comida pelo cartao de recomendacao");
  e = tecla(SDLK_DOWN);
  CONFERE(!recomenda_tecla(&e), "a seta BAIXO foi comida pelo cartao de recomendacao");
  e = tecla(SDLK_RETURN);
  CONFERE(!recomenda_tecla(&e), "o OK da home foi comido pelo cartao de recomendacao");

  // The card still exists for whoever opens it on purpose (the island / the Social tab): then
  // it is modal, and Back closes it.
  itens[0].visto = 0;
  cartaoAberto = 0;
  recomenda_abrir_cartao();
  CONFERE(recomenda_aberta(), "recomenda_abrir_cartao devia abrir o cartao");
  e = tecla(SDLK_LEFT);
  CONFERE(recomenda_tecla(&e), "aberto de proposito, o cartao e modal");
  e = tecla(SDLK_ESCAPE);
  CONFERE(recomenda_tecla(&e) && !recomenda_aberta(), "Voltar devia fechar o cartao");
  e = tecla(SDLK_RIGHT);
  CONFERE(!recomenda_tecla(&e), "fechado, a tecla volta para a home");

  printf(falhas ? "recomenda_tecla: %d falhas\n" : "recomenda_tecla: ok\n", falhas);
  return falhas ? 1 : 0;
}
