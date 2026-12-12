// Implementation of the fiber scheduler for the VIDAA --um-fio target. It only compiles with NV_UM_FIO (see fio1.h for why this file exists).
//
// GENERAL STRATEGY: each "thread" the app asks for (pthread_create or SDL_CreateThread) becomes an NvFibra: a C stack and an asyncify stack allocated on the heap (the only heap of 256 MiB fixed in this build, see the large comment in tools/tizen.sh), switched with emscripten_fiber_swap. The "main thread" is also treated as a special fiber (the RAIZ, with no allocation of its own: emscripten_fiber_init_from_current_context captures the right return point on each switch, so a single global emscripten_fiber_t is enough).
//
// MUTEX/COND ARE SPIN-AND-YIELD, NOT A WAIT QUEUE: pthread_mutex_lock that finds the owner busy just does `while (dono) fio1_ceder();`. This is safe (it does not burn real CPU: yielding switches IMMEDIATELY to another ready fiber, and the scheduler only calls back whoever was waiting when there is budget left) and much simpler than wait queues with bugs of waking the wrong fiber. It is in the same family of solution as pthread_cond_wait with polling: correct because cond_wait may wake up by mistake by definition (spurious wakeup), so a loop that rechecks the condition is always required of any correct caller.
//
// IDENTITY == POINTER: pthread_t and SDL_Thread* are the pointer to the NvFibra itself (or the constant FIO1_ID_RAIZ for "the main thread"). There is no lookup table by id because we never need one: join/detach receive back exactly the pointer that create returned.
#ifdef NV_UM_FIO

#include "fio1.h"

#include <emscripten.h>
#include <emscripten/fiber.h>
#include <pthread.h>
#include <SDL.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// DEFAULT STACKS. 256 KB of C stack / 64 KB of asyncify stack per fiber, much smaller than the 2 MB of DEFAULT_PTHREAD_STACK_SIZE of the mt/ build.
//
// WHY SMALLER AND NOT THE SAME NUMBER: in the mt/ build each pthread_create becomes a Worker whose wasm shares the SAME 256 MiB heap via SharedArrayBuffer (and that is why the comments in tizen.sh count pthread stacks as part of the heap budget). Here it is the same: the fiber stack also comes from the same fixed heap, only now with potentially 12-20 fibers alive at the same time (the same peak of simultaneous pthread_create calls that the POOL comment in tizen.sh measured). 2 MB x 20 = 40 MB of C stack alone, which would reopen the same heap pressure that comment describes. 256 KB x 20 = 5 MB, leaving much more for art and catalog.
//
// NOT MEASURED ON THE TV: this number is an estimate based on what the repo's OWN pthread_attr_setstacksize calls already explicitly ask for (mapa.c asks for 256 KB for the same reason: "the WebAssembly default is small"). Whoever passes an explicit attr (descoberta.c 2 MB, mapa.c 256 KB, diretor.c only PTHREAD_CREATE_DETACHED with no size) keeps receiving exactly what they asked for; this default only applies to pthread_create(t, NULL, ...) and to SDL_CreateThread (which never takes an explicit size in this code). An overflowed C stack here does NOT warn (same family of bug that the STACK_SIZE=8MB comment in tools/tizen.sh already describes for the main stack): if "memory access out of bounds" shows up from inside a fiber, this is where to increase it, with ASSERTIONS=1 to find which one.
#define FIO1_PILHA_C_PADRAO   (256u * 1024u)
#define FIO1_PILHA_ASY_PADRAO (64u * 1024u)

// Asyncify stack of the RAIZ (main() itself). Larger than the fibers' on purpose: with ASYNCIFY without ASYNCIFY_ONLY (required for the fibers to work at any stack depth, see tools/tizen.sh), the WHOLE call chain from main() down to wherever the frame is when it yields stays instrumented, and that entire chain is what the raiz's asyncify stack must cover at the moment of the switch. 128 KB is a conservative guess (4x a common fiber's stack); NOT MEASURED ON THE TV.
#define FIO1_PILHA_ASY_RAIZ (128u * 1024u)

// Time slice (ms) that a blocking wait ON THE MAIN THREAD (outside any fiber, for example a pthread_join called directly from the frame loop) uses to spin the scheduler before rechecking the condition. It does not need to be fine; it only exists so it does not spin in pure C without ever checking the clock again.
#define FIO1_FATIA_BLOQUEIO_MS 4.0

