// "REMOVE FROM CONTINUAR ASSISTINDO" LEAVES RIGHT AWAY AND DOES NOT COME BACK WITH THE OLD REMOTE.
//
// Owner's request (22/09): "na samsung o remove watching nao ta atualizando a fila na hora" (on Samsung the remove from
// watching is not updating the queue right away). Two halves, one per binary (see tests/cwremover.sh):
//
//   THIS FILE - the PUBLISHED row and the rebuild. descoberta.c in full is included by #include (like tests/cateps.c), with
//   catalogo.c and progresso.c REAL; only the network is a double: a fake "Trakt" whose /sync/playback the test controls, with
//   whatever paused_at it wants.
//     1. remove -> the published "continue_watching" window no longer has the item, the other rows do not change content, and
//        cat_revisao goes up (without it the short-guard home does not remount; tests/cwremover_home.c);
//     2. a rebuild that receives from Trakt the item with a paused_at OLDER than the removal (the DELETE has not arrived yet)
//        does not bring it back;
//     3. the same for the rebuild that was assembled BEFORE the removal and publishes AFTER (thread in flight) and for the full
//        cycle (cat_definir_tudo);
//     4. the snapshot of the last assembly (desc_remontar_fileiras, on each sync) does not return the old window;
//     5. with a NEWER paused_at (watched again on another device) it comes back - and also when the new record is LOCAL.
//
//   bash tests/cwremover.sh
// Home state doubles (Codex merge): no valid snapshot here, which is the case of a first startup - the removal is what this test checks.
#include "../src/homeestado.h"
unsigned homeestado_geracao(void) { return 1; }
unsigned recomenda_geracao(void) { return 1; }
int homeestado_contexto_valido(void) { return 0; }
int homeestado_tem_fileira(const char *chave) { (void)chave; return 0; }
int homeestado_ordem_fileira(const char *chave) { (void)chave; return -1; }
int homeestado_salvar_se_geracao(const CatFileira *fils, int n, unsigned g) { (void)fils; (void)n; (void)g; return 1; }
int homeestado_identidade_geracao(unsigned g, char *dono, unsigned tamDono, int *perfil) {
  (void)g; if (dono && tamDono) dono[0] = 0; if (perfil) *perfil = 0; return 0; }
int arte_reserva_episodios(const char *imdb, const char *corpo) { (void)imdb; (void)corpo; return 0; }

int ajustes_social(void) { return 1; }
int ajustes_hist_conta(void) { return 1; }
int ajustes_busca_cinemeta(void) { return 1; }
int ajustes_busca_nuvio(void) { return 0; }   // #311: Primeiro (padrao)
int ajustes_ocultar_filmes_vistos(void) { return 0; }    // #366: descoberta.c le o ajuste
#include "../src/descoberta.c"
Uint32 SDL_GetTicks(void) { return 0; }
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#include "jellyfin_stub.inc"

