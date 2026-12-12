// START OF A DISCOVERY LAP: ATOMIC, AND THE SCHEDULING CARRIES WHAT IT NEEDS.
//
// 1. desc_iniciar checked `buscando` WITHOUT a lock and only then took listaTrava
//    to mark it: two callers (the deferred thread waking up + the frame, or the
//    condemned lap starting again + the frame) went through the check together and
//    let go of TWO montar() calls over the same static `fio`. The hook on
//    pthread_mutex_lock holds each of the two runners at the lock entry until the
//    other arrives too: before the fix both had already passed the check (2 montar);
//    after it, the check is done under the lock (1 montar).
// 2. adiadoFio slept and then read the GLOBAL descVoltasAoAgendar: a second
//    scheduling in the middle overwrote the mark, and the first thread woke up
//    thinking no lap had started, so it released a lap before the minimum between
//    laps. Now the mark travels in the thread argument.
//
// Reuses the doubles of tests/montagem_cedo.c (its main renamed).
// montar() does not run: the pthread_create hook counts and swaps it for an empty thread.
//
//   bash tests/desc_iniciar_corrida.sh
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
static void *montar(void *u);
static int testeTravar(pthread_mutex_t *m);
static int testeCriar(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *arg);
#define pthread_mutex_lock(m) testeTravar(m)
#define pthread_create(t, a, f, arg) testeCriar(t, a, f, arg)
#define main montagem_cedo_main
#include "montagem_cedo.c"
#undef main
#undef pthread_mutex_lock
#undef pthread_create

static atomic_int corridaLigada, chegaram, montaresCriados;
static _Thread_local int ehCorredor;
static unsigned long long montarEm[16];

static int testeTravar(pthread_mutex_t *m) {
  if (ehCorredor && atomic_load(&corridaLigada) && m == &listaTrava) {
    int i;
    ehCorredor = 0;
    atomic_fetch_add(&chegaram, 1);
    // the two runners meet here (2 s cap if one does not come)
    for (i = 0; i < 2000 && atomic_load(&chegaram) < 2; i++) usleep(1000);
  }
  return pthread_mutex_lock(m);
}
static void *fioVazio(void *u) { (void)u; return NULL; }
static int testeCriar(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *arg) {
  if (f == montar) {
    int k = atomic_fetch_add(&montaresCriados, 1);
    if (k < 16) __atomic_store_n(&montarEm[k], agoraMs(), __ATOMIC_SEQ_CST);
    return pthread_create(t, a, fioVazio, NULL);
  }
  return pthread_create(t, a, f, arg);
}
static void volta_terminou(void) {   // what montar() does at the end, without montar
  pthread_mutex_lock(&listaTrava); buscando = 0; pthread_mutex_unlock(&listaTrava);
}

static void *corredor(void *u) {
  (void)u;
  ehCorredor = 1;
  desc_iniciar();
  return NULL;
}

static int falhas;
#define CONFERE(c, ...) do { if (!(c)) { printf("FALHOU: "); falhas++; } else printf("ok: "); \
                             printf(__VA_ARGS__); printf("\n"); } while (0)

int main(void) {
  pthread_t a, b;
  int n;
  long folga;
  setvbuf(stdout, NULL, _IOLBF, 0);

  // 1. two desc_iniciar at the same time
  atomic_store(&corridaLigada, 1);
  pthread_create(&a, NULL, corredor, NULL);
  pthread_create(&b, NULL, corredor, NULL);
  pthread_join(a, NULL); pthread_join(b, NULL);
  atomic_store(&corridaLigada, 0);
  n = atomic_load(&montaresCriados);
  CONFERE(n == 1, "dois desc_iniciar juntos largam UM montar (largaram %d)", n);
  volta_terminou();

  // 2. scheduling overwritten in the middle of the deferred thread's sleep
  usleep((useconds_t)(NV_DESC_MIN_MS + 100) * 1000);   // the lap above no longer counts
  atomic_store(&montaresCriados, 0);
  desc_iniciar();                     // volta 1 (t=0)
  volta_terminou();
  usleep(100 * 1000);
  desc_repetir_silencioso();          // schedule A for t=MIN (mark: lap 1)
  usleep(200 * 1000);
  desc_repetir();                     // request from the person: lap 2 now (t=300)
  volta_terminou();
  usleep(200 * 1000);
  desc_repetir_silencioso();          // schedule B for t=300+MIN (mark: lap 2)
  usleep((useconds_t)(NV_DESC_MIN_MS + 600) * 1000);
  n = atomic_load(&montaresCriados);
  CONFERE(n == 3, "tres voltas: a 1, a da pessoa e UMA agendada (foram %d)", n);
  if (n >= 3) {
    folga = (long)(__atomic_load_n(&montarEm[2], __ATOMIC_SEQ_CST) - __atomic_load_n(&montarEm[1], __ATOMIC_SEQ_CST));
    CONFERE(folga >= (long)NV_DESC_MIN_MS - 50,
            "a agendada respeita o minimo depois da volta da pessoa (%ld ms, minimo %llu)",
            folga, NV_DESC_MIN_MS);
  }
  printf(falhas ? "desc_iniciar_corrida: %d falha(s)\n" : "desc_iniciar_corrida: ok\n", falhas);
  return falhas ? 1 : 0;
}
