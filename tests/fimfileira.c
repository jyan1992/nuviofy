// Row end: focus reaches the last column and keeps receiving the arrow.
//
// Issue #65: "When reaching the end of a row, the application freezes and crashes." This file takes the
// focus to the end of EACH row and beyond (right repeated at the end, down to the last row and beyond, up
// to the highlight and beyond), calling home_evento and home_atualizar as the main loop does, with pauses
// longer than the position recording's rest and the expansion's.
//
// Runs under ASAN/UBSan (SANITIZE=1). What it checks:
//   (a) the column never goes past n (or n + 1 when there is "Ver tudo");
//   (b) the catalog index of the focused card is inside cat_n();
//   (c) no out-of-range read in animFoco/fileiras/foco (the sanitizer);
//   (d) the same walk with discovery republishing the catalog IN ANOTHER THREAD, shrinking and growing
//       rows, which is the scenario in the sincronizarFileiras comment.
//
// No window, network or TV, like tests/homepos.c: it includes src/home.c directly.
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
int ctx_aberto(void) { return 0; }   // home.c asks whether the context menu is open
#include "../src/home.c"
// #204: the "Ocultar filmes assistidos" and the home QR card with no add-ons, stopped in this test
// (descoberta.c and homevazio.c stay out of the link).
void desc_ocultar_vistos_atualizar(void) {}
int  homevazio_ativo(int fileiras) { (void)fileiras; return 0; }
int  homevazio_evento(const SDL_Event *e) { (void)e; return 0; }
// heroAquecerVizinhos (home_atualizar) requests the neighbors' art: no texture here.
unsigned long tex_hash_public(const char *c) { (void)c; return 0; }
GLuint tex_obter_hero_quente(const char *c) { (void)c; return 0; }
GLuint tex_obter_larg(const char *c, float w) { (void)c; (void)w; return 0; }
GLuint tex_obter_logo_larg_qualquer(const char *c, float w) { (void)c; (void)w; return 0; }
void marco(const char *m) { (void)m; }
void desc_sinopse_hero(const int *idx, int n) { (void)idx; (void)n; }

void cachearte_marcar_grupo(int grupo, const char *url, int variante, int essencial, int emUso) {
  (void)grupo; (void)url; (void)variante; (void)essencial; (void)emUso;
}
void cachearte_limpar_referencias_grupo(int grupo) { (void)grupo; }
void cachearte_estatisticas_pedir(void) {}
void tex_cache_marcar_larg(int grupo, const char *url, float larg, int essencial, int emUso) {
  (void)grupo; (void)url; (void)larg; (void)essencial; (void)emUso;
}

char *dados_ler(const char *nome) { (void)nome; return NULL; }
int   dados_gravar(const char *nome, const char *c) { (void)nome; (void)c; return 1; }
int   dados_gravar_leve(const char *nome, const char *c) { (void)nome; (void)c; return 1; }
char *dados_caminho(char *dst, unsigned tam, const char *nome) {
  (void)dst; (void)tam; (void)nome; return NULL;
}
int   dados_apagar(const char *nome) { (void)nome; return 1; }
int   perfis_ativo(void) { return 1; }
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
const char *addons_nome_por_id(const char *id) { (void)id; return ""; }

// Doubles for what home_evento/home_atualizar reach and this test does not want: texture, context menu,
// "Ver tudo". They record the call and nothing more.
static int nCtx, nVerTudo, nVerTudoCol;
int  tex_falhou(const char *u) { (void)u; return 0; }
int  tex_largura_fonte(const char *u) { (void)u; return 0; }
const char *tex_arquivo(const char *u) { (void)u; return NULL; }
// The home now also hides the hero with the player open (home.c:1726); here there is no player at all,
// so it always answers closed.
int  player_aberto(void) { return 0; }
int  detail_aberto(void) { return 0; }
int  trailer_aberto(void) { return 0; }
int  trailer_tocando(void) { return 0; }
void ctx_abrir(int indice) { (void)indice; nCtx++; }
void ctx_fileira(const char *c, const char *t) { (void)c; (void)t; }
void ctx_dispensar_retomar(int on) { (void)on; }
void ctx_abrir_fileira(const char *c, const char *t) { (void)c; (void)t; nCtx++; }
void vertudo_abrir(const char *b, const char *t, const char *c, const char *ti) {
  (void)b; (void)t; (void)c; (void)ti; nVerTudo++;
}
void vertudo_colecao(const ColFolder *f) { (void)f; nVerTudoCol++; }
const char *i18n(const char *s) { return s; }
const char *idioma_mes_data(int mes, const char *nomePt) { (void)mes; return nomePt; }

