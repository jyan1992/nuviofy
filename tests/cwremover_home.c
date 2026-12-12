// THE HOME REBUILDS ON THE SAME BOARD where "Tirar de Continuar assistindo" removes the card. Half of tests/cwremover.sh; the other half (published row and rebuild) is in tests/cwremover.c.
//
// THE DEFECT MEASURED HERE (22/09): sincronizarFileiras gained, in 1.4, a short guard by counters (cat_revisao, fil_revisao, col_revisao, number of rows). Removal shrank the window without raising any of them, and the home kept n=3 on a row that was already n=2: the removed card was covered by its neighbour, the last one appeared twice (the orphan slot), and only the next republish got it right. No window, network or TV: includes src/home.c directly, like tests/fimfileira.c.
#include <assert.h>
// Doubles of the Codex art cache (same as tests/home_layout.c).
void cachearte_marcar_grupo(int grupo, const char *url, int variante, int essencial, int emUso) {
  (void)grupo; (void)url; (void)variante; (void)essencial; (void)emUso; }
void cachearte_limpar_referencias_grupo(int grupo) { (void)grupo; }
void cachearte_estatisticas_pedir(void) {}
void tex_cache_marcar_larg(int grupo, const char *url, float larg, int essencial, int emUso) {
  (void)grupo; (void)url; (void)larg; (void)essencial; (void)emUso; }
#include "../src/home.c"
// heroAquecerVizinhos (home_atualizar) requests the neighbours' art: no texture here.
unsigned long tex_hash_public(const char *c) { (void)c; return 0; }
GLuint tex_obter_hero_quente(const char *c) { (void)c; return 0; }
GLuint tex_obter_larg(const char *c, float w) { (void)c; (void)w; return 0; }
GLuint tex_obter_logo_larg_qualquer(const char *c, float w) { (void)c; (void)w; return 0; }
void marco(const char *m) { (void)m; }
void desc_sinopse_hero(const int *idx, int n) { (void)idx; (void)n; }
void desc_ocultar_vistos_atualizar(void) {}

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
// The second language (legenda2/audio2) and the manual offset: ajustes.c started talking to them in idiomasDoBlob/gravar; in this fixture none of that enters the rule. Same doubles as tests/ajustes_creditos.c.
const char *ling_audio2(void) { return ""; }
const char *ling_conta_audio2_valor(void) { return ""; }
void ling_conta_audio2(const char *v) { (void)v; }
void legenda2_atualizar_offset_manual(int ms) { (void)ms; }
void ling_conta_legenda(const char *v) { (void)v; }
void ling_conta_legenda2(const char *v) { (void)v; }
void ling_conta_audio(const char *v) { (void)v; }
void selospacote_conta_do_blob(const char *blob) { (void)blob; }
int selospacote_n(void) { return 0; }
int   perfis_ativo(void) { return 1; }
unsigned addons_versao(void) { return 1; }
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

int main(void) {
  static CatItem it[5];
  static CatFileira fs[2];
  const Fileira *cw, *lista;
  int i;
  fil_definir_limite(FIL_LIMITE_MAX);
  // The resume row comes ON from the profile; without a settings file this binary's default turns it off, and the home would not even build it.
  ajustes_aplicar_blob("{\"continueWatchingEnabled\":true}");
  for (i = 0; i < 5; i++) {
    snprintf(it[i].imdb, sizeof it[i].imdb, "tt%d", i);
    snprintf(it[i].titulo, sizeof it[i].titulo, "T%d", i);
    snprintf(it[i].tipo, sizeof it[i].tipo, "movie");
    it[i].progresso = i < 3 ? 40 : 0;
  }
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
  cw = naHome("continue_watching");
  assert(cw && cw->n == 3);

  // The gesture: the same call that desc_tirar_continuar makes (ctxmenu.c), and ONE home_atualizar frame later: the frame in which the menu closes.
  assert(cat_tirar_continuar("tt1") == 1);
  quadro();
  cw = naHome("continue_watching");
  assert(cw);
  if (cw->n != 2) {
    fprintf(stderr, "home ainda com %d cards em Continuar assistindo (esperado 2): "
            "%s %s %s\n", cw->n, card(cw, 0), card(cw, 1), cw->n > 2 ? card(cw, 2) : "");
    return 1;
  }
  assert(!strcmp(card(cw, 0), "tt0") && !strcmp(card(cw, 1), "tt2"));
  lista = naHome("lista");
  assert(lista && lista->n == 2);
  assert(!strcmp(card(lista, 0), "tt3") && !strcmp(card(lista, 1), "tt4"));
  puts("ok  home remonta no mesmo quadro: tt1 fora, sem card repetido, lista intacta");

  // THE LAST card: the row leaves the home, no empty header stays.
  assert(cat_tirar_continuar("tt0") == 1 && cat_tirar_continuar("tt2") == 1);
  quadro();
  assert(!naHome("continue_watching"));
  lista = naHome("lista");
  assert(lista && !strcmp(card(lista, 0), "tt3") && !strcmp(card(lista, 1), "tt4"));
  puts("ok  tirar o ultimo card tira a fileira da home");
  puts("cwremover_home: tudo ok");
  return 0;
}

// No texture loaded in this navigation fixture: uses the default ratio.
float tex_aspecto(const char *caminho) { (void)caminho; return 0.0f; }
