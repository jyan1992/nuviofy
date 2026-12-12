// SCREENSHOT OF THE RENEWED LIBRARY, with no interaction and no network.
//
// It exists for the reason that tests/player_regression.c already records: TV interface
// judged by code alone comes out unreadable at 3 m. Two traps in this app were caught
// ONLY by looking: the gfx_cor radius is a FRACTION OF THE HEIGHT, not pixels, and light
// text over a light surface disappears. Both only show up in a BMP.
//
// WHAT IT CAPTURES: the two views (poster and list) of the two new grids,
// the list open with the action bar, the public search keyboard over it, and
// the degraded Simkl source without a link.
//
// IT WRITES INTO NUVIO_DADOS, and it refuses to run if dados_dir() is not that folder:
// pinning a list WRITES, and a test in this repository has already overwritten
// the owner's real data.
#include "biblioteca.h"
#include "nvtmp.h"
#include "ctxmenu.h"
#include "colecoes.h"
#include "listas.h"
#include "ajustes.h"
#include "rail_shot.h"
#include "extras.h"
#include "catalogo.h"
#include "dados.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *win;

static void tecla(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  if (ctx_aberto()) ctx_evento(&e); else biblioteca_evento(&e);
}

// RELEASES the key (the KEYUP that closes the tap or the hold gesture).
static void solta(SDL_Keycode k) {
  SDL_Event e = { 0 };
  e.type = SDL_KEYUP;
  e.key.keysym.sym = k;
  if (ctx_aberto()) ctx_evento(&e); else biblioteca_evento(&e);
}

static void quadros(int n) {
  int i;
  for (i = 0; i < n; i++) {
    SDL_PumpEvents();
    txt_novo_quadro();
    tex_novo_quadro();
    tex_bombear(6);
    biblioteca_atualizar(1.0f / 60.0f, SDL_GetTicks());
    ctx_atualizar(1.0f / 60.0f, SDL_GetTicks());
    glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    biblioteca_desenhar(SDL_GetTicks());
    rail_shot_desenhar(MENU_BIBLIOTECA);
    ctx_desenhar(SDL_GetTicks());
    SDL_GL_SwapWindow(win);
  }
}

// HOW MUCH THE ART OF THIS SCREEN IS OCCUPYING NOW. `bytesQuentes` is the set
// drawn in this frame or the previous one, exactly what the chosen view forces the cache to keep alive. It is the number that separates "the list is lighter" from
// a guess.
static void medir(const char *rotulo) {
  int itens = 0, pend = 0, quentes = 0;
  long bytes = 0, bytesQuentes = 0;
  tex_estatisticas(&itens, &pend, &bytes, &quentes, &bytesQuentes);
  // THE NUMBER THAT MATTERS IS KB PER ITEM, not the total: how many decodes
  // finished within the 50 frames of the capture varies between runs (the decode
  // is asynchronous), but the cost of EACH art is stable and it is that which
  // the chosen view decides.
  printf("  [arte] %-18s %d itens, %ld KB (%ld KB por arte) | quentes=%d, %ld KB\n",
         rotulo, itens, bytes / 1024, itens ? bytes / 1024 / itens : 0,
         quentes, bytesQuentes / 1024);
  fflush(stdout);
}

static void captura(const char *nome) {
  unsigned char *pix;
  SDL_Surface *s;
  int y;
  rail_shot_aplicar();
  // 50 frames AND at least 0.9 s: the grid's wave (revela.h) lasts ~0.6 s of
  // clock, and without the floor the photo came out with the second row still entering.
  { Uint32 t0 = SDL_GetTicks();
    quadros(50);
    while (SDL_GetTicks() - t0 < 900u) quadros(1); }
  SDL_PumpEvents();
  txt_novo_quadro();
  tex_novo_quadro();
  tex_bombear(6);
  biblioteca_atualizar(1.0f / 60.0f, SDL_GetTicks());
  ctx_atualizar(1.0f / 60.0f, SDL_GetTicks());
  glClearColor(0.025f, 0.025f, 0.03f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  biblioteca_desenhar(SDL_GetTicks());
  rail_shot_desenhar(MENU_BIBLIOTECA);
  ctx_desenhar(SDL_GetTicks());
  pix = malloc(1920 * 1080 * 4);
  assert(pix);
  glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, pix);
  s = SDL_CreateRGBSurfaceWithFormat(0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32);
  assert(s);
  for (y = 0; y < 1080; y++)
    memcpy((char *)s->pixels + y * s->pitch, pix + (1079 - y) * 1920 * 4, 1920 * 4);
  assert(SDL_SaveBMP(s, nome) == 0);
  SDL_FreeSurface(s);
  free(pix);
  SDL_GL_SwapWindow(win);
  printf("captura: %s\n", nome);
}

