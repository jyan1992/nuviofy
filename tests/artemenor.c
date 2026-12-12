// SMALL ART DECODED LARGE (#5 of the 1.8 operation, 05/10/2026).
//
// The small-art places asked tex_obter - a single ceiling of 640, sized for the largest card art - and drew at
// 40-220 px: service logo (40), menu avatar (44), folder cover in a circle (48), saved mini (84), studio logo
// (204), friend card poster (220) and person photo (280). A natural 640 avatar is 1.6 MB of texture (plus 33%
// for the pyramid, which bytesUsados does not count) for a 44 circle. On the C9 the gpu-cache sits right at its
// ceiling (293.5 of ~300 MB) and each texture of this class evicts art that is on screen.
//
// Now these places ask for the width they draw at (tex_obter_larg): the cap is larg*escala*folga, rounded to a
// multiple of 32 with a floor of 128 (capDeLargura) - 128 for the first four, 256/288/352 for the cards. The
// request keeps the URL key, the queue and the same (only cap > 660 is urgent), and the promotion stays UPWARD
// ONLY (a request 25% larger re-decodes; a smaller request does not demote) - the same URL drawn larger in
// another corner promotes it back.
//
// Checked here through the real path (request -> decode thread -> pump -> publication), with the real tex_cache functions:
//   1. The CAP of each site class, and the 640 of the old path.
//   2. The SAME natural 640x360 art (tests/amostra.jpg): 921600 bytes decoded at 640x360 by the old ceiling,
//      36864 at 128x72 by the avatar's.
//   3. The friend card (220): the same art at 288x162 - and the promotion back to 640 when a larger corner asks,
//      without demotion when a smaller one asks.
//   4. The URL LADDER (artetamanho.h): a TMDB w780 poster requested at 220 becomes w300 on download; requested at
//      640 it stays w780; a host without a ladder stays intact.
//   5. The RESAMPLE at the drawn size: the same art decoded at 640 and at 128, both published with the pyramid and
//      the filter the app chose, drawn at 44 px - a difference of a few levels per pixel.
//
// The sample copy of amostra.jpg comes through argv[1] (the .sh does it): the cache is indexed by path, and the two
// versions of the SAME art need different paths at the same time.
#include "../src/sdlcompat.h"
#include <SDL2/SDL_image.h>
#include <unistd.h>
#include "../src/tex_cache.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The front site classes, with the expected cap and the final dimension of the fixture (natural 288x432: below the
// old ceiling the 640 did not bite, and the new cap only bites in the 128 and 256 classes - the real reduction, from a
// natural 640, is measured with the sample).
static const struct { float larg; int cap, w, h; const char *nome; } PAR[] = {
  {  40.0f, 128, 128, 192, "deploy/app/art/poster/01.jpg" },  // streams.c, side
  {  44.0f, 128, 128, 192, "deploy/app/art/poster/02.jpg" },  // menu.c, NV_MENU_AVATAR
  {  48.0f, 128, 128, 192, "deploy/app/art/poster/03.jpg" },  // menu.c, TV_LOGO
  {  84.0f, 128, 128, 192, "deploy/app/art/poster/04.jpg" },  // salvosintro.c, SI_MINI_W
  { 204.0f, 256, 256, 384, "deploy/app/art/poster/05.jpg" },  // detail.c, EST_CARD_W-36
  { 220.0f, 288, 288, 432, "deploy/app/art/poster/06.jpg" },  // recomenda.c, RC_POSTER_W
  { 280.0f, 352, 288, 432, "deploy/app/art/poster/07.jpg" },  // detail.c, PES_FOTO_W
};
#define N_PAR ((int)(sizeof PAR / sizeof *PAR))

// Lookup by path WITH ITS OWN LOCK - not BUSCA_MEDIDA, which takes the mutex and hands the responsibility of releasing it
// to the tex_cache caller: used outside there, each call leaks one lock level and the decode thread (which only wakes on
// the enqueue signal) dies waiting for the mutex that main holds without knowing it. That is the bug the first run of this test caught.
static int achar(const char *nome) {
  unsigned long h = hashCaminho(nome);
  int i;
  SDL_LockMutex(mtx);
  i = acharIndice(nome, h);
  SDL_UnlockMutex(mtx);
  return i;
}

