// Isolated test of the fiber scheduler of src/fio1.c (VIDAA --um-fio target),
// WITHOUT the rest of the app: only pthread/SDL-thread on top of cooperative fibers.
// Runs in Node (tests/fio1.sh calls `node build/tests-fio1/fio1.js`), with no
// canvas or browser: that is why the "asynchronous events" here are the Node's own
// setTimeout, in place of the fetch() that src/rede.c really uses; the waiting pattern (fire and
// poll with fio1_ceder) is exactly the same on both sides.
//
// Each check prints "PASS: ..." or "FAIL: ...". tests/fio1.sh fails the build if any line
// starts with FAIL or if the process aborts.
#include <emscripten.h>
#include <pthread.h>
#include <SDL.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "fio1.h"
#include "rede-state.h"

static int falhas = 0;
#define CHECA(cond, msg) do { \
  if (cond) printf("PASS: %s\n", msg); \
  else { printf("FAIL: %s\n", msg); falhas++; } \
} while (0)

// ------------------------------------------------ producer/consumer (2x2)
//
// Deliberately small circular queue (NFILA=4 for 100 total items): forces
// pthread_cond_wait on both sides (a full queue blocks the producer, an empty queue
// blocks the consumer), not just the happy path without contention.
#define NFILA 4
static int fila[NFILA];
static int cabeca, cauda, cheios;
static pthread_mutex_t mtxFila = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t naoVazia = PTHREAD_COND_INITIALIZER;
static pthread_cond_t naoCheia = PTHREAD_COND_INITIALIZER;
static int totalProduzido, totalConsumido;
static long somaProduzida, somaConsumida;

static void *produtor(void *arg) {
  int n = (int)(intptr_t)arg;
  for (int i = 1; i <= n; i++) {
    pthread_mutex_lock(&mtxFila);
    while (cheios == NFILA) pthread_cond_wait(&naoCheia, &mtxFila);
    fila[cauda] = i;
    cauda = (cauda + 1) % NFILA;
    cheios++;
    somaProduzida += i;
    totalProduzido++;
    pthread_cond_signal(&naoVazia);
    pthread_mutex_unlock(&mtxFila);
  }
  return NULL;
}

static void *consumidor(void *arg) {
  int n = (int)(intptr_t)arg;
  for (int i = 0; i < n; i++) {
    pthread_mutex_lock(&mtxFila);
    while (cheios == 0) pthread_cond_wait(&naoVazia, &mtxFila);
    int v = fila[cabeca];
    cabeca = (cabeca + 1) % NFILA;
    cheios--;
    somaConsumida += v;
    totalConsumido++;
    pthread_cond_broadcast(&naoCheia);
    pthread_mutex_unlock(&mtxFila);
  }
  return NULL;
}

// ------------------------------------------------------------- SDL_Delay

static char logSDL[4];
static int logSDLN;

static int sdlFuncA(void *d) { (void)d; SDL_Delay(30); logSDL[logSDLN++] = 'A'; return 7; }
static int sdlFuncB(void *d) { (void)d; SDL_Delay(10); logSDL[logSDLN++] = 'B'; return 9; }

// ------------------------------------------------------- pthread_create detached

static volatile int detacadoRodou;
static void *funcaoDetacada(void *arg) {
  (void)arg;
  SDL_Delay(5);
  detacadoRodou = 1;
  return NULL;
}

// ------------------------------------------------------- cond_timedwait

static pthread_mutex_t mtxTimed = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t condTimed = PTHREAD_COND_INITIALIZER;   // ninguem sinaliza

