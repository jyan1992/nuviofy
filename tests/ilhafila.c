// THE ISLAND QUEUE WITH PRIORITY (ilha.h, mockup approved on 02/10): P1 jumps the
// queue, FIFO within the same priority, "+N" with two or more waiting, the central's
// notices that wait turn into one "N new notices", the same key is swapped in place,
// removing the central clears only its own.
//
// No window and no GL: just the queue. ilha.c is linked with -undefined
// dynamic_lookup (drawing is never called here) and i18n returns Portuguese.
#include "ilha.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

const char *i18n(const char *s) { return s; }
// The data that ilha.c refers to (the code that uses it does not run here).
float gfx_tex_aspect_atual;
float gfx_card_forcar_cover_atual;
int txt_pendentes;

static void av(const char *chave, int tipo, int grupo) {
  IlhaAvisoEx e;
  memset(&e, 0, sizeof e);
  e.chave = chave; e.tipo = tipo; e.texto = chave; e.ms = 4000; e.grupo = grupo;
  ilha_avisar_ex(&e);
}
#define VEZ(c) assert(!strcmp(ilha_aviso_vez(), (c)))
static void passa(void) { ilha_retirar(ilha_aviso_vez()); }

int main(void) {
  // 1. With nothing: empty.
  VEZ("");
  assert(ilha_esperando() == 0);

  // 2. FIFO dentro da mesma prioridade; P3 (ok/info) atras de P2 (acento).
  av("info-a", ILHA_INFO, 0);
  av("ok-b", ILHA_OK, 0);
  av("acento-c", ILHA_ACENTO, 0);
  VEZ("info-a");
  assert(ilha_esperando() == 2);
  passa(); VEZ("acento-c");     // P2 went ahead of the P3 that arrived earlier
  passa(); VEZ("ok-b");
  passa(); VEZ("");

  // 3. AN ERROR JUMPS THE QUEUE and enters at once; what was there (outside the central)
  //    goes back to the front of the queue and reappears later.
  av("info-a", ILHA_INFO, 0);
  av("acento-b", ILHA_ACENTO, 0);
  av("erro", ILHA_ERRO, 0);
  VEZ("erro");
  assert(ilha_esperando() == 2);
  passa(); VEZ("acento-b");     // P2 in front of the returned P3
  passa(); VEZ("info-a");
  passa(); VEZ("");

  // 4. ERRO NAO FURA ERRO: P1 atras de P1 espera a vez.
  av("erro1", ILHA_ERRO, 0);
  av("erro2", ILHA_ERRO, 0);
  VEZ("erro1");
  passa(); VEZ("erro2");
  passa(); VEZ("");

  // 5. THE CENTRAL: the first one states the subject; with two more arriving, those
  //    waiting turn into ONE "N new notices" (key "avisos") and count as 2 in the "+N".
  av("av:rec", ILHA_ACENTO, 1);
  av("av:update:1.7.2", ILHA_ACENTO, 1);
  VEZ("av:rec");
  assert(ilha_esperando() == 1);      // only one waiting: it keeps its own subject
  assert(ilha_tem("av:update:1.7.2"));
  av("av:canal:x", ILHA_INFO, 1);
  assert(!ilha_tem("av:update:1.7.2") && !ilha_tem("av:canal:x"));
  assert(ilha_tem("avisos"));
  assert(ilha_esperando() == 2);      // "+2"
  //    An error arrives: it jumps, and the one from the central on the screen does NOT
  //    come back (it was already seen).
  av("trakt", ILHA_ERRO, 0);
  VEZ("trakt");
  assert(ilha_esperando() == 2);
  assert(!ilha_tem("av:rec"));
  //    Another one from the central (the drop, ERRO) arrives with Trakt on the screen:
  //    P1 does not jump P1, and since the central's summary was already waiting, it joins
  //    it ("3 new notices") instead of passing alone.
  av("av:crash:1", ILHA_ERRO, 1);
  VEZ("trakt");
  passa();
  VEZ("avisos");
  assert(ilha_esperando() == 0);
  passa(); VEZ("");

  // 6. THE SAME KEY is swapped in place (on the screen and in the queue), without duplicating.
  av("rede", ILHA_ERRO, 0);
  av("x", ILHA_INFO, 0);
  av("rede", ILHA_OK, 0);            // "internet back" over "no internet"
  VEZ("rede");
  assert(ilha_esperando() == 1);
  av("x", ILHA_INFO, 0);
  assert(ilha_esperando() == 1);
  passa(); passa(); VEZ("");

  // 7. A CENTRAL ABRIU: saem os dela (tela e fila), ficam os outros.
  av("av:rec", ILHA_ACENTO, 1);
  av("perfil", ILHA_INFO, 0);
  av("av:update:1.7.2", ILHA_ACENTO, 1);
  ilha_retirar_grupo();
  VEZ("perfil");
  assert(ilha_esperando() == 0);
  passa();

  // 8. FULL QUEUE (6): the lowest-priority one yields; an extra P3 does not get in.
  { int i; char k[16];
    av("vez", ILHA_ACENTO, 0);
    for (i = 0; i < 6; i++) { snprintf(k, sizeof k, "p2-%d", i); av(k, ILHA_ACENTO, 0); }
    assert(ilha_esperando() == 6);
    av("p3", ILHA_INFO, 0);
    assert(!ilha_tem("p3"));
    av("erro", ILHA_ERRO, 0);          // fura: "vez" volta, e o ultimo P2 sai
    VEZ("erro");
    assert(ilha_tem("vez") && !ilha_tem("p2-5") && ilha_tem("p2-4"));
    while (ilha_aviso_vez()[0]) passa(); }

  puts("PASS: fila da ilha (prioridade, +N, central, chave, cheia).");
  return 0;
}
