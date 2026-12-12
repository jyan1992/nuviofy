// The hero art of the NEIGHBOURS (+-1) is warmed up before the manual turn.
//
// Owner's C9, 2.0.3 (turning the hero by hand): 8 of 13 turns printed
// `[hero] espera ~610 ms (ESTOUROU, sem arte)` and `pre-busca nao saiu: alvo=-1
// desejado=-1 ... focoHero=1`. The pre-fetch only warmed the next one of the AUTOMATIC
// ROTATION (3 s ahead, and only with the carousel on and no recent key press); with the
// focus on the hero and the person turning by hand, nothing was warmed and each turn paid
// resolution + network + decode against the deadline. Checks (fake network with latency,
// one network thread to form a queue):
//   a) at rest, with the focus on the hero, both neighbours are downloaded and
//      decoded without anyone having turned anything;
//   b) turning by hand to +1 and to -1 finds the art ALREADY in the cache: no new
//      download at the moment of the turn;
//   c) after the turn settles, the neighbours of the NEW hero are warmed;
//   d) an urgent hero request made with warm-ups in the queue jumps ahead of
//      what was still waiting;
//   e) the NEIGHBOURS' LOGO (+-1) goes out before backgrounds that were already waiting
//      in the queue (the 128 px warm-up, level 0, was stuck behind them).
#include "../src/sdlcompat.h"
#include "nvtmp.h"
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <pthread.h>
#include <unistd.h>

#define rede_baixar_bin redeTeste
#include "../src/tex_cache.c"
#undef rede_baixar_bin
#define ajustes_hero_ligado teste_hero_ligado
static int teste_hero_ligado(void) { return 1; }
#include "../src/home.c"

#define NT 8
#define LATENCIA_MS 200

static unsigned char *jpg; static long njpg;
static pthread_mutex_t logMtx = PTHREAD_MUTEX_INITIALIZER;
static char baixadas[64][NV_TEX_URL_MAX]; static int nBaixadas;

char *redeTeste(const char *url, int timeout, long *n) {
  char *b = malloc((size_t)njpg);
  (void)timeout;
  usleep(LATENCIA_MS * 1000);
  memcpy(b, jpg, (size_t)njpg); *n = njpg;
  pthread_mutex_lock(&logMtx);
  if (nBaixadas < 64) snprintf(baixadas[nBaixadas++], NV_TEX_URL_MAX, "%s", url);
  pthread_mutex_unlock(&logMtx);
  return b;
}
static int ordem(const char *url) {
  int i, r = -1;
  pthread_mutex_lock(&logMtx);
  for (i = 0; i < nBaixadas; i++) if (!strcmp(baixadas[i], url)) { r = i; break; }
  pthread_mutex_unlock(&logMtx);
  return r;
}
// Decoded (or already a texture) in the cache: what the turn needs. Without a GL context
// there is no real texture here; the item's state is what the turn checks.
static int decodificada(const char *url) {
  int i, r = 0;
  SDL_LockMutex(mtx);
  for (i = 0; i < nMax; i++)
    if (itens[i].caminho[0] && !strcmp(itens[i].caminho, url) &&
        (itens[i].estado == DECODIFICADO || itens[i].estado == PRONTO)) r = 1;
  SDL_UnlockMutex(mtx);
  return r;
}
static int total(void) { int r; pthread_mutex_lock(&logMtx); r = nBaixadas; pthread_mutex_unlock(&logMtx); return r; }

static CatItem fazItem(int i) {
  CatItem c;
  memset(&c, 0, sizeof c);
  snprintf(c.imdb, sizeof c.imdb, "tt99997%02d", i);
  snprintf(c.titulo, sizeof c.titulo, "Filme %d", i);
  snprintf(c.tipo, sizeof c.tipo, "movie");
  snprintf(c.backdrop, sizeof c.backdrop, "https://fake.test/hv-bk-%d.jpg", i);
  snprintf(c.poster, sizeof c.poster, "https://fake.test/hv-po-%d.jpg", i);
  snprintf(c.logo, sizeof c.logo, "https://fake.test/hv-lg-%d.png", i);
  return c;
}
static void quadros(int n, int ms) {
  int i;
  for (i = 0; i < n; i++) { home_atualizar(0.016f, SDL_GetTicks()); SDL_Delay(ms); }
}
static const char *arteDe(int i) { return arte_por_identidade(heroIdxEm(i), 2); }