// --------------------------------------------------- fake asynchronous "http"
//
// Same pattern as src/rede.c: a common EM_JS (not EM_ASYNC_JS) fires a
// setTimeout and returns only the id; nv_http_pronto_assinc becomes teste_async_pronto
// here. The point this test proves is that fio1_ceder() inside a fiber that
// does this polling LETS OTHER FIBERS RUN while the timer has not fired: exactly the
// property nv_http depends on so as not to block the whole frame on a single request.
EM_JS(int, teste_async_iniciar, (int ms), {
  if (!Module.testeAsyncReqs) { Module.testeAsyncReqs = {}; Module.testeAsyncId = 1; }
  var id = Module.testeAsyncId++;
  Module.testeAsyncReqs[id] = false;
  setTimeout(function () { Module.testeAsyncReqs[id] = true; }, ms);
  return id;
});
EM_JS(int, teste_async_pronto, (int id), {
  return (Module.testeAsyncReqs && Module.testeAsyncReqs[id]) ? 1 : 0;
});

static volatile int contadorConcorrente;
static volatile int esperaAsyncPronta;

static void *fibraContadora(void *arg) {
  (void)arg;
  while (!esperaAsyncPronta) { contadorConcorrente++; fio1_ceder(); }
  return NULL;
}
static void *fibraAsync(void *arg) {
  (void)arg;
  int id = teste_async_iniciar(30);
  while (!teste_async_pronto(id)) fio1_ceder();
  esperaAsyncPronta = 1;
  return NULL;
}

static pthread_key_t localKey;
static int destroyed;
static void destroyLocal(void *p) { destroyed++; free(p); }
static void *localWorker(void *arg) {
  int *value = malloc(sizeof *value);
  *value = (int)(intptr_t)arg;
  pthread_setspecific(localKey, value);
  char final[64];
  rede_teto_ptr()[0] = *value * 100;
  redeFinalDst = final;
  redeFinalTam = sizeof final;
  redeCancelLocal = value;
  fio1_ceder();
  CHECA(rede_teto_ptr()[0] == *value * 100 && redeFinalDst == final &&
        redeFinalTam == sizeof final && redeCancelLocal == value,
        "network limits, redirect buffers and cancellation remain fiber-local");
  CHECA(pthread_getspecific(localKey) == value,
        "pthread keys retain each fiber's snapshot across yield");
  return NULL;
}
static pthread_mutex_t recursive;
static int recursiveBusy;
static void *recursiveContender(void *arg) {
  (void)arg;
  int rc = pthread_mutex_trylock(&recursive);
  recursiveBusy = rc == EBUSY;
  if (!rc) pthread_mutex_unlock(&recursive);
  return NULL;
}

