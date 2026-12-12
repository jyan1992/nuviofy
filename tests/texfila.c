// The texture cache queue: the URGENT one jumps ahead, the rest keep their order.
//
// WHY THIS TEST EXISTS. Issue #55 by @rawldon measured `[hero] arte atrasada
// chegou em 12249 ms (prazo e 400)` with `pend=17` on the log panel: the art
// that fills the whole screen was waiting behind seventeen thumbnails because
// the queue was pure FIFO. The order of a queue is the kind of thing that breaks
// silently, there is no screen that shows "the hero jumped the queue", so it is
// exercised here.
#include "../src/sdlcompat.h"
#include "nvtmp.h"
#include <SDL2/SDL_image.h>
#include <unistd.h>

static SDL_mutex *raceMtx;
static SDL_cond *raceCond;
static int racePopped;
static int raceRelease;

static void nv_tex_test_after_pop(void) {
  SDL_LockMutex(raceMtx);
  racePopped = 1;
  SDL_CondSignal(raceCond);
  while (!raceRelease) SDL_CondWait(raceCond, raceMtx);
  SDL_UnlockMutex(raceMtx);
}

#define NV_TEX_TEST_AFTER_POP nv_tex_test_after_pop
#define NV_TEX_TEST_BEFORE_DISK_LOCK nv_tex_test_after_pop
#include "../src/tex_cache.c"
#include <assert.h>
#include <stdio.h>

static void encher(int *f, int *ini, int *fim, const int *idx, int n) {
  int k;
  *ini = *fim = 0;
  for (k = 0; k < MAX_ITENS_ABS; k++) itens[k].urgente = 0;
  for (k = 0; k < n; k++) { f[*fim] = idx[k]; *fim = (*fim + 1) % MAX_FILA; }
}

static void prepararApi(void) {
  memset(itens, 0, sizeof itens);
  nMax = 8;
  filaIni = filaFim = 0;
  decIni = decFim = 0;
  mtx = SDL_CreateMutex();
  cond = SDL_CreateCond();
  condDec = SDL_CreateCond();
  condLivre = SDL_CreateCond();
  rodando = 1;
  assert(mtx && cond && condDec && condLivre);
}

static int itemPorNome(const char *nome) {
  int i;
  for (i = 0; i < nMax; i++)
    if (!strcmp(itens[i].caminho, nome)) return i;
  return -1;
}

static void limparApi(void) {
  rodando = 0;
  SDL_DestroyCond(condLivre);
  SDL_DestroyCond(condDec);
  SDL_DestroyCond(cond);
  SDL_DestroyMutex(mtx);
  condLivre = condDec = cond = NULL;
  mtx = NULL;
}

static int lifecycleStarted, lifecycleClosed;
static int protegerDuranteEncerramento(void *path) {
  return discoProtegido((const char *)path, NULL);
}
static int encerrarDuranteProtecao(void *unused) {
  (void)unused;
  SDL_LockMutex(raceMtx);
  lifecycleStarted = 1; SDL_CondBroadcast(raceCond);
  SDL_UnlockMutex(raceMtx);
  tex_encerrar();
  SDL_LockMutex(raceMtx);
  lifecycleClosed = 1; SDL_CondBroadcast(raceCond);
  SDL_UnlockMutex(raceMtx);
  return 0;
}