// How long (ms) a blocking wait on the main thread may last before it warns in the log. Blocking on the main thread is always a limitation (the browser cannot draw or process input during that time, we are still inside the uninterrupted C of a "frame"), so it is worth knowing when it happens and for how long.
#define FIO1_AVISO_BLOQUEIO_MS 100.0

typedef enum {
  FIO1_PRONTA = 0,   // na fila, esperando a vez
  FIO1_RODANDO,      // the fiber that is running C right now
  FIO1_DORMINDO,      // SDL_Delay/usleep/nanosleep; acorda por tempo
  FIO1_ZUMBI          // start_routine has finished; still waiting to be joined (or already released)
} NvEstadoFibra;

#define FIO1_KEYS 128
typedef struct { void *value; unsigned generation; } NvLocal;
static struct { int used; unsigned generation; void (*destroy)(void *); } localKeys[FIO1_KEYS];
static NvLocal rootLocals[FIO1_KEYS];

typedef struct NvFibra {
  emscripten_fiber_t ctx;
  NvLocal locals[FIO1_KEYS];
  unsigned char *pilhaC;
  unsigned char *pilhaAsy;
  void *(*fn)(void *);
  void *arg;
  void *retorno;
  NvEstadoFibra estado;
  double acordarEm;       // valid only while estado == FIO1_DORMINDO
  int destacada;          // pthread_detach / SDL_DetachThread
  struct NvFibra *prox;   // chaining: ready queue OR sleeping list (never both)
} NvFibra;

// "Main thread" (outside any fiber) as an identity distinct from NULL. NULL is reserved for "mutex unlocked". Never dereferenced as a real NvFibra, only compared by pointer equality.
#define FIO1_ID_RAIZ ((NvFibra *)1)

static emscripten_fiber_t raiz;
static unsigned char pilhaAsyRaiz[FIO1_PILHA_ASY_RAIZ];
static int raizPronta;

// The fiber running RIGHT NOW (NULL = we are on the main thread, outside any fiber). Only the scheduler writes to this variable.
static NvFibra *atual;

static NvFibra *filaProntosCabeca, *filaProntosCauda;
static NvFibra *listaDormindo;

static NvFibra *fio1_quem_sou_eu(void) { return atual ? atual : FIO1_ID_RAIZ; }

int fio1_em_fibra(void) { return atual != NULL; }

double fio1_agora(void) { return emscripten_get_now(); }

static void enfileirarPronta(NvFibra *f) {
  f->estado = FIO1_PRONTA;
  f->prox = NULL;
  if (filaProntosCauda) filaProntosCauda->prox = f; else filaProntosCabeca = f;
  filaProntosCauda = f;
}

static NvFibra *tirarPrimeiraPronta(void) {
  NvFibra *f = filaProntosCabeca;
  if (f) { filaProntosCabeca = f->prox; if (!filaProntosCabeca) filaProntosCauda = NULL; f->prox = NULL; }
  return f;
}

static void colocarParaDormir(NvFibra *f, double acordarEm) {
  f->estado = FIO1_DORMINDO;
  f->acordarEm = acordarEm;
  f->prox = listaDormindo;
  listaDormindo = f;
}

// Scans whoever is sleeping and returns to the ready queue whoever has passed their time. A small list (dozens of fibers at peak), so a linear scan on each call is simpler than a priority queue and has not shown up as a cost in any measurement in this project.
static void acordarDormentes(void) {
  double agora = fio1_agora();
  NvFibra **p = &listaDormindo;
  while (*p) {
    NvFibra *f = *p;
    if (agora >= f->acordarEm) { *p = f->prox; enfileirarPronta(f); }
    else p = &f->prox;
  }
}

static void liberarFibra(NvFibra *f) {
  free(f->pilhaC);
  free(f->pilhaAsy);
  free(f);
}

static NvLocal *localValues(void) { return atual ? atual->locals : rootLocals; }

