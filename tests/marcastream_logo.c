// THE WORDMARK WORKER (marcastream_logo.c) DOES NOT GIVE UP FOREVER (#205).
//
// Scenario from the review: opening the collection with TMDB off (or without
// network) records state 3, and later calls never repeat the lookup, not even after
// turning TMDB on or getting the network back. This test checks:
//   1. without a key, the lookup fails and stays in state 3;
//   2. turning the TMDB key on retries at once and the wordmark arrives;
//   3. the key has not changed, but the interval has passed: it retries too;
//   4. a recent failure with no key change does NOT hammer TMDB on every frame.
//
// Includes src/marcastream_logo.c (the state is static) and swaps the network and
// the key for stubs; the JSON reader is the usual one (src/js.c).
#include "../src/marcastream_logo.c"
#undef desc_chave_tmdb
#undef rede_baixar
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static char chaveTmdb[64] = "";
const char *desc_chave_tmdb(void) { return chaveTmdb; }

static int redeFalha = 1;   // 1: sem rede; 0: o TMDB responde o corpo abaixo
static const char CORPO[] =
  "{\"id\":213,\"logos\":[{\"file_path\":\"/n.svg\"},{\"file_path\":\"/logo.png\"}]}";
char *rede_baixar(const char *url, int segundos) {
  (void)url; (void)segundos;
  return redeFalha ? NULL : strdup(CORPO);
}

static int slotDaRede(long rede) {
  for (int k = 0; k < MS_MAX; k++)
    if (slot[k].rede == rede) return k;
  return -1;
}
static int esperar(long rede, int estado) {
  int k = slotDaRede(rede);
  assert(k >= 0);
  for (int i = 0; i < 500 && atomic_load(&slot[k].estado) != estado; i++)
    usleep(10000);
  return atomic_load(&slot[k].estado) == estado;
}

int main(void) {
  MarcaStream netflix = { "netflix", 213, 0, 0, 0 };
  MarcaStream prime = { "prime video", 1024, 0, 0, 0 };
  const char *u;

  // 1. SEM CHAVE: falha e grava o estado 3.
  assert(!marca_stream_logo(&netflix)[0]);
  assert(esperar(213, 3));
  assert(!marca_stream_logo(&netflix)[0]);
  assert(atomic_load(&slot[slotDaRede(213)].estado) == 3);   // nao re-tenta sozinho

  // 2. O DONO LIGOU O TMDB: a chave apareceu, a busca volta AGORA.
  snprintf(chaveTmdb, sizeof chaveTmdb, "chave-de-teste");
  redeFalha = 0;
  marca_stream_logo(&netflix);
  assert(esperar(213, 2));
  u = marca_stream_logo(&netflix);
  assert(u[0] && !strcmp(u, marca_stream_logo(&netflix)));
  assert(strstr(marca_stream_logo(&netflix), "/logo.png"));   // o SVG e ignorado

  // 3. INTERVAL: same key, network came back: retries when the deadline passes.
  redeFalha = 1;
  assert(!marca_stream_logo(&prime)[0]);
  assert(esperar(1024, 3));
  assert(atomic_load(&slot[slotDaRede(1024)].estado) == 3);   // falha recente
  slot[slotDaRede(1024)].falhouEm -= MS_RETRY_S + 1;          // o prazo passou
  redeFalha = 0;
  marca_stream_logo(&prime);
  assert(esperar(1024, 2));
  u = marca_stream_logo(&prime);
  assert(strstr(u, "/logo.png"));

  // 4. RECENT FAILURE, NOTHING CHANGED: does not hammer the service on every call.
  int k = slotDaRede(213);
  slot[k].falhouEm = time(NULL);
  atomic_store(&slot[k].estado, 3);
  for (int i = 0; i < 3; i++) assert(!marca_stream_logo(&netflix)[0]);
  assert(atomic_load(&slot[k].estado) == 3);

  puts("ok  marcastream_logo");
  return 0;
}
