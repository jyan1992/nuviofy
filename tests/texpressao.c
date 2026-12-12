// SYSTEM MEMORY PRESSURE on the texture cache (Android onTrimMemory).
//
// WHY THIS TEST EXISTS: a texture upload once took 16 s on the Android TV with the low-memory killer active. The
// answer is to lower the ceiling for a while and evict COLD art, never the art on screen. No screen shows "the warning
// was heard": the rule is only proven here, without a GL context (tex stays 0).
#include <SDL2/SDL.h>
static Uint32 testTicks;
#define SDL_GetTicks() testTicks
#include "../src/tex_cache.c"
#include <unistd.h>
#include <assert.h>
#include <stdio.h>

static void limpar(void) {
  memset(itens, 0, sizeof itens);
  nMax = 8; quadroAtual = 100; bytesUsados = 0;
  tex_despejos = 0; tex_despejos_quentes = 0;
  pressaoPct = 100; pressaoLivrePct = 100; pressaoAte = 0; pressaoPlay = 100;
  pressaoPlayLigada = 0;
  orcMemTotal = 0;
#ifndef NV_ANDROID
  pressaoPlayMin = 100;
#endif
}
// 1024x10: bytesTextura sem piramide, conta redonda.
static void pronto(int i, unsigned long uso, unsigned long quadro) {
  itens[i].estado = PRONTO; itens[i].uso = uso; itens[i].ultimoQuadro = quadro;
  itens[i].w = 1024; itens[i].h = 10;
  snprintf(itens[i].caminho, sizeof itens[i].caminho, "a%d", i);
  bytesUsados += bytesTextura(&itens[i]);
}

#include "../src/memlog.h"
static long livres[2];
static int nLivre, aliviou;
static long livreFalso(void) { return livres[nLivre++ & 1]; }
static void aliviarFalso(void) { aliviou++; }

