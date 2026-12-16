// Casa (2026-12-14): see teclach.h.
#include "teclach.h"
#ifdef NV_ANDROID
#include "dados.h"
#include <stdlib.h>
#define ARQ "tecla-ch.txt"
// Main thread only (events and drawing). -1 = not read yet.
static int vista = -1;
int teclach_existe(void) {
  if (vista < 0) {
    char *s = dados_ler(ARQ);
    vista = s && s[0] == '1';
    free(s);
  }
  return vista;
}
void teclach_vista(void) {
  if (teclach_existe()) return;
  vista = 1;
  dados_gravar(ARQ, "1\n");
}
#else
typedef int teclach_vazio;
#endif
