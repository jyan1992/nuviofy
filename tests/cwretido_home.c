// ONE TITLE, ONE PLACE (cwretido.h; owner, 03/10: "what is in continue playing cannot be
// in continue watching; it only goes back there when it leaves that row").
//
// While the island's card (or the "Retomar agora" strip) holds X, the home's "Continuar
// assistindo" row does NOT show X, not even after a rebuild that publishes it at the front
// (fecharSessao -> desc_refazer_continuar). When the card releases X, it goes back AT THE
// FRONT (cwfrente.h, what app.c does with desc_continuar_otimista), without touching the
// other rows. Includes src/home.c directly, like tests/cwremover_home.c. No window, network
// or TV.
#include <assert.h>
// Pairs of the Codex art cache (same as tests/home_layout.c).
// #204: the discovery's "Ocultar filmes assistidos", stopped in this test.
void desc_ocultar_vistos_atualizar(void) {}
void cachearte_marcar_grupo(int grupo, const char *url, int variante, int essencial, int emUso) {
  (void)grupo; (void)url; (void)variante; (void)essencial; (void)emUso; }
void cachearte_limpar_referencias_grupo(int grupo) { (void)grupo; }
void cachearte_estatisticas_pedir(void) {}
void tex_cache_marcar_larg(int grupo, const char *url, float larg, int essencial, int emUso) {
  (void)grupo; (void)url; (void)larg; (void)essencial; (void)emUso; }
#include "../src/home.c"
// heroAquecerVizinhos (home_atualizar) asks for the neighbours' art: no texture here.
unsigned long tex_hash_public(const char *c) { (void)c; return 0; }
GLuint tex_obter_hero_quente(const char *c) { (void)c; return 0; }
GLuint tex_obter_larg(const char *c, float w) { (void)c; (void)w; return 0; }
GLuint tex_obter_logo_larg_qualquer(const char *c, float w) { (void)c; (void)w; return 0; }
void marco(const char *m) { (void)m; }
void desc_sinopse_hero(const int *idx, int n) { (void)idx; (void)n; }
#include "cwfrente.h"

char *dados_ler(const char *nome) { (void)nome; return NULL; }
int   dados_gravar(const char *nome, const char *c) { (void)nome; (void)c; return 1; }
int   dados_gravar_leve(const char *nome, const char *c) { (void)nome; (void)c; return 1; }
char *dados_caminho(char *dst, unsigned tam, const char *nome) {
  (void)dst; (void)tam; (void)nome; return NULL;
}
int   dados_apagar(const char *nome) { (void)nome; return 1; }
void  dados_marcar_sujo(int leve) { (void)leve; }
// ajustes_aplicar_blob (below) talks to linguas.c; none of that enters the rule.
const char *ling_legenda(void) { return ""; }
const char *ling_audio(void) { return ""; }
const char *ling_conta_legenda_valor(void) { return ""; }
const char *ling_conta_legenda2_valor(void) { return ""; }
const char *ling_conta_audio_valor(void) { return ""; }
void ling_conta_legenda(const char *v) { (void)v; }
void ling_conta_legenda2(const char *v) { (void)v; }
void ling_conta_audio(const char *v) { (void)v; }
void selospacote_conta_do_blob(const char *blob) { (void)blob; }
int selospacote_n(void) { return 0; }
int   perfis_ativo(void) { return 1; }
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
const char *addons_nome_por_id(const char *id) { (void)id; return ""; }
int  tex_falhou(const char *u) { (void)u; return 0; }
int  tex_largura_fonte(const char *u) { (void)u; return 0; }
const char *tex_arquivo(const char *u) { (void)u; return NULL; }
int  player_aberto(void) { return 0; }
int  detail_aberto(void) { return 0; }
int  trailer_aberto(void) { return 0; }
int  trailer_tocando(void) { return 0; }
int ctx_aberto(void) { return 0; }
void ctx_abrir(int indice) { (void)indice; }
void ctx_fileira(const char *c, const char *t) { (void)c; (void)t; }
void ctx_dispensar_retomar(int on) { (void)on; }
void ctx_abrir_fileira(const char *c, const char *t) { (void)c; (void)t; }
void vertudo_abrir(const char *b, const char *t, const char *c, const char *ti) {
  (void)b; (void)t; (void)c; (void)ti;
}
void vertudo_colecao(const ColFolder *f) { (void)f; }
const char *i18n(const char *s) { return s; }
const char *idioma_mes_data(int mes, const char *nomePt) { (void)mes; return nomePt; }

static Uint32 relogio = 1000;
static void quadro(void) { relogio += 16; home_atualizar(0.016f, relogio); }