int main(void) {
  CatItem v[NT];
  char dir[NVT_MAX]; nvt_set(dir, sizeof dir, "/nuvio-hervizinhos-XXXXXX");
  FILE *f;
  int i, falhas = 0, antes;
  f = fopen("tests/amostra.jpg", "rb"); assert(f);
  fseek(f, 0, SEEK_END); njpg = ftell(f); rewind(f);
  jpg = malloc((size_t)njpg); assert(fread(jpg, 1, (size_t)njpg, f) == (size_t)njpg); fclose(f);
  assert(mkdtemp(dir));
  tex_cache_dir(dir);
  assert(tex_iniciar(64));
  fiosRedeAtivos = 1;                  // um fio: a fila existe e a ordem aparece
  for (i = 0; i < NT; i++) v[i] = fazItem(i);
  cat_definir_tudo(v, NT, NULL, 0);

  focoHero = 1;                        // o destaque no comando: virada a mao
  heroAtual = heroAnterior = heroPendente = heroIdxEm(3);
  heroDesliza = 1.0f; heroDesejado = -1;
  heroTrocaEm = SDL_GetTicks() + 60000; heroUltTecla = SDL_GetTicks();
  assert(heroNLista() == NT);
  for (i = 0; i < NT; i++) assert(arteDe(i) && *arteDe(i));

  // (d) first, with the queue full: right on the first frame, an urgent request for a
  // hero far from the neighbours must go out before the neighbour that is still waiting.
  // Before, backgrounds far from the neighbours occupied the thread and the queue (and the
  // first one is already in flight): the neighbours' logo arrived BEHIND them.
  (void)tex_obter_hero_quente(arteDe(0));
  (void)tex_obter_hero_quente(arteDe(1));
  (void)tex_obter_hero_quente(arteDe(7));
  quadros(1, 0);
  (void)tex_obter_hero(arteDe(6));
  quadros(80, 40);
  { int o6 = ordem(arteDe(6)), o2 = ordem(arteDe(2)), o4 = ordem(arteDe(4));
    printf("ordem de download: -1=%d +1=%d urgente=%d\n", o2, o4, o6);
    if (o2 < 0 || o4 < 0 || o6 < 0 || (o2 < o6 && o4 < o6)) {
      printf("FALHA d: o urgente nao passou na frente do vizinho que esperava (ou vizinho nao aquecido)\n");
      falhas++;
    } else printf("ok d: o urgente furou a fila dos aquecimentos\n");
  }

  { char l2[NV_TEX_URL_MAX], l4[NV_TEX_URL_MAX];
    snprintf(l2, sizeof l2, "https://fake.test/hv-lg-%d.png", 2);
    snprintf(l4, sizeof l4, "https://fake.test/hv-lg-%d.png", 4);
    int ol2 = ordem(l2), ol4 = ordem(l4), ob1 = ordem(arteDe(1)), ob7 = ordem(arteDe(7));
    printf("ordem: logo-1=%d logo+1=%d fundo1=%d fundo7=%d\n", ol2, ol4, ob1, ob7);
    if (ol2 < 0 || ol4 < 0 || ol2 > ob1 || ol2 > ob7 || ol4 > ob1 || ol4 > ob7) {
      printf("FALHA e: logo do vizinho ficou atras de fundo que ja esperava\n"); falhas++;
    } else printf("ok e: logo dos vizinhos furou a fila dos fundos\n");
  }

  // (a) at rest the two neighbours are already in the cache, with nobody having turned anything.
  quadros(30, 40);
  if (!decodificada(arteDe(2)) || !decodificada(arteDe(4))) {
    printf("FALHA a: vizinhos nao estao no cache em repouso\n"); falhas++;
  } else printf("ok a: vizinhos +-1 decodificados em repouso\n");

  // (b) turning by hand to +1 and then -1 downloads nothing at that moment.
  antes = total();
  heroPasso(1);
  if (!decodificada(arte_por_identidade(heroDesejado, 2)) || total() != antes) {
    printf("FALHA b: virar para +1 esperou rede/decode (novos downloads=%d)\n", total() - antes); falhas++;
  } else printf("ok b: +1 encontrou a arte pronta, sem rede\n");
  heroAtual = heroDesejado; heroDesejado = -1;         // o desenho efetivou a troca
  heroPasso(-1);
  heroAtual = heroDesejado; heroDesejado = -1;
  heroPasso(-1);                                        // -1 a partir da posicao original
  if (!decodificada(arte_por_identidade(heroDesejado, 2)) || total() != antes) {
    printf("FALHA b: virar para -1 esperou rede/decode (novos downloads=%d)\n", total() - antes); falhas++;
  } else printf("ok b: -1 encontrou a arte pronta, sem rede\n");

  // (c) settled at 2: the neighbours of the NEW hero (1 and 3) are warmed up.
  heroAtual = heroDesejado; heroDesejado = -1;
  quadros(40, 40);
  if (ordem(arteDe(1)) < 0) { printf("FALHA c: o novo vizinho -1 nao foi aquecido\n"); falhas++; }
  else printf("ok c: vizinhos do novo hero aquecidos depois de assentar\n");

  printf(falhas ? "FALHOU\n" : "FIM\n");
  fflush(stdout);
  _exit(falhas ? 1 : 0);
}