int main(void) {
  long um = bytesTexturaMip(1024, 10, 0);
  int i;
  mtx = SDL_CreateMutex();   // tex_novo_quadro comes out without it (cache not started)

  // 1. A tabela de niveis do Android.
  assert(tex_pressao_pct(0) == 100 && tex_pressao_pct(4) == 100);
  assert(tex_pressao_pct(5) == 80 && tex_pressao_pct(10) == 60 && tex_pressao_pct(15) == 40);
  assert(tex_pressao_pct(20) == 50 && tex_pressao_pct(40) == 50);
  assert(tex_pressao_pct(60) == 25 && tex_pressao_pct(80) == 25);
  puts("ok  tabela de niveis");

  // Small webOS TV: five minutes of reports must not expire/re-arm pressure.
  limpar();
  orcMemTotal = 1222;
  orcamento = 160L * 1024 * 1024;
  pronto(0, 1, quadroAtual);
  bytesUsados = 40L * 1024 * 1024;
  itens[0].w = 1024; itens[0].h = 10240; // 40 MiB, no mip pyramid
  FILE *logs = tmpfile();
  assert(logs);
  fflush(stdout);
  int saved = dup(STDOUT_FILENO);
  assert(saved >= 0 && dup2(fileno(logs), STDOUT_FILENO) >= 0);
  for (i = 0; i <= 100; i++) {
    testTicks = (Uint32)i * 3000;
    itens[0].ultimoQuadro = quadroAtual;
    tex_memoria_livre(140);
    tex_novo_quadro();
    assert(limiteBytes() >= 40L * 1024 * 1024);
    assert(tex_despejos_quentes == 0 && itens[0].estado == PRONTO);
    assert(!pressaoSevera());
  }
  fflush(stdout);
  rewind(logs);
  int lines = 0, ch;
  while ((ch = fgetc(logs)) != EOF) if (ch == '\n') lines++;
  assert(dup2(saved, STDOUT_FILENO) >= 0);
  close(saved); fclose(logs);
  assert(lines <= 1);
  // Force severe pressure below the visible working set (32 vs 40 MiB).
  orcamento = 128L * 1024 * 1024;
  tex_memoria_livre(40);
  assert(limiteBytes() >= bytesUsados);
  tex_memoria_livre(100); // above entry, below severe recovery threshold
  assert(pressaoSevera());
  tex_memoria_livre(140);
  assert(!pressaoSevera());
  tex_memoria_livre(190); // below moderate recovery threshold
  assert(pressaoAtiva());
  tex_memoria_livre(230);
  assert(!pressaoAtiva() && limiteBytes() == orcamento);
  // G4 #415: cold Home art still leaves room for 4K playback at 92 MiB.
  limpar();
  orcMemTotal = 1965; orcamento = um * 10;
  for (i = 0; i < 8; i++) pronto(i, (unsigned long)i + 1, 50);
  tex_memoria_livre(250);
  tex_pressao_reproducao(1);
  tex_memoria_livre(92);
  tex_novo_quadro();
  assert(pressaoPlay == 20 && bytesUsados <= um * 2);
  puts("ok  webOS steady pressure, visible floor, hysteresis and G4 playback");

  // 2. With no warning, nothing changes: a cache full at the ceiling stays at the ceiling.
  limpar();
  orcamento = um * 8;
  for (i = 0; i < 8; i++) pronto(i, (unsigned long)i + 1, 50);   // todos frios
  podar();
  assert(tex_despejos == 0 && bytesUsados == um * 8);
  puts("ok  sem aviso nao despeja");

  // 3. Aviso CRITICO (15 = 40%): o proximo quadro despeja frios ate caber.
  limpar();
  orcamento = um * 10;
  for (i = 0; i < 8; i++) pronto(i, (unsigned long)i + 1, 50);
  tex_pressao_memoria(15);
  assert(pressaoPct == 40);
  tex_novo_quadro();
  assert(bytesUsados <= um * 4);              // 40% de 10 = 4
  assert(tex_despejos == 4);
  assert(itens[0].estado == VAZIO && itens[7].estado == PRONTO);   // LRU: sai o de menor uso
  puts("ok  aviso critico despeja frios no quadro seguinte");

  // 4. NUNCA despeja arte quente (desenhada neste quadro), nem sob aviso.
  limpar();
  orcamento = um * 10;
  for (i = 0; i < 6; i++) pronto(i, (unsigned long)i + 1, 100);  // todos quentes
  tex_pressao_memoria(80);
  tex_novo_quadro();
  assert(tex_despejos == 0 && bytesUsados == um * 6);
  puts("ok  arte quente fica, mesmo sob aviso");

  // 5. A weaker warning after a strong one does not loosen it.
  limpar();
  orcamento = um * 10;
  tex_pressao_memoria(15);
  tex_pressao_memoria(5);
  assert(pressaoPct == 40);
  puts("ok  aviso fraco nao afrouxa o forte");

  // 6. O teto volta sozinho passado o prazo.
  limpar();
  orcamento = um * 10;
  tex_pressao_memoria(15);
  pressaoAte = SDL_GetTicks() - 1;           // prazo vencido
  assert(pressaoAtiva() && pressaoPct == 75);
  assert(limiteBytes() == orcamento / 100 * 75);
  testTicks += 5001;
  assert(!pressaoAtiva() && pressaoPct == 100);
  assert(limiteBytes() == orcamento);
  puts("ok  timed trim recovers gradually before returning to full budget");

  // 7. A level with no effect (< 5) turns nothing on.
  limpar();
  tex_pressao_memoria(0);
  assert(pressaoPct == 100 && !pressaoAtiva());
  puts("ok  nivel baixo nao liga a pressao");

  // 8. PLAYBACK (tex_pressao_reproducao): only Android turns it on (here the define does not exist, so the ceiling
  //    is 100%% and nothing changes): the rule in C that holds on any platform is that closing the video gives back
  //    the whole ceiling.
  limpar();
  orcamento = um * 10;
  orcMemTotal = 2400;                       // a TCL do incidente
#ifdef NV_ANDROID
  assert(tex_pressao_play_pct() == 40);     // < 3 GB
  assert((orcMemTotal = 4096, tex_pressao_play_pct()) == 75);
  assert((orcMemTotal = 2048, tex_pressao_play_pct()) == 40);
  orcMemTotal = 2400;
  tex_pressao_reproducao(1);
  assert(pressaoPlay == 40);
  for (i = 0; i < 8; i++) pronto(i, (unsigned long)i + 1, 50);
  tex_novo_quadro();
  assert(bytesUsados <= um * 4);            // 40%% de 10
  assert(tex_despejos == 4);
  tex_pressao_reproducao(0);                // fechou o video: teto volta
  assert(pressaoPlay == 100 && limiteBytes() == orcamento);
#else
  // webOS/.tpk: the floor band comes from MemAvailable (pressaoPlayMin, armed by tex_memoria_livre). Without
  // tightness: 100, the whole cache even with video (rev #415: smaller caps only with low memory).
  orcMemTotal = 2400;
  assert(tex_pressao_play_pct() == 100);
  tex_memoria_livre(250);                  // G4 apertada: faixa 20
  assert(pressaoPlayMin == 20 && tex_pressao_play_pct() == 20);
  tex_pressao_reproducao(1);
  assert(pressaoPlay == 20);
  tex_pressao_reproducao(0);
  assert(pressaoPlay == 100);               // o trim de 250 MB segue vivo: so o piso voltou
#endif
  puts("ok  reproducao aperta o teto e devolve ao fechar");

#ifndef NV_ANDROID
  // 9. #415: the floor band is MemAvailable. A player opened with 900 MB free does NOT tighten the cache (C9/TCL
  //     intact); the same one opened at 250 MB is born at the floor: the pipeline's peak comes before the memory drops to zero.
  limpar();
  orcamento = um * 10;
  orcMemTotal = 2400;
  for (i = 0; i < 8; i++) pronto(i, (unsigned long)i + 1, 50);
  tex_memoria_livre(900);
  tex_pressao_reproducao(1);                 // player abriu, memoria sobrando
  assert(pressaoPlay == 100);
  tex_novo_quadro();
  assert(tex_despejos == 0);
  tex_memoria_livre(-1);                     // without /proc: nothing changes
  assert(pressaoPlay == 100 && pressaoLivrePct == 100);
  tex_memoria_livre(250);                    // apertou com o player aberto
  assert(pressaoPlayMin == 20 && pressaoPlay == 20);
  tex_novo_quadro();
  assert(bytesUsados <= um * 2 && tex_despejos == 6);
  tex_pressao_reproducao(0);                 // fechou: o piso volta (o trim segue)
  assert(pressaoPlay == 100);
  puts("ok  reproducao so aperta o teto com memoria baixa");

  // 9c. The playback floor does NOT kill DECODED: the sup of a decode that the pump has not yet picked up survives the
  //     frame (OSD/posplay ask for art with the player open). Not even the 50%% band (<300 MB) kills it: soltarCpu only
  //     runs at the hard level (<=25%%, <150 MB); otherwise the OSD art would enter decode->kill->decode over the 30 s
  //     window (rev #415).
  limpar();
  orcamento = um * 10;
  tex_memoria_livre(250);                    // piso armado, banda de 50%%
  tex_pressao_reproducao(1);
  itens[0].estado = DECODIFICADO;
  itens[0].sup = SDL_CreateRGBSurfaceWithFormat(0, 64, 64, 32, SDL_PIXELFORMAT_ABGR8888);
  assert(itens[0].sup);
  assert(pressaoLivrePct == 50);             // sampled pressure stays active
  tex_novo_quadro();
  assert(itens[0].sup && itens[0].estado == DECODIFICADO);
  tex_pressao_memoria(80);                   // aviso DURO de verdade
  tex_novo_quadro();
  assert(itens[0].sup == NULL && itens[0].estado == VAZIO);
  tex_pressao_reproducao(0);
  puts("ok  piso e banda de 50% nao matam decode pronto");

  // 9b. The report with margin decides nothing: not at 600 MB (above the old 512 threshold) and not with the player
  //     open: 100%% on both sides.
  limpar();
  orcamento = um * 10;
  tex_memoria_livre(600);
  assert(pressaoPlayMin == 100 && pressaoPlay == 100);
  puts("ok  relatorio com memoria de sobra nao arma o piso");

  // 10. Player open with the G4 at 250 MB free: the floor is already armed at opening; it stays there while the video
  //     lasts, and returns on closing. A comfortable band in the middle does not loosen it (video open under
  //     intermittent pressure).
  limpar();
  orcamento = um * 10;
  orcMemTotal = 2400;
  for (i = 0; i < 8; i++) pronto(i, (unsigned long)i + 1, 50);
  tex_memoria_livre(250);
  tex_pressao_reproducao(1);                 // avisarCascaAberto(1)
  assert(pressaoPlay == 20 && pressaoLivrePct == 50);
  tex_novo_quadro();
  assert(bytesUsados <= um * 2 && tex_despejos == 6);
  tex_memoria_livre(600);                    // folga momentanea
  assert(pressaoPlayMin == 100 && pressaoPlay == 20);
  tex_pressao_reproducao(0);                 // player fechou
  assert(pressaoPlay == 100);
  puts("ok  player com pouca memoria desce o cache ao piso e solta ao fechar");

  // 11. The warning (< 150 MB) without a player: ceiling at 25%% and eviction on the next frame.
  limpar();
  orcamento = um * 10;
  for (i = 0; i < 8; i++) pronto(i, (unsigned long)i + 1, 50);
  tex_memoria_livre(92);
  assert(pressaoLivrePct == 25 && pressaoPlayMin == 20 && pressaoPlay == 100);
  tex_novo_quadro();
  assert(bytesUsados <= um * 2 + um / 2 && tex_despejos == 6);
  puts("ok  aviso de memoria despeja arte fria");

  // 12. tex_aliviar evicts right away, without waiting for the frame, and also the CPU buffers: a DECODED surface never
  //     drawn, the `bruto` of a queued request and FAILED slots become free. Without this, the caller's malloc_trim
  //     gave back only the heap's edges.
  limpar();
  orcamento = um * 10;
  for (i = 0; i < 8; i++) pronto(i, (unsigned long)i + 1, 50);
  // Item 0 becomes a ready decode never drawn (no tex: pure sup).
  itens[0].estado = DECODIFICADO;
  itens[0].sup = SDL_CreateRGBSurfaceWithFormat(0, 64, 64, 32, SDL_PIXELFORMAT_ABGR8888);
  itens[0].tex = 0;
  bytesUsados -= bytesTextura(&itens[0]);    // sup does not count against the budget
  assert(itens[0].sup);
  // Item 1 falhou com bytes baixados pendentes.
  itens[1].estado = FALHOU;
  itens[1].falhas = 3;
  itens[1].bruto = malloc(4096); itens[1].nBruto = 4096;
  itens[1].tex = 0;
  bytesUsados -= bytesTextura(&itens[1]);
  tex_aliviar();
  assert(pressaoPct == 25);
  assert(itens[0].sup == NULL && itens[0].estado == VAZIO);
  assert(itens[1].bruto == NULL && itens[1].estado == VAZIO);
  assert(bytesUsados <= um * 2 + um / 2);
  puts("ok  aliviar despeja arte pronta, bytes em fila e falhas");

  // 12b. PENDING with `bruto` goes too; a cold READY follows the pruning rule.
  limpar();
  orcamento = um * 10;
  for (i = 0; i < 4; i++) pronto(i, (unsigned long)i + 1, 50);
  itens[4].estado = PENDENTE;
  snprintf(itens[4].caminho, sizeof itens[4].caminho, "pend");
  itens[4].bruto = malloc(2048); itens[4].nBruto = 2048;
  // Item 5 pending ALREADY QUEUED: the slot cannot become EMPTY (the queue is a ring of indexes), but the downloaded
  // bytes go.
  itens[5].estado = PENDENTE; itens[5].naFilaDec = 1;
  snprintf(itens[5].caminho, sizeof itens[5].caminho, "pend2");
  itens[5].bruto = malloc(2048); itens[5].nBruto = 2048;
  tex_aliviar();
  assert(itens[4].bruto == NULL && itens[4].estado == VAZIO);
  assert(itens[5].bruto == NULL && itens[5].estado == PENDENTE);
  puts("ok  aliviar solta bruto de pedido pendente");
#endif

  // 13. Reopening the pipeline after an error: below the floor it eases and reads again; still below, it does not reopen.
  livres[0] = 92; livres[1] = 92; nLivre = 0; aliviou = 0;
  assert(!memlog_pode_reabrir(livreFalso, aliviarFalso) && aliviou == 1);
  livres[0] = 92; livres[1] = 200; nLivre = 0; aliviou = 0;
  assert(memlog_pode_reabrir(livreFalso, aliviarFalso) && aliviou == 1);
  livres[0] = 400; nLivre = 0; aliviou = 0;
  assert(memlog_pode_reabrir(livreFalso, aliviarFalso) && aliviou == 0);
  livres[0] = -1; nLivre = 0; aliviou = 0;
  assert(memlog_pode_reabrir(livreFalso, aliviarFalso) && aliviou == 0);
  puts("ok  reabrir apos erro so com memoria acima do piso");
  puts("PASS: texpressao");

  return 0;
}