static const Fileira *naHome(const char *chave) {
  int r;
  for (r = 0; r < nFileiras; r++) if (!strcmp(fileiras[r].chave, chave)) return &fileiras[r];
  return NULL;
}
static const char *card(const Fileira *f, int c) {
  const CatItem *it = cat_item(fileiraItemIndice(f, c));
  return it ? it->imdb : "";
}
static void conferir(const char *quando, const char *esperado) {
  const Fileira *cw = naHome("continue_watching");
  char tem[200] = "";
  int c;
  for (c = 0; cw && c < cw->n; c++) {
    if (c) strcat(tem, " ");
    strcat(tem, card(cw, c));
  }
  if (strcmp(tem, esperado)) {
    fprintf(stderr, "FALHOU %s: Continuar assistindo = [%s], esperado [%s]\n", quando, tem, esperado);
    exit(1);
  }
  printf("ok  %s: [%s]\n", quando, tem);
}
static void item(CatItem *it, const char *imdb, const char *tipo, int t, int e, int prog) {
  memset(it, 0, sizeof *it);
  snprintf(it->imdb, sizeof it->imdb, "%s", imdb);
  snprintf(it->titulo, sizeof it->titulo, "T %s", imdb);
  snprintf(it->tipo, sizeof it->tipo, "%s", tipo);
  it->temporada = t; it->episodio = e; it->progresso = prog;
}
// What desc_continuar_otimista does to the catalogue (descoberta.c), without the lock.
static void naFrente(const CatItem *novo) {
  static CatItem atual[20], saida[20];
  int n = cat_copiar_fileira("continue_watching", atual, 20, NULL), mudou;
  int k = cw_frente_compor(atual, n, novo, saida, 20, &mudou);
  if (mudou) cat_trocar_continuar(saida, k);
}