// FAKE TITLES, chosen to cover THE CASES OF THE ROW, and not to fill the grid. Each one exists for a reason:
//
//   0  complete metadata + rating + progress  -> the full row, with the two
//                                               right-hand cells occupied
//   1  VERY LONG TITLE                       -> proves the cut with ellipsis
//                                               without invading the rating column
//   2  NO meta and NO genres, just "Filme"   -> the case of the item that came from the
//                                               Trakt watchlist and was never
//                                               enriched (see linhaMeta)
//   3  complete metadata, NO RATING          -> the dash in the column
//   4  series with seasons                   -> "Série" derived, not from the field
//   rest  normal variation
static const struct {
  const char *titulo, *meta, *genero, *sinopse;
  int serie, nota, progresso, restante;
} AMOSTRA[] = {
  { "CODA", "2021 · 1 season", "TV Show · Drama · Music",
    "Uma familia encontra musica, coragem e um novo caminho.", 1, 84, 42, 61 },
  { "Killers of the Flower Moon and the Rest of a Name Far Too Long to Fit on One Single Line No Matter What",
    "2023 · 3 h 26 min", "Movie · Crime · Drama · History · Western",
    "Uma investigacao sobre poder, dinheiro e os crimes de uma cidade inteira.",
    0, 79, 0, 0 },
  { "Dune: Part Two", "", "Movie", "", 0, 0, 0, 0 },
  { "Aftersun", "2022", "Movie · Drama", "Memorias de uma viagem que muda de sentido com o tempo.",
    0, 0, 68, 24 },
  { "Everything Everywhere All at Once", "2022 · 3 seasons",
    "TV Show · Science Fiction · Adventure", "", 1, 79, 0, 0 },
  { "The Brutalist", "2024", "Movie · Drama", "", 0, 82, 0, 0 },
  { "Poor Things", "2023", "Movie · Comedy · Romance", "", 0, 78, 12, 0 },
  { "The Substance", "2024", "Movie · Horror", "", 0, 71, 0, 0 },
  { "Anatomy of a Fall", "2023", "Movie · Crime · Drama", "", 0, 79, 0, 0 },
  { "Isle of Dogs", "2018", "Movie · Animation", "", 0, 78, 0, 0 },
  { "Civil War", "2024", "Movie · Action · Drama", "", 0, 71, 0, 0 },
  { "Bacurau", "2019", "Movie · Mystery · Thriller", "", 0, 74, 0, 0 },
  { "Cidade de Deus", "2002", "Movie · Crime · Drama", "", 0, 86, 0, 0 },
  { "O Agente Secreto", "", "Programa de TV", "", 1, 0, 0, 0 },
};

static void povoar(void) {
  CatItem v[sizeof AMOSTRA / sizeof AMOSTRA[0]];
  size_t i;
  for (i = 0; i < sizeof AMOSTRA / sizeof AMOSTRA[0]; i++) {
    CatItem it;
    memset(&it, 0, sizeof it);
    snprintf(it.titulo, sizeof it.titulo, "%s", AMOSTRA[i].titulo);
    snprintf(it.imdb, sizeof it.imdb, "tt900%02d", (int)i);
    snprintf(it.tipo, sizeof it.tipo, "%s", AMOSTRA[i].serie ? "series" : "movie");
    snprintf(it.meta, sizeof it.meta, "%s", AMOSTRA[i].meta);
    snprintf(it.genero, sizeof it.genero, "%s", AMOSTRA[i].genero);
    snprintf(it.sinopse, sizeof it.sinopse, "%s", AMOSTRA[i].sinopse);
    snprintf(it.poster, sizeof it.poster, "deploy/app/art/%02d.jpg", (int)i);
    it.nota = AMOSTRA[i].nota;
    it.progresso = AMOSTRA[i].progresso;
    it.restanteMin = AMOSTRA[i].restante;
    if (AMOSTRA[i].serie) it.nTemporadas = 1;
    it.naLista = 1;
    it.naColecao = (i % 2) == 0;
    v[i] = it;
  }
  // cat_definir and not cat_acrescentar in a loop: that one REFUSES when the catalog
  // is empty (`n < 1`), which is exactly the state of a test without network.
  cat_definir(v, (int)(sizeof AMOSTRA / sizeof AMOSTRA[0]));
}

