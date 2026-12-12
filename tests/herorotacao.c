// AUTOMATIC ROTATION OF THE HIGHLIGHT: what holds it and what turns it off.
//
// Owner, 30/09: "if I go back one title in the highlight, the rotation stops" and "the
// rotation does not change the title while the trailer is playing". This test drives
// home_evento/home_atualizar as the main loop does (no window or TV, like tests/fimfileira.c:
// it includes src/home.c) and looks at the DESIRE to change (`heroDesejado`), which is what
// the carousel writes. Whoever carries it out is the drawing, and the drawing needs GL.
//
// What is left out: resetting heroAutoDesligado when returning to the home lives in
// home_desenhar (the `reentra`), which also needs GL; checked in the code, not here.
#include <assert.h>
int ctx_aberto(void) { return 0; }   // home.c asks whether the context menu is open
#include "../src/home.c"
// #204: the "Ocultar filmes assistidos" and the home's QR card with no add-ons stay still in
// this test (descoberta.c and homevazio.c are left out of the link).
void desc_ocultar_vistos_atualizar(void) {}
int  homevazio_ativo(int fileiras) { (void)fileiras; return 0; }
int  homevazio_evento(const SDL_Event *e) { (void)e; return 0; }
// heroAquecerVizinhos (home_atualizar) asks for the neighbours' art: no texture here.
unsigned long tex_hash_public(const char *c) { (void)c; return 0; }
GLuint tex_obter_hero_quente(const char *c) { (void)c; return 0; }
GLuint tex_obter_larg(const char *c, float w) { (void)c; (void)w; return 0; }
GLuint tex_obter_logo_larg_qualquer(const char *c, float w) { (void)c; (void)w; return 0; }
void marco(const char *m) { (void)m; }
// The highlight asks for the candidates' synopsis as soon as it assembles the set.
static int sinPedidos, sinUltimoN;
void desc_sinopse_hero(const int *idx, int n) { (void)idx; sinPedidos++; sinUltimoN = n; }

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
void dados_marcar_sujo(int leve) { (void)leve; }
const char *ling_legenda(void) { return ""; }
const char *ling_audio(void) { return ""; }
const char *ling_conta_legenda_valor(void) { return ""; }
const char *ling_conta_legenda2_valor(void) { return ""; }
const char *ling_conta_audio_valor(void) { return ""; }
void ling_conta_legenda(const char *v) { (void)v; }
void ling_conta_legenda2(const char *v) { (void)v; }
void ling_conta_audio(const char *v) { (void)v; }
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
const char *addons_nome_por_id(const char *id) { (void)id; return ""; }
int  tex_falhou(const char *u) { (void)u; return 0; }
int  tex_largura_fonte(const char *u) { (void)u; return 0; }
float tex_aspecto(const char *u) { (void)u; return 0.0f; }
const char *tex_arquivo(const char *u) { (void)u; return NULL; }
int  player_aberto(void) { return 0; }
int  detail_aberto(void) { return 0; }
// The trailer is controlled by the test: open and playing = the hero must not rotate.
static int trAberto, trTocando;
int  trailer_aberto(void) { return trAberto; }
int  trailer_tocando(void) { return trAberto && trTocando; }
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

// The test's clock starts from SDL_GetTicks: the keys record heroTrocaEm and heroUltTecla
// with the real clock, and the loop gets the test's one.
static Uint32 relogio;
static void quadro(int quantos) {
  for (int i = 0; i < quantos; i++) { relogio += 16; home_atualizar(0.016f, relogio); }
}
static void avanca_s(int s) { quadro(s * 1000 / 16); }
static void tecla(SDL_Keycode k) {
  SDL_Event e; memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
  home_evento(&e);
  quadro(1);
}

