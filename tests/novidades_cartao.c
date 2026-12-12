// The CURRENT VERSION'S NEWS CARD (novidades_cartao.h), with no window and no network:
// when it opens, what it records, the chain with the old cards (2.0.1 and 2.0.2 never
// open after it), the Home door (never over the player or the title page), the pages
// and the buttons, and what each platform sees. Each scenario clears the marks and
// forgets the decisions, like a fresh app launch.
//   bash tests/novidades_cartao.sh
#include "novidades_cartao.h"
#include "novidades20.h"
#include "novidades201.h"
#include "novidades202.h"
#include "dados.h"
#include "apoio.h"
#include "qr.h"
#include "ajustes.h"
#include "idioma.h"
#include "idiomacod.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int existe(const char *a) { char *s = dados_ler(a); int ok = s != NULL; free(s); return ok; }

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  novcartao_evento(&e);
}

// One app launch: the disk marks stay, the session's decisions do not.
static void novaSessao(void) {
  novcartao_teste_esquecer();
  novidades202_teste_esquecer();
  novidades201_teste_esquecer();
}

static void limpar(void) {
  dados_apagar(novcartao_arquivo());
  dados_apagar(N202_ARQ);
  dados_apagar(N201_ARQ);
  dados_apagar("novidades-203.txt");
  dados_apagar("novidades-204.txt");
  dados_apagar("novidades-20-guia.txt");
  novaSessao();
}

// THE HOME FRAME AS app.c RUNS IT (refresh, "primeira vez"): the current card decides
// first, with its door; the old ones only with the same door.
static void quadroHome(int homePronta, int player, int detalhe) {
  novcartao_decidir(homePronta, player, detalhe);
  if (homePronta && !player && !detalhe) {
    novidades202_primeira_vez();
    novidades201_primeira_vez();
  }
}

static void instalacaoNova(void) {
  limpar();
  quadroHome(1, 0, 0);
  assert(!novcartao_aberto());
  assert(existe(novcartao_arquivo()));
  assert(!novidades202_aberto() && !novidades201_aberto());
  assert(existe(N202_ARQ) && existe(N201_ARQ));
  puts("PASS: instalacao nova: o guia da 2.0 abre, este cartao fica visto (e os antigos)");
}

static void vindoDa202(void) {
  limpar();
  dados_gravar("novidades-20-guia.txt", "1\n");
  dados_gravar(N202_ARQ, "1\n");
  dados_gravar(N201_ARQ, "1\n");
  quadroHome(1, 0, 0);
  assert(novcartao_aberto());
  assert(!existe(novcartao_arquivo()));   // only when closed
  tecla(SDLK_ESCAPE);                      // Going back on the first page = Agora nao
  assert(!novcartao_aberto() && existe(novcartao_arquivo()));
  // Another session: it does not open again, and the old ones don't either.
  novaSessao();
  quadroHome(1, 0, 0);
  assert(!novcartao_aberto() && !novidades202_aberto() && !novidades201_aberto());
  puts("PASS: vindo da 2.0.2: abre uma vez, grava a marca, nao volta");
}

// The 2.0.3 mark must not hide the hotfix; the new mark only comes when closed.
static void vindoDa203(void) {
  limpar();
  dados_gravar("novidades-20-guia.txt", "1\n");
  dados_gravar("novidades-203.txt", "1\n");
  quadroHome(1, 0, 0);
  assert(novcartao_aberto() && !existe("novidades-208.txt"));
  tecla(SDLK_ESCAPE);
  assert(existe("novidades-203.txt") && existe("novidades-208.txt"));
  novaSessao();
  quadroHome(1, 0, 0);
  assert(!novcartao_aberto());
  puts("PASS: vindo da 2.0.3: marca independente, abre uma vez");
}

// The 2.0.4 marker must not hide the 2.0.8 card.
static void vindoDa204(void) {
  limpar();
  dados_gravar("novidades-20-guia.txt", "1\n");
  dados_gravar("novidades-203.txt", "1\n");
  dados_gravar("novidades-204.txt", "1\n");
  quadroHome(1, 0, 0);
  assert(novcartao_aberto() && !existe("novidades-208.txt"));
  tecla(SDLK_ESCAPE);
  assert(existe("novidades-204.txt") && existe("novidades-208.txt"));
  novaSessao();
  quadroHome(1, 0, 0);
  assert(!novcartao_aberto());
  puts("PASS: vindo da 2.0.4: marca independente, abre uma vez");
}