static char *lerArquivo(const char *caminho) {
  FILE *f = fopen(caminho, "rb");
  long n;
  char *b;
  if (!f) { printf("nao abri %s\n", caminho); exit(2); }
  fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
  b = malloc((size_t)n + 1);
  assert(b && fread(b, 1, (size_t)n, f) == (size_t)n);
  b[n] = 0;
  fclose(f);
  return b;
}

// The lists come in BY FIXTURE, in place of what the network would bring. It must be
// AFTER the source request finishes: lst_pedir starts a thread that, without network,
// comes back zeroing the table: injecting before would be erased by it.
// A FULL GRID, generated. The search fixture has two lists, enough to
// check the CARD, and not enough to judge DENSITY, which was the owner's request
// ("could show more lists"). Here eighteen come out, with names of real
// sizes: short ones, one that takes two lines, and one that does not even fit in two.
static void injetarMuitasListas(void) {
  static const char *NOMES[] = {
    // NAMES IN ENGLISH because this is DATA, not interface: in a public
    // Trakt list the name comes from whoever created it. In English the same capture serves the
    // check here and the post's album, without the mix of languages that only
    // looks like a defect to whoever reads the album. What matters for the layout is the
    // length, and it was preserved: one short, one that takes two lines and
    // one that does not fit in two.
    "Everything A24", "80s sci-fi",
    "Harry Potter and the Prisoner of Azkaban and All the Others",
    "Cult", "Oscars 2025", "Japanese horror", "Noir",
    "Documentaries worth a whole evening", "Kurosawa",
    "British comedy", "Adult animation", "Westerns",
    "Last year's best releases according to the critics",
    "Studio Ghibli", "Neo-noir", "Slow cinema", "Musicals", "Giallo",
  };
  char json[8000];
  size_t k = 0, i;
  k += (size_t)snprintf(json + k, sizeof json - k, "[");
  for (i = 0; i < sizeof NOMES / sizeof NOMES[0]; i++)
    k += (size_t)snprintf(json + k, sizeof json - k,
        "%s{\"type\":\"list\",\"list\":{\"name\":\"%s\",\"item_count\":%d,"
        "\"likes\":%d,\"ids\":{\"trakt\":%d},"
        "\"user\":{\"username\":\"curator%d\",\"ids\":{\"slug\":\"c%d\"}}}}",
        i ? "," : "", NOMES[i], 12 + (int)i * 7, (int)i, 900000 + (int)i,
        (int)i, (int)i);
  snprintf(json + k, sizeof json - k, "]");
  quadros(40);
  lst_ler_trakt(json, 1);
  quadros(4);
}

static void injetarListas(void) {
  char *j = lerArquivo("tests/fixtures/trakt_busca_listas.json");
  quadros(40);
  lst_ler_trakt(j, 1);
  free(j);
  j = lerArquivo("tests/fixtures/trakt_minhas_listas.json");
  /* The two sources together give four cards, enough for the grid's second row
     to appear. lst_ler_trakt replaces the table, so the search reading alone does
     not serve: the search one stays and this one only checks the path. */
  free(j);
  quadros(4);
}

