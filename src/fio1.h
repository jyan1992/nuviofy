#ifndef NV_FIO1_H
#define NV_FIO1_H
// Cooperative "green threads" scheduler for the VIDAA target with ONE THREAD
// (NV_UM_FIO). It only exists when NV_UM_FIO is defined: the mt/ build uses real
// pthreads (-pthread) and never includes this file in anything.
//
// WHY THIS EXISTS: see the long note in tools/tizen.sh about --um-fio. In short,
// a hosted VIDAA page may not have an isolated SharedArrayBuffer (COOP/COEP), and
// without it -pthread does not even load. The app has 76 pthread_create points
// spread across 38 files, which NOBODY is going to rewrite into a callback model
// just to run without SharedArrayBuffer. Instead, this file IMPERSONATES
// pthread/SDL-thread on top of cooperative fibers (emscripten/fiber.h, which needs
// ASYNCIFY but not -pthread), and tools/tizen.sh swaps the calls for --wrap at
// link time. The code of the 38 files stays UNTOUCHED.
//
// WHAT A FIBER IS HERE: its own C stack plus its own asyncify stack, switched by
// emscripten_fiber_swap. Only one fiber runs C at a time: there is no real
// parallelism, only cooperative alternation, exactly like a select()/epoll of green
// threads in any runtime with goroutines or green threads. Where the original code
// blocked waiting for another REAL THREAD, here it yields (fio1_ceder) to the
// SCHEDULER, which picks the next ready fiber.
#ifdef NV_UM_FIO

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Called ONCE PER FRAME from the main thread (main.c, next to nv_ceder_quadro; see
// the hook there). It runs ready fibers round-robin until the budget (in ms) runs
// out or the ready queue empties. It also does the first lazy initialisation of
// the "root thread" (main() itself, as a special fiber that represents "outside
// any fiber").
void fio1_rodar(double orcamento_ms);

// Yields control once. From INSIDE a fiber, this switches to the scheduler (which
// decides the next one to run). From OUTSIDE any fiber (called from main() itself,
// for example inside a pthread_join or a contended pthread_mutex_lock that fell on
// the main thread), it spins the scheduler for a small slice: it never returns to
// the browser, because the caller is BLOCKED waiting for a condition, exactly as a
// real pthread_join would block the main thread.
void fio1_ceder(void);

// Monotonic clock in ms (emscripten_get_now underneath). Used for sleep
// (SDL_Delay/usleep/nanosleep) and for the pthread_cond_timedwait timeout.
double fio1_agora(void);

// 1 if the C running RIGHT NOW is inside a fio1 fiber (a "thread" the app requested
// with pthread_create/SDL_CreateThread); 0 if it is main() itself, outside any
// fiber. rede.c uses this to decide whether it may yield instead of blocking while
// it waits for an asynchronous fetch().
int fio1_em_fibra(void);

#ifdef __cplusplus
}
#endif
#endif /* NV_UM_FIO */
#endif /* NV_FIO1_H */