int main(void) {
  int f[MAX_FILA], ini, fim, k;
  int ordem[6] = { 10, 11, 12, 13, 14, 15 };

  // 1. NO URGENT ONE, IT IS FIFO, which is the usual behaviour.
  encher(f, &ini, &fim, ordem, 6);
  for (k = 0; k < 6; k++) assert(tirarFila(f, &ini, fim) == ordem[k]);
  assert(ini == fim);
  puts("ok  sem urgente a fila continua FIFO");

  // 2. THE URGENT ONE IN THE MIDDLE COMES OUT FIRST, and the others keep their
  //    arrival order. This is the order that makes the row appear from left to right.
  encher(f, &ini, &fim, ordem, 6);
  itens[13].urgente = 1;
  assert(tirarFila(f, &ini, fim) == 13);
  { int esperado[5] = { 10, 11, 12, 14, 15 };
    for (k = 0; k < 5; k++) assert(tirarFila(f, &ini, fim) == esperado[k]); }
  puts("ok  urgente do meio fura e o resto mantem a ordem");

  // 3. URGENT AT THE HEAD shuffles nothing.
  encher(f, &ini, &fim, ordem, 6);
  itens[10].urgente = 1;
  for (k = 0; k < 6; k++) assert(tirarFila(f, &ini, fim) == ordem[k]);
  puts("ok  urgente na cabeca sai como sairia");

  // 4. THE LAST ONE in the queue also jumps ahead: this is the #55 case, the hero
  //    is requested AFTER the row's posters that were already queued.
  encher(f, &ini, &fim, ordem, 6);
  itens[15].urgente = 1;
  assert(tirarFila(f, &ini, fim) == 15);
  { int esperado[5] = { 10, 11, 12, 13, 14 };
    for (k = 0; k < 5; k++) assert(tirarFila(f, &ini, fim) == esperado[k]); }
  puts("ok  urgente no fim fura a fila inteira");

  // 5. TWO URGENT ones come out before the normal ones, and between themselves
  //    they respect arrival order.
  encher(f, &ini, &fim, ordem, 6);
  itens[12].urgente = 1; itens[14].urgente = 1;
  assert(tirarFila(f, &ini, fim) == 12);
  assert(tirarFila(f, &ini, fim) == 14);
  { int esperado[4] = { 10, 11, 13, 15 };
    for (k = 0; k < 4; k++) assert(tirarFila(f, &ini, fim) == esperado[k]); }
  puts("ok  dois urgentes saem na ordem de chegada entre si");

  // 5b. LOGO (nivel 2) fura ate o urgente de tela cheia (nivel 1); dois logos
  //     seguem a ordem de chegada; o resto continua FIFO.
  encher(f, &ini, &fim, ordem, 6);
  itens[11].urgente = 1; itens[14].urgente = 2; itens[15].urgente = 2;
  assert(tirarFila(f, &ini, fim) == 14);
  assert(tirarFila(f, &ini, fim) == 15);
  assert(tirarFila(f, &ini, fim) == 11);
  { int esperado[3] = { 10, 12, 13 };
    for (k = 0; k < 3; k++) assert(tirarFila(f, &ini, fim) == esperado[k]); }
  puts("ok  logo (nivel 2) fura ate o fundo de tela cheia");

  // 6. THE QUEUE THAT WRAPS AROUND the circular array. The classic bug of this
  //    kind of code lives here: with ini > fim the "pull to the front" crosses zero.
  { int idx[4] = { 20, 21, 22, 23 };
    ini = fim = MAX_FILA - 2;
    for (k = 0; k < MAX_ITENS_ABS; k++) itens[k].urgente = 0;
    for (k = 0; k < 4; k++) { f[fim] = idx[k]; fim = (fim + 1) % MAX_FILA; }
    assert(ini > fim);                 // wrapped around indeed
    itens[23].urgente = 1;             // the last one, already past zero
    assert(tirarFila(f, &ini, fim) == 23);
    { int esperado[3] = { 20, 21, 22 };
      for (k = 0; k < 3; k++) assert(tirarFila(f, &ini, fim) == esperado[k]); }
    assert(ini == fim); }
  puts("ok  fila circular que deu a volta tambem reordena certo");

  // 7. AUTOMATIC BACKGROUND IS NOT URGENT HERO. This one uses the real tex_cache
  // functions, instead of copying the policy into a fixture: the prefetch path
  // (`tex_obter`) enters the network queue; the local path goes straight to the
  // decode queue, without taking a network worker or blocking the UI.
  prepararApi();
  assert(tex_obter("/app/art/icones/menu.png") == 0);
  assert(tex_obter("https://catalogo/fundo-auto.jpg") == 0);
  { int icon = itemPorNome("/app/art/icones/menu.png");
    int autoBg = itemPorNome("https://catalogo/fundo-auto.jpg");
    assert(icon >= 0 && autoBg >= 0);
    assert(!itens[icon].urgente && !itens[autoBg].urgente);
    assert(itens[icon].localDireto && itens[icon].naFilaDec);
    assert(!itens[autoBg].localDireto);
    assert(tirarFila(filaDec, &decIni, decFim) == icon);
    itens[icon].naFilaDec = 0;
    assert(tirarFila(fila, &filaIni, filaFim) == autoBg); }
  limparApi();
  puts("ok  prefetch de fundo automatico cede aos icones locais");

  // 8. PROMOTION ONLY AFTER THE PREFETCH IS READY. The hero request that raises
  // the final quality of a reservation already present carries on as normal:
  // even if an icon arrives later, the reservation gains no artificial priority.
  prepararApi();
  assert(tex_obter("https://catalogo/fundo-auto.jpg") == 0);
  { int autoBg = itemPorNome("https://catalogo/fundo-auto.jpg");
    assert(autoBg >= 0);
    itens[autoBg].estado = PRONTO;
    itens[autoBg].tex = 42;
    itens[autoBg].w = 640;
    itens[autoBg].h = 360;
    itens[autoBg].tetoUsado = 640;
    itens[autoBg].fonteW = 1920;
    assert(tex_obter_hero("https://catalogo/fundo-auto.jpg") == 0);
    assert(!itens[autoBg].urgente);
    assert(itens[autoBg].estado == PENDENTE);
    assert(tirarFila(fila, &filaIni, filaFim) == autoBg); }
  limparApi();
  puts("ok  promocao do fundo automatico para hero continua normal");

  // 9. CUSTOM ART KEEPS THE HERO PRIORITY. The fix does not change the image the
  // account chose: when it asks for hero directly, it still jumps the poster queue.
  prepararApi();
  assert(tex_obter("/app/art/icones/menu.png") == 0);
  assert(tex_obter_hero("https://conta/fundo-custom.jpg") == 0);
  { int custom = itemPorNome("https://conta/fundo-custom.jpg");
    int icon = itemPorNome("/app/art/icones/menu.png");
    assert(custom >= 0 && icon >= 0 && itens[custom].urgente);
    assert(tirarFila(fila, &filaIni, filaFim) == custom);
    assert(itens[icon].localDireto && itens[icon].naFilaDec);
    assert(tirarFila(filaDec, &decIni, decFim) == icon); }
  limparApi();
  puts("ok  fundo customizado continua urgente");

  // 10. A FULL LOCAL CACHE DOES NOT BLOCK. The item stays PENDING without
  // duplicating the queue; when a slot opens, the next request places it exactly once.
  prepararApi();
  decIni = 0; decFim = MAX_FILA - 1;
  assert(tex_obter("/app/art/icones/menu.png") == 0);
  { int icon = itemPorNome("/app/art/icones/menu.png");
    assert(icon >= 0 && itens[icon].localDireto && !itens[icon].naFilaDec);
    decIni = decFim = 0;
    assert(tex_obter("/app/art/icones/menu.png") == 0);
    assert(itens[icon].naFilaDec);
    assert(tirarFila(filaDec, &decIni, decFim) == icon); }
  limparApi();
  puts("ok  local nao espera fila cheia e reenfileira sem duplicar");

  // 11. THE DECODE IN PROGRESS ALSO BLOCKS DUPLICATION. The barrier sits between
  // taking it off the queue and reading the BMP: while the thread is stopped with
  // PENDING, several UI requests must observe the same active job, and not create
  // a second decode entry.
  {
    const char *path = nvt("/nuvio-texfila-race.bmp");
    SDL_Surface *bmp = SDL_CreateRGBSurface(0, 8, 8, 32,
                                             0x00ff0000, 0x0000ff00,
                                             0x000000ff, 0xff000000);
    SDL_Thread *worker;
    int idx, q;
    assert(bmp);
    SDL_FillRect(bmp, NULL, SDL_MapRGBA(bmp->format, 31, 97, 211, 255));
    assert(SDL_SaveBMP(bmp, path) == 0);
    SDL_FreeSurface(bmp);
    prepararApi();
    raceMtx = SDL_CreateMutex(); raceCond = SDL_CreateCond();
    assert(raceMtx && raceCond);
    racePopped = 0; raceRelease = 0;
    dirCache[0] = 0;
    assert(tex_obter(path) == 0);
    idx = itemPorNome(path);
    assert(idx >= 0 && itens[idx].naFilaDec);
    worker = SDL_CreateThread(threadDecode, "tex-race", NULL);
    assert(worker);
    SDL_LockMutex(raceMtx);
    while (!racePopped) SDL_CondWait(raceCond, raceMtx);
    SDL_UnlockMutex(raceMtx);
    for (q = 0; q < 8; q++) assert(tex_obter(path) == 0);
    SDL_LockMutex(mtx);
    assert(decIni == decFim);
    assert(itens[idx].naFilaDec);
    SDL_UnlockMutex(mtx);
    SDL_LockMutex(raceMtx);
    raceRelease = 1; SDL_CondSignal(raceCond);
    SDL_UnlockMutex(raceMtx);
    SDL_Delay(50);
    SDL_LockMutex(mtx); rodando = 0; SDL_CondSignal(condDec); SDL_UnlockMutex(mtx);
    SDL_WaitThread(worker, NULL);
    SDL_LockMutex(mtx);
    assert(itens[idx].estado == DECODIFICADO);
    assert(!itens[idx].naFilaDec);
    assert(itens[idx].sup != NULL);
    SDL_FreeSurface(itens[idx].sup); itens[idx].sup = NULL;
    SDL_UnlockMutex(mtx);
    SDL_DestroyCond(raceCond); SDL_DestroyMutex(raceMtx);
    raceCond = NULL; raceMtx = NULL;
    limparApi();
    unlink(path);
  }
  puts("ok  decoder ativo mantem uma unica entrada sob pedidos repetidos");

  // 12. SHUTTING DOWN WITH A DECODE PENDING ALSO FREES THE COMPRESSED BODY and the
  // two queue conditions. A restart starts without old indexes.
  prepararApi();
  itens[0].bruto = malloc(1024); assert(itens[0].bruto);
  itens[0].nBruto = 1024; itens[0].estado = PENDENTE;
  filaIni = 3; filaFim = 4; decIni = 7; decFim = 8;
  tex_encerrar();
  assert(!itens[0].bruto && !itens[0].nBruto);
  assert(!mtx && !cond && !condDec && !condLivre);
  assert(filaIni == filaFim && decIni == decFim);
  tex_encerrar(); // Encerramento repetido tambem e seguro.
  puts("ok  encerrar solta bytes, condicoes e filas pendentes");

  // 13. THE RECORDER'S PRUNING SURVIVES THE TEXTURE THREADS. It must not observe a
  // live mtx and then try to lock it when shutdown has already destroyed it. The
  // barrier holds the callback precisely in that window.
  {
    SDL_Thread *protection, *closing;
    int protected = 0;
    char path[600];
    prepararApi();
    raceMtx = SDL_CreateMutex(); raceCond = SDL_CreateCond();
    assert(raceMtx && raceCond);
    racePopped = raceRelease = lifecycleStarted = lifecycleClosed = 0;
    snprintf(dirCache, sizeof dirCache, nvt("/nuvio-texfila-cache"));
    snprintf(itens[0].caminho, sizeof itens[0].caminho, "https://teste/em-uso.jpg");
    itens[0].estado = PENDENTE;
    nomeDeCache(itens[0].caminho, path, sizeof path);
    protection = SDL_CreateThread(protegerDuranteEncerramento, "tex-protect-close", path);
    assert(protection);
    SDL_LockMutex(raceMtx);
    while (!racePopped) SDL_CondWait(raceCond, raceMtx);
    SDL_UnlockMutex(raceMtx);
    closing = SDL_CreateThread(encerrarDuranteProtecao, "tex-close-protect", NULL);
    assert(closing);
    SDL_LockMutex(raceMtx);
    while (!lifecycleStarted) SDL_CondWait(raceCond, raceMtx);
    if (!lifecycleClosed) SDL_CondWaitTimeout(raceCond, raceMtx, 100);
    assert(!lifecycleClosed);
    raceRelease = 1; SDL_CondSignal(raceCond);
    SDL_UnlockMutex(raceMtx);
    SDL_WaitThread(protection, &protected);
    SDL_WaitThread(closing, NULL);
    assert(protected && lifecycleClosed && !mtx);
    assert(!discoProtegido(path, NULL));
    SDL_DestroyCond(raceCond); SDL_DestroyMutex(raceMtx);
    raceCond = NULL; raceMtx = NULL;
  }
  puts("ok  encerramento aguarda callback de poda antes de destruir a trava");

  // #676: bounded recovery, visible work first, and low-RAM limits.
  prepararApi();
  orcMemTotal = 1236;
  orcAuto = 128;
  tex_definir_orcamento_mb(160);
  assert(orcMB == 128);
  assert(tetoDoHeroi() == 1280);
  { char resized[600];
    assert(arte_tamanho_url("https://image.tmdb.org/t/p/original/art.jpg",
                            tetoDoHeroi(), resized, sizeof resized));
    assert(strstr(resized, "/w1280/")); }
  tex_pressao_memoria(80);
  pressaoAte = SDL_GetTicks() - 1;
  assert(pressaoAtiva() && pressaoPct == 50);
  pressaoAte = SDL_GetTicks() - 5001;
  assert(pressaoAtiva() && pressaoPct == 75);
  pressaoAte = SDL_GetTicks() - 5001;
  assert(!pressaoAtiva() && pressaoPct == 100);
  quadroAtual = 100;
  itens[0].estado = DECODIFICADO;
  itens[0].ultimoQuadro = quadroAtual;
  itens[0].sup = SDL_CreateRGBSurfaceWithFormat(0, 8, 8, 32, SDL_PIXELFORMAT_ABGR8888);
  assert(itens[0].sup);
  soltarCpu(0);
  assert(itens[0].sup && itens[0].estado == DECODIFICADO);
  SDL_FreeSurface(itens[0].sup); itens[0].sup = NULL;
  { int ids[] = {1, 2, 3};
    encher(f, &ini, &fim, ids, 3);
    itens[1].ultimoQuadro = itens[3].ultimoQuadro = 1;
    itens[2].ultimoQuadro = quadroAtual;
    assert(tirarFila(f, &ini, fim) == 2); }
  limparApi();
  puts("ok  #676: low-RAM budget, sized hero, gradual recovery, visible work first");
  puts("texfila: tudo ok");
  return 0;
}