static void correnteAntigos(void) {
  // Coming from 2.0.0 or 2.0.1: the guide was already seen and no 2.0.x card. Opens the
  // current one; the 2.0.2 and 2.0.1 ones DO NOT open, not in the same frame, not after
  // it closes, not in another session.
  limpar();
  dados_gravar("novidades-20-guia.txt", "1\n");
  quadroHome(1, 0, 0);
  assert(novcartao_aberto());
  assert(!novidades202_aberto() && !novidades201_aberto());
  assert(existe(N202_ARQ) && existe(N201_ARQ));
  tecla(SDLK_LEFT);
  tecla(SDLK_RETURN);                      // Agora nao
  assert(!novcartao_aberto());
  quadroHome(1, 0, 0);
  assert(!novidades202_aberto() && !novidades201_aberto());
  novaSessao();
  quadroHome(1, 0, 0);
  assert(!novcartao_aberto() && !novidades202_aberto() && !novidades201_aberto());
  // Even with the current mark and WITHOUT the old ones (disk of a test version, file
  // deleted by hand): the old one does not open after the current one.
  dados_apagar(N202_ARQ);
  dados_apagar(N201_ARQ);
  novaSessao();
  quadroHome(1, 0, 0);
  assert(!novcartao_aberto() && !novidades202_aberto() && !novidades201_aberto());
  puts("PASS: o cartao da 2.0.2 (e o da 2.0.1) nunca abre depois do da versao atual");
}

static void portaDaHome(void) {
  // With the player or the title page open, it does not open AND does not spend the
  // decision: it opens on the first frame in which the Home is free.
  limpar();
  dados_gravar("novidades-20-guia.txt", "1\n");
  quadroHome(1, 1, 0);
  assert(!novcartao_aberto() && !existe(N202_ARQ));
  quadroHome(1, 0, 1);
  assert(!novcartao_aberto());
  quadroHome(1, 1, 1);
  assert(!novcartao_aberto());
  quadroHome(0, 0, 0);                     // another screen, or the Home still mounting
  assert(!novcartao_aberto());
  quadroHome(1, 0, 0);
  assert(novcartao_aberto());
  tecla(SDLK_ESCAPE);
  assert(!novcartao_aberto());
  puts("PASS: nunca abre por cima do player nem da pagina do titulo; espera a Home");
}

static void paginas(void) {
  int n, i;
  limpar();
  novcartao_teste_plataforma(NOV_LG);
  novcartao_abrir();
  n = novcartao_paginas();
  assert(n >= 2);
  assert(novcartao_pagina() == 0 && novcartao_foco() == 1);
  // OK em Continuar anda ate "Apoie o projeto"; Concluir fecha e grava.
  for (i = 1; i < n; i++) { tecla(SDLK_RETURN); assert(novcartao_aberto() && novcartao_pagina() == i); }
  // Back (key) goes back one page; OK on Back does too.
  tecla(SDLK_ESCAPE);
  assert(novcartao_aberto() && novcartao_pagina() == n - 2);
  tecla(SDLK_RETURN);
  assert(novcartao_pagina() == n - 1);
  tecla(SDLK_LEFT);
  tecla(SDLK_RETURN);
  assert(novcartao_aberto() && novcartao_pagina() == n - 2 && novcartao_foco() == 1);
  tecla(SDLK_RETURN);
  tecla(SDLK_RETURN);                      // Concluir
  assert(!novcartao_aberto() && existe(novcartao_arquivo()));
  // Left/right do not leave the two buttons.
  novcartao_abrir();
  tecla(SDLK_LEFT); tecla(SDLK_LEFT);
  assert(novcartao_foco() == 0);
  tecla(SDLK_RIGHT); tecla(SDLK_RIGHT);
  assert(novcartao_foco() == 1);
  tecla(SDLK_ESCAPE);
  assert(!novcartao_aberto());
  printf("PASS: %d paginas (a ultima e Apoie o projeto); Continuar, Voltar e Concluir\n", n);
}

static void plataformas(void) {
  int lg, tpk, wgt, and;
  novcartao_teste_plataforma(NOV_LG);
  lg = novcartao_itens_visiveis();
  assert(novcartao_cenas() == 4);   // Four illustrated highlights on every platform.
  novcartao_teste_plataforma(NOV_TPK);
  tpk = novcartao_itens_visiveis();
  assert(novcartao_cenas() == 4);
  novcartao_teste_plataforma(NOV_WGT);
  wgt = novcartao_itens_visiveis();
  assert(novcartao_cenas() == 4);
  novcartao_teste_plataforma(NOV_ANDROID);
  and = novcartao_itens_visiveis();
  assert(novcartao_cenas() == 4);
  assert(lg == 29 && tpk == 31 && wgt == 28 && and == 32);
  assert(novcartao_paginas() >= 3 && novcartao_paginas() <= 24);  // itens e apoio
  novcartao_teste_plataforma(NOV_OUTRAS);
  assert(novcartao_itens_visiveis() == 35);
  assert(novcartao_paginas() >= 2);
  novcartao_teste_plataforma(0);
  printf("PASS: itens por plataforma: LG %d, .tpk %d, .wgt %d, Android %d\n", lg, tpk, wgt, and);
}