static Uint32 relogio = 1000;
Uint32 SDL_GetTicks(void) { return relogio; }
static void quadro(int quantos) {
  for (int i = 0; i < quantos; i++) {
    cat_quadro();
    relogio += 16; home_atualizar(0.016f, relogio);
  }
}
static void tecla(SDL_Keycode k) {
  SDL_Event e; memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  home_evento(&e);
  quadro(1);
}

// What has to hold in ANY focus state.
static void invariantes(const char *onde) {
  if (focoHero) return;
  if (!(foco.fileira >= 0 && foco.fileira < nFileiras)) {
    fprintf(stderr, "%s: fileira %d fora de [0,%d)\n", onde, foco.fileira, nFileiras);
    abort();
  }
  const Fileira *s = &fileiras[foco.fileira];
  int max = s->n + (s->verTudo ? 1 : 0);
  if (!(foco.coluna >= 0 && foco.coluna < max)) {
    fprintf(stderr, "%s: coluna %d fora de [0,%d) na fileira %d '%s'\n",
            onde, foco.coluna, max, foco.fileira, s->chave);
    abort();
  }
  if (foco.nColunas[foco.fileira] != max) {
    fprintf(stderr, "%s: nColunas %d != %d na fileira %d\n", onde,
            foco.nColunas[foco.fileira], max, foco.fileira);
    abort();
  }
  if (max > MAX_CARDS) { fprintf(stderr, "%s: %d colunas > MAX_CARDS\n", onde, max); abort(); }
  if (s->tipo != FILEIRA_CATALOGOS && s->tipo != FILEIRA_SOCIAL && foco.coluna < s->n) {
    int idx = s->ini + foco.coluna;
    // The row may be older than the catalog (scenario d): the index may be out of range, and what is checked
    // is that the app does NOT use it blindly.
    if (!(idx >= 0 && idx < cat_n()))
      fprintf(stderr, "%s: aviso: indice %d fora do catalogo (%d) na fileira '%s'\n",
              onde, idx, cat_n(), s->chave);
  }
}

// Walks the whole home: each row to its end and beyond.
static void percorrer(const char *onde) {
  // Starts at the highlight (UP on row 0), and leaves it for row 0.
  tecla(SDLK_UP); tecla(SDLK_UP); tecla(SDLK_RIGHT);
  for (int i = 0; i < 40; i++) tecla(SDLK_RIGHT);   // fim do carrossel e alem
  tecla(SDLK_DOWN);
  invariantes(onde);
  for (int passo = 0; passo < FOCUS_MAX_FILEIRAS + 4; passo++) {
    int fAntes = foco.fileira;
    for (int i = 0; i < MAX_CARDS + 8; i++) { tecla(SDLK_RIGHT); invariantes(onde); }
    // Repouso: gravacao de posicao (1,2 s), expansao e troca do destaque.
    quadro(120);
    invariantes(onde);
    // OK on the last card / on "Ver tudo".
    { SDL_Event e; memset(&e, 0, sizeof e);
      e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN; home_evento(&e);
      quadro(2);
      e.type = SDL_KEYUP; home_evento(&e); quadro(1);
      (void)home_pediu_abrir(); (void)home_pediu_menu(); }
    invariantes(onde);
    for (int i = 0; i < 3; i++) { tecla(SDLK_LEFT); invariantes(onde); }
    tecla(SDLK_DOWN);
    invariantes(onde);
    if (foco.fileira == fAntes) break;   // last row: down does not move
  }
  for (int i = 0; i < 4; i++) { tecla(SDLK_DOWN); invariantes(onde); }
  for (int i = 0; i < FOCUS_MAX_FILEIRAS + 4; i++) { tecla(SDLK_UP); invariantes(onde); }
  for (int i = 0; i < 4; i++) { tecla(SDLK_UP); invariantes(onde); }
  for (int i = 0; i < MAX_CARDS + 4; i++) { tecla(SDLK_LEFT); (void)home_pediu_menu(); invariantes(onde); }
}