// --- DUBLES: so fazem descoberta.c linkar (o conjunto de tests/cateps.c) -----
int         ajustes_idioma_ingles(void) { return 0; }
int ajustes_idioma(void) { return 0; }
int   ajustes_cw_ordem(void)               { return 0; }   // Padrao (issue #127)
int   ajustes_cw_concluido(void)           { return 90; }  // Percentual assistido de fabrica
int   ajustes_cw_minimo(void)             { return 1; }
int   ajustes_cw_mostrar_nao_exibidos(void) { return 1; }
int   ajustes_cw_proximo(void) { return 1; }
const char *i18n(const char *s)         { return s; }
const char *idioma_mes_data(int mes, const char *nomePt) { (void)mes; return nomePt; }
const char *dados_dir(void)             { return ""; }
const char *sessao_usuario(void)        { return ""; }
int         perfis_ativo(void)          { return 1; }
// The account is not connected in this fixture: fixed session 0 (tests/stub_perfisessao.h).
#include "stub_perfisessao.h"
// Optional boundaries of descoberta.c: without a list snapshot the pruning is postponed, never fabricated; catalog pruning does not
// exist in this fixture.
int addons_copiar_identidades(AddonIdentidade *saida, int max, unsigned versao, int perfil) {
  (void)saida; (void)max; (void)versao; (void)perfil; return -1;
}
int addons_travar_lista(unsigned versao, int perfil) { (void)versao; (void)perfil; return 0; }
void addons_destravar_lista(void) {}
int fil_podar_catalogos_de(const char *const *ids, const char *const *bases, int n,
                           int perfil, unsigned versao) {
  (void)ids; (void)bases; (void)n; (void)perfil; (void)versao; return 0;
}
char *dados_ler(const char *nome)                 { (void)nome; return NULL; }
int   dados_gravar(const char *nome, const char *c) { (void)nome; (void)c; return 1; }
int   dados_apagar(const char *nome)              { (void)nome; return 1; }
void  SDL_Delay(Uint32 ms)                 { usleep(ms * 1000); }
int   ajustes_cw_fonte(void)               { return 0; }   // AJ_CWF_AMBAS
int   ajustes_tmdb_ligado(void)            { return 0; }
int   ajustes_tmdb_basico(void)            { return 0; }
int   ajustes_meta_externo(void)           { return 0; }
int   ajustes_meta_so_cinemeta(void)        { return 0; }
int   ajustes_fundo_addon(void)            { return 0; }
int   ajustes_logo_addon(void)             { return 0; }
int   addons_aceita_id(int i, const char *t, const char *id) { (void)i; (void)t; (void)id; return -1; }
int   ajustes_tmdb_arte(void)              { return 0; }
int   ajustes_tmdb_elenco(void)            { return 0; }
int   ajustes_tmdb_cw(void)                { return 0; }
const char *ajustes_tmdb_idioma(void)      { return "pt-BR"; }
const char *ajustes_tmdb_chave(void)       { return ""; }
void  fil_gravar_registro(void)            { }
int   fil_lista_e_deste_perfil(int p)       { (void)p; return 1; }
unsigned fil_perfil_geracao(void)          { return 0; }
FilPassada fil_passada_ler(void)          { FilPassada p = {0, 0}; return p; }
int   fil_passada_valida(const FilPassada *p) { (void)p; return 1; }
void  fil_registrar_de(const FilPassada *p, const char *c, const char *t, const char *a, const char *k, int n) { (void)p; (void)c; (void)t; (void)a; (void)k; (void)n; }
void  fil_registrar_se_couber_de(const FilPassada *p, const char *c, const char *t, const char *a, const char *k) { (void)p; (void)c; (void)t; (void)a; (void)k; }
int   fil_podar_catalogos(const char *const *ids, const char *const *bases, int n,
                          int perfilDaLista) {
  (void)ids; (void)bases; (void)n; (void)perfilDaLista; return 0; }
int fil_marcar_declaradas(const char *const *chaves, int n, int perfilDaLista) { (void)chaves; (void)n; (void)perfilDaLista; return 0; }
int fil_marcar_sem_addon(const char *const *ids, const char *const *bases, const int *ativos, int n, int perfilDaLista) {
  (void)ids; (void)bases; (void)ativos; (void)n; (void)perfilDaLista; return 0;
}
int   fil_addon_novo(const char *id, const char *base) { (void)id; (void)base; return 0; }
int   addons_perfil_da_lista(void)         { return 0; }
int addons_base_desligada(const char *b) { (void)b; return 0; }   // 203-desligados
int   addons_ativo(int i)                  { (void)i; return 1; }
int   fil_limite(void)                     { return 16; }
int   fil_oculta(const char *c)            { (void)c; return 0; }
int   fil_adicionada_na_tv(const char *c) { (void)c; return 0; }
int   fil_estado_chave(const char *c) { (void)c; return -1; }
const char *fil_hero_fonte(void) { return ""; }
// Doubles of the quota choice (#126): nothing chosen on the TV, and the registry of catalogs outside the quota is of no interest to this test.
int fil_escolhida(const char *c) { (void)c; return -1; }
int fil_migrar_197(const char *const *c, int n) { (void)c; (void)n; return 0; }
void fil_registrar_se_couber(const char *c, const char *t, const char *a,
                             const char *tp) { (void)c; (void)t; (void)a; (void)tp; }