static void discord(void) {
  Qr qr;
  // The third code exists, but it is not part of the donations enumerator.
  assert(!strcmp(apoio_url(APOIO_N), "https://discord.gg/9NWr6SHyzJ"));
  assert(!strcmp(apoio_url_curta(APOIO_N), "discord.gg/9NWr6SHyzJ"));
  assert(!strcmp(apoio_nome(APOIO_N), "Discord"));
  assert(!strcmp(NV_URL_DISCORD, apoio_url(APOIO_DISCORD)));
  assert(apoio_n() == 2 && apoio_qual(2) == -1);
  for (int i = 0; i < apoio_n(); i++) assert(apoio_qual(i) != APOIO_N);
  assert(qr_gerar(&qr, apoio_url(APOIO_N)) && qr.lado > 0);
  puts("PASS: Discord com URL correta e QR geravel, fora das doacoes");
}

static void espacamento(void) {
  FILE *f;
  char caminho[700];
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dados_dir());
  f = fopen(caminho, "w"); assert(f);
  fputs("idioma 0\nfonteInterface 3\n", f); fclose(f);
  ajustes_dir(dados_dir());
  assert(txt_iniciar("deploy/app", 1)); // TTF only; no window or GL context
  novcartao_teste_plataforma(NOV_OUTRAS);
  novcartao_abrir();
  assert(novcartao_cenas() == 4);
  float primeiraAltura = novcartao_teste_altura_item(0);
  assert(primeiraAltura >= 64);
  assert(txt_rasterizadas == 0);
  int paginas = novcartao_paginas();
  for (int i = 0; i < 120; i++) {
    txt_novo_quadro(); novcartao_atualizar(1.0f / 60.0f, 0);
    assert(novcartao_paginas() == paginas);
    assert(novcartao_teste_altura_item(0) == primeiraAltura);
  }
  for (int idi = 0; idi < IDIOMA_N; idi++) {
    f = fopen(caminho, "w"); assert(f);
    fprintf(f, "idioma %d\nfonteInterface 3\n", idi); fclose(f);
    ajustes_dir(dados_dir());
    assert(ajustes_idioma() == idi);
    novcartao_atualizar(0, 0); // changes the language with the card still open
    for (int i = 0; i < novcartao_itens_visiveis(); i++)
      assert(novcartao_teste_altura_item(i) >= 64);
    assert(txt_rasterizadas == 0);
    assert(novcartao_paginas() >= 3 && novcartao_paginas() <= 24);
    assert(txt_bloco(TXT_CAPTION, "Dúvidas, bugs e builds de teste.",
      0, 0, 0, 0, 0, 300, 28, 0, 0) <= 84);
  }
  f = fopen(caminho, "w"); assert(f);
  fputs("idioma 0\nfonteInterface 3\n", f); fclose(f);
  ajustes_dir(dados_dir()); novcartao_atualizar(0, 0);
  // The same breaker on distinct paths, no GL: hard break, CJK, ceiling.
  assert(txt_bloco_corta(TXT_CAPTION, "Uma frase que ocupa varias linhas", 0, 0, 0, 0, 0, 80, 30, 0, 2) == 60);
  assert(txt_bloco_corta(TXT_CAPTION, "Uma\nOutra", 0, 0, 0, 0, 0, 1014, 30, 0, 2) == 60);
  assert(txt_bloco_corta(TXT_CAPTION, "Uma frase longa", 0, 0, 0, 0, 0, 1, 30, 0, 1) == 30);
  assert(txt_bloco(TXT_CAPTION, "字幕字幕字幕", 0, 0, 0, 0, 0, 40, 30, 0, 0) > 30);
  assert(txt_rasterizadas == 0); // measuring creates no textures and does not depend on the budget
  txt_encerrar();
  puts("PASS: pt/Montserrat sem vao extra; alturas e paginas estaveis por 120 quadros");
  printf("PASS: troca de idioma com cartao aberto nos %d idiomas; sem rasterizacao\n", IDIOMA_N);
}

int main(int argc, char **argv) {
  const char *dir = getenv("NUVIO_DADOS");
  if (!dir || !dir[0]) return 2;
  dados_iniciar(dir);
  if (strcmp(dados_dir(), dir)) return 2;
  if (argc > 1) {
    if (!strcmp(argv[1], "discord")) discord();
    else espacamento();
    return 0;
  }
  assert(!strcmp(novcartao_versao(), "2.0.8"));
  assert(!strcmp(novcartao_arquivo(), "novidades-208.txt"));
  instalacaoNova();
  vindoDa202();
  vindoDa203();
  vindoDa204();
  correnteAntigos();
  portaDaHome();
  paginas();
  plataformas();
  discord();
  espacamento();
  puts("novidades_cartao: ok");
  return 0;
}
