// Moving down/up a row lands on the SAME x POSITION on screen (issue #205).
//
// Owner: "Quando desce de uma fileira pra outra nao ir pro inicio da fileira descer
// na mesma posicao" (when going down from one row to another, do not go to the start
// of the row: go down to the same position).
//
// The defect: focus_mover lands on the REMEMBERED COLUMN of the new row, which starts
// at 0, so going down was a jump to the start of the lower row.
//
// Rule checked here, with the real keys (home_evento, no window):
//   - focus on the poster ~4/6 of row A, DOWN: the poster focused in row B is the one
//     whose centre x is nearest to the poster that had the focus (not the first of
//     the row, and not the column with the same index when widths or scrolls differ);
//   - UP follows the same rule on the way back;
//   - a row shorter than the target: the landing stays inside it.
//
// No window, network or TV, like tests/fimfileira.c: it includes src/home.c directly.
#include <assert.h>
#include <stdio.h>
#include <string.h>
int ctx_aberto(void) { return 0; }   // home.c asks whether the context menu is open
#include "../src/home.c"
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

// Fakes of what home_evento reaches and this test does not want: texture, context
// menu, "Ver tudo", empty home. They record the call and nothing else.
static int nCtx, nVerTudo, nVerTudoCol;
int  tex_falhou(const char *u) { (void)u; return 0; }
int  tex_largura_fonte(const char *u) { (void)u; return 0; }
const char *tex_arquivo(const char *u) { (void)u; return NULL; }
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
int  homevazio_ativo(int fileiras) { (void)fileiras; return 0; }
int  homevazio_evento(const SDL_Event *e) { (void)e; return 0; }
void desc_ocultar_vistos_atualizar(void) {}
float tex_aspecto(const char *c) { (void)c; return 0.0f; }

static Uint32 relogio = 1000;
Uint32 SDL_GetTicks(void) { return relogio; }
static void tecla(SDL_Keycode k) {
  SDL_Event e; memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  home_evento(&e);
}

// Centre x of poster `c` of row `r`, as the drawing puts it on screen.
static float cxDe(int r, int c) { return homeFileiraX(r, c) + larguraFil(r) * 0.5f; }
// The column of `r` whose centre x is nearest `cx` (the rule asked for).
static int maisProximo(int r, float cx) {
  int melhor = 0;
  for (int c = 1; c < foco.nColunas[r]; c++)
    if (fabsf(cxDe(r, c) - cx) < fabsf(cxDe(r, melhor) - cx)) melhor = c;
  return melhor;
}

int main(void) {
  // Three rows built BY HAND, neighbours and of different widths: the target here is the
  // focus LANDING RULE, not the catalogue assembly (which inserts fixed rows in the
  // middle and would swap the neighbours). Upright posters in 0, wide Continuar
  // assistindo cards in 1, and a SHORT one in 2.
  memset(fileiras, 0, sizeof fileiras);
  nFileiras = 3;
  snprintf(fileiras[0].chave, sizeof fileiras[0].chave, "catalogo_0");
  fileiras[0].tipo = FILEIRA_NORMAL;   fileiras[0].n = 20; fileiras[0].escala = 1.0f;
  snprintf(fileiras[1].chave, sizeof fileiras[1].chave, "continue_watching");
  fileiras[1].tipo = FILEIRA_CONTINUE;  fileiras[1].n = 20; fileiras[1].escala = 1.0f;
  snprintf(fileiras[2].chave, sizeof fileiras[2].chave, "catalogo_2");
  fileiras[2].tipo = FILEIRA_NORMAL;   fileiras[2].n = 6;  fileiras[2].escala = 1.0f;
  { int cols[3] = {20, 20, 6};
    focus_iniciar(&foco, 3, cols); }
  const int rA = 0, rB = 1, rD = 2;
  // DIFFERENT widths: it is on these that "same index" and "same x position" stop
  // giving the same poster.
  assert(fabsf(larguraFil(rA) - larguraFil(rB)) > 1.0f);
  assert(foco.nColunas[rA] == 20 && foco.nColunas[rB] == 20 && foco.nColunas[rD] == 6);

  // DOWN: poster ~4 of row A (posters) lands on row B (wide cards), at the x position
  // and NOT at its start.
  memset(scrollX, 0, sizeof scrollX);
  focoHero = 0;
  foco.fileira = rA; foco.coluna = 4;
  foco.colunaLembrada[rA] = 4;
  foco.colunaLembrada[rB] = 0;   // the "start of row" of the defect
  float cx = cxDe(rA, 4);
  tecla(SDLK_DOWN);
  assert(foco.fileira == rB);
  int esperado = maisProximo(rB, cx);
  assert(esperado > 0);   // starting from the row was the defect; the position is in the middle
  assert(foco.coluna == esperado);
  // Semantic, without depending on the search: no column of row B has a centre x nearer
  // than the chosen one (half a cell of tolerance).
  assert(fabsf(cxDe(rB, foco.coluna) - cx) <= passoFil(rB) * 0.5f + 0.01f);
  assert(foco.colunaLembrada[rB] == foco.coluna);
  int c1 = foco.coluna;   // landing without scrolling, to compare with the scrolled one

  // Row B SCROLLED: the same rule with different scrolls between rows: two scrolled
  // posters = two columns of difference in the landing.
  memset(scrollX, 0, sizeof scrollX);
  scrollX[rB] = passoFil(rB) * 2.0f;
  foco.fileira = rA; foco.coluna = 4;
  cx = cxDe(rA, 4);
  tecla(SDLK_DOWN);
  assert(foco.fileira == rB);
  assert(foco.coluna == c1 + 2);

  // UP follows the same rule on the way back: from the wide row B to the poster row A.
  memset(scrollX, 0, sizeof scrollX);
  foco.fileira = rB; foco.coluna = 6;
  foco.colunaLembrada[rB] = 6;
  cx = cxDe(rB, 6);
  tecla(SDLK_UP);
  assert(foco.fileira == rA);
  esperado = maisProximo(rA, cx);
  assert(esperado > 6);   // different width: same index is NOT the rule
  assert(foco.coluna == esperado);

  // SHORT row: from wide row, col 6, to the 6-poster row, the landing never goes past
  // the end, and it remains the nearest that EXISTS.
  memset(scrollX, 0, sizeof scrollX);
  foco.fileira = rB; foco.coluna = 6;
  cx = cxDe(rB, 6);
  tecla(SDLK_DOWN);
  assert(foco.fileira == rD);
  assert(foco.coluna == maisProximo(rD, cx));
  assert(foco.coluna == 5);   // the nearest past the end is the LAST poster

  printf("fileira vertical: desce/sobe na mesma posicao x OK\n");
  return 0;
}
