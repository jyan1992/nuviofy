// THE ASSEMBLY OF "CONTINUE WATCHING" FOLLOWS THE ORDERING (issue #127).
// Part of tests/cwordem.sh: includes src/descoberta.c, like tests/cwremover.c,
// with a fake "Trakt" that returns paused items and "up next" with past and
// future premieres. It checks, per mode, the order that montarContinuar delivers,
// which items it publishes as future (cwo_e_futuro, which the home uses to split
// the row) and that turning `showUnairedNextUp` off removes the futures outright.
//
//   bash tests/cwordem.sh
// Doubles of the home state (Codex merge): no valid snapshot here, which is the
// case of a first start; the removal is what this test checks.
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
const char *i18n(const char *s)         { return s; }
const char *idioma_mes_data(int mes, const char *nomePt) { (void)mes; return nomePt; }
const char *dados_dir(void)             { return ""; }
const char *sessao_usuario(void)        { return ""; }
int         perfis_ativo(void)          { return 1; }
// The account is not linked in this fixture: fixed session 0 (tests/stub_perfisessao.h).
#include "stub_perfisessao.h"
// Optional boundaries of descoberta.c: without a snapshot of the list the pruning
// is postponed, never made up; the social union and the catalog pruning do not
// exist here.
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
static int fonteTeste;          // 0 = AJ_CWF_AMBAS, 2 = so o Trakt
int   ajustes_cw_fonte(void)               { return fonteTeste; }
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
int   addons_fornece(int i, int oque)     { (void)i; (void)oque; return 0; }
int   addons_sondado(int i)              { (void)i; return 0; }
int   fil_limite(void)                     { return 16; }
int   fil_oculta(const char *c)            { (void)c; return 0; }
int   fil_adicionada_na_tv(const char *c) { (void)c; return 0; }
int   fil_estado_chave(const char *c) { (void)c; return -1; }
const char *fil_hero_fonte(void) { return ""; }
// Doubles of the quota choice (#126): nothing chosen on the TV, and the record of
// the catalogs outside the quota does not matter to this test.
int fil_escolhida(const char *c) { (void)c; return -1; }
int fil_migrar_197(const char *const *c, int n) { (void)c; (void)n; return 0; }
void fil_registrar_se_couber(const char *c, const char *t, const char *a,
                             const char *tp) { (void)c; (void)t; (void)a; (void)tp; }
void  fil_registrar(const char *c, const char *t, const char *a,
                    const char *tp, int itens) {
  (void)c; (void)t; (void)a; (void)tp; (void)itens;
}
// Context in parts (homeestado.h, 1.4.5): constant here, so nothing changes in the
// middle of the assembly and its end follows the usual path.
void homeestado_contexto(HomeContexto *c) { *c = (HomeContexto){0}; c->perfil = 1; }
int homeestado_mudancas(const HomeContexto *a, const HomeContexto *b) { (void)a; (void)b; return 0; }
const char *homeestado_mudancas_texto(int m, char *b, unsigned t) { (void)m; if (b && t) b[0] = 0; return b; }
int   fil_tem_ordem(void)                  { return 0; }
int   fil_unir(const char *const *c, int n, int *s, int m) {
  int i; (void)c; for (i = 0; i < n && i < m; i++) s[i] = i; return i;
}
void  marco(const char *n)                 { (void)n; }
static int simklAtivoTeste;
int   simkl_ativo(void)                    { return simklAtivoTeste; }
void simkl_vistos_sincronizar(void) {}
int   simkl_continuar(CatItem *s, int m)   { (void)s; (void)m; return 0; }
int   simkl_plantowatch(CatItem *s, int m) { (void)s; (void)m; return 0; }
int   ajustes_salvos_no_simkl(void)        { return 0; }
// The fake stub: for the ACCOUNT's "up next" (#199) it does what trakt.c does:
// notes the premiere and discards the series that ended (see ACCOUNT below).
int   trakt_enfeitar_lote(CatItem *s, int n);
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

static int modoTeste = CWO_PADRAO, naoExibidosTeste = 1;
int ajustes_cw_ordem(void)                { return modoTeste; }
static int concluidoTeste = 90;         // Percentual assistido; 90 de fabrica
int   ajustes_cw_concluido(void)           { return concluidoTeste; }
int   ajustes_cw_minimo(void)             { return 1; }
int ajustes_cw_mostrar_nao_exibidos(void) { return naoExibidosTeste; }
#ifndef CW205_MONTAGEM
int   ajustes_cw_proximo(void) { return 1; }
#endif

