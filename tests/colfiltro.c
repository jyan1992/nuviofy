// #369 item 1: "Hide unreleased" applies to the Home rows and to the collection grid / See all.
// Fake network: one page with a 2099 title and a 2020 one, another with only future titles.
#include <assert.h>
#include <unistd.h>
int ajustes_social(void) { return 1; }
int ajustes_hist_conta(void) { return 1; }
int ajustes_busca_cinemeta(void) { return 1; }
int ajustes_busca_nuvio(void) { return 0; }   // #311: Primeiro (padrao)
static int ocultar;
int ajustes_ocultar_nao_lancados(void) { return ocultar; }
static int ocultarVistos;
int ajustes_ocultar_filmes_vistos(void) { return ocultarVistos; }
unsigned cat_revisao_itens(void) { return 0; }               // #366: a projecao le a revisao
#define NV_DUBLE_SESSAO
#include "../src/descoberta.c"
// descoberta.c now translates the labels it builds ("Movie", "Series", the written-out
// date) and this test does not link idioma.c: linking it would pull in
// ajustes_idioma_ingles and, behind it, ajustes.c and the rest of the app, the opposite
// of what a paginated-reader test should carry. Returning the entry is what i18n does with
// the language in Portuguese, which is the default, so the labels the assertions compare are
// exactly the production ones. Same stub as tests/colfileiras.c.
// 0 = Portuguese, the default: the language in which this file's assertions wrote the expected labels.
int ajustes_idioma_ingles(void) { return 0; }
int ajustes_idioma(void) { return 0; }
// Integracao TMDB ligada por padrao — ver a nota igual em tests/colfileiras.c.
int ajustes_tmdb_ligado(void) { return 1; }
const char *ajustes_tmdb_idioma(void) { return "pt-BR"; }
const char *i18n(const char *s) { return s; }
const char *idioma_mes_data(int mes, const char *nomePt) { (void)mes; return nomePt; }
// The non-add-on source branch (issue #44) and the CW row rebuild (#38): they are not
// what this test measures, but fioVerTudo/fioContinuar reference the symbols.
const char *nuvem_trakt_cliente(void) { return ""; }
char *rede_baixar_com(const char *u, int t, const char *const *c) {
  (void)c; return rede_baixar(u, t); }
int trakt_enfeitar_lote(CatItem *s, int n) { (void)s; (void)n; return 0; }
int trakt_enfeitar_lote_sessao(CatItem *s, int n, uint64_t session) {
  (void)session; return trakt_enfeitar_lote(s, n);
}
// Item origin (CatItem.origem): with no add-ons in this test, the origin stays empty.
int addons_n(void) { return 0; }
int addons_base_desligada(const char *b) { (void)b; return 0; }   // 203-desligados
const char *addons_base(int i) { (void)i; return ""; }
const char *addons_id_manifesto(int i) { (void)i; return ""; }
void cat_trocar_continuar(const CatItem *l, int q) { (void)l; (void)q; }
static int vistoId;
int cat_visto(const CatItem *c) { return c && vistoId && !strcmp(c->imdb, "tt2"); }
int cat_copiar_por_id(const char *id, const char *tipo, CatItem *s) { (void)id; (void)tipo; (void)s; return 0; }
static ColFolder pasta;
static ColSource fontePasta;
int col_n(void) { return 1; }
const ColFolder *col_folder(int i) { return i == 0 ? &pasta : NULL; }
const char *addons_base_por_id(const char *id) { (void)id; return ""; }
#define LST_SO_ITENS
#include "../src/listas.c"

char *rede_baixar_st(const char *url, int timeout, const char *const *headers, int *status) {
  (void)headers;
  char *body = rede_baixar(url, timeout);
  *status = body ? 200 : 0;
  return body;
}
char *rede_baixar(const char *url,int timeout) {
  (void)timeout;
  if(strstr(url,"skip=3"))return strdup("{\"metas\":[{\"id\":\"tt4\",\"name\":\"Quarto\",\"poster\":\"p.jpg\",\"releaseInfo\":\"2019\"}]}");
  if(strstr(url,"skip=2"))return strdup("{\"metas\":[{\"id\":\"tt3\",\"name\":\"Terceiro\",\"poster\":\"p.jpg\",\"releaseInfo\":\"2098\"}]}");
  return strdup("{\"metas\":[{\"id\":\"tt1\",\"name\":\"Futuro\",\"poster\":\"p.jpg\",\"releaseInfo\":\"2099\"},{\"id\":\"tt2\",\"name\":\"Lancado\",\"poster\":\"p.jpg\",\"releaseInfo\":\"2020\"}]}");
}
static void waitDone(void) {for(int i=0;i<2000&&desc_vertudo_carregando();i++)usleep(1000);assert(!desc_vertudo_carregando());}
static int tem(const char *id){CatItem it;for(int i=0;i<desc_vertudo_n();i++)if(desc_vertudo_item(i,&it)&&!strcmp(it.imdb,id))return 1;return 0;}
int main(void) {
  CatItem lin[8];int resp=0;
  /* Home: lerCatalogo */
  ocultar=0;{int r=lerCatalogo("https://a.invalid","movie","rank",lin,8,8,&resp);assert(r==2);}
  ocultar=1;assert(lerCatalogo("https://a.invalid","movie","rank",lin,8,8,&resp)==1&&!strcmp(lin[0].imdb,"tt2"));
  /* Collection / See all: off shows everything (3 pages) */
  ocultar=0;
  desc_vertudo_abrir("https://off.invalid","movie","rank");waitDone();
  desc_vertudo_mais();waitDone();desc_vertudo_mais();waitDone();
  assert(desc_vertudo_n()==4&&tem("tt1")&&tem("tt3"));
  /* on: the 2099 and 2098 ones disappear; the future-only page does NOT end the pagination */
  ocultar=1;
  desc_vertudo_abrir("https://on.invalid","movie","rank");waitDone();
  assert(desc_vertudo_n()==1&&tem("tt2")&&!tem("tt1")&&!desc_vertudo_fim());
  desc_vertudo_mais();waitDone();
  assert(desc_vertudo_n()==1&&!desc_vertudo_fim());   /* pagina 2: so futuro */
  desc_vertudo_mais();waitDone();
  assert(desc_vertudo_n()==2&&tem("tt4")&&!tem("tt3"));
  /* Library: the same buffer, but the list shows the watched movie. */
  ocultarVistos = 1; vistoId = 1;
  memset(&pasta, 0, sizeof pasta); memset(&fontePasta, 0, sizeof fontePasta);
  snprintf(pasta.id, sizeof pasta.id, "pasta"); pasta.nSources = 1; pasta.sources = &fontePasta;
  snprintf(fontePasta.base, sizeof fontePasta.base, "https://bib.invalid");
  snprintf(fontePasta.type, sizeof fontePasta.type, "movie");
  snprintf(fontePasta.catId, sizeof fontePasta.catId, "rank");
  { LstLista l; CatItem it; memset(&l, 0, sizeof l); l.fonte = LST_NUVIO;
    snprintf(l.colId, sizeof l.colId, "pasta");
    lst_abrir(&l, NULL); waitDone();
    assert(lst_itens_n() == desc_vertudo_n_bruto() && lst_itens_n() == 2);
    { int i, achou = 0;
      for (i = 0; i < lst_itens_n(); i++)
        if (lst_item(i, &it) && !strcmp(it.imdb, "tt2")) achou = 1;
      assert(achou && !tem("tt2")); } }
  puts("colfiltro: PASS (home e ver tudo escondem o de 2099; pagina so de futuros nao encerra)");
  return 0;
}