int __wrap_pthread_key_create(pthread_key_t *key, void (*destroy)(void *)) {
  for (unsigned i = 0; i < FIO1_KEYS; i++) {
    if (localKeys[i].used) continue;
    localKeys[i].used = 1;
    localKeys[i].generation++;
    localKeys[i].destroy = destroy;
    *key = i;
    return 0;
  }
  return EAGAIN;
}
int __wrap_pthread_key_delete(pthread_key_t key) {
  if (key >= FIO1_KEYS || !localKeys[key].used) return EINVAL;
  localKeys[key].used = 0;
  return 0;
}
void *__wrap_pthread_getspecific(pthread_key_t key) {
  if (key >= FIO1_KEYS || !localKeys[key].used) return NULL;
  NvLocal *v = &localValues()[key];
  return v->generation == localKeys[key].generation ? v->value : NULL;
}
int __wrap_pthread_setspecific(pthread_key_t key, const void *value) {
  if (key >= FIO1_KEYS || !localKeys[key].used) return EINVAL;
  localValues()[key] = (NvLocal){(void *)value, localKeys[key].generation};
  return 0;
}
static void destroyLocals(void) {
  for (int pass = 0; pass < 4; pass++) {
    for (unsigned i = 0; i < FIO1_KEYS; i++) {
      void *value = __wrap_pthread_getspecific(i);
      if (!value || !localKeys[i].destroy) continue;
      __wrap_pthread_setspecific(i, NULL);
      localKeys[i].destroy(value);
    }
  }
}

// Entry point of EVERY new fiber (called by emscripten_fiber_init the first time the scheduler switches to it). When it finishes, the original function cannot simply "return", because the Emscripten fiber has nowhere to go back to by itself, so we stay "parked", switching back to whoever called us, forever. The scheduler never puts us to run again because the ZOMBIE state only enters the queue when someone reaps it with join (and even then we only remove it, we never re-enqueue it).
static void fio1_trampolim(void *arg) {
  NvFibra *f = (NvFibra *)arg;
  f->retorno = f->fn(f->arg);
  destroyLocals();
  f->estado = FIO1_ZUMBI;
  for (;;) emscripten_fiber_swap(&f->ctx, &raiz);
}

// C STACK ALIGNED TO 16, not malloc(). Emscripten's malloc only guarantees 8, and emscripten_fiber_init uses the top (stack + size) as it comes. The compiler assumes the stack pointer is 16-aligned and turns `+ 8` into `| 8` on a local's address: with the stack at 8 mod 16, the `| 8` adds nothing. MEASURED in the app: musl's __stdio_write passed fd_write an empty iovec (iov_len 0) with iovcnt 1, received 0 bytes and spun in the `for (;;)` forever: the whole page froze when writing fileirasui-p1.txt (19767 B) on the fiber for building the home screen, sp+16 = 8 mod 16. None of this is the fiber's fault in itself: any optimized code on a misaligned stack can err silently. Size also a multiple of 16 (requirement of aligned_alloc, and the top comes out aligned along with it). tests/fio1-pilha.sh.
#define FIO1_ALINHAMENTO_PILHA 16u

static NvFibra *fio1_nova_fibra(void *(*fn)(void *), void *arg, size_t pilhaC, int destacada) {
  size_t pilhaAsy = FIO1_PILHA_ASY_PADRAO;
  size_t tamC = (pilhaC ? pilhaC : FIO1_PILHA_C_PADRAO) & ~(size_t)(FIO1_ALINHAMENTO_PILHA - 1);
  NvFibra *f = (NvFibra *)calloc(1, sizeof *f);
  if (!f) return NULL;
  if (tamC < FIO1_ALINHAMENTO_PILHA) tamC = FIO1_PILHA_C_PADRAO;
  f->pilhaC = (unsigned char *)aligned_alloc(FIO1_ALINHAMENTO_PILHA, tamC);
  f->pilhaAsy = (unsigned char *)malloc(pilhaAsy);
  if (!f->pilhaC || !f->pilhaAsy) { free(f->pilhaC); free(f->pilhaAsy); free(f); return NULL; }
  f->fn = fn; f->arg = arg; f->destacada = destacada;
  emscripten_fiber_init(&f->ctx, fio1_trampolim, f,
                        f->pilhaC, tamC,
                        f->pilhaAsy, pilhaAsy);
  enfileirarPronta(f);
  return f;
}