// --- THE FAKE "TRAKT" ---------------------------------------------------------
// By instant (most recent first after the assembly's ordering):
//   ttA:1:3   up next, premieres in 10 days  (future)
//   tt1       paused
//   ttB:2:1   up next, premieres tomorrow    (future)
//   ttC:1:8   up next, aired yesterday
//   tt2       paused
#define DIA (24LL * 60 * 60 * 1000)
static long long agoraMs;
typedef struct { char id[48]; int seguir, prog; long long quando, estreiaDias; } Falso;
static const Falso FALSO[] = {
  { "ttA:1:3", 1,  0, 900500,  10 },
  { "tt1",     0, 40, 900400,   0 },
  { "ttB:2:1", 1,  0, 900300,   1 },
  { "ttC:1:8", 1,  0, 900200,  -1 },
  { "tt2",     0, 60, 900100,   0 },
};
// BROTHERS (owner's C9, 24/09): Trakt sends 10 items, ALL "up next", and the most
// recent is Brothers S1E6, which premieres on 21/10. The account has 12 in
// progress, one of them Brothers S1E4 (older than Trakt's S1E6). That makes 21
// candidates for 12 places. With the simple slice the future one was always the
// one cut: "Separar futuros" gave "0 futuro(s)" and Brothers vanished from the home.
static const Falso BROTHERS[] = {
  { "tt6773088:1:6",  1, 0, 900900,  27 },
  { "tt32260680:1:2", 1, 0, 900800,  -2 },
  { "tt10541088:1:2", 1, 0, 900700,  -3 },
  { "tt11691774:1:2", 1, 0, 900600,  -4 },
  { "tt31091039:5:4", 1, 0, 900500,  -5 },
  { "tt31937954:1:3", 1, 0, 900400, -183 },
  { "tt2304589:1:2",  1, 0, 900300,  -6 },
  { "tt13111078:1:2", 1, 0, 900200,  -7 },
  { "tt10986410:1:2", 1, 0, 900100,  -8 },
  { "tt8599532:1:2",  1, 0, 900000,  -9 },
};
static const Falso *tabela = FALSO;
static int semDataPrimeiro;   // 1 = the first in the table comes without `released`
static int nTabela = (int)(sizeof FALSO / sizeof *FALSO);
int   trakt_progresso_ocultar(const char *i, int o) { (void)i; (void)o; return 0; }
#define NFALSO nTabela
int trakt_e_a_seguir(const char *id) {
  int i;
  for (i = 0; i < NFALSO; i++) if (!strcmp(tabela[i].id, id)) return tabela[i].seguir;
  return 0;
}
int simkl_e_a_seguir(const char *id) { (void)id; return 0; }
static int traktFalhouTeste;    // #151: o Trakt respondeu HTTP 500
int trakt_continuar(CatItem *s, int m) {
  int i;
  if (traktFalhouTeste) return 0;
  for (i = 0; i < NFALSO && i < m; i++) {
    const Falso *f = &tabela[i];
    memset(&s[i], 0, sizeof s[i]);
    snprintf(s[i].imdb, sizeof s[i].imdb, "%s", f->id);
    // Id composto e episodio de serie, "a seguir" ou pausado.
    snprintf(s[i].tipo, sizeof s[i].tipo, "%s", strchr(f->id, ':') ? "series" : "movie");
    if (strchr(f->id, ':')) sscanf(strchr(f->id, ':') + 1, "%d:%d", &s[i].temporada, &s[i].episodio);
    s[i].progresso = f->prog;
    s[i].retomadoMs = f->quando;
    // What trakt.c does in the stub, with the `released` from Cinemeta.
    if (f->seguir)
      cwo_marcar_estreia(f->id, semDataPrimeiro && i == 0 ? CWO_SEM_DATA
                                                         : agoraMs + f->estreiaDias * DIA);
  }
  return i;
}
static const char *concluidoIdTeste;
static long long concluidoMsTeste;
int trakt_cw_concluiu(const char *id, long long ms) {
  return concluidoIdTeste && !strcmp(id, concluidoIdTeste) && concluidoMsTeste > ms;
}
int   trakt_continuar_falhou(void)        { return traktFalhouTeste; }

