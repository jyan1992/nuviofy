// CHECK SEVERAL SOURCES AT THE SAME TIME (2.0.2): the chosen source is always the
// first one that serves IN QUEUE ORDER, even if a worse one answers first. Without
// network: the fake checker sleeps what the scene says.
//
//   bash tests/fonteparalela.sh
#include "fonteparalela.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; printf("FALHOU %s:%d: ", __FILE__, __LINE__); \
  printf(__VA_ARGS__); printf("\n"); } } while (0)

#define N 8
typedef struct {
  int boa[N], ms[N];
  int tocou[N], falhou[N];
  pthread_mutex_t m;
} Cena;
static int verificar(int i, void *u) {
  Cena *c = u;
  usleep((useconds_t)c->ms[i] * 1000);
  pthread_mutex_lock(&c->m); c->tocou[i]++; pthread_mutex_unlock(&c->m);
  return c->boa[i];
}
static void falhou(int i, void *u) { Cena *c = u; pthread_mutex_lock(&c->m); c->falhou[i]++; pthread_mutex_unlock(&c->m); }
static void cena(Cena *c) { memset(c, 0, sizeof *c); pthread_mutex_init(&c->m, NULL); }
static long agora(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static int pronta(int i, void *u) { return ((const int *)u)[i]; }

// 8. `u` on the heap, freed by the LAST thread (fonteparalela_soltando).
static int soltos;
static void soltarCena(void *u) {
  Cena *c = u;
  pthread_mutex_lock(&c->m); soltos++; pthread_mutex_unlock(&c->m);
  pthread_mutex_destroy(&c->m);
  free(c);
}

int main(void) {
  int fila[8] = { 0, 1, 2, 3, 4, 5, 6, 7 }, tocadas, r;
  long t0;
  Cena c;

  // 1. The worse one answers first, but the best one also serves: the best wins.
  cena(&c); c.boa[0] = 1; c.ms[0] = 80; c.boa[1] = 1; c.ms[1] = 5; c.boa[2] = 1; c.ms[2] = 5;
  r = fonteparalela(fila, 8, 3, verificar, falhou, &c, &tocadas, 0);
  CONFERE(r == 0, "a primeira da fila que serve ganha, mesmo lenta (r=%d)", r);
  CONFERE(tocadas == 3, "so as 3 primeiras comecam (%d)", tocadas);
  usleep(150000);
  CONFERE(c.tocou[3] == 0 && c.tocou[4] == 0, "nenhuma alem das 3 e conferida");

  // 2. A primeira morre rapido, a segunda serve: devolve sem esperar a terceira lenta.
  cena(&c); c.boa[0] = 0; c.ms[0] = 5; c.boa[1] = 1; c.ms[1] = 20; c.boa[2] = 1; c.ms[2] = 600;
  t0 = agora();
  r = fonteparalela(fila, 8, 3, verificar, falhou, &c, &tocadas, 0);
  CONFERE(r == 1, "segue para a segunda (r=%d)", r);
  CONFERE(agora() - t0 < 400, "nao espera a terceira (%ld ms)", agora() - t0);
  usleep(50000);
  CONFERE(c.falhou[0] == 1 && c.falhou[1] == 0, "so a reprovada vai para falhou");
  usleep(700000);   // a terceira termina sozinha, sem tocar em memoria liberada

  // 3. None of the 3 serves: -1, and all went to failed.
  cena(&c); c.ms[0] = 5; c.ms[1] = 10; c.ms[2] = 15;
  r = fonteparalela(fila, 8, 3, verificar, falhou, &c, &tocadas, 0);
  CONFERE(r == -1, "nenhuma serve (r=%d)", r);
  usleep(50000);
  CONFERE(c.falhou[0] == 1 && c.falhou[1] == 1 && c.falhou[2] == 1, "as tres reprovadas");

  // 4. Queue of 2: only 2 threads. Queue of 1: one.
  cena(&c); c.boa[0] = 0; c.boa[1] = 1;
  r = fonteparalela(fila, 2, 3, verificar, falhou, &c, &tocadas, 0);
  CONFERE(r == 1 && tocadas == 2, "k limitado a n (r=%d tocadas=%d)", r, tocadas);
  cena(&c); c.boa[0] = 1;
  r = fonteparalela(fila, 1, 3, verificar, falhou, &c, &tocadas, 0);
  CONFERE(r == 0 && tocadas == 1, "uma so");
  CONFERE(fonteparalela(fila, 0, 3, verificar, falhou, &c, &tocadas, 0) == -1 && tocadas == 0, "fila vazia");

  // 5. Queue that does not start at 0 (the display order): returns the queue index, not the position.
  { int f2[3] = { 5, 2, 7 };
    cena(&c); c.boa[5] = 0; c.boa[2] = 1; c.boa[7] = 1;
    r = fonteparalela(f2, 3, 3, verificar, falhou, &c, &tocadas, 0);
    CONFERE(r == 2, "devolve o indice da fila (r=%d)", r); }

  // 6. Deadline: one that did not answer in time counts as not serving.
  cena(&c); c.boa[0] = 1; c.ms[0] = 800;
  t0 = agora();
  r = fonteparalela(fila, 1, 1, verificar, falhou, &c, &tocadas, 100);
  CONFERE(r == -1 && agora() - t0 < 500, "prazo vencido (r=%d, %ld ms)", r, agora() - t0);
  usleep(900000);

  // 7. Only a source already in cache joins the joint check: the ready prefix of the
  // queue, at most 3. The first one not ready cuts it off; uncached continues in series.
  { int cache[8] = { 1, 1, 1, 1, 0, 0, 0, 0 }, f3[4] = { 4, 0, 1, 2 }, f4[3] = { 0, 4, 1 }, tudo[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
    CONFERE(fonteparalela_prefixo(fila, 8, 3, pronta, cache) == 3, "4 em cache: so 3 juntas");
    CONFERE(fonteparalela_prefixo(fila, 2, 3, pronta, cache) == 2, "fila curta");
    CONFERE(fonteparalela_prefixo(f3, 4, 3, pronta, cache) == 0, "primeira fora do cache: nada em paralelo");
    CONFERE(fonteparalela_prefixo(f4, 3, 3, pronta, cache) == 1, "uncached no meio corta o prefixo (a seguinte nao pula a fila)");
    CONFERE(fonteparalela_prefixo(fila, 8, 9, pronta, tudo) == FONTEPARALELA_MAX, "teto FONTEPARALELA_MAX"); }

  // 8. The function returns with the first one that serves, but the second one is still
  // checked and still uses `u`. With u on the caller's stack (what streams.c used to do),
  // the thread read and wrote into a dismantled frame. soltarU must come only after the
  // last thread, and once. With SANITIZE=1, a free too early becomes
  // heap-use-after-free right here.
  { Cena *h = malloc(sizeof *h);
    cena(h); h->boa[0] = 1; h->boa[1] = 1; h->ms[1] = 300;
    soltos = 0;
    r = fonteparalela_soltando(fila, 2, 2, verificar, falhou, h, &tocadas, 0, soltarCena);
    CONFERE(r == 0 && soltos == 0, "volta com a primeira e nao solta u com fio no ar (r=%d soltos=%d)", r, soltos);
    usleep(600000);
    CONFERE(soltos == 1, "u solto uma vez, depois do ultimo fio (soltos=%d)", soltos);
    soltos = 0;
    r = fonteparalela_soltando(fila, 0, 2, verificar, falhou, NULL, &tocadas, 0, NULL);
    CONFERE(r == -1, "fila vazia sem soltarU"); }

  if (falhas) { printf("fonteparalela: %d falha(s)\n", falhas); return 1; }
  printf("fonteparalela: ok\n");
  return 0;
}
