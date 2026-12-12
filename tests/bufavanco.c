#include "bufavanco.h"
#include <stdio.h>
static int falhas;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); falhas++; } } while (0)
int main(void) {
  BufAvanco s = {0};
  // Fonte A trava em 12.0 s; primeira checagem arma a janela e segura.
  CHECK(bufavanco_segura(&s, 100, 31000, 31000, 12.0) == 1);
  CHECK(bufavanco_segura(&s, 100, 36000, 36000, 12.0) == 1);
  CHECK(bufavanco_segura(&s, 100, 41000, 41000, 12.0) == 0);   // sem avanco: troca
  // Source B (new key) already at 31 s of buffering, edge at 12.3: does not inherit the
  // state of A, gets its own window instead of being switched at once.
  CHECK(bufavanco_segura(&s, 200, 31000, 42000, 12.3) == 1);
  CHECK(bufavanco_segura(&s, 200, 36000, 47000, 12.3) == 1);
  CHECK(bufavanco_segura(&s, 200, 41000, 52000, 12.3) == 0);
  // Borda andando >= 0.5 s por janela segura; reinicia a janela.
  CHECK(bufavanco_segura(&s, 300, 31000, 60000, 5.0) == 1);
  CHECK(bufavanco_segura(&s, 300, 38000, 67000, 6.0) == 1);
  CHECK(bufavanco_segura(&s, 300, 45000, 74000, 6.0) == 1);
  CHECK(bufavanco_segura(&s, 300, 48500, 77500, 6.0) == 0);
  // A source that only pokes 0.5 s every 30 s does not hold on forever.
  { BufAvanco p = {0}; unsigned t = 0; double f = 1.0; int liberou = 0, i;
    for (i = 0; i < 40; i++) { t += 5000; if (i % 6 == 5) f += 0.6;
      if (!bufavanco_segura(&p, 1, 30000 + t, t, f)) liberou = 1; }
    CHECK(liberou); }
  // Novo episodio de buffering (ms recomeca) na mesma fonte rearma.
  CHECK(bufavanco_segura(&s, 300, 31000, 90000, 6.0) == 1);
  // Android: video_buffer_fim() is 0; the edge comes from pos + bufferSeg. An edge
  // moving 1 s/s with the position stopped holds beyond the 10 s window.
  { BufAvanco a = {0}; int i, solto = 0;
    CHECK(bufavanco_borda(100.0, -1.0) == 0.0);
    CHECK(bufavanco_borda(100.0, 4.5) == 104.5);
    for (i = 0; i < 40; i++)
      if (!bufavanco_segura(&a, 7, 31000 + i * 1000u, 1000u * i,
                            bufavanco_borda(100.0, 2.0 + i))) solto = 1;
    CHECK(!solto);
    // Estatistica indisponivel (-1): sem avanco, libera a troca.
    { BufAvanco b = {0}; int l = 0;
      for (i = 0; i < 40; i++)
        if (!bufavanco_segura(&b, 8, 31000 + i * 1000u, 1000u * i,
                              bufavanco_borda(100.0, -1.0))) l = 1;
      CHECK(l); } }
  if (falhas) return 1;
  fprintf(stderr, "bufavanco: PASS\n");
  return 0;
}