int main(int argc, char **argv) {
  const char *saida = argc > 1 ? argv[1] : nvt("/nuvio-biblioteca");
  // "lista" in the second argument STARTS in list view, without having drawn a
  // frame before. It is the only way to measure the art of both views with the
  // cache COLD in both: tex_cache is indexed by PATH, not by the requested width,
  // so a texture already decoded at 268 still counts for the 64 thumbnail: switching
  // the view with a warm cache shrinks nothing
  // (what shrinks it is the LRU, when the large one cools). Key events do not
  // draw, so the switch here warms nothing.
  int comecaLista = argc > 2 && !strcmp(argv[2], "lista");
  const char *quero = getenv("NUVIO_DADOS");
  char nome[600];
  SDL_GLContext gl;

  if (!quero || !*quero) {
    printf("RECUSADO: rode por tests/biblioteca_shot.sh — NUVIO_DADOS nao definido.\n");
    return 2;
  }

  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0);
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  win = SDL_CreateWindow("Nuvio: revisao da Biblioteca", SDL_WINDOWPOS_CENTERED,
                         SDL_WINDOWPOS_CENTERED, 1920, 1080,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  assert(win);
  gl = SDL_GL_CreateContext(win);
  assert(gl);
  SDL_GL_SetSwapInterval(0);
  glViewport(0, 0, 1920, 1080);
  gfx_tamanho_alvo(1920, 1080);
  assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app", 1));
  tex_iniciar(64);
  gfx_icones_dir("deploy/app/art");
  // The Trakt wordmark lives in art/marcas/, and extras.c is the one that knows
  // that path. Without this the badge falls back to text and the capture proves nothing about the
  // mark.
  extras_carregar("deploy/app/art");

  dados_iniciar(quero);
  if (strcmp(dados_dir(), quero)) {
    printf("RECUSADO: dados_dir()=\"%s\" nao e a pasta do teste \"%s\".\n",
           dados_dir(), quero);
    return 2;
  }
  printf("gravando em %s\n", dados_dir());

  // The interface in PORTUGUESE, which is the language these screens are written and
  // reviewed in. Without ajustes_iniciar, `valor[AJ_IDIOMA]` stays at the static default
  // and the capture comes out in English with the new raw keys in the middle.
  // NUVIO_SHOT_BORDA=0: "Border on the focused poster" OFF, the focus of the mockup
  // Glass UI (the poster rises, with no outline). Without the variable the factory default
  // applies (on). Read by ajustes_dir.
  { const char *bv = getenv("NUVIO_SHOT_BORDA");
    if (bv && *bv == '0') {
      char cam[700];
      FILE *fa;
      snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
      fa = fopen(cam, "a");
      if (fa) { fprintf(fa, "bordaFocoCartaz 1\n"); fclose(fa); }
    } }
  // NUVIO_SHOT_SELO=2: selo de assistido "Escrito" (pilula com a palavra).
  { const char *sv = getenv("NUVIO_SHOT_SELO");
    if (sv && *sv) {
      char cam[700];
      FILE *fa;
      snprintf(cam, sizeof cam, "%s/ajustes.txt", dados_dir());
      fa = fopen(cam, "a");
      if (fa) { fprintf(fa, "seloVistoLocal %s\n", sv); fclose(fa); }
    } }
  ajustes_iniciar();
  { const char *bv = getenv("NUVIO_SHOT_BORDA"), *sv = getenv("NUVIO_SHOT_SELO");
    if ((bv && *bv == '0') || (sv && *sv)) ajustes_dir(dados_dir()); }
  // NUVIO_SHOT_ESCALA_TEXTO=0.85..1.3: text scale of the capture (default: settings).
  { const char *et = getenv("NUVIO_SHOT_ESCALA_TEXTO");
    if (et && *et) gfx_escala_txt_definir((float)atof(et)); }
  // NUVIO_SHOT_VIDRO=0: o material solido (Interface de vidro desligada).
  { const char *v = getenv("NUVIO_SHOT_VIDRO");
    ajustes_definir_vidro(!(v && *v == '0')); }
  povoar();
  biblioteca_iniciar();
  if (comecaLista) {
    int k;
    for (k = 0; k < 8; k++) tecla(SDLK_LEFT);
    for (k = 0; k < 5; k++) tecla(SDLK_RIGHT);   // 3 abas + 2 seletores
    tecla(SDLK_RETURN);
  }

  // CLIMBING UP TO THE MODE BAR with a fixed number of UPs would be a guess: the
  // height of the grid changes with the view. Eight is more than the screen has
  // visible rows, and climbing past the top does nothing.
  #define AO_TOPO() do { int _k; for (_k = 0; _k < 8; _k++) tecla(SDLK_UP); } while (0)
  // Walks to the selector `n` of the strip, coming from the mode bar.
  // Walks to the selector `n` of the strip: the strip is ONE line (tabs, then the three
  // selectors), so it is enough to go left to the first tab and right to the
  // selector from there, without choosing any tab along the way.
  #define SELETOR(n) do { int _k; \
    for (_k = 0; _k < 8; _k++) tecla(SDLK_LEFT); \
    for (_k = 0; _k < 3 + (n); _k++) tecla(SDLK_RIGHT); } while (0)
  // Chooses tab `n` of the bar (0 = Saved, 1 = Collection, 2 = Lists): the arrow
  // only moves the focus, OK chooses.
  #define MODO(n) do { int _k; AO_TOPO(); \
    for (_k = 0; _k < 8; _k++) tecla(SDLK_LEFT); \
    for (_k = 0; _k < (n); _k++) tecla(SDLK_RIGHT); \
    tecla(SDLK_RETURN); solta(SDLK_RETURN); } while (0)

  // MODO "ctx": a navegacao da faixa e os menus de contexto (segurar OK).
  if (argc > 2 && !strcmp(argv[2], "ctx")) {
    CatItem it[10];
    int k, n = cat_n() < 10 ? cat_n() : 10;
    for (k = 0; k < n; k++) { const CatItem *c = cat_item(k); if (c) it[k] = *c; }
    col_definir_json("[{\"id\":\"c1\",\"title\":\"Casa\",\"backdropImageUrl\":\"deploy/app/art/21.jpg\","
      "\"folders\":[{\"id\":\"f1\",\"title\":\"Cl\xc3\xa1ssicos da casa\",\"coverImageUrl\":\"deploy/app/art/22.jpg\","
      "\"sources\":[{\"provider\":\"addon\",\"addonBaseUrl\":\"https://x.test\",\"type\":\"movie\",\"catalogId\":\"top\"}]}]}]");
    // The top strip: focus on the tabs, then on the selectors, without switching tab.
    snprintf(nome, sizeof nome, "%s-nav-1-abas.bmp", saida); captura(nome);
    for (k = 0; k < 3; k++) tecla(SDLK_RIGHT);
    snprintf(nome, sizeof nome, "%s-nav-2-seletor-ao-lado.bmp", saida); captura(nome);
    tecla(SDLK_RIGHT);
    snprintf(nome, sizeof nome, "%s-nav-3-segundo-seletor.bmp", saida); captura(nome);
    tecla(SDLK_DOWN);
    snprintf(nome, sizeof nome, "%s-nav-4-desceu-na-coluna.bmp", saida); captura(nome);
    // Holding OK on a title poster: the poster menu.
    tecla(SDLK_UP); tecla(SDLK_LEFT); tecla(SDLK_LEFT); tecla(SDLK_LEFT); tecla(SDLK_LEFT);
    tecla(SDLK_DOWN); tecla(SDLK_RIGHT);
    tecla(SDLK_RETURN);
    { Uint32 t0 = SDL_GetTicks(); while (!ctx_aberto() && SDL_GetTicks() - t0 < 2000u) quadros(1); }
    snprintf(nome, sizeof nome, "%s-ctx-cartaz.bmp", saida); captura(nome);
    tecla(SDLK_ESCAPE); solta(SDLK_RETURN); quadros(30);
    // Trakt list, with items.
    MODO(2);
    injetarListas();
    lst_teste_itens(it, n);
    quadros(10);
    tecla(SDLK_DOWN);
    tecla(SDLK_RETURN);
    { Uint32 t0 = SDL_GetTicks(); while (!ctx_aberto() && SDL_GetTicks() - t0 < 2000u) quadros(1); }
    snprintf(nome, sizeof nome, "%s-ctx-lista-trakt.bmp", saida); captura(nome);
    tecla(SDLK_DOWN);
    snprintf(nome, sizeof nome, "%s-ctx-lista-trakt-foco2.bmp", saida); captura(nome);
    tecla(SDLK_ESCAPE); solta(SDLK_RETURN); quadros(30);
    // List of the Nuvio account, with the folder art.
    tecla(SDLK_UP);
    SELETOR(0);
    tecla(SDLK_RETURN); tecla(SDLK_RETURN);   // Trakt -> Simkl -> Nuvio
    quadros(20);
    tecla(SDLK_DOWN);
    tecla(SDLK_RETURN);
    { Uint32 t0 = SDL_GetTicks(); while (!ctx_aberto() && SDL_GetTicks() - t0 < 2000u) quadros(1); }
    snprintf(nome, sizeof nome, "%s-ctx-lista-nuvio.bmp", saida); captura(nome);
    tecla(SDLK_ESCAPE); solta(SDLK_RETURN);
    printf("pronto\n");
    return 0;
  }

  // "visto" MODE (#352): watched badge on the grid and the list, and the two
  // new orderings. Marks tt90000, 02, 03 and 07 as watched.
  if (argc > 2 && !strcmp(argv[2], "visto")) {
    static const int V[] = { 1, 2, 3, 8, 10 };
    unsigned k;
    for (k = 0; k < sizeof V / sizeof V[0]; k++) {
      char id[16]; snprintf(id, sizeof id, "tt900%02d", V[k]);
      cat_historico_definir_id(id, "movie", 1);
    }
    quadros(10);
    tecla(SDLK_DOWN); tecla(SDLK_DOWN); tecla(SDLK_RIGHT);
    snprintf(nome, sizeof nome, "%s-visto-grade-foco.bmp", saida); captura(nome);
    tecla(SDLK_DOWN);
    snprintf(nome, sizeof nome, "%s-visto-grade-foco-visto.bmp", saida); captura(nome);
    AO_TOPO(); SELETOR(1); tecla(SDLK_RETURN); tecla(SDLK_RETURN); tecla(SDLK_RETURN);   // ordem 3 = assistidos primeiro
    snprintf(nome, sizeof nome, "%s-visto-ordem-assistidos-seletor.bmp", saida); captura(nome);
    tecla(SDLK_DOWN); tecla(SDLK_DOWN); tecla(SDLK_UP);
    snprintf(nome, sizeof nome, "%s-visto-ordem-assistidos.bmp", saida); captura(nome);
    AO_TOPO(); SELETOR(1); tecla(SDLK_RETURN);                                 // ordem 4 = nao assistidos
    tecla(SDLK_DOWN); tecla(SDLK_DOWN); tecla(SDLK_UP);
    snprintf(nome, sizeof nome, "%s-visto-ordem-nao-assistidos.bmp", saida); captura(nome);
    AO_TOPO(); SELETOR(2); tecla(SDLK_RETURN);                                 // exibicao: lista
    AO_TOPO(); SELETOR(1); tecla(SDLK_RETURN); tecla(SDLK_RETURN);             // ordem 0
    tecla(SDLK_DOWN); tecla(SDLK_DOWN);
    snprintf(nome, sizeof nome, "%s-visto-lista.bmp", saida); captura(nome);
    printf("pronto\n");
    return 0;
  }

  // 1. Saved as posters, with the FOCUS ON THE GRID: this is where you see the chosen pill
  // staying marked with the focus far from it, and the poster outline.
  tecla(SDLK_DOWN); tecla(SDLK_DOWN); tecla(SDLK_RIGHT);
  snprintf(nome, sizeof nome, "%s-salvos-cartaz.bmp", saida);
  captura(nome);
  medir(comecaLista ? "lista (frio)" : "cartazes (frio)");

  // The previous row remains partially visible below the header while
  // moving to the next row; its top crossing the header must not erase it.
  tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-salvos-cartaz-rolado.bmp", saida);
  captura(nome);

  // 2. A BARRA DE MODOS COM O FOCO NELA: escolhido + em foco, realce cheio.
  AO_TOPO();
  snprintf(nome, sizeof nome, "%s-modos-foco.bmp", saida);
  captura(nome);

  // 3. The strip of THREE selectors, with "Exibição" (the new one) in focus. Here the
  // chosen pill of the top bar appears in the OTHER state: chosen, no
  // focus: highlight at 60%, and no outline at all.
  SELETOR(2);
  snprintf(nome, sizeof nome, "%s-seletores.bmp", saida);
  captura(nome);

  // 3. A mesma biblioteca em lista.
  tecla(SDLK_RETURN);
  tecla(SDLK_DOWN); tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-salvos-lista.bmp", saida);
  captura(nome);
  medir(comecaLista ? "cartazes (quente)" : "lista (quente)");

  // 4. Modo LISTAS, em lista.
  MODO(2);
  injetarListas();
  tecla(SDLK_DOWN); tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-listas-lista.bmp", saida);
  captura(nome);

  // 5. A mesma grade em CARTOES de lista.
  AO_TOPO();
  SELETOR(1);
  tecla(SDLK_RETURN);
  tecla(SDLK_DOWN); tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-listas-cartao.bmp", saida);
  captura(nome);

  // The SAME grid with eighteen lists: this is where the density gets judged.
  injetarMuitasListas();
  snprintf(nome, sizeof nome, "%s-listas-densidade.bmp", saida);
  captura(nome);

  // 6, 7 and 8. An OPEN list: breadcrumb and action bar. Without network there are no
  // items, and the empty state is the right one. Then, pinned and on the Home.
  tecla(SDLK_RETURN); solta(SDLK_RETURN);
  snprintf(nome, sizeof nome, "%s-lista-aberta.bmp", saida);
  captura(nome);
  tecla(SDLK_RETURN);      // acao 0: fixar
  snprintf(nome, sizeof nome, "%s-lista-fixada.bmp", saida);
  captura(nome);
  // THE THREE STATES IN ONE FRAME. On the MODES bar they do not fit together: there
  // moving the focus CHANGES the mode, so "not chosen + in focus" does not exist by
  // construction. On the action bar it does exist: "Pinned" stays chosen with the focus
  // on the neighbor.
  tecla(SDLK_RIGHT);
  snprintf(nome, sizeof nome, "%s-acoes-tres-estados.bmp", saida);
  captura(nome);
  tecla(SDLK_RETURN);      // acao 1: adicionar a Home
  snprintf(nome, sizeof nome, "%s-lista-home.bmp", saida);
  captura(nome);
  // Type switching must retain both the visible and logical chip focus.
  tecla(SDLK_RIGHT);
  { int row, column, action;
    biblioteca_teste_foco(&row, &column, &action);
    assert(row == 0 && column == 2 && action == 2);
  }
  for (int toggle = 0; toggle < 2; toggle++) {
    int row, column, action;
    tecla(SDLK_RETURN); solta(SDLK_RETURN);
    quadros(4);
    biblioteca_teste_foco(&row, &column, &action);
    printf("type toggle: row=%d column=%d action=%d\n", row, column, action);
    assert(row == 0 && column == 2 && action == 2);
    tecla(SDLK_RIGHT); // End of row stays on the type chip.
    biblioteca_teste_foco(&row, &column, &action);
    assert(row == 0 && column == 2 && action == 2);
    tecla(SDLK_LEFT);
    biblioteca_teste_foco(&row, &column, &action);
    assert(row == 0 && column == 1 && action == 1);
    tecla(SDLK_LEFT);
    biblioteca_teste_foco(&row, &column, &action);
    assert(row == 0 && column == 0 && action == 0);
    tecla(SDLK_RIGHT); tecla(SDLK_RIGHT);
    biblioteca_teste_foco(&row, &column, &action);
    assert(row == 0 && column == 2 && action == 2);
  }
  snprintf(nome, sizeof nome, "%s-lista-tipo-foco.bmp", saida);
  captura(nome);
  tecla(SDLK_ESCAPE);      // back to the list of lists

  // 9. The SIMKL source without a link: the screen says what is missing, and does not show an
  // empty tab. The source selector cycles Trakt -> Simkl.
  AO_TOPO();
  SELETOR(0);
  tecla(SDLK_RETURN);
  snprintf(nome, sizeof nome, "%s-simkl-sem-vinculo.bmp", saida);
  captura(nome);

  // The PINNED tab is the only MIXED grid: it is there, and only there, that the source
  // mark returns to the card. Two more steps in the selector: Simkl -> Nuvio ->
  // Pinned.
  tecla(SDLK_RETURN); tecla(SDLK_RETURN);
  tecla(SDLK_DOWN); tecla(SDLK_DOWN);
  snprintf(nome, sizeof nome, "%s-fixadas-grade-mista.bmp", saida);
  captura(nome);
  AO_TOPO();

  // 10. The public search keyboard, over the screen.
  SELETOR(2);
  tecla(SDLK_RETURN);
  snprintf(nome, sizeof nome, "%s-busca-teclado.bmp", saida);
  captura(nome);

  printf("pronto\n");
  return 0;
}