void  fil_registrar(const char *c, const char *t, const char *a,
                    const char *tp, int itens) {
  (void)c; (void)t; (void)a; (void)tp; (void)itens;
}
// Context in parts (homeestado.h, 1.4.5): constant here, so nothing changes in the middle of the build and its end follows the usual path.
void homeestado_contexto(HomeContexto *c) { *c = (HomeContexto){0}; c->perfil = 1; }
int homeestado_mudancas(const HomeContexto *a, const HomeContexto *b) { (void)a; (void)b; return 0; }
const char *homeestado_mudancas_texto(int m, char *b, unsigned t) { (void)m; if (b && t) b[0] = 0; return b; }
int   fil_tem_ordem(void)                  { return 0; }
int   fil_unir(const char *const *c, int n, int *s, int m) {
  int i; (void)c; for (i = 0; i < n && i < m; i++) s[i] = i; return i;
}
void  marco(const char *n)                 { (void)n; }
int   simkl_ativo(void)                    { return 0; }
void simkl_vistos_sincronizar(void) {}
int   simkl_continuar(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_e_a_seguir(const char *id)     { (void)id; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   ajustes_salvos_no_simkl(void)        { return 0; }
int   trakt_enfeitar_lote(CatItem *s, int n) { (void)s; return n; }
int   trakt_lista(const char *q, CatItem *s, int m) { (void)q; (void)s; (void)m; return 0; }
int   trakt_lista_cresc(const char *q, CatItem **s, int m) { (void)q; (void)s; (void)m; return 0; }
// The app's own social service (recomenda.c) is left out of this test: the union is only what Trakt brought.
int   recomenda_social_mesclar(CatItem *i, int nTrakt, int max) { (void)i; (void)max; return nTrakt; }
// As variantes de sessao validam a identidade e delegam ao duble acima.
int recomenda_social_mesclar_sessao(CatItem *i, int nTrakt, int max, uint64_t s) {
  return perfis_sessao_atual(s) ? recomenda_social_mesclar(i, nTrakt, max) : 0;
}
int trakt_enfeitar_lote_sessao(CatItem *s, int n, uint64_t sessao) {
  return perfis_sessao_atual(sessao) ? trakt_enfeitar_lote(s, n) : 0;
}
int   trakt_social(CatItem *s, int m)      { (void)s; (void)m; return 0; }
int   trakt_e_a_seguir(const char *id)     { (void)id; return 0; }
int   trakt_progresso_ocultar(const char *i, int o) { (void)i; (void)o; return 0; }
// The account's "A seguir" (#199): no watched items here, and with Trakt "no ar" the path does not even run. Only to link.
int   trakt_ativo(void)                    { return 1; }
int   ajustes_cw_do_episodio_mais_alto(void) { return 1; }
int   contalib_sementes_a_seguir(ContaSemente *s, int m, int a) { (void)s; (void)m; (void)a; return 0; }
const char *nuvem_trakt_cliente(void)      { return ""; }
void addons_lista_travar(void) {}
void addons_lista_destravar(void) {}
int   addons_n(void)                       { return 0; }
const char *addons_base(int i)             { (void)i; return ""; }
const char *addons_id_manifesto(int i)     { (void)i; return ""; }
const char *addons_nome(int i)             { (void)i; return "addon"; }
unsigned addons_versao(void)               { return 1; }
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
void  addons_manifesto_lido(int i, const char *corpo) { (void)i; (void)corpo; }
char *rede_baixar(const char *u, int t)    { (void)u; (void)t; return NULL; }
char *rede_baixar_com(const char *u, int t, const char *const *c) {
  (void)c; return rede_baixar(u, t); }
int   arte_reserva_registrar(const char *url, const char *imdb, int poster) {
  (void)url; (void)imdb; (void)poster; return 1; }

// --- O "TRAKT" FALSO ---------------------------------------------------------
// /sync/playback: tres filmes pausados. O teste mexe no paused_at de tt2.
static long long pausadoTt2 = 900000;
static int nFalsos = 3;   // the 6th test (#205) adds tt4 in the middle of a build
int trakt_continuar(CatItem *s, int m) {
  static const char *ids[4] = { "tt1", "tt2", "tt3", "tt4" };
  int i;
  for (i = 0; i < nFalsos && i < m; i++) {
    memset(&s[i], 0, sizeof s[i]);
    snprintf(s[i].imdb, sizeof s[i].imdb, "%s", ids[i]);
    snprintf(s[i].titulo, sizeof s[i].titulo, "Filme %s", ids[i]);
    snprintf(s[i].tipo, sizeof s[i].tipo, "movie");
    s[i].progresso = 40;
    s[i].retomadoMs = i == 1 ? pausadoTt2 : 900000 - i;
  }
  return i;
}
int trakt_cw_concluiu(const char *id, long long ms) { (void)id; (void)ms; return 0; }
int   trakt_continuar_falhou(void)        { return 0; }

static long long agora = 1000000;
static long long relogioTeste(void) { return agora; }

// --- O QUE O TESTE OLHA ------------------------------------------------------
static const CatFileira *fileiraPorChave(const char *chave) {
  int r;
  for (r = 0; r < cat_n_fileiras(); r++)
    if (!strcmp(cat_fileira(r)->chave, chave)) return cat_fileira(r);
  return NULL;
}
static int naContinuar(const char *imdb) {
  const CatFileira *f = fileiraPorChave("continue_watching");
  int i;
  if (!f) return 0;
  for (i = 0; i < f->n; i++)
    if (!strcmp(cat_item(f->ini + i)->imdb, imdb)) return 1;
  return 0;
}
static int nContinuar(void) {
  const CatFileira *f = fileiraPorChave("continue_watching");
  return f ? f->n : 0;
}
// The bottom row has to keep showing THE SAME titles: it is the title the person sees, not the index.
static void conferirLista(void) {
  const CatFileira *f = fileiraPorChave("lista");
  assert(f && f->n == 2);
  assert(!strcmp(cat_item(f->ini)->imdb, "tt90"));
  assert(!strcmp(cat_item(f->ini + 1)->imdb, "tt91"));
}

// Publishes as montar() publishes: the resume row at ini=0 and a catalog row after it. Keeps the snapshot in filsMontadas, like montar().
static void cicloCompleto(void) {
  CatItem lote[CONT_MAX + 2];
  int nc = montarContinuar(lote, CONT_MAX);
  memset(&lote[nc], 0, sizeof lote[0] * 2);
  snprintf(lote[nc].imdb, sizeof lote[nc].imdb, "tt90");
  snprintf(lote[nc + 1].imdb, sizeof lote[nc + 1].imdb, "tt91");
  memset(filsMontadas, 0, sizeof filsMontadas[0] * 2);
  snprintf(filsMontadas[0].chave, sizeof filsMontadas[0].chave, "continue_watching");
  filsMontadas[0].ini = 0; filsMontadas[0].n = nc;
  snprintf(filsMontadas[1].chave, sizeof filsMontadas[1].chave, "lista");
  snprintf(filsMontadas[1].base, sizeof filsMontadas[1].base, "https://addon.invalid");
  snprintf(filsMontadas[1].catId, sizeof filsMontadas[1].catId, "top");
  filsMontadas[1].ini = nc; filsMontadas[1].n = 2;
  nFileirasMontadas = 2;
  cat_definir_tudo(lote, nc + 2, filsMontadas, 2);
}

int main(void) {
  unsigned rev;
  prog_definir_relogio(relogioTeste);

  cicloCompleto();
  assert(nContinuar() == 3 && naContinuar("tt2"));
  conferirLista();

  // 1. REMOVE: the published row no longer has the item, in the same step.
  rev = cat_revisao();
  assert(desc_tirar_continuar("tt2", 0, 0) == 1);
  assert(!naContinuar("tt2"));
  assert(nContinuar() == 2 && naContinuar("tt1") && naContinuar("tt3"));
  conferirLista();
  assert(cat_revisao() != rev);
  puts("ok  remover tira o card da fileira publicada e sobe a revisao");

  // 2. REBUILD with Trakt still returning tt2, paused_at from BEFORE the removal (900000 < 1000000): does not come back.
  agora = 1000500;
  fioContinuar(NULL);
  assert(!naContinuar("tt2") && nContinuar() == 2);
  conferirLista();
  puts("ok  refacao com paused_at mais velho que a remocao nao traz de volta");

  // 3a. IN-FLIGHT THREAD: assembled before the removal (tt2 in the batch), published after.
  { CatItem lote[CONT_MAX]; int k;
    memset(lote, 0, sizeof lote);
    for (k = 0; k < 3; k++) {
      snprintf(lote[k].imdb, sizeof lote[k].imdb, "tt%d", k + 1);
      lote[k].progresso = 40; lote[k].retomadoMs = 900000 - k;
    }
    cat_trocar_continuar(lote, 3);
    assert(!naContinuar("tt2") && nContinuar() == 2);
    conferirLista(); }
  // 3b. FULL CYCLE that assembled the row before and publishes after.
  { CatItem lote[5]; CatFileira fs[2]; int k;
    memset(lote, 0, sizeof lote); memset(fs, 0, sizeof fs);
    for (k = 0; k < 3; k++) {
      snprintf(lote[k].imdb, sizeof lote[k].imdb, "tt%d", k + 1);
      lote[k].progresso = 40; lote[k].retomadoMs = 900000 - k;
    }
    snprintf(lote[3].imdb, sizeof lote[3].imdb, "tt90");
    snprintf(lote[4].imdb, sizeof lote[4].imdb, "tt91");
    snprintf(fs[0].chave, sizeof fs[0].chave, "continue_watching"); fs[0].n = 3;
    snprintf(fs[1].chave, sizeof fs[1].chave, "lista"); fs[1].ini = 3; fs[1].n = 2;
    cat_definir_tudo(lote, 5, fs, 2);
    assert(!naContinuar("tt2") && nContinuar() == 2);
    conferirLista(); }
  puts("ok  publicacao montada antes da remocao (refacao e ciclo) nao traz de volta");

  // 4. THE SNAPSHOT OF THE ASSEMBLY (desc_remontar_fileiras runs on each sync) is the one from BEFORE: continue_watching n=3 and "lista"
  //    at ini=3. cat_trocar_continuar and the removal shifted the published windows without touching filsMontadas; republishing the
  //    snapshot would put "lista" one title further and the resume with the first of the list inside. The published window wins.
  cicloCompleto();                 // new snapshot already without tt2 (n=2)
  filsMontadas[0].n = 3;           // the old snapshot from before the removal
  filsMontadas[1].ini = 3;
  desc_remontar_fileiras();
  assert(!naContinuar("tt2") && nContinuar() == 2);
  conferirLista();
  puts("ok  remontar sem rede nao devolve a janela velha");

  // 5a. WATCHED AGAIN ON ANOTHER DEVICE: paused_at after the removal.
  pausadoTt2 = 1000200;
  agora = 1000800;
  fioContinuar(NULL);
  assert(naContinuar("tt2") && nContinuar() == 3);
  conferirLista();
  puts("ok  paused_at mais novo que a remocao traz de volta");

  // 5b. WATCHED AGAIN HERE: Trakt still with the old paused_at, but the player recorded locally after the removal.
  assert(desc_tirar_continuar("tt3", 0, 0) == 1 && !naContinuar("tt3"));
  agora = 1001000;
  fioContinuar(NULL);
  assert(!naContinuar("tt3"));
  agora = 1002000;
  assert(prog_gravar_local("tt3", 0, 0, 600.0, 6000.0, -1));
  fioContinuar(NULL);
  assert(naContinuar("tt3"));
  conferirLista();
  puts("ok  registro local mais novo que a remocao traz de volta");

  // 6. THE REBUILD IN THE MIDDLE OF AN ASSEMBLY STAYS (#205). montar() computes the row at the start and publishes seconds later; in the
  //    middle, the sync brought tt4 and the rebuild published it. The publication of montar() must not return the old list (on the Q80A
  //    5 "a seguir" became 1 until the next rebuild).
  { CatItem lote[CONT_MAX + 2]; CatFileira fs[2]; int nc;
    agora = 1003000;
    nc = montarContinuar(lote, CONT_MAX);   // como montar(): o lote velho
    cwGerMontar = cwGer;
    assert(nc == 3);
    memset(&lote[nc], 0, sizeof lote[0] * 2);
    snprintf(lote[nc].imdb, sizeof lote[nc].imdb, "tt90");
    snprintf(lote[nc + 1].imdb, sizeof lote[nc + 1].imdb, "tt91");
    memset(fs, 0, sizeof fs);
    snprintf(fs[0].chave, sizeof fs[0].chave, "continue_watching"); fs[0].n = nc;
    snprintf(fs[1].chave, sizeof fs[1].chave, "lista"); fs[1].ini = nc; fs[1].n = 2;
    nFalsos = 4;
    fioContinuar(NULL);                     // a refacao do meio
    assert(nContinuar() == 4 && naContinuar("tt4"));
    publicarMontagem(lote, nc + 2, fs, 2);  // o fim de montar(), lote velho
    assert(nContinuar() == 4 && naContinuar("tt4"));
    conferirLista();
    // AND WITHOUT A REBUILD IN THE MIDDLE the montar() list stands: the new cycle computed after the last rebuild, so it is the newest.
    nFalsos = 3;
    nc = montarContinuar(lote, CONT_MAX);
    cwGerMontar = cwGer;
    memset(&lote[nc], 0, sizeof lote[0] * 2);
    snprintf(lote[nc].imdb, sizeof lote[nc].imdb, "tt90");
    snprintf(lote[nc + 1].imdb, sizeof lote[nc + 1].imdb, "tt91");
    fs[0].n = nc; fs[1].ini = nc;
    publicarMontagem(lote, nc + 2, fs, 2);
    assert(nContinuar() == 3 && !naContinuar("tt4"));
    conferirLista(); }
  puts("ok  refacao feita no meio da montagem nao e coberta pela publicacao do fim");

  puts("cwremover: tudo ok");
  return 0;
}