// Runs ONE fiber until it yields (or finishes) and returns control here. Only the scheduler (called from the main thread, never from inside another fiber) calls this.
static void escalonarFibra(NvFibra *f) {
  atual = f;
  f->estado = FIO1_RODANDO;
  emscripten_fiber_swap(&raiz, &f->ctx);
  atual = NULL;
  switch (f->estado) {
    case FIO1_RODANDO:
      // This should not happen (every exit from fio1_ceder/dormir changes the state before yielding), but for safety we treat it as "ready again" instead of silently losing the fiber.
      enfileirarPronta(f);
      break;
    case FIO1_PRONTA:
      enfileirarPronta(f);
      break;
    case FIO1_DORMINDO:
      // colocarParaDormir has already moved it to listaDormindo before yielding.
      break;
    case FIO1_ZUMBI:
      if (f->destacada) liberarFibra(f);
      // if not detached, it stays around until pthread_join/SDL_WaitThread reaps it, exactly like a real pthread waiting to be joined.
      break;
  }
}

void fio1_rodar(double orcamento_ms) {
  if (!raizPronta) {
    emscripten_fiber_init_from_current_context(&raiz, pilhaAsyRaiz, sizeof pilhaAsyRaiz);
    raizPronta = 1;
  }
  double t0 = fio1_agora();
  do {
    acordarDormentes();
    NvFibra *f = tirarPrimeiraPronta();
    if (!f) break;
    escalonarFibra(f);
  } while ((fio1_agora() - t0) < orcamento_ms);
}

void fio1_ceder(void) {
  if (atual) {
    // Inside a fiber: we only mark the INTENTION (ready again) and return control to the scheduler, and after the swap below returns to IT (not to us), escalonarFibra is who actually puts this fiber back in the queue. Enqueuing here would also be harmless in terms of concurrency (only one JS thread runs at a time), but it would duplicate the queue entry when escalonarFibra also enqueues on seeing the PRONTA state, so only the state changes here.
    atual->estado = FIO1_PRONTA;
    emscripten_fiber_swap(&atual->ctx, &raiz);
  } else {
    // Outside any fiber (main() itself, blocked in a wait: join or contended mutex). There is no one to yield to: we spin the scheduler for a small slice. Whoever called fio1_ceder in a loop (every mutex/join/cond in this file works like this) will recheck the condition and call again if needed.
    fio1_rodar(FIO1_FATIA_BLOQUEIO_MS);
    // emscripten_sleep(0) IS NOT REDUNDANT WITH fio1_rodar ABOVE: FOUND BY RUNNING tests/fio1.c (the async polling test HUNG without this line, timeout instead of finishing). The reason: emscripten_fiber_swap switches the C STACK, but never hands control back to the JS ENGINE (Node or the browser): from its point of view, main() is still inside ONE SINGLE uninterrupted synchronous call, no matter how many fibers we switch underneath. If the fiber we are waiting for (via pthread_join, for example) is stuck in a `while (!pronto()) fio1_ceder();` loop like the one for nv_http in rede.c, it ALWAYS comes back ready again (it never sleeps, never truly blocks), so fio1_rodar never finds the ready queue empty, and spinning only on it forever never lets the fetch()/setTimeout/promise it waits for RESOLVE, because the JS engine only processes timers and microtasks when the synchronous call stack returns to it. emscripten_sleep(0) is a real suspension (via Asyncify, the same mechanism as nv_ceder_quadro in main.c): it gives control back to the JS engine for one turn, letting timers/fetch/IDBFS in flight advance, before resuming here. It only works at ANY stack depth (inside pthread_join, inside addons.c, etc.) because --um-fio compiles WITHOUT -sASYNCIFY_ONLY: with the restricted list (from the mt/ build) this would abort with "unreachable" outside main and dados_iniciar.
    //
    // COST: like nv_ceder_quadro, setTimeout(0) can be throttled to ~1/s in a background tab, so a blocking wait on the main thread that depends on the network may then take seconds if the TV/browser sends the page to the background in the meantime. It is the same trade-off that main.c already accepts for the whole frame; here it only applies to blocking waits at the root, which are already the rare path (hence the FIO1_AVISO_BLOQUEIO_MS warning above).
    emscripten_sleep(0);
  }
}