// --- "UP NEXT" OF THE ACCOUNT (issue #199) -----------------------------------------
// With Trakt/Simkl offline, the seeds come from the account's watched items. Per
// seed: the suggested episode, whether the anchor episode was watched, the
// premiere (days from now) and whether Cinemeta confirms that it exists.
//   ttT:4:10  Ted Lasso, premieres in 6 days          (future)
//   ttM:1:4   MobLand, aired yesterday
//   tt7000001:1:9  series ALREADY PAUSED in the account   (stays out)
//   ttX:9:1   series that ended: Cinemeta does not have it (stays out)
static int traktAtivoTeste = 1, contaSementesTeste;
int trakt_ativo(void) { return traktAtivoTeste; }
int ajustes_cw_do_episodio_mais_alto(void) { return 1; }
typedef struct { const char *id; int t, e; long long visto, estreiaDias; int existe; } SemFalsa;
static const SemFalsa CONTA[] = {
  { "ttT",       4, 10, 900950,  6, 1 },
  { "ttM",       1,  4, 900940, -1, 1 },
  { "tt7000001", 1,  9, 900930, -2, 1 },
  { "ttX",       9,  1, 900920,  0, 0 },
};
#define NCONTA ((int)(sizeof CONTA / sizeof *CONTA))
// contaSementesTeste: 0 = watched items read and no seed; 1 = the four above;
// -1 = the account's watched items were NOT pulled (or are stale): contract of
// contalib_sementes_a_seguir. contaBaseMs adds to the instant of each anchor: 0
// leaves the "from 1970" ones of the old tests; those of the link (Trakt online)
// use a real instant, which is what the 60-day window measures.
static long long contaBaseMs;
static const char *contaAntigaId;     // semente cuja ancora foi ha 61 dias
static const char *vistoEmOutraTeste; // episodio "id:t:e" que outra fonte viu
int vistoep_estado(const char *imdb, int t, int e) {
  char k[48];
  snprintf(k, sizeof k, "%s:%d:%d", imdb, t, e);
  return vistoEmOutraTeste && !strcmp(k, vistoEmOutraTeste) ? 1 : -1;
}
int contalib_sementes_a_seguir(ContaSemente *s, int m, int a) {
  int i;
  (void)a;
  if (contaSementesTeste < 0) return -1;
  if (!contaSementesTeste) return 0;
  for (i = 0; i < NCONTA && i < m; i++) {
    snprintf(s[i].id, sizeof s[i].id, "%s", CONTA[i].id);
    s[i].temporada = CONTA[i].t;
    s[i].episodio = CONTA[i].e;
    s[i].vistoMs = contaBaseMs + CONTA[i].visto;
    if (contaAntigaId && !strcmp(contaAntigaId, CONTA[i].id))
      s[i].vistoMs -= 61LL * 24 * 3600 * 1000;
  }
  return i;
}
static int consultadas;
int trakt_enfeitar_lote(CatItem *s, int n) {
#ifdef CWLOCAL_ENFEITAR
  return cwlocal_enfeitar_lote(s, n);
#else
  int r, w = 0, k;
  for (r = 0; r < n; r++) {
    int fica = 1;
    if (cwo_conta_a_seguir(s[r].imdb)) {
      consultadas++;
      for (k = 0; k < NCONTA; k++) {
        char id[40];
        snprintf(id, sizeof id, "%s:%d:%d", CONTA[k].id, CONTA[k].t, CONTA[k].e);
        if (strcmp(id, s[r].imdb)) continue;
        fica = CONTA[k].existe;
        if (fica) cwo_marcar_estreia(id, agoraMs + CONTA[k].estreiaDias * DIA);
      }
    }
    if (fica) s[w++] = s[r];
  }
  return w;
#endif
}

static long long relogioProg(void) { return 1000000; }

static void conferir(const char *rotulo, const char *const *esperado, int n) {
  CatItem lote[CONT_MAX];
  int k, nc = montarContinuar(lote, CONT_MAX);
  if (nc != n) { fprintf(stderr, "%s: %d itens, esperado %d\n", rotulo, nc, n); exit(1); }
  for (k = 0; k < n; k++)
    if (strcmp(lote[k].imdb, esperado[k])) {
      fprintf(stderr, "%s: posicao %d = %s, esperado %s\n", rotulo, k, lote[k].imdb, esperado[k]);
      exit(1);
    }
}