int main(void) {
  printf("=== tests/fio1.c: escalonador de fibras (--um-fio) ===\n");

  pthread_t localA, localB;
  pthread_key_create(&localKey, destroyLocal);
  pthread_setspecific(localKey, &destroyed);
  pthread_create(&localA, NULL, localWorker, (void *)1);
  pthread_create(&localB, NULL, localWorker, (void *)2);
  pthread_join(localA, NULL);
  pthread_join(localB, NULL);
  CHECA(pthread_getspecific(localKey) == &destroyed && destroyed == 2,
        "pthread keys isolate root and run destructors on fiber exit");
  pthread_key_delete(localKey);

  pthread_mutexattr_t recursiveAttr;
  pthread_mutexattr_init(&recursiveAttr);
  pthread_mutexattr_settype(&recursiveAttr, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&recursive, &recursiveAttr);
  pthread_mutexattr_destroy(&recursiveAttr);
  pthread_mutex_lock(&recursive);
  pthread_mutex_lock(&recursive);
  pthread_mutex_unlock(&recursive);
  pthread_t contender;
  pthread_create(&contender, NULL, recursiveContender, NULL);
  pthread_join(contender, NULL);
  CHECA(recursiveBusy, "recursive mutex remains owned after inner unlock");
  pthread_mutex_unlock(&recursive);
  CHECA(pthread_mutex_trylock(&recursive) == 0, "recursive mutex releases at depth zero");
  pthread_mutex_unlock(&recursive);
  pthread_mutex_destroy(&recursive);

  // --- produtor/consumidor: 2 produtores + 2 consumidores, fila de 4 ---
  pthread_t p0, p1, c0, c1;
  pthread_create(&p0, NULL, produtor, (void *)(intptr_t)50);
  pthread_create(&p1, NULL, produtor, (void *)(intptr_t)50);
  pthread_create(&c0, NULL, consumidor, (void *)(intptr_t)50);
  pthread_create(&c1, NULL, consumidor, (void *)(intptr_t)50);
  // pthread_join called from the ROOT (outside any fiber): exercises the branch
  // of fio1_ceder() that spins the scheduler instead of switching fibers.
  pthread_join(p0, NULL);
  pthread_join(p1, NULL);
  pthread_join(c0, NULL);
  pthread_join(c1, NULL);
  CHECA(totalProduzido == 100 && totalConsumido == 100,
       "produtor/consumidor: 100 produzidos e 100 consumidos (mutex+cond+fila cheia/vazia)");
  CHECA(somaProduzida == somaConsumida,
       "produtor/consumidor: soma produzida bate com a soma consumida (nada perdido/duplicado)");

  // --- pthread_create detached: ninguem junta, mas roda sozinho ---
  pthread_t td; pthread_attr_t atd;
  pthread_attr_init(&atd);
  pthread_attr_setdetachstate(&atd, PTHREAD_CREATE_DETACHED);
  pthread_create(&td, &atd, funcaoDetacada, NULL);
  pthread_attr_destroy(&atd);
  while (!detacadoRodou) fio1_ceder();
  CHECA(detacadoRodou, "pthread_create com PTHREAD_CREATE_DETACHED: roda ate o fim sem join");

  // --- SDL_CreateThread/SDL_Delay: order by waiting time, not by creation ---
  SDL_Thread *ta = SDL_CreateThread(sdlFuncA, "a", NULL);
  SDL_Thread *tb = SDL_CreateThread(sdlFuncB, "b", NULL);
  int statusA = 0, statusB = 0;
  SDL_WaitThread(ta, &statusA);
  SDL_WaitThread(tb, &statusB);
  CHECA(logSDLN == 2 && logSDL[0] == 'B' && logSDL[1] == 'A',
       "SDL_Delay: quem dorme menos (10ms) termina antes de quem dorme mais (30ms), apesar de criado depois");
  CHECA(statusA == 7 && statusB == 9,
       "SDL_WaitThread: devolve o retorno (int) da funcao da fibra");

  // --- pthread_cond_timedwait: expira quando ninguem sinaliza ---
  struct timespec prazo;
  clock_gettime(CLOCK_REALTIME, &prazo);
  prazo.tv_nsec += 50L * 1000000L;
  if (prazo.tv_nsec >= 1000000000L) { prazo.tv_sec++; prazo.tv_nsec -= 1000000000L; }
  pthread_mutex_lock(&mtxTimed);
  double t0 = emscripten_get_now();
  int r = pthread_cond_timedwait(&condTimed, &mtxTimed, &prazo);
  double dt = emscripten_get_now() - t0;
  pthread_mutex_unlock(&mtxTimed);
  CHECA(r == ETIMEDOUT, "pthread_cond_timedwait: devolve ETIMEDOUT quando ninguem sinaliza ate o prazo");
  CHECA(dt >= 35.0, "pthread_cond_timedwait: nao voltou muito antes do prazo pedido (~50ms)");

  // --- "http" assincrono via polling: nao trava as outras fibras ---
  pthread_t tc, taAsync;
  pthread_create(&tc, NULL, fibraContadora, NULL);
  pthread_create(&taAsync, NULL, fibraAsync, NULL);
  pthread_join(taAsync, NULL);
  pthread_join(tc, NULL);
  CHECA(contadorConcorrente > 5,
       "polling assincrono (padrao do nv_http): outra fibra roda dezenas de vezes enquanto a 1a espera");

  printf("=== %s (%d falha%s) ===\n", falhas ? "REPROVADO" : "OK", falhas, falhas == 1 ? "" : "s");
  return falhas ? 1 : 0;
}