static void fio1_dormir_ms(double ms) {
  if (ms <= 0.0) { fio1_ceder(); return; }
  if (atual) {
    NvFibra *eu = atual;
    colocarParaDormir(eu, fio1_agora() + ms);
    emscripten_fiber_swap(&eu->ctx, &raiz);
  } else {
    // SDL_Delay/usleep/nanosleep called from the main thread itself: the frame loop never does this (it yields through rAF, see nv_ceder_quadro in main.c), but if any startup path calls it, spinning the scheduler instead of truly blocking lets the work fibers advance in the meantime.
    double alvo = fio1_agora() + ms;
    while (fio1_agora() < alvo) fio1_rodar(FIO1_FATIA_BLOQUEIO_MS);
  }
}

// ---------------------------------------------------------------- pthread_t

int __wrap_pthread_create(pthread_t *tid, const pthread_attr_t *attr,
                          void *(*fn)(void *), void *arg) {
  size_t pilhaC = FIO1_PILHA_C_PADRAO;
  int destacada = 0;
  if (attr) {
    size_t sz = 0;
    if (pthread_attr_getstacksize((pthread_attr_t *)attr, &sz) == 0 && sz > 0) pilhaC = sz;
    int ds = 0;
    if (pthread_attr_getdetachstate((pthread_attr_t *)attr, &ds) == 0 && ds == PTHREAD_CREATE_DETACHED) destacada = 1;
  }
  NvFibra *f = fio1_nova_fibra(fn, arg, pilhaC, destacada);
  if (!f) return EAGAIN;
  if (tid) *tid = (pthread_t)(uintptr_t)f;
  return 0;
}

int __wrap_pthread_join(pthread_t tid, void **retorno) {
  NvFibra *f = (NvFibra *)(uintptr_t)tid;
  if (!f || f == FIO1_ID_RAIZ) return 0;
  int naRaiz = (atual == NULL);
  double t0 = naRaiz ? fio1_agora() : 0.0;
  int avisou = 0;
  while (f->estado != FIO1_ZUMBI) {
    fio1_ceder();
    if (naRaiz && !avisou && (fio1_agora() - t0) > FIO1_AVISO_BLOQUEIO_MS) {
      printf("[fio1] pthread_join no fio principal ha mais de %.0f ms\n", FIO1_AVISO_BLOQUEIO_MS);
      fflush(stdout);
      avisou = 1;
    }
  }
  if (retorno) *retorno = f->retorno;
  liberarFibra(f);
  return 0;
}

int __wrap_pthread_detach(pthread_t tid) {
  NvFibra *f = (NvFibra *)(uintptr_t)tid;
  if (!f || f == FIO1_ID_RAIZ) return 0;
  f->destacada = 1;
  if (f->estado == FIO1_ZUMBI) liberarFibra(f);
  return 0;
}

pthread_t __wrap_pthread_self(void) { return (pthread_t)(uintptr_t)fio1_quem_sou_eu(); }
int __wrap_pthread_equal(pthread_t a, pthread_t b) { return a == b; }

// ---------------------------------------------------------- mutex / cond

// pthread_mutex_t/pthread_cond_t of musl are opaque unions that only reserve space (see PTHREAD_MUTEX_INITIALIZER = {{{0}}} in pthread.h). As this build never enables musl's real pthread, nobody else looks inside those bytes, so we can reuse the space for our own state. The static initializer already zeroes everything, which is exactly "unlocked"/"generation 0", so no mutex/cond in this app (most are a static PTHREAD_MUTEX_INITIALIZER, never going through pthread_mutex_init) needs explicit init to start valid.
typedef struct { NvFibra *dono; unsigned depth; } NvMutexInterna;
typedef struct { unsigned geracao; } NvCondInterna;

_Static_assert(sizeof(NvMutexInterna) <= sizeof(pthread_mutex_t), "pthread_mutex_t pequena demais para o shim fio1");
_Static_assert(sizeof(NvCondInterna) <= sizeof(pthread_cond_t), "pthread_cond_t pequena demais para o shim fio1");

static NvMutexInterna *mutexInterno(void *m) { return (NvMutexInterna *)m; }
static NvCondInterna *condInterna(void *c) { return (NvCondInterna *)c; }