int main(void) {
  static CatItem it[6], cw[4];
  static CatFileira fs[2];
  const Fileira *lista;
  fil_definir_limite(FIL_LIMITE_MAX);
  ajustes_aplicar_blob("{\"continueWatchingEnabled\":true}");
  item(&it[0], "tt100", "movie", 0, 0, 40);
  item(&it[1], "tt200:2:3", "series", 2, 3, 30);
  item(&it[2], "tt300", "movie", 0, 0, 20);
  item(&it[3], "tt400", "movie", 0, 0, 0);
  item(&it[4], "tt200", "series", 0, 0, 0);    // a mesma serie numa fileira de catalogo
  snprintf(fs[0].chave, sizeof fs[0].chave, "continue_watching");
  snprintf(fs[0].titulo, sizeof fs[0].titulo, "Continuar assistindo");
  fs[0].ini = 0; fs[0].n = 3;
  snprintf(fs[1].chave, sizeof fs[1].chave, "lista");
  snprintf(fs[1].titulo, sizeof fs[1].titulo, "Lista");
  snprintf(fs[1].base, sizeof fs[1].base, "https://addon.invalid");
  snprintf(fs[1].catId, sizeof fs[1].catId, "top");
  fs[1].ini = 3; fs[1].n = 2;
  cat_definir_tudo(it, 5, fs, 2);
  quadro(); quadro();
  conferir("sem cartao", "tt100 tt200:2:3 tt300");

  // Left the player in the MIDDLE of T2E4 of series tt200: the island's card (clock running)
  // holds the work by the id the player had, which is the catalogue row's copy, with no
  // episode in the id. The choice is the same as in app.c.
  assert(cw_retido_definir(cw_retido_escolher(1, "tt200", "tt999")));
  quadro();
  conferir("cartao da ilha segura tt200", "tt100 tt300");
  lista = naHome("lista");
  assert(lista && lista->n == 2 && !strcmp(card(lista, 1), "tt200"));
  puts("ok  a fileira de catalogo continua com a serie (so o Continuar a esconde)");

  // The REBUILD that fecharSessao asks for publishes the series at the FRONT, with the new
  // episode. It stays out while the card holds it.
  item(&cw[0], "tt200:2:4", "series", 2, 4, 5);
  cw[1] = it[0]; cw[2] = it[2];
  cat_trocar_continuar(cw, 3);
  quadro();
  conferir("refacao com o cartao ainda na ilha", "tt100 tt300");
  // A second frame with no change does not bring it back (short guard).
  quadro();
  conferir("quadro seguinte", "tt100 tt300");

  // THE CARD RELEASES (dismissed / 30 min with no key): it comes back, and at the front.
  assert(cw_retido_definir(cw_retido_escolher(1, "", "")));
  quadro();
  conferir("cartao saiu da ilha", "tt200:2:4 tt100 tt300");

  // With no clock, what holds it is the "Retomar agora" strip (home_registrar_retorno).
  home_registrar_retorno(1, 600.0, 3000.0);   // tt100 no indice 1 agora
  assert(!strcmp(home_retomar_imdb(), "tt100"));
  assert(cw_retido_definir(cw_retido_escolher(0, "tt200", home_retomar_imdb())));
  quadro();
  conferir("faixa Retomar agora segura tt100", "tt200:2:4 tt300");

  // A rebuild that puts tt100 at the END while it is held; on release, app.c puts it at the
  // front (desc_continuar_otimista), here through the same composition.
  cw[0] = *cat_item(0); cw[1] = *cat_item(2); cw[2] = *cat_item(1);
  cat_trocar_continuar(cw, 3);
  quadro();
  conferir("refacao com a faixa segurando", "tt200:2:4 tt300");
  assert(cw_retido_definir(""));
  { CatItem novo = *cat_item(cat_indice_por_imdb("tt100")); naFrente(&novo); }
  quadro();
  conferir("faixa soltou: tt100 na frente", "tt100 tt200:2:4 tt300");
  // DISMISS the "Retomar agora" card (card menu, home_retomar_dispensar). Same sync as app.c
  // (cwRetidoSincronizar): on release, the title goes to the FRONT of Continuar assistindo.
  assert(ajustes_shot_valor("relogioTelaLocal", 1) && !ajustes_relogio_ligado());
  home_registrar_retorno(cat_indice_por_imdb("tt300"), 500.0, 3000.0);
  assert(cw_retido_definir(cw_retido_escolher(0, "", home_retomar_imdb())));
  quadro();
  conferir("retomar segura tt300", "tt100 tt200:2:4");
  assert(naHome("last_session") && naHome("last_session")->tipo == FILEIRA_RETORNO);
  home_retomar_dispensar();
  { char antes[64]; snprintf(antes, sizeof antes, "%s", cw_retido());
    assert(cw_retido_definir(cw_retido_escolher(0, "", home_retomar_imdb())));
    assert(antes[0] && !cw_retido_exclui(antes));
    { CatItem novo = *cat_item(cat_indice_por_imdb(antes)); naFrente(&novo); } }
  quadro();
  conferir("dispensado: tt300 na frente", "tt300 tt100 tt200:2:4");
  assert(!naHome("last_session"));
  puts("ok  o cartao dispensado sai e o titulo entra na frente");
  // "Tambem em Continuar assistindo" (2.0.2): when on, the retention excludes nothing.
  assert(!ajustes_cw_retido_tambem());
  assert(cw_retido_definir("tt300") && cw_retido_exclui("tt300"));
  { unsigned r0 = cw_retido_rev(); cw_retido_tambem_definir(1);
    assert(cw_retido_rev() != r0 && !cw_retido_exclui("tt300")); cw_retido_tambem_definir(1);
    cw_retido_tambem_definir(0); assert(cw_retido_exclui("tt300")); }
  assert(cw_retido_definir(cw_retido_escolher(0, "", home_retomar_imdb())));
  puts("ok  com a opcao ligada o titulo retido nao sai da fileira");
  // Republishing (network/catalogue): the card does NOT come back.
  cw[0] = *cat_item(cat_indice_por_imdb("tt300")); cw[1] = *cat_item(0); cw[2] = *cat_item(1);
  cat_trocar_continuar(cw, 3);
  quadro(); quadro();
  assert(!naHome("last_session") && !home_retomar_imdb()[0]);
  puts("ok  republicacao nao traz o cartao de volta");
  // A NEW exit from the player puts the card back (and holds it).
  home_registrar_retorno(cat_indice_por_imdb("tt100"), 700.0, 3000.0);
  assert(cw_retido_definir(cw_retido_escolher(0, "", home_retomar_imdb())));
  quadro();
  assert(naHome("last_session") && !strcmp(home_retomar_imdb(), "tt100"));
  puts("ok  nova saida mostra o cartao de novo");
  // Troca de conta/perfil: esquece e solta o hold sem pedir a frente.
  home_retomar_esquecer();
  assert(!cw_retido()[0] && !home_retomar_imdb()[0]);
  quadro();
  assert(!naHome("last_session"));
  puts("ok  troca de conta/perfil esquece o cartao");
  puts("cwretido_home: tudo ok");
  return 0;
}

// No texture loaded in this navigation fixture: uses the standard proportion.
float tex_aspecto(const char *caminho) { (void)caminho; return 0.0f; }