int main(void) {
  prog_definir_relogio(relogioProg);
  agoraMs = (long long)time(NULL) * 1000LL;

  { static const char *const e[] = { "ttA:1:3", "tt1", "ttB:2:1", "ttC:1:8", "tt2" };
    modoTeste = CWO_PADRAO;
    conferir("padrao", e, 5);
    assert(!cwo_e_futuro("ttA:1:3") && !cwo_e_futuro("ttB:2:1"));
    puts("ok  padrao: pelo instante, nenhum futuro publicado"); }

  { static const char *const e[] = { "tt1", "tt2", "ttC:1:8", "ttA:1:3", "ttB:2:1" };
    modoTeste = CWO_STREAMING;
    conferir("streaming", e, 5);
    puts("ok  streaming: pausados primeiro, futuros no fim por recencia");
    modoTeste = CWO_SEPARAR;
    conferir("separar", e, 5);
    assert(cwo_e_futuro("ttA:1:3") && cwo_e_futuro("ttB:2:1"));
    assert(!cwo_e_futuro("ttC:1:8") && !cwo_e_futuro("tt1") && !cwo_e_futuro("tt2"));
    puts("ok  separar: mesma ordem, futuros publicados para a home"); }

  // Short row: the futures are the ones left out of the cut.
  { CatItem lote[CONT_MAX];
    int nc = montarContinuar(lote, 4);
    assert(nc == 4 && !strcmp(lote[3].imdb, "ttA:1:3"));
    assert(cwo_e_futuro("ttA:1:3") && !cwo_e_futuro("ttB:2:1"));
    puts("ok  fileira curta: o futuro fica com o lugar reservado, o outro sai"); }

  { static const char *const e[] = { "tt1", "tt2", "ttC:1:8" };
    naoExibidosTeste = 0;
    conferir("nao exibidos desligado", e, 3);
    assert(!cwo_e_futuro("ttA:1:3") && !cwo_e_futuro("ttB:2:1"));
    modoTeste = CWO_PADRAO;
    { static const char *const recent[] = { "tt1", "ttC:1:8", "tt2" };
      conferir("nao exibidos desligado (padrao)", recent, 3); }
    puts("ok  nao exibidos desligado: futuros saem em qualquer modo"); }

  // --- BROTHERS: full row, the future one is the most recent ---------------------
  { int k;
    tabela = BROTHERS;
    nTabela = (int)(sizeof BROTHERS / sizeof *BROTHERS);
    for (k = 0; k < 12; k++) {
      ProgRegistro r;
      memset(&r, 0, sizeof r);
      if (k == 0) {             // Brothers S1E4 in the account, OLDER than Trakt's S1E6
        snprintf(r.contentId, sizeof r.contentId, "tt6773088");
        r.temporada = 1; r.episodio = 4;
      } else snprintf(r.contentId, sizeof r.contentId, "tt70000%02d", k);
      r.posSeg = 1200; r.durSeg = 3000;       // 40%
      r.lastWatchedMs = 800000 - k * 100;
      assert(prog_aplicar_remoto(&r));
    }
    naoExibidosTeste = 1;

    // A most recent suggestion without proof does not eliminate paused S1E4.
    { CatItem lote[CONT_MAX];
      int nc;
      modoTeste = CWO_PADRAO;
      nc = montarContinuar(lote, CONT_MAX);
      assert(nc == 21 && !strcmp(lote[0].imdb, "tt6773088:1:4"));
      assert(!cwo_e_futuro("tt6773088:1:6"));
      puts("ok  brothers padrao: S1E4 pausado fica; com teto 40 cabem os 9 remotos"); }

    // Separar futuros tambem preserva os 12 pausados.
    { CatItem lote[CONT_MAX];
      int nc;
      modoTeste = CWO_SEPARAR;
      nc = montarContinuar(lote, CONT_MAX);
      assert(nc == 21);
      assert(!strcmp(lote[0].imdb, "tt6773088:1:4") && lote[0].progresso == 40);
      assert(!cwo_e_futuro("tt6773088:1:6"));
      assert(!cwo_e_futuro("tt32260680:1:2") && !cwo_e_futuro("tt31937954:1:3"));
      puts("ok  brothers separar: S1E4 preservado, S1E6 ainda fora (mesma obra)");
      modoTeste = CWO_STREAMING;
      nc = montarContinuar(lote, CONT_MAX);
      assert(nc == 21 && !strcmp(lote[0].imdb, "tt6773088:1:4"));
      puts("ok  brothers streaming: S1E4 preservado"); }

    // showUnairedNextUp desligado: o pausado de Brothers continua.
    { CatItem lote[CONT_MAX];
      int nc;
      naoExibidosTeste = 0;
      modoTeste = CWO_SEPARAR;
      nc = montarContinuar(lote, CONT_MAX);
      assert(nc == 21);
      assert(!strcmp(lote[0].imdb, "tt6773088:1:4"));
      assert(!cwo_e_futuro("tt6773088:1:6"));
      puts("ok  brothers nao exibidos desligado: S1E6 fora (mesma obra)"); }

    // A suggestion without a date does not win over progress without proof either.
    { CatItem lote[CONT_MAX];
      int nc;
      naoExibidosTeste = 1;
      modoTeste = CWO_SEPARAR;
      semDataPrimeiro = 1;
      nc = montarContinuar(lote, CONT_MAX);
      semDataPrimeiro = 0;
      assert(nc == 21 && !strcmp(lote[0].imdb, "tt6773088:1:4"));
      assert(!cwo_e_futuro("tt6773088:1:6"));
      puts("ok  brothers sem data: pausado preservado"); }
    naoExibidosTeste = 1; }

  // Same show: a suggestion only wins with a later confirmed completion.
  { CatItem pausa = {0}, proxima = {0};
    snprintf(pausa.imdb, sizeof pausa.imdb, "ttProof:1:3");
    pausa.temporada = 1; pausa.episodio = 3; pausa.progresso = 62; pausa.retomadoMs = 100;
    proxima = pausa; proxima.progresso = 0; proxima.retomadoMs = 300;
    snprintf(proxima.imdb, sizeof proxima.imdb, "ttProof:1:4"); proxima.episodio = 4;
    assert(!candidatoVence(&proxima, &pausa));
    concluidoIdTeste = pausa.imdb; concluidoMsTeste = 90;
    assert(!candidatoVence(&proxima, &pausa));
    concluidoMsTeste = 200; assert(candidatoVence(&proxima, &pausa));
    pausa.retomadoMs = 250; assert(!candidatoVence(&proxima, &pausa));
    concluidoIdTeste = NULL;
    puts("ok mesma obra: conclusao anterior/ausente nao vence; posterior vence");
  }

  // #151: TRAKT NO RESPONSE DOES NOT EMPTY THE ROW. With the source only on Trakt the
  // new list comes out empty; what was published stays. With Trakt back and truly
  // empty, the row empties (the guard is only for "don't know").
  { CatItem lote[CONT_MAX], velho[3];
    int nc, k;
    memset(velho, 0, sizeof velho);
    for (k = 0; k < 3; k++) {
      snprintf(velho[k].imdb, sizeof velho[k].imdb, "ttV%d", k);
      snprintf(velho[k].tipo, sizeof velho[k].tipo, "movie");
    }
    cat_trocar_continuar(velho, 3);
    fonteTeste = 2;
    traktFalhouTeste = 1;
    nc = montarContinuar(lote, CONT_MAX);
    assert(nc == 3 && !strcmp(lote[0].imdb, "ttV0") && !strcmp(lote[2].imdb, "ttV2"));
    puts("ok  trakt sem resposta: a fileira publicada fica (#151)");
    traktFalhouTeste = 0;
    nTabela = 0;
    nc = montarContinuar(lote, CONT_MAX);
    assert(nc == 0);
    puts("ok  trakt respondeu vazio: a fileira esvazia");
    fonteTeste = 0; }

  // PAUSED OLD FROM TRAKT x NEWEST EPISODE WATCHED HERE. ttP: Trakt still has S1E3
  // paused (40%), but this TV finished S1E5 afterwards: the item becomes the finished
  // S1E5 seed (the card moves on to the next one), and S1E3 does not come back.
  // ttQ: Trakt is AHEAD (S2E1) of the S1E9 watched here: it stays as it came.
  { static const Falso NOVO[] = {
      { "ttP:1:3", 0, 40, 700000, 0 },
      { "ttQ:2:1", 0, 30, 690000, 0 },
    };
    CatItem lote[CONT_MAX];
    ProgRegistro r;
    int nc;
    memset(&r, 0, sizeof r);
    snprintf(r.contentId, sizeof r.contentId, "ttP");
    r.temporada = 1; r.episodio = 5; r.posSeg = 3000; r.durSeg = 3000;
    r.lastWatchedMs = 950000;
    assert(prog_aplicar_remoto(&r));
    snprintf(r.contentId, sizeof r.contentId, "ttQ");
    r.temporada = 1; r.episodio = 9; r.lastWatchedMs = 940000;
    assert(prog_aplicar_remoto(&r));
    tabela = NOVO;
    nTabela = 2;
    fonteTeste = 2;
    modoTeste = CWO_PADRAO;
    nc = montarContinuar(lote, CONT_MAX);
    assert(nc == 2);
    assert(!strcmp(lote[1].imdb, "ttP:1:5") && lote[1].temporada == 1 &&
           lote[1].episodio == 5 && lote[1].progresso == 100);
    assert(!strcmp(lote[0].imdb, "ttQ:2:1") && lote[0].progresso == 30);
    puts("ok  trakt velho: S1E3 nao volta por cima do S1E5 visto aqui; o adiante fica");
    fonteTeste = 0; nTabela = 0; }

  // WATCHED PERCENTAGE: 92% counts as watched with the default (90) and as in
  // progress with 95.
  { CatItem lote[CONT_MAX];
    ProgRegistro r;
    int nc, k, achou;
    memset(&r, 0, sizeof r);
    snprintf(r.contentId, sizeof r.contentId, "ttR");
    r.temporada = 1; r.episodio = 1; r.posSeg = 2760; r.durSeg = 3000;  // 92%
    r.lastWatchedMs = 960000;
    assert(prog_aplicar_remoto(&r));
    fonteTeste = 1;
    nc = montarContinuar(lote, CONT_MAX);
    for (k = 0, achou = 0; k < nc; k++) if (!strncmp(lote[k].imdb, "ttR", 3)) achou = 1;
    assert(!achou);
    concluidoTeste = 95;
    nc = montarContinuar(lote, CONT_MAX);
    assert(nc > 0 && !strcmp(lote[0].imdb, "ttR:1:1") && lote[0].progresso == 92);
    puts("ok  percentual assistido: 92% sai com 90 e fica com 95");
    concluidoTeste = 90; fonteTeste = 0; }

  // #199: ONLY THE ACCOUNT, WITHOUT TRAKT OR SIMKL. The 12 paused items of the account
  // (Brothers S1E4 and tt7000001..11) stay on disk; the account's watched items seed
  // the "up next". With 12 paused, no suggestion may take their place.
  { CatItem lote[CONT_MAX];
    int nc, k;
    fonteTeste = 1;               // AJ_CWF_CONTA
    traktAtivoTeste = 0;
    contaSementesTeste = 1;
    modoTeste = CWO_PADRAO;
    naoExibidosTeste = 1;
    consultadas = 0;
    nc = montarContinuar(lote, CONT_MAX);
    assert(nc == 14);
    for (k = 0; k < 12; k++) assert(lote[k].progresso == 40);
    // The seed of an already-paused series does not even go to Cinemeta; the one that
    // ended does, and drops out.
    assert(consultadas == 3);
    for (k = 0; k < nc; k++)
      assert(strncmp(lote[k].imdb, "ttX", 3) && strcmp(lote[k].imdb, "tt7000001:1:9"));
    assert(cwo_conta_a_seguir("ttT:4:10") && cwo_conta_a_seguir("ttM:1:4"));
    assert(!cwo_e_futuro("ttT:4:10"));
    puts("ok  #199 conta: a seguir dos vistos entra, pausado e serie acabada ficam fora");

    // Ordenacao "Separar futuros": nenhuma reserva expulsa pausados.
    modoTeste = CWO_SEPARAR;
    nc = montarContinuar(lote, CONT_MAX);
    assert(nc == 14 && cwo_e_futuro("ttT:4:10"));
    for (k = 0; k < 12; k++) assert(lote[k].progresso == 40);
    puts("ok  #199 conta separar: 12 pausados preservados, sementes no fim");

    // "Mostrar nao exibidos" turned off: the future drops out, what already aired stays.
    naoExibidosTeste = 0;
    modoTeste = CWO_PADRAO;
    nc = montarContinuar(lote, CONT_MAX);
    assert(nc == 13 && lote[0].progresso == 40);
    for (k = 0; k < nc; k++) assert(strncmp(lote[k].imdb, "ttT", 3));
    puts("ok  #199 conta nao exibidos desligado: so o nao lancado sai");
    naoExibidosTeste = 1;

    // Source BOTH with Trakt online: the "up next" comes from it, the account does not seed.
    traktAtivoTeste = 1;
    fonteTeste = 0;
    consultadas = 0;
    nc = montarContinuar(lote, CONT_MAX);
    assert(consultadas == 0 && !cwo_conta_a_seguir("ttT:4:10"));
    for (k = 0; k < nc; k++) assert(strncmp(lote[k].imdb, "ttT", 3) && strncmp(lote[k].imdb, "ttM", 3));
    puts("ok  #199 AMBAS com Trakt no ar: os vistos da conta nao semeiam");

    // SOURCE = ACCOUNT with Trakt online: the account is the one that gives the "up next".
    fonteTeste = 1;
    contaBaseMs = agoraMs - 3600LL * 1000;
    consultadas = 0;
    nc = montarContinuar(lote, CONT_MAX);
    assert(cwo_conta_a_seguir("ttT:4:10") && cwo_conta_a_seguir("ttM:1:4"));
    puts("ok  conta + Trakt vinculado: a conta semeia o a seguir");

    // (a) vistos nao puxados / velhos: nenhuma semente.
    contaSementesTeste = -1;
    consultadas = 0;
    nc = montarContinuar(lote, CONT_MAX);
    assert(consultadas == 0 && !cwo_conta_a_seguir("ttT:4:10") && !cwo_conta_a_seguir("ttM:1:4"));
    contaSementesTeste = 1;
    puts("ok  conta sem vistos puxados: nao semeia");

    // (b) another source (Trakt/Simkl/local) already saw the episode: it does not come back.
    vistoEmOutraTeste = "ttM:1:4";
    nc = montarContinuar(lote, CONT_MAX);
    assert(!cwo_conta_a_seguir("ttM:1:4") && cwo_conta_a_seguir("ttT:4:10"));
    for (k = 0; k < nc; k++) assert(strcmp(lote[k].imdb, "ttM:1:4"));
    vistoEmOutraTeste = NULL;
    puts("ok  conta + Trakt: episodio visto em outra fonte nao volta");

    // (c) series stopped for 61 days: does not come back when there is another source...
    contaAntigaId = "ttM";
    nc = montarContinuar(lote, CONT_MAX);
    assert(!cwo_conta_a_seguir("ttM:1:4") && cwo_conta_a_seguir("ttT:4:10"));
    // ...but alone (no Trakt/Simkl) the account keeps the behavior of #199.
    traktAtivoTeste = 0;
    nc = montarContinuar(lote, CONT_MAX);
    assert(cwo_conta_a_seguir("ttM:1:4"));
    contaAntigaId = NULL;
    traktAtivoTeste = 1;
    puts("ok  conta + Trakt: serie parada ha 61 dias nao ressuscita");
    // With free places, account seeds enter after the paused ones.
    prog_remover("tt7000010"); prog_remover("tt7000011");
    nc = montarContinuar(lote, CONT_MAX);
    assert(nc == 12 && !strcmp(lote[10].imdb, "ttT:4:10") &&
           !strcmp(lote[11].imdb, "ttM:1:4"));
    for (k = 0; k < 10; k++) assert(lote[k].progresso == 40);
    puts("ok conta: sugestoes preenchem somente os dois lugares livres");
    contaBaseMs = 0;
    contaSementesTeste = 0;
    fonteTeste = 0; }

  // #205: teto nativo 40 — lista de 30 itens de progresso entrega 30 cards.
  { static Falso CHEIA[30];
    CatItem lote[CONT_MAX];
    int k, nc;
    for (k = 0; k < 30; k++) {
      snprintf(CHEIA[k].id, sizeof CHEIA[k].id, "tt90%02d", k);
      CHEIA[k].seguir = 0; CHEIA[k].prog = 40;
      CHEIA[k].quando = 900000 - k * 100; CHEIA[k].estreiaDias = 0;
    }
    tabela = CHEIA; nTabela = 30;
    fonteTeste = 2; modoTeste = CWO_PADRAO;
    nc = montarContinuar(lote, CONT_MAX);
    assert(nc == 30);
    assert(!strcmp(lote[0].imdb, "tt9000") && !strcmp(lote[29].imdb, "tt9029"));
    puts("ok  teto 40: 30 itens de progresso entregam 30 cards (#205)");
    nTabela = 0; tabela = FALSO; fonteTeste = 0; }
  puts("cwordem_desc: tudo ok");
  return 0;
}