static void nv_mutex_lock(NvMutexInterna *im) {
  NvFibra *eu = fio1_quem_sou_eu();
  while (im->dono != NULL && im->dono != eu) fio1_ceder();
  im->dono = eu;
  im->depth++;
}
static int nv_mutex_trylock(NvMutexInterna *im) {
  NvFibra *eu = fio1_quem_sou_eu();
  if (im->dono != NULL && im->dono != eu) return EBUSY;
  im->dono = eu;
  im->depth++;
  return 0;
}
static void nv_mutex_unlock(NvMutexInterna *im) {
  if (im->depth && --im->depth == 0) im->dono = NULL;
}

int __wrap_pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *attr) {
  // SDL mutexes are recursive too; retain ownership until the final unlock.
  (void)attr;
  *mutexInterno(m) = (NvMutexInterna){0};
  return 0;
}
int __wrap_pthread_mutex_destroy(pthread_mutex_t *m) { (void)m; return 0; }
int __wrap_pthread_mutex_lock(pthread_mutex_t *m) { nv_mutex_lock(mutexInterno(m)); return 0; }
int __wrap_pthread_mutex_trylock(pthread_mutex_t *m) { return nv_mutex_trylock(mutexInterno(m)); }
int __wrap_pthread_mutex_unlock(pthread_mutex_t *m) { nv_mutex_unlock(mutexInterno(m)); return 0; }

int __wrap_pthread_cond_init(pthread_cond_t *c, const pthread_condattr_t *attr) {
  (void)attr; condInterna(c)->geracao = 0; return 0;
}
int __wrap_pthread_cond_destroy(pthread_cond_t *c) { (void)c; return 0; }
int __wrap_pthread_cond_signal(pthread_cond_t *c) { condInterna(c)->geracao++; return 0; }
int __wrap_pthread_cond_broadcast(pthread_cond_t *c) { condInterna(c)->geracao++; return 0; }

int __wrap_pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) {
  NvCondInterna *ic = condInterna(c);
  unsigned g = ic->geracao;
  nv_mutex_unlock(mutexInterno(m));
  while (ic->geracao == g) fio1_ceder();
  nv_mutex_lock(mutexInterno(m));
  return 0;
}

int __wrap_pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *prazo) {
  NvCondInterna *ic = condInterna(c);
  unsigned g = ic->geracao;
  int expirou = 0;
  nv_mutex_unlock(mutexInterno(m));
  // mkvass.c uses CLOCK_REALTIME (its comment explains: MONOTONIC would require pthread_condattr_setclock, which is not called), so the same time base is used here.
  double alvoMs = prazo ? ((double)prazo->tv_sec * 1000.0 + (double)prazo->tv_nsec / 1e6) : 0.0;
  while (ic->geracao == g) {
    if (prazo) {
      struct timespec agora;
      clock_gettime(CLOCK_REALTIME, &agora);
      double agoraMs = (double)agora.tv_sec * 1000.0 + (double)agora.tv_nsec / 1e6;
      if (agoraMs >= alvoMs) { expirou = 1; break; }
    }
    fio1_ceder();
  }
  nv_mutex_lock(mutexInterno(m));
  return expirou ? ETIMEDOUT : 0;
}

// -------------------------------------------------------------- sono/yield

int __wrap_usleep(useconds_t us) { fio1_dormir_ms((double)us / 1000.0); return 0; }

int __wrap_nanosleep(const struct timespec *pedido, struct timespec *resto) {
  double ms = pedido ? ((double)pedido->tv_sec * 1000.0 + (double)pedido->tv_nsec / 1e6) : 0.0;
  fio1_dormir_ms(ms);
  if (resto) { resto->tv_sec = 0; resto->tv_nsec = 0; }
  return 0;
}

// --------------------------------------------------------------- SDL_* fio

// SDL_Thread/SDL_mutex/SDL_cond are never really defined in this file (they are opaque in the SDL2 headers too): we only pass pointers to NvFibra/NvMutexInterna/NvCondInterna allocated by us, and the app never looks inside them, it only hands them back to SDL_WaitThread/LockMutex/etc.

typedef struct { SDL_ThreadFunction fn; void *dados; } NvPonteSDL;

static void *fio1_trampolim_sdl(void *arg) {
  NvPonteSDL p = *(NvPonteSDL *)arg;
  free(arg);
  intptr_t r = (intptr_t)p.fn(p.dados);
  return (void *)r;
}

