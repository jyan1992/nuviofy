// Fiber stack aligned to 16 (src/fio1.c, target VIDAA --um-fio).
//
// THE DEFECT THIS CATCHES: each fiber's C stack came from malloc(), which under
// Emscripten only guarantees 8 bytes. The compiler assumes the stack pointer is aligned
// to 16 and uses `(sp+16) | 8` in place of `(sp+16) + 8`: with the stack at 8 mod 16,
// the `| 8` adds nothing. In musl's __stdio_write this passes the WRONG iovec (the empty
// one, iov_len 0) to fd_write: it returns 0 bytes, the same rest is left, and the
// `for (;;)` loop spins forever without yielding. In the app the whole page froze when
// writing fileirasui-p1.txt (19767 B) from a fiber.
//
// Each fiber checks its own stack pointer and does one large fwrite into a new FILE
// (empty buffer, wpos == wbase, the case that falls into the loop). With the defect the
// process never ends: tests/fio1-pilha.sh sets a deadline.
#include <emscripten.h>
#include <emscripten/stack.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fio1.h"

#define NFIBRAS 8
#define TAM 19767

static int falhas;
static char conteudo[TAM + 1];

static void *gravar(void *arg) {
  int i = (int)(intptr_t)arg;
  uintptr_t sp = emscripten_stack_get_current();
  char nome[64];
  FILE *f;
  size_t n;
  if (sp & 15) {
    printf("FAIL: fibra %d com pilha desalinhada (sp %% 16 = %u)\n", i, (unsigned)(sp & 15));
    falhas++;
  } else printf("PASS: fibra %d com pilha alinhada em 16\n", i);
  fflush(stdout);
  snprintf(nome, sizeof nome, "/tmp/fio1-pilha-%d.txt", i);
  f = fopen(nome, "w");
  if (!f) { printf("FAIL: fopen %s\n", nome); falhas++; return NULL; }
  n = fwrite(conteudo, 1, TAM, f);
  fclose(f);
  if (n != TAM) { printf("FAIL: fibra %d gravou %zu de %d\n", i, n, TAM); falhas++; }
  else printf("PASS: fibra %d gravou %d bytes\n", i, TAM);
  fflush(stdout);
  return NULL;
}

int main(void) {
  pthread_t t[NFIBRAS];
  void *lixo[NFIBRAS];
  int i;
  memset(conteudo, 'x', TAM);
  // Varied sizes before each fiber: the address malloc returns changes alignment between 8
  // and 16, and the test does not depend on luck.
  for (i = 0; i < NFIBRAS; i++) {
    pthread_attr_t a;
    lixo[i] = malloc((size_t)(8 * i + 8));
    pthread_attr_init(&a);
    if (i & 1) pthread_attr_setstacksize(&a, 65536 + 8);
    pthread_create(&t[i], (i & 1) ? &a : NULL, gravar, (void *)(intptr_t)i);
    pthread_attr_destroy(&a);
  }
  for (i = 0; i < NFIBRAS; i++) pthread_join(t[i], NULL);
  for (i = 0; i < NFIBRAS; i++) free(lixo[i]);
  if (falhas) { printf("FAIL: %d verificacao(oes)\n", falhas); return 1; }
  printf("=== OK fio1_pilha\n");
  return 0;
}