int main(void) {
  static CatItem it[12];
  static CatFileira fs[2];
  int i;
  for (i = 0; i < 12; i++) {
    snprintf(it[i].imdb, sizeof it[i].imdb, "tt%07d", 2000 + i);
    snprintf(it[i].titulo, sizeof it[i].titulo, "T%d", i);
    snprintf(it[i].tipo, sizeof it[i].tipo, "movie");
    snprintf(it[i].backdrop, sizeof it[i].backdrop, "https://b.invalid/%d.jpg", i);
  }
  snprintf(fs[0].chave, sizeof fs[0].chave, "continue_watching");
  snprintf(fs[0].titulo, sizeof fs[0].titulo, "Continuar");
  fs[0].ini = 0; fs[0].n = 6;
  snprintf(fs[1].chave, sizeof fs[1].chave, "catalogo_1");
  snprintf(fs[1].titulo, sizeof fs[1].titulo, "Lista");
  snprintf(fs[1].base, sizeof fs[1].base, "https://example.invalid/addon");
  snprintf(fs[1].tipo, sizeof fs[1].tipo, "movie");
  snprintf(fs[1].catId, sizeof fs[1].catId, "id1");
  fs[1].ini = 6; fs[1].n = 6;
  cat_definir_tudo(it, 12, fs, 2);
  relogio = SDL_GetTicks() + 1000;
  quadro(2);
  assert(focoHero && heroNLista() >= 3);

  assert(sinPedidos >= 1 && sinUltimoN == heroNLista());
  puts("ok  conjunto do destaque montado: a sinopse dos candidatos e pedida");

  // (1) Parada, a rotacao gira: 12 s de ocio + o intervalo de 7 s.
  heroDesejado = -1;
  avanca_s(20);
  assert(heroDesejado >= 0);
  puts("ok  destaque parado: o carrossel escolhe o proximo titulo");

  // (2) MOVING FORWARD does NOT turn it off: the carousel comes back after idleness.
  heroDesejado = -1;
  tecla(SDLK_RIGHT);
  assert(!heroAutoDesligado);
  heroDesejado = -1;
  avanca_s(20);
  assert(heroDesejado >= 0);
  puts("ok  avancar (direita) so reinicia os relogios: a rotacao volta");

  // (3) GOING BACK one title (left, away from the first position) turns the visit off.
  tecla(SDLK_RIGHT);          // leaves position 0, otherwise left opens the menu
  tecla(SDLK_LEFT);
  assert(heroAutoDesligado);
  heroDesejado = -1;
  avanca_s(120);
  assert(heroDesejado < 0);
  puts("ok  voltar um titulo desliga a rotacao (2 min parado, nada troca)");

  // (4) A new visit (what home_desenhar does in `reentra`) turns it back on.
  heroAutoDesligado = 0;
  heroDesejado = -1;
  avanca_s(20);
  assert(heroDesejado >= 0);
  puts("ok  nova visita a home religa a rotacao");

  // (5) DOES NOT CHANGE WITH THE TRAILER PLAYING: the same situation, with the trailer on air.
  ajustes_aplicar_blob("{\"trailerHero\":true}");
  heroTrailerItem = heroAtual;
  { const CatItem *ci = cat_item_exato(heroAtual);
    assert(ci);
    snprintf(heroTrailerImdb, sizeof heroTrailerImdb, "%s", ci->imdb); }
  trAberto = 1; trTocando = 1;
  heroDesejado = -1;
  heroTrocaEm = 0;
  avanca_s(60);
  if (ajustes_trailer_hero()) {
    assert(heroDesejado < 0);
    puts("ok  trailer tocando: o carrossel nao troca o titulo");
  } else puts("--  ajuste do trailer do destaque desligado neste ambiente: caso (5) nao se aplica");
  trTocando = 0;   // acabou/fechou: libera
  trAberto = 0;
  heroTrailerTentado = 1;
  avanca_s(20);
  assert(heroDesejado >= 0);
  puts("ok  trailer terminado: a rotacao segue");

  // (6) PRE-FETCH WITH THE TRAILER BEING SEARCHED FOR (C9, 08/10, 2.0.3). Each title in the
  // carousel has its trailer search, and during it heroTrailerSegurando is true: the pre-fetch
  // (3 s before the change) never left, and the TV's log did not have a single `pre-busca`
  // line. Now the search does not prevent it; the trailer PLAYING still prevents it (it can
  // last minutes).
  if (ajustes_trailer_hero()) {
    const CatItem *ci;
    heroAutoDesligado = 0;
    heroTrailerItem = heroAtual;
    ci = cat_item_exato(heroAtual);
    assert(ci);
    snprintf(heroTrailerImdb, sizeof heroTrailerImdb, "%s", ci->imdb);
    heroTrailerTentado = 0;
    heroTrailerDesde = relogio;
    trAberto = 0; trTocando = 0;            // only searching, nothing on air
    heroDesejado = -1;
    heroTrocaEm = relogio + 2000;           // dentro dos NV_HERO_PRE_MS finais
    quadro(1);
    assert(heroTrailerSegurando(relogio));  // o carrossel esta segurado...
    assert(heroPreItem >= 0 && heroPreItem != heroAtual);   // ...e a pre-busca sai
    puts("ok  busca do trailer segurando o carrossel: a pre-busca do proximo sai");
    trAberto = 1; trTocando = 1;            // agora o trailer toca
    heroTrocaEm = relogio + 2000;
    quadro(1);
    assert(heroPreItem < 0);
    puts("ok  trailer tocando: sem pre-busca (arte ficaria parada)");
    trAberto = 0; trTocando = 0;
    heroTrailerTentado = 1;
  } else puts("--  ajuste do trailer do destaque desligado: caso (6) nao se aplica");

  // (7) HOME HIDDEN BEHIND THE PROFILE CHOICE (C9, 08/10, 2.0.3): app.c calls home_atualizar
  // with the profile screen in front, the drawing NEVER runs, and it is the drawing that
  // carries out the change. The carousel set heroDesejado every 7 s and it stayed stuck (log:
  // 38 min, 0 `[hero] espera`, 327 `desejado=322`). Hidden, the home chooses nothing and the
  // diagnostic says nothing; on return, the carousel restarts from the re-armed clock.
  heroAutoDesligado = 0;
  heroTrailerTentado = 1;
  trAberto = 0; trTocando = 0;
  heroDesejado = -1;
  heroPendente = heroAtual;
#ifndef SEM_OCULTA
  home_oculta(1);
#endif
  avanca_s(60);
  assert(heroDesejado < 0);
  puts("ok  home escondida (escolha de perfil): o carrossel nao marca troca");
#ifndef SEM_OCULTA
  home_oculta(0);
#endif
  avanca_s(30);
  assert(heroDesejado >= 0);
  puts("ok  home de volta: a rotacao recomeca");
  puts("herorotacao: PASS");
  return 0;
}
