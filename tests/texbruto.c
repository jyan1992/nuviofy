// The card with ANOTHER title's art (24/09/2026, the owner's C9): "Resident Evil"
// showed the logo of "Searching" and "Hokum" that of "Missing", on the row and on the Salvos panel at the same time, with the catalog and the disk cache files CORRECT.
//
// The path this test redoes, with the real tex_cache functions:
//   1. the network thread downloads the logo and leaves the bytes in Item.bruto;
//   2. the panel scrolled, the request went stale, and the decode thread gives up on it
//      (desistir: EMPTY, path zeroed), without releasing the bytes;
//   3. the EMPTY slot is the first one slotLivre returns, and the poster of another
//      title goes into it;
//   4. the poster is already on disk: baixarParaItem finds the file and returns without
//      touching `bruto`;
//   5. the decode prefers `bruto` to the file, and decodes the LOGO into the poster. The
//      guard "is the slot still of this request?" passes, because the item's path is
//      indeed the poster's. The wrong texture stays in the cache under the right name.
#include "../src/sdlcompat.h"
#include <SDL2/SDL_image.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../src/tex_cache.c"
#include <assert.h>
#include <stdio.h>
#include "nvtmp.h"

#define LOGO   "https://image.tmdb.org/t/p/w780/4AmlH0mEn8gL6HEmSX0QYbdItmA.png"
#define POSTER "https://images.metahub.space/poster/medium/tt35672862/img"
// One directory PER PROCESS. Fixed (/tmp/nuvio-texbruto-cache), two runs at the same time, several agents/worktrees on the same machine, step on
// each other's poster and tmp.png and fail at random ("slot nao chegou ao estado",
// fread/assert in the PNG). Measured: 4 simultaneous runs, ~8 of 12 abort.
//
// State waits are bounded; request age is changed under mtx, not a sleep.
static char DIR_[128];
#define DIR    DIR_

// PNG with noise, to get past the 512 bytes that acertoDisco requires. `r`/`b`
// say what colour it is: the red logo, the blue poster.
static SDL_Surface *imagem(int r, int b) {
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 64, 64, 32, SDL_PIXELFORMAT_ABGR8888);
  unsigned x = 12345;
  int i;
  assert(s);
  for (i = 0; i < 64 * 64; i++) {
    unsigned char *p = (unsigned char *)s->pixels + i * 4;
    x = x * 1103515245u + 12345u;
    p[0] = r ? 200 + (x >> 16) % 50 : (x >> 16) % 20;
    p[1] = (x >> 20) % 20;
    p[2] = b ? 200 + (x >> 24) % 50 : (x >> 24) % 20;
    p[3] = 255;
  }
  return s;
}

static unsigned char *bytesPng(SDL_Surface *s, long *n) {
  char tmp[160]; snprintf(tmp, sizeof tmp, "%s/tmp.png", DIR);
  unsigned char *buf;
  FILE *f;
  assert(IMG_SavePNG(s, tmp) == 0);
  f = fopen(tmp, "rb"); assert(f);
  fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
  buf = malloc((size_t)*n); assert(buf);
  assert(fread(buf, 1, (size_t)*n, f) == (size_t)*n);
  fclose(f); unlink(tmp);
  return buf;
}

static int achar(const char *c) {
  int i;
  for (i = 0; i < nMax; i++) if (itens[i].estado != VAZIO && !strcmp(itens[i].caminho, c)) return i;
  return -1;
}

static void esperar(int idx, Estado e) {
  int k;
  for (k = 0; k < 400; k++) {
    int ok;
    SDL_LockMutex(mtx); ok = itens[idx].estado == e && !itens[idx].naFilaDec; SDL_UnlockMutex(mtx);
    if (ok) return;
    SDL_Delay(5);
  }
  fprintf(stderr, "slot %d nao chegou ao estado %d (esta em %d)\n", idx, e, itens[idx].estado);
  assert(0);
}