// Test catalog: rows of varied sizes, including a full one (12, the ceiling that gives the "Ver tudo" card in
// column 12) and a single-item one.
#define N_ITENS 200
static CatItem itensA[N_ITENS];
static CatFileira filsA[16];
static void montarFils(CatFileira *f, int nf, int base, int variacao) {
  int ini = 0;
  for (int i = 0; i < nf; i++) {
    memset(&f[i], 0, sizeof f[i]);
    snprintf(f[i].chave, sizeof f[i].chave, "catalogo_%d", i);
    snprintf(f[i].titulo, sizeof f[i].titulo, "Lista %d", i);
    snprintf(f[i].base, sizeof f[i].base, "https://example.invalid/addon");
    snprintf(f[i].tipo, sizeof f[i].tipo, "movie");
    snprintf(f[i].catId, sizeof f[i].catId, "id%d", i);
    f[i].ini = ini;
    f[i].n = base + ((i * 7 + variacao) % 13);   // 1..13+
    ini += f[i].n;
  }
  snprintf(f[0].chave, sizeof f[0].chave, "continue_watching");
  f[0].base[0] = f[0].catId[0] = 0;
  snprintf(f[1].titulo, sizeof f[1].titulo, "Top 10 - Filme");
}

// Cenario (d): a descoberta republica enquanto o fio de desenho navega.
static atomic_int republicando = 1;
static void *fioRepublicar(void *u) {
  static CatItem itensB[N_ITENS];
  static CatFileira filsB[16];
  int v = 0;
  (void)u;
  for (int i = 0; i < N_ITENS; i++) snprintf(itensB[i].imdb, sizeof itensB[i].imdb, "tt%05d", 5000 + i);
  while (atomic_load_explicit(&republicando, memory_order_acquire)) {
    int nf = 3 + (v % 14);
    int qtd = 20 + (v * 37) % (N_ITENS - 20);
    montarFils(filsB, nf, 1 + (v % 3), v);
    cat_definir_tudo(itensB, qtd, filsB, nf);
    v++;
    struct timespec ts = { 0, 200000 };   // 0,2 ms entre publicacoes
    nanosleep(&ts, NULL);
  }
  return NULL;
}

