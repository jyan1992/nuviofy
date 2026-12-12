#include "marco.h"
#include <stdio.h>
#include <pthread.h>
#include <time.h>

// OWN CLOCK, and not SDL_GetTicks.
//
// MEASURED, with a stack trace: `montar` -> `marco` -> `SDL_GetTicks_REAL` -> jump to 0x0,
// EXC_BAD_ACCESS. SDL resolves its functions through a dynamic table filled in SDL_Init, and
// the tests that link the whole app (tests/conta_logout.c and company) never initialise SDL
// ; there is no video. While only the main thread stamped milestones, nobody saw it; as soon
// as a background thread (the discovery) reached a milestone before the process ended, the
// test started failing about once in twenty, AFTER having already printed "ALL ERASED". A
// test that passes and then segfaults is worse than one that fails: there is no way to know
// whether what it asserted holds.
//
// clock_gettime(CLOCK_MONOTONIC) depends on no initialisation at all, is monotonic like
// SDL_GetTicks, and exists on both macOS and the TV. As a bonus, it removes the only SDL
// dependency of this module.
static unsigned long long t0;
static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;

static unsigned long long agoraMs(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0ULL;
  return (unsigned long long)ts.tv_sec * 1000ULL +
         (unsigned long long)(ts.tv_nsec / 1000000L);
}

void marco_iniciar(void) {
  FILE *f;
  t0 = agoraMs();
  f = fopen("/tmp/nuvio-marcos.txt", "w");
  if (f) { fprintf(f, "ms\tevento\n"); fclose(f); }
}

void marco(const char *nome) {
  FILE *f;
  unsigned long long ms;
  if (!nome) return;
  // The clock is safe across threads; what needs a lock is the file, so that two threads do
  // not interleave half a line each.
  ms = agoraMs() - t0;
  pthread_mutex_lock(&trava);
  f = fopen("/tmp/nuvio-marcos.txt", "a");
  if (f) { fprintf(f, "%llu\t%s\n", ms, nome); fclose(f); }
  pthread_mutex_unlock(&trava);
  printf("[t] %llu %s\n", ms, nome);
  fflush(stdout);
}