int main(void) {
  SDL_Thread *dec;
  unsigned char *logo;
  long nLogo;
  int a, b;

  snprintf(DIR_, sizeof DIR_, "%s/nuvio-texbruto-cache-%d", nvt_dir(), (int)getpid());
  mkdir(DIR, 0755);
  memset(itens, 0, sizeof itens);
  nMax = 8;
  mtx = SDL_CreateMutex(); cond = SDL_CreateCond();
  condDec = SDL_CreateCond(); condLivre = SDL_CreateCond();
  rodando = 1;
  snprintf(dirCache, sizeof dirCache, "%s", DIR);

  { SDL_Surface *azul = imagem(0, 1), *verm = imagem(1, 0);
    char arq[600];
    nomeDeCache(POSTER, arq, sizeof arq);
    assert(IMG_SavePNG(azul, arq) == 0);   // the right poster, already on disk
    logo = bytesPng(verm, &nLogo);          // o logo que a rede entregou
    SDL_FreeSurface(azul); SDL_FreeSurface(verm); }

  // Set the frame before the worker starts; request age changes under mtx.
  quadroAtual = 10;
  dec = SDL_CreateThread(threadDecode, "tex-dec", NULL);
  assert(dec);

  // 1. O logo e pedido e o fio de rede entrega os bytes no item.
  assert(tex_obter(LOGO) == 0);
  a = achar(LOGO); assert(a >= 0);
  // The request must have a tick; SDL itself can still return 0 at startup.
  for (int k = 0; k < 400 && !itens[a].ultimoPedido; k++) SDL_Delay(5);
  assert(SDL_GetTicks());
  SDL_LockMutex(mtx);
  assert(tirarFila(fila, &filaIni, filaFim) == a);
  itens[a].bruto = logo; itens[a].nBruto = nLogo;
  // 2. ...and the card left the screen: 8 frames and 200 ms with no one drawing it.
  // Backdate under the same mutex the decoder takes before popping.
  itens[a].ultimoQuadro = quadroAtual;
  itens[a].ultimoPedido = SDL_GetTicks() - (NV_TEX_STALE_MS + 20);
  quadroAtual += NV_TEX_STALE_FRAMES + 2;
  assert(pedidoObsoleto(&itens[a]));
  paraDecode(a);
  SDL_UnlockMutex(mtx);
  esperar(a, VAZIO);
  // Whoever gives up releases the bytes. Checked only at the end, after the symptom: what
  // matters to show is the wrong poster, not the field.
  { int sobrou = itens[a].bruto != NULL;
    printf("     bytes do logo no slot vago: %s\n", sobrou ? "SIM" : "nao");

  // 3. The poster of another title enters the slot that was left vacant.
  SDL_LockMutex(mtx); quadroAtual++; SDL_UnlockMutex(mtx);
  assert(tex_obter(POSTER) == 0);
  b = achar(POSTER); assert(b == a);
  SDL_LockMutex(mtx);
  assert(tirarFila(fila, &filaIni, filaFim) == b);
  SDL_UnlockMutex(mtx);
  // 4. Disk hit: the network thread downloads nothing.
  { char local[600]; int foiRede = 1;
    assert(baixarParaItem(b, POSTER, local, sizeof local, &foiRede, NULL) == 1);
    assert(!foiRede); }
  SDL_LockMutex(mtx); paraDecode(b); SDL_UnlockMutex(mtx);
  esperar(b, DECODIFICADO);

  // 5. What came out of the decode has to be the poster (blue), not the logo (red).
  { SDL_Surface *s = itens[b].sup;
    unsigned char *p;
    assert(s && s->format->format == SDL_PIXELFORMAT_ABGR8888);
    p = (unsigned char *)s->pixels + (s->h / 2) * s->pitch + (s->w / 2) * 4;
    printf("     pixel do cartaz: r=%d b=%d\n", p[0], p[2]);
    assert(p[2] > 150 && p[0] < 60);
    SDL_FreeSurface(s); itens[b].sup = NULL; }
  // Retrato opaco a 640, em cache frio: publica a cor sem decode extra.
  { CorvivaPaleta pal;
    assert(!corviva_paleta(POSTER, &pal));
    tex_publicar_paleta(POSTER);
    assert(corviva_paleta(POSTER, &pal) && pal.ok);
    assert(pal.acento[2] > pal.acento[0]);
    assert(itens[b].estado == DECODIFICADO && !itens[b].naFilaDec);
    tex_publicar_paleta(POSTER);
    assert(corviva_paleta(POSTER, &pal)); }
  puts("ok  cartaz que entra no slot vago mostra o cartaz, nao a arte do anterior");
  assert(!sobrou);
  puts("ok  pedido abandonado no decode nao deixa bytes no slot"); }

  SDL_LockMutex(mtx); rodando = 0; SDL_CondBroadcast(condDec); SDL_UnlockMutex(mtx);
  SDL_WaitThread(dec, NULL);
  { char arq[600]; nomeDeCache(POSTER, arq, sizeof arq); unlink(arq); }
  rmdir(DIR);
  puts("texbruto: tudo ok");
  return 0;
}