static long bytesAgora(void) {
  long b;
  SDL_LockMutex(mtx);
  b = bytesUsados;
  SDL_UnlockMutex(mtx);
  return b;
}

// Waits for the item to become READY by re-requesting as the real drawing does: the request comes FIRST on each frame -
// checking the state before requesting would lose exactly the promotion (the READY item in the small version would never
// receive the larger request).
static void pedidoEBomba(const char *nome, float larg) {
  int t;
  for (t = 0; t < 600; t++) {
    int i;
    Estado e = VAZIO;
    if (larg > 0.0f) tex_obter_larg(nome, larg); else tex_obter(nome);
    i = achar(nome);
    if (i >= 0) {
      SDL_LockMutex(mtx);
      e = itens[i].estado;
      SDL_UnlockMutex(mtx);
      if (e == PRONTO) return;
      if (e == FALHOU) {
        printf("[artemenor] decode falhou: %s\n", nome);
        fflush(stdout);
        assert(!"decode falhou");
      }
    }
    tex_novo_quadro();
    tex_bombear(8);
    SDL_Delay(5);
  }
  printf("[artemenor] timeout esperando %s\n", nome);
  fflush(stdout);
  assert(!"timeout no decode");
}

// Confere o item publicado: cap pedido (itens[].limite) e dimensao final.
static void conferir(const char *nome, int limite, int w, int h) {
  int i = achar(nome);
  Estado e;
  int L, W, H;
  assert(i >= 0);
  SDL_LockMutex(mtx);
  e = itens[i].estado; L = itens[i].limite; W = itens[i].w; H = itens[i].h;
  SDL_UnlockMutex(mtx);
  assert(e == PRONTO);
  assert(L == limite);
  assert(W == w);
  assert(H == h);
}

// Draws the published texture in a 44 px square, a centered cover crop (like the avatar: aspect forced to 1.0) - the same
// relative region in both ceilings, because the art's aspect is the same. The pyramid and the filter are the ones the real
// upload left in the texture.
#define QUAD 44
static GLuint fbo, fboTex;
static void desenhar44(GLuint tex) {
  glBindTexture(GL_TEXTURE_2D, tex);
  glEnable(GL_TEXTURE_2D);
  glBegin(GL_QUADS);
  glTexCoord2f(0.21875f, 0.0f); glVertex2f(0.0f, 0.0f);
  glTexCoord2f(0.78125f, 0.0f); glVertex2f((float)QUAD, 0.0f);
  glTexCoord2f(0.78125f, 1.0f); glVertex2f((float)QUAD, (float)QUAD);
  glTexCoord2f(0.21875f, 1.0f); glVertex2f(0.0f, (float)QUAD);
  glEnd();
}