SDL_Thread *__wrap_SDL_CreateThread(SDL_ThreadFunction fn, const char *nome, void *dados) {
  (void)nome;
  NvPonteSDL *p = (NvPonteSDL *)malloc(sizeof *p);
  if (!p) return NULL;
  p->fn = fn; p->dados = dados;
  NvFibra *f = fio1_nova_fibra(fio1_trampolim_sdl, p, FIO1_PILHA_C_PADRAO, 0);
  if (!f) { free(p); return NULL; }
  return (SDL_Thread *)f;
}

void __wrap_SDL_WaitThread(SDL_Thread *t, int *status) {
  NvFibra *f = (NvFibra *)t;
  if (!f) return;
  void *ret = NULL;
  __wrap_pthread_join((pthread_t)(uintptr_t)f, &ret);
  if (status) *status = (int)(intptr_t)ret;
}

void __wrap_SDL_DetachThread(SDL_Thread *t) {
  if (!t) return;
  __wrap_pthread_detach((pthread_t)(uintptr_t)t);
}

SDL_mutex *__wrap_SDL_CreateMutex(void) {
  NvMutexInterna *m = (NvMutexInterna *)calloc(1, sizeof *m);
  return (SDL_mutex *)m;
}
int __wrap_SDL_LockMutex(SDL_mutex *m) { nv_mutex_lock(mutexInterno(m)); return 0; }
int __wrap_SDL_TryLockMutex(SDL_mutex *m) { return nv_mutex_trylock(mutexInterno(m)); }
int __wrap_SDL_UnlockMutex(SDL_mutex *m) { nv_mutex_unlock(mutexInterno(m)); return 0; }
void __wrap_SDL_DestroyMutex(SDL_mutex *m) { free(m); }

SDL_cond *__wrap_SDL_CreateCond(void) {
  NvCondInterna *c = (NvCondInterna *)calloc(1, sizeof *c);
  return (SDL_cond *)c;
}
void __wrap_SDL_DestroyCond(SDL_cond *c) { free(c); }
int __wrap_SDL_CondSignal(SDL_cond *c) { condInterna(c)->geracao++; return 0; }
int __wrap_SDL_CondBroadcast(SDL_cond *c) { condInterna(c)->geracao++; return 0; }
int __wrap_SDL_CondWait(SDL_cond *c, SDL_mutex *m) {
  return __wrap_pthread_cond_wait((pthread_cond_t *)condInterna(c), (pthread_mutex_t *)mutexInterno(m));
}

void __wrap_SDL_Delay(Uint32 ms) { fio1_dormir_ms((double)ms); }

// --------------------------------------------- outras APIs de fio usadas

// webp.c calls emscripten_async_run_in_main_runtime_thread (which expands to this function with the "_" at the end, see emscripten/threading_legacy.h) ONLY when emscripten_is_main_browser_thread() says it is not on the main thread. The REAL implementation of that symbol lives in the threading part of the runtime, which does not even get linked without -pthread, and that is exactly the "undefined symbol: emscripten_async_run_in_main_runtime_thread_" the wasm-ld gave before this wrap existed (CHECKED: the link failed without -sERROR_ON_UNDEFINED_SYMBOLS=0 until this wrap was added).
//
// WITHOUT -pthread, emscripten_is_main_browser_thread() (the runtime's own, not ours) ALWAYS returns true: there is only one JS thread. This means the branch in webp.c that would call this function is DEAD at run time in this build: it should never fire for real. The wrap below only closes the link; if it fires anyway (emscripten_is_main_browser_thread changed behavior in a future emsdk version, for example), it warns in the log instead of silently hanging without ever creating the decode Worker.
#ifdef NV_TIZEN3_LITE
void emscripten_async_run_in_main_runtime_thread_(int sig, void *func_ptr, ...) {
#else
void __wrap_emscripten_async_run_in_main_runtime_thread_(int sig, void *func_ptr, ...) {
#endif
  (void)sig; (void)func_ptr;
  printf("[fio1] emscripten_async_run_in_main_runtime_thread chamado sem -pthread — "
        "nao deveria (so ha um fio de JS neste build; ver comentario em fio1.c)\n");
  fflush(stdout);
}

#endif /* NV_UM_FIO */