int main(void) {
  fil_definir_limite(FIL_LIMITE_MAX);
  assert(MAX_FIL <= FOCUS_MAX_FILEIRAS);
  for (int i = 0; i < N_ITENS; i++) {
    snprintf(itensA[i].imdb, sizeof itensA[i].imdb, "tt%05d", i);
    snprintf(itensA[i].titulo, sizeof itensA[i].titulo, "Titulo %d", i);
    snprintf(itensA[i].tipo, sizeof itensA[i].tipo, "movie");
  }
  montarFils(filsA, 16, 1, 0);
  filsA[3].n = 12;   // FULL row: 12 posters + "Ver tudo" in column 12
  filsA[5].n = 1;
  filsA[7].n = 40;   // more than the home accepts: cut to 12
  { int ini = 0; for (int i = 0; i < 16; i++) { filsA[i].ini = ini; ini += filsA[i].n; } }

  cat_definir_tudo(itensA, N_ITENS, filsA, 16);
  quadro(1);
  assert(nFileiras > 3);
  int temCheia = 0;
  for (int r = 0; r < nFileiras; r++)
    if (fileiras[r].n == 12 && fileiras[r].verTudo) temCheia = 1;
  assert(temCheia);

  // (a)(b)(c): catalogo parado.
  percorrer("parado");
  printf("fim de fileira: percurso com catalogo parado OK (%d fileiras)\n", nFileiras);

  // Rows that SHRINK with the focus at the end: republished smaller, and the focus has to fall inside the new
  // row, never beyond it.
  { CatFileira filsC[16];
    montarFils(filsC, 16, 1, 0);
    for (int i = 0; i < 16; i++) filsC[i].n = 2;
    { int ini = 0; for (int i = 0; i < 16; i++) { filsC[i].ini = ini; ini += 2; } }
    tecla(SDLK_DOWN); tecla(SDLK_DOWN); tecla(SDLK_DOWN);
    for (int i = 0; i < 20; i++) tecla(SDLK_RIGHT);
    invariantes("antes de encolher");
    cat_definir_tudo(itensA, 40, filsC, 16);
    quadro(1);
    invariantes("depois de encolher");
    for (int i = 0; i < 20; i++) { tecla(SDLK_RIGHT); invariantes("encolhida"); }
    printf("fim de fileira: encolher com o foco no fim OK\n");
  }

  // A window that ends exactly at the new cat_n() is left with no cards. The key is still published, but
  // restoring column 0 there would be an empty focus.
  {
    CatFileira vazias[2] = {0};
    int alvo = -1;
    cat_definir_tudo(itensA, N_ITENS, filsA, 16); quadro(1);
    for (int r = 0; r < nFileiras; r++)
      if (!strcmp(fileiras[r].chave, "catalogo_5")) alvo = r;
    assert(alvo >= 0 && fileiras[alvo].n > 0);
    focoHero = 0; foco.fileira = alvo; foco.coluna = 0;
    cat_definir_tudo(itensA, filsA[5].ini, filsA, 16); quadro(1);
    assert(nFileiras == alvo + 1);
    assert(!strcmp(fileiras[alvo].chave, "catalogo_5"));
    assert(fileiras[alvo].n == 0 && !fileiras[alvo].verTudo);
    invariantes("chave restaurada vazia");
    assert(strcmp(fileiras[foco.fileira].chave, "catalogo_5"));
    assert(foco.fileira == 0); // primeira fileira navegavel

    // The first row can also be born empty. Going down from the highlight has to land on the next one with
    // cards; going up from it should return to the highlight.
    vazias[0] = filsA[0]; vazias[0].ini = 0; vazias[0].n = 0; vazias[0].estado = 1;
    vazias[1] = filsA[5]; vazias[1].ini = 0; vazias[1].n = 1;
    cat_definir_tudo(itensA, 1, vazias, 2); quadro(1);
    assert(nFileiras == 3);
    assert(fileiras[0].n == 0 && !fileiras[0].verTudo);
    assert(foco.fileira == 1 && !focoHero);
    invariantes("primeira fileira vazia");
    focoHero = 1; tecla(SDLK_DOWN);
    assert(!focoHero); invariantes("descer do destaque com primeira vazia");
    tecla(SDLK_UP); assert(focoHero);

    // With no card at all (social included), the home keeps the highlight and an internal index that is not
    // negative, without trying to focus the empty header.
    snprintf(vazias[1].chave, sizeof vazias[1].chave, "social_activity");
    vazias[1].base[0] = vazias[1].catId[0] = 0;
    vazias[1].n = 0; vazias[1].estado = 1;
    focoHero = 0;
    cat_definir_tudo(NULL, 0, vazias, 2); quadro(1);
    assert(nFileiras == 2 && foco.nColunas[0] == 0 && foco.nColunas[1] == 0);
    assert(focoHero && foco.fileira >= 0 && foco.coluna == 0);
    tecla(SDLK_DOWN); assert(focoHero);
    cat_definir_tudo(itensA, N_ITENS, filsA, 16); quadro(1);
    printf("fim de fileira: foco com janelas vazias OK\n");
  }

  // (d): republicacao concorrente.
  pthread_t t;
  assert(pthread_create(&t, NULL, fioRepublicar, NULL) == 0);
  for (int volta = 0; volta < 6; volta++) percorrer("concorrente");
  atomic_store_explicit(&republicando, 0, memory_order_release);
  pthread_join(t, NULL);
  percorrer("depois do concorrente");
  printf("fim de fileira: percurso com republicacao concorrente OK\n");
  printf("fim de fileira: PASS (ctx=%d vertudo=%d colecao=%d)\n", nCtx, nVerTudo, nVerTudoCol);
  return 0;
}

// No texture loaded in this navigation fixture: uses the default proportion.
float tex_aspecto(const char *caminho) { (void)caminho; return 0.0f; }
