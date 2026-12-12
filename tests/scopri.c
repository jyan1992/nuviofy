// Casa (2026-12-12): the Discover page of Nuviofy: "Maybe later" and the trailer on the page.
// It includes explorar.c, so link everything but src/explorar.c and src/main.c.
// With a path as first argument it also saves the screens, as <path>-<name>.png.
#include "trailerapple.h"
#include "trailerimdb.h"
#include "descoberta.h"
static const char *fonteFalsa;   // the answer of the sources: NULL = they have no trailer
static const char *tApple(const char *i) { (void)i; return fonteFalsa; }
static const char *tImdb(const char *i, const char **n) { (void)i; (void)n; return NULL; }
static int tSim(const char *i) { (void)i; return 1; }
static void tPedir(const char *a, const char *b, const char *c, int d) { (void)a; (void)b; (void)c; (void)d; }
static void tPedirI(const char *a) { (void)a; }
#define trailerapple_url tApple
#define trailerapple_respondeu tSim
#define trailerapple_pedir tPedir
#define trailerimdb_url tImdb
#define trailerimdb_respondeu tSim
#define trailerimdb_pedir tPedirI
#include "../src/explorar.c"
#include <SDL2/SDL_image.h>
#include <assert.h>

static SDL_Window *win;
static Uint32 relogio = 100000;
static const char *saida;

static void quadros(int n) {
  while (n--) {
    SDL_PumpEvents(); txt_novo_quadro(); tex_novo_quadro(); tex_bombear(8);
    relogio += 16;
    explorar_atualizar(0.016f, relogio);
    explorar_trailer_passo(NULL, 0.016f, relogio);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    explorar_desenhar(relogio);
    SDL_GL_SwapWindow(win);
  }
}
static void segundos(int s) { relogio += (Uint32)s * 1000u - 48u; quadros(3); }
static void tecla(SDL_Keycode k) {
  SDL_Event e; memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  explorar_evento(&e);
}
static void salvar(const char *nome) {
  char b[300]; unsigned char *p; SDL_Surface *s;
  if (!saida) return;
  { static GLuint fbo, tx;   // the window has no alpha here
    if (!fbo) {
      glGenTextures(1, &tx); glBindTexture(GL_TEXTURE_2D, tx);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
      glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tx, 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); }
  p = malloc(1920 * 1080 * 4);
  glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
  explorar_desenhar(relogio);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, p);
  for (int i = 0; i < 1920 * 1080; i++) {   // the hole shows the video: a flat green here
    int a = p[i * 4 + 3];
    p[i * 4 + 1] = (unsigned char)(p[i * 4 + 1] + (255 - a) * 110 / 255); p[i * 4 + 3] = 255;
  }
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  for (int y = 0; y < 1080; y++) memcpy((char *)s->pixels + y * s->pitch, p + (1079 - y) * 1920 * 4, 1920 * 4);
  snprintf(b, sizeof b, "%s-%s.png", saida, nome);
  IMG_SavePNG(s, b); SDL_FreeSurface(s); free(p);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
static void ir(int b) { while (spBotao < b) tecla(SDLK_RIGHT); while (spBotao > b) tecla(SDLK_LEFT); quadros(40); }