int main(int argc, char **argv) {
  SDL_Window *w;
  SDL_GLContext gl;
  const char *copia = argc > 1 ? argv[1] : NULL;   // a MESMA arte da amostra, caminho proprio
  long b0, b1;
  int i;
  GLuint texVelha, texNova;
  static unsigned char pa[QUAD * QUAD * 4], pb[QUAD * QUAD * 4];

  assert(copia && copia[0]);
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  w = SDL_CreateWindow("artemenor", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  assert(w);
  gl = SDL_GL_CreateContext(w);
  assert(gl);

  assert(tex_iniciar(64) == 1);   // devolve thr != NULL
  tex_escala(1.0f);   // the TV scale: on the C9 the layout pixel is the buffer's

  // 1. The CAP of each site class - and the 640 of the old path.
  for (i = 0; i < N_PAR; i++) {
    b0 = bytesAgora();
    pedidoEBomba(PAR[i].nome, PAR[i].larg);
    b1 = bytesAgora();
    conferir(PAR[i].nome, PAR[i].cap, PAR[i].w, PAR[i].h);
    printf("[artemenor] classe larg=%.0f cap=%d: %dx%d, %ld bytes (fixture natural 288x432)\n",
           PAR[i].larg, PAR[i].cap, PAR[i].w, PAR[i].h, b1 - b0);
    fflush(stdout);
  }
  b0 = bytesAgora();
  pedidoEBomba("deploy/app/art/poster/00.jpg", 0.0f);   // 0 = caminho antigo
  b1 = bytesAgora();
  conferir("deploy/app/art/poster/00.jpg", 640, 288, 432);
  printf("[artemenor] caminho antigo tex_obter: cap=640, natural 288 nao mordida, %ld bytes\n", b1 - b0);
  fflush(stdout);

  // 2. The real reduction: the same natural 640x360 art at the friend card's ceiling (220 -> cap 288) and at the
  //    avatar's (40 -> cap 128).
  b0 = bytesAgora();
  pedidoEBomba(copia, 220.0f);
  b1 = bytesAgora();
  conferir(copia, 288, 288, 162);
  printf("[artemenor] cartao de amigo (cap 288): 640x360 -> 288x162, %ld bytes (teto antigo: 921600)\n", b1 - b0);
  fflush(stdout);

  b0 = bytesAgora();
  pedidoEBomba("tests/amostra.jpg", 40.0f);
  b1 = bytesAgora();
  conferir("tests/amostra.jpg", 128, 128, 72);
  printf("[artemenor] avatar (cap 128): 640x360 -> 128x72, %ld bytes (teto antigo: 921600)\n", b1 - b0);
  fflush(stdout);

  // 3. Promotion UPWARD ONLY: the old ceiling (640) requested later goes back up; the smaller request (40) that comes
  //    next does NOT demote - no churn when the same URL is drawn larger in one corner and smaller in another.
  pedidoEBomba(copia, 0.0f);
  conferir(copia, 640, 640, 360);
  printf("[artemenor] promocao: cap 640 pedido depois -> 640x360 de volta\n");
  { int t;
    for (t = 0; t < 20; t++) {
      tex_obter_larg(copia, 40.0f);
      tex_novo_quadro();
      tex_bombear(8);
      SDL_Delay(5);
    } }
  conferir(copia, 640, 640, 360);
  printf("[artemenor] pedido menor depois de promovido: continua 640x360 PRONTO, sem re-decode\n");
  fflush(stdout);

  // 4. The URL ladder: the download also gets thinner (artetamanho.h).
  { char s[600];
    assert(arte_tamanho_url("https://image.tmdb.org/t/p/w780/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg", 288, s, sizeof s) == 1);
    assert(!strcmp(s, "https://image.tmdb.org/t/p/w300/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg"));
    assert(arte_tamanho_url("https://image.tmdb.org/t/p/w780/fIhXD6m9LJgC7yDMOHMpYgkYAJ.jpg", 640, s, sizeof s) == 0);
    assert(arte_tamanho_url("https://pub-9a1b2c3d4e5f6g.r2.dev/avatar.png", 128, s, sizeof s) == 0);
    printf("[artemenor] escada: poster w780 pedido a 220 baixa w300; a 640 continua w780; r2.dev sem escada\n");
    fflush(stdout); }

  // 5. The resample at the drawn size: the two published versions of the same art (640 and 128), drawn at 44 px as the avatar.
  texVelha = tex_obter(copia);
  texNova = tex_obter_larg("tests/amostra.jpg", 40.0f);
  assert(texVelha && texNova);
  glGenTextures(1, &fboTex);
  glBindTexture(GL_TEXTURE_2D, fboTex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, QUAD, QUAD, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);
  assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glViewport(0, 0, QUAD, QUAD);
  glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, QUAD, 0, QUAD, -1, 1);
  glMatrixMode(GL_MODELVIEW); glLoadIdentity();
  glDisable(GL_BLEND);
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  desenhar44(texVelha);
  glReadPixels(0, 0, QUAD, QUAD, GL_RGBA, GL_UNSIGNED_BYTE, pa);
  glClear(GL_COLOR_BUFFER_BIT);
  desenhar44(texNova);
  glReadPixels(0, 0, QUAD, QUAD, GL_RGBA, GL_UNSIGNED_BYTE, pb);
  { int maxd = 0; long soma = 0; int k;
    for (k = 0; k < QUAD * QUAD * 4; k++) {
      int d = pa[k] > pb[k] ? pa[k] - pb[k] : pb[k] - pa[k];
      soma += d;
      if (d > maxd) maxd = d;
    }
    printf("[artemenor] resample a 44 px (mesma arte, teto 640 vs 128): delta max %d, medio %.3f por byte\n",
           maxd, (double)soma / (QUAD * QUAD * 4.0));
    fflush(stdout);
    assert(maxd <= 48);   // apertar ao medido: o numero acima e o teto honesto
  }

  printf("[artemenor] tudo conferido\n");
  fflush(stdout);
  return 0;
}