int main(int argc, char **argv) {
  static CatItem it[8];
  char a[200], b[200];
  saida = argc > 1 ? argv[1] : NULL;
  dados_iniciar("deploy/app/art");
  { char c[700]; FILE *f; snprintf(c, sizeof c, "%s/ajustes.txt", dados_dir()); f = fopen(c, "w"); assert(f);
    fprintf(f, "homeLayoutLocal 4\ntrailerHero 0\nidioma %s\n", getenv("IDIOMA") ? getenv("IDIOMA") : "0"); fclose(f); ajustes_dir(dados_dir()); }
  assert(!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER)); IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  win = SDL_CreateWindow("x", 0, 0, 1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(SDL_GL_CreateContext(win)); glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080); assert(gfx_iniciar()); assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(64); gfx_icones_dir("deploy/app/art");
  for (int i = 0; i < 8; i++) {
    snprintf(it[i].imdb, sizeof it[i].imdb, "tt990%02d", i);
    snprintf(it[i].tipo, sizeof it[i].tipo, "movie");
    snprintf(it[i].titulo, sizeof it[i].titulo, "Titolo numero %d", i);
    snprintf(it[i].meta, sizeof it[i].meta, "2024");
    snprintf(it[i].sinopse, sizeof it[i].sinopse, "Una storia abbastanza lunga da occupare due righe intere della pagina, cosi si vede come il testo resta al suo posto sopra i pulsanti rotondi.");
    snprintf(it[i].poster, sizeof it[i].poster, "deploy/app/art/poster/%02d.jpg", i);
    snprintf(it[i].backdrop, sizeof it[i].backdrop, "deploy/app/art/poster/%02d.jpg", i);
    it[i].nota = 78;
  }
  cat_definir_tudo(it, 8, NULL, 0);
  explorar_iniciar(); quadros(60);
  printf("nuviofy %d titoli %d\n", ajustes_home_nuviofy(), spN);
  assert(ajustes_home_nuviofy() && spN == 8 && spBotao == SP_B_TRAILER);
  salvar("1-pagina");

  // Maybe later: nothing written, the title goes to the back, stays there, and Down brings it back.
  snprintf(a, sizeof a, "%s", spItens[0].titulo); snprintf(b, sizeof b, "%s", spItens[1].titulo);
  ir(SP_B_PENSO); tecla(SDLK_RETURN); quadros(12); salvar("2-penso"); quadros(50);
  assert(spN == 8 && !strcmp(spItens[0].titulo, b) && !strcmp(spItens[7].titulo, a) && !spForaN && !spNovas);
  spMontar(); assert(!strcmp(spItens[7].titulo, a));
  tecla(SDLK_DOWN); quadros(3);
  assert(spN == 8 && !strcmp(spItens[0].titulo, a) && !spSaltoN && !spPodeAnular());
  tecla(SDLK_RETURN); quadros(60); tecla(SDLK_RETURN); quadros(60);
  assert(spSaltoN == 2 && !strcmp(spItens[6].titulo, a) && !strcmp(spItens[7].titulo, b));

  // By itself after ten seconds, not before; once; and never while the question is open.
  trailer_teste_falso(1); fonteFalsa = "http://exemplo/trailer.m3u8";
  quadros(2); spTr.desde = relogio;
  segundos(9); assert(!trailer_aberto());
  segundos(2);
  printf("hero %d cartaz %d tentado %d busca %u linha %d suportado %d aberto %d\n", ajustes_trailer_hero(), ajustes_trailer_cartaz(), spTr.tentado, spTr.buscaEm, spLinha, trailer_suportado(), trailer_aberto());
  assert(spTrNosso() && !spTr.pedido);
  quadros(200); assert(spTrFade == 1.0f); salvar("3-trailer");
  trailer_fechar(); quadros(90); assert(!trailer_aberto() && spTr.tentado && spTrFade < 0.01f);
  segundos(60); assert(!trailer_aberto());

  // The button: at once, again to stop. Back closes what was asked, then leaves.
  ir(SP_B_TRAILER); tecla(SDLK_RETURN); quadros(2); assert(spTrNosso() && spTr.pedido && !pediuAbrir && !abrindo);
  quadros(120); salvar("4-pedido");
  tecla(SDLK_RETURN); quadros(60); assert(!trailer_aberto() && spTrFade == 0.0f);
  segundos(60); assert(!trailer_aberto());
  tecla(SDLK_RETURN); quadros(60); assert(spTrNosso());
  tecla(SDLK_ESCAPE); quadros(60); assert(!trailer_aberto() && !explorar_quer_sair());

  // Another title closes it; something in front of the page closes it at once.
  tecla(SDLK_RETURN); quadros(60); assert(spTrNosso());
  ir(SP_B_PENSO); tecla(SDLK_RETURN); quadros(60); assert(!trailer_aberto() && !spTr.pedido);
  ir(SP_B_TRAILER); tecla(SDLK_RETURN); quadros(60); assert(spTrNosso());
  explorar_trailer_passo("detail", 0.016f, relogio); assert(!trailer_aberto() && spTrFade == 0.0f && spTr.tentado);

  // No trailer anywhere: the button stops waiting.
  fonteFalsa = NULL;
  tecla(SDLK_RETURN); salvar("5-espera"); quadros(3); assert(!spTr.pedido && spTr.tentado);
  ir(SP_B_VISTO); tecla(SDLK_RETURN); fonteFalsa = "http://exemplo/b.m3u8"; spTr.tentado = 0;
  segundos(30); assert(!trailer_aberto() && spPerg); salvar("6-pergunta");
  puts("scopri: OK");
  return 0;
}
