#include "imdbnota.h"
#include "polegar.h"   // Casa (2026-12-18): the hero thumb is the average of the ratings
// Home native, compatible with the modern interface of Nuvio 1.0.1 legacy:
// hero at the top, rail fixed on the left and horizontal rows of posters. The
// native infrastructure handles async cache, focus and transitions.
#include "home.h"
#include "memlog.h"
#include "perfis.h"
#include "botoes.h"
#include "cwretido.h"
#include "focoprof.h"
#include "posterprov.h"
#include "corviva.h"
// NV_LEVE (tools/tizen.sh --leve): diagnostic build without the animation of the
// focused poster, one of the suspects of the freeze of #72.
#ifdef NV_LEVE
#  define NV_SEM_GIF 1
#else
#  define NV_SEM_GIF 0
#endif
#include "trakt.h"
#include "simkl.h"
#include "floppy.h"   // Casa (2026-12-12): floppy_e_a_seguir
#include "idioma.h"
#include "idiomacod.h"
#include "catordem.h"
#include "homeestado.h"
#include "homevazio.h"
#include "cachearte.h"
#include "fileiras.h"
#include "curadoria.h"
#include "continuar.h"
#include "proximo.h"
#include "vertudo.h"
#include "ctxmenu.h"
#include "marco.h"
#include "titulotempo.h"
static TituloTempo heroTempo;
static void heroTempoInicio(int indice) {
  const CatItem *c = cat_item(indice);
  if (c && strcmp(heroTempo.id, c->imdb)) titulo_tempo_inicio(&heroTempo, "hero", c);
}
#define NV_TXT_TELA   // NV_TELA_W/H = virtual screen of the text scale (escala.h)
#include "escala.h"
#include "gfx.h"
#include "text.h"
#include "sinopse.h"
#include "tex_cache.h"
#include "focus.h"
#include "anim.h"
#include "pressdip.h"
#include "revela.h"
#include "layout.h"
#include "telefoneui.h"
#include "ajustes.h"
#include "menu.h"   // Casa (07/12/2026): menu_destino() for the Movies/Series tabs
#include "cwordem.h"
#include "catalogo.h"
#include "artehero.h"
#include "logotitulo.h"
#include "colecoes.h"
#include "colfileiras.h"
#include "addons.h"   /* addons_nome_por_id: o addon de um grupo de colecoes */
#include "gif.h"
#include "gifcolecao.h"
#include "badges.h"
#include "selospacote.h"
#include "svdesenho.h"
#include "amigostitulo.h"
#include "extras.h"
#include "diretor.h"
#include "descoberta.h"
#include "dados.h"
#include "tendencia.h"
#include <strings.h>
// The veils at the base of each card shape (gfx_veu_base): the fraction of the
// height that the gradient covers and the alpha at the base. Named because the
// row loop places them INSIDE the art (veusDoCard) and whoever draws the caption
// has to ask for the same.
#define NV_EDITORIAL_VEU_F 0.62f
#define NV_EDITORIAL_VEU_A 0.90f
// Casa (2026-12-15): the BIG editorial cards (wide highlight, 4:3 in its three sizes) carry a logo
// of up to 28% of the card, or the name in two lines, above the meta line: with the 0.62 band its
// top half stood where the squared ramp is already fading, over raw art (owner, "in the rows of
// big cards the title cannot be read"). Their band is taller; the small ones keep 0.62.
#define NV_EDITORIAL_GRANDE_VEU_F 0.85f
#define NV_ABERTA_VEU_F    0.55f
#define NV_ABERTA_VEU_A    0.72f
// Declared by hand instead of including detail.h: that header includes THIS one
// (because of HomeItem), and the cycle only doesn't blow up because of the
// guards. A one-line function is not worth tying the two files together.
float detail_progresso(void);
int detail_aberto(void);
int player_aberto(void);
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <time.h>
#include "trailer.h"
#include "trailercinema.h"
#if defined(NV_TPK) && !defined(__EMSCRIPTEN__)
#include "video.h"   /* cartaoVideoRect: frame size for the LetterBox on the card */
#endif
int video_registro_negado(void); /* video.h: motivo do trailer bloqueado */
#include "trailerimdb.h"
#include "trailerytb.h"   // Casa: YouTube dentro do app
#include "trailerapple.h"
#include "trailerfonte.h"
#include "ponteiro.h"
#include "amigosfil.h"
#include "ilha.h"       // Casa (2026-12-12): the mini PiP takes the focus from the hero buttons
#include "socialvis.h"
#include "anos.h"
#include "cartazcor.h"
#include "detail.h"   /* partirMeta: o `meta` do catalogo e "ANO  ·  DURACAO" */

#define MAX_ARTE   64
// It was 32 for the 16 rows (CAT_FIL_MAX) of the web in this runtime, plus what
// home adds on its own (collection groups, social, resume). With CAT_FIL_MAX at
// 40 (the web's HOME_MAX_ROWS_DEFAULT) the double would be 80, but the additions
// don't grow along: 64 is enough for 40 + collections + social + resume. Cost:
// the per-row tables here add up to ~200 KB static (Fileira weighs 1.3 KB);
// none of this lives on the stack.
// ANDROID: CAT_FIL_MAX is 224 there (unlimited rows, 2.0.4); the margin of 24 is
// the same idea. ~250 x 1.3 KB x 3 Fileira vectors = ~1 MB of BSS.
#ifdef NV_ANDROID
#define MAX_FIL    (CAT_FIL_MAX + 24)
#else
#define MAX_FIL    64
#endif
_Static_assert(MAX_FIL >= CAT_FIL_MAX + 16, "a home precisa de folga sobre o teto do catalogo");
// 41: 40 posters (native ceiling of "Continuar assistindo", CONT_MAX) plus the column
// of the "See all" card, which takes the position after the last art. With less
// than that, animFoco[r][n] wrote outside the vector: the card never lit up when
// it received focus and the neighbour's memory was silently corrupted.
// Casa (2026-12-17): 201. A row of collection FOLDERS has no "See all" screen, so the cap was the end of
// the row: a Reddit user's group of 139 movie sets showed only 41. Catalog rows are still limited by
// DESC_ITENS_POR_FILEIRA, so only folder rows grow. Cost: ~3 MB more of zeroed BSS on Android (pages are
// only touched for the rows that exist) and a 4 MB memcpy per catalog republish.
#define MAX_CARDS 201
// Same value as CONT_MAX (CWO_FILEIRA_MAX, issue #205).
#define CW_TETO CWO_FILEIRA_MAX
_Static_assert(DESC_ITENS_POR_FILEIRA <= MAX_CARDS - 1, "itens por fileira + Ver tudo cabem em MAX_CARDS");
// The editorial strip needs a third alternative so it doesn't end visually after
// just two cards. When the catalog that became the highlight delivers fewer than
// that, we complete it with titles already published in the next catalog,
// without inventing any item, art or metadata.
#define DESTAQUE_OPCOES 3

typedef struct {
  char titulo[96];
  TipoFileira tipo;
  int n;
  // First item of THIS row in the catalog. Before, the drawing did `r * 8 + c`,
  // that is, each row was a fixed window of 8 in the flat vector, which only worked
  // because there were four rows and they were fixed. With the rows coming from the
  // add-on catalogs, each one has its own size.
  int ini;
  // The "See all" card occupies column `n` (the one after the last art). Kept per
  // row because only the ones that came from an add-on catalog have it.
  int verTudo;
  char base[NV_ADDON_URL_MAX], catId[96];   // a de CatFileira (addonurl.h)
  // "movie" | "series" of the CATALOG. The `tipo` above is the card's shape
  // (portrait/landscape), which is something else: one cannot be deduced from the
  // other.
  char catTipo[8];
  // Key of this row's catalog. It exists so that focus survives a republish:
  // discovery now publishes to each row that arrives from the network, and finding
  // it again by INDEX doesn't work, because a new row can come in the middle (the
  // order comes from art/fileiras.txt).
  char chave[192];
  int folders[MAX_CARDS];
  int stackN;
  // Normally the items of a row are contiguous in `cat[]` and `ini` is enough. The
  // highlight strip can get an alternative from another catalog when the original
  // source has only two items; in that case we keep the real indices, preserving
  // the title's identity, art and navigation.
  int itens[MAX_CARDS];
  int usaItens;
  // Casa (2026-12-17): for a row of collection folders, the kinds inside them (bit 1 movies, bit 2 series),
  // so the Movies and Series tabs can place it. 0 = not computed.
  int tiposPastas;
  // SIZE factor of this row, chosen in Settings (fileiras.c). It stays in Fileira
  // and not in a lookup by key inside the drawing: larguraDe/alturaDe are called
  // several times per row per FRAME, and each key lookup costs a mutex and a scan
  // of 64 strings. 0 = never filled, read as 1.0. That is the case of the reserve
  // table below and of the rows built with `Fileira v={0}`.
  float escala;
  // The factor that the SHAPE brought into `escala` (fil_tipo_fator): 1 for
  // everything, 1.25/1.5 for the larger 4:3 Highlights. Kept apart because only it
  // has a cap per layout (limita43); the usual Size does not change its measure.
  float fator;
  // CARD SHAPE in a collection row (COL_FORMA_*, colecoes.h): the one of the group
  // in the account (tileShape), or the one the person chose over it. Only valid
  // with tipo == FILEIRA_CATALOGOS; tipo keeps meaning "this is a group of
  // shortcuts" for the rest of home.
  int forma;
  // The AUTOMATIC SHAPE, stored before the person's choice takes effect
  // (sincronizarFileiras). Stored so the style menu can show the shape that
  // "Automatic" would give, even when another one is chosen.
  TipoFileira tipoAuto;
  int formaAuto;
  // The CHOSEN STYLE of a collection row, already translated (tipoDaEscolha): the
  // folder is drawn on the card OF THE STYLE, with the same measure as the catalog,
  // only with the collection's cover. FILEIRA_CATALOGOS is Automatic: the shape the
  // account gave the folder (`forma`) applies.
  TipoFileira estiloCol;
} Fileira;

static int fileiraItemIndice(const Fileira *f, int coluna) {
  if (!f || coluna < 0 || coluna >= (f->stackN ? f->stackN : f->n)) return -1;
  // The FRIENDS ROW (amigosfil.h): the columns are FACES, not catalog items. Its
  // item is the focused card (or the newest title of the face), which is what the
  // highlight and the position memory need.
  if (f->tipo == FILEIRA_SOCIAL) return amigosfil_indice_cat(coluna);
  return f->usaItens ? f->itens[coluna] : f->ini + coluna;
}

// #366: somente a descoberta muda. O catalogo, as listas e o historico
// continuam inteiros; os indices visiveis conservam a ordem do provedor.
static int filmeVistoOculto(const CatItem *item) {
  return ajustes_ocultar_filmes_vistos() && item &&
         !strcmp(item->tipo, "movie") && cat_visto(item);
}
// #507: the Library row. The saved titles of the Library's source, in catalog
// order, one card per title; drawn like any other poster row.
static void montarBiblioteca(Fileira *f) {
  int teto = ajustes_itens_fileira(), fonte = ajustes_fonte_biblioteca();
  if (teto > DESC_ITENS_POR_FILEIRA) teto = DESC_ITENS_POR_FILEIRA;
  memset(f, 0, sizeof *f);
  for (int i = 0; i < cat_n() && f->n < teto; i++) {
    const CatItem *it = cat_item(i);
    int c = 0;
    if (!it || !it->naLista || !(it->listaFontes & (1u << fonte))) continue;
    // Casa (2026-12-18): cat_item() can return NULL for an instant while the catalog block is swapped (the
    // SIGSEGV in reacao_nota from detail.c); an entry that cannot be read counts as different, never as a crash.
    while (c < f->n) {
      const CatItem *o = cat_item(f->itens[c]);
      if (o && !strcmp(o->imdb, it->imdb)) break;
      c++;
    }
    if (c == f->n) f->itens[f->n++] = i;
  }
  f->usaItens = 1;
  f->tipo = FILEIRA_NORMAL;
  // "See all" at the end (#672): items beyond the row's ceiling would not appear.
  // The card does not call vertudo_abrir (which asks for an add-on catalog); it
  // opens the whole Library. See the noVerTudo branch in KEYUP.
  f->verTudo = f->n > 0;
  f->catTipo[0] = 'x';   // an empty catTipo would match a channel type
  snprintf(f->titulo, sizeof f->titulo, "%s", i18n("Biblioteca"));
  snprintf(f->chave, sizeof f->chave, "library");
}
static void filtrarFilmesVistos(Fileira *f, const CatFileira *cf) {
  if (!f || !cf || !ajustes_ocultar_filmes_vistos() ||
      !cf->base[0] || !cf->catId[0]) return;
  int teto = f->n, visiveis = 0;
  for (int c = 0; c < cf->n && visiveis < teto && visiveis < MAX_CARDS; c++) {
    int indice = cf->ini + c;
    const CatItem *item = cat_item(indice);
    if (item && !filmeVistoOculto(item)) f->itens[visiveis++] = indice;
  }
  f->usaItens = 1;
  f->n = visiveis;
  if (!visiveis) f->verTudo = 0;
}

static int fileiraRanking(const Fileira *f, int coluna) {
  int idx = fileiraItemIndice(f, coluna);
  const CatItem *it = idx >= 0 ? cat_item(idx) : NULL;
  return it && it->ranking > 0 ? it->ranking : idx - f->ini + 1;
}

static char bd[MAX_ARTE][512];    int nBd = 0;    // backdrops 16:9
static char pst[MAX_ARTE][512];   int nPst = 0;   // posters 2:3

// RESERVE, and only that: it is what home shows while the network has not
// answered, or when it answered none. The real rows come from cat_fileira(),
// built in descoberta.c from the catalogs the add-ons declare.
// WITHOUT "Continuar assistindo" HERE, and the absence is the fix.
//
// This table is the reserve shown while the network has not answered, and it
// points to the first positions of the PACKAGE catalog. Calling those positions
// "Continuar assistindo" told the user those were HIS OWN TITLES, half of the time,
// when they are the forty demo titles of whoever packaged it. On the first start,
// before the account answered, home opened with a stranger's "continue watching".
// That is issue #19.
//
// The other three stay: "Popular" and "Trending" are a showcase and do not claim
// to belong to anyone. The continue row is only born from real progress
// (progresso.c, the account or Trakt), in montarContinuar (descoberta.c).
static Fileira fileiras[MAX_FIL] = {
  { "Popular - Filme",      FILEIRA_NORMAL,   8, 0  },
  { "Popular - S\xc3\xa9rie", FILEIRA_NORMAL, 8, 8  },
  { "Em alta",              FILEIRA_NORMAL,   8, 16 },
};
static int nFileiras = 3;
static int retomarIndice = -1;
static char retomarId[64];
static unsigned retomarRev, retomarAplicada;
static int pedidoSocial;
static int pedidoPessoaSocial;
static CatItem pessoaSocial;
int home_pediu_pessoa_social(CatItem *saida) {
  if (!pedidoPessoaSocial) return 0;
  pedidoPessoaSocial=0; if(saida)*saida=pessoaSocial; return 1;
}
int home_pediu_social(void) { int v=pedidoSocial;pedidoSocial=0;return v; }

// Guide request retained for the navigation API. Addon catalog cards use
// the normal detail and See all paths; Guide remains its own screen.
static int pedidoGuia;
static char guiaId[80];
static int fileiraEhCanal(const Fileira *f) {
  static const char *tipos[] = { "channel", "tv", "channels", "live", "iptv" };
  int i;
  if (!f) return 0;
  for (i = 0; i < (int)(sizeof tipos / sizeof tipos[0]); i++)
    if (!strcmp(f->catTipo, tipos[i])) return 1;
  return 0;
}
int home_pediu_guia(char *id, int tam) {
  if (!pedidoGuia) return 0;
  pedidoGuia = 0;
  if (id && tam > 0) { snprintf(id, (size_t)tam, "%s", guiaId); guiaId[0] = 0; }
  return 1;
}
// "See all" of the Library row (#672): asks for the whole screen.
static int pedidoBiblioteca;
int home_pediu_biblioteca(void) { int v = pedidoBiblioteca; pedidoBiblioteca = 0; return v; }

// Classifies only the public names of the catalog. Never inspects the URL (which
// can contain tokens) nor invents awards or availability.
static int contemNome(const char *nome, const char *termo) {
  size_t n = strlen(termo);
  for (; nome && *nome; nome++) {
    size_t i;
    for (i = 0; i < n && nome[i] &&
         tolower((unsigned char)nome[i]) == (unsigned char)termo[i]; i++) {}
    if (i == n) return 1;
  }
  return 0;
}
static TipoFileira perfilCatalogo(const char *nome) {
  static const char *premios[] = {"oscar", "academy", "award", "premia", "cannes", "golden globe"};
  static const char *servicos[] = {"netflix", "disney", "prime video", "amazon", "apple tv", "hbo", "max -", "paramount", "globoplay", "mubi", "crunchyroll"};
  // Top 100 / Top 10 become the stack with ranking. Detected by the title that the
  // catalog brought (e.g. "Top 100 · Movies"), not by the id: the id belongs to the
  // add-on and can be anything.
  if (contemNome(nome, "top 100") || contemNome(nome, "top100") ||
      contemNome(nome, "top 10") || contemNome(nome, "top10"))
    // Casa (05/12/2026): no grey "ranking" stack: Top 10 rows are regular
    // posters with the rank number beside them.
    return FILEIRA_TOP10_NUM;
  // SAGA / FILMOGRAPHY / CHRONOLOGY: the order is the subject, and the timeline
  // says so without any word (06/10).
  { static const char *cronologia[] = {"saga", "franquia", "franchise", "filmograf",
                                       "timeline", "cronolog", "linha do tempo"};
    for (size_t i = 0; i < sizeof cronologia / sizeof cronologia[0]; i++)
      if (contemNome(nome, cronologia[i])) return FILEIRA_LINHA_TEMPO; }
  for (size_t i = 0; i < sizeof premios / sizeof premios[0]; i++)
    if (contemNome(nome, premios[i])) return FILEIRA_COLECAO;
  for (size_t i = 0; i < sizeof servicos / sizeof servicos[0]; i++)
    if (contemNome(nome, servicos[i])) return FILEIRA_SERVICO;
  return FILEIRA_NORMAL;
}
static int editorial(TipoFileira t) {
  return t == FILEIRA_DESTAQUE || t == FILEIRA_DESTAQUE_QUADRADO
      || t == FILEIRA_COLECAO || t == FILEIRA_SERVICO
      || t == FILEIRA_SOCIAL;
}
// Casa (2026-12-15): the base veil of an editorial card. ONE function for the two places that ask
// for it (veusDoCard, inside the art, and desenhaEditorialCard): gfx_veu_base skips the veil the
// art already carried only when fraction and alpha match exactly.
static int editorialGrande(TipoFileira t) {
  return t == FILEIRA_DESTAQUE || t == FILEIRA_DESTAQUE_QUADRADO;
}
static float veuEditorialF(TipoFileira t) {
  return editorialGrande(t) ? NV_EDITORIAL_GRANDE_VEU_F : NV_EDITORIAL_VEU_F;
}


static Foco foco;
static HomeItem itemFoco;      // preenchido durante o desenho, lido pela transicao
static int  temItemFoco = 0;
// The focused card of ANY row (stack and folder included, which have no itemFoco):
// where the row's context menu (ctxmenu.c) appears, beside it.
static GfxRect ancoraFoco; static int temAncoraFoco = 0;
static uint64_t itemFocoSessao;
static unsigned itemFocoCatalogo;
static void publicarItemFoco(void) {
  // Casa (2026-12-14): the art URL often comes from artehero's 16-slot string ring, and the cards painted
  // after the focused one in the same frame reuse the slot. The poster menu copied it after the frame, so
  // its card closed over the art of another title (a film from a row further down). Keep our own copy.
  static char arteFoco[NV_TEX_URL_MAX];
  if (itemFoco.arte && itemFoco.arte != arteFoco) {
    snprintf(arteFoco, sizeof arteFoco, "%s", itemFoco.arte);
    itemFoco.arte = arteFoco;
  }
  itemFocoSessao = perfis_sessao_geracao();
  itemFocoCatalogo = cat_revisao();
  temItemFoco = 1;
}
static float animFoco[MAX_FIL][MAX_CARDS];
// Casa (2026-12-13): the zoom of the Continue watching card under the focus (0..1) and its velocity.
// Its own spring, softer than the ring's: the ring answers the key at once, the card swells after it.
static float cwZoom[MAX_FIL][MAX_CARDS], cwZoomV[MAX_FIL][MAX_CARDS];
// The ROW TITLE lights up (white) when the row is the focused one, and goes back
// to the secondary grey when it is not (owner, 14/10: "when the row is not
// focused, leave the row title in grey"). It is the same spring as the card focus.
static float animFocoFil[MAX_FIL];
// CARD MICRO-ANIMATIONS (revela.h). One record per place in the grid for the art
// arriving; one for the focus light, because there is only one focused card at a
// time; and the instant each row started to enter (0 = already entered).
static RevelaArte  revArte[MAX_FIL][MAX_CARDS];
static RevelaVarre revVarre = { -1, 0, 0 };
static Uint32      filEntraEm[MAX_FIL];
static int         filNAntes[MAX_FIL];
// Last frame in which the rows were drawn. A long absence (home hidden behind the
// player, from Settings, from the profile selection) makes the visible rows enter
// again, in cascade, when you come back.
static Uint32      fileirasVistasEm;
// First time a row card was PAINTED (see the marker in home_desenhar): -1 until it
// happens. It is not the same as fileirasVistasEm: that one is the last frame,
// this one is the FIRST, and only once per session, for the publish -> paint pair
// at startup.
static int          tPrimeiraFileiraPintada = -1;
static float scrollX[MAX_FIL];
static float scrollY = 0.0f;
// Casa (07/12/2026): how far the Nuviofy rows have risen (0..NV_NUV_SHELF_SOBE). Same spring as
// scrollY with the same target step, so both move together; it drives the clip, the fade of the
// rows above and the fade of the hero copy.
static float nuvSubida = 0.0f, nuvSubidaVel = 0.0f;
#ifdef NV_TOUCH_UI
static int toqueLivreY, toqueLivreX[MAX_FIL], toqueFileira = -1;
static int toqueHeroYPreso;
static float toqueHeroPaginaW, toqueHeroPaginaH;
static float toqueHeroPaginaMin, toqueHeroPaginaMax;
static void toqueHomeLimpar(void) {
  toqueLivreY = 0; toqueFileira = -1;
  toqueHeroYPreso = 0;
  memset(toqueLivreX, 0, sizeof toqueLivreX);
}
#endif
// Folders of the "Streaming" row that the Dynamic layout took to the bar.
static int streamBarra[MAX_CARDS], nStreamBarra;
// Speeds of the second-order springs of the slide. They sit next to the position
// because anim_mola2() needs both. See anim.h.
static float velX[MAX_FIL];
// Rows that the limit cut in the last assembly, collections included. See the
// comment on the cut, in remontar().
static int   cortadasPeloLimite;
static char  motivoCorte[128];
static float velY = 0.0f;
// END-OF-ROW RETURN (anim.h: AnimBorda). An x offset per row and a y one for the
// page, added only in the DRAWING: they don't touch scrollX, scrollY or the
// focus, and at rest they are zero.
#define NV_BORDA_AMP 20.0f
static AnimBorda bordaFil[MAX_FIL];
static AnimBorda bordaPag;
static float bordaX(int r) { return (r >= 0 && r < MAX_FIL) ? bordaFil[r].x : 0.0f; }
static int sair = 0, pedidoAbrir = 0, pedidoTocar = 0, pedidoMenu = 0;
// Casa (07/12/2026): Nuviofy hero buttons (mockup D). With a title in progress there are two,
// "Resume SxEy" (0) and "Details" (1); otherwise only "Details". heroBotao is the lit one.
static int heroBotao = 0;
static int heroTemRetomada(const CatItem *ci) {
  return ajustes_home_nuviofy() && ci && (ci->progresso > 0 || ci->restanteMin > 0) &&
         (strcmp(ci->tipo, "series") || ci->episodio > 0);
}
// Casa (2026-12-14): the compact hero styles of the Nuviofy home ("Estilo do destaque"):
// floating carousel (default), horizon and lineup; "Tela cheia" is the hero as it was.
// -1 outside the Nuviofy home, so every other layout keeps its exact path.
// Casa (2026-12-18): Opera is always the carousel card, with its own measures (layout.h, NV_OPERA_*). The NV_NUV2_CARD_*
// names are kept, so every place that draws the card follows without a second copy of the code.
static int nuvEstilo(void) { return ajustes_home_opera() ? AJ_HERO_ESTILO_CARROSSEL : ajustes_home_nuviofy() ? ajustes_hero_estilo() : -1; }
#undef NV_NUV2_CARD_X
#undef NV_NUV2_CARD_Y
#undef NV_NUV2_CARD_W
#undef NV_NUV2_CARD_H_ALTA
#undef NV_NUV2_CARD_H_BAIXA
#undef NV_NUV2_CARD_FIL_GAP
#undef NV_NUV2_CARD_RAIO
#undef NV_NUV2_CARD_GAP
#undef NV_NUV2_CARD_PAD
#undef NV_NUV2_LOGO_H
#undef NV_NUV2_SIN_W
#define NV_NUV2_CARD_X       (ajustes_home_opera() ? NV_OPERA_CARD_X : 220.0f)
#define NV_NUV2_CARD_Y       (ajustes_home_opera() ? NV_OPERA_CARD_Y : 112.0f)
#define NV_NUV2_CARD_W       (ajustes_home_opera() ? NV_OPERA_CARD_W : 1480.0f)
#define NV_NUV2_CARD_H_ALTA  (ajustes_home_opera() ? NV_OPERA_CARD_H_ALTA : 810.0f)   // Casa (2026-12-18): see layout.h
#define NV_NUV2_CARD_H_BAIXA (ajustes_home_opera() ? NV_OPERA_CARD_H_BAIXA : 300.0f)
#define NV_NUV2_CARD_FIL_GAP (ajustes_home_opera() ? NV_OPERA_CARD_FIL_GAP : 48.0f)
#define NV_NUV2_CARD_RAIO    (ajustes_home_opera() ? NV_OPERA_CARD_RAIO : 28.0f)
#define NV_NUV2_CARD_GAP     (ajustes_home_opera() ? NV_OPERA_CARD_GAP : 28.0f)
#define NV_NUV2_CARD_PAD     (ajustes_home_opera() ? NV_OPERA_CARD_PAD : 52.0f)
#define NV_NUV2_LOGO_H       (ajustes_home_opera() ? NV_OPERA_LOGO_H : 96.0f)
#define NV_NUV2_SIN_W        (ajustes_home_opera() ? NV_OPERA_SIN_W : 660.0f)
static int nuvCompacto(void) { int e = nuvEstilo(); return e >= 0 && e != AJ_HERO_ESTILO_CHEIO; }
static int nuvCartao(void);   // defined beside heroArtworkRect
// The compact styles have up to four buttons: Resume (only with progress), Details, Trailer
// (it becomes the sound switch while the trailer plays) and the title menu. `heroAcao` is the
// lit ACTION, not a position: the list changes length from title to title while the carousel
// rotates, and a lit position would silently become another button.
enum { HB_RETOMAR, HB_DETALHES, HB_TRAILER, HB_MENU };
static int heroAcao = -1;            // -1 = the first button of the title
static int heroSomManual = 0;        // sound asked with the button, for the title on screen
static int heroTrailerPedido = 0;    // the Trailer button asked for it: 1 = just now, 2 = being served
static int heroTrailerLiberado = 0;  // a key was pressed on home since the profile was entered
// Casa (2026-12-18): compact styles. On the Mi Box (Opera) the hero trailer never started while the carousel kept
// turning: the wait now counts the whole time the focus has been on the hero (heroFocoDesde), and when it is about
// to run out the carousel holds on the current title (heroNuvEsperaTrailer) so the trailer starts there, muted.
static Uint32 heroFocoDesde = 0;     // when the focus came onto the hero; 0 = not on it
static int heroNuvTocou = 0;         // a trailer opened on this visit: the next title waits the full time again
static int heroNuvEsperaTrailer(Uint32 agora);
static int heroTrailerNoAr(void);   // Casa (2026-12-18): used by Opera's button list
static int heroBotoesLista(const CatItem *ci, int out[4]) {
  int n = 0;
  // Casa (2026-12-18): Opera, as Debrid Stream: one white "Details" pill. While a trailer plays an
  // "Audio" button (fixed width, see HB_TRAILER) joins it, so the sound can still be turned on or off.
  if (ajustes_home_opera()) {
    out[n++] = HB_DETALHES;
    // Casa (2026-12-18): only while the trailer really plays (not while it opens or buffers at the start).
    if (heroTrailerNoAr() && trailer_tocando()) out[n++] = HB_TRAILER;
    else if (heroAcao == HB_TRAILER) heroAcao = HB_DETALHES;   // the Audio button left: the focus goes back to Details
    return n;
  }
  if (heroTemRetomada(ci)) out[n++] = HB_RETOMAR;
  out[n++] = HB_DETALHES;
  if (nuvCompacto()) { out[n++] = HB_TRAILER; out[n++] = HB_MENU; }
  return n;
}
static int heroAcaoIdx(const int *acts, int n) {
  int i;
  for (i = 0; i < n; i++) if (acts[i] == heroAcao) return i;
  return 0;
}
// The owner's choice: 15 s per title in the compact styles; everything else keeps its 7 s.
static Uint32 heroIntervaloMs(void) {
  return nuvCompacto() ? (Uint32)NV_NUV2_INTERVALO_MS : (Uint32)NV_HERO_INTERVALO_MS;
}
// GOING BACK ON HOME ASKS FOR CONFIRMATION. See home_evento; the warning is drawn
// in home_desenhar while the window is open.
#define HOME_SAIR_MS 3000
static Uint32 sairPerguntadoEm;
static Uint32 okDesde = 0;
static int okTocaNaFileira(const Fileira *fl);
static int okPressionando = 0;
static int okLongDisparado = 0;
static int okConsumirSoltura = 0;
static float okHold = 0.0f;
static float okDip = 1.0f;   // escala do card sob o OK apertado (pressdip.h)
// Casa (2026-12-15): the light running along the edge of the held card: how far it got, its opacity, its card.
static float okAnel = 0.0f, okAnelA = 0.0f;
static int   okAnelFil = -1, okAnelCol = -1;
// Casa (2026-12-15): THE SHORT CLICK. With the ring gone from short presses (OK_ANEL_INI) the owner missed any answer
// to a normal click: the dip lasts two frames. A released short OK now sends a white wave out of the card's edge and
// a small rebound of the card (okClique runs 1 -> 0 in OK_CLIQUE_S), drawn while the title page grows from it.
#define OK_CLIQUE_S 0.34f
static float okClique = 0.0f;
static int   okCliqueFil = -1, okCliqueCol = -1;
static Uint32 okCliqueEm = 0;   // Casa (2026-12-15): by the clock, so a page opened on top does not freeze it half way
#define OK_ANEL_INI  0.43f    // of NV_HOLD_MS: a short press shows nothing (Casa 2026-12-15: from 0.17, i.e. 119 ms, which a normal remote click
                              // outlasts, so a single OK flashed the red ring like a loading bar; now 300 ms, owner 15/12)
#define OK_AFUNDA    0.045f   // how much further the card sinks while it is held

// --- hero-carousel ---
// THE HIGHLIGHT IS THE FIRST ROW OF HOME, and not a decorative header.
//
// Owner's request: "the hero being a row we can keep swapping sideways, with the
// play button; when going down it stays normal, as it is now".
//
// The alternative was to turn the highlight into real row 0 inside `fileiras[]`.
// That doesn't work: that vector is the list of CATALOGS (each row has its own
// base, catId, cards and horizontal scroll), and the highlight has none of that.
// It has one item at a time and it occupies the screen. A state bit next to the
// focus describes better what the screen does: there is a step ABOVE row 0.
static int focoHero = 1;
// When the last key was seen. The highlight carousel only moves after the control
// becomes STILL: with the highlight in focus there is a counter on screen ("3 / 10")
// and an art the person chose. Swapping under it every seven seconds reads as the
// TV disobeying, and each swap costs a 1920 texture (~8 MB), which on the C9
// (128 MB ceiling) evicts the visible posters.
//
// NEVER stays at 0 once home is alive: a static zero made `agora - 0 >= 12 s`
// become true as soon as startup (login + catalog) passed 12 s, and the carousel
// advanced at the SAME instant home settled, killing the window of the highlight's
// trailer (#86: details plays, hero doesn't start).
static Uint32 heroUltTecla;
#define HOME_HERO_OCIO_MS 12000
// How many titles the highlight goes through with the arrow. The automatic
// carousel crossed the whole catalog (281 titles on the owner's account): invisible
// while nobody counted, a lie as soon as a "3 / 281" appears on screen and the
// person tries to reach the end.
// Casa (2026-12-14): up to 20 titles in the compact Nuviofy styles ("1 / 20"); every other home and the
// full-screen style keep 10. HOME_HERO_CAP sizes the arrays, HOME_HERO_LISTA is the limit in use.
#define HOME_HERO_CAP 20
#define HOME_HERO_LISTA (nuvCompacto() ? HOME_HERO_CAP : 10)
static int heroAtual = 0, heroAnterior = 0;
// Candidato a heroi e desde quando ele e o candidato. Ver NV_HERO_REPOUSO_MS.
static int    heroPendente = 0;
static Uint32 heroPendenteEm = 0;
// ART ALREADY CHOSEN BUT NOT YET ON AIR.
//
// The rest of NV_HERO_REPOUSO_MS decides WHEN to swap; this decides IF it can swap
// already. Before, at the instant of rest the old art began to fade and the new one
// only appeared when its texture was ready: in the middle it was EMPTY, and walking
// fast along the row the owner saw the background flicker between one art and the
// next. Now the old art stays IN PLACE until the new one is decoded; only then does
// the swap start. Walking fast no longer touches the background.
static int    heroDesejado = -1;
// When heroDesejado was announced. It is the clock of the NV_HERO_ESPERA_MS ceiling.
static Uint32 heroDesejadoEm = 0;
// Hero wait telemetry: see the block that prints it, in the drawing.
static int heroEstourou, heroEsperaN, heroEsperaEstouros;
static unsigned heroEsperaSoma, heroEsperaPior;
// The item whose hero overran the deadline and still has not had its art decoded,
// and the instant it started to be wanted. -1 = nobody is late.
static int      heroTardeItem = -1;
static unsigned heroTardeEm;
// PRE-FETCH OF THE CAROUSEL'S NEXT ITEM (07/10, TCL Android 2.0.2). The carousel
// knows who comes next ~7 s before, but it only asked for the art AT THE INSTANT of
// the swap: download (500-1300 ms) plus decode against a 600 ms deadline. The log
// showed `ESTOUROU, sem arte` on every first lap and `arte atrasada chegou em
// 1400-1700 ms`. In the last NV_HERO_PRE_MS before the swap, the next one is
// requested as the highlight (1920 art, right away), and the swap finds everything
// ready. The cost is ONE more screen art for up to NV_HERO_PRE_MS, the same
// current+next pair that the swap's blend already holds, and no lower quality: the
// request is the same tex_obter_hero as the swap, at the same ceiling.
// -1 = nothing to pre-fetch. Written in the step (home_atualizar), read in the drawing.
#define NV_HERO_PRE_MS 3000
static int heroPreItem = -1;
// The item whose pre-fetch has already been announced in the log (one line per item).
static int heroPreLogado = -1;
// Diagnosis of `pre-busca nao saiu`: the reason signature and the instant of the
// last line (see the block in the step).
static Uint32 heroPreDiagEm;
static unsigned heroPreDiagSig;
// NEIGHBOUR WARM-UP +-1 (09/10, C9 2.0.3). The pre-fetch above only serves the
// AUTOMATIC rotation: it has to be on (!heroAutoDesligado, the left arrow turns it
// off) and, with focus on the highlight, no key for 12 s (see the condition in the
// step). Whoever turns the hero by hand never meets either of the two, so nothing
// was warmed (`pre-busca nao saiu: alvo=-1 desejado=-1 ... focoHero=1`), and 8 of
// 13 turns paid resolution + network + decode and overran the ~610 ms. With the
// hero in command (no card in focus, no turn in progress), the art of heroAtual+-1
// is requested ONCE per position with tex_obter_hero_quente: same art and same
// ceiling as the turn, but without cutting in line ahead of whoever is on screen;
// the turn promotes it.
// heroVizBase = the heroAtual whose neighbours have already been requested; bits of
// heroVizFeito: 1 = previous, 2 = next (only marked when the URL resolved).
static int heroVizBase = -1;
static int heroVizFeito;
static Uint32 heroVizTentaEm;

// --- FOCUSED POSTER BACKDROP EXPANSION AT REST -------------------------------
//
// `focusedPosterBackdropExpandEnabled` and `...DelaySeconds` already existed in
// art/ajustes.txt and in ajustes.c, but NOTHING in the drawing read them: the
// setting was on the Settings screen with no effect at all. It is the behaviour the
// owner calls "the card grows when it's still": the focus lands on a poster, and
// after a few seconds it opens to the LANDSCAPE art, pushing the neighbours.
//
// Stored per row/column and not only the target, because moving the focus has to
// CLOSE what was open in the same frame that opens the clock of the new one.
static int    expFileira = -1, expColuna = -1;
static Uint32 expDesde = 0;
static float  expAbre = 0.0f;   // 0 fechado, 1 aberto
// Casa (2026-12-12): opening and closing are one movement. The card that loses the focus used
// to snap shut in a single frame (the neighbours jumped with it) and the new one waited for its
// landscape art. Now the old one closes on the same spring the new one opens with, and nobody
// waits: until the landscape art is decoded the portrait fills the widening frame, cropped
// (cover), and the landscape dissolves over it when it arrives.
#define NV_MOLA2_EXP      10.5f   // 95% in about 450 ms, starting from rest
#define EXP_FECHA_N       4
#define EXP_RAPIDO_MS     260u    // keys closer than this are a run through the row...
#define EXP_RAPIDO_ESPERA 170u    // ...and a run only opens the card it stops on
#define NV_EXP_TRAILER_S  1.0f    // the trailer keeps its own minimum pause
typedef struct { int r, c; float abre, v, mix; } ExpFecha;
static ExpFecha expFecha[EXP_FECHA_N];   // cards on their way back to portrait
static int   nExpFecha;
static float expV, expMix;               // velocity and dissolve of the open card
// Casa (2026-12-14): a card only OPENS with its landscape art (and logo) already decoded and on the GPU.
// Before, it opened anyway and stretched the portrait, or showed the grey of an art still arriving; the
// owner would rather have only the zoom than that. Until then it stays a zoomed portrait, and it opens
// as soon as the art is there. The draw answers (expPronta), the clock in home_atualizar waits for it.
#define EXP_LOGO_MS       600u    // a logo that does not arrive does not hold the opening for longer
#define NV_EXP_MISTURA    0.75f   // the dissolve ends here, before the portrait has been stretched much
static int    expPronta;
static int   expAbrindo;                 // 1 while the focused card opens or is open
static float expDt;

static void expZerar(void) {
  expFileira = expColuna = -1; expAbre = expV = expMix = 0.0f;
  expAbrindo = 0; nExpFecha = 0; expPronta = 0;
}
// The opening of any card: the focused one or one still closing. `mix` points to its dissolve.
static float expAbreDe(int r, int c, float **mix) {
  if (r == expFileira && c == expColuna) { if (mix) *mix = &expMix; return expAbre; }
  for (int i = 0; i < nExpFecha; i++)
    if (expFecha[i].r == r && expFecha[i].c == c) {
      if (mix) *mix = &expFecha[i].mix;
      return expFecha[i].abre;
    }
  return 0.0f;
}
static void expMudarFoco(int r, int c) {
  ExpFecha novo = { r, c, 0.0f, 0.0f, 0.0f };
  int i;
  for (i = 0; i < nExpFecha; i++)
    if (expFecha[i].r == r && expFecha[i].c == c) {   // came back before it finished closing
      novo = expFecha[i]; expFecha[i] = expFecha[--nExpFecha]; break;
    }
  if (expFileira >= 0 && expAbre > 0.002f) {
    if (nExpFecha == EXP_FECHA_N) {
      int menor = 0;
      for (i = 1; i < nExpFecha; i++) if (expFecha[i].abre < expFecha[menor].abre) menor = i;
      expFecha[menor] = expFecha[--nExpFecha];
    }
    expFecha[nExpFecha++] = (ExpFecha){ expFileira, expColuna, expAbre, 0.0f, expMix };
  }
  expFileira = r; expColuna = c;
  expAbre = novo.abre; expV = 0.0f; expMix = novo.mix; expAbrindo = 0;
  expPronta = 0;
}

// MEASURED on the TCL (1920x1080, com.nuvio.tv), capturing 0.8 s and 7.8 s after
// the key: the focused card goes from 214x320 to 565x320. THE HEIGHT DOES NOT
// CHANGE and the LEFT edge stays still at x=102: it grows only to the right and
// pushes the neighbours. 565/320 = 1.77, that is 16:9 at the same height.
#define NV_EXP_ASPECTO (16.0f / 9.0f)

// Row that can expand: only the STANDING poster row. The continue-watching row and
// the landscape-poster row already show the wide art, so there is nothing to open into.
static int operaCw(TipoFileira t);
static int podeExpandir(int r) {
  if (r < 0 || r >= nFileiras) return 0;
  // Casa (2026-12-12): the numbered rows (Top 10, Top 20) open too. The left edge of the card does
  // not move, so its big number stays where it is; the numbers of the cards after it are pushed along.
  if (fileiras[r].tipo == FILEIRA_POSTER || fileiras[r].tipo == FILEIRA_TOP10_NUM) return 1;
  if (operaCw(fileiras[r].tipo)) return 1;   // Casa (2026-12-18): the poster opens into the episode's still
  if (fileiras[r].tipo != FILEIRA_NORMAL) return 0;
  return !ajustes_posteres_deitados();
}
static Uint32 heroTrocaEm = 0;
// FADE OUT -> EMPTY -> HARD CUT. See the measure in NV_HERO_FADE_MS.
// `heroSai`   alpha of the art that is LEAVING: 1 at the instant of the swap, 0 at the end.
// `heroEntra` 0 while the new art is hidden; it becomes 1 at once, in the frame in
//             which the texture is ready AND the fade is over.
static float heroSai   = 0.0f;
static float heroEntra = 1.0f;
// Stage switches fade through the base background, never stack fullscreen passes.
static int palcoFundoModo = 1, palcoFundoAlvo = 1, palcoFundoItem = -1;
static float palcoFundoT = 1.0f, palcoFundoInicio = 1.0f;
static float palcoFundoAlpha = 1.0f;
// Keep outgoing art until the incoming texture is ready, then crossfade.
static int palcoMostra = -1, palcoAnterior = -1;
// Metadata can replace artwork without changing the catalogue index.
static CatItem palcoItens[2]; // displayed and outgoing; URLs keep their cache entries warm
static float palcoItemA = 1.0f;
static int dinPalcoSplit(void) {
  return ajustes_home_layout() == HOME_LAYOUT_DINAMICA && !focoHero &&
         foco.fileira >= 0 && foco.fileira < nFileiras &&
         (fileiras[foco.fileira].tipo == FILEIRA_PALCO ||
          fileiras[foco.fileira].tipo == FILEIRA_HEROI_DIVIDIDO);
}
static int palcoFundoDestino(void) {
  if (dinPalcoSplit() && fileiras[foco.fileira].tipo == FILEIRA_HEROI_DIVIDIDO) return PALCO_ARTE;
  return (ajustes_home_layout() == HOME_LAYOUT_MODERNA || dinPalcoSplit()) && !focoHero &&
         foco.fileira >= 0 && foco.fileira < nFileiras &&
         fileiras[foco.fileira].tipo == FILEIRA_PALCO ? ajustes_palco_fundo() : PALCO_ATUAL;
}
// SLID SWAP (owner, 30/09: "the hero passing animated, like swapping the image
// sideways with the other one stuck right behind it"; setting "Transicao do destaque").
// Instead of the fade, the art and the title text of the one leaving move to one
// side, and those of the one entering come stuck behind, with no gap, like a carousel.
// `heroDesliza`    progress 0..1 of the slide; 1 = still (nothing more at rest).
// `heroDeslizaDir` +1 = the next one enters from the right; -1 = the previous one, from the left.
// `heroDirDesejado` the direction that follows heroDesejado. Only the arrow on the
//                  highlight and the automatic carousel say one; the hero that
//                  follows the row's poster leaves 0 and swaps as it always did.
// Exit cubic (anim_saida), no spring: there is no bounce to settle.
#define NV_HERO_DESLIZA_MS 520.0f
static float heroDesliza = 1.0f;
static int   heroDeslizaDir = 0, heroDirDesejado = 0;
// Casa (2026-12-15): THE ROW CHANGE SLIDES VERTICALLY on the carousel card (owner: going down, the old title
// leaves upwards and the new one comes from below; going up, the opposite; no fade). `heroDirVDesejado` is
// announced with the wish, `heroVertDir` is the slide on screen: +1 = the new title comes from below.
static int   heroVertDir = 0, heroDirVDesejado = 0;
// Casa (2026-12-14), third pass of the carousel: the cards hang from ONE position with its own speed.
// `nuvOff` is how far the current card is from the centre, in card steps, and a critically damped spring
// takes it to 0. A new title asked halfway adds a step and keeps the speed, so nothing stops and restarts.
static float nuvOff = 0.0f, nuvVel = 0.0f, nuvW = 6.0f;
// 1 = the hero shows a title of its own list (neighbours and bars in sight); 0 = it follows the rows.
static float nuvListaA = 1.0f;
static int   heroUltLista = -1;        // the list's title to go back to when the focus returns to the hero
// Casa (2026-12-14), fourth pass: the owner wants no fade at all, "it slides to the selected title as if it
// were the next card". So the cards beside the hero are always the ones beside it WHERE IT COMES FROM: the
// hero's list, or the row the focus is on (nuvCtxFil >= 0, with nuvCtxCol). A step to the next card is then a
// real carousel step, with nothing to swap. Only a jump (another row, several cards at once) changes the
// neighbours: they leave before the slide and the new ones come in after it (nuvVizA).
static int   nuvCtxFil = -1, nuvCtxCol = 0, nuvDesFil = -1, nuvDesCol = 0;
static float nuvVizA = 1.0f, nuvSaltoA = 0.0f, nuvEscuro = 0.0f, nuvDicaA = 0.0f;
static float nuvAntesD = 0.0f;         // and how many steps behind the new one it is
static int   heroAntesAnt = -1;        // during a jump taken halfway: the title that was leaving before
// The collection banner, as a layer over the title's hero: which folder, the one before, how much.
static int   colSel = -1, colAnt = -1, colQuer = -1;
static float colT = 1.0f, colA = 0.0f;
static float colOff = 0.0f, colVel = 0.0f, colVizA = 0.0f;   // the same spring for the collections' cards
static int   colDir = 1, colPasso = 1, colFil = -1, colCol = 0, colSalto = 0;
// Casa (2026-12-15): a collection reached or left by a row change moves vertically, like the titles. colVert is
// where the collection card sits while hidden (+1 below, -1 above); colUltFil the last row before it (-1 hero).
static int   colVert = 0, colUltFil = -1;
// Casa (2026-12-15): the strip of the outgoing card still in sight above (or below) the incoming one.
static float heroFaixa0 = 0.0f, heroFaixa1 = 0.0f;
static void heroFaixa(GfxRect r, int dir, float yNovo) {
  if (dir > 0) { heroFaixa0 = r.y; heroFaixa1 = r.y + (yNovo < r.h ? yNovo : r.h); }
  else { heroFaixa0 = r.y + r.h + (yNovo > -r.h ? yNovo : -r.h); heroFaixa1 = r.y + r.h; }
  if (heroFaixa1 < heroFaixa0) heroFaixa1 = heroFaixa0;
}
// Casa (2026-12-15): the progress of a card dealt over the hero card (row change, vertical collection). The
// shape of a critically damped spring, 1-(1+wt)e^-wt with w = 6, scaled to land exactly on 1 at t = 1: zero
// speed at the start (no jolt on the key press), half way at ~28% of the time, then a long gentle landing with
// no bounce. The ease-out cubic it replaces started at full speed and read as a hard cut to the owner.
static float heroCurvaCarta(float t) {
  const float w = 6.0f, fim = 0.98264897f;   // fim = 1 - (1 + w) e^-w
  float x;
  t = anim_clamp(t, 0.0f, 1.0f);
  if (t >= 1.0f) return 1.0f;
  x = w * t;
  return anim_clamp((1.0f - (1.0f + x) * expf(-x)) / fim, 0.0f, 1.0f);
}
// Casa (2026-12-15): the soft shadow under the card being dealt (r = its rect, before any offset), so it reads
// as a card lying over the other one. Hollowed out under an opaque card (gfx_sombra_sob), and skipped by the
// renderer itself with minimum effects (GFX_SOMBRA).
static void heroSombraCarta(GfxRect r, float a, float aCarta) {
  const float m = ANC(NV_NUV2_VERT_SOMBRA), raio = ANC(NV_NUV2_CARD_RAIO);
  GfxRect s = { r.x - m, r.y - m, r.w + 2.0f * m, r.h + 2.0f * m };
  if (a <= 0.004f || gfx_efeitos_minimos()) return;
  gfx_sombra_sob(s, 1.0f, m, (raio + m) / s.h, 0.0f, 0.0f, 0.0f, a, r, raio, aCarta);
}
static Uint32 colQuerEm = 0, colSaiEm = 0;
#ifdef NV_TOUCH_UI
static GfxRect heroArteRect = {0, 0, NV_TELA_BASE_W, NV_TELA_BASE_H};
static struct {
  int estado, origem, alvo, direcao, confirmar;
  float x, largura, inicio, destino, tempo, telaW, telaH;
  char imdb[64], alvoImdb[64];
  Uint32 desde;
} toqueHero;
#endif
// TRAILER ON THE HIGHLIGHT (trailer.h; owner, 20/09/2026: "put it to play on the hero too").
// With the focus still on the hero and the art settled, it waits for the setting
// "Espera do trailer no destaque" (heroTrailerEspera) and swaps the art for the
// title's trailer, muted unless "Som do trailer" is on, in the same rectangle.
// Moving the focus, leaving home or opening anything on top (app.c says so, via
// `topo`) returns to the art. One attempt per title per focus stop: a trailer that
// ended does not restart.
static Uint32 heroTrailerDesde = 0;
static int    heroTrailerItem = -1, heroTrailerTentado = 0;
static char   heroTrailerImdb[24];
static Uint32 heroTrailerPreparandoAte = 0;
// 0 = no source yet, 1 = Apple, 2 = other source, 3 = final failure.
// Failures follow the real order of the highlight; no failed URL reopens in this
// focus stop, including IMDb -> Apple on TPK.
static int    heroTrailerFonte = 0, heroTrailerAppleFalhou = 0;
// TRF_* of the open source, used by the transition and the diagnosis.
static int    heroTrailerQual = 0;
/* Per-focus attempt: a failed source can never reopen while waiting for its
 * next source. On native TPK the real Home order is IMDb -> Apple (#228). */
static unsigned heroTrailerFalhas;
static float  heroTrailerFade = 0.0f;
// CINEMA MODE on the highlight (owner, 29/09/2026: "when the trailer starts on the
// hero, make it the same as when it is in the title's details: only the title's art
// below and the trailer playing, and back to normal when it ends"). The account is
// the details one (trailercinema.h). It applies only to the HIGHLIGHT's trailer. The
// focused poster's (Full screen and On the card) plays with Home in place, as in
// 2.0.4 (#509): hiding the rows would erase the poster and the rest of home.
static TrailerCinema heroCinema;
// TRAILER INSIDE THE FOCUSED POSTER ("On the card" mode of "Focused poster trailer",
// owner 08/10/2026). It is the SAME trailer as the highlight's: same source machine,
// same "once per title", same wait. Only the destination changes: the video plane
// goes to the poster's rectangle, and the rounded hole is opened there, in
// pintarCartao. `heroTrailerNoCartao` is the destination of the OPEN trailer (set in
// trailer_abrir; a different destination closes it and restarts).
//
// The drawing writes, each frame, the focused poster that can receive the trailer;
// the step (which runs BEFORE the drawing) reads the one from the previous frame.
//   cartaoTrailerPode   the poster fits IN PRINCIPLE: landscape/4:3, or standing but
//                       still going to open through "Expandir poster" (asks for the
//                       source now);
//   cartaoTrailerServe  it fits NOW: landscape and, if it expands, already fully open.
// A standing poster without "Expandir poster" never fits: the trailer doesn't fit in it.
static int     heroTrailerNoCartao;
static int     cartaoTrailerItem = -1, cartaoTrailerPode, cartaoTrailerServe;
static GfxRect cartaoTrailerRect;
// Android fraco (Onn): the video window is a SurfaceView laid out apart from the
// GL hole, so moving it every frame while the card expands or the row scrolls
// flickers and stutters. Open and follow only once the card rect sat still.
#define NV_CARTAO_ASSENTA_MS 300u
static GfxRect cartaoAssentaRect;
static Uint32  cartaoAssentaDesde;
static int cartaoAssentado(Uint32 agora) {
  if (!memlog_android_fraco()) return 1;
  const GfxRect *r = &cartaoTrailerRect, *a = &cartaoAssentaRect;
  if (fabsf(r->x - a->x) > 1.0f || fabsf(r->y - a->y) > 1.0f ||
      fabsf(r->w - a->w) > 1.0f || fabsf(r->h - a->h) > 1.0f) {
    cartaoAssentaRect = *r;
    cartaoAssentaDesde = agora;
  }
  return agora - cartaoAssentaDesde >= NV_CARTAO_ASSENTA_MS;
}
static float cartaoTrailerAlpha(int item, Uint32 agora) {
  if (heroTrailerNoCartao && heroTrailerItem == item && heroTrailerFade > 0.004f &&
      trailer_dono() != TRAILER_DONO_DETALHE) {
    // Draw publishes current geometry after the trailer step used the previous
    // frame. Close the hole before exposing a still-unmoved Android surface.
    if (!cartaoAssentado(agora) || (memlog_android_fraco() && !trailer_mostra_video())) heroTrailerFade = 0.0f;
    // Casa (2026-12-15): OK on a card with its trailer playing closes the video at once (the title page opens), but
    // the fade kept the hole open for ~0.3 s and the card showed black under the returning art (Mi Box). No video,
    // no hole: the art is back in the same frame.
    if (!trailer_aberto()) heroTrailerFade = 0.0f;
    return heroTrailerFade;
  }
  return 0.0f;
}
// Minimum proportion (width/height) of the poster that receives the trailer: 4:3
// (1.33) gets in, 2:3 standing (0.67) doesn't.
#define NV_CARTAO_TRAILER_ASP 1.2f
// ONE TRAILER PER TITLE IN THE SESSION (owner, 30/09: "plays once and that's it").
// The hero opened the trailer again every time the focus came back to the same
// title, forever. Now, after a title's trailer HAS PLAYED (the `playing` arrived),
// the title joins this set and doesn't autoplay again on its own: coming back shows
// the art and the logo, still. It stays in memory only: reopening the app resets it.
// It grows as needed; on an allocation failure, it blocks new autoplays rather than
// forgetting an already-played title and breaking the per-session rule.
static char (*heroTrailerTocou)[24];
static size_t heroTrailerTocouN, heroTrailerTocouCap;
static int heroTrailerMemoriaFalhou;
static int heroTrailerJaTocou(const char *imdb) {
  size_t i;
  if (!imdb || !imdb[0]) return 0;
  for (i = 0; i < heroTrailerTocouN; i++)
    if (!strcmp(heroTrailerTocou[i], imdb)) return 1;
  return 0;
}
static void heroTrailerMarcarTocou(const char *imdb) {
  char (*novo)[24];
  size_t cap;
  if (!imdb || !imdb[0] || heroTrailerJaTocou(imdb) || heroTrailerMemoriaFalhou) return;
  if (heroTrailerTocouN == heroTrailerTocouCap) {
    cap = heroTrailerTocouCap ? heroTrailerTocouCap * 2 : 32;
    novo = realloc(heroTrailerTocou, cap * sizeof *novo);
    if (!novo) { heroTrailerMemoriaFalhou = 1; return; }
    heroTrailerTocou = novo;
    heroTrailerTocouCap = cap;
  }
  snprintf(heroTrailerTocou[heroTrailerTocouN], sizeof heroTrailerTocou[0], "%s", imdb);
  heroTrailerTocouN++;
}
// Casa (2026-12-14): the Trailer button of the compact hero styles. A title whose trailer already
// played in this session is taken off the "already played" list, so the button can play it again.
static int heroTrailerPedidoItem = -1;
static void heroTrailerEsquecer(const char *imdb) {
  size_t i;
  if (!imdb || !imdb[0]) return;
  for (i = 0; i < heroTrailerTocouN; i++)
    if (!strcmp(heroTrailerTocou[i], imdb)) {
      if (i != heroTrailerTocouN - 1)
        memcpy(heroTrailerTocou[i], heroTrailerTocou[heroTrailerTocouN - 1], sizeof heroTrailerTocou[0]);
      heroTrailerTocouN--;
      return;
    }
}
// 1 while the trailer of the title on the hero is open in the hero's window.
static int heroTrailerNoAr(void) {
  return trailer_aberto() && !trailer_cheia() && trailer_dono() == TRAILER_DONO_HOME &&
         heroTrailerItem >= 0 && heroTrailerItem == heroAtual && !heroTrailerNoCartao;
}
// OK on the button: with the trailer on air it switches the sound (the trailer always starts
// muted in these styles); otherwise it asks home_trailer_passo_ to play it now.
static void heroBotaoTrailer(void) {
  if (heroTrailerNoAr()) {
    if (trailer_continuar(trailer_retangulo(), !heroSomManual)) heroSomManual = !heroSomManual;
    return;
  }
  heroSomManual = 0;
  heroTrailerPedido = 1;
}
// AUTOMATIC ROTATION OF THE HIGHLIGHT. It runs only when ALL of these hold (home_atualizar):
//   1. no detail/player on top (heroOculto: the clock is rearmed on return);
//   2. the focus is NOT on a row poster (there the hero follows the poster);
//   3. the NV_HERO_INTERVALO_MS (7 s) interval has passed: every manual swap, by
//      arrow or by pointer, restarts it;
//   4. with the focus on the highlight, the last key was HOME_HERO_OCIO_MS (12 s) ago;
//   5. no trailer playing, preparing, or still inside the source window
//      (heroTrailerSegurando);
//   6. NEW: the person did not GO BACK a title on the highlight (left). Going back
//      means navigating by hand; the rotation stays off until the next visit to home
//      (heroAutoDesligado, reset when the rows reappear after an absence). Going
//      forward only keeps restarting clocks 3 and 4.
static int heroAutoDesligado;
static char   heroTrailerYoutubeId[16];
static int heroTrailerSegurando(Uint32 agora);
static int heroTrailerTocando(void);
// The wait is a setting; the Apple window (NV_TRAILER_HERO_JANELA_MS) counts from it,
// otherwise a long wait would overrun the window before opening.
static Uint32 heroTrailerEspera(void) { return ajustes_trailer_hero_espera_ms(); }
// Casa (2026-12-18): the compact styles' wait: the setting, never under NV_NUV2_TRAILER_MS.
static Uint32 heroNuvEspera(void) { Uint32 e = heroTrailerEspera(); return e > NV_NUV2_TRAILER_MS ? e : (Uint32)NV_NUV2_TRAILER_MS; }
// Destino pedido ao trailer; o furo usa o plano final aplicado em video_tpk.c.
static GfxRect cartaoVideoRect(GfxRect c) {
#if defined(NV_TPK) && !defined(__EMSCRIPTEN__)
  float s = gfx_escala_tela_txt();
  GfxRect v;
  video_tpk_cartao_destino(c.x * s, c.y * s, c.w * s, c.h * s, &v.x, &v.y, &v.w, &v.h);
  return (GfxRect){ v.x / s, v.y / s, v.w / s, v.h / s };
#else
  return c;
#endif
}
#ifndef __ANDROID__
static Uint32 heroTrailerMaxEspera(void) { return heroTrailerEspera() + NV_TRAILER_HERO_JANELA_MS; }
#else
// On the home network: TMDB (/videos) and then the YouTube player take 3-5 s on the
// home network; with 2 s the highlight gave up before the Italian trailer arrived.
// The window only counts while someone has not answered yet.
// On the home network (05/12/2026): 5 s -> 14 s. The hero thread may now also run the YouTube
// language search (up to 12 s) after TMDB; once it answers the window ends, so
// a longer cap only matters on a slow network.
static Uint32 heroTrailerMaxEspera(void) { return heroTrailerEspera() + NV_TRAILER_HERO_JANELA_MS + 14000; }
#endif

static Uint32 heroTrailerPrazoPreparacao(Uint32 agora) {
  // The heroTrailerMaxEspera window resolves the first source; after choosing Apple or
  // YouTube, each element needs its own window to produce `playing`. This avoids
  // opening a fallback that has already expired when Apple arrives in the last instant
  // of the resolution window. With at most two sources, the total ceiling stays finite
  // and is declared in layout.h.
  return agora + NV_TRAILER_HERO_PREPARA_MS;
}

static void carregaDir(const char *dir, char destino[][512], int *n, const char *sub) {
  char caminho[512];
  if (sub) snprintf(caminho, sizeof caminho, "%s/%s", dir, sub);
  else snprintf(caminho, sizeof caminho, "%s", dir);
  DIR *d = opendir(caminho);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && *n < MAX_ARTE) {
    if (!strstr(e->d_name, ".jpg") && !strstr(e->d_name, ".png")) continue;
    snprintf(destino[*n], 512, "%s/%s", caminho, e->d_name);
    (*n)++;
  }
  closedir(d);
}

// The card shape comes from TWO preferences, not from the row's type:
//
//   `modernLandscapePostersEnabled` swaps the 2:3 poster (212x322) for the landscape
//   16:9 card (318x182.9). MEASURED in the web app with the preference on.
//
//   `continueWatchingCardStyle` decides the "Continuar assistindo" row: "card" and
//   "wide" draw landscape, "poster" uses the same 2:3 as the others.
// "Item width" (posterCardWidthDp) BECOMING A REAL SIZE.
//
// The option existed in Settings, was saved and synced with the account, and did
// not change ONE pixel: ajustes_largura_poster_dp() had NO consumer in the whole app.
// Only the rounding (the neighbouring setting) was applied. Report from @praveencudz
// on #42: "poster size increases in the settings was not working".
//
// RELATIVE SCALE, not the web's formula. The web computes the width from the dp
// (`buildModernHomeSizingStyle`: dp * 0.84 * 1.08 * 2), and applying that here would
// give 229 px at the factory default against the 212 px this app uses. And 212 is not
// a guess: it is the MEASUREMENT of the web app running at 1920x1080 (see NV_CARD_W
// in layout.h). Scaling by the default preserves exactly what was already measured:
// at 126 dp the factor is 1.0 and nothing changes; 200 dp gives 1.59x and 72 dp
// 0.57x, the same range the option offers there.
//
// THE HEIGHT FOLLOWS, otherwise the poster stops being 2:3 and the art distorts.
static float escalaDoAjuste(void) {
  int dp = ajustes_largura_poster_dp();
  if (dp < 72 || dp > 200) return 1.0f;    // valor de outra versao: nao mexe
  return (float)dp / 126.0f;               // 126 = o padrao de fabrica
}

// --- HOME LAYOUT (Ajustes > Layout > Layout da home) ---------------------------
//
// Three drawings of the SAME home: the same focus, the same rows, the same springs. What changes is where things sit (these functions), which is the highlight's art and how it behaves (desenhaHero), and the background under the rows (home_desenhar). MODERNA returns exactly the constants this file has always used: tests/homelayouts_shot.sh compares the frame byte by byte.
// Focused Stage/Split share Moderna geometry; the saved layout stays Dinamica.
static int layoutHome(void) {
  return dinPalcoSplit() ? HOME_LAYOUT_MODERNA : ajustes_home_layout();
}
// Casa (07/12/2026): the Nuviofy layout is the Moderna geometry with a taller hero
// (layout.h, NV_NUV_*). Every Moderna measure that depends on the first row's top
// goes through these two, so Moderna itself keeps its exact constants.
// Casa (2026-12-18): Debrid Stream style carousel (layout.h, NV_NUV2_CARD_H_ALTA/BAIXA). nuvAltaVal is 1 with
// the card tall (focus on the hero) and 0 with it short (focus on the rows). It is a tween, not a spring: every
// change of target restarts a 150 ms ease-out from the value on screen, so a quick up/down never jumps.
static int homeRetratoTelefone(void);
static int heroCompactoTelefone(void);
static float nuvAltaDe = 1.0f, nuvAltaPara = 1.0f, nuvAltaVal = 1.0f, nuvAltaT = 1.0f;
// Casa (2026-12-18): not on phones (portrait or wide landscape, their copy and touch scroll have their own rules)
// and not with the hero off, where the rows keep the old 590 shelf.
static int nuvAltaAtiva(void) {
  return nuvEstilo() == AJ_HERO_ESTILO_CARROSSEL && ajustes_hero_ligado() &&
         !homeRetratoTelefone() && !heroCompactoTelefone();
}
static void nuvAltaPasso(float dt, int reduzido) {
  float quer = (focoHero && ajustes_hero_ligado()) ? 1.0f : 0.0f, u;
  if (quer != nuvAltaPara) { nuvAltaDe = nuvAltaVal; nuvAltaPara = quer; nuvAltaT = 0.0f; }
  nuvAltaT = reduzido ? 1.0f : fminf(1.0f, nuvAltaT + dt * 1000.0f / NV_NUV2_ALTA_MS);
  u = 1.0f - nuvAltaT;
  nuvAltaVal = nuvAltaDe + (nuvAltaPara - nuvAltaDe) * (1.0f - u * u * u);
}
// Casa (2026-12-18): Opera's fades, on the same 150 ms ease-out tween as the card height so nothing snaps:
// the card rim (gone while the top menu is open) and each row's light (1 focused, NV_OPERA_FIL_ALFA otherwise).
typedef struct { float de, para, val, t; } OperaTween;
static OperaTween operaAro = { 1, 1, 1, 1 }, operaFil[MAX_FIL];
static int operaFilPronto = 0;
static void operaTweenPasso(OperaTween *tw, float quer, float dt, int reduzido) {
  float u;
  if (quer != tw->para) { tw->de = tw->val; tw->para = quer; tw->t = 0.0f; }
  tw->t = reduzido ? 1.0f : fminf(1.0f, tw->t + dt * 1000.0f / NV_NUV2_ALTA_MS);
  u = 1.0f - tw->t;
  tw->val = tw->de + (tw->para - tw->de) * (1.0f - u * u * u);
}
static void operaPasso(float dt, int reduzido, int nFil) {
  int r;
  if (!operaFilPronto) {
    for (r = 0; r < MAX_FIL; r++) operaFil[r] = (OperaTween){ NV_OPERA_FIL_ALFA, NV_OPERA_FIL_ALFA, NV_OPERA_FIL_ALFA, 1 };
    operaFilPronto = 1;
  }
  operaTweenPasso(&operaAro, menu_aberto() ? 0.0f : 1.0f, dt, reduzido);
  for (r = 0; r < nFil && r < MAX_FIL; r++)
    operaTweenPasso(&operaFil[r], (!focoHero && r == foco.fileira) ? 1.0f : NV_OPERA_FIL_ALFA, dt, reduzido);
}
// Card height in layout px, and how far the rows sit below their shelf because of it (screen px).
static float nuvCardH(void) {
  return NV_NUV2_CARD_H_BAIXA + (NV_NUV2_CARD_H_ALTA - NV_NUV2_CARD_H_BAIXA) * nuvAltaVal;
}
static float nuvDesce(void) {
  return nuvAltaAtiva() ? ANC((NV_NUV2_CARD_H_ALTA - NV_NUV2_CARD_H_BAIXA) * nuvAltaVal) : 0.0f;
}
// The copy block cannot be laid out once for both heights (a 3-line synopsis and the buttons do not fit in 300 px,
// and re-laying it out every frame would shrink the logo while it moves). So there are two fixed layouts, the tall
// one and the short one (logo, meta and the hint, no synopsis), and the block fades out and back in across the
// switch at the middle of the tween while it rides the card's bottom edge. Only moves and fades, never a resize.
static int nuvCopiaCurta(void) { return nuvAltaAtiva() && nuvAltaVal < 0.5f; }
static float nuvCopiaFade(void) { return nuvAltaAtiva() ? fabsf(2.0f * nuvAltaVal - 1.0f) : 1.0f; }
// The shelf is the SHORT card's: every size limit that reads topoFileiras() (limitaRotulo, limita43...) sees the
// rows where they stand with the focus on them, and the tall card only translates them (nuvDesce in scrollY).
static float shelfTopRaw(void) {
  if (nuvCompacto())
    return nuvAltaAtiva() ? NV_NUV2_CARD_Y + NV_NUV2_CARD_H_BAIXA + NV_NUV2_CARD_FIL_GAP : NV_NUV2_SHELF_TOP;
  return ajustes_home_nuviofy() ? NV_NUV_SHELF_TOP : NV_SHELF_TOP;
}
static float shelfTop(void) { return ANC(shelfTopRaw()); }
// Casa (07/12/2026): the Movies and Series tabs of the Nuviofy layout are this same home
// with only the catalog rows of one kind. 0 = everything, 1 = movies, 2 = series.
static int homeFiltroTipo(void) {
  if (!ajustes_home_nuviofy()) return 0;
  switch (menu_destino()) {
    case MENU_FILMES: return 1;
    case MENU_SERIES: return 2;
    default:          return 0;
  }
}
static float heroEmpurraBase(void) {
  return ANC(ajustes_home_nuviofy() ? NV_NUV_HERO_EMPURRA : NV_HOME_HERO_EMPURRA);
}
static int homeRetratoTelefone(void) {
#ifdef NV_TOUCH_UI
  return layout_modo_mobile() && NV_TELA_H > NV_TELA_W;
#else
  return 0;
#endif
}
static float homeConteudoX(void) {
  // Portrait uses the bar as a layer. If there is still a visible rail, it mirrors its reserve to centre without drawing under it.
  if (homeRetratoTelefone())
    return ajustes_rail_largura_fixa() > 0.0f ? fmaxf(48.0f, ajustes_conteudo_x()) : 48.0f;
  if (ajustes_home_opera()) return ANC(NV_OPERA_X);   // Casa (2026-12-18): Opera, rows aligned with the hero card
  return ANC(ajustes_conteudo_x());
}
static float homeMargemDireita(void) {
  return homeRetratoTelefone() ? homeConteudoX() : ANC(NV_HOME_SAFE_RIGHT);
}
static float homeConteudoDireita(void) { return NV_TELA_W - homeMargemDireita(); }
static float homeLarguraUtil(void) {
  return fmaxf(120.0f, homeConteudoDireita() - homeConteudoX());
}
static float homeTextoLargura(float largura) {
  return homeRetratoTelefone()
       ? fmaxf(1.0f, fminf(largura, homeLarguraUtil()))
       : largura;
}
static float escalaPosterTelefone(void) {
  return homeRetratoTelefone() ? homeLarguraUtil() * 0.28f / (NV_CARD_W * gfx_poster_k()) : 1.0f;
}

// A wide phone screen has to leave a row within reach without taking up almost the whole height with the highlight. Tablets and the TV edition keep their measurements.
static int heroCompactoTelefone(void) {
#ifdef NV_TOUCH_UI
  return layout_modo_mobile() && (homeRetratoTelefone() || NV_TELA_W / NV_TELA_H >= 1.95f);
#else
  return 0;
#endif
}
static float alturaTextoHeroDin(void) {
  if (homeRetratoTelefone()) return ANC(600.0f);
  return ANC(NV_DIN_HERO_H) * (heroCompactoTelefone() ? 0.75f : 1.0f);
}
static float repousoFileirasDin(void) {
  if (homeRetratoTelefone()) return ANC(620.0f);
  return ANC(NV_DIN_REPOUSO_FIL) * (heroCompactoTelefone() ? 0.75f : 1.0f);
}
static float empurraHeroModerna(void) {
  if (homeRetratoTelefone()) return 620.0f - shelfTop();
  return heroCompactoTelefone()
       ? (shelfTop() + heroEmpurraBase()) * 0.75f - shelfTop()
       : heroEmpurraBase();
}
static float heroVisivelToque(void) {
#ifdef NV_TOUCH_UI
  if (heroCompactoTelefone() && toqueLivreY) {
    if (layoutHome() == HOME_LAYOUT_MODERNA) {
      return anim_clamp(-scrollY / empurraHeroModerna(), 0.0f, 1.0f);
    }
    if (layoutHome() == HOME_LAYOUT_PADRAO)
      // The collection sheet also occupies this banner. It must disappear before the first row reaches the fixed foot of its caption.
      return anim_clamp(1.0f - scrollY / 64.0f, 0.0f, 1.0f);
  }
#endif
  return 1.0f;
}

// Where the row IN FOCUS anchors its title. It is also the reference for the fading of the ones above (the `fade` of home_desenhar).
static float topoFileiras(void) {
  int heroOn = ajustes_hero_ligado();
  if (homeRetratoTelefone() && !heroOn) return ANC(NV_DIN_TOPO_FIL);
  switch (layoutHome()) {
    case HOME_LAYOUT_PADRAO:
      return ANC(heroOn ? NV_PAD_TOPO_FIL : NV_DIN_TOPO_FIL - 10.0f);
    case HOME_LAYOUT_DINAMICA: return ANC(NV_DIN_TOPO_FIL);
    default:                   return shelfTop();
  }
}
// Nothing of a row is drawn above this (gfx_recorte): Moderna lets the rows rise 96 px over the art; Padrao cuts flush with the banner, so the row that leaves does NOT pass over it; Dinamica does not cut: the row vanishes by the fade and the highlight has already risen.
static float corteFileiras(void) {
  if (homeRetratoTelefone() && !ajustes_hero_ligado()) return 132.0f;
#ifdef NV_TOUCH_UI
  if (heroCompactoTelefone() && toqueLivreY) {
    if (!ajustes_hero_ligado()) return 132.0f;
    if (layoutHome() == HOME_LAYOUT_PADRAO)
      return fmaxf(132.0f, ANC(NV_PAD_BANNER_Y + NV_PAD_BANNER_H + 8.0f) - scrollY);
    if (layoutHome() == HOME_LAYOUT_DINAMICA) return 132.0f;
    return 132.0f + (shelfTop() - 132.0f) * heroVisivelToque();
  }
#endif
  switch (layoutHome()) {
    case HOME_LAYOUT_PADRAO:
      return ajustes_hero_ligado() ? ANC(NV_PAD_BANNER_Y + NV_PAD_BANNER_H + 8.0f) : 0.0f;
    case HOME_LAYOUT_DINAMICA: return 0.0f;
    default:                   return ANC(shelfTopRaw() - (heroCompactoTelefone() ? 0.0f : 96.0f));
  }
}
// How far the rows GO DOWN with the focus on the highlight (the scroll is worth less than this). Padrao: nothing; the banner already shows the whole highlight and row 0 stays where it is. Dinamica: the distance between "first row peeking" and "row in focus", which is how much the highlight rises when going down.
static float empurraHero(void) {
  int heroOn = ajustes_hero_ligado();
  if (homeRetratoTelefone() && !heroOn) return 0.0f;
  switch (layoutHome()) {
    case HOME_LAYOUT_PADRAO:   return 0.0f;
    case HOME_LAYOUT_DINAMICA: return heroOn ? repousoFileirasDin() - ANC(NV_DIN_TOPO_FIL) : 0.0f;
    default:                   return empurraHeroModerna();
  }
}
// Scroll at which the Dinamica highlight is ENTIRELY on screen: its top y. It follows the rows' spring (scrollY), one clock for the whole gesture.
static float dinHeroY(void) {
  float y = -(scrollY + empurraHero());
  return y > 0.0f ? 0.0f : y;
}
static GfxRect padBannerRect(void) {
  float y = ANC(NV_PAD_BANNER_Y);
#ifdef NV_TOUCH_UI
  if (heroCompactoTelefone() && toqueLivreY) y -= scrollY;
#endif
  return (GfxRect){ 0.0f, y, NV_TELA_W, ANC(NV_PAD_BANNER_H) };
}
// The Top 10 numeral lives BEFORE the poster: the row starts shifted by this band (and its step already includes it in gapDe).
// SPLIT HERO: the focus panel lives in the same band, to the left of the row. The art is 16:9 of the panel's width; outside Dinamica the row in focus always stays at the same Y, and the art shrinks so that the sheet fits down to the base of the screen.
static float divPainelW(void) { return homeLarguraUtil() * NV_DIV_PAINEL_F; }
static float divArteH(void) {
  float h = divPainelW() * 9.0f / 16.0f;
  // Fit three complete 2:3 neighbours and two gaps in the remaining width.
  float fit = (homeLarguraUtil() - divPainelW() - NV_DIV_VAO - 2 * NV_CARD_GAP) * 0.5f;
  if (h > fit) h = fit;
  if (layoutHome() != HOME_LAYOUT_DINAMICA) {
    float hMax = NV_TELA_H - topoFileiras() - NV_LEGACY_ROW_HEAD_H - NV_DIV_META_H - 24.0f;
    if (h > hMax) h = hMax;
  }
  return h;
}
static int nuvCartazFixo(void); static float nuvCartazW(void);   // Casa (2026-12-18): xOffTipo
static float xOffTipo(TipoFileira t) {
  if (t == FILEIRA_HEROI_DIVIDIDO) return divPainelW() + NV_DIV_VAO;
  // Casa (2026-12-18): the numeral's band keeps its proportion to the poster (138 for the 212 card) when the Nuviofy
  // home's fixed sizes make the Top 10 posters smaller or larger.
  if (t == FILEIRA_TOP10_NUM && nuvCartazFixo()) return NV_TOP10_NUM_FAIXA * nuvCartazW() / NV_CARD_W;
  return t == FILEIRA_TOP10_NUM ? NV_TOP10_NUM_FAIXA : 0.0f;
}

// The Padrao PORTRAIT POSTER (owner's decision, 29/09): 260x390 at the factory default, the size of the original Nuvio home. "Item width" remains a FACTOR relative to the factory 126 dp, as on the other layouts; only the base changes. That way the person's choice never inverts (raising the number always enlarges the poster) and nobody who has already adjusted loses their setting: 150 dp is still ~19% larger than the factory one, only the factory one here is 260.
// CEILING: the focused row anchors on topoFileiras(); the poster never goes beyond the height that fits between its title and the base of the screen, with 40 px of slack (highlight on: 450 px high, reached at ~145 dp). Above that, the setting stops growing on Padrao, instead of cutting the focused poster at the edge.
static int cartazPadrao(void) {
  return layoutHome() == HOME_LAYOUT_PADRAO && !ajustes_posteres_deitados();
}
static float escalaCartazPadrao(void) {
  // In real px: the text scale thickens the top (hero, titles) but not the poster; the ceiling is never below what it would be with the scale at 100%.
  float teto = (NV_TELA_H / gfx_poster_k() - topoFileiras() - NV_LEGACY_ROW_HEAD_H - NV_PAD_CARTAZ_FOLGA)
             / NV_PAD_CARTAZ_H;
  float e = escalaDoAjuste();
  if (homeRetratoTelefone()) e *= homeLarguraUtil() * 0.28f / (NV_PAD_CARTAZ_W * gfx_poster_k());
  return e < teto ? e : teto;
}

// THE THREE FORMS OF THE FOLDER, with the measurements of the web (components.css, .home-collection-card): LANDSCAPE is the compact landscape that the native app always drew; SQUARE has the side of the poster height (`flex-basis: var(--home-poster-height)`); POSTER is the upright poster of the catalogue rows. The poster is always 2:3, even with "posteres deitados": the folder asked for a poster.
static void medidaColecao(int forma, float *w, float *h) {
  float pw = cartazPadrao() ? escalaCartazPadrao() * (NV_PAD_CARTAZ_W * gfx_poster_k())
                            : escalaDoAjuste() * escalaPosterTelefone() * (NV_CARD_W * gfx_poster_k());
  float ph = cartazPadrao() ? escalaCartazPadrao() * (NV_PAD_CARTAZ_H * gfx_poster_k())
                            : escalaDoAjuste() * escalaPosterTelefone() * (NV_CARD_H * gfx_poster_k());
  switch (forma) {
    case COL_FORMA_QUADRADO: *w = ph;  *h = ph;  break;
    case COL_FORMA_POSTER:   *w = pw;  *h = ph;  break;
    default:
      // The landscape folder follows the landscape title card, including its frame. The height of the upright poster would make the folder almost twice as big. The row's preference and the portrait ceiling follow below.
      if (telefoneui_ativo()) {
        float e = escalaDoAjuste() * escalaPosterTelefone();
        *w = e * (NV_CARD_LAND_W * gfx_poster_k());
        *h = e * (NV_CARD_LAND_H * gfx_poster_k());
      } else { *w = 360.0f * gfx_poster_k(); *h = 203.0f * gfx_poster_k(); }
      break;
  }
}

// Casa (07/12/2026): standing poster of the rows; Nuviofy uses the 200x300 of mockup D.
// Casa (2026-12-17): "Tamanho dos cartazes" of the Nuviofy home: small 160x240, medium 200x300 (the mockup D
// measure), large 280x420 (Debrid Stream's poster, which reads well from the sofa). Only the Nuviofy home.
// Casa (2026-12-18): the Nuviofy home (not Opera) has FIXED sizes, without the poster width in dp on top (its
// factory 160 dp made Medium 254x381 and Large 355x533, which limitaRotulo then squeezed back to ~287x430, barely
// bigger than Medium): Small 180x270, Medium 230x345, Large 300x450. 450 is the tallest poster that still fits
// whole with the focused row at its shelf and a one-line name under it (NV_NUV_TIT_H): 460 + 64 + 450 + 44 + the
// focus growth < 1056. Opera, and the phone held upright, keep 0.8/1.0/1.4 x 200x300 with the dp factor.
static int nuvTitProprios(void) { return ajustes_home_nuviofy() && !ajustes_home_opera(); }
static int nuvCartazFixo(void) { return nuvTitProprios() && !homeRetratoTelefone(); }
static float nuvCartazK(void) {
  static const float k[3] = { 0.8f, 1.0f, 1.4f }, kFixo[3] = { 0.9f, 1.15f, 1.5f };
  return (nuvCartazFixo() ? kFixo : k)[ajustes_cartaz_tamanho()];
}
// The dp factor of the poster width setting, which the fixed sizes do not take (landscape posters keep it).
static float escalaCartazNuv(void) {
  return nuvCartazFixo() && !ajustes_posteres_deitados() ? 1.0f : escalaDoAjuste() * escalaPosterTelefone();
}
static float nuvCartazW(void) { return ajustes_home_nuviofy() ? NV_NUV_POSTER_W * nuvCartazK() : NV_CARD_W; }
static float nuvCartazH(void) { return ajustes_home_nuviofy() ? NV_NUV_POSTER_H * nuvCartazK() : NV_CARD_H; }
// Casa (2026-12-14): the measures of the three shapes of "Continue watching" (home_continua.inc), from the
// mockups the owner chose: closed width and height, open width and height, gap, closed and open radius.
enum { CWV_W, CWV_H, CWV_AW, CWV_AH, CWV_GAP, CWV_RAIO, CWV_ARAIO, CWV_N };
// Casa (2026-12-18): Opera's "Continue watching" follows Debrid Stream's row grammar: standing posters at rest,
// the focused one opening into the episode's 16:9 still through the common poster expansion, the progress as
// a glass strip on the poster's foot and the resume line plus two lines of plot under the focused card.
// Everything that shapes the Nuviofy zoom card (cwvMedida, cwEscala, desenhaContinuaNuv) stays out of Opera.
static int operaCw(TipoFileira t) { return t == FILEIRA_CONTINUE && ajustes_home_opera(); }
static int cwNuv(TipoFileira t) { return t == FILEIRA_CONTINUE && ajustes_home_nuviofy() && !ajustes_home_opera(); }
// Opera: the block under the focused card (gap, 28 px resume line, two 24 px plot lines), reserved for good.
#define NV_OPERA_CW_INFO_H 124.0f
static float cwvMedida(int qual) {
  static const float M[AJ_CW_VISUAL_N][CWV_N] = {
    { 420, 150, 544, 306, 26, 75, 24 },   // pills
    { 288, 162, 544, 306, 28, 16, 24 },   // episode
    { 176, 176, 544, 306, 24, 20, 24 },   // panel
    // Casa (2026-12-15): zoom, the new default (layout.h)
    { NV_NUV_CWZ_W, NV_NUV_CWZ_H, NV_NUV_CWZ_AW, NV_NUV_CWZ_AH, NV_NUV_CWZ_GAP, NV_NUV_CWZ_RAIO, NV_NUV_CWZ_ARAIO },
  };
  return M[ajustes_cw_visual()][qual] * gfx_poster_k();
}
static float larguraDe(TipoFileira t) {
  switch (t) {
    case FILEIRA_POSTER:
      return layoutHome() == HOME_LAYOUT_PADRAO
        ? escalaCartazPadrao() * NV_PAD_CARTAZ_W * gfx_poster_k()
        : escalaCartazNuv() * nuvCartazW() * gfx_poster_k();   // Casa (2026-12-18): fixed sizes
    case FILEIRA_CONTINUE: if (ajustes_home_opera()) return larguraDe(FILEIRA_POSTER);   // Casa (2026-12-18): operaCw
                           return ajustes_home_nuviofy() ? cwvMedida(CWV_W) : NV_DESTAQUE_W * gfx_poster_k();
    // Existing editorial option: panoramic 16:9 card.
    case FILEIRA_DESTAQUE: return layoutHome() == HOME_LAYOUT_DINAMICA
                                ? NV_DIN_DEST_W * gfx_poster_k() : NV_DESTAQUE_EDITORIAL_W * gfx_poster_k();
    // Casa (2026-12-18): on the Nuviofy home the numbered Top 10 takes the fixed poster sizes too: it stayed at 212 px
    // with Small, Medium and Large, the one row that did not follow the setting.
    case FILEIRA_TOP10_NUM: if (nuvCartazFixo()) return nuvCartazW() * gfx_poster_k();
                            return (NV_CARD_W * gfx_poster_k()) * escalaPosterTelefone();
    case FILEIRA_LINHA_TEMPO: return (NV_CARD_W * gfx_poster_k());
    case FILEIRA_FICHA:    return NV_FICHA_W * gfx_poster_k();
    case FILEIRA_PALCO:    return (NV_CARD_W * gfx_poster_k()) * NV_PALCO_ESC;
    case FILEIRA_POSTER_GRANDE: return (NV_POSTER_G_W * gfx_poster_k());
    case FILEIRA_HEROI_DIVIDIDO: return divArteH() * 2.0f / 3.0f;
    case FILEIRA_REDONDA:  return (NV_REDONDA_D * gfx_poster_k());
    case FILEIRA_HEROI:    return homeLarguraUtil();   // the card IS the row
    case FILEIRA_LARGA:    return NV_DIN_LARGA_W * gfx_poster_k();
    // Additional option from the reference: larger and almost square, at 4:3.
    case FILEIRA_DESTAQUE_QUADRADO: return NV_DESTAQUE_QUADRADO_W * gfx_poster_k();
    case FILEIRA_COLECAO: return 480.0f * gfx_poster_k();
    case FILEIRA_SERVICO: return 360.0f * gfx_poster_k();
    case FILEIRA_SOCIAL: return 540.0f * gfx_poster_k();
    case FILEIRA_TOP10: return 212.0f * gfx_poster_k();
    case FILEIRA_RETORNO: return 680.0f * gfx_poster_k();
    case FILEIRA_CATALOGOS: return 360.0f * gfx_poster_k();
    default:               if (cartazPadrao())
                             return escalaCartazPadrao() * (NV_PAD_CARTAZ_W * gfx_poster_k());
                           return escalaCartazNuv() *   // Casa (2026-12-18): fixed sizes
                             (ajustes_posteres_deitados() ? (NV_CARD_LAND_W * gfx_poster_k())
                                                          : (nuvCartazW() * gfx_poster_k()));
  }
}
// How many titles the hero goes through. It comes from the catalogue when there is one.
static int nAcervoHero(void) { int n = cat_n(); if (n) return n; return nBd ? nBd : 1; }
// THE SET OF TITLES THE HIGHLIGHT GOES THROUGH.
//
// Three sources, chosen on the row sheet (fil_hero_fonte):
//   ""   the first of the catalogue, which is what the home always did
//   "*"  a draw from the catalogue
//   ...  the key of a row: the highlight shows its titles
//
// KEEPS THE INDICES, not a range: the chosen row can shrink, the catalogue can be republished and the draw is not contiguous by definition. A range would survive none of the three.
static int heroSet[HOME_HERO_CAP];
static int heroSetN;
// Signature of what the list depends on. Rebuilding the list every frame would cost the preference's strcmp and a scan of the rows; rebuilding only when something has changed costs three integer comparisons.
static unsigned heroSetRev, heroSetFilRev, heroSetItensRev;
static int heroSetOcultaVistos, heroSetFiltro;
static int heroSetCat, heroSetNFil;

// STABLE draw within the session: the shuffle uses its own seed, which only changes when the list is rebuilt. Drawing every frame would give a different highlight each frame; drawing once per start-up is what "random list" means for someone on the sofa.
static unsigned heroSemente;

// Home: the titles of ONE row for the highlight (drawn, or only in the published catalogue, as below). Returns how many it puts in `out` (up to HOME_HERO_LISTA).
static int heroDaFileira(const char *chave, int *out) {
  int i, n = 0;
  for (i = 0; i < nFileiras; i++) {
    int k;
    if (strcmp(fileiras[i].chave, chave)) continue;
    for (k = 0; k < fileiras[i].n && n < HOME_HERO_CAP; k++) {
      int idx = fileiraItemIndice(&fileiras[i], k);
      if (idx >= 0 && idx < cat_n() && !filmeVistoOculto(cat_item(idx))) out[n++] = idx;
    }
    break;
  }
  if (!n) {
    for (i = 0; i < cat_n_fileiras(); i++) {
      const CatFileira *cf = cat_fileira(i);
      int k;
      if (!cf || strcmp(cf->chave, chave)) continue;
      for (k = 0; k < cf->n && n < HOME_HERO_CAP; k++)
        if (cf->ini + k >= 0 && cf->ini + k < cat_n() &&
            !filmeVistoOculto(cat_item(cf->ini + k))) out[n++] = cf->ini + k;
      break;
    }
  }
  return n;
}

static void heroDoCatalogo(const char *chave) {
  int i;
  for (i = 0; i < cat_n_fileiras(); i++) {
    const CatFileira *cf = cat_fileira(i);
    int k;
    if (!cf || strcmp(cf->chave, chave)) continue;
    for (k = 0; k < cf->n && heroSetN < HOME_HERO_CAP; k++)
      if (cf->ini + k >= 0 && cf->ini + k < cat_n() &&
          !filmeVistoOculto(cat_item(cf->ini + k))) heroSet[heroSetN++] = cf->ini + k;
    break;
  }
}

static void heroMontarSetBase(void) {
  const char *fonte = fil_hero_fonte();
  int total = nAcervoHero();
  int i;
  heroSetN = 0;
  if (fonte[0] == '*' && !fonte[1]) {
    // Draw without repetition: shuffles the `total` indices by a partial Fisher-Yates, using only the first HOME_HERO_CAP steps.
    int n = total < HOME_HERO_CAP ? total : HOME_HERO_CAP;
    static int baralho[512];
    int m = total < (int)(sizeof baralho / sizeof *baralho)
          ? total : (int)(sizeof baralho / sizeof *baralho);
    unsigned x = heroSemente ? heroSemente : (heroSemente = (unsigned)SDL_GetTicks() | 1u);
    int candidatos = 0;
    for (i = 0; i < m; i++)
      if (!filmeVistoOculto(cat_item(i))) baralho[candidatos++] = i;
    m = candidatos;
    if (n > m) n = m;
    for (i = 0; i < n && i < m; i++) {
      int j;
      x = x * 1103515245u + 12345u;
      j = i + (int)((x >> 16) % (unsigned)(m - i));
      { int t = baralho[i]; baralho[i] = baralho[j]; baralho[j] = t; }
      heroSet[heroSetN++] = baralho[i];
    }
    return;
  }
  if (fonte[0]) {
    // Home: with a SECOND source, the two rows alternate (A1 B1 A2 B2...).
    const char *fonte2 = fil_hero_fonte2();
    if (fonte2[0]) {
      static int la[HOME_HERO_CAP], lb[HOME_HERO_CAP];
      int na = heroDaFileira(fonte, la), nb = heroDaFileira(fonte2, lb), ia = 0, ib = 0;
      while ((ia < na || ib < nb) && heroSetN < HOME_HERO_CAP) {
        int k, idx, rep = 0;
        if (ia < na) {
          idx = la[ia++];
          for (k = 0; k < heroSetN; k++) if (heroSet[k] == idx) { rep = 1; break; }
          if (!rep) heroSet[heroSetN++] = idx;
        }
        rep = 0;
        if (ib < nb && heroSetN < HOME_HERO_CAP) {
          idx = lb[ib++];
          for (k = 0; k < heroSetN; k++) if (heroSet[k] == idx) { rep = 1; break; }
          if (!rep) heroSet[heroSetN++] = idx;
        }
      }
      if (heroSetN) return;
    }
    // CHOSEN ROW. Its absence does not erase the choice: the add-on may come back, and until then the highlight falls back to automatic. That is the behaviour of someone who never chose anything, not an error state.
    for (i = 0; i < nFileiras; i++) {
      if (strcmp(fileiras[i].chave, fonte)) continue;
      { int k;
        for (k = 0; k < fileiras[i].n && heroSetN < HOME_HERO_CAP; k++) {
          int idx = fileiraItemIndice(&fileiras[i], k);
          if (idx >= 0 && idx < cat_n()) heroSet[heroSetN++] = idx;
        } }
      break;
    }
    // #327: the chosen row may not be DRAWN (catalogue inside a collection folder, or outside the Home): discovery fetches it only to feed the highlight. Its titles are in the published catalogue.
    if (!heroSetN) heroDoCatalogo(fonte);
    if (heroSetN) return;
  }
  // Casa (05/12/2026): automatic hero = Scout picks when they are ready.
  if (!fonte[0]) {
    heroDoCatalogo("scout");
    if (heroSetN) return;
  }
  for (i = 0; i < total && heroSetN < HOME_HERO_CAP; i++)
    if (!filmeVistoOculto(cat_item(i))) heroSet[heroSetN++] = i;
}

// Casa (07/12/2026): on the Movies and Series tabs the hero shows only titles of that kind.
// If the chosen source has none, it falls back to the catalog's titles of that kind; if the
// catalog has none either, it keeps the unfiltered set rather than an empty hero.
// Casa (2026-12-15): a hero title needs a wide picture AND a logo. Titles of some rows (the owner saw "Pop") have
// neither and the hero showed a grey card with plain text. They are left out; if that empties the set (art still
// arriving) the set stays as it was, and heroSetGarantir rebuilds it when the items are enriched.
// Casa (2026-12-15, later): the owner asked for both (wide picture AND logo), so both stay required. The hero used to
// end up with ONE title because the backdrops found for shallow items were thrown away (fixed in cat_completar_basico)
// and only 10 candidates were looked at: now up to HOME_HERO_CAP candidates are gathered and enriched, the ones with
// art are kept, and the list in use is cut to HOME_HERO_LISTA.
static int heroTemArte(const CatItem *it) {
  return it && it->logo[0] &&
         ((it->backdrop[0] && strcmp(it->backdrop, it->poster)) || it->backdropCatalogo[0] ||
          it->backdropTmdb[0] || it->backdropTrakt[0]);
}
// Casa (2026-12-19): same title under two catalogue indices (each row has its own copy of the item).
static int heroMesmoTitulo(const CatItem *a, const CatItem *b) {
  return a && b && a != b && a->imdb[0] && !strcmp(a->imdb, b->imdb) && !strcmp(a->tipo, b->tipo);
}
static int heroTitRepetido(const int *set, int n, int idx) {
  const CatItem *it = cat_item(idx);
  int k;
  for (k = 0; k < n; k++) if (set[k] == idx || heroMesmoTitulo(cat_item(set[k]), it)) return 1;
  return 0;
}
static int heroBase[HOME_HERO_CAP], heroBaseN;   // the set before heroFiltrarArte: what the plot/logo fetch works on
static void heroFiltrarArte(const char *tipo) {
  int i, k, w = 0, lim = HOME_HERO_LISTA;
  memcpy(heroBase, heroSet, sizeof(int) * (size_t)heroSetN); heroBaseN = heroSetN;
  // Casa (2026-12-15): the title on screen stays in the set even without art yet, so a rebuild (logos arriving,
  // every 3 s at most) never swaps the hero under the viewer's eyes or makes the "1 / N" counter jump; it leaves
  // the set at the next rebuild after the hero has moved on.
  // Review fix: the title on screen first claims its slot, so the cut to `lim` can never drop it.
  // Casa (2026-12-19): one entry per TITLE, not per catalogue index. Every row keeps its own copy of a title, so a
  // show present in several rows (an Italian show in three rows) entered the set several times;
  // early on, when it was among the few with art, the carousel slid from that show to itself (owner, Mi Box).
  { int temAtual = 0;
    const CatItem *atual = NULL;
    for (i = 0; i < heroSetN; i++) if (heroSet[i] == heroAtual) { temAtual = 1; break; }
    if (temAtual) atual = cat_item(heroAtual);
    for (i = 0; i < heroSetN && w < lim; i++) {
      if (heroSet[i] == heroAtual) { heroSet[w++] = heroSet[i]; temAtual = 0; continue; }
      if (heroTitRepetido(heroSet, w, heroSet[i]) ||
          (atual && heroMesmoTitulo(atual, cat_item(heroSet[i])))) continue;
      if (heroTemArte(cat_item(heroSet[i])) && w < lim - temAtual) heroSet[w++] = heroSet[i];
    } }
  // Casa (2026-12-15): fewer than half the list has art (the source's titles are still bare): top it up with other
  // catalog titles that already have a logo and a backdrop, of the tab's kind, so the hero is never down to one.
  if (w < lim / 2) {
    int total = nAcervoHero();
    for (i = 0; i < total && w < lim; i++) {
      const CatItem *it = cat_item(i);
      int rep = 0;
      if (!heroTemArte(it) || filmeVistoOculto(it) || (tipo && strcmp(it->tipo, tipo))) continue;
      for (k = 0; k < w; k++) if (heroSet[k] == i || heroMesmoTitulo(cat_item(heroSet[k]), it)) { rep = 1; break; }
      if (!rep) heroSet[w++] = i;
    }
  }
  // Casa (2026-12-15): logged when the count changes, so a hero stuck on few titles shows why.
  { static int ultBase = -1, ultW = -1;
    if (ultBase != heroBaseN || ultW != w) {
      ultBase = heroBaseN; ultW = w;
      printf("[hero] set: %d titles with logo and backdrop (%d candidates)\n", w, heroBaseN);
      fflush(stdout);
    } }
  if (w) heroSetN = w;
  else if (heroSetN > lim) heroSetN = lim;   // nothing has art yet: heroAtual is not in the set either (else w > 0)
}
static void heroMontarSet(void) {
  int filtro = homeFiltroTipo(), i, w = 0, total;
  const char *tipo = filtro == 1 ? "movie" : "series";
  heroMontarSetBase();
  if (!filtro) { heroFiltrarArte(NULL); return; }
  for (i = 0; i < heroSetN; i++) {
    const CatItem *it = cat_item(heroSet[i]);
    if (it && !strcmp(it->tipo, tipo)) heroSet[w++] = heroSet[i];
  }
  if (w) { heroSetN = w; heroFiltrarArte(tipo); return; }
  total = nAcervoHero();
  for (i = 0; i < total && w < HOME_HERO_CAP; i++) {
    const CatItem *it = cat_item(i);
    if (it && !strcmp(it->tipo, tipo) && !filmeVistoOculto(it)) heroSet[w++] = i;
  }
  if (w) heroSetN = w;
  else heroMontarSetBase();
  heroFiltrarArte(tipo);
}

static void heroSetGarantir(void) {
  unsigned fr = fil_revisao();
  int ocultar = ajustes_ocultar_filmes_vistos();
  // Casa (2026-12-15): also rebuilt when items are enriched, so a title whose logo or backdrop arrives late joins
  // (heroFiltrarArte). Item changes come in bursts (progress, cast, art), so for those alone at most every 3 s.
  static Uint32 heroSetItensEm;
  unsigned ir = cat_revisao_itens();
  int cn = cat_n(), nf = nFileiras;
  if (heroSetRev && fr == heroSetFilRev && cn == heroSetCat && nf == heroSetNFil &&
      ocultar == heroSetOcultaVistos && homeFiltroTipo() == heroSetFiltro &&
      (ir == heroSetItensRev || SDL_GetTicks() - heroSetItensEm < 3000u))
    return;
  heroSetItensEm = SDL_GetTicks();
  int filtroMudou = heroSetRev && heroSetFiltro != homeFiltroTipo();
  heroSetFiltro = homeFiltroTipo();
  heroSetOcultaVistos = ocultar; heroSetItensRev = ir;
  heroSetFilRev = fr; heroSetCat = cn; heroSetNFil = nf; heroSetRev = 1;
  heroMontarSet();
  // Casa (07/12/2026): on a tab change the hero starts again from the first title of the new
  // set, like the realignment in the drawing does. Any swap, slide or drag still running
  // belongs to the other tab, so it is dropped rather than finished.
  if (filtroMudou && heroSetN) {
    heroAtual = heroAnterior = heroPendente = heroSet[0];
    heroDesejado = -1;
    heroDirDesejado = heroDeslizaDir = 0;
    heroDesliza = 1.0f; nuvOff = nuvVel = 0.0f; nuvCtxFil = nuvDesFil = -1;
    heroSai = 0.0f; heroEntra = 1.0f;
#ifdef NV_TOUCH_UI
    memset(&toqueHero, 0, sizeof toqueHero);
#endif
  }
  // The candidates are already known: it completes in the background the synopsis of those that came in shallow (the Trakt list), before the carousel reaches them.
  // Casa (2026-12-15): on the set BEFORE the art filter (that fetch also brings the logos), and only when it changed,
  // now that the set is rebuilt on item changes too.
  { static int ant[HOME_HERO_CAP], antN = -1;
    if (antN != heroBaseN || memcmp(ant, heroBase, sizeof(int) * (size_t)heroBaseN)) {
      memcpy(ant, heroBase, sizeof(int) * (size_t)heroBaseN); antN = heroBaseN;
      desc_sinopse_hero(heroBase, heroBaseN);
    } }
}

// Quantos titulos o destaque oferece.
static int heroNLista(void) {
  heroSetGarantir();
  return heroSetN;
}

// Position of the title `idx` (catalogue index) within the set, or -1.
static int heroPosDe(int idx) {
  int i;
  heroSetGarantir();
  for (i = 0; i < heroSetN; i++) if (heroSet[i] == idx) return i;
  return -1;
}
// The catalogue index at position `pos`, or -1.
static int heroIdxEm(int pos) {
  heroSetGarantir();
  return (pos >= 0 && pos < heroSetN) ? heroSet[pos] : -1;
}
// The index the arrow moves. `heroAtual` only changes when the new art is ready (see the switch in desenhaHero), so it does NOT serve as the starting point for the next step: two quick taps to the right would go back to the same title. The intent lives in `heroDesejado`, which changes on the tap.
static int heroIntencao(void) {
  return heroDesejado >= 0 ? heroDesejado : heroAtual;
}
// Casa (2026-12-15): the focus is on "Continue watching". The hero used to hide synopsis and buttons here;
// the owner wants the episode and its plot up there (heroSinopseEpisodio).
static int nuvNaContinua(void) {
  return nuvCompacto() && !focoHero && foco.fileira >= 0 && foco.fileira < nFileiras &&
         (fileiras[foco.fileira].tipo == FILEIRA_CONTINUE || fileiras[foco.fileira].tipo == FILEIRA_RETORNO);
}
// With "Highlight follows Continue watching" off (ajustes_hero_cw) the hero stays on its own title, dimmed.
static int nuvFilaContinua(void) { return nuvNaContinua() && !ajustes_hero_cw(); }
// Which way the cards travel to reach (fil, col): right for the next card, the rows below and the rows seen
// from the list; left for the opposite.
static int nuvDirecao(int fil, int col) {
  if (fil < 0) return nuvCtxFil < 0 ? 1 : -1;
  if (nuvCtxFil < 0) return 1;
  if (fil != nuvCtxFil) return fil > nuvCtxFil ? 1 : -1;
  return col >= nuvCtxCol ? 1 : -1;
}
static int nuvContiguo(int fil, int col) {
  if (fil < 0) return nuvCtxFil < 0;
  return fil == nuvCtxFil && (col - nuvCtxCol == 1 || col - nuvCtxCol == -1);
}
// The title `passo` cards away from the hero, in its list or in its row; -1 when there is none.
static int nuvVizinho(int passo) {
  if (nuvCtxFil < 0) {
    int n = heroNLista(), pos = heroPosDe(heroAtual);
    if (pos < 0 || n < 2) return -1;
    pos = (((pos + passo) % n) + n) % n;
    return heroIdxEm(pos);
  }
  if (nuvCtxFil >= nFileiras || nuvCtxCol < 0 || nuvCtxCol >= fileiras[nuvCtxFil].n ||
      fileiraItemIndice(&fileiras[nuvCtxFil], nuvCtxCol) != heroAtual) return -1;
  { int c = nuvCtxCol + passo;
    return c < 0 || c >= fileiras[nuvCtxFil].n ? -1 : fileiraItemIndice(&fileiras[nuvCtxFil], c); }
}
static void nuvContextoPasso(float dt, int reduzido) {
  const int cw = nuvFilaContinua(), parado = heroDesejado < 0 && heroPendente == heroAtual;
  const int cartao = !focoHero && !cw && foco.fileira >= 0 && foco.fileira < nFileiras;
  int fil = nuvCtxFil, col = nuvCtxCol, quer = 1;
  float k = (dt > 1.0f / 30.0f ? 1.0f / 30.0f : dt) * 1000.0f;
  if (focoHero || cw) fil = -1;
  else if (cartao && fileiras[foco.fileira].tipo == FILEIRA_CATALOGOS) quer = 0;   // the collection's cards take over
  else if (cartao && foco.coluna < fileiras[foco.fileira].n) { fil = foco.fileira; col = foco.coluna; }
  if (quer && !parado) quer = nuvContiguo(fil, col);
  else if (quer && (fil != nuvCtxFil || (fil >= 0 && col != nuvCtxCol))) {
    // The same title from another place: only the cards beside it change, once out of sight.
    if (nuvVizA <= 0.0f || reduzido) { nuvCtxFil = fil; nuvCtxCol = col; }
    quer = 0;
  }
  if (nuvSaltoA > 0.0f) quer = 0;
  if (heroDesliza >= 1.0f) nuvSaltoA = 0.0f;
  nuvVizA = reduzido ? (float)quer : anim_clamp(nuvVizA + (quer ? k / NV_NUV2_FADE_MS : -k / 200.0f), 0.0f, 1.0f);
  nuvListaA = reduzido ? (float)(fil < 0) :
              anim_clamp(nuvListaA + (fil < 0 ? k : -k) / NV_NUV2_FADE_MS, 0.0f, 1.0f);
  nuvEscuro = reduzido ? (float)cw : anim_clamp(nuvEscuro + (cw ? k : -k) / NV_NUV2_FADE_MS, 0.0f, 1.0f);
  nuvDicaA = reduzido ? (float)!focoHero : anim_clamp(nuvDicaA + (focoHero ? -k : k) / NV_NUV2_FADE_MS, 0.0f, 1.0f);
}

// A title's art can never be filled by an equivalent position in another vector. The catalogue arrives in batches, and the order of the package's backdrops has no stable relation to the order of the network's items. Returning only the art that belongs to the item itself leaves the state explicitly without art, instead of silently swapping identity.
static const char *arteDoItem(const CatItem *item, int *ehPoster) {
  if (ehPoster) *ehPoster = 0;
  if (!item) return NULL;
  if (item->backdrop[0]) return item->backdrop;
  if (item->poster[0]) {
    if (ehPoster) *ehPoster = 1;
    return item->poster;
  }
  return NULL;
}

// A poster is a good editorial reserve, but it must not be cover-stretched into a 16:9 hero, because that cuts exactly the face and the title. It stays contained on the right side, with the same vignette as the hero, and the rest of the composition remains available for the copy of the title.
// Parameters of GFX_VITRINE (Padrao and Dinamica), set by desenhaHero before drawing the art. Module globals and not arguments, because the art leaves by three paths (the one that enters, the one that leaves, the poster) and all of them read the same.
static float vitVeu = 0.9f, vitAncora = 0.5f, vitDissolve = 0.0f, vitRaio = 0.0f;
// Where the lower veil begins, 0..1 of the art's height (0 = the shader's default).
static float vitVeuIni = 0.0f;
// #232 (re-report of #177): "Desfocar proximo episodio" only applied to the card at the end of the player. The home highlight (arte_hero_do_item) requests the STILL of the episode of whoever is "a seguir" and drew it sharp: ajustes_cw_desfocar_proximo had no caller. Here: a series item with no progress that is the next episode of a series, drawn with the episode's still (never the title's art, which delivers nothing), with the setting on.
int home_proximo_desfocar(const CatItem *ci, const char *arte) {
  const char *still;
  if (!ci || !arte || !arte[0] || !ajustes_cw_desfocar_proximo() || !ajustes_cw_ligado()) return 0;
  if (strcmp(ci->tipo, "series") || ci->progresso != 0) return 0;
  if (!(trakt_e_a_seguir(ci->imdb) || simkl_e_a_seguir(ci->imdb) || floppy_e_a_seguir(ci->imdb) || cwo_conta_a_seguir(ci->imdb))) return 0;
  still = artehero_url_episodio(ci);
  return still && !strcmp(still, arte);
}

// `desl` = sideways slide as a fraction of r.w (slid switch); 0 = in place. The screen art moves INSIDE the rectangle through the shader, with the ramps fixed; the poster (which does not fill the rectangle) moves the whole rect, and the caller crops it to r.
static int desenhaArteHero(GfxRect r, GfxModo modo, const CatItem *item,
                           const char *path, float alpha, float desl) {
  int ehPoster = 0;
  // `path` WINS (22/09). Here it was `item ? arteDoItem(item) : path`, and arteDoItem
  // returns the raw item->backdrop: what arte_hero_do_item chose (the source from
  // Settings, the episode's still, the `original` from Alta) was requested from the
  // cache and decoded, but what reached the screen was always the catalog's backdrop.
  // MEASURED in tests/heroarte_shot.sh with a temporary printf: arteA =
  // nuvio.invalid/arte/tmdb/w1280/tt0468569, tAtu = 41 (texture ready), and in the
  // capture the metahub background. This line is the highlight's "the settings to
  // choose the source of the arts is not working". Identity stays guaranteed: `path`
  // comes from arte_por_identidade with the SAME index as `item`; arteDoItem stays for
  // when there is no path.
  const char *arte = (path && path[0]) ? path
                   : item ? arteDoItem(item, &ehPoster) : NULL;
  GLuint tex;
  if (item && path && path[0] && item->poster[0] && !strcmp(path, item->poster))
    ehPoster = 1;
  if (!arte || !arte[0]) return 0;
  if (alpha <= 0.004f) return 1;   // invisivel: nem o quad de tela cheia
  tex = tex_obter_hero(arte);
  if (!tex) return 0;
  if (home_proximo_desfocar(item, arte)) {
    tex = gfx_desfocado(tex, arte);   // copy 96x54; without it, nothing (never the sharp still)
    if (!tex) return 0;
  }
  gfx_tex_aspect_atual = tex_aspecto(arte);
  gfx_desliza_atual = ehPoster ? 0.0f : desl;
  if (!ehPoster && modo == GFX_VITRINE) {
    gfx_rect(r, tex, modo, vitVeu, vitAncora, vitDissolve, vitRaio, vitVeuIni, 0, 0, alpha);
  } else if (!ehPoster) {
    gfx_rect(r, tex, modo, 0, 0, 0, 0, 0, 0, 0, alpha);
  } else {
    r.x += desl * r.w;
    float ap = gfx_tex_aspect_atual > 0.05f ? gfx_tex_aspect_atual : (2.0f / 3.0f);
    float h = r.h, w = h * ap, limite = r.w * 0.42f;
    if (w > limite) { w = limite; h = w / ap; }
    GfxRect poster = { r.x + r.w - w, r.y + (r.h - h) * 0.5f, w, h };
    gfx_rect(poster, tex, GFX_HERO, 0, 0, 0, 0, 0, 0, 0, alpha);
  }
  gfx_tex_aspect_atual = 0.0f;
  gfx_desliza_atual = 0.0f;
  return 1;
}

// `esperando` separates TWO THINGS THAT ARE NOT THE SAME, and the difference was born
// with the NV_HERO_ESPERA_MS ceiling: once the deadline passes, the hero swaps without
// the art, and the art is ON ITS WAY. Saying "Arte indisponível" there would swap one
// lie (the previous title's art) for another (the art does not exist). Without the
// ceiling there was only the case of an art that really does not exist, and that is
// why the phrase was a single one.
// A title's art is FLAT (not a poster), for gfx_hero_camadas: the same decision as
// desenhaArteHero. It returns the texture's proportion in *asp. It does NOT request the
// texture from the cache (the caller already has it): one extra request per frame
// changed the cache order and, with it, the frame in which each art arrives.
static int heroArtePlana(const CatItem *item, const char *path, float *asp) {
  int ehPoster = 0;
  const char *arte = (path && path[0]) ? path
                   : item ? arteDoItem(item, &ehPoster) : NULL;
  if (item && path && path[0] && item->poster[0] && !strcmp(path, item->poster))
    ehPoster = 1;
  if (!arte || !arte[0] || ehPoster) return 0;
  if (home_proximo_desfocar(item, arte)) return 0;   // camadas usa a textura nitida
  *asp = tex_aspecto(arte);
  return 1;
}

static void desenhaPlaceholderHero(GfxRect r, const CatItem *item, float alpha,
                                   int esperando) {
  GfxRect bloco = { r.x + r.w * 0.58f, r.y + 32.0f,
                    r.w * 0.34f, r.h - 64.0f };
  // ON ITS WAY, NOTHING (#164). The "Carregando arte…" block came in at every focus
  // change in which the art passed the deadline. On the Samsung, decoding a highlight
  // art takes 300-900 ms, so that was almost every change, and the block appearing and
  // disappearing read as a flicker. What #21 requires still holds: the PREVIOUS title's
  // art has already left (heroSai), nothing false stays on screen. There is only no
  // longer a card on top of the void; the new art comes in when it arrives.
  // "Arte indisponível" (a title with no art at all) is still drawn.
  if (esperando) return;
  gfx_cor(bloco, 0.035f, 0.075f, 0.082f, 0.098f, alpha * 0.92f);
  { TxtLinha t = txt_linha(TXT_HERO_META,
                            esperando ? "Carregando arte…" : "Arte indisponível",
                            185, 191, 204, 255);
    txt_desenhar_alpha(t, bloco.x + 28.0f,
                       bloco.y + bloco.h * 0.5f - t.h * 0.5f,
                       alpha); }
  if (item && item->titulo[0]) {
    TxtLinha t = txt_linha_corta(TXT_CAPTION, item->titulo,
                                 211, 216, 226, 255, bloco.w - 56.0f);
    txt_desenhar_alpha(t, bloco.x + 28.0f,
                       bloco.y + bloco.h * 0.5f + 20.0f, alpha * 0.76f);
  }
}

static void desenhaArteAusente(GfxRect r, float raio, const CatItem *item,
                               float alpha) {
  gfx_cor(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
          NV_COR_ESQUELETO_B, alpha);
  TxtLinha estado = txt_linha_corta(TXT_CAPTION, "Arte indisponível",
                                    184, 188, 198, 255, r.w - 32.0f);
  float centro = r.y + r.h * 0.5f;
  txt_desenhar_alpha(estado, r.x + (r.w - estado.w) * 0.5f,
                     centro - estado.h * 0.5f - (item && item->titulo[0] ? 8.0f : 0.0f),
                     alpha * 0.9f);
  if (item && item->titulo[0]) {
    TxtLinha nome = txt_linha_corta(TXT_MINI, item->titulo,
                                    160, 165, 178, 255, r.w - 32.0f);
    txt_desenhar_alpha(nome, r.x + (r.w - nome.w) * 0.5f,
                       centro + 12.0f, alpha * 0.78f);
  }
}

// LOADING CARD: the same surface as the skeleton, with the light passing over it
// (gfx_esqueleto) and only the title's name, without the unavailable warning, which
// would read as broken something that is still on its way.
// Casa (2026-12-18): a poster seen before waits in its own muted colour (cartazcor), not the grey.
static void corDeEspera(const char *caminho, float rgb[3]) {
  if (!caminho || !cartazcor_obter(caminho, rgb)) {
    rgb[0] = NV_COR_ESQUELETO_R; rgb[1] = NV_COR_ESQUELETO_G; rgb[2] = NV_COR_ESQUELETO_B;
  }
}
// Casa (2026-12-18): cards drawn waiting for their art in this frame (the "grey" meter, logged in homeEspia).
static int cinzaQuadro;
// Casa (2026-12-18): what the last frame waited for, kept for the warm-up behind the profile choice (home_aquecer):
// cards drawn as a colour block, and whether the hero's art or logo was still on its way (-1 = no frame measured yet).
static int cinzaUltimo = -1, heroEsperaQuadro;
static void desenhaCarregando(GfxRect r, float raio, const CatItem *item, const char *caminho) {
  float rgb[3];
  cinzaQuadro++;
  corDeEspera(caminho, rgb);
  gfx_esqueleto(r, raio, rgb[0], rgb[1], rgb[2], 1.0f);
  // Casa (2026-12-18): no name while loading (Mi Box: rows read as a list of grey labels scrolling fast). The colour
  // and the passing light say "on its way"; the name stays for art that really failed (desenhaArteAusente).
  (void)item;
}

// Format choice for cards. The helper arteDoItem above reports whether it had to use
// the poster as a fallback; here the card's visual order stays explicit.
// CARD ART. The url the catalog stores has already been sized for it: going up to the
// large version here would mean downloading 3840 px to draw 419.
static const char *arte_por_formato(const CatItem *item, int deitado) {
  if (!item) return NULL;
  // Landscape is the stored url (w1280 on TMDB, 1920 on metahub), the SAME file that the
  // hero and the details will promote (artehero_url): one download per title. The scaled
  // decode (jpegrapido.c) keeps the card cheap. THE SOURCE CHOSEN IN SETTINGS APPLIES
  // HERE TOO (22/09): before, the card read the raw item->backdrop, and "Background do hero"
  // never reached it. It is read every frame, so changing the setting changes the card
  // when you return to home, without a restart.
  if (deitado) {
    const char *b = artehero_url_card_fonte(item, ajustes_hero_fonte(),
                                            ajustes_hero_arte_diferente());
    // STANDING ART ON A LANDSCAPE CARD: some add-ons (the "AI for you" on the C9, 29/09)
    // send the poster in place of the background, and it came out as a narrow strip in the
    // middle of the dark card. Measured on the already decoded file: taller than wide =
    // poster; metahub builds the background from IMDb.
    if (b) { float ap = tex_aspecto(b);
      if (ap > 0.0f && ap < 1.0f) { const char *m = artehero_url_metahub_fundo(item);
        if (m) return m; } }
    return posterprov_card_formato(item->origem, item->imdb, item->tmdb, item->tipo,
                                   b ? b : (item->poster[0] ? item->poster : NULL), 1);
  }
  // CUSTOM POSTER (posterprov.h): only the portrait poster of a card. Off (default), or
  // without an id that the provider understands, it returns item->poster as it came.
  { const char *p = posterprov_card_addon(item->origem, item->imdb, item->tmdb, item->tipo, item->poster);
    // Wide image in a portrait card (Top X with the printed rank): the real poster (artehero_poster_vertical).
    p = artehero_poster_vertical(item, p, p && p[0] ? tex_aspecto(p) : 0.0f);
    if (p && p[0]) return p; }
  return item->backdrop[0] ? item->backdrop : NULL;
}

// FULL SCREEN ART, which is another question: the highlight draws 1920, and so it asks
// for the large version of the same art (artehero.h).
//
// EPISODE FIRST. An item of a series in "Continuar assistindo" is an episode, and its still
// is the only image that says where the person stopped. The series art is the same for
// all ten seasons. Not every episode has a still (the TV log already showed a 404), so
// the choice is made with tex_falhou: while it is not known, the still is requested;
// when the cache says it does not come, it falls back to the title's art, once and
// without flicker.
static const char *arte_hero_do_item(const CatItem *item) {
  int fonte = ajustes_hero_fonte();
  int diferente = ajustes_hero_arte_diferente();
  // THE ART CHOSEN BY HAND (#142) BEATS THE EPISODE'S STILL: whoever picked the photo on
  // the "Trocar arte" screen wants to see it on the highlight, and the still is an
  // automatic rule. Empty table = a NULL return, nothing more in the frame.
  { const char *esc = artehero_url_escolhida(item); if (esc) return esc; }
  // When choosing a source, the user is asking for the title's art, not the automatic
  // episode still. Automatic keeps the previous behaviour, including the still of Continue
  // watching. The choice between source, card and "other art" lives in
  // artehero_url_destaque, which the details screen also uses: both have to agree, or
  // opening the title would swap the photo.
  if (fonte > 0) return artehero_url_destaque(item, fonte, diferente);
  const char *ep = artehero_url_episodio(item);
  // STILL PEQUENO NAO VAI AO DESTAQUE (#85, pokazideia: "backdrop pixelado
  // em alguns titulos de Continuar assistindo"). O metahub serve o still no
  // tamanho que a fonte tiver, e para varios episodios isso e 400 px — a
  // 1920 vira mosaico. Abaixo de 900 px de origem, o fundo do titulo.
  // Casa (05/12/2026): full screen needs a real Full HD still. A w1280 request
  // always comes back 1280 wide, and some originals are 1280 frame grabs that
  // are already soft (Minerva - La scuola, letterboxed). Only an `original`
  // still of at least 1600 px goes to the hero; anything else uses the series
  // backdrop. Until it is decoded (w == 0) the still is still asked for.
  // A still found too small is remembered by hash, so it does not flash again
  // after a cache eviction resets its width to unknown.
  if (ep && !tex_falhou(ep) && strstr(ep, "/original.jpg")) {
    static unsigned long pequenos[32];
    static int nPequenos;
    unsigned long h = 5381;
    const char *c;
    int w, k;
    for (c = ep; *c; c++) h = h * 33u + (unsigned char)*c;
    for (k = 0; k < 32; k++) if (pequenos[k] == h) break;
    if (k == 32) {
      w = tex_largura_fonte(ep);
      if (w == 0 || w >= 1600) return ep;
      pequenos[nPequenos++ % 32] = h;
    }
  }
  return artehero_url_destaque(item, 0, diferente);
}

// `cat_item()` wraps for screens that walk circular lists. The home cannot use that
// contract to resolve art: a stale index becomes an absence, never another title.
static const CatItem *cat_item_exato(int i) {
  int n = cat_n();
  if (i < 0 || i >= n) return NULL;
  return cat_item(i);
}

// The art/ folder is a reserve collection only in the no-catalog mode. When the network
// has published items, no generic file may take the place of another title.
// `deitado` 2 means FULL SCREEN (the highlight). 1 is the landscape card.
// `deitado`: 0 = standing poster, 1 = landscape, 2 = highlight (full screen), 3 = "Continue
// watching" card (landscape, with the episode's still when "Miniatura do episodio"
// (useEpisodeThumbnailsInCw) is on). The 3 comes from the Shield report (test 318.3): the
// setting existed with no caller, and the card always showed the series' background. A
// still that the cache knows does not come (404 from metahub) falls back to the title's
// art, as on the highlight.
static const char *arte_card_retomada(const CatItem *item) {
  if (item && ajustes_cw_thumb_episodio() && !strcmp(item->tipo, "series")) {
    CatItem copia = *item;
    ProxSugestao prox;
    const char *ep;
    // Match continuar_desenhar: a completed card advertises the next episode.
    if (item->progresso >= ajustes_cw_concluido()) {
      int idx = cat_indice_titulo(item->imdb, cat_indice_por_imdb(item->imdb));
      if (idx >= 0 && prox_seguinte(item, cat_episodio(idx, 0), cat_n_episodios(idx),
                                  ajustes_cw_concluido(), (long long)time(NULL) * 1000LL, &prox)) {
        copia.temporada = prox.temporada;
        copia.episodio = prox.episodio;
      }
    }
    ep = artehero_url_episodio(&copia);
    if (ep && !tex_falhou(ep))
      return posterprov_card_formato(item->origem, item->imdb, item->tmdb, item->tipo, ep, 1);
  }
  return arte_por_formato(item, 1);
}
static const char *arte_por_identidade(int indice, int deitado) {
  const CatItem *item = cat_item_exato(indice);
  const char *arte = (deitado == 2) ? arte_hero_do_item(item)
                   : (deitado == 3) ? arte_card_retomada(item)
                                    : arte_por_formato(item, deitado);
  if (arte) return arte;
  if (cat_n() == 0 && indice >= 0) {
    if (!deitado && indice < nPst) return pst[indice];
    if (indice < nBd) return bd[indice];
  }
  return NULL;
}

// ONE STEP OF THE HIGHLIGHT, with the arrow. It announces the wish the same way the
// automatic carousel does: the drawing still makes the swap effective, once the art is
// ready (or once the wait overruns). That way the gesture gets the same visual response
// the automatic swap already had, without a second path.
static void heroPasso(int d) {
  int n = heroNLista();
  // THE STEP IS BY POSITION INSIDE THE SET, and the art comes from the catalog index that
  // lives in it. With the source "chosen row" or "draw", the indices are not contiguous, and
  // adding 1 to the index would walk to a title that is not in the list, and the counter on
  // screen would stop matching the art.
  int pos = heroPosDe(heroIntencao());
  int alvo;
  if (pos < 0) pos = 0;
  alvo = heroIdxEm(pos + d);
  // Casa (2026-12-14): the compact carousel goes round: right on the last title is the first.
  if (alvo < 0 && n > 1 && nuvCompacto()) alvo = heroIdxEm(d > 0 ? 0 : n - 1);
  if (n <= 0 || alvo < 0) return;
  heroPendente = alvo;
  heroTempoInicio(alvo);
  // No rest: here the person SAID which title they want. The NV_HERO_REPOUSO_MS rest exists
  // for the focus that crosses a row, where each step is a path, not a destination.
  heroPendenteEm = SDL_GetTicks() - NV_HERO_REPOUSO_MS;
  if (heroDesejado != alvo) heroDesejadoEm = SDL_GetTicks();
  heroDesejado = alvo;
  heroDirDesejado = d > 0 ? 1 : -1;
  heroDirVDesejado = 0;
  nuvDesFil = -1;
  // The automatic carousel only counts again after the full interval: a swap on its own right
  // after the touch would read as "the TV ignored what I did".
  heroTrocaEm = SDL_GetTicks() + heroIntervaloMs();
  { const char *quente = arte_por_identidade(alvo, 2);
    if (quente) tex_arquivo(quente); }
}

// HOLD OK ON A CARD: the title's menu, and its row for "Estilo da fileira" (row style).
// Continuar assistindo, the Top 10 (stack or numeral) and the highlight keep their own visual
// and do not pass a key, and the menu offers no shape.
// A collection folder has no title: it opens only the row's menu.
static void abrirMenuCartaz(void) {
  const Fileira *s;
  if (focoHero || foco.fileira < 0 || foco.fileira >= nFileiras) {
    ctx_fileira(NULL, NULL);
    ctx_dispensar_retomar(0);
    ctx_abrir(heroAtual);
    return;
  }
  s = &fileiras[foco.fileira];
  if (s->tipo == FILEIRA_CATALOGOS) { ctx_abrir_fileira(s->chave, s->titulo); return; }
  // A CLOSED STACK is not a title (up to six in one card): like the collection folder, it
  // opens straight into the row's style.
  if (s->tipo == FILEIRA_TOP10 && s->stackN) { ctx_abrir_fileira(s->chave, s->titulo); return; }
  // THE RANKINGS TAKE "Estilo da fileira" since they became a choice (#201): they were left
  // out, and whoever chose numbered or stacked ranking in the menu had no way back through
  // it, only through Settings. Continuar assistindo stays out: its shape is the resume style
  // (Settings > Continuar).
  if (s->tipo == FILEIRA_CONTINUE || !strcmp(s->chave, "continue_watching"))
    ctx_fileira(NULL, NULL);
  else ctx_fileira(s->chave, s->titulo);
  // "Dispensar" only on the "Retomar agora" card (ctxmenu.h).
  ctx_dispensar_retomar(s->tipo == FILEIRA_RETORNO);
  ctx_abrir(fileiraItemIndice(s, foco.coluna));
}

// Casa (2026-12-15): OK on this row starts playing instead of opening the page (said also by the hero's hint).
static int okTocaNaFileira(const Fileira *fl) {
  return ajustes_cw_ok_toca() && strcmp(fl->chave, "upcoming_section") &&
         (fl->tipo == FILEIRA_CONTINUE || fl->tipo == FILEIRA_RETORNO ||
          !strcmp(fl->chave, "continue_watching"));
}
static int foco_pode_pressao_longa(void) {
  // On the highlight there is always a catalog title behind it, so the poster's menu applies
  // there as it does on a card.
  if (focoHero) return cat_n() > 0;
  if (foco.fileira < 0 || foco.fileira >= nFileiras) return 0;
  const Fileira *s = &fileiras[foco.fileira];
  // Collection folder: the menu is only the row's style one (ctx_abrir_fileira).
  if (s->tipo == FILEIRA_SOCIAL) return 0;
  // Closed stack: only the row's style, so only when it accepts a shape.
  if (s->tipo == FILEIRA_TOP10 && s->stackN)
    return fil_estilos(s->chave, NULL, NULL, FIL_TIPO_N) > 0;
  if (s->verTudo && foco.coluna == s->n) return 0;
  return foco.coluna >= 0 && foco.coluna < s->n;
}


static float alturaDe(TipoFileira t) {
  switch (t) {
    case FILEIRA_POSTER:
      return layoutHome() == HOME_LAYOUT_PADRAO
        ? escalaCartazPadrao() * NV_PAD_CARTAZ_H * gfx_poster_k()
        : escalaCartazNuv() * nuvCartazH() * gfx_poster_k();   // Casa (2026-12-18): fixed sizes
    case FILEIRA_CONTINUE: if (ajustes_home_opera()) return alturaDe(FILEIRA_POSTER);   // Casa (2026-12-18): operaCw
                           return ajustes_home_nuviofy() ? cwvMedida(CWV_AH) : NV_DESTAQUE_H * gfx_poster_k();
    case FILEIRA_DESTAQUE: return layoutHome() == HOME_LAYOUT_DINAMICA
                                ? NV_DIN_DEST_H * gfx_poster_k() : NV_DESTAQUE_EDITORIAL_H * gfx_poster_k();
    case FILEIRA_TOP10_NUM: if (nuvCartazFixo()) return nuvCartazH() * gfx_poster_k();   // Casa (2026-12-18)
                            return (NV_CARD_H * gfx_poster_k()) * escalaPosterTelefone();
    case FILEIRA_LINHA_TEMPO:
    case FILEIRA_FICHA:    return (NV_CARD_H * gfx_poster_k());
    case FILEIRA_PALCO:    return (NV_CARD_H * gfx_poster_k()) * NV_PALCO_ESC;
    case FILEIRA_POSTER_GRANDE: return (NV_POSTER_G_H * gfx_poster_k());
    case FILEIRA_HEROI_DIVIDIDO: return divArteH();
    case FILEIRA_REDONDA:  return (NV_REDONDA_D * gfx_poster_k());
    case FILEIRA_HEROI:    return homeLarguraUtil() * NV_HEROI_ASPECT;
    case FILEIRA_LARGA:    return NV_DIN_LARGA_H * gfx_poster_k();
    case FILEIRA_DESTAQUE_QUADRADO: return NV_DESTAQUE_QUADRADO_H * gfx_poster_k();
    case FILEIRA_COLECAO: return 270.0f * gfx_poster_k();
    case FILEIRA_SERVICO: return 203.0f * gfx_poster_k();
    case FILEIRA_SOCIAL:
      if (ajustes_amigos_estilo() != 5 && amigosfil_convite()) return (NV_DESTAQUE_H + 76.0f) * gfx_poster_k();
      switch (ajustes_amigos_estilo()) {
        case 0: return (NV_DESTAQUE_H + 76.0f) * gfx_poster_k();
        case 1: return 320.0f * gfx_poster_k();
        case 2: return 410.0f * gfx_poster_k();
        case 3: return 112.0f * gfx_poster_k();
        case 4: return 376.0f * gfx_poster_k();
        default: return 240.0f * gfx_poster_k();
      }
    case FILEIRA_RETORNO: return 178.0f * gfx_poster_k();
    case FILEIRA_TOP10: return 320.0f * gfx_poster_k();
    case FILEIRA_CATALOGOS: return 203.0f * gfx_poster_k();
    default:               if (cartazPadrao())
                             return escalaCartazPadrao() * (NV_PAD_CARTAZ_H * gfx_poster_k());
                           return escalaCartazNuv() *   // Casa (2026-12-18): fixed sizes
                             (ajustes_posteres_deitados() ? (NV_CARD_LAND_H * gfx_poster_k())
                                                          : (nuvCartazH() * gfx_poster_k()));
  }
}
// Casa (2026-12-18): "Titles under the posters" of the Nuviofy home (not Opera), owner: names under the cards
// never by default, "it does not thrill me". With Focused or All, the name takes ONE line of the body (25/500),
// Debrid Stream's grammar: 8 of top padding + 30 of line + 6 = 44 reserved under every row of standing posters;
// with Never, nothing. The block depends only on the setting, never on the focus: nothing moves when it arrives.
#define NV_NUV_TIT_H (NV_POSTER_COPY_PADT + NV_POSTER_COPY_LEAD_G + 6.0f)
// Casa (2026-12-18): the numbered Top 10 too, now that its posters follow the sizes: same poster, same name.
static int nuvTitulosPosteres(TipoFileira t) {
  return nuvTitProprios() && (t == FILEIRA_POSTER || t == FILEIRA_TOP10_NUM ||
                              (t == FILEIRA_NORMAL && !ajustes_posteres_deitados()));
}
static int temRotulo(TipoFileira t) {
  // The label below the poster only exists on the STANDING poster. On the landscape card the
  // web puts the caption INSIDE the frame (.home-poster-landscape-copy) and hides the block
  // outside it (.home-poster-card.is-landscape .home-poster-copy{display:none}).
  if (t == FILEIRA_HEROI_DIVIDIDO) return 1;   // ano e nota embaixo do poster
  if (t == FILEIRA_REDONDA) return 1;   // a person with no name below cannot be recognised
  if (nuvTitulosPosteres(t)) return ajustes_titulos_cartaz() != 0;   // Casa (2026-12-18)
  return ajustes_rotulos_poster() && (t == FILEIRA_POSTER ||
         (t == FILEIRA_NORMAL && !ajustes_posteres_deitados()));
}
// The common gap is 24px. Large editorial cards need 40px because they grow 6% when
// focused, and with a smaller gap they almost touch the neighbour.
static float gapDe(TipoFileira t) {
  // Space between titles (Settings): only the measured gap scales, never the xOffTipo.
  // Large cards grow 6% on focus, so their gap does not drop below 24.
  float f = ajustes_espaco_titulos();
  if (t == FILEIRA_HEROI_DIVIDIDO) return NV_CARD_GAP;
  if (cwNuv(t)) return cwvMedida(CWV_GAP) * f;   // Casa (2026-12-18): Opera takes the poster gap
  if (t == FILEIRA_DESTAQUE || t == FILEIRA_DESTAQUE_QUADRADO) {
    float g = NV_CARD_GAP_GRANDE * f;
    return g < NV_CARD_GAP ? NV_CARD_GAP : g;
  }
  return NV_CARD_GAP * f + (t == FILEIRA_TOP10_NUM ? xOffTipo(t) : 0.0f);
}
// Vertical step between rows. `.home-modern-landscape-posters` tightens the
// `--home-row-gap` from 32 to 24 (components.css:6473): the landscape row is shorter,
// and the breathing room of the standing poster would be left over in it.
static float fileiraGapBase(void);
static float fileiraGap(void) { return fileiraGapBase() * ajustes_espaco_fileiras(); }
static float fileiraGapBase(void) {
  // Padrao: the wide breathing room between sections of Nuvio's original home (~100 px from
  // the base of the cards to the next title, in the owner's capture). The background is flat,
  // and the empty space is what separates one row from the next.
  if (layoutHome() == HOME_LAYOUT_PADRAO) return NV_PAD_FILEIRA_GAP;
  // Dinamica: a single, tighter gap, to fit more rows around the middle one (layout.h,
  // NV_DIN_FILEIRA_GAP).
  if (layoutHome() == HOME_LAYOUT_DINAMICA) return NV_DIN_FILEIRA_GAP;
  if (ajustes_home_nuviofy()) return NV_NUV_FILEIRA_GAP;   // Casa (07/12/2026): mockup D
  return ajustes_posteres_deitados() ? NV_FILEIRA_GAP_LAND : NV_FILEIRA_GAP;
}
// Card radius, as a fraction of the smaller side (the shader's SDF is normalised). This is
// the ONLY number of the modern card that really comes from `posterCardCornerRadiusDp`:
// 12dp x 2 = 24px, checked on the running app. The width does NOT come from there (see the
// note in ajustes.h).
// THE DIVISOR IS THE HEIGHT, and this was checked in the shader, not deduced: in FS_SDF
// (gfx.c) the fragment does `p = (uv - 0.5) * vec2(asp, 1.0)` and
// `b = vec2(0.5*asp, 0.5) - r`, that is, the vertical half-extent is always 0.5 and `r` is
// measured against it. Dividing by the SMALLER SIDE, as was done here, only comes out right
// for a rectangle wider than tall. On a poster (portrait) the smaller side is the WIDTH, and
// asking for 24/width over a greater height asked for a much tighter corner than the 24 px
// the comment promised. The cap is half the measured WIDTH on the same scale, otherwise a
// rectangle wider than tall ends with a straight corner horizontally and a round one
// vertically.
static float raioDe(float w, float h) {
  if (h <= 0.0f) return NV_RAIO_CARD;
  { float r = ajustes_raio_poster_px() / h;
    float teto = 0.5f * w / h;
    if (r > 0.5f)  r = 0.5f;
    if (r > teto)  r = teto;
    return r; }
}

// --- Card depth (`cardDepth*`) ---------------------------------------------------
// The web does this with two pseudo-elements over the art: a shine on the TOP edge, with
// opacity `--card-depth-edge`, and a light, subtle band, `--card-depth-sheen`, crossing the
// upper part of the card. `--card-depth-coverage` thickens the edge band:
// `12 + round(18 * coverage)` px (layoutPreferences.js:181). They are the same three numbers
// as on the Settings screen.
// Information strip of the OPEN CARD: see the call. `esc` is the card's focus scale (the
// measures follow the card, not the screen).
// Home: returns the x where the strip starts (to the left of the last chip).
// Casa (2026-12-15): the row-trend chip (up/down N, or new in the list). Returns its width;
// draws it only with `desenha`. Shared by the open card's strip and the logo's corner.
#define NV_TEND_CHIP_H 38.0f
static float chipTendencia(int delta, int novo, float x, float y, float a, int desenha) {
  char rot[64];
  float cr, cg, cb;
  if (novo) { ajustes_acento(&cr, &cg, &cb); snprintf(rot, sizeof rot, "%s", i18n("Novo no ranking")); }
  else if (delta > 0) { cr = 0.30f; cg = 0.78f; cb = 0.45f; snprintf(rot, sizeof rot, "\xe2\x86\x91 %d", delta); }
  else { cr = 0.90f; cg = 0.36f; cb = 0.36f; snprintf(rot, sizeof rot, "\xe2\x86\x93 %d", -delta); }
  float lum = 0.2126f * cr + 0.7152f * cg + 0.0722f * cb;
  int c = lum > 0.55f ? 17 : 255;
  TxtLinha lt = txt_linha(TXT_G23B, rot, c, c, c, 255);
  float bw = lt.w + 26.0f;
  if (desenha) {
    gfx_cor((GfxRect){ x, y, bw, NV_TEND_CHIP_H }, 0.5f, cr, cg, cb, 0.94f * a);
    txt_desenhar_alpha(lt, x + 13.0f, y + (NV_TEND_CHIP_H - lt.h) * 0.5f, a);
  }
  return bw;
}

static float desenhaFaixaAberta(const CatItem *ci, int r, float px, float py,
                               float w, float h, float esc, float abre) {
  float pad = 34.0f * esc, ch = 34.0f * esc, gap = 10.0f * esc;
  float cx = px + w - pad, cy = py + h - pad - ch;
  float a = abre;
  int delta = 0, novo = 0, temTend;
  // VEIL ONLY ON THE LOWER HALF, where the strip lives. It was the GFX_VEU of the whole card
  // (base + left, from top to bottom): the open card is the largest drawing on the still home,
  // and on the C9 the row of large cards fell from 60 to 44 fps just from staying still on it
  // (29/09, clr=33 ms = GPU stuck). Same veil as the caption of the landscape poster: zero at
  // the top of the rectangle, radius converted to its height.
  //
  // THE RADIUS IS THE CARD'S (raioDe), not NV_RAIO_CARD: 0.055 of the height is 19 px on the
  // open card and the poster has 24, so the bottom corners of the veil went outside the curve
  // (MEASURED in homelayouts_shot, 01/10/2026: ~50 px darkened outside the card). It is the
  // same defect as #144 in Continuar assistindo.
  gfx_veu_base((GfxRect){ px, py, w, h }, raioDe(w, h), NV_ABERTA_VEU_F,
               NV_ABERTA_VEU_A * abre);
  temTend = (r >= 0 && r < nFileiras)
          ? tend_delta(fileiras[r].chave, ci->imdb, &delta, &novo) : 0;

  // From right to left, each chip returns the width it occupied.
  // 1. Trend.
  // Casa (2026-12-12): it said "New", beside the year: on a 1987 film it read as a mistake. The
  // chip is about the row (the title was not there last time), so it says that.
  // Casa (2026-12-15): the chip left the strip for the card's top right corner, a little larger (owner's
  // request). Beside the logo it landed in the middle of the card and looked misplaced (photo, 01:59).
  if (temTend && (novo || delta != 0)) {
    float bw = chipTendencia(delta, novo, 0.0f, 0.0f, 0.0f, 0);
    chipTendencia(delta, novo, px + w - pad * 0.7f - bw, py + pad * 0.7f, a, 1);
  }
  // 2. Classificacao etaria. Casa (2026-12-17): unless the age badge is turned off in Settings.
  if (ajustes_selo_idade() && ci->classificacao[0]) {
    TxtLinha l = txt_linha(TXT_CAPTION, ci->classificacao, 235, 235, 240, 255);
    float bw = l.w + 22.0f;
    cx -= bw;
    if (ajustes_vidro()) gfx_vidro_chip((GfxRect){ cx, cy, bw, ch }, 0.22f, 0.94f, a);
    else {
      gfx_cor((GfxRect){ cx, cy, bw, ch }, 0.22f, 0.13f, 0.14f, 0.16f, 0.94f * a);
      gfx_rect((GfxRect){ cx, cy, bw, ch }, 0, GFX_ANEL, 0, 0.006f, 0, 0.22f, 1, 1, 1, 0.35f * a);
    }
    txt_desenhar_alpha(l, cx + 11.0f, cy + (ch - l.h) * 0.5f, a);
    cx -= gap;
  }
  // 3. Year · seasons (the catalog's `meta`, already formatted).
  if (ci->meta[0]) {
    TxtLinha l = txt_linha(TXT_CAPTION, ci->meta, 226, 228, 233, 255);
    cx -= l.w;
    txt_desenhar_alpha(l, cx, cy + (ch - l.h) * 0.5f, 0.95f * a);
    cx -= gap + 4.0f;
  }
  // 4. IMDb + rating (the hero's badge, on the same scale).
  // Without an ID there is no way to assign the rating to IMDb. On `tmdb:` items the rating may
  // come from TMDB, and the yellow label would be misleading. The rest of the strip keeps going
  // independently and keeps appearing when it exists.
  int imdbRating = imdbnota_obter(ci->imdb, ci->nota, !strcmp(ci->tipo,"series"));
  if (imdbRating > 0) {
    float bw = badge_imdb_largura(imdbRating);
    float xMin = px + pad + (ci->logo[0] ? w * 0.34f : 0.0f);
    float badgeX = cx - bw;
    // The logo takes the left side of the same strip. If the other chips consume all the space,
    // omitting the pair is better than crossing the logo or the card's rounded corner.
    if (badgeX >= xMin) {
      cx = badgeX;
      badge_imdb(cx, cy + (ch - BADGE_H) * 0.5f, imdbRating, 0, a);
    }
  }
  // 5. Progress in progress: a thread at the base, inside the card's radius.
  // Casa (2026-12-18): not on Opera's Continue watching / Up next cards, which already draw their own glass strip
  // (continuar_desenhar): the opened card showed two progress bars on top of each other (owner, on the TV).
  if (ci->progresso > 0 && ci->progresso < 90 &&
      !(ajustes_home_opera() && (fileiras[r].tipo == FILEIRA_CONTINUE || fileiras[r].tipo == FILEIRA_RETORNO))) {
    float fx = px + pad, fw = w - pad * 2, fy = py + h - 12.0f * esc, fh = 4.0f;
    float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    gfx_cor((GfxRect){ fx, fy, fw, fh }, 0.5f, 1, 1, 1, 0.22f * a);
    // Moves from the previous value to the new one, as in Continuar assistindo (revela.h).
    float prog = revela_progresso(ci->imdb, ci->temporada, ci->episodio,
                                  (float)ci->progresso, SDL_GetTicks());
    gfx_cor((GfxRect){ fx, fy, fw * prog / 100.0f, fh }, 0.5f, ar, ag, ab, a);
  }
  return cx;
}

// ZERO. MEASURED in the web app (logged-in session, owner's profile): the focused card has
// `transform: none`, `scale: none` and the same getBoundingClientRect as the card beside it,
// 212x322 on both, same line, same top. The 9% scale and the 8px lift came from the tvOS Top
// Shelf tables, not from this interface. They were what made the focused card rise 22px and
// touch the row's title, which sits 15px above the cards (title 518..549, cards at 564).
//
// On the web, focus is marked by a 2px `#f5f5f5` RING drawn inside and outside the art
// (box-shadow inset + outset), with the card keeping its box.
//
// THAT IS WHY GROWTH WAS TIED TO THE RING, and not left loose: with the border on, the card
// keeps its box, as in the reference. With the border OFF the focus would lose the only mark
// it had, so whoever marks it becomes the size. Owner's request: "vamos deixar ele crescer ao
// focar quando tirar o contorno" (let it grow on focus when the outline is removed). The two
// things never happen together.
//
// 6%, and the ceiling comes from the measure already written here: the row's title sits 15 px
// above the cards, the growth is symmetric around the centre, and a 322 px poster rises half of
// 322*0.06 = 9.7 px. tvOS's 9% rose 14.5 px, and that is what touched the title.
static float escalaDe(TipoFileira t) {
  // The Herói card is already the whole row: growing on focus would take it off the screen.
  // What says it is in focus is the ring, as on the round one.
  if (t == FILEIRA_HEROI) return 0.0f;
  return ajustes_borda_foco() ? 0.0f : 0.06f;
}
// --- SIZE PER ROW, and not per type -----------------------------------------------
//
// The type still gives the SHAPE (proportion and base measure, all measured in the web app).
// The row adds the size factor the person chose in Settings -> Home rows. These are two things:
// changing the shape swaps 2:3 for 16:9, changing the size keeps the proportion.
//
// The gap is NOT part of the scale, on purpose. It was sized to fit the focus growth (the note
// in gapDe), and a breathing room that shrinks along with the card makes two large cards touch
// exactly when one of them grows.
// THE CEILING OF THE LARGER 4:3 PER LAYOUT. In Moderna and in Padrao with a highlight, the
// focused row always stays at the same Y (the note at alvoY), below the highlight. The large 4:3
// (608 px), MEASURED in the capture, went ~110 px past the base of the screen with the focus on
// it. There the largest becomes whatever fits down to the base, and the medium one stays in
// between, so the three remain different. Dinamica centres the focused row and the large one
// fits whole (capture), with no ceiling. The usual 4:3 (factor 1) never goes through here.
#define NV_43_FOLGA_BASE 24.0f
static float limita43(float fator, float e) {
  float hMax, eMax, teto;
  if (fator <= 1.0f || layoutHome() == HOME_LAYOUT_DINAMICA) return e;
  hMax = NV_TELA_H - (topoFileiras() + NV_LEGACY_ROW_HEAD_H) - NV_43_FOLGA_BASE;
  // The focus grows DOWNWARD on the 4:3 (cardY), and the ring stays outside.
  hMax = hMax / (1.0f + escalaDe(FILEIRA_DESTAQUE_QUADRADO))
       - (ajustes_borda_foco() ? NV_ANEL_FOCO : 0.0f);
  eMax = hMax / (NV_DESTAQUE_QUADRADO_H * gfx_poster_k());
  if (eMax < 1.0f) eMax = 1.0f;
  teto = fator >= fil_tipo_fator(FIL_TIPO_DESTAQUE_QUADRADO_G)
       ? eMax : 1.0f + (eMax - 1.0f) * 0.5f;
  return e > teto ? teto : e;
}
// THE MEASURE OF THE COLLECTION ROW CARD: that of the chosen style (the same larguraDe/alturaDe
// as the catalog, with the folder in place of the poster) or, under Automatic, that of the shape
// the account gave the folder (medidaColecao).
static void medidaCol(const Fileira *f, float *w, float *h) {
  if (f->estiloCol != FILEIRA_CATALOGOS) { *w = larguraDe(f->estiloCol); *h = alturaDe(f->estiloCol); }
  else medidaColecao(f->forma, w, h);
}

// THE SAME CEILING AS THE LARGER 4:3 for the large Pôster: in Moderna and Padrao the focused row
// always stays at the same Y, below the highlight, and a card taller than the base of the screen
// would cut the synopsis, the information only this row has. In Dinamica the focused row is
// centred and fits whole (the same reason limita43 does not catch there).
static float limitaPosterG(float e) {
  float hMax;
  if (layoutHome() == HOME_LAYOUT_DINAMICA) return e;
  hMax = NV_TELA_H - (topoFileiras() + NV_LEGACY_ROW_HEAD_H) - NV_43_FOLGA_BASE;
  hMax = hMax / (1.0f + escalaDe(FILEIRA_POSTER_GRANDE))
       - (ajustes_borda_foco() ? NV_ANEL_FOCO : 0.0f);
  return e * (NV_POSTER_G_H * gfx_poster_k()) > hMax ? hMax / (NV_POSTER_G_H * gfx_poster_k()) : e;
}
// The large Pôster row, or the folder dressed as it. The folder only enters the new sizes
// (factor > 1): the usual M does not change its measure.
static int fileiraPosterG(int r) {
  return r >= 0 && r < MAX_FIL && (fileiras[r].tipo == FILEIRA_POSTER_GRANDE ||
         (fileiras[r].tipo == FILEIRA_CATALOGOS && fileiras[r].fator > 1.0f &&
          fileiras[r].estiloCol == FILEIRA_POSTER_GRANDE));
}
// The larger one no longer fits TALLER than the M in Moderna/Padrao (the ceiling above: the M
// already reaches the base), so what the ceiling takes off the height returns in the WIDTH, up to
// 30%. Without a ceiling (Dinamica) the factor is 1 and the card keeps 3:4.
static float alargaPosterG(int r) {
  float e0, k;
  if (!fileiraPosterG(r) || fileiras[r].fator <= 1.0f || homeRetratoTelefone()) return 1.0f;
  e0 = fileiras[r].escala > 0.05f ? fileiras[r].escala : 1.0f;
  k = e0 / limitaPosterG(e0);
  return k > 1.3f ? 1.3f : k;
}
// Casa (2026-12-15): the name block under the posters needs the row's size before escalaFil exists, and
// escalaFil now needs the block (limitaRotulo): the chosen size alone, constant while the row exists.
static float escalaEscolhida(int r) {
  float e = (r >= 0 && r < MAX_FIL) ? fileiras[r].escala : 0.0f;
  return e > 0.05f ? e : 1.0f;
}
static int rotuloGrande(int r);
static float rotuloAltura(int r);
// Casa (2026-12-15): Y of the FOCUSED row's header in the Nuviofy home: the shelf, minus the rise of the
// full-screen style (the compact styles never move their rows).
static float topoFocoNuv(void) {
  float t = topoFileiras();
  if (!nuvCompacto() && layoutHome() == HOME_LAYOUT_MODERNA) t -= ANC(NV_NUV_SHELF_SOBE);
  return t;
}
// Casa (2026-12-15): THE CEILING OF THE ROWS WITH NAMES UNDER THE POSTERS (owner's photo, "Upcoming movies"):
// in the Nuviofy home the focused row always sits at the same Y, and with a large poster size the two lines of
// the name and the type line fell off the bottom of the screen. Same idea as limita43/limitaPosterG: the poster
// becomes whatever fits, with the name block counted, so posters plus text are whole on screen with the focus.
// It depends only on settings and the row's size, never on the focus: the row keeps one height.
static float limitaRotulo(int r, float e) {
  TipoFileira t = fileiras[r].tipo;
  float h0, hMax;
  if (!ajustes_home_nuviofy() || layoutHome() == HOME_LAYOUT_DINAMICA || homeRetratoTelefone()) return e;
  // Casa (2026-12-18): Opera's Continue row has no name under the posters but the same kind of block (resume
  // line + two lines of plot) under the focused card, so it gets the same ceiling with that block's height.
  // Casa (2026-12-18): the Nuviofy posters keep the ceiling with "Titles under the posters" on Never (block 0):
  // without the hero, the Large 450 would otherwise run off the bottom of the screen.
  if ((!temRotulo(t) && !operaCw(t) && !nuvTitulosPosteres(t)) || t == FILEIRA_HEROI_DIVIDIDO) return e;
  h0 = alturaDe(t);
  if (h0 <= 1.0f) return e;
  hMax = NV_TELA_H - (topoFocoNuv() + NV_LEGACY_ROW_HEAD_H) -
         (operaCw(t) ? NV_OPERA_CW_INFO_H : rotuloAltura(r)) - NV_43_FOLGA_BASE;
  // The focus grows the card around its centre (half of it downward), and the ring stays outside.
  hMax = hMax / (1.0f + 0.5f * escalaDe(t)) - (ajustes_borda_foco() ? NV_ANEL_FOCO : 0.0f);
  // Casa (2026-12-15): floor on the ceiling, as limita43 does with eMax >= 1: the posters never shrink
  // below half of the chosen size, even when the name block alone almost fills the screen.
  if (e * h0 > hMax && hMax > 0.0f) {
    float k = hMax / (h0 * e);
    if (k < 0.5f) k = 0.5f;
    return e * k;
  }
  return e;
}
static float escalaFil(int r) {
  float e = (r >= 0 && r < MAX_FIL) ? fileiras[r].escala : 0.0f;
  e = e > 0.05f ? e : 1.0f;
  // The larger-4:3 ceiling also applies to the collection row dressed as 4:3: the card is the
  // same as the catalog's.
  if (r >= 0 && r < MAX_FIL && fileiras[r].fator > 1.0f &&
      (fileiras[r].tipo == FILEIRA_DESTAQUE_QUADRADO ||
       (fileiras[r].tipo == FILEIRA_CATALOGOS &&
        fileiras[r].estiloCol == FILEIRA_DESTAQUE_QUADRADO)))
    e = limita43(fileiras[r].fator, e);
  if (fileiraPosterG(r)) e = limitaPosterG(e);
  if (r >= 0 && r < MAX_FIL) e = limitaRotulo(r, e);
  if (homeRetratoTelefone() && r >= 0 && r < MAX_FIL) {
    float w = fileiras[r].stackN ? 680.0f : larguraDe(fileiras[r].tipo);
    if (fileiras[r].tipo == FILEIRA_CATALOGOS) { float h; medidaCol(&fileiras[r], &w, &h); }
    float limite = (homeLarguraUtil() - xOffTipo(fileiras[r].tipo)) * 0.9f;
    if (w > 0.0f && e * w > limite) e = limite / w;
  }
  return e;
}
static float larguraFil(int r) {
  // 680 is the width of the Top 10 STACK, which does not come from larguraDe: it is a row of a
  // single card, with the ranking inside. It was repeated in the two places that measured the row,
  // and now it is in one.
  float w = (r >= 0 && r < MAX_FIL && fileiras[r].stackN)
          ? 680.0f : larguraDe(fileiras[r].tipo);
  if (fileiras[r].tipo == FILEIRA_CATALOGOS) { float h; medidaCol(&fileiras[r], &w, &h); }
  // The Size (Compact/Large) does not enter the Herói: the card is the whole row, and 1.2 x the
  // screen width is not a size, it is a cut.
  if (fileiras[r].tipo == FILEIRA_HEROI || fileiras[r].tipo == FILEIRA_HEROI_DIVIDIDO) return w;
  return w * escalaFil(r) * alargaPosterG(r);
}
// Casa (2026-12-13): on the Nuviofy home the focused Continue watching card swells as ONE block (art,
// logo, capsule, bar and ring together, through gfx_transformar), so nothing inside it slides or
// changes proportion. The row and the neighbours stay where they are: the growth, ring included, has
// to fit in the gap, so a tighter "space between titles" also makes the zoom smaller.
static float cwEscala(int r, int c) {
  float k, lw;
  if (!cwNuv(fileiras[r].tipo)) return 1.0f;   // Casa (2026-12-18): not in Opera (operaCw)
  lw = larguraFil(r);
  k = 2.0f * (gapDe(FILEIRA_CONTINUE) - NV_ANEL_FOCO - 2.0f) / fmaxf(lw, 1.0f);
  return 1.0f + anim_clamp(k, 0.0f, NV_NUV_CW_ZOOM) * cwZoom[r][c];
}
static float alturaFil(int r) {
  float h = alturaDe(fileiras[r].tipo);
  if (fileiras[r].tipo == FILEIRA_CATALOGOS) { float w; medidaCol(&fileiras[r], &w, &h); }
  if (fileiras[r].tipo == FILEIRA_HEROI || fileiras[r].tipo == FILEIRA_HEROI_DIVIDIDO) return h;
  // Casa (2026-12-15): "Continue watching" kept the height of its OPEN card even with the focus elsewhere, and
  // the empty band under the closed cards pushed the next row out of sight. The row now takes the open height
  // only while it holds the focus, on the same spring as its focus, so the rows below make room as it opens.
  if (cwNuv(fileiras[r].tipo)) {   // Casa (2026-12-18): Opera's posters keep one height (operaCw)
    // Casa (2026-12-15): the "episode" shape writes the title UNDER the closed card (home_continua.inc, +12 px and
    // a 21 px bold line): count that band, or the next row's header lands on the title.
    // Casa (2026-12-15): two lines of the title now (NV_CW_EP_NOME_H, was 48): fixed, whatever the name.
    // Casa (2026-12-15, later): the title moved onto the card (logo over the picture), so nothing is reserved below.
    const float hc = cwvMedida(CWV_H);
    // The open card grows on its own (2nd order) spring: the row follows whichever is larger, so a card
    // still closing never spills over the row below.
    float k = animFocoFil[r];
    for (int c = 0; c < fileiras[r].n && c < MAX_CARDS; c++) if (cwZoom[r][c] > k) k = cwZoom[r][c];
    h = hc + (h - hc) * anim_clamp(k, 0.0f, 1.0f);
  }
  return h * escalaFil(r);
}
// Casa (2026-12-15): the height of an OPEN "Continue watching" card, whatever the row's focus.
static float alturaAbertaCw(int r) { return alturaDe(FILEIRA_CONTINUE) * escalaFil(r); }
// TOTAL height the row occupies: the art plus the label block, when it exists. Without adding the
// label here, the next row rises over the text: it was the same defect the row title had already
// had over the cards. The Timeline takes the years strip; the Palco, the title's name in the centre.
static float extraTipo(TipoFileira t) {
  if (operaCw(t)) return NV_OPERA_CW_INFO_H;   // Casa (2026-12-18): the resume line and plot under the focused card
  return t == FILEIRA_LINHA_TEMPO ? NV_TEMPO_FAIXA_H : t == FILEIRA_PALCO ? 70.0f
       : t == FILEIRA_HEROI_DIVIDIDO ? NV_DIV_META_H : 0.0f;
}
// Casa (2026-12-15): the name under a poster takes the larger body when the row's card is big (the
// "Grande" size, the larger poster setting, the Padrao layout's poster). Depends only on the row's card
// width, constant while the row exists: the reserved block never changes with focus or content.
static int rotuloGrande(int r) {
  if (r < 0 || r >= MAX_FIL) return 0;
  return larguraDe(fileiras[r].tipo) * escalaEscolhida(r) >= NV_POSTER_COPY_W_G * gfx_poster_k();
}
static float rotuloAltura(int r) {
  if (r >= 0 && r < MAX_FIL && nuvTitulosPosteres(fileiras[r].tipo))   // Casa (2026-12-18): one line or none
    return ajustes_titulos_cartaz() ? NV_NUV_TIT_H : 0.0f;
  return rotuloGrande(r) ? NV_POSTER_COPY_H_G : NV_POSTER_COPY_H;
}
static float alturaTotalFil(int r) {
  return alturaFil(r) + (temRotulo(fileiras[r].tipo) && fileiras[r].tipo != FILEIRA_HEROI_DIVIDIDO
                         ? rotuloAltura(r) : 0.0f) + extraTipo(fileiras[r].tipo);
}
static float alfaFileiraHome(int r, float y, float topo, float corte) {
  float fade = anim_clamp((y - (topo - 80.0f)) / 80.0f, 0.0f, 1.0f);
  if (layoutHome() == HOME_LAYOUT_DINAMICA) {
    float meia = 0.5f * (NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r));
    fade = anim_clamp((y + meia) / meia, 0.0f, 1.0f);
    float fatia = anim_clamp((y + NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r)) / 480.0f, 0.0f, 1.0f);
    if (fatia > fade) fade = fatia;
  }
#ifdef NV_TOUCH_UI
  if ((telefoneui_ativo() && toqueLivreY) || homeRetratoTelefone())
    fade = anim_clamp((y + NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r) - corte) / 80.0f, 0.0f, 1.0f);
#endif
  return fade;
}
static float passoFil(int r) {
  // Collection row with a chosen style: the gap is the style's (the large cards ask for the large
  // gap), minus the strip of the ranking numeral, which does not exist for a folder. The OTHER rows
  // keep their usual gap: the gapDe of each type already brings what it asks for (the numeral strip
  // of the numbered Ranking goes into the gap of the titles, as it always did).
  if (fileiras[r].tipo == FILEIRA_CATALOGOS) {
    TipoFileira e = fileiras[r].estiloCol;
    return larguraFil(r) + gapDe(e) - xOffTipo(e);
  }
  // PALCO: the empty slot is the size of a NEIGHBOUR. The focus (larger) overflows to both sides of
  // it (palcoGeo); the empty slots never move with the focus.
  if (fileiras[r].tipo == FILEIRA_PALCO)
    return larguraFil(r) * NV_PALCO_VIZ + gapDe(FILEIRA_PALCO);
  return larguraFil(r) + gapDe(fileiras[r].tipo);
}
static float homeFileiraX(int r, int c) {
  return homeConteudoX() + (float)c * passoFil(r) - scrollX[r] + bordaX(r);
}

// CENTRED SCROLL OF DINAMICA (owner, 01/10: "the focus stays on the middle row and the list scrolls
// underneath, like Apple TV"). `off` is the sum of the rows above `r`, the scroll that would anchor
// it at NV_DIN_TOPO_FIL, as it was. From here comes the scroll that puts ITS CENTRE (title + cards)
// at NV_DIN_CENTRO_FIL, clamped at the extremes: never below zero (the first row does not go below
// the top, no gap above), and never past the point where the last one sits at NV_DIN_FOLGA_BASE from
// the base (no gap below; the margin is the one of the "more rows fit" warning). A short list that
// fits whole stays at zero.
static float dinRolagemCentrada(int r, float off) {
  float total = 0.0f, s, sMax;
  int i;
  if (r < 0 || r >= nFileiras) return off;
  // Hero A keeps its approved heading anchor, including after changing rows.
  if (fileiras[r].tipo == FILEIRA_HEROI || fileiras[r].tipo == FILEIRA_HEROI_DIVIDIDO)
    return off + NV_DIN_TOPO_FIL - (fileiras[r].tipo == FILEIRA_HEROI ? 98.0f : 78.0f);
  for (i = 0; i < nFileiras; i++)
    total += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(i) + (i ? fileiraGap() : 0.0f);
  s = ANC(NV_DIN_TOPO_FIL) + off + 0.5f * (NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r))
    - ANC(NV_DIN_CENTRO_FIL);
  sMax = ANC(NV_DIN_TOPO_FIL) + total - (NV_TELA_H - ANC(NV_DIN_FOLGA_BASE));
  if (s > sMax) s = sMax;
  if (s < 0.0f) s = 0.0f;
  return s;
}

// HOW FAR THE FOCUSED CARD PASSES ITS RESTING BOX, to the RIGHT (#103).
//
// The horizontal scroll target measured the card at rest and added only half of the focus scale.
// The other two parts were missing, and the symptom was the one in the issue's photo: with the focus at
// the end of the row the card grows, touches the edge and is cut off. The row does not scroll enough
// for it to fit WHOLE.
//
// The three parts, on the same maths the drawing does further down:
//
//   SCALE   lw*(esc-1)/2. These are the 6% of escalaDe: on a 322 px poster, 9.7 px on each side.
//           It is ZERO with the focus border on, because there the focus is marked by the ring and the
//           card does not grow (see escalaDe).
//
//   OPENING (w - lw*esc). With `expandir_poster` the card at rest becomes 16:9 from the centre, and
//           since the neighbour is PUSHED, the growth is all to the right. On a 322x483 poster the open
//           one measures 483*1.06*16/9 = 910 px against 341 px closed: 569 px to spare, FIVE TIMES the
//           104 px of NV_HOME_SAFE_RIGHT. This was the part missing from the photo: the cut card there is
//           open, not just grown.
//
//   RING    NV_ANEL_FOCO, 4 px OUTSIDE the art, and it only exists precisely when the scale is zero. With
//           the old calculation a row with the border on reserved NOTHING.
//
// `abre` is the expAbre of the frame (0 closed, 1 open). It comes in as a parameter instead of being read
// from the static, so this function stays pure and the layout test can check the open card without
// touching the expansion clock.
static float sobraDireitaFoco(int r, float abre) {
  float lw  = larguraFil(r);
  float esc = 1.0f + escalaDe(fileiras[r].tipo);
  float w   = lw * esc;
  if (abre > 0.0f)
    w += (alturaFil(r) * esc * NV_EXP_ASPECTO - lw * esc) * abre;
  return (w - lw * esc) * 0.5f + w * 0.5f - lw * 0.5f
       + (ajustes_borda_foco() ? NV_ANEL_FOCO : 0.0f);
}

// Target of the horizontal scroll of row `r` with column `col` in focus, starting from the scroll `atual`.
// Separate from home_atualizar because THIS is what #103 got wrong, and a test without a window cannot call
// the whole update loop (it drags the trailer, sync and SDL behind it).
static float alvoScrollFil(int r, int col, float atual, float abre) {
  float passo = passoFil(r);
  float esq   = (float)col * passo;
  float dir   = esq + larguraFil(r) + xOffTipo(fileiras[r].tipo);
  float util  = homeLarguraUtil();
  // PALCO: the info sheet to the right of the focus enters the screen together with it.
  if (fileiras[r].tipo == FILEIRA_PALCO) {
    dir += NV_PALCO_INFO_VAO + NV_PALCO_INFO_W;
    if (fileiras[r].verTudo && col == fileiras[r].n - 1)
      dir += larguraFil(r) * NV_PALCO_VIZ + gapDe(FILEIRA_PALCO);
  }
  // Casa (2026-12-14): the three shapes of "Continue watching": the focused card always opens at the left
  // edge; in the panel `scroll / step` IS the title inside it, so there is no end to stop at.
  if (cwNuv(fileiras[r].tipo)) {   // Casa (2026-12-18): Opera scrolls as a poster row
    float k = larguraFil(r) / larguraDe(FILEIRA_CONTINUE), fim;
    if (ajustes_cw_visual() == AJ_CW_VISUAL_PAINEL) return esq;
    fim = (float)(fileiras[r].n - 1) * passo + cwvMedida(CWV_AW) * k + 9.0f - util;
    return fmaxf(0.0f, fminf(esq, fim));
  }
  float folga = sobraDireitaFoco(r, abre);
  float alvo  = atual;
  // SPLIT HERO: the focused card IS the panel; the row beside it starts at the NEXT title (the focused one
  // leaves the row, behind the panel).
  if (fileiras[r].tipo == FILEIRA_HEROI_DIVIDIDO) return esq + passo;
  if (dir + folga - alvo > util) alvo = dir + folga - util;
  // The left gets the SAME margin: without it, the focused card in the first visible column rests its box on
  // the edge, and what grows (or the ring) stays under the side bar. In column 0 the target becomes negative,
  // and the cut below returns it to zero, which is the start of the row as usual.
  // Casa (2026-12-12): the opening grows only to the right, so the left margin is the closed card's.
  { float fe = sobraDireitaFoco(r, 0.0f); if (esq - fe - alvo < 0.0f) alvo = esq - fe; }
  if (alvo < 0) alvo = 0;
  return alvo;
}

// PALCO (#205): the compressed geometry that the touch uses. The bodies live down there, next to palcoGeo
// and the rest of Palco (in NV_TOUCH_UI or in the layout test, NV_TESTE_HOME).
#if defined(NV_TOUCH_UI) || defined(NV_TESTE_HOME)
static float palcoExtent(int r, int n);
static int palcoColunaEm(int r, float u);
#endif
#ifdef NV_TOUCH_UI
static float toqueHomeMaxY(void) {
  float fim = topoFileiras();
  for (int r = 0; r < nFileiras; r++)
    fim += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r) + (r + 1 < nFileiras ? fileiraGap() : 0.0f);
  return fmaxf(-empurraHero(), fim - NV_TELA_H + 48.0f);
}
static float toqueHomeMaxX(int r) {
  int n = fileiras[r].n + (fileiras[r].verTudo ? 1 : 0);
  float extra = r == expFileira ? fmaxf(0.0f, alturaFil(r) * NV_EXP_ASPECTO - larguraFil(r)) * expAbre : 0.0f;
  float util = homeLarguraUtil();
  // PALCO: the cards crowd around the focus (palcoGeo). The reach follows the compressed extent, otherwise a
  // dead gap is left at the end of the scroll.
  if (fileiras[r].tipo == FILEIRA_PALCO)
    return fmaxf(0.0f, palcoExtent(r, n) + extra - util);
  return fmaxf(0.0f, (n - 1) * passoFil(r) + larguraFil(r) + xOffTipo(fileiras[r].tipo) + extra - util);
}
static void toqueHeroCancelar(void) { memset(&toqueHero, 0, sizeof toqueHero); }

static void toqueHeroDeslocamentos(float largura, float *anterior, float *atual) {
  // The shader and title copy use the width drawn in this frame. It can
  // expand when a swipe moves focus from a row into the main hero.
  if (toqueHero.largura != largura) {
    toqueHero.largura = largura;
    if (toqueHero.estado == 2) {
      toqueHero.inicio = toqueHero.x;
      toqueHero.destino = toqueHero.confirmar ? -toqueHero.direcao * largura : 0;
      toqueHero.tempo = 0;
    }
  }
  *anterior = toqueHero.x / largura;
  *atual = *anterior + (toqueHero.direcao > 0 ? 1.0f : -1.0f);
}


static int toqueHeroVizinho(int direcao) {
  int pos = heroPosDe(toqueHero.origem), n = heroNLista();
  if (n < 2) return -1;
  if (pos < 0) return heroIdxEm(direcao > 0 ? 0 : n - 1);
  return heroIdxEm(pos + direcao);
}

static int toqueHeroValido(void) {
  const CatItem *origem = cat_item_exato(toqueHero.origem);
  const CatItem *alvo = cat_item_exato(toqueHero.alvo);
  return toqueHero.telaW == NV_TELA_W && toqueHero.telaH == NV_TELA_H &&
         origem && !strcmp(origem->imdb, toqueHero.imdb) &&
         (toqueHero.alvo < 0 || (alvo && !strcmp(alvo->imdb, toqueHero.alvoImdb) &&
                                toqueHeroVizinho(toqueHero.direcao) == toqueHero.alvo));
}

static void toqueHeroAtualizar(float dt, Uint32 agora, int oculto, int reduzido) {
  if (!toqueHero.estado) return;
  if (!telefoneui_ativo() || oculto || !ajustes_hero_ligado() || !toqueHeroValido()) {
    toqueHeroCancelar(); return;
  }
  heroUltTecla = agora;
  heroTrocaEm = agora + heroIntervaloMs();
  if (toqueHero.estado != 2) return;
  toqueHero.tempo += fmaxf(0.0f, dt);
  float t = reduzido ? 1.0f : anim_clamp(toqueHero.tempo / .22f, 0.0f, 1.0f);
  toqueHero.x = anim_mistura(toqueHero.inicio, toqueHero.destino, anim_saida(t));
  if (t < 1.0f) return;
  if (toqueHero.confirmar && toqueHero.alvo >= 0) {
    // The pair already moved into place. Commit its identity once, without
    // starting another arrow animation or displaying the previous title's art.
    heroAnterior = toqueHero.origem;
    heroAtual = heroPendente = toqueHero.alvo;
    heroPendenteEm = agora;
    heroDesejado = -1; heroDirDesejado = 0;
    heroDesliza = 1.0f; heroDeslizaDir = 0; nuvOff = nuvVel = 0.0f;
    heroSai = 0.0f; heroEntra = 1.0f;
    heroTardeItem = heroAtual; heroTardeEm = toqueHero.desde;
  }
  toqueHeroCancelar();
}

static int toqueHeroRolar(const PonteiroRolagem *e) {
  if (!telefoneui_ativo()) { toqueHeroCancelar(); return 0; }
  if (e->fase == PONT_ROL_INICIO) {
    if (e->eixoY || toqueHero.estado || !ajustes_hero_ligado() ||
        heroVisivelToque() <= .25f || detail_aberto() || player_aberto() ||
        e->x < homeConteudoX() || e->x >= NV_TELA_W ||
        e->y < fmaxf(0.0f, heroArteRect.y) ||
        e->y >= fminf(NV_TELA_H, heroArteRect.y + heroArteRect.h) ||
        heroArteRect.w <= 0.0f || heroNLista() < 2) return 0;
    if (foco.fileira >= 0 && foco.fileira < nFileiras &&
        (fileiras[foco.fileira].tipo == FILEIRA_SOCIAL ||
         fileiras[foco.fileira].tipo == FILEIRA_CATALOGOS)) return 0;
    const CatItem *origem = cat_item_exato(heroAtual);
    if (!origem) return 0;
    toqueHero.estado = 1; toqueHero.origem = heroAtual; toqueHero.alvo = -1;
    toqueHero.largura = heroArteRect.w;
    toqueHero.telaW = NV_TELA_W; toqueHero.telaH = NV_TELA_H;
    toqueHero.desde = SDL_GetTicks();
    snprintf(toqueHero.imdb, sizeof toqueHero.imdb, "%s", origem->imdb);
    focoHero = 1; toqueFileira = -1;
    // Horizontal title movement keeps the page where the finger found it.
    // The vertical-gesture flag also fades the hero; that gesture has not begun.
    toqueHeroYPreso = 1; velY = 0;
    toqueHeroPaginaW = NV_TELA_W; toqueHeroPaginaH = NV_TELA_H;
    toqueHeroPaginaMin = -empurraHero(); toqueHeroPaginaMax = toqueHomeMaxY();
    heroDesejado = -1; heroDirDesejado = 0;
    heroPendente = heroAtual; heroPendenteEm = toqueHero.desde;
    heroSai = 0; heroEntra = 1; heroDesliza = 1;
    heroTrailerFade = 0;
    return 1;
  }
  if (!toqueHero.estado || e->eixoY) return 0;
  if (e->fase == PONT_ROL_CANCELAR || !toqueHeroValido()) {
    toqueHeroCancelar(); return 1;
  }
  if (e->fase == PONT_ROL_MOVER && toqueHero.estado == 1) {
    float x = anim_clamp(toqueHero.x + e->delta, -toqueHero.largura, toqueHero.largura);
    toqueHero.direcao = x < 0 ? 1 : -1;
    toqueHero.alvo = toqueHeroVizinho(toqueHero.direcao);
    const CatItem *alvo = cat_item_exato(toqueHero.alvo);
    if (alvo) {
      snprintf(toqueHero.alvoImdb, sizeof toqueHero.alvoImdb, "%s", alvo->imdb);
      toqueHero.x = x;
    } else {
      toqueHero.alvo = -1;
      // At either end, show a small elastic pull and return to this title.
      toqueHero.x = anim_clamp(x, -.10f * toqueHero.largura, .10f * toqueHero.largura);
    }
    return 1;
  }
  if (e->fase == PONT_ROL_SOLTAR && toqueHero.estado == 1) {
    float distancia = fabsf(toqueHero.x) / toqueHero.largura;
    float velocidade = e->velocidade * (toqueHero.x < 0 ? -1.0f : 1.0f);
    toqueHero.confirmar = toqueHero.alvo >= 0 &&
                         (distancia >= .20f || (distancia >= .035f && velocidade >= .65f));
    toqueHero.inicio = toqueHero.x;
    toqueHero.destino = toqueHero.confirmar ? -toqueHero.direcao * toqueHero.largura : 0;
    toqueHero.tempo = 0; toqueHero.estado = 2;
  }
  // The hero owns its snap. It never uses the list's inertial scrolling.
  return e->fase != PONT_ROL_INERCIA;
}

static int toqueHomeRolar(const PonteiroRolagem *e) {
  if (!telefoneui_ativo()) { toqueHomeLimpar(); toqueHeroCancelar(); return 0; }
  if (toqueHero.estado || (e->fase == PONT_ROL_INICIO && !e->eixoY)) {
    int capturado = toqueHeroRolar(e);
    if (capturado || toqueHero.estado) return capturado;
  }
  if (e->fase == PONT_ROL_INICIO) {
    float y = topoFileiras() - scrollY;
    float topoToque = heroCompactoTelefone() ? 132.0f : corteFileiras();
    float direita = homeRetratoTelefone() ? homeConteudoDireita() : NV_TELA_W;
    if (e->x < homeConteudoX() || e->x >= direita || e->y < topoToque || e->y >= NV_TELA_H || nFileiras < 1) return 0;
    toqueFileira = -1;
    if (!e->eixoY) {
      for (int r = 0; r < nFileiras; r++) {
        float h = NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r);
        if (e->y >= y && e->y < y + h) { toqueFileira = r; break; }
        y += h + fileiraGap();
      }
      if (toqueFileira < 0) return 0;
      if (fileiras[toqueFileira].tipo == FILEIRA_SOCIAL && !amigosfil_rolagem(e)) return 0;
      toqueLivreX[toqueFileira] = 1; velX[toqueFileira] = 0.0f;
      memset(&bordaFil[toqueFileira], 0, sizeof bordaFil[toqueFileira]);
    }
    toqueLivreY = 1; toqueHeroYPreso = 0; velY = 0.0f;
    memset(&bordaPag, 0, sizeof bordaPag);
    return 1;
  }
  if (e->fase == PONT_ROL_MOVER || e->fase == PONT_ROL_INERCIA) {
    float *s, antes, minimo, maximo;
    if (e->eixoY) { s = &scrollY; minimo = -empurraHero(); maximo = toqueHomeMaxY(); }
    else {
      if (toqueFileira < 0 || toqueFileira >= nFileiras) return 0;
      if (fileiras[toqueFileira].tipo == FILEIRA_SOCIAL) return amigosfil_rolagem(e);
      s = &scrollX[toqueFileira]; minimo = 0.0f; maximo = toqueHomeMaxX(toqueFileira);
    }
    antes = *s; *s = anim_clamp(*s - e->delta, minimo, maximo);
    return fabsf(*s - antes) > 0.001f;
  }
  if (e->fase == PONT_ROL_FIM || e->fase == PONT_ROL_CANCELAR) {
    if (!e->eixoY && toqueFileira >= 0 && toqueFileira < nFileiras && fileiras[toqueFileira].tipo == FILEIRA_SOCIAL)
      amigosfil_rolagem(e);
    toqueFileira = -1;
  }
  return 1;
}
// The control resumes from the visible part, without returning the page to the focus that was left off
// screen during the gesture. Touching a card still picks that card.
static void toqueHomeRetomarFoco(void) {
  if (!telefoneui_ativo()) { toqueHomeLimpar(); return; }
  if (toqueLivreY && nFileiras > 0) {
    float y = topoFileiras() - scrollY, melhor = 1e9f;
    int escolhido = foco.fileira;
    for (int r = 0; r < nFileiras; r++) {
      float h = NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r);
      float d = fabsf(y + h * 0.5f - (corteFileiras() + NV_TELA_H) * 0.5f);
      if (d < melhor) { melhor = d; escolhido = r; }
      y += h + fileiraGap();
    }
    focoHero = 0; foco.fileira = escolhido;
    foco.coluna = foco.colunaLembrada[escolhido];
  }
  for (int r = 0; r < nFileiras; r++) if (toqueLivreX[r] && foco.nColunas[r] > 0) {
    int c = fileiras[r].tipo == FILEIRA_PALCO
          ? palcoColunaEm(r, scrollX[r] + homeLarguraUtil() * 0.35f)
          : (int)((scrollX[r] + homeLarguraUtil() * 0.35f) / passoFil(r));
    if (fileiras[r].tipo == FILEIRA_SOCIAL) { c = foco.colunaLembrada[r]; amigosfil_retomar_foco(&c); }
    if (c >= foco.nColunas[r]) c = foco.nColunas[r] - 1;
    if (c < 0) c = 0;
    foco.colunaLembrada[r] = c;
    if (foco.fileira == r) foco.coluna = c;
  }
  toqueHomeLimpar();
}
#endif

static float homeScrollYPasso(float alvo, float dt, int reduzido) {
#ifdef NV_TOUCH_UI
  if (telefoneui_ativo() && toqueHeroYPreso) {
    float minimo = -empurraHero(), maximo = toqueHomeMaxY();
    if (toqueHeroPaginaW != NV_TELA_W || toqueHeroPaginaH != NV_TELA_H ||
        toqueHeroPaginaMin != minimo || toqueHeroPaginaMax != maximo) {
      scrollY = anim_clamp(scrollY, minimo, maximo);
      toqueHeroPaginaW = NV_TELA_W; toqueHeroPaginaH = NV_TELA_H;
      toqueHeroPaginaMin = minimo; toqueHeroPaginaMax = maximo;
    }
    return scrollY;
  }
  if (telefoneui_ativo() && toqueLivreY)
    return anim_clamp(scrollY, -empurraHero(), toqueHomeMaxY());
#endif
  return anim_mola2_reduzida(&velY, scrollY, alvo, dt, NV_MOLA2_SCROLL, reduzido);
}

// FilTipo (choice in Settings) -> TipoFileira (the shape the drawing knows). The translation lives here
// because this is the only file that knows what each shape measures; fileiras.h cannot include home.h
// without closing a header cycle.
static TipoFileira tipoDaEscolha(int t) {
  switch (t) {
    case FIL_TIPO_CARTAZ:   return FILEIRA_POSTER;
    case FIL_TIPO_DESTAQUE: return FILEIRA_DESTAQUE;
    // Os tres tamanhos sao a MESMA forma; o fator vem por fil_escala.
    case FIL_TIPO_DESTAQUE_QUADRADO:
    case FIL_TIPO_DESTAQUE_QUADRADO_M:
    case FIL_TIPO_DESTAQUE_QUADRADO_G: return FILEIRA_DESTAQUE_QUADRADO;
    case FIL_TIPO_COLECAO:  return FILEIRA_COLECAO;
    case FIL_TIPO_SERVICO:  return FILEIRA_SERVICO;
    case FIL_TIPO_RANKING:  return FILEIRA_TOP10_NUM;
    case FIL_TIPO_LARGA:    return FILEIRA_LARGA;
    case FIL_TIPO_LINHA_TEMPO: return FILEIRA_LINHA_TEMPO;
    case FIL_TIPO_FICHA:    return FILEIRA_FICHA;
    case FIL_TIPO_PALCO:    return FILEIRA_PALCO;
    case FIL_TIPO_REDONDA:  return FILEIRA_REDONDA;
    case FIL_TIPO_HEROI:    return FILEIRA_HEROI;
    // Os tres tamanhos sao a MESMA forma; o fator vem por fil_escala.
    case FIL_TIPO_POSTER_GRANDE:
    case FIL_TIPO_POSTER_GRANDE_P:
    case FIL_TIPO_POSTER_GRANDE_G: return FILEIRA_POSTER_GRANDE;
    case FIL_TIPO_HEROI_DIVIDIDO: return FILEIRA_HEROI_DIVIDIDO;
    default:                return FILEIRA_TOP10;
  }
}

// --- WHERE THE PERSON WAS IN HOME -------------------------------------------------
//
// WITHIN THE SESSION, and only within it. Going to the details and back, switching profile, changing
// Settings or receiving one more catalog from the network returns the person to the column and scroll they
// were in. CLOSING THE APP returns nothing, and the rows reopen on the first poster.
//
// The defect this fixes is the 2, and it is the only one left:
// `colunaLembrada[]` DIED ON EVERY REPUBLISH. focus_iniciar does `memset(f, 0, sizeof *f)`, and the
// re-assembly only gave back `fileira` and `coluna`. After any republish (a catalog arriving from the network,
// about ~16 in the first seconds; a change in Settings; the end of playback), going down and up a row fell on
// column 0 instead of the remembered column. That is exactly the defect the comment at the top of focus.h says
// the structure exists to avoid.
//
// WHAT LEFT HERE, and why it does not come back (#95): there was a `home-pos.txt` that wrote the column and the
// scroll of EACH row and gave them back on the next start. The report was direct: "I would expect the row to
// start from the first tile again after restarting the app", and there is no useful middle ground: the only thing
// that file carried was exactly the column the start has to forget. With it went also the "pending read" guard
// spread over the keyboard, and the 1.2 s rest clock that existed only so as not to write a file per D-pad move.
// There is nothing left to write.
//
// DO NOT ADD A SETTING to choose between the two. The issue asks for the behaviour, not the option, and a switch
// here would cost back the whole file (reading, matching by set, writing at rest) to serve a side nobody asked for.
//
// THE KEY, NEVER THE INDEX. `colunaLembrada[]` and `scrollX[]` are indexed by ROW INDEX, and the index survives
// nothing: the order comes from art/fileiras.txt and from Settings, a new row enters in the middle, the limit cuts
// the end. Storing by index would bring back column 11 of "Continuar assistindo" inside "Oscars 2026". Every line
// here is matched by key.

// One row, the way the position knows it. `scrollX` as an INTEGER on purpose: a sub-pixel of scroll is not
// information. It is what survived of the text format the file used to have.
typedef struct { char chave[192]; char itemId[64]; char itemTipo[8]; int coluna; int scrollX; } HomePos;

// LIVE SNAPSHOT: taken at the start of sincronizarFileiras, given back at the end. It is what fixes the defect
// above. It is static and not on the stack, for the same reason as the `arranjo` further down: it is about 6.5 KB,
// and the function already carries two vectors of that size. Only the drawing thread touches this.
static HomePos posViva[MAX_FIL];
static int     nPosViva;
static char    posVivaFoco[192];
static int     posVivaCol;

static const HomePos *posAchar(const HomePos *t, int n, const char *chave) {
  int i;
  if (!chave || !chave[0]) return NULL;
  for (i = 0; i < n; i++) if (!strcmp(t[i].chave, chave)) return &t[i];
  return NULL;
}

// "Retomar agora" is LEFT OUT of all this. It does not come from the catalog: it is born from an interrupted
// session in this run (retomarIndice is static, not saved) and disappears by itself. Including it in the saved set
// would make the match fail every time the person closed the app right after watching something, exactly the time
// when reopening in the same place matters most.
static int posIgnora(const char *chave) {
  return !chave[0] || !strcmp(chave, "last_session");
}

static void posCapturar(void) {
  int r, antigoN = nPosViva;
  HomePos antigo[MAX_FIL];
  char antigoFoco[192];
  memcpy(antigo, posViva, sizeof antigo);
  snprintf(antigoFoco, sizeof antigoFoco, "%s", posVivaFoco);
  nPosViva = 0;
  posVivaFoco[0] = 0;
  posVivaCol = 0;
  for (r = 0; r < nFileiras && nPosViva < MAX_FIL; r++) {
    HomePos *p;
    if (posIgnora(fileiras[r].chave)) continue;
    p = &posViva[nPosViva++];
    snprintf(p->chave, sizeof p->chave, "%s", fileiras[r].chave);
    // The focus column is the NEWER of the two: colunaLembrada[r] is only written when the focus LEAVES row r, so for
    // the row in focus it is one full crossing behind.
    p->coluna  = (r == foco.fileira) ? foco.coluna : foco.colunaLembrada[r];
    // For a row that is not in focus, the last known ID is more reliable than the index: the incremental publish may
    // already have swapped the catalog block by the time this snapshot is taken.
    { int a, idx = fileiraItemIndice(&fileiras[r], p->coluna);
      const CatItem *it = p->coluna < fileiras[r].n ? cat_item(idx) : NULL;
      p->itemId[0] = p->itemTipo[0] = 0;
      for (a = 0; a < antigoN; a++)
        // Keep the saved identity across publications, but refresh it after
        // navigation. See More is a synthetic tile with no catalogue ID.
        if (p->coluna < fileiras[r].n &&
            !strcmp(antigo[a].chave, p->chave) && antigo[a].itemId[0] &&
            antigo[a].coluna == p->coluna) {
          if (r != foco.fileira || !strcmp(antigoFoco, p->chave)) {
            snprintf(p->itemId, sizeof p->itemId, "%s", antigo[a].itemId);
            snprintf(p->itemTipo, sizeof p->itemTipo, "%s", antigo[a].itemTipo);
            break;
          }
        }
      if (!p->itemId[0] && it) {
        snprintf(p->itemId, sizeof p->itemId, "%s", it->imdb);
        snprintf(p->itemTipo, sizeof p->itemTipo, "%s", it->tipo);
      }
    }
    p->scrollX = (int)(scrollX[r] + 0.5f);
  }
  if (foco.fileira >= 0 && foco.fileira < nFileiras
      && !posIgnora(fileiras[foco.fileira].chave)) {
    snprintf(posVivaFoco, sizeof posVivaFoco, "%s", fileiras[foco.fileira].chave);
    posVivaCol = foco.coluna;
  }
}

static int primeiraFileiraNavegavel(void) {
  for (int r = 0; r < foco.nFileiras; r++)
    if (foco.nColunas[r] > 0) return r;
  return -1;
}

// Restores the key only when it has cards. If it is empty, uses the first navigable row; if there is none, keeps
// the highlight.
static int posAplicarTabela(const HomePos *t, int n,
                            const char *chFoco, int colFoco) {
  int r, achou = -1;
  for (r = 0; r < nFileiras; r++) {
    const HomePos *p = posAchar(t, n, fileiras[r].chave);
    int c;
    if (!p) continue;
    c = p->coluna;
    // During the session the item is the primary identity: an incremental response can insert/remove cards inside the
    // same key without moving the focus to another title. The column remains the fallback for when the item has
    // legitimately left the catalog.
    //
    // COLUMN 0 DOES NOT FOLLOW ANY ITEM (#95, "It's back" in 1.4.3). A row on column 0 is a row nobody moved: its place is
    // the START, whichever item is there. Following the ID was the defect: the start assembles first with the cache
    // (yesterday's list) and then with the network, and the first item from yesterday in a list that reorders every day
    // (Top 100, trends) is today in column 3 or 4. The remembered column went along, and going down to the row landed on
    // the 3rd/4th poster after reopening the app.
    if (p->itemId[0] && p->coluna > 0) {
      int q;
      for (q = 0; q < fileiras[r].n; q++) {
        int idx = fileiraItemIndice(&fileiras[r], q);
        const CatItem *it = cat_item(idx);
        if (it && !strcmp(it->imdb, p->itemId) &&
            !strcmp(it->tipo, p->itemTipo)) { c = q; break; }
      }
    }
    // The row may have shrunk between one publish and the next, or between yesterday and today.
    if (c >= foco.nColunas[r]) c = foco.nColunas[r] - 1;
    if (c < 0) c = 0;
    foco.colunaLembrada[r] = c;
    scrollX[r] = (float)p->scrollX;
  }
  if (chFoco && chFoco[0])
    for (r = 0; r < nFileiras; r++)
      if (!strcmp(fileiras[r].chave, chFoco) && foco.nColunas[r] > 0) { achou = r; break; }
  if (achou >= 0) {
    int c = colFoco;
    const HomePos *pf = posAchar(t, n, chFoco);
    // Same rule as above: focus on the first poster stays on the first poster.
    if (pf && pf->itemId[0] && colFoco > 0) {
      int q;
      for (q = 0; q < fileiras[achou].n; q++) {
        int idx = fileiraItemIndice(&fileiras[achou], q);
        const CatItem *it = cat_item(idx);
        if (it && !strcmp(it->imdb, pf->itemId) &&
            !strcmp(it->tipo, pf->itemTipo)) { c = q; break; }
      }
    }
    if (c >= foco.nColunas[achou]) c = foco.nColunas[achou] - 1;
    if (c < 0) c = 0;
    foco.fileira = achou;
    foco.coluna  = c;
    foco.colunaLembrada[achou] = c;
    // `focoHero` IS NOT TURNED OFF HERE. This table is the SESSION's, and it is reapplied at each of the ~16
    // republishes of the start: turning the highlight off here would make home leave it on its own as soon as the
    // second catalog arrived from the network. Nothing is lost: `foco` stays where the table put it, and the first
    // press down lands there, with the row already scrolled.
  }
  if (foco.fileira < 0 || foco.fileira >= foco.nFileiras ||
      foco.nColunas[foco.fileira] < 1) {
    int primeira = primeiraFileiraNavegavel();
    foco.fileira = primeira >= 0 ? primeira : 0;
    foco.coluna = 0;
    if (primeira < 0) focoHero = 1;
  }
  return achou;
}

static void homeMarcarURL(const char *url, float largura) {
  if (!url || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8))) return;
  tex_cache_marcar_larg(NV_CACHE_ARTE_GRUPO_HOME, url, largura, 1, 0);
}

static void homeAtualizarReferenciasArte(void) {
  int r, i;
  cachearte_limpar_referencias_grupo(NV_CACHE_ARTE_GRUPO_HOME);
  for (r = 0; r < nFileiras; r++) {
    int limite = fileiras[r].n < 8 ? fileiras[r].n : 8;
    float largura = larguraFil(r);
    for (i = 0; i < limite; i++) {
      int idx = fileiraItemIndice(&fileiras[r], i);
      const CatItem *it = cat_item(idx);
      if (!it) continue;
      homeMarcarURL(posterprov_card_addon(it->origem, it->imdb, it->tmdb, it->tipo, it->poster), largura);
      homeMarcarURL(it->logo, largura * 0.65f);
      homeMarcarURL(it->backdrop, largura);
    }
  }
  // Pin the actual source selected for the large hero request, which can use a
  // different backdrop URL and resolution from the row card.
  heroSetGarantir();
  for (i = 0; i < heroSetN; i++)
    homeMarcarURL(arte_por_identidade(heroSet[i], 2), NV_TELA_W);
  cachearte_estatisticas_pedir();
}

int home_iniciar(const char *dirArte) {
  extras_carregar(dirArte);
  col_carregar(dirArte);
  badges_carregar(dirArte);
  selospacote_dir_embutidos(dirArte);   // pacotes de selos embutidos (padrao + colorido)
  cat_carregar(dirArte);
  // The cache of the LAST session goes on top of the package catalog, before any network. If it does not exist
  // (first run) or comes from another build, the package one is used, as it always was.
  // It is also with the localised text/art that the previous session had already fetched (#213): the Continue
  // saved in the cache could have come out before the translation.
  if (cat_ler_cache(dirArte)) {
    desc_localizar_catalogo_cache();
    marco("catalogo do cache na tela");
  }
  carregaDir(dirArte, bd, &nBd, NULL);
  carregaDir(dirArte, pst, &nPst, "poster");
  if (!nBd) { printf("home: nenhum backdrop em %s\n", dirArte); return 0; }
  if (!nPst) { printf("home: sem posters retrato, Top 10 usara backdrop\n"); }

  // HOME OPENS ON THE HIGHLIGHT. This is where the note lived saying the hero is informative and navigation starts
  // on the first row. It stopped being true: it receives focus, moves sideways and has a button. Row 0 remains the
  // first step BELOW it, and posAplicarTabela turns this state off when there is a position from yesterday to restore.
  focoHero = 1;
  int cols[MAX_FIL];
  for (int i = 0; i < nFileiras; i++)
    cols[i] = fileiras[i].n + (fileiras[i].verTudo ? 1 : 0);
  focus_iniciar(&foco, nFileiras, cols);
  // NOTHING IS READ FROM THE DISK HERE (#95). Home opens on the highlight and each row opens on the first poster; what
  // the session remembers is born in posCapturar, at the first re-assembly.
  heroTrocaEm = SDL_GetTicks() + heroIntervaloMs();
  printf("home: %d backdrops, %d posters, %d fileiras\n", nBd, nPst, nFileiras);
  return 1;
}

// GOING UP/DOWN A ROW AT THE SAME SCREEN POSITION (issue #205: "when going down from one row to another, do not go to
// the start of the row, go down at the same position"). focus_mover lands on the REMEMBERED COLUMN of the new row (the
// one it had when the person left it), and the jump was a leap to the start of the row below. Here the landing is
// redone on the column whose centre x is closest to the centre of the card that was in focus: the same rule as vertudo
// (vizinhoNaLinha). Different widths and scrolls between rows are counted, and nColunas limits the landing to what exists.
static int focoVertical(int dy) {
  int rAntes = foco.fileira;
  float cx = homeFileiraX(rAntes, foco.coluna) + larguraFil(rAntes) * 0.5f;
  if (!focus_mover(&foco, 0, dy)) return 0;
  int r = foco.fileira;
  int melhor = foco.coluna;
  if (fileiras[r].tipo == FILEIRA_HEROI_DIVIDIDO) return 1;   // the panel has no column x
#ifdef __ANDROID__
  // Home (owner, 01/12/2026): "se sono alla terza scheda e vado in basso, voglio che parte dalla scheda uno" (if I am on
  // the third tab and go down, I want it to start from tab one). The new row always opens on its first poster.
  (void)cx; (void)melhor;
  foco.coluna = 0;
  if (r < FOCUS_MAX_FILEIRAS) foco.colunaLembrada[r] = 0;
  return 1;
#endif
  for (int c = 0; c < foco.nColunas[r]; c++) {
    if (fabsf(homeFileiraX(r, c) + larguraFil(r) * 0.5f - cx) <
        fabsf(homeFileiraX(r, melhor) + larguraFil(r) * 0.5f - cx)) melhor = c;
  }
  foco.coluna = melhor;
  if (r < FOCUS_MAX_FILEIRAS) foco.colunaLembrada[r] = melhor;
  return 1;
}

static void home_evento_(const SDL_Event *e) {
  if (e->type == SDL_QUIT) { sair = 1; return; }
  if (homevazio_ativo(nFileiras)) {
    if (homevazio_evento(e)) return;
    if (e->type == SDL_KEYDOWN) {
      SDL_Keycode k = e->key.keysym.sym;
      if (k == SDLK_LEFT || (k == SDLK_UP && ajustes_menu_topo())) { pedidoMenu = k == SDLK_LEFT ? 2 : 1; return; }
      if (k == SDLK_UP) return; // Casa (05/12/2026): the clock is not focusable.
      if (k == SDLK_DOWN || k == SDLK_RIGHT) return;
    }
  }
#ifdef NV_TOUCH_UI
  if (e->type == SDL_KEYDOWN) {
    toqueHeroCancelar();
    toqueHomeRetomarFoco();
  }
#endif

  // CINEMA MODE: the first key gives the UI back (the trailer goes on, as in the details). Left/right/down are NOT lost: they
  // are navigation, and the highlight changes or the focus goes down anyway: the trailer ends together and the UI is already
  // returning. OK, Back and Up only give back: they do not open the title or ask whether to leave without the person having
  // seen the screen. (The KEYUP of the OK that remains is ignored down there: okPressionando was not armed.)
  if (heroCinema.oculta && e->type == SDL_KEYDOWN && !e->key.repeat) {
    SDL_Keycode kc = e->key.keysym.sym;
    // Casa (2026-12-11): LEFT on the highlight opens the side menu over the playing trailer
    // (app.c keeps it going). Giving the text block back there made it spring up from the
    // bottom behind the half-transparent panel, the logo crossing the synopsis: the glitch
    // the owner kept seeing. The block stays hidden; the next key after the menu gives it back.
    int abreMenu = (kc == SDLK_LEFT && focoHero &&
                    !(heroTemRetomada(cat_item(heroAtual)) && heroBotao == 1));
    // Casa (2026-12-14): compact styles: LEFT only opens the menu from the first button.
    if (abreMenu && nuvCompacto()) {
      int acts[4], nb = heroBotoesLista(cat_item(heroAtual), acts);
      if (heroAcaoIdx(acts, nb) > 0) abreMenu = 0;
    }
    if (!abreMenu) trailercinema_tecla(&heroCinema);
    if (kc != SDLK_LEFT && kc != SDLK_RIGHT && kc != SDLK_DOWN) return;
  }

  // Casa (2026-12-12): the mini PiP, reached with RIGHT past the hero buttons or the last card of a row.
  // LEFT returns there, RIGHT again goes to the hero's next title, Up and Down act as from the hero.
  if (ilha_pip_focado()) {
    int r = ilha_pip_evento(e);
    if (r == 4 && !focoHero) ilha_pip_focar(1);
    else if (r == 4) { heroUltTecla = SDL_GetTicks(); heroBotao = 0; heroPasso(1); }
    if (r && r != 5) return;
  }

  // HOLDING OK OPENS THE POSTER'S MENU.
  //
  // The time is only known when the key RISES, so the KEYUP has to be seen. It was discarded right below, along with every
  // event that was not a KEYDOWN. The title screen already uses this same measure (NV_HOLD_MS) to separate "Reproduzir" from
  // "escolher fonte" (choose source).
  { SDL_Keycode kk = e->key.keysym.sym;
    int ehOk = (kk == SDLK_RETURN || kk == SDLK_KP_ENTER || kk == SDLK_SPACE);
    if (e->type == SDL_KEYDOWN && ehOk) {
      if (!okPressionando) {
        okPressionando = 1;
        okLongDisparado = 0;
        okConsumirSoltura = 0;
        okDesde = SDL_GetTicks();
      }
      return;
    } else if (e->type == SDL_KEYUP && ehOk) {
      // RELEASING WITHOUT HAVING PRESSED HERE IS NOT A CLICK: the same guard detail.c already has, and that this screen lacked.
      //
      // The side bar decides on KEYDOWN (menu.c: escolher()) and closes itself right there. The KEYUP of the SAME touch arrives
      // when menu_aberto() is already 0, and the router in app.c then delivers it to home, which opened the focused card. Choosing
      // "Trocar de usuário" (switch user) in the footer had the effect of issue #8: the app went to the profile screen and, when
      // returning to home, the pending open request fired and "opened a random film from Continuar assistindo". This applies to every
      // item of the bar, and to the OK that closes any sheet drawn above home.
      if (!okPressionando) { okDesde = 0; okHold = 0.0f; return; }
      if (okConsumirSoltura) {
        okConsumirSoltura = 0;
        okDesde = 0;
        okPressionando = 0;
        okHold = 0.0f;
        return;
      }
      Uint32 dur = ponteiro_ok_longo() ? NV_HOLD_MS : (okDesde ? SDL_GetTicks() - okDesde : 0);
      // THE HIGHLIGHT RESPONDS TO OK BEFORE THE ROWS. A short press opens the title's page; holding opens the poster's menu, as on
      // any card.
      if (focoHero) {
        okDesde = 0; okPressionando = 0; okLongDisparado = 0; okHold = 0.0f;
        // Casa (2026-12-15): the short click's wave on the lit hero button too (okCliqueFil -2, desenhaBotoesNuviofy).
        if (dur < NV_HOLD_MS && !ajustes_animacoes_reduzidas()) { okClique = 1.0f; okCliqueEm = SDL_GetTicks(); okCliqueFil = -2; okCliqueCol = -1; }
        if (dur >= NV_HOLD_MS) abrirMenuCartaz();
        // Casa (2026-12-14): compact styles: OK does what the lit button says.
        else if (nuvCompacto()) {
          int acts[4], nb = heroBotoesLista(cat_item(heroAtual), acts);
          heroTrailerLiberado = 1;
          switch (acts[heroAcaoIdx(acts, nb)]) {
            case HB_RETOMAR: pedidoTocar = 1; break;
            case HB_TRAILER: heroBotaoTrailer(); break;
            case HB_MENU:    abrirMenuCartaz(); break;
            default:         pedidoAbrir = 1; break;
          }
        }
        // Casa (07/12/2026): "Resume" plays from where it stopped, like OK on the resume card.
        else if (heroBotao == 0 && heroTemRetomada(cat_item(heroAtual))) pedidoTocar = 1;
        else pedidoAbrir = 1;
        return;
      }
      int noVerTudo = (foco.fileira >= 0 && foco.fileira < nFileiras &&
                       fileiras[foco.fileira].verTudo &&
                       foco.coluna == fileiras[foco.fileira].n);
      if (dur < NV_HOLD_MS && !ajustes_animacoes_reduzidas()) { okClique = 1.0f; okCliqueEm = SDL_GetTicks(); okCliqueFil = foco.fileira; okCliqueCol = foco.coluna; }
      okDesde = 0;
      okPressionando = 0;
      okLongDisparado = 0;
      okHold = 0.0f;
      if (foco.fileira < 0 || foco.fileira >= nFileiras) return;
      if(fileiras[foco.fileira].tipo==FILEIRA_TOP10 && fileiras[foco.fileira].stackN) {
        Fileira *s=&fileiras[foco.fileira];
        s->n=s->stackN;   // the whole row, not 10 (issue #201)
        s->stackN=0;s->verTudo=1;
        foco.coluna=0;foco.colunaLembrada[foco.fileira]=0;
        foco.nColunas[foco.fileira]=s->n+1;
        return;
      }
      // THE FRIENDS ROW decides its own OK: a face = profile, a card = title, "+ Adicionar"/invite = the friends screen or the QR
      // code of the phone.
      if(fileiras[foco.fileira].tipo==FILEIRA_SOCIAL) {
        amigosfil_ok(foco.coluna);
        if(amigosfil_pediu_ajustes())pedidoSocial=1;
        return;
      }
      if (fileiras[foco.fileira].tipo == FILEIRA_CATALOGOS) {
        if (dur >= NV_HOLD_MS) abrirMenuCartaz();
        else if (foco.coluna >= 0 && foco.coluna < fileiras[foco.fileira].n) {
          vertudo_colecao(col_folder(fileiras[foco.fileira].folders[foco.coluna]));
        }
      } else if (noVerTudo) {
        if (!strcmp(fileiras[foco.fileira].chave, "library"))
          pedidoBiblioteca = 1;   // the Library is its own screen, not a catalog
        else
          vertudo_abrir(fileiras[foco.fileira].base, fileiras[foco.fileira].catTipo,
                        fileiras[foco.fileira].catId, fileiras[foco.fileira].titulo);
      } else if (dur >= NV_HOLD_MS) {
        abrirMenuCartaz();
      } else {
        // OK on a resume card PLAYS from where it stopped when the setting asks for it (issue #93): abrirTitulo followed by
        // detail_pedir_reproduzir takes the same path as the Reproduzir button. With the "poster" style the CW row becomes
        // FILEIRA_NORMAL, so the KEY is what identifies it; the "Retomar agora" (FILEIRA_RETORNO) always answers this way, because
        // its card is already an invitation to play. Holding OK still opens the menu: the NV_HOLD_MS branch above never gets here.
        const Fileira *fl = &fileiras[foco.fileira];
        // "Proximos episodios" (issue #127) does NOT play: the episode has not aired yet, and no add-on has a source for it. OK opens the page.
        if (okTocaNaFileira(fl))
          pedidoTocar = 1;
        else
          pedidoAbrir = 1;
      }
      return;
    } }

  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
#if defined(__APPLE__) || defined(NV_LINUX_DESKTOP)
  // Running on the Mac, Back on home does NOT close: closing the window in the middle of a test costs a recompile and a reopen.
  // On the device it exits the app, as it should.
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) return;
  if (k == SDLK_q) { sair = 1; return; }
#else
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK) {
    // ONE PRESS DOES NOT CLOSE THE APPLICATION.
    //
    // The report: "on home, if I press back, on the LG it closes the application and on Tizen it freezes". It did close: it was
    // `sair = 1` straight away, on the first press, with no warning at all. On a TV, Back is the most used key for undoing, and
    // losing the whole session for one extra press is the worst possible outcome of a correction gesture.
    //
    // TWO STEPS, which is what the other screens of the device do:
    //   1. Outside the top-left corner, Back GOES UP to it. It is the "go back one level" gesture the owner already expects, and
    //      it covers the most common case (in the middle of home and wanting to go back to the top).
    //   2. Already in the corner, the first Back only ASKS, for 3 s. Only the second one within the window exits.
    // Casa (2026-12-17): asked on Reddit. Deep inside a row, the first Back goes to the start of the SAME row;
    // only the next one goes to the top. Jumping straight to the highlight lost the place in a long row.
    if (!focoHero && foco.coluna > 0 && foco.fileira >= 0 && foco.fileira < nFileiras) {
      foco.coluna = 0;
      if (foco.fileira < FOCUS_MAX_FILEIRAS) foco.colunaLembrada[foco.fileira] = 0;
      sairPerguntadoEm = 0;
      return;
    }
    if (!focoHero) {
      // The top-left corner has become the HIGHLIGHT: going up to row 0 and stopping there would leave an invisible step between
      // "the top" and "the real top", and the second Back would close the app with the person thinking there was still somewhere
      // to go up to.
      focoHero = 1;
      foco.fileira = 0;
      foco.coluna = 0;
      foco.colunaLembrada[0] = 0;
      sairPerguntadoEm = 0;
      return;
    }
    // Casa (07/12/2026): on the Movies/Series tab, Back at the top goes to Home, never out.
    if (homeFiltroTipo()) {
      menu_definir_destino(MENU_INICIO);
      sairPerguntadoEm = 0;
      return;
    }
    if (!sairPerguntadoEm || SDL_GetTicks() - sairPerguntadoEm > HOME_SAIR_MS) {
      sairPerguntadoEm = SDL_GetTicks();
      return;
    }
    sair = 1;
    return;
  }
#endif
  // OK NO LONGER ACTS ON KEYDOWN. Opening the title there made "holding" impossible: when the key rose, the details were
  // already open for half a second. The whole decision (open, "Ver tudo" or the poster's menu) lives in the KEYUP above, the
  // only point that knows the DURATION.
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) return;
  heroUltTecla = SDL_GetTicks();
  heroTrailerLiberado = 1;   // Casa (2026-12-14): see heroNuvParado
  // THE HIGHLIGHT IS A STEP ABOVE ROW 0, and not a row of the vector: its arrows are handled here and do not reach focus_mover.
  if (focoHero) {
    // Casa (07/12/2026): with two buttons the arrows walk between them first; past the edge
    // they change title as before, starting again from the first button.
    // Casa (2026-12-14): compact styles: the arrows walk the whole button list first.
    if (nuvCompacto()) {
      int acts[4], nb = heroBotoesLista(cat_item(heroAtual), acts), i = heroAcaoIdx(acts, nb);
      if (k == SDLK_RIGHT && i < nb - 1) { heroAcao = acts[i + 1]; return; }
      if (k == SDLK_LEFT && i > 0) { heroAcao = acts[i - 1]; return; }
      if (k == SDLK_RIGHT || k == SDLK_LEFT) heroAcao = -1;
    } else if (heroTemRetomada(cat_item(heroAtual))) {
      if (k == SDLK_RIGHT && heroBotao == 0) { heroBotao = 1; return; }
      if (k == SDLK_LEFT && heroBotao == 1) { heroBotao = 0; return; }
    }
    if (k == SDLK_RIGHT && ilha_pip_na_tela()) { ilha_pip_focar(1); return; }
    if (k == SDLK_RIGHT || k == SDLK_LEFT) heroBotao = 0;
    if (k == SDLK_RIGHT) { heroPasso(1); return; }
    if (k == SDLK_LEFT) {
      // Same rule as the rest of home: left on the FIRST position calls the side menu. The highlight does not wrap around precisely
      // so that this exit always exists in the same place.
      // Casa (2026-12-11): the carousel advances by itself, so the position was almost never 0
      // and LEFT slid back one title instead of opening the menu: the "glitch" the owner saw
      // when going to the side menu from the home. LEFT now always opens the menu, as in every
      // other row; titles still change with RIGHT and the automatic swap. Nuviofy only: the
      // other layouts keep stepping back through the titles.
      // Casa (2026-12-14): with the menu as a bar at the top (reached with Up) and a compact style, LEFT is
      // free again and goes back one title, as the owner asked for the carousel.
      // Second pass: also from the first title, because the last one is now in sight on its left.
      if (ajustes_home_nuviofy() ? !(nuvCompacto() && ajustes_menu_topo())
                                 : heroPosDe(heroIntencao()) <= 0) { pedidoMenu = 2; return; }
      heroAutoDesligado = 1;   // went back one title: navigating by hand, the carousel stops
      heroPasso(-1); return;
    }
    if (k == SDLK_DOWN) {
      if (foco.fileira < 0 || foco.fileira >= foco.nFileiras ||
          foco.nColunas[foco.fileira] < 1) {
        int primeira = primeiraFileiraNavegavel();
        if (primeira < 0) return;
        foco.fileira = primeira; foco.coluna = 0;
      }
      // Casa (2026-12-13): down from the highlight is the first row on screen. After the Movies/Series tab
      // the focus, found again by key, pointed at that tab's first row and three rows were skipped.
      if (ajustes_home_nuviofy()) {
        int primeira = primeiraFileiraNavegavel();
        if (primeira >= 0 && foco.fileira != primeira) { foco.fileira = primeira; foco.coluna = 0; }
      }
      focoHero = 0; return;
    }
    // Up reaches the top menu or focuses the clock until OK is pressed.
    if (k == SDLK_UP) {
      if (ajustes_menu_topo()) pedidoMenu = 1;
      else { anim_borda_bater(&bordaPag, -NV_BORDA_AMP); }
      return;
    }
  }
  // THE FRIENDS ROW MOVES INSIDE before home: right enters the cards of the focused face, left goes back to the face (amigosfil.h).
  if (foco.fileira >= 0 && foco.fileira < nFileiras &&
      fileiras[foco.fileira].tipo == FILEIRA_SOCIAL) {
    int c = foco.coluna;
    if (amigosfil_tecla(k, &c)) {
      if (c != foco.coluna) {
        foco.coluna = c;
        if (foco.fileira < FOCUS_MAX_FILEIRAS) foco.colunaLembrada[foco.fileira] = c;
      }
      return;
    }
  }
  if (k == SDLK_RIGHT) {
    // The `&&` here was a short-circuit with a side effect: written as `if (fileira == 0 && !focus_mover(...))`, focus_mover was
    // only called ON THE HERO. In any other row the right arrow moved nothing. Move first, decide afterwards.
    // Without moving (last card, or "Ver tudo"), the row hits the edge.
    // Casa (2026-12-17): one card per press in both directions. The 3-card jump of 2026-12-15 only went right,
    // and Reddit found it confusing. "Fast navigation" now means what its description says: the row scroll
    // catches up with the focus instead of easing behind it (see the scroll spring in the frame update).
    int moveu = focus_mover(&foco, 1, 0);
    if (!moveu && foco.fileira < MAX_FIL) {
      if (ilha_pip_na_tela()) ilha_pip_focar(1);   // Casa (2026-12-13)
      else anim_borda_bater(&bordaFil[foco.fileira], NV_BORDA_AMP);
    }
  } else if (k == SDLK_LEFT) {
  // Left on the first column calls the side menu, in ANY row, including the highlight. Before, the
  // highlight was the exception and used left to go back one title in the carousel: whoever arrived
  // there (coming back from another screen, for example) had no way to open the menu without going down
  // first. The carousel stays reachable through the right and through the automatic swap.
  // That is why left never hits the edge: column 0 is the door to the menu.
    // Casa (07/12/2026): 2 = asked with LEFT (Nuviofy opens the side panel, app.c).
    if (foco.coluna == 0) { pedidoMenu = 2; return; }
    if (!focus_mover(&foco, -1, 0) && foco.fileira < MAX_FIL)
      anim_borda_bater(&bordaFil[foco.fileira], -NV_BORDA_AMP);
  }
  else if (k == SDLK_DOWN)  focoVertical(1);
  else if (k == SDLK_UP && !focoVertical(-1)) {
    if (ajustes_hero_ligado() && cat_n() > 0) focoHero = 1;
    else if (ajustes_menu_topo()) pedidoMenu = 1;
  }
}

// Rebuilds the list from the catalog. Called every frame because the discovery runs on another thread
// and may swap the catalog at any moment; it exits early when nothing changed, so it costs one integer
// comparison.
static int filsAplicadas = -1;
// Signature of the preferences that CHANGE the list of rows. Without this, turning "Continuar assistindo"
// off in Settings only took effect after the network swapped the catalog: the `nCat` comparison exited
// early and the row stayed on screen.
static int prefsAplicadas = -1;
static int assinaturaPrefs(void) {
  return (homeFiltroTipo() << 15)
       | (ajustes_cw_ligado() ? 1 : 0)
       | (ajustes_cw_estilo() << 1)
       | (ajustes_posteres_deitados() ? 8 : 0)
       | (ajustes_rotulos_poster() ? 16 : 0)
       // The Ordering (issue #127): "Separar futuros" splits the row in two without discovery publishing anything
       // new when the list is already the same.
       | (ajustes_cw_ordem() << 5)
       // The layout changes the SHAPE of the rows (dinAtribuirTipos) and the size of the highlight: choosing
       // another one in Settings re-assembles the list on return.
       | (ajustes_home_layout() << 8)
       // Turning the highlight on or off decides whether the first row becomes the showcase (vitrineNaPrimeira).
       | (ajustes_hero_ligado() ? 1 << 12 : 0)
       | (ajustes_ocultar_filmes_vistos() ? 1 << 13 : 0)
       | (ajustes_bib_home() ? 1 << 14 : 0)
       | (ajustes_titulos_cartaz() << 18);   // Casa (2026-12-18): as posterLabels above, in the Nuviofy home
}

// THE FIRST CATALOG ROW BECOMES THE SHOWCASE (large 16:9 cards) only when it is the showcase of home: on
// Dinamica, where each row's shape comes from what it is (dinAtribuirTipos), and with the highlight OFF,
// when nothing else plays that role.
//
// On Moderna and Padrao with the highlight on, it does not (#201, mackojanko: "First row after the Spotlight
// on top row automatic setting make it different (landscape) from the next other rows"). There the highlight
// already is the showcase, and, with no source chosen, it walks THE SAME titles as that row (heroMontarSet
// falls back to the first ones in the catalog). So the row repeated the highlight in landscape cards, and it
// was the only one on Automatic that did not come out like the others. Whoever wants the showcase there
// chooses "Paisagem grande" in the row style.
static int vitrineNaPrimeira(void) {
  return ajustes_home_layout() == HOME_LAYOUT_DINAMICA || !ajustes_hero_ligado();
}

// --- DINAMICA: THE SHAPE OF EACH ROW COMES FROM WHAT IT IS ------------------------
//
// Apple TV does not stack "poster row, poster row...": each shelf has the shape of what it carries. The rule,
// in the order it applies (only for a row on Automatic mode in Settings -> Home rows; the shape the person chose
// there is never changed):
//
//   1. the FIRST catalog row became the highlight in sincronizarFileiras (large 16:9 cards, with logo): the showcase;
//   2. "Continuar assistindo" stays landscape (419x236), and collections, services, "Entre amigos" and shortcuts
//      stay as they are: they are already wide cards;
//   3. the FIRST catalog whose NAME says ranking (Top 10/100, which already came as a stack, "Em alta", "Popular",
//      "Tendencias", "Mais vistos") becomes TOP 10: a large numeral beside each poster, with ALL the items of the row
//      (the "Itens por fileira" setting of Settings, 12/18/24, issue #201; up to 1.6.5 it cut at 10 and the rest of
//      the catalog disappeared from home). Only ONE per home, the owner's decision (29/09): the following rankings
//      ("Em alta" after "Top 10", "Trending"...) go back to the usual standing poster, because two numbered ones on the
//      same screen compete, and the second reads as a repeat;
//   4. the rest alternates standing poster / landscape strip, starting with a poster. This is the FIXED pattern for
//      when there is no signal at all: home never has two identical rows side by side.
//
// There is no content inference beyond the public name of the catalog: the same criterion as perfilCatalogo (never the
// URL, which may carry a token). The term has to START a word: "top" without this matches "Christopher Nolan".
static int comecaPalavra(const char *nome, const char *termo) {
  size_t n = strlen(termo);
  for (const char *p = nome; p && *p; p++) {
    size_t i;
    if (p != nome && (isalnum((unsigned char)p[-1]) || (unsigned char)p[-1] >= 0x80)) continue;
    for (i = 0; i < n && p[i] &&
         tolower((unsigned char)p[i]) == (unsigned char)termo[i]; i++) {}
    if (i == n) return 1;
  }
  return 0;
}
static int sinalRanking(const Fileira *f) {
  static const char *palavras[] = { "top", "em alta", "trending", "popular",
                                    "mais vist", "most watched", "ranking",
                                    "tend\xc3\xaa" "ncia" };
  size_t i;
  for (i = 0; i < sizeof palavras / sizeof palavras[0]; i++)
    if (comecaPalavra(f->titulo, palavras[i]) || comecaPalavra(f->catId, palavras[i]))
      return 1;
  return 0;
}
static void dinAtribuirTipos(int total) {
  int ranking = 0, planas = 0, i;
  for (i = 0; i < total; i++) {
    Fileira *f = &fileiras[i];
    if (f->n < 1 || fil_tipo(f->chave) != FIL_TIPO_AUTO) continue;
    if (f->tipo == FILEIRA_TOP10 && f->base[0] && f->catId[0]) {
      // The Top 10 stack only makes sense as a ranking; without the slot, it is a poster row like any other (the single-card
      // stack of Moderna is not a shape of Dinamica).
      if (ranking < 1) { f->tipo = FILEIRA_TOP10_NUM; ranking++; }
      else { f->tipo = FILEIRA_NORMAL; planas = 1; }
    } else if (f->tipo == FILEIRA_NORMAL) {
      if (!strcmp(f->chave, "continue_watching") || !strcmp(f->chave, "upcoming_section"))
        continue;
      if (f->base[0] && f->catId[0] && ranking < 1 && f->n >= 5 && sinalRanking(f)) {
        f->tipo = FILEIRA_TOP10_NUM; ranking++;
      } else if (ranking && f->base[0] && f->catId[0] && sinalRanking(f)) {
        // Ranking without a slot: standing poster, as requested. The alternation follows from it, so the next row without a
        // signal becomes the landscape strip.
        planas = 1;
      } else {
        f->tipo = (planas++ & 1) ? FILEIRA_LARGA : FILEIRA_NORMAL;
      }
    }
  }
}

// THE FUTURE CARDS OF "CONTINUAR ASSISTINDO" with the Ordering set to "Separar futuros" (issue #127, see cwordem.h):
// indices into the catalog, in the row's order (the assembly already sorted them by premiere). They are split out in the
// row loop and reinserted as "upcoming_section" just below the resume AFTER the arrangement by fil_unir: the row does not
// belong to the catalog or to the account, it is half of the resume. Registering it in fileiras.c would put it at the end
// of home (a new key goes to the end) and would leave the person unable to split it from the other half.
static int proxHome[MAX_CARDS], nProxHome;

// THE HERÓI ROW CURATION, RESOLVED TO A CATALOG INDEX, and only when it changes (curadoria_revisao): cat_indice_por_imdb is
// a scan, and home re-assembles every time a catalog arrives. -1 when the curation does not exist or its imdb is not in
// this device's catalog: then the row falls back to its own title (curadoria_escolher).
static int heroiCuradoriaIndice(void) {
  static unsigned rev, catRevAntes;
  static int idx = -2;
  if (!curadoria_ativa()) return -1;
  // Also re-resolves when the CATALOG changes (cat_revisao), not only when the curation changes: the feed may swap or reorder
  // the items in the middle of the session, and the old index would start pointing at another film, with the badge and the
  // text of the curation lying about it until the next download (30 min).
  if (idx == -2 || rev != curadoria_revisao() || catRevAntes != cat_revisao()) {
    rev = curadoria_revisao();
    catRevAntes = cat_revisao();
    idx = cat_indice_por_imdb(curadoria_imdb());
    if (idx < 0 || idx >= cat_n()) idx = -1;
  }
  return idx;
}

static void sincronizarFileiras(void) {
  desc_ocultar_vistos_atualizar();
  int nCat = cat_n_fileiras(), r, destino = 0;
  int assin = assinaturaPrefs();
  // #392: reservations expire after 30 s, even without a new response from the network.
  // ponytail: a response after the deadline may move CW; use the end of the discovery round if it is necessary to wait for
  // the catalogs for longer.
  static unsigned reservaGeracao;
  static Uint32 reservaDesde;
  static int reservaEstado; // 0 not yet used, 1 active, 2 expired
  unsigned geracao = fil_passada_ler().geracao;
  if (geracao != reservaGeracao) {
    reservaGeracao = geracao;
    reservaEstado = 0;
    filsAplicadas = -1;
  }
  if (reservaEstado == 1 && SDL_GetTicks() - reservaDesde >= 30000u) {
    reservaEstado = 2;
    filsAplicadas = -1;
  }
  static unsigned ultimaRevisao;
  // SHORT GUARD BY COUNTERS, before the hash of the rows. The FNV hash over all the keys/titles/ini/n of each CatFileira is
  // the safety guard (just below) and it still exists. This one only avoids computing it when none of the relevant counters
  // has changed since the last assembly. Each counter is an integer read under a cheap mutex (fil_revisao, fil_limite,
  // col_revisao) or directly (cat_revisao); cat_revisao is bumped in cat_definir_tudo, cat_trocar_continuar AND
  // cat_republicar_fileiras, covering every path that swaps fils[].
  static unsigned ultCatRev, ultFilRev, ultColRev, ultFilLim, ultCwoRev, ultOrdemRev, ultRetRev, ultItensRev, ultCurRev;
  static int ultRetomarLig = -1;   // Casa (2026-12-14): the "Retomar agora" switch, so flipping it rebuilds the rows
  unsigned catRev = cat_revisao(), filRev = fil_revisao();
  unsigned itensRev = ajustes_ocultar_filmes_vistos() || ajustes_bib_home() ? cat_revisao_itens() : 0;
  int filLim = fil_limite();
  // The CURATION of the Herói row goes into the guard: the recommendation arrives AFTER the catalog (and comes back every 30
  // min), and without this term the card would only swap on the next publish of the discovery, which can take the whole night.
  unsigned curRev = curadoria_revisao();
  unsigned colRev = col_revisao();
  unsigned ordemRev = catordem_revisao();
  // cwo_revisao too: the set of upcoming items can change without the catalog changing (the same published list, only the split
  // different), and the hash below already weighs it.
  unsigned cwoRev = cwo_revisao();
  if (nCat == filsAplicadas && assin == prefsAplicadas &&
      catRev == ultCatRev && filRev == ultFilRev && itensRev == ultItensRev &&
      colRev == ultColRev && ordemRev == ultOrdemRev &&
      filLim == ultFilLim && cwoRev == ultCwoRev &&
      retomarAplicada == retomarRev && cw_retido_rev() == ultRetRev && ajustes_retomar_agora() == ultRetomarLig &&
      curRev == ultCurRev &&
      ultCatRev) {   // ultCatRev=0: primeira chamada, cai no hash
    ultFilRev = filRev; ultColRev = colRev; ultFilLim = (unsigned)filLim;
    ultCurRev = curRev;
    return;
  }
  // Local group visibility changes also change which source rows are wrapped.
  // Reconcile only after the fast guard fails, never on an unchanged frame.
  if (filRev != ultFilRev || colRev != ultColRev || ordemRev != ultOrdemRev)
    colfileiras_sincronizar();
  filRev = fil_revisao(); colRev = col_revisao();
  ultCatRev = catRev; ultFilRev = filRev; ultColRev = colRev; ultFilLim = (unsigned)filLim;
  ultItensRev = itensRev;
  ultCwoRev = cwoRev;
  ultOrdemRev = ordemRev;
  ultRetRev = cw_retido_rev();
  ultRetomarLig = ajustes_retomar_agora();
  ultCurRev = curRev;
  unsigned revisao = 2166136261u;
  revisao = (revisao ^ itensRev) * 16777619u;
  revisao = (revisao ^ (unsigned)reservaEstado) * 16777619u;
  // The LOCAL choice of rows goes into the same signature as the catalog: order, on/off, shape, size and limit change the list
  // as much as a new row from the network. Without this, leaving Settings would leave home the same until the next publish of
  // the discovery, which is the defect the preferences signature just above exists to avoid. Two calls per frame, not a scan:
  // fil_revisao and fil_limite read an integer under a mutex.
  revisao = (revisao ^ filRev) * 16777619u;
  revisao = (revisao ^ (unsigned)filLim) * 16777619u;
  // COLLECTIONS GO INTO THE SIGNATURE. Without this term home only re-assembled when a CATALOG row changed, and the account's
  // collections arrive after the catalog has already settled (sync.c calls col_definir_json and only then asks for the
  // re-assembly). Result: the folders existed in memory and did not enter the screen until something else touched the catalog.
  //
  // That is what the reporter of #30 worked around by turning a row off and on again in Settings: that bumps fil_revisao(), the
  // signature changes, home re-assembles and the collection appears. Closing and reopening returned to the same place.
  revisao = (revisao ^ colRev) * 16777619u;
  revisao = (revisao ^ ordemRev) * 16777619u;
  // Whoever the assembly published as future (issue #127): it only weighs in "Separar futuros", but it is an integer, so it is
  // cheaper to ask every time you branch.
  revisao = (revisao ^ cwo_revisao()) * 16777619u;
  // The title held by the card/strip (cwretido.h) changes the row that is drawn.
  revisao = (revisao ^ cw_retido_rev()) * 16777619u;
  revisao = (revisao ^ (unsigned)ajustes_retomar_agora()) * 16777619u;   // Casa (2026-12-14): the strip is born or not with the switch
  // The curation also weighs in the hash: it changes without the catalog changing.
  revisao = (revisao ^ curRev) * 16777619u;
  for (r = 0; r < nCat; r++) {
    const CatFileira *cf = cat_fileira(r);
    if (!cf) break;
    for (const unsigned char *s = (const unsigned char *)cf->chave; *s; s++)
      revisao = (revisao ^ *s) * 16777619u;
    for (const unsigned char *s = (const unsigned char *)cf->titulo; *s; s++)
      revisao = (revisao ^ *s) * 16777619u;
    revisao = (revisao ^ (unsigned)cf->ini) * 16777619u;
    revisao = (revisao ^ (unsigned)cf->n) * 16777619u;
    // The row can keep the same key/window while the incremental feed inserts or replaces items. The identity shown also takes
    // part in the revision, so that focus is remapped by ID and not by the old column.
    for (int ci = 0; ci < cf->n; ci++) {
      const CatItem *it = cat_item(cf->ini + ci);
      if (it) for (const unsigned char *s = (const unsigned char *)it->imdb; *s; s++)
        revisao = (revisao ^ *s) * 16777619u;
    }
  }
  if ((nCat < 1 && !col_n() && !nFileiras) || (nCat == filsAplicadas && assin == prefsAplicadas
      && revisao == ultimaRevisao && retomarAplicada == retomarRev)) return;
  // Store the state by key: inserting the hub must not transfer the horizontal scroll of one row to another.
  //
  // TAKEN BEFORE the loop below, which overwrites fileiras[]: after it there is no longer any way to know which row the focus
  // was in. posCapturar takes the focus key, the column, the WHOLE `colunaLembrada[]` and the scrollX. Before, only the focus
  // key, the column and the scrollX came out here, and the absence of colunaLembrada was what made the column memory die on
  // every republish.
  posCapturar();
  // static: with MAX_FIL at 64 this is ~82 KB, and the function already carries another vector of the same size (arranjo).
  // Runs only on the drawing thread.
  static Fileira antigas[MAX_FIL];
  int nAntigas = nFileiras;
  memcpy(antigas, fileiras, sizeof antigas);
#ifdef NV_TOUCH_UI
  int livresAntes[MAX_FIL], toqueAntes = toqueFileira;
  memcpy(livresAntes, toqueLivreX, sizeof livresAntes);
#endif
  int temDestaque = 0;
  int destaqueIndice = -1;
  int bib = ajustes_bib_home();
  nProxHome = 0;
  for (r = 0; r < nCat && destino < MAX_FIL - 1; r++) {
    const CatFileira *cf = cat_fileira(r);
    if (!cf) break;
    // `continueWatchingEnabled: false` removes the row from the whole home: it does not empty it, it removes it. It is what
    // renderModernHomeLayout does when computeContinueWatchingRenderState returns the row as off.
    if (!strcmp(cf->chave, "continue_watching") && !ajustes_cw_ligado()) continue;
    // "Recursos sociais" (social features) off: the friends row does not exist.
    // Home network (05/12/2026): niente fila degli amici, nemmeno quando arriva dal catalogo.
    if (!strcmp(cf->chave, "social_activity")) continue;
    // Casa (05/12/2026): Scout feeds only the hero, it is not a row.
    if (!strcmp(cf->chave, "scout")) continue;
    // The row may be republished after an assembly in which the highlight used composite indices. Clearing the mark prevents an
    // ordinary row from silently inheriting the indices of that earlier assembly.
    fileiras[destino].usaItens = 0;
    snprintf(fileiras[destino].titulo, sizeof fileiras[destino].titulo, "%s", cf->titulo);
    // "Continuar assistindo" is the only landscape one: it is the `continueWatchingCardStyle: "card"` of the profile. Everything
    // else is 2:3 poster.
    // `continueWatchingCardStyle`: "card" and "largo" draw landscape, "poster" uses the same 2:3 as the other rows. It is the
    // preference, not the row's type, that decides the shape.
    fileiras[destino].tipo = (!strcmp(cf->chave, "continue_watching")
                              && ajustes_cw_estilo() != 2)
                           ? FILEIRA_CONTINUE : perfilCatalogo(cf->titulo);
    if (!strcmp(cf->chave, "continue_watching")) {
      if (ajustes_cw_estilo() == 2) fileiras[destino].tipo = FILEIRA_NORMAL;
    } else if (!temDestaque && vitrineNaPrimeira() && cf->n > 0 && cf->base[0]
               && cf->catId[0]) {
      fileiras[destino].tipo = FILEIRA_DESTAQUE;
      temDestaque = 1;
      destaqueIndice = destino;
    }
    // MAX_CARDS - 1: the last column belongs to the "Ver tudo" card. Without reserving it, a full row would push the card out of
    // the animation vector.
    // "Itens por fileira" (#163), at most DESC_ITENS_POR_FILEIRA, which has to fit in MAX_CARDS - 1. Lowering it applies at once
    // (it cuts here); raising it applies when the catalogs are requested again.
    { int teto = ajustes_itens_fileira();
      // "Continuar assistindo" does not follow "Itens por fileira": it is a local list the person has already filled, not a network
      // catalog. The ceiling is the native one (CONT_MAX of descoberta.c); the web gives 300.
      if (!strcmp(cf->chave, "continue_watching")) teto = CW_TETO;
      else if (teto > DESC_ITENS_POR_FILEIRA) teto = DESC_ITENS_POR_FILEIRA;
      fileiras[destino].n = cf->n > teto ? teto : cf->n; }
    // ONE EXTRA COLUMN: the "Ver tudo" card at the end. Only on a row that came from an add-on CATALOG: "Continuar assistindo" and
    // the Trakt lists have no continuation to request (the base is empty on them).
    // A catalog can validly answer empty. We keep the row title as a visible state, but we do not invent a "Ver tudo" card with no
    // items to represent the query.
    fileiras[destino].verTudo = (cf->n > 0 && cf->base[0] && cf->catId[0]) ? 1 : 0;
    snprintf(fileiras[destino].base,  sizeof fileiras[destino].base,  "%s", cf->base);
    snprintf(fileiras[destino].catId, sizeof fileiras[destino].catId, "%s", cf->catId);
    snprintf(fileiras[destino].catTipo, sizeof fileiras[destino].catTipo, "%s", cf->tipo);
    fileiras[destino].ini = cf->ini;
    filtrarFilmesVistos(&fileiras[destino], cf);
    if(!strcmp(cf->chave,"social_activity"))fileiras[destino].tipo=FILEIRA_SOCIAL;
    // ONE TITLE, ONE PLACE (cwretido.h): what the island card or the "Retomar agora" strip holds does not enter here. Only the drawn
    // list changes; the catalog keeps the item. It goes through the WHOLE window (cf->n), not just the already cut ceiling, so the
    // row does not shrink a card for no reason.
    if (!strcmp(cf->chave, "continue_watching") &&
        (ajustes_cw_ordem() == CWO_SEPARAR || cw_retido()[0])) {
      Fileira *cw = &fileiras[destino];
      int c, nm = 0, tirou = 0, teto = cw->n;
      // Future cards follow the main row; scan them even when it is full.
      for (c = 0; c < cf->n; c++) {
        int idx = cf->ini + c;
        const CatItem *it = cat_item(idx);
        if (it && cw_retido_exclui(it->imdb)) { tirou = 1; continue; }
        if (it && ajustes_cw_ordem() == CWO_SEPARAR && cwo_e_futuro(it->imdb)) {
          if (nProxHome < MAX_CARDS) proxHome[nProxHome++] = idx;
          continue;
        }
        if (nm < teto && nm < MAX_CARDS) cw->itens[nm++] = idx;
      }
      if (nProxHome || tirou) { cw->usaItens = 1; cw->n = nm; }
    }
    snprintf(fileiras[destino].chave, sizeof fileiras[destino].chave,
             "%s", cf->chave);
    destino++;
    // #507: the Library row sits right below Continue Watching.
    if (bib && !strcmp(cf->chave, "continue_watching") && destino < MAX_FIL - 1) {
      montarBiblioteca(&fileiras[destino++]); bib = 0;
    }
  }
  if (bib && destino < MAX_FIL - 1) montarBiblioteca(&fileiras[destino++]);
  // A THIRD OPTION IN THE HIGHLIGHT. The main source is still the first row chosen by the account; when it has only two titles,
  // the third position comes from the next catalog that has already been loaded. That way the card is real and comparable to the
  // others (its own art, logo and metadata), without fabricating a placeholder or changing the order of the original rows.
  if (destaqueIndice >= 0 && destaqueIndice < destino &&
      fileiras[destaqueIndice].n < DESTAQUE_OPCOES) {
    Fileira *d = &fileiras[destaqueIndice];
    int baseN = d->n;
    int c, r;
    for (c = 0; c < baseN && c < MAX_CARDS; c++) d->itens[c] = fileiraItemIndice(d, c);
    d->usaItens = 1;
    for (r = destaqueIndice + 1;
         r < destino && d->n < DESTAQUE_OPCOES; r++) {
      Fileira *fonte = &fileiras[r];
      if (!fonte->base[0] || !fonte->catId[0]) continue;
      for (c = 0; c < fonte->n && d->n < DESTAQUE_OPCOES; c++) {
        int idx = fileiraItemIndice(fonte, c);
        int repetido = 0, k;
        if (idx < 0 || idx >= cat_n()) continue;
        for (k = 0; k < d->n; k++)
          if (d->itens[k] == idx) { repetido = 1; break; }
        if (repetido) continue;
        d->itens[d->n++] = idx;
      }
    }
  }
  if (col_n()) {
    // COLLECTION GROUPS go at the end, in the order the account declared them. The home order is the order the person chose in the
    // account (catordem) or on the TV (fil_unir); this list only ADDS what the account has and home does not show yet. No fixed table
    // reorders on top.
    //
    // THE ORDER OF THE FOLDERS is a row choice (2.0.5: "besides the row style, sort them by year, alphabetical order, list order or
    // random"). The shuffle seed is fixed ONCE per SESSION: home re-assembles at each catalog publish, and a new seed at each
    // re-assembly would make the folders dance while the person scrolls. The shuffle only changes from one app start to the next.
    static unsigned sementePastas;
    static int sementePastasOk;
    if (!sementePastasOk) { sementePastasOk = 1; sementePastas = SDL_GetTicks() | 1u; }
    for(int i=0;i<col_n() && destino<MAX_FIL;i++) {
      const ColFolder *folder=col_folder(i);
      int grupoVisto=0;
      char chaveGrupo[192];
      if(!folder||!folder->group[0])continue;
      col_chave_pasta(folder,chaveGrupo,sizeof chaveGrupo);
      for(int j=0;j<destino;j++) {
        if(!strcmp(fileiras[j].chave,chaveGrupo)){grupoVisto=1;break;}
      }
      if(grupoVisto)continue;
      { Fileira v={0};
        v.n=col_grupo_chave(chaveGrupo,v.folders,MAX_CARDS);
        if(!v.n)continue;
        // Casa (2026-12-17): say it in the log when a group is still bigger than the row.
        if(v.n==MAX_CARDS) printf("[home] colecao com mais de %d pastas: %s\n",MAX_CARDS,chaveGrupo);
        col_ordenar_pastas(v.folders,v.n,fil_ordem(chaveGrupo),sementePastas);
        v.tipo=FILEIRA_CATALOGOS;
        v.forma=col_grupo_forma_chave(chaveGrupo);
        snprintf(v.chave,sizeof v.chave,"%s",chaveGrupo);
        snprintf(v.titulo,sizeof v.titulo,"%s",folder->group);
        fileiras[destino++]=v;
      }
    }
  }
  // SHAPE AND SIZE CHOSEN PER ROW (Settings -> Home rows). Applied HERE, before the normalisation of the Top 10 just below: whoever
  // chooses "Top 10" expects the stack with the ranking, and it comes out of that loop. After it, the same choice would become a
  // row of 212 px posters, and the setting would look like it had no effect.
  for(int i=0;i<destino;i++) {
    int t = fil_tipo(fileiras[i].chave);
    fileiras[i].escala = fil_escala(fileiras[i].chave);
    fileiras[i].fator = fil_tipo_fator(t);
    if (fileiraEhCanal(&fileiras[i])) fileiras[i].tipo = FILEIRA_LARGA;
    fileiras[i].tipoAuto = fileiras[i].tipo;
    fileiras[i].formaAuto = fileiras[i].forma;
    // Collection group: ALL the catalog styles are valid, with the folder in place of the poster. The type stays FILEIRA_CATALOGOS:
    // it is what says "this opens collections" to the rest of home; the card's measure comes from the style (estiloCol, medidaCol).
    // On Automatic, the shape the account gave the folder applies (forma, medidaColecao).
    if (fileiras[i].tipo == FILEIRA_CATALOGOS)
      fileiras[i].estiloCol = t != FIL_TIPO_AUTO ? tipoDaEscolha(t) : FILEIRA_CATALOGOS;
    else if (t != FIL_TIPO_AUTO) fileiras[i].tipo = tipoDaEscolha(t);
  }
  if (ajustes_home_layout() == HOME_LAYOUT_DINAMICA) dinAtribuirTipos(destino);
  for(int i=0;i<destino;i++) {
    Fileira *s=&fileiras[i];s->stackN=0;
    if(s->tipo==FILEIRA_TOP10 && s->n > 0 && s->base[0] && s->catId[0]) {
      int c;
      // #366: the stack draws these indices, not idxCat+k. With the filter, the visible items stop being contiguous in the catalog.
      for (c = 0; c < s->n && c < MAX_CARDS; c++)
        s->itens[c] = fileiraItemIndice(s, c);
      s->usaItens = 1;
      s->stackN=s->n;s->n=1;s->verTudo=0;
    }
    // THE HERO ROW (#205): one card only. The SOURCE of the title, in this order: the Nuvio Legacy curation (if the downloaded imdb is
    // in the catalog), the FIRST title of the row (the collection where the person applied the style), and, if empty, the stable draw
    // of the catalog (curadoria.h). "Ver tudo" goes: there is no row to walk behind a card that already is its own.
    if (s->tipo == FILEIRA_HEROI) {
      static unsigned semente;   // o sorteio da sessao, guardado
      int c, idx = -1, itens[MAX_CARDS], nIt = 0;
      for (c = 0; c < s->n && c < MAX_CARDS; c++) {
        int j = s->usaItens ? s->itens[c] : s->ini + c;
        if (j >= 0 && j < cat_n()) itens[nIt++] = j;
      }
      idx = curadoria_escolher(itens, nIt, cat_n(), heroiCuradoriaIndice(), &semente);
      if (idx >= 0) { s->itens[0] = idx; s->usaItens = 1; s->n = 1; }
      else s->n = 0;
      s->verTudo = 0;
    }
    // TIMELINE: the titles in release order (no year at the end). Stable insertion over the indices; the catalog does not change order.
    if (s->tipo == FILEIRA_LINHA_TEMPO && s->n > 1 && s->n <= MAX_CARDS) {
      int anos[MAX_CARDS], c, k;
      for (c = 0; c < s->n; c++) {
        const CatItem *it;
        s->itens[c] = s->usaItens ? s->itens[c] : s->ini + c;
        it = cat_item_exato(s->itens[c]);
        anos[c] = it ? nv_ano_meta(it->meta) : 0;
        if (!anos[c]) anos[c] = 9999;
      }
      for (c = 1; c < s->n; c++) {
        int v = s->itens[c], a = anos[c];
        for (k = c; k > 0 && anos[k - 1] > a; k--) { s->itens[k] = s->itens[k - 1]; anos[k] = anos[k - 1]; }
        s->itens[k] = v; anos[k] = a;
      }
      s->usaItens = 1;
    }
  }
  // Home network (05/12/2026): the "Friends watching" row is no longer inserted here.
  // A return from the player is context, not catalog: it goes above the rows and disappears when there is no incomplete session. It
  // does not duplicate data or make a network request; it points to the item the player has just updated in memory.
  if (retomarId[0]) retomarIndice = cat_indice_por_imdb(retomarId);
  // Casa (2026-12-12): in Nuviofy the interrupted title is the mini PiP (ilha.c), not a row.
  // Casa (2026-12-14): "Retomar agora" off (Settings > Home > Continuar assistindo): no strip on any Home; the title stays in
  // "Continuar assistindo" (app.c cwRetidoSincronizar stops holding it).
  if (retomarIndice >= 0 && destino < MAX_FIL && !ajustes_home_nuviofy() && ajustes_retomar_agora()) {
    memmove(fileiras + 1, fileiras, sizeof(Fileira) * (size_t)destino);
    memset(&fileiras[0], 0, sizeof fileiras[0]);
    snprintf(fileiras[0].titulo, sizeof fileiras[0].titulo, "Retomar agora");
    snprintf(fileiras[0].chave, sizeof fileiras[0].chave, "last_session");
    fileiras[0].tipo = FILEIRA_RETORNO;
    fileiras[0].ini = retomarIndice; fileiras[0].n = 1;
    destino++;
  }
  // --- LOCAL CHOICE: REGISTRATION, ORDER, HIDING AND LIMIT --------------------------
  //
  // WHY HERE AND NOT IN DISCOVERY. Discovery already cuts what it is going to REQUEST over the network (fewer rows = fewer GETs, and
  // that is where the limit saves real work), but it does not know the final list: the friends feed, the collection groups and
  // "Retomar agora" are born here. The limit the person sees has to apply to what the screen draws, so the final cut is at this
  // point, and it is a cut on the LIST, not on the drawing: an invisible row that is still drawn would keep costing frames.
  //
  // Cutting the list is safe for focus and scroll because both are found again by KEY further down, never by index.
  {
    // static, not on the stack: it is ~35 KB and this function already carries two vectors of that size (old, orig). Runs only on the
    // drawing thread.
    static Fileira arranjo[MAX_FIL];
    const char *ch[MAX_FIL], *ti[MAX_FIL];
    int ord[MAX_FIL], q, k, w = 0, lim = fil_limite();
    // Account order includes collection groups, which are assembled here and
    // never pass through discovery's catalogue ordering. Preserve app rows,
    // then let the local TV order override this complete account projection.
    {
      const char *rem[MAX_FIL];
      int slots[MAX_FIL], ordenados[MAX_FIL], nr = 0;
      for (q = 0; q < destino; q++)
        if (fileiras[q].tipo == FILEIRA_CATALOGOS || fileiras[q].base[0]) {
          slots[nr] = q; rem[nr++] = fileiras[q].chave;
        }
      int n = catordem_unir(rem, nr, ordenados, MAX_FIL);
      memcpy(arranjo, fileiras, sizeof(Fileira) * (size_t)destino);
      for (q = 0; q < n; q++) arranjo[slots[q]] = fileiras[slots[ordenados[q]]];
      memcpy(fileiras, arranjo, sizeof(Fileira) * (size_t)destino);
    }
    for (q = 0; q < destino; q++) {
      // IT ALSO REGISTERS WHAT WILL LEAVE below. This is the registration that lets the Settings screen TURN BACK ON a row that is off: while
      // off, it no longer exists either here or in cat_fileira(), and without the list of known rows turning it off would be irreversible
      // from the TV.
      // Empty add-on: whoever knows its name is the discovery, which registers the same key with it (the first to know fills it in). From
      // here come the catalog's TYPE and the COUNT, which only exist after the row is assembled.
      if (strcmp(fileiras[q].chave, "last_session")) {
        // COLLECTION GROUP takes the name of the dominant add-on, so that the rows screen can group it together with the catalogs of that
        // add-on ("group the rows and collections by add-on"). Mixed or with no add-on,
        // it stays "" and the screen labels it "Colecao".
        const char *addonNome = "";
        if (!strncmp(fileiras[q].chave, "collection_", 11)) {
          char id[96];
          if (col_grupo_addon(fileiras[q].titulo, id, sizeof id))
            addonNome = addons_nome_por_id(id);
        }
        fil_registrar(fileiras[q].chave, fileiras[q].titulo,
                      addonNome, fileiras[q].catTipo, fileiras[q].n);
      }
      ch[q] = fileiras[q].chave;
      ti[q] = fileiras[q].titulo;
    }
    fil_gravar_registro();
    // The Settings list mirrors THIS order while nobody has reordered it. Without this, the first move in Settings reshuffled the whole
    // home instead of moving one row: see fil_espelhar_ordem. The title goes along, so that the key rescued from a full table does not
    // show itself.
    fil_espelhar_ordem(ch, ti, destino);
    // #392: fil_unir projects only the keys present. Without reserving the previous ones, CW goes up on a partial Home and down on each
    // network response. It reuses the empty row (title, zero columns), with no new data and no new GET.
    int temCw = 0;
    for (int i = 0; i < destino; i++)
      if (!strcmp(fileiras[i].chave, "continue_watching")) temCw = 1;
    if (reservaEstado != 2 && temCw && !homeFiltroTipo() && fil_tem_ordem() && !fil_oculta("continue_watching")) {
      int cw = -1;
      for (int i = 0; i < fil_n(); i++)
        if (!strcmp(fil_chave(i), "continue_watching")) { cw = i; break; }
      for (int i = 0; i < cw && destino < MAX_FIL; i++) {
        const char *key = fil_chave(i);
        if (fil_linha_origem(i) == FIL_ORIGEM_APP || fil_estado(i) != FIL_NA_HOME) continue;
        int existe = 0;
        for (int j = 0; j < destino; j++) if (!strcmp(fileiras[j].chave, key)) existe = 1;
        if (existe) continue;
        if (!reservaEstado) { reservaDesde = SDL_GetTicks(); reservaEstado = 1; }
        Fileira *f = &fileiras[destino];
        memset(f, 0, sizeof *f);
        snprintf(f->chave, sizeof f->chave, "%s", key);
        snprintf(f->titulo, sizeof f->titulo, "%s", fil_titulo(i));
        f->ini = -1;
        f->tipoAuto = FILEIRA_NORMAL;
        int t = fil_tipo(key);
        f->tipo = t == FIL_TIPO_AUTO ? FILEIRA_NORMAL : tipoDaEscolha(t);
        f->escala = fil_escala(key); f->fator = fil_tipo_fator(t);
        ch[destino++] = f->chave;
      }
    }
    // "Retomar agora" is player context, not a catalog row: it stays stuck at the top, outside the order and outside the on/off. It appears
    // because of an interrupted session and disappears by itself; letting the person move or turn off a row that they do not control would
    // be a phantom setting.
    if (destino > 0 && !strcmp(fileiras[0].chave, "last_session"))
      arranjo[w++] = fileiras[0];
    q = fil_unir(ch, destino, ord, MAX_FIL);
    int offTv = 0, offConta = 0;
    // Casa (07/12/2026): the tab filter. Continue Watching is not a catalog of one kind (its
    // catTipo is always "movie"), so it stays on Home only.
    // Casa (2026-12-17): collection rows have no catTipo, so they never showed in a tab (Reddit: Movies
    // showed only "Upcoming movies"). Their kind now comes from the sources of their folders. And a tab
    // with no row of its kind no longer falls back to the whole mixed Home (Series showed movie rows):
    // it stays empty and says so (homeTabVazia).
    const char *filtroTipo = homeFiltroTipo() == 1 ? "movie" : homeFiltroTipo() == 2 ? "series" : NULL;
    for (k = 0; k < q; k++) {
      Fileira *f = &fileiras[ord[k]];
      if (f->tipo == FILEIRA_CATALOGOS && !f->catTipo[0]) {
        int m = 0;
        for (int c = 0; c < f->n && c < MAX_CARDS; c++) m |= col_pasta_tipos(f->folders[c]);
        f->tiposPastas = m ? m : 3;
      }
    }
    for (k = 0; k < q && w < MAX_FIL; k++) {
      Fileira *f = &fileiras[ord[k]];
      int j, repetida = 0;
      if (!strcmp(f->chave, "last_session")) continue;
      if (fil_oculta(f->chave)) { offTv++; continue; }
      if (filtroTipo) {
        int bit = homeFiltroTipo() == 1 ? 1 : 2;
        int combina = f->tipo == FILEIRA_CATALOGOS && !f->catTipo[0] ? (f->tiposPastas & bit) != 0
                                                                      : !strcmp(f->catTipo, filtroTipo);
        if (!strcmp(f->chave, "continue_watching") || !combina) continue;
      }
      if (f->tipo == FILEIRA_CATALOGOS && (catordem_oculta(f->chave, f->chave) && !fil_adicionada_na_tv(f->chave))) { offConta++; continue; }
      // ONE ROW PER KEY (issue #127, "Proximos episodios" duplicated on the owner's C9). The key is the identity of the row in everything else
      // (focus, scroll, registration, order), and two with the same key would draw the same content twice. No measured path produces this, but
      // home has to be idempotent over what arrives, and the log says where it came from if it happens again.
      for (j = 0; j < w && !repetida; j++) repetida = !strcmp(arranjo[j].chave, f->chave);
      if (repetida) {
        printf("[home] fileira repetida descartada: %s\n", f->chave);
        continue;
      }
      arranjo[w++] = *f;
    }
    // Casa (07/12/2026): the Nuviofy layout always opens on Continue Watching (owner's
    // choice for the new home). Only the drawing order changes: the saved row order and
    // Settings stay as they are, and "Retomar agora" keeps its fixed place above it.
    if (ajustes_home_nuviofy()) {
      int base = (w > 0 && !strcmp(arranjo[0].chave, "last_session")) ? 1 : 0;
      for (int i = base + 1; i < w; i++)
        if (!strcmp(arranjo[i].chave, "continue_watching")) {
          Fileira cw = arranjo[i];
          memmove(&arranjo[base + 1], &arranjo[base], (size_t)(i - base) * sizeof arranjo[0]);
          arranjo[base] = cw;
          break;
        }
    }
    // HOW MANY ROWS THIS CUT SWALLOWED. The end-of-home warning only counted `desc_catalogos_fora()`: catalogs that
    // DISCOVERY did not get around to requesting. The cut here is a different one: it happens afterwards, over the list
    // already assembled, and it also catches the COLLECTION rows, which do not go through discovery.
    //
    // It is the report from rawldon (#30): turning on Trakt made collections disappear from home. They did not disappear.
    // They were pushed beyond the limit by the rows Trakt brought, and since they are not catalogs, the warning that has
    // existed since #11 said nothing. Silence, which is exactly the defect that warning was created to prevent.
    //
    // A row the person TURNED OFF does not count: it already left in the loop above, and announcing as "room for one more"
    // what they sent away would be noise.
    // THE LIMIT COUNTS WHAT COSTS A REQUEST, AND ONLY THAT.
    //
    // The definition is written in descoberta.c, where the same number is applied: "cut what is going to be REQUESTED over the
    // network, not the drawing: seven rows have to cost seven GETs, otherwise the setting saves pixels and not work".
    //
    // Here it was applied a SECOND time, over the list already assembled, and into that list go things that ask nothing of the
    // network: the COLLECTION rows (folders already in memory) and the fixed ones: "Continuar assistindo", "Amigos assistindo",
    // "Retomar agora". They consumed slots of a budget that exists to save NETWORK, and what was left of the ceiling was cut at
    // the end, which is where the collections come in (see the col_n() block above). With Trakt on, its rows pushed the cut up
    // and the collections were the first to fall. That is the half of #30 that the signature fix did not solve.
    //
    // Now it only counts those that have `base` and `catId`, which is exactly the pair that defines an add-on catalog, the same
    // condition that decides the "Ver tudo" card further up. MAX_FIL remains the hard ceiling of the structure.
    // COMPACT, DO NOT TRUNCATE. Truncating at the first excess catalog would throw away everything that comes AFTER it, and the
    // collection rows come in precisely at the end of the list. The cut has to skip the catalog that went over budget and carry
    // on, letting through whoever does not request the network.
    { int q2, rede = 0, mantidas = 0, naFila = 0, fora = 0, alem = 0;
      for (q2 = 0; q2 < w; q2++) {
        int pedeRede = arranjo[q2].base[0] && arranjo[q2].catId[0];
        // THE QUEUE DOES NOT DRAW. The editor and Home use the same quota of catalogs; collections and fixed rows stay out of it.
        // A catalog in the queue or out of it does not enter; it opens a slot by itself when the state changes in the re-assembly.
        if (pedeRede) {
          int est = fil_estado_chave(arranjo[q2].chave);
          if (est == FIL_NA_FILA) { naFila++; continue; }
          if (est == FIL_FORA) { fora++; continue; }
        }
        if (pedeRede && ++rede > lim) { alem++; continue; }
        if (mantidas != q2) arranjo[mantidas] = arranjo[q2];
        mantidas++;
      }
      cortadasPeloLimite = w - mantidas;
      // #545: which rows the catalogue had and the Home did not draw, by reason.
      snprintf(motivoCorte, sizeof motivoCorte, "off on TV %d, off on account %d, "
               "queued %d, out %d, over limit %d", offTv, offConta, naFila, fora, alem);
      w = mantidas; }
    memcpy(fileiras, arranjo, sizeof(Fileira) * (size_t)w);
    destino = w;
  }
  // STREAMING IN THE BAR (only on the Dinamica layout; owner, 01/10/2026, photo of the Apple TV app): the collection row of
  // the "Streaming" group (Netflix, Prime Video...) leaves home and its folders become an open section of the bar (menu.c).
  // It comes after the cut above on purpose: a row the person turned off in Settings does not reappear in the bar. Order =
  // that of the row.
  nStreamBarra = 0;
  if (ajustes_home_layout() == HOME_LAYOUT_DINAMICA) {
    int q;
    for (q = 0; q < destino; q++) {
      if (fileiras[q].tipo != FILEIRA_CATALOGOS ||
          strncmp(fileiras[q].chave, "collection_", 11) ||
          strcasecmp(fileiras[q].titulo, "Streaming")) continue;
      nStreamBarra = fileiras[q].n < MAX_CARDS ? fileiras[q].n : MAX_CARDS;
      memcpy(streamBarra, fileiras[q].folders, sizeof(int) * (size_t)nStreamBarra);
      memmove(fileiras + q, fileiras + q + 1, sizeof(Fileira) * (size_t)(destino - q - 1));
      destino--;
      printf("[home] Streaming na barra (Dinamica): %d pastas\n", nStreamBarra);
      break;
    }
  }
  // "PROXIMOS EPISODIOS" JUST BELOW THE RESUME (issue #127), which is where the web puts the `upcoming_section`. Same shape,
  // size and type as the resume (the copy takes what fil_tipo/fil_escala decided for it). A resume the person hid takes this
  // one along. A resume that was ONLY left with future items gives its place to this one, instead of leaving a header with no card.
  if (nProxHome) {
    int c = -1, q, ja = 0;
    for (q = 0; q < destino; q++) {
      if (c < 0 && !strcmp(fileiras[q].chave, "continue_watching")) c = q;
      if (!strcmp(fileiras[q].chave, "upcoming_section")) ja = 1;
    }
    if (c >= 0 && !ja) {
      Fileira u = fileiras[c];
      u.n = nProxHome;
      memcpy(u.itens, proxHome, sizeof(int) * (size_t)nProxHome);
      u.usaItens = 1;
      u.verTudo = 0;
      snprintf(u.titulo, sizeof u.titulo, "%s", "Pr\xc3\xb3ximos epis\xc3\xb3""dios");
      snprintf(u.chave, sizeof u.chave, "upcoming_section");
      if (fileiras[c].n < 1) fileiras[c] = u;
      else if (destino < MAX_FIL) {
        memmove(fileiras + c + 2, fileiras + c + 1, sizeof(Fileira) * (size_t)(destino - c - 1));
        fileiras[c + 1] = u;
        destino++;
      }
    }
  }
  nFileiras = destino;
  retomarAplicada = retomarRev;
  ultimaRevisao = revisao;
  filsAplicadas = nCat;
  prefsAplicadas = assin;
  // Casa (2026-12-15): the per-row animation state follows the row KEY across a republish. Zeroed (as
  // before), every refresh of the catalog (about 16 in the first seconds, then on each sync) made the focus
  // ring vanish and spring back, the row titles go grey and every card's art fade in again from nothing:
  // the "glitch" the owner kept seeing while the Home was still. The copies are taken here, while the
  // arrays still use the old indices, and put back by key in the loop below (cwZoom too: indexed by row,
  // it was inherited by whatever row took the Continue Watching index).
  static float antAnimFoco[MAX_FIL][MAX_CARDS], antCwZoom[MAX_FIL][MAX_CARDS], antCwZoomV[MAX_FIL][MAX_CARDS];
  static float antAnimFocoFil[MAX_FIL];
  static RevelaArte antRevArte[MAX_FIL][MAX_CARDS];
  static AnimBorda antBordaFil[MAX_FIL];
  memcpy(antAnimFoco, animFoco, sizeof animFoco);
  memcpy(antCwZoom, cwZoom, sizeof cwZoom);
  memcpy(antCwZoomV, cwZoomV, sizeof cwZoomV);
  memcpy(antAnimFocoFil, animFocoFil, sizeof animFocoFil);
  memcpy(antRevArte, revArte, sizeof revArte);
  memcpy(antBordaFil, bordaFil, sizeof bordaFil);
  memset(cwZoom, 0, sizeof cwZoom);
  memset(cwZoomV, 0, sizeof cwZoomV);
  memset(animFoco, 0, sizeof animFoco);
  memset(animFocoFil, 0, sizeof animFocoFil);
  memset(revArte, 0, sizeof revArte);
  memset(velX, 0, sizeof velX);
  memset(scrollX, 0, sizeof scrollX);
#ifdef NV_TOUCH_UI
  memset(toqueLivreX, 0, sizeof toqueLivreX); toqueFileira = -1;
#endif
  memset(bordaFil, 0, sizeof bordaFil);
  for (r = 0; r < nFileiras; r++)
    for (int a = 0; a < nAntigas; a++)
      if (!strcmp(fileiras[r].chave, antigas[a].chave)) {
        if (a < MAX_FIL) {   // Casa (2026-12-15): see antAnimFoco above
          memcpy(animFoco[r], antAnimFoco[a], sizeof animFoco[r]);
          memcpy(cwZoom[r], antCwZoom[a], sizeof cwZoom[r]);
          memcpy(cwZoomV[r], antCwZoomV[a], sizeof cwZoomV[r]);
          // A row whose item count changed was reordered or refilled: its columns hold other titles now,
          // so their art fades in again instead of inheriting "already revealed" from another title.
          if (fileiras[r].n == antigas[a].n) memcpy(revArte[r], antRevArte[a], sizeof revArte[r]);
          animFocoFil[r] = antAnimFocoFil[a];
          bordaFil[r] = antBordaFil[a];
        }
#ifdef NV_TOUCH_UI
        toqueLivreX[r] = livresAntes[a];
        if (a == toqueAntes) toqueFileira = r;
#endif
        if(fileiras[r].tipo==FILEIRA_TOP10 && antigas[a].tipo==FILEIRA_TOP10 &&
           !antigas[a].stackN && antigas[a].verTudo && fileiras[r].stackN) {
          fileiras[r].n=fileiras[r].stackN;
          fileiras[r].stackN=0;fileiras[r].verTudo=1;
        }
        break;
      }
  expZerar();
  homeAtualizarReferenciasArte();
  if (nFileiras < 1) return;
  {
    int cols[MAX_FIL], k;
    // PRESERVE THE FOCUS. focus_iniciar does memset and zeroes the row and the column, and discovery now publishes the catalog
    // AT EACH ROW that arrives from the network: about 16 publishes in the first seconds. With the reset, the owner's focus would
    // jump to the first card about sixteen times while they try to navigate. It did not show up before because the publish was unique.
    //
    // The row is found again by the catalog's KEY, not by the index: a new row can come in the middle (the order comes from
    // art/fileiras.txt), and the old index would start pointing at something else.
    for (k = 0; k < nFileiras; k++)
      cols[k] = fileiras[k].n + (fileiras[k].verTudo ? 1 : 0);
    focus_iniciar(&foco, nFileiras, cols);
    posAplicarTabela(posViva, nPosViva, posVivaFoco, posVivaCol);
    // Rebase saved IDs on the restored columns. Otherwise navigation back
    // onto an old column can resurrect its previous ID on the next rebuild.
    nPosViva = 0;
    posCapturar();
  }
  // It ALSO says the limit and how many came from the catalog. With a single number, a home of 5 rows could not tell "the limit
  // is 5" from "only 5 catalogs answered": the two questions the owner asks when home comes up short.
  printf("[home] %d fileiras na tela (limite %d, %d fileira(s) no catalogo; fora da tela: %s)\n",
         nFileiras, fil_limite(), nCat, motivoCorte);
}

int home_tem_fileiras(void) { return nFileiras > 0; }

// A HOME OF ANOTHER PROFILE OPENS AT THE TOP, as at startup: highlight in focus, row 0 on its first poster, no scroll, and the
// session's position memory forgotten. It belongs to the previous profile's rows, and the next re-assembly would reapply it by
// key (Continuar assistindo, Em alta...) to the new profile.
void home_ir_topo(void) {
  int r;
#ifdef NV_TOUCH_UI
  toqueHomeLimpar();
  toqueHeroCancelar();
#endif
  focoHero = 1;
  foco.fileira = 0;
  foco.coluna = 0;
  memset(foco.colunaLembrada, 0, sizeof foco.colunaLembrada);
  for (r = 0; r < MAX_FIL; r++) { scrollX[r] = 0.0f; velX[r] = 0.0f; }
  // Casa (2026-12-18): back on the hero at once, so the carousel card is tall and the rows below it.
  nuvAltaDe = nuvAltaPara = nuvAltaVal = nuvAltaT = 1.0f;
  scrollY = -nuvDesce();
  velY = 0.0f;
  nPosViva = 0;
  posVivaFoco[0] = 0;
  posVivaCol = 0;
  sairPerguntadoEm = 0;
  heroUltTecla = SDL_GetTicks();
}

// HOME IS ASSEMBLED BEHIND THE PROFILE CHOICE (app.c), but it is NOT PAINTED. Without this the carousel turned in the void: it
// marked the next wish every 7 s, the drawing (which carries out the swap) never ran, and the wish stayed stuck. Measured on the
// C9 (08/10, 2.0.3): 38 min on the profile choice, 0 `[hero] espera` lines and 327 of `pre-busca nao saiu: desejado=322`.
// Hidden, the same applies as to the details/player in front: the hero does not change, and the clock is rearmed on return.
static int homeOculta, heroOcultoAntes;
void home_oculta(int oculta) { homeOculta = oculta ? 1 : 0; }

// Casa (2026-12-18): HOME WARMED BEHIND THE PROFILE CHOICE (owner, 18/12: the hero jumped and the cards went from grey to
// pictures as Home opened). Home was assembled behind the choice but never drawn, and art is only requested by the drawing,
// so Home appeared with nothing decoded even after 15 s on the choice. Here it is drawn into a 64x36 target that nobody
// sees: the requests are exactly the ones of the real first frame (every layout, hero art and logo, the visible cards,
// text lines), and the GPU cost is a thumbnail's. homeOculta stays on, so the carousel does not turn.
// home_abertura_pronta says whether that frame had everything: no card waiting and the hero's art and logo ready.
static GfxMini aquecerMini;
static int aquecerCinza = -1, aquecerHero = 1;
void home_aquecer(Uint32 agora) {
  if (nFileiras < 1 || gfx_mini_ativo() || !gfx_mini_alvo(&aquecerMini, 64, 36)) return;
  const int antes = homeOculta;
  homeOculta = 1;
  cinzaUltimo = -1;
  heroEsperaQuadro = 0;
  gfx_mini_comecar(&aquecerMini, 0.0f, 0.0f, 64.0f / (float)NV_TELA_W);
  home_desenhar(agora);
  gfx_mini_terminar();
  homeOculta = antes;
  aquecerCinza = cinzaUltimo;
  aquecerHero = heroEsperaQuadro;
}
int home_abertura_pronta(void) { return aquecerCinza == 0 && !aquecerHero; }
// Casa (2026-12-18): review, a profile was just chosen: what was measured belongs to the rows shown before it.
void home_aquecer_invalidar(void) { aquecerCinza = -1; aquecerHero = 1; }
void home_aquecer_soltar(void) { if (!aquecerMini.fbo) return; gfx_mini_liberar(&aquecerMini); aquecerCinza = -1; aquecerHero = 1; }
// The Saved/Social panel in front: the home behind it is frozen in a copy (spainel_fundo) and is only drawn on its repaints, so
// the carousel cannot turn underneath. The swap is carried out in the DRAWING, and a repaint would fall on its initial frame
// (text at opacity 0, old art already evicted), which the copy kept until the panel closed (owner's report, 13/10: no rows and
// no highlight behind the panel).
static int homePainel, homePainelFoi;
void home_painel_aberto(int aberto) { homePainel = aberto ? 1 : 0; }

// Requests (once per position) the hero art of heroAtual+-1, at low priority. It is cheap in the frame: once both are requested,
// it only compares two integers. While the URL does not resolve (catalog still arriving), it tries at most every 250 ms.
static void heroPedirLogo(const CatItem *ci, int lay, int cheio);
static int heroInfoItem = -1;
// Casa (2026-12-18): the green thumb of the hero (owner: on the home it showed only after a long press on the title).
// Many catalogs bring no IMDb rating, and the verified one (imdbnota) was filled only by the title page and by the
// long-press menu (ctxinfo.c -> extras_resumo_pedir). Now the hero asks for it too, the same way, once the title has
// held the hero for 300 ms (heroPreBuscarInfo's dwell). The summary thread serves only the last request, so a title
// whose answer was cut by the next one is asked again when it comes back; once the answer is complete (pronto) it is
// not asked again this session, so a carousel turning on its own does not spend the MDBList quota twice.
// Casa (2026-12-18): the thumb is now the AVERAGE of the title's ratings (polegar.h), so the summary is asked for
// whenever the title has no frozen thumb yet, with or without an MDBList key (Trakt answers with the public key).
static void heroPedirNota(const CatItem *ci) {
  enum { PEDIDOS_N = 96 };
  static char pedidos[PEDIDOS_N][16];
  static int pedidosProx;
  int i;
  if (!ci || ci->imdb[0] != 't' || ci->imdb[1] != 't') return;
  if (!ajustes_hero_notas() || polegar_fixo(ci->imdb) > 0) return;
  for (i = 0; i < PEDIDOS_N; i++)
    if (pedidos[i][0] && !strncmp(pedidos[i], ci->imdb, sizeof pedidos[i] - 1)) return;
  { ExResumo r;
    if (extras_resumo_obter(ci->imdb, &r) && r.pronto) {   // answered in full: do not ask again
      snprintf(pedidos[pedidosProx], sizeof pedidos[0], "%s", ci->imdb);
      pedidosProx = (pedidosProx + 1) % PEDIDOS_N;
      return;
    } }
  // Same synopsis flag as the long-press menu (ctxinfo.c): the first request decides whether TMDB is asked.
  extras_resumo_pedir(ci->imdb, !strcmp(ci->tipo, "series"), ci->sinopse[0] == 0);
}
// Casa (2026-12-18): the hero's green thumb: the average of the title's ratings (the summary heroPedirNota asked for,
// plus the IMDb rating already known), frozen once shown so it does not change as the sources land (polegar.h).
// The title page shows the same frozen number.
static int heroPolegar(const CatItem *ci) {
  int cru[EX_NFONTES] = { 0 }, pronto = 0, fixo;
  ExResumo r;
  if (!ci || !ci->imdb[0]) return 0;
  if ((fixo = polegar_fixo(ci->imdb)) > 0) return fixo;
  if (ci->imdb[0] == 't' && ci->imdb[1] == 't') {
    // A title the summary can answer waits for it: freezing on the catalog IMDb alone after the timeout would keep a
    // half average for the session (the title page reuses the frozen value). heroPedirNota asks again when cut.
    if (!extras_resumo_obter(ci->imdb, &r) || !r.pronto) {
      polegar_valor(ci->imdb, 0, 0, SDL_GetTicks());   // Casa (2026-12-18): starts the wait polegar_espera measures (0 never freezes)
      return 0;
    }
    memcpy(cru, r.cru, sizeof cru);
    pronto = 1;
  }
  if (!cru[EX_IMDB]) cru[EX_IMDB] = imdbnota_obter(ci->imdb, ci->nota, !strcmp(ci->tipo, "series"));
  return polegar_valor(ci->imdb, polegar_media(cru), pronto, SDL_GetTicks());
}
// Casa (2026-12-18): 1 while a tt title's thumb can still land (summary not ready, nothing frozen): the Opera meta
// line keeps a fixed slot for it in that time, so the late average fades in on the spot instead of pushing the line.
static int heroPolegarEspera(const CatItem *ci) {
  ExResumo r;
  if (!ci || ci->imdb[0] != 't' || ci->imdb[1] != 't' || !ajustes_hero_notas() || polegar_fixo(ci->imdb) > 0) return 0;
  return polegar_espera(ci->imdb, extras_resumo_obter(ci->imdb, &r) && r.pronto, SDL_GetTicks());   // capped: offline closes it
}
static void heroPreBuscarInfo(int indice) {
  if (indice < 0 || heroInfoItem == indice) return;
  heroInfoItem = indice;
  int lista[3] = { indice, -1, -1 }, n = 1;
  if (!focoHero && foco.fileira >= 0 && foco.fileira < nFileiras) {
    const Fileira *f = &fileiras[foco.fileira];
    for (int d = -1; d <= 1; d += 2) {
      int col = foco.coluna + d;
      if (col >= 0 && col < f->n) lista[n++] = fileiraItemIndice(f, col);
    }
  }
  desc_sinopse_hero(lista, n);
  heroPedirNota(cat_item_exato(indice));
  heroPedirLogo(cat_item_exato(indice), ajustes_home_layout(), focoHero);
  // Neighbours' logo: logo level (it cuts through the backgrounds) and the SAME ceiling as the hero, so that the arrival does not
  // promote or decode again.
  for (int k = 1; k < n; k++)
    heroPedirLogo(cat_item_exato(lista[k]), ajustes_home_layout(), focoHero);
}
static void heroAquecerVizinhos(Uint32 agora) {
  int n = heroNLista(), pos, d;
  if (heroAtual != heroVizBase) { heroVizBase = heroAtual; heroVizFeito = 0; heroVizTentaEm = 0; }
  if (n < 2 || heroVizFeito == 3) return;
  if (heroVizTentaEm && agora - heroVizTentaEm < 250) return;
  heroVizTentaEm = agora ? agora : 1;
  pos = heroPosDe(heroAtual);
  if (pos < 0) return;
  for (d = -1; d <= 1; d += 2) {
    const int bit = d < 0 ? 1 : 2;
    int viz = heroIdxEm((pos + d + n) % n);
    const char *arte;
    if (heroVizFeito & bit) continue;
    if (viz < 0 || viz == heroAtual || (d > 0 && n == 2)) { heroVizFeito |= bit; continue; }
    // The logo goes BEFORE the art and without waiting for it: requested as a logo (level 2) it cuts the queue of the backgrounds,
    // which is where the warm-up at 128 px (level 0) was stuck. The neighbour's logo used to arrive after the turn.
    heroPedirLogo(cat_item_exato(viz), ajustes_home_layout(), focoHero);
    arte = arte_por_identidade(viz, 2);
    if (!arte) continue;
    heroVizFeito |= bit;
    (void)tex_obter_hero_quente(arte);
    printf("[hero] pre-busca vizinho %s hash=%08lx\n", d < 0 ? "anterior" : "proximo",
           tex_hash_public(arte));
    fflush(stdout);
  }
}

static void colecaoPasso(float dt, Uint32 agora);
static void home_atualizar_(float dt, Uint32 agora) {
  curadoria_passo();   // the Herói row's curation, in its own time (curadoria.h)
#ifdef NV_TOUCH_UI
  if (!telefoneui_ativo()) { toqueHomeLimpar(); toqueHeroCancelar(); }
#endif
  sincronizarFileiras();
  // THE FRIENDS ROW has as many columns as faces (+ "Adicionar"), and this changes without the catalog changing (a new friend
  // arrives from recomenda.c).
  for (int r = 0; r < nFileiras; r++) {
    if (fileiras[r].tipo != FILEIRA_SOCIAL) continue;
    int focada = !focoHero && foco.fileira == r, c = foco.coluna;
    amigosfil_atualizar(dt, focada, focada ? &c : NULL);
    int nc = amigosfil_n_colunas();
    // THE CATALOG ROW THAT ANSWERED EMPTY (state 1) stays without a column when there is no friend at all: the invitation only lives
    // in the reserved place (ini < 0), and an empty header does not receive focus (tests/fimfileira).
    if (amigosfil_convite() && fileiras[r].ini >= 0) {
      for (int q = 0; q < cat_n_fileiras(); q++) {
        const CatFileira *cf = cat_fileira(q);
        if (cf && !strcmp(cf->chave, "social_activity")) { if (cf->n == 0) nc = 0; break; }
      }
    }
    if (fileiras[r].n != nc || fileiras[r].verTudo) {
      fileiras[r].n = nc; fileiras[r].verTudo = 0;
      if (r < FOCUS_MAX_FILEIRAS) foco.nColunas[r] = nc;
    }
    if (focada) {
      if (c >= nc) c = nc - 1;
      if (c < 0) c = 0;
      foco.coluna = c;
      if (r < FOCUS_MAX_FILEIRAS) foco.colunaLembrada[r] = c;
    }
  }
  // First beat of the living home: anchors the carousel's idleness to "now", not to the zero of the BSS (see the note in heroUltTecla).
  if (!heroUltTecla) heroUltTecla = agora;

  // Home keeps updating the catalog and progress while a details/player screen is in front, but the hero cannot change hidden. If the
  // swap won in that interval, the return would show an art that was never observed, and the logo selection could diverge from the
  // details that has just closed. The clock is rearmed on return, preserving the visible choice.
  const int heroOculto = detail_aberto() || player_aberto() || homeOculta || homePainel;
  if (homePainel) homePainelFoi = 1;
  static int heroOcultoAntes;
  if (heroOculto) {
    if (!heroOcultoAntes) {
      // A wish armed before the opening cannot be carried out by the drawing that still shows underneath during the transition.
      heroDesejado = -1;
      heroPendenteEm = agora;
    }
    heroUltTecla = agora;
    heroOcultoAntes = 1;
  } else if (heroOcultoAntes) {
    heroUltTecla = agora;
    heroPendenteEm = agora;
    heroTrocaEm = agora + heroIntervaloMs();
    heroDesejado = -1;
    heroOcultoAntes = 0;
    // Closing the panel is not "coming back from another screen" (the copy keeps fileirasVistasEm fresh, see home_fileiras_vistas),
    // so `reentra` does not fire. Whoever had gone back one title on home (heroAutoDesligado) was left without the carousel until
    // leaving and entering again.
    if (homePainelFoi) heroAutoDesligado = 0;
    homePainelFoi = 0;
  }

  const int motionReduzido = ajustes_animacoes_reduzidas();
#ifdef NV_TOUCH_UI
  toqueHeroAtualizar(dt, agora, heroOculto, motionReduzido);
#endif
  if (okPressionando && foco_pode_pressao_longa())
    // THE SAME NV_HOLD_MS as the rest of the app: the bar that fills on screen IS the trigger, so it cannot run on its own clock.
    // Here there was an NV_HOLD_FEEDBACK_MS of 110 ms, and it was that one which opened the menu.
    okHold = anim_clamp((agora - okDesde) / (float)NV_HOLD_MS, 0.0f, 1.0f);
  else if (!okPressionando)
    okHold = 0.0f;
  { const float p = anim_clamp((okHold - OK_ANEL_INI) / (1.0f - OK_ANEL_INI), 0.0f, 1.0f);
    const int aperta = okPressionando && !focoHero;
    okDip = aperta && p > 0.0f ? anim_mola(okDip, PRESSDIP_ESCALA - OK_AFUNDA * anim_suave(p), dt, 30.0f)
                               : pressdip_passo(okDip, aperta, dt);
    if (aperta && p > 0.0f) {
      okAnel = p; okAnelA = 1.0f;
      okAnelFil = foco.fileira; okAnelCol = foco.coluna;
    } else if (okAnelA > 0.0f) {
      // Let go early, the light runs back; at the threshold it stays closed and melts into the menu.
      if (okAnel < 0.97f) okAnel = anim_mola(okAnel, 0.0f, dt, 18.0f);
      else okAnel = 1.0f;
      okAnelA = anim_mola(okAnelA, 0.0f, dt, okAnel >= 1.0f ? 7.0f : 9.0f);
      if (okAnelA < 0.01f || okAnel < 0.01f) okAnelA = okAnel = 0.0f;
    }
    // Casa (2026-12-15): with the menu open the press is over. Left to the springs, the sunken card and the
    // red light finished their way back only after Back, under the white focus ring, which the owner saw as a
    // strange flash. They settle while the menu covers the card, so Back finds it already at rest.
    if (ctx_aberto() && !okPressionando) { okDip = 1.0f; okAnel = okAnelA = 0.0f; }
    if (okClique > 0.0f) okClique = fmaxf(0.0f, 1.0f - (float)(SDL_GetTicks() - okCliqueEm) / (OK_CLIQUE_S * 1000.0f)); }
  if (okPressionando && okHold >= 1.0f && !okLongDisparado) {
    okLongDisparado = 1;
    okConsumirSoltura = 1;
    okPressionando = 0;
    okDesde = 0;
    // The context menu still owns the actions and the UI. Home fires just once at the threshold and consumes the next KEYUP.
    abrirMenuCartaz();
  }

  // The catalog may shrink between two responses. Normalising the carousel's indices prevents a stale state from falling into the
  // wrap of cat_item().
  { int total = nAcervoHero();
    if (heroAtual < 0 || heroAtual >= total) heroAtual = 0;
    // START INSIDE THE SET, AND ONLY WHEN THE HIGHLIGHT IS IN COMMAND.
    //
    // `focoHero` is the condition that was missing, and its absence was a defect of the whole screen: on the rows the hero follows
    // the CARD in focus, and the card is almost never among the ten of the set. Without this guard, the next frame after each move
    // saw `heroAtual` "outside the list" and returned it to the first item. The art went back to the same title at every step, which
    // is the "stuck on Tenet and flickering even while moving" the owner reported.
    //
    // With the highlight in focus the rule still holds and is still needed: there the counter "3 / 10" has to match the art, and a
    // `heroAtual` outside the set has no position to show.
    if (!heroOculto && focoHero && heroNLista() > 0 && heroPosDe(heroAtual) < 0
#ifdef NV_TOUCH_UI
        && !toqueHero.estado
#endif
        ) {
      int primeiro = heroIdxEm(0);
      // Casa (2026-12-14): compact styles: back from the rows the hero slides to the title it had before,
      // through the usual swap (which waits for the picture), and not with a cut to the first one.
      if (nuvCompacto() && primeiro >= 0) {
        if (heroDesejado < 0 || heroPosDe(heroDesejado) < 0) {
          int volta = heroUltLista >= 0 && heroPosDe(heroUltLista) >= 0 ? heroUltLista : primeiro;
          heroPendente = heroDesejado = volta;
          heroPendenteEm = heroDesejadoEm = agora;
          heroDirDesejado = -1;   // Casa (2026-12-14): it slides back, the rows are "after" the list
          heroDirVDesejado = nuvCtxFil >= 0 ? -1 : 0;   // Casa (2026-12-15): back up to the list: from above
          nuvDesFil = -1;
          heroTempoInicio(volta);
        }
      } else {
      if (primeiro >= 0) heroAtual = heroAnterior = heroPendente = primeiro;
      heroDesliza = 1.0f;
      }
    }
    if (focoHero && heroPosDe(heroAtual) >= 0) {
      heroUltLista = heroAtual;
      // Casa (2026-12-14): back up before a row's title had come in: that wish is dropped, not shown and undone.
      if (nuvCompacto() && !heroOculto) {
        if (heroDesejado >= 0 && heroPosDe(heroDesejado) < 0) { heroDesejado = -1; heroDirDesejado = 0; }
        if (heroDesejado < 0) heroPendente = heroAtual;
      }
    }
    if (heroAnterior < 0 || heroAnterior >= total) heroAnterior = heroAtual;
    if (heroPendente < 0 || heroPendente >= total) heroPendente = heroAtual;
  }

  // THE HERO FOLLOWS THE FOCUS. Owner's request, and a DELIBERATE DEVIATION from the web app: I measured twice with the focus really
  // moving (the card changed from "54 minutos restantes" to "1h 12m restantes") and the art of `.home-hero-backdrop` stayed the same.
  // On the web it does not follow the selection. It is recorded here so nobody "corrects" this back thinking it is a deviation: it is
  // a chosen improvement, not an error.
  //
  // While there is focus on a card, the automatic carousel does not run: two sources moving the same art would produce swaps on top of
  // the user's choice.
  if (!heroOculto
#ifdef NV_TOUCH_UI
      && !toqueHero.estado
#endif
      ) {
  {
    int alvo = -1;
    // WITH THE HIGHLIGHT IN FOCUS, the art is chosen by it, by the arrow or by the carousel, and not by the card left behind in the rows.
    // Casa (2026-12-17): "Static highlight" (Reddit): the highlight keeps its title while the person walks
    // the rows, and does not rotate either until the focus goes back up to it.
    if (!focoHero && !ajustes_hero_parado() && foco.fileira >= 0 && foco.fileira < nFileiras) {
      int i = fileiraItemIndice(&fileiras[foco.fileira], foco.coluna);
      if (fileiras[foco.fileira].tipo == FILEIRA_CATALOGOS)
        i = -1;
      else if (foco.coluna >= fileiras[foco.fileira].n) i = -1;
      // Casa (2026-12-14): on "Continue watching" the hero stays on (or goes back to) the carousel's title,
      // dimmed: the row's own open card already tells everything about the episode.
      if (nuvFilaContinua()) {
        int v = heroPosDe(heroAtual) >= 0 && nuvCtxFil < 0 ? heroAtual
              : heroUltLista >= 0 && heroPosDe(heroUltLista) >= 0 ? heroUltLista : heroIdxEm(0);
        if (v >= 0) i = v;
      }
      if (i >= 0 && i < cat_n()) alvo = i;
    }
    // SWAP ONLY WITH THE FOCUS AT REST. `heroPendente` is the candidate. While the owner walks along the row it changes at each step and
    // the clock restarts, so no swap gets to happen. When the focus stops for NV_HERO_REPOUSO_MS, the candidate becomes the hero.
    //
    // This is not only aesthetics: each swap asks for a 1920 texture (~8 MB), and crossing a row asked for a dozen of them in two seconds.
    // The cache overflowed and evicted the visible posters. See the note in layout.h.
    if (alvo >= 0 && alvo != heroPendente) {
      heroInfoItem = -1;
      heroPendente = alvo;
      heroTempoInicio(alvo);
      heroPendenteEm = agora;
      // WARM THE FILE NOW, at the focus step and not at the swap step. The 1920 request only happened when the candidate became the desired
      // hero, after the rest, and the download plus decode of a full-screen art does not fit in the NV_HERO_ESPERA_MS deadline: the #39 log
      // measured art arriving between ~700 ms and ~8.6 s AFTER the overrun. tex_arquivo downloads to the disk cache for a 128 px request
      // (cents of texture, not the ~8 MB of the hero), and whoever crosses the row quickly has the decode discarded by pedidoObsoleto before
      // it becomes a texture. When the swap finally happens, garantirLocal finds the file on disk and only the decode remains.
      { const char *quente = arte_por_identidade(alvo, 2);
        if (quente) tex_arquivo(quente);
        // Casa (2026-12-14): and the small picture of the carousel card, the one shown until the big one is ready.
        if (quente && nuvCartao()) (void)tex_obter_larg(quente, NV_NUV2_PEQ_W); }
      // Returned to the art that is already on air: cancels the swap that has not happened yet, otherwise it would fire later without anyone
      // having asked for it.
      if (heroPendente == heroAtual) heroDesejado = -1;
    }
    if (alvo >= 0 && agora - heroPendenteEm >= 300u)
      heroPreBuscarInfo(alvo);
    else if (focoHero && agora - heroUltTecla >= 300u)
      heroPreBuscarInfo(heroDesejado >= 0 ? heroDesejado : heroAtual);
    // Casa (2026-12-14): the carousel follows the focused card too (the owner missed it at once); its
    // neighbours and bars leave while it does, see nuvListaA.
    if (alvo >= 0 && heroPendente != heroAtual &&
        agora - heroPendenteEm >= NV_HERO_REPOUSO_MS) {
      // It only ANNOUNCES the wish. The drawing carries out the swap, when the new art's texture is ready. See heroDesejado.
      if (heroDesejado != heroPendente) heroDesejadoEm = agora;
      heroDesejado = heroPendente;
      heroDirDesejado = 0;   // seguir o cartaz nao e carrossel: esvanece
      heroDirVDesejado = 0;
      if (nuvCompacto()) {   // Casa (2026-12-14): here it does slide, towards where the focus went
        nuvDesFil = nuvFilaContinua() ? -1 : foco.fileira;
        nuvDesCol = foco.coluna;
        heroDirDesejado = nuvDirecao(nuvDesFil, nuvDesCol);
        // Casa (2026-12-15): another row (or the list): vertically, down when the focus went down.
        if (nuvCartao() && !nuvFilaContinua() && nuvDesFil != nuvCtxFil)
          heroDirVDesejado = nuvDesFil < 0 ? -1 : nuvCtxFil < 0 ? 1 : nuvDesFil > nuvCtxFil ? 1 : -1;
      }
    } else if (alvo < 0 && agora >= heroTrocaEm &&
               (focoHero || (!nuvCompacto() && !ajustes_hero_parado())) &&   // Casa (2026-12-14): compact styles rotate only with the focus up there; 2026-12-17: static highlight neither
               // Casa (07/12/2026): with a single title (a Movies/Series tab can leave just one)
               // there is nothing to rotate to, and announcing heroAtual as the wish would never be
               // cleared and would hold the hero trailer forever.
               heroNLista() > 1 &&
               (!focoHero || agora - heroUltTecla >= HOME_HERO_OCIO_MS) &&
               !heroAutoDesligado &&
               // With the trailer playing, preparing, or still inside the finite source window, the carousel waits. If the setting is turned off or
               // the deadline expires, heroTrailerSegurando releases the rotation in the same frame and home_trailer_passo closes the old element.
               !heroTrailerSegurando(agora) &&
               !heroNuvEsperaTrailer(agora)) {   // Casa (2026-12-18): the compact hero's trailer is about to start
      // With no card in focus, it schedules the next item and lets the drawing carry out the swap only when the texture or the placeholder
      // is already ready.
      // THE SAME LIST THAT THE ARROW WALKS. The carousel went through the whole catalog. With the counter on screen that would become a
      // "3 / 281" that nobody walks through and that contradicts what the arrow does.
      int total = heroNLista();
      int pos = heroPosDe(heroAtual);
      int proximo = total > 0 ? heroIdxEm(((pos < 0 ? 0 : pos) + 1) % total) : 0;
      if (proximo < 0) proximo = 0;
      heroPendente = proximo;
      heroTempoInicio(proximo);
      heroPendenteEm = agora - NV_HERO_REPOUSO_MS;
      // The carousel also gets the warm file: the next item is already known here, well before the wait deadline starts counting.
      { const char *quente = arte_por_identidade(proximo, 2);
        if (quente) tex_arquivo(quente); }
      if (heroDesejado != proximo) heroDesejadoEm = agora;
      heroDesejado = proximo;
      heroDirDesejado = 1;   // the carousel always moves to the next one
      heroDirVDesejado = 0;
      nuvDesFil = -1;
      heroTrocaEm = agora + heroIntervaloMs();
      // Casa (2026-12-18): after a trailer, the next title waits the full time again (no trailer after trailer).
      if (heroNuvTocou) { heroFocoDesde = agora ? agora : 1u; heroNuvTocou = 0; }
    }
    // PRE-FETCH (see heroPreItem): the SAME conditions as the automatic swap above, only NV_HERO_PRE_MS earlier, with ONE difference, on
    // purpose: the trailer BEING SEARCHED or prepared does not prevent the pre-fetch. Measured on the C9 (08/10, 2.0.3): no `pre-busca` line
    // in two sessions, because each title of the carousel has its trailer search (`[trailer] apple ...`, `[trailer] imdb ...`) and
    // heroTrailerSegurando holds the carousel during it. When the search ends, heroTrocaEm has already expired and the swap happens in the same
    // frame, without the 3 s window. That search time is short and limited (heroTrailerMaxEspera), so pre-fetching during it costs one extra
    // art for a few seconds. With the trailer PLAYING, nothing: it can last minutes and the art would sit occupying memory.
    // Hero in command and no turn in progress: it warms the neighbours (see heroVizBase). With a card in focus (alvo>=0) the hero follows the
    // card, and during the turn (heroDesejado>=0) the request for the one arriving is the one that counts.
    if (alvo < 0 && heroDesejado < 0 && !homeOculta) heroAquecerVizinhos(agora);
    heroPreItem = -1;
    { const int janela = agora + NV_HERO_PRE_MS >= heroTrocaEm;
      const int seg = heroTrailerSegurando(agora);
      const int tocando = heroTrailerTocando();
      if (alvo < 0 && heroDesejado < 0 && !heroAutoDesligado && janela &&
          (!focoHero || agora + NV_HERO_PRE_MS - heroUltTecla >= HOME_HERO_OCIO_MS) &&
          (!seg || !tocando)) {
        int total = heroNLista();
        int pos = heroPosDe(heroAtual);
        int proximo = total > 0 ? heroIdxEm(((pos < 0 ? 0 : pos) + 1) % total) : 0;
        if (proximo < 0) proximo = 0;
        if (proximo != heroAtual) heroPreItem = proximo;
      }
      // DIAGNOSIS: the window opened and the pre-fetch did not happen. It says what prevented it. It is printed when the REASON changes (at
      // most every 5 s), or, with the same reason, once a minute. On the C9 there were 327 lines in 38 min.
      if (janela && heroPreItem < 0) {
        const unsigned sig = (unsigned)(alvo >= 0) | (unsigned)(heroDesejado >= 0) << 1 |
                             (unsigned)heroAutoDesligado << 2 | (unsigned)seg << 3 |
                             (unsigned)tocando << 4 | (unsigned)focoHero << 5;
        const Uint32 desde = agora - heroPreDiagEm;
        if (heroPreDiagEm == 0 || (sig != heroPreDiagSig && desde >= 5000) || desde >= 60000) {
          heroPreDiagSig = sig; heroPreDiagEm = agora ? agora : 1;
          printf("[hero] pre-busca nao saiu: alvo=%d desejado=%d autoDesligado=%d "
                 "segurando=%d tocando=%d focoHero=%d ocio=%d lista=%d\n",
                 alvo, heroDesejado, heroAutoDesligado, seg, tocando, focoHero,
                 (int)(agora - heroUltTecla), heroNLista());
          fflush(stdout);
        }
      }
    }
  }
  }
  // Expansion clock. It resets on each movement and counts only while the focus is still.
  expDt = dt > 0.1f ? 0.1f : dt;
  if (ajustes_expandir_poster() && !homeRetratoTelefone()) {
    static Uint32 espera;
    if (foco.fileira != expFileira || foco.coluna != expColuna) {
      espera = expDesde && agora - expDesde < EXP_RAPIDO_MS ? EXP_RAPIDO_ESPERA : 0u;
      expMudarFoco(foco.fileira, foco.coluna);
      expDesde = agora ? agora : 1u;
    }
    // POSTER MENU OPEN = THE CARD DOES NOT EXPAND (owner, 03/10: "if the context menu is open, the card does not expand"). The clock does not run and the spring stays where it is: what already opened stays open,
    // what has not opened waits. On closing, the delay count restarts from zero, with no jump.
    if (ctx_aberto() || (okPressionando && okHold > 0.0f)) {
      if (!expAbrindo) expDesde = agora;
    } else {
      // A LANDSCAPE row (and the continue-watching one) already shows the wide art: there is nothing to expand into.
      Uint32 atraso = (Uint32)(ajustes_expandir_poster_atraso() * 1000.0f);
      if (atraso < espera) atraso = espera;
      if (focoHero || ilha_pip_focado() || !podeExpandir(foco.fileira)) {   // Casa (13/12): the PiP has the focus, not the card
        expAbrindo = 0; expDesde = agora; }
      else if (agora - expDesde >= atraso && !expAbrindo && expPronta) expAbrindo = 1;
      expAbre = anim_mola2_reduzida(&expV, expAbre, expAbrindo ? 1.0f : 0.0f, dt, NV_MOLA2_EXP, motionReduzido);
      // Casa (2026-12-15): item 14, the owner finds the portrait-to-landscape opening not smooth. One log line per
      // opening (frames, worst gap between frames, gaps over 20 ms) so the next round on the TV says whether it
      // stutters and how much, instead of guessing from the generic [quadro] lines.
      // Casa (2026-12-15): also where the slow frames fall (opening fraction and trailer state), so the fix
      // can target the right moment: the start of the spring, the dissolve, or the tail where the trailer opens.
      { static Uint32 mIni, mAnt; static int mN, mLentos; static float mPior; static char mOnde[96];
        if (expAbrindo && expAbre < 1.0f) {
          if (!mIni) { mIni = agora ? agora : 1u; mAnt = agora; mN = 0; mLentos = 0; mPior = 0.0f; mOnde[0] = 0; }
          else { float g = (float)(agora - mAnt); mAnt = agora; mN++;
                 if (g > mPior) mPior = g;
                 if (g > 20.0f) {
                   size_t L = strlen(mOnde);
                   if (mLentos < 6 && L + 16 < sizeof mOnde)
                     snprintf(mOnde + L, sizeof mOnde - L, " %.0fms@%.2f%s", g, expAbre, trailer_aberto() ? "T" : "");
                   mLentos++; } }
        } else if (mIni) {
          if (expAbrindo && mN > 0)
            printf("[exp] abertura %u ms, %d quadros, pior %.0f ms, %d acima de 20 ms:%s\n",
                   agora - mIni, mN, mPior, mLentos, mOnde);
          mIni = 0;
        } }
      if (expAbrindo && expAbre > 0.9995f) expAbre = 1.0f;
      if (!expAbrindo && expAbre < 0.002f) expAbre = 0.0f;
    }
    for (int i = 0; i < nExpFecha; ) {
      ExpFecha *x = &expFecha[i];
      x->abre = anim_mola2_reduzida(&x->v, x->abre, 0.0f, dt, NV_MOLA2_EXP, motionReduzido);
      if (x->abre < 0.002f) expFecha[i] = expFecha[--nExpFecha];
      else i++;
    }
  } else expZerar();

  { int alvo = palcoFundoDestino();
    if (alvo != PALCO_ATUAL) palcoFundoItem = fileiraItemIndice(&fileiras[foco.fileira], foco.coluna);
    if (alvo != palcoFundoAlvo) {
      palcoFundoAlvo = alvo; palcoFundoT = 0.0f;
      palcoFundoInicio = palcoFundoAlpha;
    }
    palcoFundoT = fminf(1.0f, palcoFundoT + dt * 1000.0f / NV_HERO_FADE_MS);
    if (motionReduzido) palcoFundoT = 1.0f;
    if (palcoFundoModo != palcoFundoAlvo) {
      palcoFundoAlpha = palcoFundoInicio * (1.0f - anim_saida(palcoFundoT));
      if (palcoFundoT >= 1.0f) {
        palcoFundoModo = palcoFundoAlvo; palcoFundoT = 0.0f; palcoFundoInicio = 0.0f;
      }
    } else palcoFundoAlpha = palcoFundoModo == PALCO_PRETO ? 0.0f : palcoFundoT >= 1.0f ? 1.0f :
      palcoFundoInicio + (1.0f - palcoFundoInicio) * anim_saida(palcoFundoT);
    float k = motionReduzido ? 1.0f : dt * 1000.0f / NV_HERO_FADE_MS;
    palcoItemA = fminf(1.0f, palcoItemA + k);
  }

  if (heroSai > 0.0f) {
    heroSai -= dt * (1000.0f / (nuvCompacto() ? NV_NUV2_FADE_MS : NV_HERO_FADE_MS));
    if (heroSai < 0.0f) heroSai = 0.0f;
    heroEntra = motionReduzido ? 1.0f : 1.0f - heroSai;
  } else {
    heroEntra = 1.0f;
  }
  nuvContextoPasso(dt, motionReduzido);
  colecaoPasso(dt, agora);
  if (heroDesliza < 1.0f && heroVertDir != 0) {
    // Casa (2026-12-15): the vertical row change is timed; a long frame only stretches it (capped step), and
    // another title already asked hurries it, like the compact slide below.
    float d = dt > 1.0f / 30.0f ? 1.0f / 30.0f : dt;
    if (heroDesejado >= 0) d *= 2.0f;
    nuvOff = nuvVel = 0.0f;
    heroDesliza = motionReduzido ? 1.0f : heroDesliza + d * (1000.0f / NV_NUV2_VERT_MS);
    if (heroDesliza >= 1.0f || !nuvCartao()) { heroDesliza = 1.0f; heroVertDir = 0; }
  } else if (heroDesliza < 1.0f && nuvCartao() && !homeRetratoTelefone()) {
    float d = dt > 1.0f / 30.0f ? 1.0f / 30.0f : dt, c = nuvVel + nuvW * nuvOff, e = expf(-nuvW * d);
    nuvOff = (nuvOff + c * d) * e;
    nuvVel = (nuvVel - nuvW * c * d) * e;
    if (motionReduzido || (fabsf(nuvOff) < 0.0005f && fabsf(nuvVel) < 0.01f)) { nuvOff = nuvVel = 0.0f; heroDesliza = 1.0f; heroAntesAnt = -1; }
    else heroDesliza = fminf(0.999f, fmaxf(0.0f, 1.0f - fabsf(nuvOff)));
  } else if (heroDesliza < 1.0f) {
    nuvOff = nuvVel = 0.0f;
    // Casa (2026-12-14): compact styles: a long frame (a texture upload) no longer makes the cards jump,
    // it only makes the slide last a little longer; with another title already asked it hurries up.
    float ms = nuvCompacto() ? NV_NUV2_DESLIZA_MS : NV_HERO_DESLIZA_MS, d = dt;
    if (nuvCompacto()) { if (d > 1.0f / 30.0f) d = 1.0f / 30.0f; if (heroDesejado >= 0) d *= 2.0f; }
    heroDesliza = motionReduzido ? 1.0f : heroDesliza + d * (1000.0f / ms);
    if (heroDesliza > 1.0f) heroDesliza = 1.0f;
  }

  // The automatic focus walk was only there to see the prototype moving with nobody at the controls. With the app navigable it gets in the
  // way: it steals the focus in the middle of any test.

  for (int r = 0; r < nFileiras; r++) {
    int nAnim = fileiras[r].n + (fileiras[r].verTudo ? 1 : 0);
    if (nAnim > MAX_CARDS) nAnim = MAX_CARDS;
    for (int c = 0; c < nAnim; c++) {
      // ONE FOCUS AT A TIME. With the highlight in focus, the card left behind kept its ring lit: the screen showed two selected places and the
      // D-pad only obeyed one of them. The `foco` is not zeroed. It keeps where the person was, and that is where down returns to.
      float alvo = (!focoHero && !ilha_pip_focado() && focus_indice(&foco, r, c)) ? 1.0f : 0.0f;
      animFoco[r][c] = motionReduzido
                     ? alvo
                     : anim_mola(animFoco[r][c], alvo, dt,
                                 alvo > animFoco[r][c] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
      if (fileiras[r].tipo == FILEIRA_CONTINUE)
        cwZoom[r][c] = anim_mola2_reduzida(&cwZoomV[r][c], cwZoom[r][c], alvo, dt,
                                           NV_NUV_CW_ZOOM_W, motionReduzido);
    }
    { float alvoFil = (!focoHero && foco.fileira == r) ? 1.0f : 0.0f;
      animFocoFil[r] = motionReduzido ? alvoFil
                      : anim_mola(animFocoFil[r], alvoFil, dt, NV_MOLA_FOCO); }
#ifdef NV_TOUCH_UI
    if (toqueLivreX[r]) scrollX[r] = anim_clamp(scrollX[r], 0.0f, toqueHomeMaxX(r));
#endif
    // Finish an interrupted row's spring; stale velocity also blocks idle prefetch (#579).
    if ((r == foco.fileira || velX[r] != 0.0f)
#ifdef NV_TOUCH_UI
        && !toqueLivreX[r]
#endif
       ) {
      // It scrolls only what is needed for the focused item to fit in the usable area. Shifting proportionally to the column, as it was, threw
      // the first card off the screen as soon as the focus went to the second: content disappeared on the left without the user having walked
      // that far.
      // The margin covers EVERYTHING the focused card has outside its resting box: scale, 16:9 opening and ring. See sobraDireitaFoco (#103).
      // `expAbre` only applies to the column that is open: the target follows the opening while it happens, and the row slides along with it
      // instead of letting the card grow off the screen.
      int col = r == foco.fileira ? foco.coluna : foco.colunaLembrada[r];
      // Casa (2026-12-12): the target is the OPEN card from the first frame. Chasing a card
      // that grows made the row start, slow down and start again during the opening.
      float abre = r == expFileira && col == expColuna && expAbrindo ? 1.0f : 0.0f;
      float alvo = alvoScrollFil(r, col, scrollX[r], abre);
      // Casa (2026-12-17): with fast horizontal navigation the spring is much stiffer, so a remote that repeats
      // quickly never leaves the row trailing several cards behind the focus.
      if (fileiras[r].tipo != FILEIRA_PALCO)
        scrollX[r] = anim_mola2_reduzida(&velX[r], scrollX[r], alvo, dt,
                                       ajustes_navegacao_horizontal_rapida() ? NV_MOLA2_SCROLL * 2.5f
                                                                              : NV_MOLA2_SCROLL,
                                       motionReduzido);
    }
  }

  // THE FOCUSED ROW ALWAYS STAYS AT THE SAME Y, and the ones above DISAPPEAR.
  //
  // Observed in the owner's two reference captures: with the focus on "Continuar assistindo", that title appears at the same height where,
  // going down one row, "For You - Filme" appears. The previous row does not go up; it stops being drawn. In his words: "when you go down one line, things disappear and do not rise."
  //
  // What was here was a CAMERA: it kept the focused row inside a viewport and scrolled the minimum necessary. That slides everything up, and that
  // is what made the hero text pass over the title of the row.
  //
  // The offset is the sum of the rows BEFORE the focused one, so the top of the focused one falls exactly on NV_SHELF_TOP. It keeps the spring:
  // the sharp jump between rows of different heights reads as a cut, not as navigation.
  float alvoY = 0.0f;
  if (focoHero) {
    // NEGATIVE SCROLL: the rows are drawn at NV_SHELF_TOP - scrollY, so pushing them down is the same usual movement with the sign
    // flipped. The spring that already exists does the going and the coming back, and there is no second clock to fall out of step
    // with the first.
    alvoY = -empurraHero();
  } else {
    int r = foco.fileira;
    for (int i = 0; i < r && i < nFileiras; i++)
      alvoY += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(i) + fileiraGap();
    if (layoutHome() == HOME_LAYOUT_DINAMICA) alvoY = dinRolagemCentrada(r, alvoY);
  }
  { // Casa (07/12/2026): Nuviofy, focus on the rows: they rise under the hero synopsis.
    // Casa (2026-12-14): not in the compact styles, where the rows never move.
    float sobe = (ajustes_home_nuviofy() && !nuvCompacto() && layoutHome() == HOME_LAYOUT_MODERNA &&
                  !focoHero) ? ANC(NV_NUV_SHELF_SOBE) : 0.0f;
    alvoY += sobe;
    nuvSubida = anim_mola2_reduzida(&nuvSubidaVel, nuvSubida, sobe, dt, NV_MOLA2_SCROLL, motionReduzido);
    if (nuvSubida < 0.0f) nuvSubida = 0.0f;
  }
  { // Casa (2026-12-18): the tall carousel card pushes the rows down by nuvDesce. The spring keeps its own
    // coordinate (the offset comes off before it runs and goes back after), and the drawing, which reads
    // scrollY, sees rows and card bottom move on the same 150 ms curve.
    float d0 = nuvDesce();
    scrollY += d0;
    scrollY = homeScrollYPasso(alvoY, dt, motionReduzido);
    nuvAltaPasso(dt, motionReduzido);
    if (ajustes_home_opera()) operaPasso(dt, motionReduzido, nFileiras);   // Casa (2026-12-18)
    scrollY -= nuvDesce();
  }
  for (int r = 0; r < nFileiras && r < MAX_FIL; r++)
    (void)anim_borda_passo(&bordaFil[r], dt, motionReduzido);
  (void)anim_borda_passo(&bordaPag, dt, motionReduzido);

  // Keeps a live snapshot for the next incremental publish. The synchroniser still uses posCapturar as a fallback in the tests and
  // in the paths that do not go through this loop, but on the normal start this snapshot is taken before a worker swaps the catalog block.
  posCapturar();

}

// ---------- Dinamica background: COLOUR ONLY ------------------------------------
//
// The old background (the title's art blurred behind the rows, plus the glass shelf on the focused row) cost too much on the C9 and was
// removed. What is left is a COLOUR: a vertical gradient of a single colour, taken from the palette that the live colour (corviva.c)
// has ALREADY extracted from the focused title's art. No extra decode and no extra baking, and a single opaque quad per frame
// (gfx_fundo_din_desenhar).
// The colour CROSSES from the previous one to the new one (~0.45 s), or cuts sharply with reduced animations. Without a palette (grey
// art, or not yet decoded) it keeps the colour it had; without ANY, the usual grey.
//
// The palette is the highlight's: only the art requested at the hero's ceiling is annotated. With the highlight off, the source is the
// art of the first card of the focused row, and it only has colour if it has already been seen as a highlight (corviva.txt remembers),
// so large art is never decoded just to tint the background.
// Background modes (ajustes_fundo_din, #205). The owner saw the whole background flash colour at each title ("fica feio", it looks ugly),
// so the DEFAULT is a single colour:
//   Cinza    #1C1C1E, the dark grey of tvOS (dark systemGray6). Flat, never changes.
//   Cor      the colour chosen in Settings, darkened to the background level (OKLab, fixed L): full "Branco" or "Dourado" would kill the text contrast.
//   Imersivo the colour of the title before, but held: L in a narrow band, chroma with a cap, a long transition (~1.2 s), and only after the focus settles (400 ms).
// Cinza and Cor are flat (drop 1); Imersivo and Cinza escuro use a gradient.
#define DIN_FUNDO_CINZA    0
#define DIN_FUNDO_COR      1
#define DIN_FUNDO_IMERSIVO 2
#define DIN_FUNDO_CINZA_ESCURO 3
#define DIN_QUEDA          0.34f   // Imersivo: what is left of the colour at the base of the screen
#define DIN_TROCA_TAU      0.11f   // s; troca de modo ou de cor fixa: ~0,45 s
#define DIN_IMERSIVO_TAU   0.30f   // s; ~1.2 s to settle, with no flicker
#define DIN_ASSENTA_MS     400u    // foco parado ha isto antes de retingir
#define DIN_IMERSIVO_L0    0.20f   // faixa de L (OKLab) do Imersivo: 0,05 de largura
#define DIN_IMERSIVO_L1    0.25f
static const float DIN_CINZA[3] = { 28 / 255.0f, 28 / 255.0f, 30 / 255.0f };   // #1C1C1E
static const float DIN_CINZA_ESCURO[3] = { 26 / 255.0f, 27 / 255.0f, 31 / 255.0f }; // #1A1B1F; base ~#0E0F12
static char  dinColArte[512];   // banner de colecao mostrado ("" = nenhum), ver dinArteColecao
static float dinColAlfa = 0.0f;
static float dinCor[3]  = { 28 / 255.0f, 28 / 255.0f, 30 / 255.0f };
static float dinAlvo[3] = { 28 / 255.0f, 28 / 255.0f, 30 / 255.0f };
static float dinQueda = 1.0f, dinQuedaAlvo = 1.0f;
static Uint32 dinUlt = 0, dinVistaDesde = 0;
static char dinArteVista[512], dinArteAssentada[512];
// `rgb` (sRGB) becomes a dark background of the same hue: L between l0 and l1 (follows the brightness of `rgb`), chroma * factor with cap `cap`.
static void dinTinge(const float rgb[3], float l0, float l1, float fator, float cap, float out[3]) {
  float lab[3], c, k;
  corviva_srgb_para_oklab(rgb, lab);
  c = sqrtf(lab[1] * lab[1] + lab[2] * lab[2]);
  k = c > 1e-5f ? fminf(c * fator, cap) / c : 0.0f;
  lab[0] = l0 + (l1 - l0) * fminf(fmaxf(lab[0], 0.0f), 1.0f);
  lab[1] *= k; lab[2] *= k;
  corviva_oklab_para_srgb(lab, out);
  for (int i = 0; i < 3; i++) out[i] = fminf(fmaxf(out[i], 0.0f), 1.0f);
}
static void dinCorDaArte(const char *arte) {
  CorvivaPaleta p;
  if (!arte || !arte[0] || !corviva_paleta(arte, &p) || !p.ok) return;   // mantem a cor
  dinTinge(p.acento, DIN_IMERSIVO_L0, DIN_IMERSIVO_L1, 0.45f, 0.045f, dinAlvo);
}
// One background step: picks the target of the mode and crosses dinCor to it. Returns dt.
static float dinPasso(Uint32 agora, const char *arte) {
  int modo = ajustes_fundo_din(), primeiro = !dinUlt;
  float dt = dinUlt ? (float)(agora - dinUlt) / 1000.0f : 0.0f, tau = DIN_TROCA_TAU, e;
  if (dt > 0.1f) dt = 0.1f;
  dinUlt = agora ? agora : 1u;
  if (modo == DIN_FUNDO_CINZA) {
    memcpy(dinAlvo, DIN_CINZA, sizeof dinAlvo); dinQuedaAlvo = 1.0f;
  } else if (modo == DIN_FUNDO_CINZA_ESCURO) {
    memcpy(dinAlvo, DIN_CINZA_ESCURO, sizeof dinAlvo); dinQuedaAlvo = 0.56f;
  } else if (modo == DIN_FUNDO_COR) {
    float c[3];
    ajustes_fundo_din_cor(c);
    dinTinge(c, 0.27f, 0.27f, 0.5f, 0.07f, dinAlvo); dinQuedaAlvo = 1.0f;
  } else {
    dinQuedaAlvo = DIN_QUEDA; tau = DIN_IMERSIVO_TAU;
    if (arte && arte[0] && strcmp(arte, dinArteVista)) {   // o foco andou: recomeca a espera
      snprintf(dinArteVista, sizeof dinArteVista, "%s", arte);
      dinVistaDesde = dinUlt;
    }
    if (arte && arte[0] && strcmp(dinArteVista, dinArteAssentada) &&
        (!dinArteAssentada[0] || dinUlt - dinVistaDesde >= DIN_ASSENTA_MS))
      snprintf(dinArteAssentada, sizeof dinArteAssentada, "%s", dinArteVista);
    dinCorDaArte(dinArteAssentada);
  }
  e = (primeiro || ajustes_animacoes_reduzidas()) ? 1.0f : 1.0f - expf(-dt / tau);
  for (int k = 0; k < 3; k++) dinCor[k] += (dinAlvo[k] - dinCor[k]) * e;
  dinQueda += (dinQuedaAlvo - dinQueda) * e;
  return dt;
}
// The art the colour comes from: the highlight's art when on air, or (without a highlight) the art of the first card of the focused row.
// The same choice as before, without texture.
static const char *dinArteDaCor(void) {
  const Fileira *f;
  int idx, deitado;
  if (dinColArte[0] && dinColAlfa > 0.3f) return dinColArte;   // colecao em foco
  if (ajustes_hero_ligado()) return arte_por_identidade(heroAtual, 2);
  if (foco.fileira < 0 || foco.fileira >= nFileiras) return NULL;
  f = &fileiras[foco.fileira];
  if (f->tipo == FILEIRA_SOCIAL || f->tipo == FILEIRA_CATALOGOS) return NULL;
  idx = fileiraItemIndice(f, 0);
  if (idx < 0) return NULL;
  deitado = editorial(f->tipo) || f->tipo == FILEIRA_LARGA ||
            f->tipo == FILEIRA_HEROI ||
            f->tipo == FILEIRA_CONTINUE || f->tipo == FILEIRA_RETORNO ||
            (f->tipo != FILEIRA_POSTER && f->tipo != FILEIRA_TOP10_NUM &&
             f->tipo != FILEIRA_TOP10 && ajustes_posteres_deitados());
  return arte_por_identidade(idx, deitado);
}
// THE COLLECTION BANNER IN DINAMICA. With the focus on a collection group the highlight has already scrolled out, so the banner of the
// focused folder comes in behind the row's header: the art from the top of the screen, dissolved into the background (the same
// GFX_VITRINE as the highlight, with no corner and no frame). One quad only, and only while the collection row is in focus. The art comes
// from the highlight cache, which already notes its colour for the background (dinArteDaCor).
#define DIN_COL_H 560.0f
static const char *dinColQuer(void) {
  const ColFolder *f;
  if (focoHero || foco.fileira < 0 || foco.fileira >= nFileiras) return "";
  if (fileiras[foco.fileira].tipo != FILEIRA_CATALOGOS) return "";
  if (foco.coluna < 0 || foco.coluna >= fileiras[foco.fileira].n) return "";
  f = col_folder(fileiras[foco.fileira].folders[foco.coluna]);
  return f ? col_banner(f) : "";
}
static void dinArteColecao(float dt) {
  const char *quer = dinColQuer();
  int reduz = ajustes_animacoes_reduzidas();
  if (strcmp(quer, dinColArte)) {   // another folder: erases the current one and changes at zero
    dinColAlfa = reduz ? 0.0f : dinColAlfa - dt * 4.0f;
    if (dinColAlfa <= 0.0f) {
      dinColAlfa = 0.0f;
      snprintf(dinColArte, sizeof dinColArte, "%s", quer);
    }
  } else if (dinColArte[0]) {
    dinColAlfa = reduz ? 1.0f : dinColAlfa + dt * 3.0f;
    if (dinColAlfa > 1.0f) dinColAlfa = 1.0f;
  } else dinColAlfa = 0.0f;
  if (dinColArte[0] && dinColAlfa > 0.004f) {
    GLuint t = tex_obter_hero(dinColArte);
    if (t) {
      GfxRect r = { 0.0f, 0.0f, NV_TELA_W, DIN_COL_H };
      gfx_tex_aspect_atual = tex_aspecto(dinColArte);
      gfx_rect(r, t, GFX_VITRINE, 0.92f, 0.28f, 1.0f, 0.0f, 0.0f, 0, 0,
               dinColAlfa * (1.0f - trailercinema_t(&heroCinema)));
      gfx_tex_aspect_atual = 0.0f;
    }
  }
}
static void desenhaFundoDin(Uint32 agora) {
  float dt = dinPasso(agora, dinArteDaCor());
  // A flat background needs no gradient shader; gfx_cor clears opaque full screens.
  if (dinQueda == 1.0f)
    gfx_cor((GfxRect){0, 0, NV_TELA_W, NV_TELA_H}, 0, dinCor[0], dinCor[1], dinCor[2], 1);
  else
    gfx_fundo_din_desenhar(dinCor, dinQueda);
  dinArteColecao(dt);
}

// ---------- Legacy modern layout hero ----------------------------------
//
// The media takes the right side of the top 650px; the text stays in the left block, and the rows scroll in an independent viewport below.
// The hero does not capture focus: spatial navigation starts at the first card, as in the legacy DOM.
// The art RECT of the hero in the last frame. The details screen reads this to start its backdrop EXACTLY where the art already was,
// instead of appearing out of nowhere: the background is the same as the title's, so it must not flicker or grow.
#ifndef NV_TOUCH_UI
static GfxRect heroArteRect = { 0, 0, NV_TELA_BASE_W, NV_TELA_BASE_H };
#endif
// Casa (2026-12-11): "Trailer in the hero" opened full screen in Nuviofy, because the
// Nuviofy backdrop is full-bleed and the trailer took the art's rectangle. The owner wants
// it only in the hero, "from the middle of the screen to the right, upwards", like Netflix:
// a 16:9 window on the right 60% of the width at the top of the art, dissolved by the
// hero's own left and foot ramps; the still art leaves as usual, so the rest is page.
static GfxRect heroTrailerJanela(GfxRect arte) {
  GfxRect v = arte;
  if (!ajustes_home_nuviofy()) return arte;
  // Casa (2026-12-14): compact styles: the whole height of the art, 16:9, against its right edge
  // (the right half of the screen in horizon and lineup, the right part of the carousel card).
  // Second pass: on the card the video is as wide as the card and starts at the top of the screen; only
  // the card's own rectangle is opened (see the hole in desenhaHero), the rest stays under the page.
  // Casa (2026-12-18): Mi Box, Opera: the focused card grows taller than width * 9/16, so a window that
  // started at the top of the screen ended ~190 px above the card's foot and the hole showed black there.
  // The window is now the card itself: trailer_recorte crops the source "cover" into its proportion, and
  // the rounded hole (gfx_furo_raio) clips the corners. No band, whatever the card's height.
  if (nuvCartao() && !homeRetratoTelefone()) return arte;
  if (nuvCompacto()) { v.w = arte.h * 16.0f / 9.0f; v.x = arte.x + arte.w - v.w; return v; }
  v.w = arte.w * 0.60f; v.h = v.w * 9.0f / 16.0f; v.x = arte.x + arte.w - v.w;
  return v;
}
#ifdef NV_TOUCH_UI
static void heroPublicarFoco(const CatItem *ci, float aTexto) {
  if (!telefoneui_ativo() || !focoHero || !ci || toqueHero.estado || aTexto <= 0.004f) return;
  itemFoco.indice = heroAtual;
  itemFoco.rect = heroArteRect;
  itemFoco.arte = arteDoItem(ci, NULL);
  itemFoco.titulo = ci->titulo;
  itemFoco.genero = ci->genero;
  itemFoco.meta = ci->meta;
  publicarItemFoco();
}
#endif
int home_streaming_barra(const int **pastas) {
  if (pastas) *pastas = streamBarra;
  return ajustes_home_layout() == HOME_LAYOUT_DINAMICA ? nStreamBarra : 0;
}

// The bar's pill (Dinamica layout, menu.c) only appears with the page at the top: 1 with the whole highlight on screen, 0 after ~140 px of scroll.
// Casa (2026-12-13): the mini PiP (ilha.c) sits right above the first row, beside the hero buttons, in
// real screen px. This is its bottom edge while the focus is on the hero.
float home_pip_base(void) {
  float y;
  TXT_INI();
  y = (topoFileiras() + empurraHero() + nuvDesce()) * gfx_escala_tela_txt() - 24.0f;   // Casa (2026-12-18): + tall carousel card
  TXT_FIM();
  return y;
}
int home_foco_hero(void) { return focoHero; }
float home_topo_fracao(void) {
  float f;
  // Top bar (#461): only with the focus on the highlight, like the pill on the scrolled page.
  // Casa (07/12/2026): in Nuviofy the tabs stay on screen, as in mockup D.
  if (ajustes_home_nuviofy()) return 1.0f;
  if (ajustes_home_layout() != HOME_LAYOUT_DINAMICA) return ajustes_menu_topo() ? (float)focoHero : 1.0f;
  f = 1.0f + dinHeroY() / 140.0f;
  return f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
}

void home_hero_rect(float *x, float *y, float *w, float *h) {
  GfxRect r = heroArteRect;
  // Dinamica with the highlight already scrolled out: the title's page grows from the CARD that opened it, and not from a strip nobody sees.
  if (layoutHome() == HOME_LAYOUT_DINAMICA && -dinHeroY() >= NV_DIN_ARTE_FADE_B - 60.0f && temItemFoco)
    r = itemFoco.rect;
  *x = r.x; *y = r.y; *w = r.w; *h = r.h;
}

// Only a language attached to this exact image confirms a foreign logo.
// An unknown language or a pending decode keeps the artwork slot stable.
static int heroNomeLogo(const CatItem *ci, const char *url, int loaded,
                        const char *language) {
  if (!url || !url[0]) return !loaded;
  // Casa (2026-12-15): TMDB has no logo in the interface language and the title the card shows is the translated one
  // ("In nome di altri" under the English "PROXIES" logo): the name is written, as on the title page.
  if (ci && ci->titulo[0]) {
    char lt[160];
    int sem = 0;
    if (artehero_loc(ci, NULL, 0, lt, sizeof lt, &sem) && sem && lt[0] &&
        !strcmp(lt, ci->titulo)) return 1;
  }
  if (!ci || !language || !ci->logoIdiomaUrl[0] || !ci->logoIdioma[0] ||
      !strcmp(ci->logoIdioma, "und")) return 0;
  const char *actual = strrchr(url, '/');
  const char *known = strrchr(ci->logoIdiomaUrl, '/');
  int same = !strcmp(url, ci->logoIdiomaUrl) ||
    (!strncmp(url, "https://image.tmdb.org/t/p/", 27) &&
     !strncmp(ci->logoIdiomaUrl, "https://image.tmdb.org/t/p/", 27) &&
     actual && known && !strcmp(actual, known));
  return same && strncmp(ci->logoIdioma, language, 2) != 0;
}

// Hero size (Settings): 0 Normal, 1 Grande, 2 Muito grande. The logo and the
// information lines scale together; the layout below measures everything.
// Casa (2026-12-18): Opera reads from the couch like Debrid Stream: the hero meta line uses the
// "Muito grande" size (27 px) and the synopsis 28 px on a 40 px line, whatever the hero size setting.
static float heroMetaLinha(void) { return NV_LD_HERO_META * (ajustes_home_opera() ? 1.3f : ajustes_hero_escala_info()); }
static float heroSecLinha(void) {
  return (ajustes_hero_tamanho() ? fmaxf(NV_LD_HERO_SEC, BADGE_H) : NV_LD_HERO_SEC) * ajustes_hero_escala_info();
}
static TxtEstilo heroMetaEstilo(void) {
  int t = ajustes_home_opera() ? 2 : ajustes_hero_tamanho();
  return t == 2 ? TXT_HERO_META_GG : t == 1 ? TXT_HERO_META_G : TXT_HERO_META;
}
static float heroSinEntrelinha(void) {
  if (ajustes_home_opera()) return 40.0f;
  if (ajustes_hero_tamanho() == 2) return 38.0f;
  return ajustes_hero_sinopse_grande() ? 32.0f : NV_LD_HERO_SIN;
}
static TxtEstilo heroSinEstilo(void) {
  if (ajustes_home_opera() || ajustes_hero_tamanho() == 2) return TXT_SINOPSE_28;
  return ajustes_hero_sinopse_grande() ? TXT_HERO_SIN_GRANDE : TXT_HERO_SIN;
}

typedef struct {
  float logo, logoHeight, action, caption, friends, meta, secondary, synopsis;
} HeroCopyLayout;

// One bottom boundary, measured text and the same order for every layout:
// LOGO, then the information (caption, friends, meta, secondary, synopsis),
// then the ACTION at the bottom (owner 06/10, Apple TV reference: logo at the
// top-left, "type • genre • year", three lines of synopsis, a compact button).
// `slot` 1 = the button is (or may be) on screen and the text sits above it;
// `slot` 0 = no button (Moderna with focus on the rows): the button slot
// collapses and the whole block settles on `base`. The button rides right under
// the synopsis, so a fading button never overlaps the text. The logo size is
// computed with the full slot, so it never rescales while the slot moves.
// Casa (07/12/2026): the Nuviofy hero buttons of mockup D. The lit one (with the focus on the
// hero) is a white pill with dark text, the others the translucent frost sheet. "Resume"
// carries the play triangle because it really starts playback.
// Casa (2026-12-14): rewritten over the action list (heroBotoesLista). Outside the compact styles the
// list is the old one (Resume, Details) and `heroBotao` still says which is lit.
static void desenhaBotoesNuviofy(const CatItem *ci, float x, float y, float bh, float a) {
  char retoma[64];
  int acts[4], n = heroBotoesLista(ci, acts), k, sel;
  if (!heroTemRetomada(ci)) heroBotao = 0;
  sel = nuvCompacto() ? heroAcaoIdx(acts, n) : (n == 2 ? heroBotao : 0);
  for (k = 0; k < n; k++) {
    const char *rot = "", *icone = NULL;
    float fixo = 0.0f;
    int lit = focoHero && !ilha_pip_focado() && !menu_aberto() && sel == k;   // Casa (2026-12-13): one lit thing at a time, the bar has the focus when open
    switch (acts[k]) {
      case HB_RETOMAR:
        if (!strcmp(ci->tipo, "series"))
          snprintf(retoma, sizeof retoma, "%s S%d E%d", i18n("Retomar"), ci->temporada, ci->episodio);
        else
          snprintf(retoma, sizeof retoma, "%s", i18n("Retomar"));
        rot = retoma; icone = "play";
        break;
      case HB_TRAILER: {
        // THE BUTTON NEVER CHANGES SIZE: its width is the widest of its three labels, and the
        // label is centred. "Trailer" plays it, "Áudio" turns the sound on, "Sem som" turns it off.
        const char *op[3] = { i18n("Trailer"), i18n("Áudio"), i18n("Sem som") };
        int e;
        for (e = 0; e < 3; e++) {
          float w = txt_linha(TXT_DET_BOTAO, op[e], 245, 245, 245, 255).w;
          if (w > fixo) fixo = w;
        }
        rot = op[heroTrailerNoAr() ? (heroSomManual ? 2 : 1) : 0];
        break; }
      case HB_MENU: icone = "mais"; break;
      default: rot = i18n("Detalhes"); break;
    }
    {
      int soIcone = acts[k] == HB_MENU;
      float ic = icone ? ANC(26.0f) : 0.0f, gapIc = (icone && !soIcone) ? ANC(12.0f) : 0.0f;
      // Casa (2026-12-18): with glass on, the lit button is drawn over the same frost sheet. Glass off keeps the
      // white pill with dark text.
      const int vid = ajustes_vidro();
      // Casa (2026-12-19): with glass the lit button is the solid pill again (approved preview), dark ink.
      int tinta = lit && !vid ? 17 : (lit ? gfx_vidro_tinta(1.0f) : 245);
      TxtLinha lb = txt_linha(TXT_DET_BOTAO, rot, tinta, tinta, tinta, 255);
      float larg = fixo > 0.0f ? fixo : lb.w;
      float bw = soIcone ? bh : larg + ic + gapIc + ANC(30.0f) * 2;
      GfxRect bt = { x, y, bw, bh };
      float tr = lit ? (float)tinta / 255.0f : .96f;
      if (lit && !vid) gfx_cor(bt, 0.5f, 1.0f, 1.0f, 1.0f, a);
      else {
        gfx_vidro_sombra(bt, 0.5f, a);   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
        gfx_vidro_folha(bt, 0.5f, a);
        if (lit) gfx_vidro_botao_foco(bt, 0.5f, 1.0f, a);
      }
      // Casa (2026-12-19): with glass the press is Liquid Glass UI's own (scale and glow, gfx_vidro_premir): this ring
      // was our effect, so it is drawn only without glass.
      if (!vid && lit && okClique > 0.0f && okCliqueFil == -2) {   // the short click (see okClique)
        const float t = 1.0f - okClique;
        gfx_anel_fora(bt, 0.5f, ANC(3.0f) + ANC(18.0f) * anim_suave(t), ANC(3.0f) * (2.0f - t), 1, 1, 1,
                      0.85f * (1.0f - t) * (1.0f - t) * a);
      }
      int cont = lit && vid ? gfx_vidro_conteudo_ini(bt) : 0;   // Casa (2026-12-19): the glyph/label scales with the focused glass (Liquid Glass UI host scale, gfx_vidro_conteudo_ini).
      if (soIcone)
        gfx_icone((GfxRect){ x + (bw - ic) * 0.5f, y + (bh - ic) * 0.5f, ic, ic }, icone, tr, tr, tr, a);
      else {
        if (icone)
          gfx_icone((GfxRect){ x + ANC(30.0f), y + (bh - ic) * 0.5f, ic, ic }, icone, tr, tr, tr, a);
        txt_desenhar_alpha(lb, x + ANC(30.0f) + ic + gapIc + (larg - lb.w) * 0.5f, y + (bh - lb.h) * 0.5f, a);
      }
      gfx_vidro_conteudo_fim(cont);
      x += bw + ANC(16.0f);
    }
  }
}
// Casa (2026-12-15): with the focus on a row the hero's buttons cannot be reached, and showing them there was
// misleading (owner). In their place, what the remote does on the focused card: OK, and OK held.
static float nuvTecla(const char *chave, float x, float y, float bh, float a, int cheia) {
  const int c = cheia ? 17 : 245;
  TxtLinha t = txt_linha(TXT_G18M, chave, c, c, c, 255);
  const float h = ANC(34.0f), w = fmaxf(t.w + ANC(24.0f), h);
  const GfxRect q = { x, y + (bh - h) * 0.5f, w, h };
  if (cheia) gfx_cor(q, 0.5f, 1, 1, 1, 0.94f * a);
  else {
    gfx_cor(q, 0.5f, 1, 1, 1, 0.12f * a);
    gfx_anel(q, 0.5f, 1.5f, 1, 1, 1, 0.55f * a);
  }
  txt_desenhar_alpha(t, x + (w - t.w) * 0.5f, q.y + (h - t.h) * 0.5f, a);
  return x + w + ANC(12.0f);
}
static void desenhaDicaNuv(const CatItem *ci, float x, float y, float bh, float a) {
  const Fileira *f;
  const char *rot;
  TxtLinha t;
  int toca;
  // With the hero left on its own title (ajustes_hero_cw off) the keys would speak of another one.
  if (a <= 0.004f || !ci || focoHero || nuvFilaContinua() || foco.fileira < 0 || foco.fileira >= nFileiras) return;
  f = &fileiras[foco.fileira];
  toca = okTocaNaFileira(f);
  rot = !toca ? i18n("Detalhes") : ci->progresso > 0 ? i18n("Retomar") : i18n("Reproduzir");
  // Casa (2026-12-15): where OK plays, the owner wanted a proper play button instead of the written keys: a
  // white disc with the play mark, the size of the hero's buttons, and beside it a bubble saying what holding
  // does. Holding opens the menu whose first entry is Details, so the bubble names both.
  if (toca) {
    const float d = bh, ic = d * 0.42f, bolhaH = ANC(40.0f);
    const GfxRect disco = { x, y, d, d };
    gfx_cor(disco, 0.5f, 1, 1, 1, 0.96f * a);
    gfx_icone((GfxRect){ x + (d - ic) * 0.5f + ic * 0.08f, y + (d - ic) * 0.5f, ic, ic }, "play", 0.07f, 0.07f, 0.08f, a);
    if (!foco_pode_pressao_longa()) return;
    t = txt_linha(TXT_DET_BOTAO, i18n("Segure OK para detalhes e opções"), 245, 245, 245, 255);
    { const GfxRect bolha = { x + d + ANC(18.0f), y + (bh - bolhaH) * 0.5f, t.w + ANC(36.0f), bolhaH };
      gfx_cor(bolha, 0.5f, 1, 1, 1, 0.14f * a);
      txt_desenhar_alpha(t, bolha.x + ANC(18.0f), bolha.y + (bolhaH - t.h) * 0.5f, a); }
    return;
  }
  // Casa (2026-12-15): item 48. Where OK opens Details the hero now speaks the same language as the play
  // button: a white disc with the info mark, and the bubble saying what holding does. The written keys
  // ("OK Details · Hold OK Options") were the last place of the old hint style.
  if (ajustes_home_nuviofy()) {
    char lin[128];
    const float d = bh, ic = d * 0.46f, bolhaH = ANC(40.0f);
    const GfxRect disco = { x, y, d, d };
    gfx_cor(disco, 0.5f, 1, 1, 1, 0.96f * a);
    gfx_icone((GfxRect){ x + (d - ic) * 0.5f, y + (d - ic) * 0.5f, ic, ic }, "aj_info", 0.07f, 0.07f, 0.08f, a);
    if (!foco_pode_pressao_longa()) return;
    snprintf(lin, sizeof lin, "%s \xc2\xb7 %s", i18n("Segure OK"), i18n("Opções"));
    t = txt_linha(TXT_DET_BOTAO, lin, 245, 245, 245, 255);
    { const GfxRect bolha = { x + d + ANC(18.0f), y + (bh - bolhaH) * 0.5f, t.w + ANC(36.0f), bolhaH };
      gfx_cor(bolha, 0.5f, 1, 1, 1, 0.14f * a);
      txt_desenhar_alpha(t, bolha.x + ANC(18.0f), bolha.y + (bolhaH - t.h) * 0.5f, a); }
    return;
  }
  x = nuvTecla("OK", x, y, bh, a, 1);
  if (toca) {
    const float ic = ANC(22.0f);
    gfx_icone((GfxRect){ x, y + (bh - ic) * 0.5f, ic, ic }, "play", 1, 1, 1, a);
    x += ic + ANC(8.0f);
  }
  t = txt_linha(TXT_DET_BOTAO, rot, 245, 245, 245, 255);
  txt_desenhar_alpha(t, x, y + (bh - t.h) * 0.5f, a);
  if (!foco_pode_pressao_longa()) return;
  x = nuvTecla(i18n("Segure OK"), x + t.w + ANC(34.0f), y, bh, a, 0);
  t = txt_linha(TXT_DET_BOTAO, i18n("Opções"), 245, 245, 245, 255);
  txt_desenhar_alpha(t, x, y + (bh - t.h) * 0.5f, 0.85f * a);
}
// Casa (2026-12-14): where the title change is, 0..1: the slide, or the fade when there is none.
static float nuvTroca(void) {
  if (heroDesliza < 1.0f && nuvOff != 0.0f) return heroDesliza;
  return heroDesliza < 1.0f ? anim_suave(heroDesliza) : heroSai > 0.0f ? anim_suave(heroEntra) : 1.0f;
}
// How much of the 15 s of this title has gone by, for the bars. With the rotation stopped (focus on the
// rows, trailer playing, stopped by hand) the bar is simply full.
static float nuvTempo(void) {
  static float v = 0.0f;
  static Uint32 t = 0;
  static int dono = -1;
  Uint32 agora = SDL_GetTicks();
  float dt = anim_dt(&t, agora), alvo;
  Sint32 falta = (Sint32)(heroTrocaEm - agora);
  if (dono != heroAtual) { dono = heroAtual; v = 0.0f; }
  alvo = (!focoHero || heroAutoDesligado || heroNLista() < 2 || falta <= 0 || heroTrailerNoAr())
         ? 1.0f : anim_clamp(1.0f - (float)falta / (float)heroIntervaloMs(), 0.0f, 1.0f);
  v = anim_mola(v, alvo, dt, 8.0f);
  return v;
}
// Casa (2026-12-14): the owner found "15 / 20" ugly. One small bar per title, the current one long and
// filling with time. The group always has the same width: while the title changes, what the old bar
// loses the new one gains. `cx` is the centre of the group.
static float nuvBarrasLargura(int n) {
  return ANC(56.0f) + (float)(n - 1) * ANC(n > 24 ? 9.0f : 18.0f);
}
static void desenhaBarrasHero(float cx, float yc, int n, float a) {
  const float passo = ANC(n > 24 ? 9.0f : 18.0f), bw = ANC(n > 24 ? 5.0f : 10.0f), longa = ANC(56.0f), bh = ANC(5.0f);
  int pos = heroPosDe(heroAtual), ant = heroPosDe(heroAnterior), i;
  float p = nuvTroca(), tempo = nuvTempo(), x;
  if (n < 2 || a <= 0.004f) return;
  a *= anim_suave(nuvListaA);
  if (a <= 0.004f) return;
  if (pos < 0) { pos = heroPosDe(heroUltLista); if (pos < 0) pos = 0; }
  if (ant < 0 || ant == pos) p = 1.0f;
  x = cx - nuvBarrasLargura(n) * 0.5f;
  for (i = 0; i < n; i++) {
    float k = i == pos ? p : (i == ant && p < 1.0f) ? 1.0f - p : 0.0f;
    float w = bw + (longa - bw) * k;
    GfxRect b = { x, yc - bh * 0.5f, w, bh };
    gfx_cor(b, 0.5f, 1.0f, 1.0f, 1.0f, (0.26f + 0.10f * k) * a);
    if (k > 0.004f) {
      float cheio = i == pos ? tempo : 1.0f;
      b.w = bh + (w - bh) * cheio;
      gfx_cor(b, 0.5f, 1.0f, 1.0f, 1.0f, 0.92f * k * a);
    }
    x += w + passo - bw;
  }
}
// Casa (2026-12-14): THE CAROUSEL CARD, at `d` steps from the centre (0 = in place, 1 = the next one).
// Every measure is a continuous function of the distance, so a card that comes in from the side never
// changes size or light all of a sudden. At the side the picture is shifted inside its card, so the strip
// in sight shows the middle of the picture and not its edge.
static float heroLogoMaxW(int lay, int cheio);
static float nuvPassoCarta(GfxRect r) { return 1.0f + ANC(NV_NUV2_CARD_GAP) / r.w; }   // in card widths
// Casa (2026-12-15): what is written on a card travels WITH it, glued to it, and fades with the distance from
// the centre. It used to move a third of the way, so for a moment it stood outside its card, over the next one.
// It also comes a moment after its card: the text leaving is gone before the halfway point, and the new one
// appears only when its card is already arriving, so two texts are never on screen together.
// Casa (2026-12-15): the clip of a copy of the hero text: the horizontal span of its card (dx = where the card
// went) or, on the vertical row change, the card itself, with the copy moved by dy after the clip is set.
// Casa (2026-12-15): vert 2 = only the strip the incoming card leaves free (heroFaixa).
static void heroRecorteCopia(GfxRect r, float dx, int vert, float dy) {
  if (vert == 2) { gfx_recorte(r.x, heroFaixa0, r.w, heroFaixa1 - heroFaixa0); gfx_deslocar_tela_y(dy); }
  else if (vert) { gfx_recorte(r.x, r.y, r.w, r.h); gfx_deslocar_tela_y(dy); }
  else gfx_recorte(r.x + dx, 0.0f, r.w, NV_TELA_H);
}
static void heroRecorteCopiaFim(void) { gfx_sem_recorte(); gfx_deslocar_tela_y(0.0f); }
static float nuvTextoA(float d) { return anim_suave(anim_clamp((0.44f - fabsf(d)) / 0.36f, 0.0f, 1.0f)); }
static void desenhaCartaNuv(GfxRect r, int idx, float d, float a, int grande) {
  const CatItem *item = cat_item_exato(idx);
  const char *arte = arte_por_identidade(idx, 2);
  float u = fminf(1.0f, fabsf(d)), k = 1.0f - u, desl;
  int ehPoster = item && arte && item->poster[0] && !strcmp(arte, item->poster);
  GfxRect v = r;
  v.x += d * nuvPassoCarta(r) * r.w;
  v.h = r.h * (1.0f - 0.08f * u);
  v.y += (r.h - v.h) * 0.5f;
  // The request is made even for a card still out of the screen: it has to be ready when it comes in.
  // The small picture is asked for also by the big cards: it is the one the outgoing card falls back to at
  // the end of the slide, and a card that goes grey for a moment is a flash.
  GLuint peq = (!arte || !arte[0] || ehPoster) ? 0 : tex_obter_larg(arte, NV_NUV2_PEQ_W);
  GLuint t = (!arte || !arte[0]) ? 0 : grande ? tex_obter_hero(arte) : peq;
  if (!t && peq) { t = peq; grande = 0; }
  if (idx == heroAtual && !t && arte && arte[0] && !tex_falhou(arte)) heroEsperaQuadro = 1;   // Casa (2026-12-18): home_aquecer
  if (v.x >= NV_TELA_W || v.x + v.w <= 0.0f) return;
  a *= 1.0f - 0.38f * u;
  if (a <= 0.004f) return;
  vitVeu = 0.94f * k; vitAncora = 0.30f; vitDissolve = 0.0f; vitVeuIni = 0.0f;
  vitRaio = ANC(NV_NUV2_CARD_RAIO) / v.h;
  desl = ehPoster ? 0.0f : (d < 0.0f ? 0.34f : -0.34f) * u * u * u;
  // Casa (2026-12-18): a picture that lands while the card already shows its colour block fades in (revela_arte)
  // over the block instead of replacing it in one frame. One record per carousel title, in a small ring.
  float aT = 1.0f;
  if (!ehPoster) {
    static struct { int idx; RevelaArte rv; } revC[16];
    static int revProx;
    int ri = -1;
    for (int i = 0; i < 16; i++) if (revC[i].idx == idx + 1) { ri = i; break; }
    if (ri < 0) { ri = revProx; revProx = (revProx + 1) % 16; revC[ri].idx = idx + 1; memset(&revC[ri].rv, 0, sizeof revC[ri].rv); }
    aT = revela_arte(&revC[ri].rv, t != 0, SDL_GetTicks());
  }
  if (ehPoster || !t || aT < 0.999f) {
    // Casa (2026-12-18): a poster-only title (or one still loading) fills its strip with the poster's own muted
    // colour when it is known (cartazcor), instead of the flat grey block beside the hero.
    float rgb[3] = { 0.12f, 0.12f, 0.13f };
    if (arte && arte[0] && !cartazcor_obter(arte, rgb)) { rgb[0] = 0.12f; rgb[1] = 0.12f; rgb[2] = 0.13f; }
    // While the picture fades in, the block underneath fades out with it (a side card is translucent, so a block
    // left at full strength would vanish in one frame when the fade ends).
    gfx_cor(v, vitRaio, rgb[0], rgb[1], rgb[2], (ehPoster || !t) ? a : a * (1.0f - aT * aT));
  }
  if (t && grande) (void)desenhaArteHero(v, GFX_VITRINE, item, arte, a * aT, desl);
  else if (t) {   // a poster-only title never gets here: cut to a landscape it would jump when the slide starts
    if (home_proximo_desfocar(item, arte)) t = gfx_desfocado(t, arte);
    if (t) {
      gfx_tex_aspect_atual = tex_aspecto(arte);
      gfx_desliza_atual = desl;
      gfx_rect(v, t, GFX_VITRINE, vitVeu, vitAncora, 0, vitRaio, 0, 0, 0, a * aT);
      gfx_desliza_atual = 0.0f; gfx_tex_aspect_atual = 0.0f;
    }
  }
  // The title's logo in the strip in sight, gone well before the card reaches the middle.
  if (item && u > 0.75f) {
    float la = a * (u - 0.75f) * 4.0f, cx = d > 0.0f ? v.x + ANC(96.0f) : v.x + v.w - ANC(96.0f);
    const char *url = artehero_logo_sessao(item);
    GLuint tl = url ? tex_obter_logo_larg_qualquer(url, heroLogoMaxW(layoutHome(), 1)) : 0;
    float ap = tl ? tex_aspecto(url) : 0.0f;
    if (tl && ap > 0.05f) {
      float w = ANC(148.0f), h = w / ap;
      if (h > ANC(84.0f)) { h = ANC(84.0f); w = h * ap; }
      gfx_tex_aspect_atual = 0.0f;
      // Casa (2026-12-18): a dark foot under the logo. The card's reading veil follows 1-u and is almost gone
      // here, so a white logo over a bright picture was unreadable. It fades in with the logo itself.
      gfx_veu_base(v, ANC(NV_NUV2_CARD_RAIO) / v.h, 0.45f, 0.70f * la);
      gfx_rect((GfxRect){ cx - w * 0.5f, v.y + v.h - ANC(40.0f) - h, w, h }, tl,
               tex_marca_escura(url) ? GFX_MARCA : GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, la);
    }
  }
}
// The neighbours of the card: one on each side, the one after it while the cards move (and, at rest, its
// picture asked for in advance). `dAtu` is where the current title's card is, in steps.
static void desenhaVizinhasNuv(GfxRect r, float dAtu, int sentido, float a) {
  int lado, k;
  a *= anim_suave(nuvVizA);
  if (a <= 0.004f && SDL_GetTicks() - heroUltTecla < 120u) return;   // walking fast: ask for nothing
  for (lado = -1; lado <= 1; lado += 2)
    for (k = 1; k <= 2; k++) {
      int passo = lado * k, idx;
      if (sentido && passo == -sentido) continue;   // the outgoing title, already drawn
      idx = nuvVizinho(passo);
      if (idx < 0 || idx == heroAtual) continue;
      desenhaCartaNuv(r, idx, dAtu + (float)passo, a, 0);
    }
}
// How much of a travelling card is in sight: with the neighbours shown it simply becomes one of them; after a
// jump it has no place at the side, so it goes out while it crosses the last half step.
static float nuvBordaA(float d) {
  return 1.0f - nuvSaltoA * anim_suave(anim_clamp((fabsf(d) - 0.45f) / 0.5f, 0.0f, 1.0f));
}

// Casa (2026-12-14): the lineup: five titles at a time under the buttons, each with its bar, number, name
// and genre. They change five by five, so none of them moves at every title.
static void desenhaGradeNuv(float a) {
  int n = heroNLista(), pos = heroPosDe(heroAtual), ant = heroPosDe(heroAnterior), ini, i;
  const float x0 = homeConteudoX(), gp = ANC(24.0f), cw = (NV_TELA_W - 2.0f * x0 - 4.0f * gp) / 5.0f;
  const float y = ANC(NV_NUV2_GRADE_Y), bh = ANC(4.0f);
  float p = nuvTroca(), tempo = nuvTempo();
  if (n < 2 || a <= 0.004f || homeRetratoTelefone()) return;
  // Casa (2026-12-14): following the rows the list stays, on its own page, with no title lit.
  { int fora = pos < 0;
    if (fora) pos = heroPosDe(heroUltLista);
    if (pos < 0) pos = 0;
    if (ant < 0 || ant == pos) p = 1.0f;
    p *= fora ? anim_suave(nuvListaA) : 1.0f; }
  ini = pos / 5 * 5;
  for (i = ini; i < ini + 5 && i < n; i++) {
    const CatItem *c = cat_item_exato(heroIdxEm(i));
    float x = x0 + (float)(i - ini) * (cw + gp), k = i == pos ? p : (i == ant && p < 1.0f) ? 1.0f - p : 0.0f;
    float at = a * (0.55f + 0.45f * k), xt;
    char num[8];
    TxtLinha l;
    if (!c) continue;
    gfx_cor((GfxRect){ x, y, cw, bh }, 0.5f, 1.0f, 1.0f, 1.0f, 0.28f * a);
    if (k > 0.004f)
      gfx_cor((GfxRect){ x, y, bh + (cw - bh) * (i == pos ? tempo : 1.0f), bh }, 0.5f, 1.0f, 1.0f, 1.0f, 0.95f * k * a);
    snprintf(num, sizeof num, "%02d", i + 1);
    l = txt_linha(TXT_HERO_META_G, num, 255, 255, 255, 255);
    txt_desenhar_alpha(l, x, y + ANC(18.0f), at);
    xt = x + ANC(44.0f);
    l = txt_linha_corta(TXT_HERO_META_G, c->titulo, 255, 255, 255, 255, cw - ANC(44.0f));
    txt_desenhar_alpha(l, xt, y + ANC(18.0f), at);
    if (c->genero[0]) {
      l = txt_linha_corta(TXT_HERO_META, c->genero, 200, 202, 208, 255, cw - ANC(44.0f));
      txt_desenhar_alpha(l, xt, y + ANC(50.0f), at);
    }
  }
}

static HeroCopyLayout heroCopyLayout(float base, float hSin, int hasMeta,
                                     int hasSec, float captionH, float logoH,
                                     float btnH, float btnGap, float minTop,
                                     float slot, float friendsH) {
  HeroCopyLayout p;
  float s = slot < 0.0f ? 0.0f : slot > 1.0f ? 1.0f : slot;
  // Keep the information slots in screen pixels; text grows into their gaps.
  int fixed = !heroCompactoTelefone() && !homeRetratoTelefone();
  float slotH = fixed ? ANC(btnH + btnGap) : btnH + btnGap;
  float gap = fixed ? ANC(NV_HERO_COPY_LINHA) : NV_HERO_COPY_LINHA;
  if (fixed) { btnGap = ANC(btnGap); friendsH = ANC(friendsH); captionH = ANC(captionH); }
  // A larger final synopsis line borrows decorative gaps in the compact
  // phone hero, keeping its logo, metadata and action inside the same area.
  if (heroCompactoTelefone())
    gap = fmaxf(0, gap - (sinopse_entrelinha(TXT_HERO_SIN, NV_LD_HERO_SIN) - NV_LD_HERO_SIN));
  p.synopsis = base - slotH * s - hSin;
  p.action = p.synopsis + hSin + btnGap;
  p.secondary = p.synopsis - (hasSec ? (hSin > 0 ? gap : 0) + (fixed ? ANC(heroSecLinha()) : heroSecLinha()) : 0);
  p.meta = p.secondary - (hasMeta ? ((hasSec || hSin > 0) ? gap : 0) + (fixed ? ANC(heroMetaLinha()) : heroMetaLinha()) : 0);
  // The FRIENDS line (who liked / watched) sits just above the meta line.
  p.friends = p.meta - (friendsH > 0 ? gap + friendsH : 0);
  p.caption = p.friends - (captionH > 0 ? gap + captionH : 0);
  // Logo bottom one gap above the first information line.
  float bottom = p.caption - btnGap;
  float bottomCheio = bottom - slotH * (1.0f - s);   // where it is with the slot open
  p.logoHeight = fminf(logoH, fmaxf(48.0f, bottomCheio - minTop));
  p.logo = bottom - p.logoHeight;
  return p;
}

// Keeps the title, info and action readable in the compact highlight. A long synopsis loses its last line first; optional information only
// gives up space when it does not fit above the header limit. The real height of the name without a logo also takes part in the count,
// instead of drawing above its slot.
static HeroCopyLayout heroCopyTelefone(float base, float *hSin, int hasMeta,
                                       int hasSec, float *captionH, float logoH,
                                       float btnH, float btnGap, float minTop,
                                       float slot, float *friendsH, float minLogo) {
  HeroCopyLayout p;
  *hSin = fminf(*hSin, 2.0f * heroSinEntrelinha());
  if (ajustes_hero_tamanho()) minLogo = fmaxf(minLogo, logoH);
  for (;;) {
    p = heroCopyLayout(base, *hSin, hasMeta, hasSec, *captionH, logoH,
                       btnH, btnGap, minTop, slot, *friendsH);
    float bottom = p.logo + p.logoHeight;
    if (bottom - minTop >= minLogo) {
      p.logoHeight = fminf(logoH, bottom - minTop);
      if (p.logoHeight < minLogo) p.logoHeight = minLogo;
      p.logo = bottom - p.logoHeight;
      return p;
    }
    if (*hSin > heroSinEntrelinha()) *hSin -= heroSinEntrelinha();
    else if (*friendsH > 0.0f) *friendsH = 0.0f;
    else if (*hSin > 0.0f) *hSin = 0.0f;
    else if (*captionH > 0.0f) *captionH = 0.0f;
    else {
      p.logoHeight = fmaxf(minLogo, logoH);
      p.logo = bottom - p.logoHeight;
      return p;
    }
  }
}

// HIGHLIGHT PAGE DOTS (owner, 06/10): one dot per title, the current one becomes a wider pill, and the < > arrows at the sides. `xDir` is the
// right edge of the set, `yc` the vertical centre. The position of the highlight moves with a spring (reduced animations: it jumps); a wrap
// from the last back to the first also jumps, so as not to sweep the whole row. More than 12 titles: a window of 12 around the current one.
// Each dot is a gfx_cor (corner pill of 0.5): ~16 small rectangles, nothing full screen.
#define HERO_PONTOS_MAX 12
// Casa (2026-12-18): Liquid Glass page dots (owner: "Proviamo così l'hero, nel caso se dal vivo non mi piace
// rimettiamo il vecchio"). 1 = the long white active dot (34 px) with a small glass lens behind it that moves like
// a drop: its leading edge runs ahead and the trailing edge catches up. 0 = the old dots, untouched. Only with glass on.
#define HERO_PONTOS_VIDRO 1
static float heroPontosPos = -1.0f;
static float heroLenteFrente = -1.0f, heroLenteTras = -1.0f;   // the lens edges, in dot slots
static Uint32 heroPontosT;
// Centre of a fractional slot `q` (0 = first dot laid out), between the centres `cx` of the dots on screen.
static float heroPontoCentro(const float *cx, int nc, float q, float passo) {
  int j = (int)floorf(q);
  if (j < 0) return cx[0] + q * passo;
  if (j >= nc - 1) return cx[nc - 1] + (q - (float)(nc - 1)) * passo;
  return cx[j] + (cx[j + 1] - cx[j]) * (q - (float)j);
}
static void desenhaPontosHero(float xDir, float yc, int n, int atual, float a) {
  const int vid = HERO_PONTOS_VIDRO && ajustes_vidro();
  const float d = 8.0f, gap = 10.0f, larga = vid ? 34.0f : 26.0f, seta = 22.0f, folga = 14.0f;
  float cx[HERO_PONTOS_MAX + 1];   // centre of each drawn dot, for the lens
  int nc = 0;
  Uint32 agora = SDL_GetTicks();
  float dt = heroPontosT ? (float)(agora - heroPontosT) / 1000.0f : 0.0f;
  int m, ini, i;
  float w, x;
  heroPontosT = agora;
  if (n <= 1 || a <= 0.004f) return;
  if (dt > 0.1f) dt = 0.1f;
  if (heroPontosPos < 0.0f || ajustes_animacoes_reduzidas() ||
      fabsf(heroPontosPos - (float)atual) > 1.5f)
    heroPontosPos = (float)atual;
  else
    heroPontosPos += ((float)atual - heroPontosPos) * (1.0f - expf(-dt * 14.0f));
  // The lens: the edge on the side of the move goes fast, the other one slow, so it stretches toward the new dot
  // and then gathers there (about half a second). A jump of the dots (wrap, reduced motion) jumps the lens too.
  if (heroLenteFrente < 0.0f || ajustes_animacoes_reduzidas() ||
      (heroPontosPos == (float)atual && fabsf(heroLenteFrente - (float)atual) > 1.5f)) {
    heroLenteFrente = heroLenteTras = heroPontosPos;
  } else {
    heroLenteFrente += ((float)atual - heroLenteFrente) * (1.0f - expf(-dt * 22.0f));
    heroLenteTras += ((float)atual - heroLenteTras) * (1.0f - expf(-dt * 8.0f));
  }
  m = n < HERO_PONTOS_MAX ? n : HERO_PONTOS_MAX;
  // Casa (2026-12-18): the window of dots follows the SMOOTHED position, sliding by fractions of a slot: with the
  // integer `atual` it jumped one slot at once while the long dot was still on its way, and the long dot ticked
  // back for a frame on every step past the middle. The dot leaving one edge fades out as the next one fades in.
  float iniF = heroPontosPos - (float)(m / 2), fr;
  if (iniF > (float)(n - m)) iniF = (float)(n - m);
  if (iniF < 0.0f) iniF = 0.0f;
  ini = (int)floorf(iniF);
  fr = iniF - (float)ini;
  w = (float)(m - 1) * (d + gap) + larga;
  x = xDir - seta - folga - w;
  gfx_icone((GfxRect){ x - folga - seta, yc - seta * 0.5f, seta, seta }, "pl_chevron-left",
            1.0f, 1.0f, 1.0f, 0.55f * a);
  gfx_icone((GfxRect){ xDir - seta, yc - seta * 0.5f, seta, seta }, "pl_chevron-right",
            1.0f, 1.0f, 1.0f, 0.55f * a);
  float dr, dg, db; botao_cor_foco(&dr, &dg, &db);
  x -= fr * (d + gap);   // only the dots slide; the chevrons stay put
  for (i = 0; i <= m && ini + i < n; i++) {
    float k = 1.0f - fabsf((float)(ini + i) - heroPontosPos);
    float pw, borda = i == 0 ? 1.0f - fr : i == m ? fr : 1.0f;
    if (k < 0.0f) k = 0.0f;
    pw = d + (larga - d) * k;
    if (vid) {   // first pass: only the layout, the lens goes under the dots
      cx[nc++] = x + pw * 0.5f;
      x += pw + gap;
      continue;
    }
    if (borda > 0.004f)
      gfx_cor((GfxRect){ x, yc - d * 0.5f, pw, d }, 0.5f,
              1.0f + (dr - 1.0f) * k, 1.0f + (dg - 1.0f) * k, 1.0f + (db - 1.0f) * k,
              (0.34f + 0.61f * k) * a * borda);
    x += pw + gap;
  }
  if (vid && nc > 0) {
    float fa = heroPontoCentro(cx, nc, heroLenteFrente - (float)ini, d + gap);
    float ta = heroPontoCentro(cx, nc, heroLenteTras - (float)ini, d + gap);
    const float lw = 48.0f, lh = 22.0f;
    GfxRect lente = { fminf(fa, ta) - lw * 0.5f, yc - lh * 0.5f, fabsf(fa - ta) + lw, lh };
    gfx_vidro_painel(lente, 0.5f, 0.30f, a);
    x = xDir - seta - folga - w - fr * (d + gap);
    for (i = 0; i <= m && ini + i < n; i++) {
      float k = 1.0f - fabsf((float)(ini + i) - heroPontosPos);
      float pw, borda = i == 0 ? 1.0f - fr : i == m ? fr : 1.0f;
      if (k < 0.0f) k = 0.0f;
      pw = d + (larga - d) * k;
      if (borda > 0.004f)
        gfx_cor((GfxRect){ x, yc - d * 0.5f, pw, d }, 0.5f, 1, 1, 1, (0.42f + 0.58f * k) * a * borda);
      x += pw + gap;
    }
  }
}

// THE TEXT BLOCK OF ONE TITLE of the highlight (logo, meta, badges, synopsis), anchored by its base at `base` and from `x`. Separated from
// desenhaHero so that the slid swap draws TWO: the one of the title leaving and the one entering, each moving with its own art. `principal` 0
// = the one leaving: it does not watch the session's logo selection nor rule the live colour.
// The width of the title's logo on the highlight, per layout. Shared by the drawing and by the early requests (heroPedirLogo): the SAME ceiling
// falls on the SAME cache item, with no promotion and no second decode.
static float heroLogoMaxW(int lay, int cheio) {
  float e = ajustes_hero_escala_logo();
  if (lay == HOME_LAYOUT_PADRAO) return homeTextoLargura(NV_PAD_LOGO_MAX_W * e);
  if (lay == HOME_LAYOUT_DINAMICA) return homeTextoLargura(NV_DIN_LOGO_MAX_W * e);
  return homeTextoLargura((cheio ? NV_LOGO_HERO_CHEIO_MAX_W : NV_LOGO_HERO_MAX_W) * e);
}

// THE TITLE'S LOGO ALONG WITH THE ART (07/10, TCL Android 2.0.2). The logo was only requested by desenhaCopiaHero, and that only draws heroAtual,
// which only changes when the new art is ready or the wait overruns. The logo joined the queue 600 ms after the art, in the best case
// (`pedido role=logo` always right after the `ESTOUROU` in the log). Requested here, it downloads IN PARALLEL with the art. It only requests:
// it does not watch the logo session (artehero_logo_sessao_observar), which belongs to the title on screen.
static void heroPedirLogo(const CatItem *ci, int lay, int cheio) {
  const char *url = ci ? artehero_logo_sessao(ci) : NULL;
  if (url && url[0]) {
    GLuint tex = tex_obter_logo_larg_qualquer(url, heroLogoMaxW(lay, cheio));
    if (ci && !strcmp(heroTempo.id, ci->imdb))
      titulo_tempo_logo(&heroTempo, "hero", url, tex, 0);
  }
}

// THE HIGHLIGHT'S META LINE, ready to draw: the episode in progress ("S1 E2 nome"; owner 20/09/2026: "A SEGUIR" is the NEXT episode, and whoever
// stopped halfway gets "continua de onde parou"), the genre (with the setting "Mostrar genero no destaque"), the year and the duration, each one
// under its own setting, with no gap: what remains is joined with the same full dot ("TIPO • GENERO • ANO", owner 06/10, Apple TV reference).
// Separated from the drawing for the test of the settings combinations (tests/herometa.c).
void hero_meta_linha(const CatItem *ci, char *dst, size_t n) {
  int contHero = (ci && ci->progresso > 0 && ci->restanteMin > 0);
  int seguirHero = (ci && ci->progresso == 0 && (trakt_e_a_seguir(ci->imdb) || simkl_e_a_seguir(ci->imdb) || floppy_e_a_seguir(ci->imdb) || cwo_conta_a_seguir(ci->imdb)));
  const char *generoHero = ci && ajustes_hero_genero() ? ci->genero : "";
  char cab[192];
  cab[0] = 0;
  // Casa (2026-12-15): the next episode of a finished one is in neither list, but it has a name.
  if (ci && ci->temporada > 0 && (contHero || seguirHero || (ci->episodio > 0 && (ci->progresso > 0 || ci->nomeEpisodio[0]))))
    snprintf(cab, sizeof cab, "S%d E%d%s%s", ci->temporada, ci->episodio,
             ci->nomeEpisodio[0] ? "  \xc2\xb7  " : "", ci->nomeEpisodio);
  // The catalog's `meta` already arrives as "ANO  ·  DURACAO" (descoberta.c): partirMeta splits the two so that each one obeys its own setting.
  char ano[28], dur[64];
  if (ci && ci->meta[0]) {
    partirMeta(ci->meta, ano, sizeof ano, dur, sizeof dur);
    // NO YEAR IN THE CATALOG (meta with only the duration): partirMeta puts everything in `ano`. A real year is digits only; whatever is not
    // digits goes to the duration.
    if (ano[0] && dur[0] == 0) {
      int soDigitos = 1;
      for (const char *p = ano; *p; p++) if (*p < '0' || *p > '9') { soDigitos = 0; break; }
      if (!soDigitos) { snprintf(dur, sizeof dur, "%s", ano); ano[0] = 0; }
    }
  } else { ano[0] = 0; dur[0] = 0; }
  const char *campos[4];
  int nc = 0;
  if (cab[0]) campos[nc++] = cab;
  if (generoHero[0]) campos[nc++] = generoHero;
  if (ajustes_hero_ano() && ano[0]) campos[nc++] = ano;
  if (ajustes_hero_duracao() && dur[0]) campos[nc++] = dur;
  size_t o = 0;
  dst[0] = 0;
  for (int k = 0; k < nc && o + 7 < n; k++) {
    size_t l = strlen(campos[k]);
    if (o && o + 7 + l >= n) break;
    if (o) { memcpy(dst + o, "  \xe2\x80\xa2  ", 7); o += 7; }
    if (o + l >= n) break;
    memcpy(dst + o, campos[k], l); o += l;
    dst[o] = 0;
  }
  // The genre arrives as "Filme · Terror". On the highlight the separator is the same full dot as in the whole line, with the same breathing room.
  { char t[288]; size_t i = 0, w = 0;
    const char *de = "  \xc2\xb7  ", *para = "  \xe2\x80\xa2  ";
    size_t nd = strlen(de), np = strlen(para);
    size_t tn = n < sizeof t ? n : sizeof t;
    while (dst[i] && w + np < tn) {
      if (!strncmp(dst + i, de, nd)) { memcpy(t + w, para, np); w += np; i += nd; }
      else if (!strncmp(dst + i, " \xc2\xb7 ", 4)) { memcpy(t + w, para, np); w += np; i += 4; }
      else t[w++] = dst[i++];
    }
    t[w] = 0;
    memcpy(dst, t, w + 1); }
}

// Casa (2026-12-15): the plot of the episode a "Continue watching" title is at, or NULL: a film, not arrived
// yet (asked for by this very call) or nobody has it. The caller then keeps the plot of the series.
extern int desc_sinopse_episodio(const char *, int, int, char *, size_t) __attribute__((weak));
static const char *heroSinopseEpisodio(const CatItem *ci) {
  static char txt[2][900];
  static int vez;
  if (!desc_sinopse_episodio || !ci || strcmp(ci->tipo, "series") || ci->temporada <= 0 || ci->episodio <= 0) return NULL;
  vez ^= 1;   // two titles are on screen while one slides out
  return desc_sinopse_episodio(ci->imdb, ci->temporada, ci->episodio, txt[vez], sizeof txt[vez]) ? txt[vez] : NULL;
}
// Ceiling and top of the collection showcase block (home_vitrine_texto); 0 = Home.
static float vitTeto, vitTopoBloco;
static float desenhaCopiaHero(const CatItem *ci, int principal, float x,
                             float base, int lay, int cheio, float logoH,
                             float sinW, int sinLinhas, float aTexto,
                             float aCopy, float cin, float btnH, float btnGap,
                             float slot) {
  logoH *= ajustes_hero_escala_logo();
  sinW = fminf(homeLarguraUtil(), sinW * ajustes_hero_escala_info());
  // Casa (2026-12-15): the same episode as its card: the next one when the last one is over.
  CatItem copiaEp;
  // Casa (2026-12-18): same wait as Opera's Continue line (operaCwInfo): while a finished episode's next one is
  // unknown, the copy (meta line, synopsis) stays hidden, then fades in, so "S1 E5" never flips to "S1 E6".
  if (principal && ci && ajustes_home_nuviofy() && ci->episodio > 0) {
    static char deIm[sizeof ci->imdb];
    static Uint32 pronto;
    static int esperou;
    const Uint32 agoraP = SDL_GetTicks();
    if (strcmp(deIm, ci->imdb)) { snprintf(deIm, sizeof deIm, "%s", ci->imdb); pronto = 0; esperou = 0; }
    if (continuar_pendente(ci)) { esperou = 1; pronto = 0; aCopy = 0.0f; }
    else {
      if (esperou) { pronto = agoraP ? agoraP : 1u; esperou = 0; }
      if (pronto && agoraP - pronto < 160u) aCopy *= (agoraP - pronto) / 160.0f;
      else pronto = 0;
    }
  }
  if (ci && ajustes_home_nuviofy() && ci->episodio > 0) ci = continuar_efetivo(ci, &copiaEp);
  int contHero = (ci && ci->progresso > 0 && ci->restanteMin > 0);
  int seguirHero = (ci && ci->progresso == 0 && (trakt_e_a_seguir(ci->imdb) || simkl_e_a_seguir(ci->imdb) || floppy_e_a_seguir(ci->imdb) || cwo_conta_a_seguir(ci->imdb)));

  // Meta line. On the web these are tokens joined by "•"; ci->genero already arrives as "Filme · Terror", which is the web's (type, first genre) pair.
  char metaLinha[288];
  hero_meta_linha(ci, metaLinha, sizeof metaLinha);

  // Secondary line: progress highlight, badges and the IMDb rating. The web only shows IMDb here when a highlight or badge already exists
  // (showImdbSecondary); otherwise it goes to the end of the meta line.
  char destaque[64];
  destaque[0] = 0;
  if (contHero) snprintf(destaque, sizeof destaque, i18n("CONTINUAR DE ONDE PAROU  \xc2\xb7  %d MIN"),
                         ci->restanteMin);
  else if (seguirHero) {
    // THE FUTURE SAYS WHEN (issue #127): "ESTREIA 21 OUT", not the "A SEGUIR" of the episode that can already play. Same decision and same date as the
    // card (continuar.c), so that the two do not disagree.
    char quando[32];
    if (cwo_e_futuro(ci->imdb) &&
        cwo_data_curta(cwo_estreia(ci->imdb), (long long)time(NULL) * 1000LL,
                       ajustes_idioma(), 1, quando, sizeof quando))
      snprintf(destaque, sizeof destaque, i18n("ESTREIA %s"), quando);
    else snprintf(destaque, sizeof destaque, "%s", i18n("A SEGUIR"));
  }
  // Casa (2026-12-14): in the compact styles the resume button already says it: the line goes to the
  // synopsis. Only a release date stays.
  if (nuvCompacto() && !(seguirHero && cwo_e_futuro(ci->imdb))) destaque[0] = 0;
  // Casa (2026-12-15): a film from the "Upcoming movies" row says when it comes out, in
  // every hero style (the same date as the pill on its card). Memory lookup only.
  if (!destaque[0] && ci && !contHero && !seguirHero) {
    char quando[32];
    if (desc_em_breve_data(ci->imdb, 1, quando, sizeof quando))
      snprintf(destaque, sizeof destaque, i18n("LANÇAMENTO %s"), quando);
  }
  // Casa (2026-12-17): no age badge in the highlight when it is turned off in Settings.
  const char *selo = (ci && ci->classificacao[0] && ajustes_selo_idade() && !contHero && !seguirHero) ? ci->classificacao : NULL;
  char nota[8];
  nota[0] = 0;
  // Casa (2026-12-18): the green thumb's average (heroPolegar), no longer IMDb alone: it is the only rating of the hero.
  int imdbRating = ci && ajustes_hero_notas() ? heroPolegar(ci) : 0;
  // "Mostrar notas no destaque" off: neither the badge nor the rating in the secondary line (nota[0] stays 0 and temSec does not count it).
  if (ajustes_hero_notas() && imdbRating > 0) { snprintf(nota, sizeof nota, "%.1f", imdbRating / 10.0f); idioma_decimal_texto(nota, ajustes_idioma()); }
  // Casa (07/12/2026): Nuviofy (proposal D) puts the age badge and the IMDb rating at the end of the meta line ("Serie TV · 2023 · [14+] IMDb 8,0"),
  // so the secondary line only carries the resume/next highlight. With no meta line the badges stay on the secondary line as before.
  int metaBadges = ajustes_home_nuviofy() && metaLinha[0];
  int temSec = (destaque[0] || (!metaBadges && (selo || nota[0])));

  // "Mostrar sinopse no destaque" off: hSin stays 0 and the layout (heroCopyLayout) collapses the space, so what is below rises with no gap.
  // Casa (2026-12-14): the lineup style has no synopsis: its place is taken by the strip of titles.
  const char *sinopse = (ci && ci->sinopse[0] && ajustes_hero_sinopse() &&
                         nuvEstilo() != AJ_HERO_ESTILO_GRADE) ? ci->sinopse : "";
  if (ci && ajustes_home_nuviofy() && ajustes_hero_sinopse() && nuvEstilo() != AJ_HERO_ESTILO_GRADE) {
    const char *ep = heroSinopseEpisodio(ci);
    if (ep) sinopse = ep;
  }
  // Casa (2026-12-18): the short carousel card shows logo, meta and the hint only. vitTeto > 0 is the collection
  // Showcase (home_vitrine_texto), another screen that borrows this block: the carousel rules stay out of it.
  const int nuvAltaCopia = nuvAltaAtiva() && vitTeto <= 0.0f;
  if (nuvAltaCopia && nuvCopiaCurta()) sinopse = "";

  float hSin = sinopse[0] ? txt_bloco_corta(heroSinEstilo(), sinopse, 255, 255, 255, -1, 0,
                                            sinW, heroSinEntrelinha(), 0.0f, sinLinhas)
                          : 0.0f;

  // Title logo, or the name as text when there is no logo (.home-hero-title-text, 56/600 in modern, not the 76 of TXT_TITULO1). The catalog stores
  // the TMDB logo in `original` (4127 px wide, measured on the C9, 1.3 to 1.6 s of decoding), and here it never goes above NV_LOGO_HERO_CHEIO_MAX_W.
  // The size policy is the same as for the background and lives in artehero.c; a url that is not from TMDB passes through intact.
  // Only the hero's logo fixes the session's selection. The neighbouring cards consult the selection, but they cannot replace the identity that is on
  // the big screen.
  // While the details are opening or leaving, Home can still be drawn under the backdrop. In that interval the hero's item may be A while the active
  // session is already B; observing A there would overwrite B's snapshot before the first frame of the details. The simple reading keeps A in the
  // background, and observation is allowed again when Home regains the foreground.
  // The title that SLIDES OUT is only read: whoever observes is the one that stays.
  const char *urlLogo = ci ? ((!principal || detail_aberto() || player_aberto())
                              ? artehero_logo_sessao(ci)
                              : artehero_logo_sessao_observar(ci)) : NULL;
  float maxWLogo = heroLogoMaxW(lay, cheio);
  // During the promotion to the hero, delivering the smaller texture that is already ready avoids an empty frame; the cache keeps reprocessing up to the final ceiling.
  GLuint tlogo = urlLogo ? tex_obter_logo_larg_qualquer(urlLogo, maxWLogo) : 0;
  if (principal && urlLogo && urlLogo[0] && !tlogo && !tex_falhou(urlLogo)) heroEsperaQuadro = 1;   // Casa (2026-12-18): home_aquecer
  if (principal && ci) {
    if (!heroTempo.id[0]) heroTempoInicio(heroAtual);
    if (!strcmp(heroTempo.id, ci->imdb)) {
      titulo_tempo_logo(&heroTempo, "hero", urlLogo, tlogo, aTexto * heroEntra > 0.05f);
      if (aCopy > 0.05f) titulo_tempo_info(&heroTempo, "hero", ci, 0);
    }
  }
  // LIVE COLOUR: the logo of the same title on the highlight ("Cor da logo").
  if (urlLogo && principal) corviva_definir_logo(urlLogo, CORVIVA_HOME);
  // Same as the details: the name is written only when there is no logo or the cache has already failed. Before, any pending decode fell into the text
  // branch, so coming back from the details (catalog with a new TMDB url) it looked like "the title's art had vanished".
  int mostraNomeLogo = heroNomeLogo(ci, urlLogo && tex_falhou(urlLogo) ? NULL : urlLogo,
                                    tlogo != 0, desc_tmdb_idioma());
  int caption = mostraNomeLogo && urlLogo && !tex_falhou(urlLogo) && ci && ci->titulo[0];
  // Casa (2026-12-18): in the short card (focus on the rows) there is no room for the name under the logo: the extra
  // line pushed the logo onto the card's top edge (Mi Box, Concrete Utopia). With a logo, the short card shows only it.
  int soLogoCurta = caption && ajustes_home_nuviofy() && !heroCompactoTelefone() && nuvCopiaCurta();
  if (soLogoCurta) caption = 0;
  float captionH = caption ? txt_bloco_corta(heroMetaEstilo(), ci->titulo, 255, 255, 255,
                                            -1, 0, sinW, heroMetaLinha(), 0, 1) : 0;
  // Padrão has a shorter banner: fit the logo into the measured remaining
  // space when every real information line exists, including a caption.
  float minTop = 24.0f;
  if (lay == HOME_LAYOUT_PADRAO)
    minTop = base - ANC(NV_PAD_BANNER_H - NV_PAD_TEXTO_BASE) + 24.0f;
  else if (lay == HOME_LAYOUT_DINAMICA)
    minTop = base - ANC(NV_DIN_HERO_H - NV_DIN_TEXTO_BASE) + 54.0f;
  // Casa (2026-12-12): a tall, wide logo (The Boondocks) went under the bar at the top: it stays below it.
  // Casa (2026-12-14): `lay` is never NUVIOFY here (the Nuviofy home borrows the Moderna geometry), so this
  // limit was dead: now it serves the compact styles only (full screen stays as it was). In the carousel the block also stays inside the card.
  else if (nuvCompacto()) minTop = nuvCartao() ? ANC(NV_NUV2_CARD_Y + 26.0f) : 106.0f;
  // Casa (2026-12-18): in the carousel the ceiling travels with the base, by the span of the layout in use (tall
  // or short card), so the block is laid out the same on every frame and only translates.
  if (nuvAltaCopia && !heroCompactoTelefone())
    // 54 = 26 above the block + 28 below it inside the card; the full-width moments keep their 32 px more (106 vs 138).
    // Casa (2026-12-18): Opera's base sits 55 px above the card's bottom (heroBaseCopia), not 28: with the old 54 the
    // ceiling was 27 px too high and on the 296 px card the logo poked out of the card's top edge (Mi Box photo, 02:35).
    minTop = base - ANC((nuvCopiaCurta() ? NV_NUV2_CARD_H_BAIXA : NV_NUV2_CARD_H_ALTA) -
                        (ajustes_home_opera() ? 26.0f + 55.0f : 54.0f) + (nuvCartao() ? 0.0f : 32.0f));
  if (!heroCompactoTelefone() && !homeRetratoTelefone() && sinopse[0])
    hSin += txt_linha(heroSinEstilo(), "Ag", 255, 255, 255, 255).h - heroSinEntrelinha();
  AmigosTitulo amigos;
  int temAmigos = ci && ci->imdb[0] && amigostitulo_obter(ci->imdb, &amigos);
  float friendsH = temAmigos ? NV_AMIGOS_HERO_H : 0.0f;
  if (vitTeto > minTop) minTop = vitTeto;
  HeroCopyLayout copy = heroCopyLayout(base, hSin, metaLinha[0] != 0, temSec,
                                      captionH, logoH, btnH, btnGap, minTop, slot, friendsH);
  TxtLinha tituloTelefone = {0};
  if (ajustes_hero_tamanho() && !heroCompactoTelefone()) {
    // Keep the enlarged block above the same row boundary and below the header.
    // Casa (2026-12-14): compact styles: the logo gives way first. An enlarged logo ate the synopsis down
    // to one line ("si legge solo una riga di trama").
    float logoQuer = nuvCompacto() ? fminf(logoH, ANC(NV_NUV2_LOGO_MIN)) : logoH;
    while (copy.logo + copy.logoHeight - minTop < logoQuer && sinopse[0] && sinLinhas > 1) {
      sinLinhas--;
      hSin = txt_bloco_corta(heroSinEstilo(), sinopse, 255, 255, 255, -1, 0,
                             sinW, heroSinEntrelinha(), 0, sinLinhas);
      hSin += txt_linha(heroSinEstilo(), "Ag", 255, 255, 255, 255).h - heroSinEntrelinha();
      copy = heroCopyLayout(base, hSin, metaLinha[0] != 0, temSec,
                            captionH, logoH, btnH, btnGap, minTop, slot, friendsH);
    }
  }
  // Casa (2026-12-18): the logo's resting base, before the slide below moves it: the short card's logo ceiling is
  // measured on it, so the logo keeps one size while the block slides (the vitrine refit keeps the same base).
  const float baseLogoRepouso = copy.logo + copy.logoHeight;
  // Casa (2026-12-18): LATE DATA SLIDES THE BLOCK, it does not jump it. The block stands on its base and grows
  // upward, so a line arriving after the title (friends, the release caption, a synopsis that changes its line
  // count, the meta line) moved the logo and the meta line 30-60 px in one frame. For the same title, a change
  // of those inputs slides the block to its new layout over ~180 ms; a new title takes its layout at once.
  // Only the main block in the ordinary hero (not the collection vitrine nor the phone, which refit below).
  if (principal && ci && vitTeto <= 0.0f && !heroCompactoTelefone() && !homeRetratoTelefone()) {
    // The offset between what was on screen in the last frame and the new layout decays to zero: a second change
    // mid-slide starts from where the block actually is. The logo's height is never blended (no resizing), and
    // the short/tall card swap (nuvCopiaCurta, hidden under its own fade) resets instead of sliding.
    enum { NC = 6 };
    static char deIm[sizeof ci->imdb];
    static float inAgora[5], d0[NC], mostrado[NC];
    static int curtaAntes = -1, temMostrado;
    static Uint32 desde, ultimo;
    const float in[5] = { hSin, captionH, friendsH, metaLinha[0] ? 1.0f : 0.0f, temSec ? 1.0f : 0.0f };
    float *campo[NC] = { &copy.logo, &copy.caption, &copy.friends, &copy.meta, &copy.secondary, &copy.synopsis };
    const int curta = nuvCopiaCurta();
    const Uint32 agoraC = SDL_GetTicks();
    if (strcmp(deIm, ci->imdb) || !ci->imdb[0] || anim_politica_reduzida || curta != curtaAntes || !temMostrado ||
        agoraC - ultimo > 100u) {   // the hero was not drawn for a while: `mostrado` is stale
      snprintf(deIm, sizeof deIm, "%s", ci->imdb);
      memcpy(inAgora, in, sizeof in);
      curtaAntes = curta;
      desde = 0;
    } else if (memcmp(inAgora, in, sizeof in)) {
      memcpy(inAgora, in, sizeof in);
      for (int k = 0; k < NC; k++) d0[k] = mostrado[k] - *campo[k];
      desde = agoraC ? agoraC : 1u;
    }
    if (desde) {
      float t = (agoraC - desde) / 180.0f;
      if (t >= 1.0f) desde = 0;
      else {
        float rest = 1.0f - anim_saida(t);
        for (int k = 0; k < NC; k++) *campo[k] += d0[k] * rest;
      }
    }
    for (int k = 0; k < NC; k++) mostrado[k] = *campo[k];
    temMostrado = 1;
    ultimo = agoraC;
  }
  if (vitTeto > 0.0f && !heroCompactoTelefone()) {
    // COLLECTION VITRINE: the block does not rise into the header (ring, selector). The logo shrinks down to 88 px (the name, down to its height); when
    // space is missing, the synopsis loses lines first, then the friends line.
    float minLogo = 88.0f;
    if (!tlogo && mostraNomeLogo && ci && ci->titulo[0])
      minLogo = (float)txt_linha_corta(TXT_TITULO1, ci->titulo, 255, 255, 255, 255, maxWLogo).h;
    while (copy.logo + copy.logoHeight - minTop < minLogo && (hSin > 0.0f || friendsH > 0.0f)) {
      if (hSin > 0.0f) hSin = fmaxf(0.0f, hSin - heroSinEntrelinha());
      else friendsH = 0.0f, temAmigos = 0;
      copy = heroCopyLayout(base, hSin, metaLinha[0] != 0, temSec,
                            captionH, logoH, btnH, btnGap, minTop, slot, friendsH);
    }
    sinLinhas = (int)ceilf(hSin / heroSinEntrelinha());
    float fundo = copy.logo + copy.logoHeight;
    copy.logoHeight = fminf(logoH, fmaxf(minLogo, fundo - minTop));
    copy.logo = vitTopoBloco = fundo - copy.logoHeight;
  }
  if (heroCompactoTelefone()) {
    float minLogo = 48.0f;
    if (!tlogo && mostraNomeLogo && ci && ci->titulo[0]) {
      tituloTelefone = txt_linha_corta(TXT_TITULO2, ci->titulo, 255, 255, 255, 255, maxWLogo);
      minLogo = (float)tituloTelefone.h;
    }
    minTop = 132.0f;
    if (lay == HOME_LAYOUT_PADRAO)
      minTop += base - ANC(NV_PAD_BANNER_H - NV_PAD_TEXTO_BASE);
    else if (lay == HOME_LAYOUT_DINAMICA)
      minTop += base - (alturaTextoHeroDin() - ANC(NV_DIN_TEXTO_BASE));
    copy = heroCopyTelefone(base, &hSin, metaLinha[0] != 0, temSec, &captionH,
                            logoH * 0.75f, btnH, btnGap, minTop, slot, &friendsH, minLogo);
    sinLinhas = hSin > 0.0f ? (int)ceilf(hSin / heroSinEntrelinha()) : 0;
    temAmigos = friendsH > 0.0f;
    caption = captionH > 0.0f;
  }
  logoH = copy.logoHeight;
  float ySin = copy.synopsis, ySec = copy.secondary, yMeta = copy.meta;
  float logoY = copy.logo - cin * NV_CINEMA_DESCE;
  if (tlogo) {
    float ap = tex_aspecto(urlLogo);
    if (ap <= 0.0f) ap = 4.0f;
    float hTit = logoH, wTit = hTit * ap;
    if (wTit > maxWLogo) { wTit = maxWLogo; hTit = wTit / ap; }
    // Casa (2026-12-13): a logo both wide and tall ended under the tabs at the top. One fixed ceiling, so
    // that it never changes size while it moves (the resting x, not the one of the sliding swap).
    if (ajustes_home_nuviofy() && homeConteudoX() + wTit > 580.0f && hTit > 130.0f) { hTit = 130.0f; wTit = hTit * ap; }
    // Align the image to the slot base so actions sit directly below even
    // when a wide logo uses less than the maximum reserved height.
    // Casa (2026-12-18): in the short card the logo never rises above the block's ceiling (26 px inside the card): when the
    // laid-out slot is taller than the room left, the logo shrinks on its own base instead of crossing the card's edge.
    // Measured on the resting base (not the sliding one, nor the Cinema descent), so the size stays fixed while it moves.
    if (ajustes_home_nuviofy() && !heroCompactoTelefone() && nuvCopiaCurta() && baseLogoRepouso - hTit < minTop) {
      hTit = fmaxf(ANC(20.0f), baseLogoRepouso - minTop);
      wTit = hTit * ap;
    }
    GfxRect rl = { x, logoY + logoH - hTit, wTit, hTit };
    // Home: in Cinema the new logo ENTERS growing from 96% to 100% along with the art (heroEntra), pinned by the left base: nothing below changes place.
    if (ajustes_home_cinema() && heroEntra < 1.0f) {
      float k = 0.96f + 0.04f * heroEntra;
      rl.w = wTit * k; rl.h = hTit * k; rl.y += hTit - rl.h;
    }
    // CINEMA MODE: the logo SHRINKS and MOVES to the bottom-left corner. (In the details it cross-fades, but there the small logo is another drawing; here
    // it is the same logo, so the path is continuous.) Same measures as trailercinema.h.
    if (cin > 0.0f) {
      float wc, hc, fim;
      trailercinema_logo(ap, &wc, &hc);
      fim = trailercinema_base();
      rl.w = anim_mistura(wTit, wc, cin);
      rl.h = anim_mistura(hTit, hc, cin);
      rl.y = anim_mistura(logoY + logoH, fim, cin) - rl.h;
    }
    gfx_tex_aspect_atual = 0.0f;
    // A dark logo turns white. Same rule as the details screen: TMDB does not mark light/dark, so the decision comes from the MEASURED luminance (tex_luminancia).
    // A light or coloured logo passes intact; -1 (still loading) does not tint.
    { GfxModo m = tex_marca_escura(urlLogo) ? GFX_MARCA : GFX_TEXTO;
      // THE TITLE'S LOGO FOLLOWS THE ART, not the text. MEASURED: 205 ms after the key the old art was still at 85% and the logo had ALREADY disappeared
      // entirely; it only reappears in the same frame in which the new art comes in.
      // OLED: with the option on, the logo disappears while the trailer plays (cin = 1) instead of staying still in the corner; it comes back when the trailer stops.
      gfx_rect(rl, tlogo, m, 0, 0, 0, 0.0f, 1, 1, 1,
               aTexto * heroEntra * (ajustes_esconder_logo_trailer() ? 1.0f - cin : 1.0f)); }
  // Casa (2026-12-18): short card whose logo is still loading: no big name meanwhile (it would vanish when the logo lands).
  // If the logo fails, caption and soLogoCurta are 0 from the next frame and the name is drawn as before.
  } else if (mostraNomeLogo && !caption && !soLogoCurta) {
    // .legacy-webos .home-hero-title-text: 76px (components.css:19164), not the 56 of the default theme.
    // No title is INVENTED without one. Here there was a demo list ("Ruptura", "Silo", "Shrinking"...) that filled the hero with the name of another series
    // when the item still had no name: indistinguishable from real data for whoever looks at the screen. Same family as the cast and the rating that have
    // already left the details. Without a name, the hero keeps only the art, which is enough, and the text appears when the data arrives.
    if (ci && ci->titulo[0]) {
      // Casa (2026-12-12): a long name was cut after two words ("Oprah Winfrey..."). It takes two
      // lines of the smaller title, as wide as the synopsis, standing on the same base.
      // Casa (2026-12-18): in the short card (Opera with focus on the rows) the logo slot is ~57 px: two 54 px lines
      // or one TXT_TITULO1 line stood out over its top edge. There the name takes one line of the smaller title.
      if (ajustes_home_nuviofy() && !heroCompactoTelefone() && nuvCopiaCurta()) {
        TxtLinha tit = txt_linha_corta(TXT_TITULO2, ci->titulo, 255, 255, 255, 255, maxWLogo);
        txt_desenhar_alpha(tit, x, logoY + logoH - (float)tit.h, aTexto * (1.0f - cin));
      } else if (ajustes_home_nuviofy() && !heroCompactoTelefone() &&
          // Casa (2026-12-18): measured, not rasterised: a 150-character name made a 5000 px texture just to compare.
          (float)txt_largura(TXT_TITULO1, ci->titulo) > maxWLogo) {
        const float lead = 54.0f, tw = fmaxf(sinW, maxWLogo);
        float th = txt_bloco_corta(TXT_TITULO2, ci->titulo, 255, 255, 255, x, 0, tw, lead, 0.0f, 2);
        txt_bloco_corta(TXT_TITULO2, ci->titulo, 255, 255, 255, x, logoY + logoH - th, tw, lead,
                        aTexto * (1.0f - cin), 2);
      } else {
        TxtLinha tit = heroCompactoTelefone() ? tituloTelefone
                     : txt_linha_corta(TXT_TITULO1, ci->titulo, 255, 255, 255, 255, maxWLogo);
        txt_desenhar_alpha(tit, x, logoY + logoH - (float)tit.h,
                           aTexto * (1.0f - cin));
      }
      // Without a logo, the small name comes in below (the same as in the details).
      if (cin > 0.005f) {
        TxtLinha t2 = txt_linha_corta(TXT_TITULO2, ci->titulo, 255, 255, 255, 255,
                                      NV_DETW_LOGO_MAXW * 0.5f);
        txt_desenhar_alpha(t2, x, trailercinema_base() - t2.h, ajustes_esconder_logo_trailer() ? 0.0f : aTexto * cin);
      }
    }
  }

  if (caption && aCopy > 0.004f)
    txt_bloco_corta(heroMetaEstilo(), ci->titulo, 255, 255, 255, x, copy.caption,
                    sinW, heroMetaLinha(), aCopy, 1);

  if (temAmigos && aCopy > 0.004f) {
    static const float ANEL[3] = { 0.04f, 0.045f, 0.055f };
    char linha[200];
    float d = NV_AMIGOS_HERO_H, lx;
    lx = x + svd_amigos_pilha(x, copy.friends, d, &amigos, amigos.n < 3 ? amigos.n : 3, 1, ANEL, aCopy) + 14.0f;
    amigostitulo_linha_destaque(&amigos, linha, sizeof linha);
    if (linha[0]) {
      TxtLinha lf = txt_linha_corta(heroMetaEstilo(), linha, 214, 217, 224, 255, sinW - (lx - x));
      txt_desenhar_alpha(lf, lx, copy.friends + (d - lf.h) * 0.5f, aCopy);
    }
  }

  if (metaLinha[0] && aCopy > 0.004f) {
    float badgeW=ci?badges_desenhar(badges_provedor(ci->provNome),x,yMeta,150,24,aCopy):0;
    // Casa (2026-12-18): Opera, as Debrid Stream: the rating opens the line as a green percentage ("68%") in place
    // of the IMDb badge at its end, and the line is near white instead of grey.
    const int opera = ajustes_home_opera();
    if (opera && ci) {
      // Casa (2026-12-18): the rating often arrives a moment after the title: the line slides aside for it in
      // ~150 ms and the percentage fades in, instead of the whole line jumping ~80 px in one frame. A new title
      // takes its value at once (the hero copy changes as one block).
      // Casa (2026-12-18, later): owner's rule "nothing moves": while the thumb can still land the slot is FIXED at
      // the width of "100%" and the percentage fades in there; the slide is left only for the rare title whose
      // summary ends with no rating at all (the empty slot closes).
      static char pctDe[sizeof ci->imdb];
      static float pctW;
      static Uint32 pctEm, pctVisto;
      const Uint32 agora = SDL_GetTicks();
      const int tem = nota[0] && imdbRating > 0;
      TxtLinha lp = { 0 };
      float alvo = 0.0f, dt = pctEm ? (agora - pctEm) / 1000.0f : 0.0f, aPct = 1.0f;
      char pct[8];
      if (tem || heroPolegarEspera(ci)) alvo = txt_linha(heroMetaEstilo(), "100%", 46, 208, 122, 255).w + 18.0f;
      if (tem) {
        snprintf(pct, sizeof pct, "%d%%", imdbRating);
        lp = txt_linha(heroMetaEstilo(), pct, 46, 208, 122, 255);
      }
      // Only the main block keeps the state; the block leaving during a swap uses its final value.
      float w = alvo;
      if (principal) {
        if (strcmp(pctDe, ci->imdb) || !ci->imdb[0] || anim_politica_reduzida) {
          snprintf(pctDe, sizeof pctDe, "%s", ci->imdb);
          pctW = alvo;
          pctVisto = tem ? 1u : 0u;   // a value already there on a new title shows at once, with the block
        } else pctW += (alvo - pctW) * fminf(1.0f, dt * 20.0f);
        if (fabsf(alvo - pctW) < 0.5f) pctW = alvo;
        pctEm = agora;
        w = pctW;
        if (tem && !pctVisto) pctVisto = agora ? agora : 2u;
        if (tem && pctVisto > 1u && !anim_politica_reduzida) aPct = fminf(1.0f, (float)(Uint32)(agora - pctVisto) / 200.0f);
      }
      if (tem && alvo > 0.0f) txt_desenhar_alpha(lp, x + badgeW, yMeta, aCopy * aPct * fminf(1.0f, w / alvo));
      badgeW += w;
    }
    const int cinza = opera ? 235 : 179;
    // Casa (2026-12-19): a line too long for the column drops its last whole parts ("  •  2026", "  •  Serie TV")
    // instead of ending in "..." (seen on the Mi Box: "Serie TV • ..."); "..." stays only if the first part alone does not fit.
    { const char *sep = "  \xe2\x80\xa2  ";
      char *ult;
      while (txt_largura(heroMetaEstilo(), metaLinha) > (int)(sinW - badgeW) && (ult = strstr(metaLinha, sep)) != NULL) {
        char *q;
        while ((q = strstr(ult + 1, sep)) != NULL) ult = q;
        *ult = 0;
      } }
    TxtLinha lm = txt_linha_corta(heroMetaEstilo(), metaLinha, cinza, cinza, cinza, 255,
                                  sinW-badgeW);
    // META AND SYNOPSIS CHANGE AT ONCE, without fading with the art. MEASURED: in the frame at 205 ms, with the old art still at 85%, the meta line and the
    // synopsis were already the NEW title's, with opaque text. Multiplying by a swap alpha here was our own invention. And with the rasteriser doing 2 lines
    // per frame (text.c:40), fading text that is still settling is the worst possible case.
    txt_desenhar_alpha(lm, x+badgeW, yMeta, aCopy);
    if (metaBadges) {
      float bx = x + badgeW + lm.w + 14.0f, by = yMeta + (lm.h - BADGE_H) * 0.5f;
      if (selo && bx + badge_largura(selo) <= x + sinW)
        bx += badge_desenhar(bx, by, selo, BADGE_NEUTRO, aCopy) + 10.0f;
      // Casa (2026-12-18): the owner asked for the green thumb and percentage of the Opera title page in place
      // of the IMDb badge here too ("il pollicione stile Netflix"). Same width rule: drawn whole or not at all.
      if (!opera && nota[0] && imdbRating > 0) {
        char pct[8];
        const float ic = BADGE_H;
        snprintf(pct, sizeof pct, "%d%%", imdbRating);
        TxtLinha lp = txt_linha(heroMetaEstilo(), pct, 46, 208, 122, 255);
        if (bx + ic + 10.0f + lp.w <= x + sinW) {
          gfx_icone((GfxRect){ bx, yMeta + (lm.h - ic) * 0.5f, ic, ic }, "pl_thumbs-up",
                    46 / 255.0f, 208 / 255.0f, 122 / 255.0f, aCopy);
          txt_desenhar_alpha(lp, bx + ic + 10.0f, yMeta + (lm.h - lp.h) * 0.5f, aCopy);
        }
      }
    }
  }

  if (temSec && aCopy > 0.004f) {
    float cx = x;
    float a = aCopy;
    float scale = ajustes_hero_escala_info();
    float rowW = sinW / scale;
    if (scale != 1.0f) gfx_transformar(x, ySec, scale, 0, 0);
    if (destaque[0]) {
      // .home-modern-hero-highlight: branco cheio, peso 600, tracking 0.04em.
      cx += txt_tracking(TXT_HERO_SEC, destaque, 255, 255, 255, cx, ySec, a,
                         NV_FT_HERO_SEC * 0.04f);
      cx += 14.0f;
    }
    if (selo && !metaBadges) {
      // The same 28 px badge as in the Saved tab and in the details; the rating does not get its own red box on each surface.
      float bw = badge_largura(selo);
      if (cx + bw <= x + rowW)
        cx += badge_desenhar(cx, ySec + (heroSecLinha() / scale - BADGE_H) * 0.5f,
                             selo, BADGE_NEUTRO, a) + 14.0f;
    }
    if (nota[0] && imdbRating > 0 && !metaBadges) {
      // Casa (2026-12-18): the green thumb here too (the value is the average, not an IMDb rating any more).
      char pct[8];
      const float ic = BADGE_H;
      snprintf(pct, sizeof pct, "%d%%", imdbRating);
      TxtLinha lp = txt_linha(TXT_HERO_SEC, pct, 46, 208, 122, 255);
      const float ly = ySec + heroSecLinha() / scale * 0.5f;
      if (cx + ic + 10.0f + lp.w <= x + rowW) {
        gfx_icone((GfxRect){ cx, ly - ic * 0.5f, ic, ic }, "pl_thumbs-up",
                  46 / 255.0f, 208 / 255.0f, 122 / 255.0f, a);
        txt_desenhar_alpha(lp, cx + ic + 10.0f, ly - lp.h * 0.5f, a);
      }
    }
    if (scale != 1.0f) gfx_sem_transformar();
  }

  if (sinopse[0] && (!(heroCompactoTelefone() || vitTeto > 0.0f) || hSin > 0.0f) && aCopy > 0.004f)
    txt_bloco_corta(heroSinEstilo(), sinopse, 255, 255, 255, x, ySin, sinW,
                    heroSinEntrelinha(), aCopy, sinLinhas);
  return copy.action;
}

// `saida` = 0..1 of how much the details have already taken the screen. Only the TEXT of the hero leaves (it goes down and fades); the art stays still,
// because it is the same art the details will use. That was what was missing for the opening to read as a layout rearrangement and not as a screen change.
static void ponteiroHero(int a, int b);
// Casa (2026-12-14): 1 when the hero is the floating carousel card. The friends
// row keeps the full-width banner: its text is laid out for the whole screen.
static int colecaoEditorialFoco(void) {
  const ColFolder *f;
  if (focoHero || foco.fileira < 0 || foco.fileira >= nFileiras || fileiras[foco.fileira].tipo != FILEIRA_CATALOGOS ||
      foco.coluna < 0 || foco.coluna >= fileiras[foco.fileira].n) return 0;
  f = col_folder(fileiras[foco.fileira].folders[foco.coluna]);
  return f && f->editorial;
}
static int nuvCartao(void) {
  if (nuvEstilo() != AJ_HERO_ESTILO_CARROSSEL) return 0;
  if (!focoHero && foco.fileira >= 0 && foco.fileira < nFileiras &&
      fileiras[foco.fileira].tipo == FILEIRA_SOCIAL) return 0;
  // Casa (2026-12-14): the collections live in the same card (it jumped to a full-width banner and back);
  // only the package's "editorial" folders keep their own rectangle, their art is drawn for it.
  if (colecaoEditorialFoco()) return 0;
  return 1;
}
static GfxRect heroArtworkRect(int lay, int cheio) {
  if (lay == HOME_LAYOUT_PADRAO) return padBannerRect();
  if (nuvCartao() && !homeRetratoTelefone())
    return (GfxRect){ANC(NV_NUV2_CARD_X), ANC(NV_NUV2_CARD_Y), ANC(NV_NUV2_CARD_W), ANC(nuvCardH())};   // Casa (2026-12-18): animated height
  // Casa (2026-12-18): the carousel's full-width moments (Social row, editorial folders) end 50 px above the shelf, as the 540 art did over 590.
  if (nuvAltaAtiva()) return (GfxRect){0, 0, NV_TELA_W, ANC(shelfTopRaw() - 50.0f) + nuvDesce()};
  if (nuvCompacto() && !homeRetratoTelefone()) return (GfxRect){0, 0, NV_TELA_W, ANC(NV_NUV2_ARTE_H)};
  GfxRect r = lay == HOME_LAYOUT_DINAMICA
            ? (GfxRect){0, dinHeroY(), NV_TELA_W, ANC(NV_DIN_ARTE_H)}
            : cheio ? (GfxRect){0, 0, NV_TELA_W, ANC(ajustes_home_nuviofy() ? NV_NUV_HERO_ARTE_H : NV_HERO_CHEIO_H)}
                    : (GfxRect){ANC(NV_HERO_ARTE_X), 0, ANC(NV_HERO_ARTE_W), ANC(NV_HERO_ARTE_H)};
#ifdef NV_TOUCH_UI
  if (heroCompactoTelefone()) {
    if (lay == HOME_LAYOUT_DINAMICA) r.h = repousoFileirasDin() - 20.0f;
    else {
      float repouso = shelfTop() + empurraHeroModerna() - 20.0f;
      float primeira = topoFileiras() - scrollY - 20.0f;
      r.h = fminf(r.h, fminf(repouso, fmaxf(132.0f, primeira)));
      if (homeRetratoTelefone()) { r.x = 0.0f; r.w = NV_TELA_W; }
      else r.w = fminf(r.w, NV_TELA_W - r.x);
    }
  }
#endif
  return r;
}

static GfxRect heroArtworkOverlayRect(GfxRect r, GfxRect hero) {
#ifdef NV_TOUCH_UI
  if (heroCompactoTelefone()) {
    float x = fmaxf(r.x, hero.x), y = fmaxf(r.y, hero.y);
    float dir = fminf(r.x + r.w, hero.x + hero.w);
    float base = fminf(r.y + r.h, hero.y + hero.h);
    if (r.w <= 0.0f || r.h <= 0.0f || dir <= x || base <= y)
      return (GfxRect){x, y, 0, 0};
    float escala = fminf(1.0f, fminf((dir - x) / r.w, (base - y) / r.h));
    float w = r.w * escala, h = r.h * escala;
    return (GfxRect){dir - w, y, w, h};
  }
#else
  (void)hero;
#endif
  return r;
}

// THE BANNER OF A COLLECTION (Casa, 2026-12-14: taken out of desenhaHero, so a change can draw two of
// them). `cor` = it is the one in command of the live colour.
static float colVeuK = 1.0f;   // Casa (2026-12-14): the reading veil leaves with the distance from the centre
static void colecaoArte(const ColFolder *folder, GfxRect r, int modoHero, float aArte, int cor) {
  int ehDiretor=!strcasecmp(folder->group,"Directors");
  // The collection already brings the right banner: it is a neutral background, with no lettering, made to receive the content on top. The director's portrait
  // comes in as a second layer, dissolved on the right side: never as a card, and never as the backdrop of a known film.
  // THE WEB ORDER: heroBackdropUrl > coverImageUrl > backdropImageUrl of the collection (col_banner). Before, a folder without its own hero took the group's
  // background ahead of the cover, and one with nothing stayed empty.
  const char *art=col_banner(folder);
  GLuint t=0;
  if (ehDiretor) {
    // Person: the background is the backdrop of the best-known title; without it, a flat dark background. Never the portrait (not even the package's), enlarged.
    diretor_pedir(folder->title);
    art=diretor_hero(folder->title);
    if (!art[0]) gfx_cor(r,nuvCartao()?ANC(NV_NUV2_CARD_RAIO)/r.h:0,0.035f,0.035f,0.05f,aArte);
  }
  if (!t && art[0] && cor >= 0) t=tex_obter_hero(art);   // Casa (2026-12-14): -1 = a card at the side, small picture only
  // Casa (2026-12-14): until the big picture is decoded, the small one that colecaoPasso asked in advance.
  if (!t && art[0]) t=tex_obter_larg(art,NV_NUV2_PEQ_W);
  if (modoHero==GFX_VITRINE && nuvCartao()) {
    vitVeu=0.94f*colVeuK; vitAncora=0.30f; vitDissolve=0.0f; vitVeuIni=0.0f; vitRaio=ANC(NV_NUV2_CARD_RAIO)/r.h;
    if (!t) gfx_cor(r,vitRaio,0.12f,0.12f,0.13f,aArte);
  }
  if (art[0] && cor > 0) corviva_definir(art, CORVIVA_HOME);
  if(t){gfx_tex_aspect_atual=tex_aspecto(art);
    if(modoHero==GFX_VITRINE)   // Padrao: full screen, dissolved at the base
      gfx_rect(r,t,modoHero,vitVeu,vitAncora,vitDissolve,vitRaio,vitVeuIni,0,0,aArte);
    else gfx_rect(r,t,modoHero,0,0,0,0,0,0,0,aArte);
    gfx_tex_aspect_atual=0;}
}
static void colecaoTexto(const ColFolder *folder, float x, float a) {
  int details=ajustes_hero_pasta_detalhes(), ehDiretor=!strcasecmp(folder->group,"Directors");
  // Casa (2026-12-18): the carousel card is 300 px tall on the rows (it was 430), so the sheet moves up 42 px
  // and its caption sits 28 px inside the card's bottom edge, which it follows while the card changes height.
  const int cartaCurta = nuvAltaAtiva() && nuvCartao();
  const float dy = cartaCurta ? -42.0f : 0.0f;
  const float yCapCarta = ANC(NV_NUV2_CARD_Y + nuvCardH()) - 28.0f - 30.0f;
  if(details) {
    TxtLinha group=txt_linha(TXT_HERO_META,folder->group,201,206,218,255);
    txt_desenhar_alpha(group,x,NV_COLLECTION_HERO_GROUP_Y+dy,a);
  }
  if (ehDiretor) {
    TxtLinha name=txt_linha_corta(TXT_TITULO1,folder->title,244,243,247,255,homeTextoLargura(780));
    txt_desenhar_alpha(name,x,NV_COLLECTION_HERO_LOGO_Y+dy,a);
    if(!details) return;
    const char *meta=diretor_meta(folder->title);
    if (meta[0])
      txt_desenhar_alpha(txt_linha_corta(TXT_HERO_META,meta,201,206,218,255,homeTextoLargura(780)),
                         x,NV_COLLECTION_HERO_LOGO_Y+dy+92.0f,a);
    const char *con=diretor_conhecido(folder->title);
    if (con[0] && !cartaCurta) {   // Casa (2026-12-18): no room for this line on the short card
      char linha[300];
      snprintf(linha,sizeof linha,i18n("Conhecido por  %s"),con);
      txt_desenhar_alpha(txt_linha_corta(TXT_HERO_META,linha,220,224,233,255,homeTextoLargura(780)),
                         x,NV_COLLECTION_HERO_LOGO_Y+136.0f,a);
    }
    char caption[96];
    snprintf(caption, sizeof caption, i18n("%d %s · OK para explorar"),
             folder->nSources, i18n(folder->nSources == 1 ? "lista" : "listas"));
    txt_desenhar_alpha(txt_linha_corta(TXT_HERO_SIN, caption,
                                       205, 210, 221, 255, homeTextoLargura(780)),
                       x, cartaCurta ? yCapCarta : fminf(NV_COLLECTION_HERO_CAPTION_Y, shelfTop() - nuvSubida - 52.0f), a);
    return;
  }
  // Collection logos are art, not rasterised text. The decode limit stays above the drawn size to preserve sharpness when the logo's proportion asks for the maximum height.
  const char *urlFl=(!ehDiretor && folder->logo[0])
    ?artehero_url_logo_larg(folder->logo,NV_COLLECTION_HERO_LOGO_MAX_W+40.0f):NULL;
  GLuint logo=urlFl?tex_obter_logo_larg(urlFl,NV_COLLECTION_HERO_LOGO_MAX_W+40.0f):0;
  float ap=logo?tex_aspecto(urlFl):0;
  const float yLogo=NV_COLLECTION_HERO_LOGO_Y+dy;
  // Casa (2026-12-18): on the short card the logo stops 12 px above the caption.
  // The limit comes from the SHORT card's caption (fixed), never from the animated one: the logo must not resize.
  const float maxHLogo=cartaCurta?fminf(NV_COLLECTION_HERO_LOGO_MAX_H,
                                        ANC(NV_NUV2_CARD_Y+NV_NUV2_CARD_H_BAIXA)-58.0f-12.0f-yLogo):NV_COLLECTION_HERO_LOGO_MAX_H;
  float fimTitulo=yLogo+maxHLogo;
  if(logo&&ap>0){
    float w=NV_COLLECTION_HERO_LOGO_MAX_W,h=w/ap;
    if(h>maxHLogo){h=maxHLogo;w=h*ap;}
    gfx_rect((GfxRect){x,yLogo,w,h},logo,
             tex_marca_escura(urlFl)?GFX_MARCA:GFX_TEXTO,
             0,0,0,0,.96f,.97f,.98f,a);
    fimTitulo=yLogo+h;
  } else {
    TxtLinha name=txt_linha_corta(TXT_TITULO1,folder->title,241,243,247,255,homeTextoLargura(700));
    txt_desenhar_alpha(name,x,yLogo,a);
    fimTitulo=yLogo+name.h;
  }
  if(!details) return;
  char caption[96];snprintf(caption,sizeof caption,i18n("%d %s · OK para explorar"),folder->nSources,i18n(folder->nSources==1?"lista":"listas"));
  // Casa (07/12/2026): with the rows raised (Nuviofy) the caption stays above the focused row header.
  float yCap=cartaCurta?yCapCarta:fminf(NV_COLLECTION_HERO_CAPTION_Y, shelfTop() - nuvSubida - 52.0f);
  if(ehDiretor) {
    // The TMDB person sheet below the name: who they are, when and where they were born, three lines of bio and the titles they are known for. It arrives in the
    // background; until it arrives, the caption stays where it always was.
    diretor_pedir(folder->title);
    if(diretor_pronto(folder->title)) {
      // The block starts just below the name and ENDS before the row header (NV_SHELF_TOP): the number of bio lines is what gives way.
      // Width 780: it stays short of the cover card (which starts at 1096).
      float yy=fimTitulo+30,teto=shelfTop()-nuvSubida-30,larg=780;
      const char *meta=diretor_meta(folder->title),*bio=diretor_bio(folder->title),*con=diretor_conhecido(folder->title);
      float fixo=(meta[0]?38:0)+(con[0]?38:0)+34;   // meta + conhecido + legenda
      int linhas=(int)((teto-yy-fixo-12)/31);if(linhas>3)linhas=3;
      if(meta[0]){txt_desenhar_alpha(txt_linha_corta(TXT_HERO_META,meta,201,206,218,255,larg),x,yy,a);yy+=38;}
      if(bio[0]&&linhas>0){yy+=txt_bloco(TXT_HERO_SIN,bio,222,225,232,x,yy,larg,31,a,linhas)+12;}
      if(con[0]){char l[300];snprintf(l,sizeof l,i18n("Conhecido por  %s"),con);
        txt_desenhar_alpha(txt_linha_corta(TXT_HERO_META,l,236,232,244,255,larg),x,yy,a);yy+=38;}
      yCap=yy;
    }
  }
  TxtLinha sub=homeRetratoTelefone()
    ?txt_linha_corta(TXT_HERO_SIN,caption,205,210,221,255,homeTextoLargura(900))
    :txt_linha(TXT_HERO_SIN,caption,205,210,221,255);txt_desenhar_alpha(sub,x,yCap,a);
}
// The picture the banner shows, "" when there is none (a director's arrives later, on its own).
static const char *colecaoArteUrl(const ColFolder *f) {
  const char *u = !f ? "" : !strcasecmp(f->group, "Directors") ? diretor_hero(f->title) : col_banner(f);
  return u ? u : "";
}
// Casa (2026-12-14): a collection as a card of the carousel, `d` steps from the centre: the same shape and
// the same movement as a title's card (desenhaCartaNuv). `grande` = -1 for a card that only sits at the side.
static void desenhaCartaCol(const ColFolder *f, GfxRect r, int modoHero, float d, float a, int grande) {
  float u = fminf(1.0f, fabsf(d));
  GfxRect v = r;
  if (!f) return;
  v.x += d * nuvPassoCarta(r) * r.w;
  v.h = r.h * (1.0f - 0.08f * u);
  v.y += (r.h - v.h) * 0.5f;
  a *= 1.0f - 0.38f * u;
  if (v.x >= NV_TELA_W || v.x + v.w <= 0.0f || a <= 0.004f) {
    const char *arte = colecaoArteUrl(f);
    if (arte[0]) (void)tex_obter_larg(arte, NV_NUV2_PEQ_W);
    return;
  }
  colVeuK = 1.0f - u;
  gfx_desliza_atual = (d < 0.0f ? 0.34f : -0.34f) * u * u * u;
  colecaoArte(f, v, modoHero, a, grande);
  gfx_desliza_atual = 0.0f; colVeuK = 1.0f;
  if (u > 0.75f && f->logo[0] && strcasecmp(f->group, "Directors")) {
    const char *url = artehero_url_logo_larg(f->logo, NV_COLLECTION_HERO_LOGO_MAX_W + 40.0f);
    GLuint tl = url ? tex_obter_logo_larg(url, NV_COLLECTION_HERO_LOGO_MAX_W + 40.0f) : 0;
    float ap = tl ? tex_aspecto(url) : 0.0f, cx = d > 0.0f ? v.x + ANC(96.0f) : v.x + v.w - ANC(96.0f);
    if (tl && ap > 0.05f) {
      float w = ANC(148.0f), h = w / ap;
      if (h > ANC(84.0f)) { h = ANC(84.0f); w = h * ap; }
      gfx_tex_aspect_atual = 0.0f;
      gfx_veu_base(v, ANC(NV_NUV2_CARD_RAIO) / v.h, 0.45f, 0.70f * a * (u - 0.75f) * 4.0f);   // Casa (2026-12-18): as desenhaCartaNuv
      gfx_rect((GfxRect){ cx - w * 0.5f, v.y + v.h - ANC(40.0f) - h, w, h }, tl,
               tex_marca_escura(url) ? GFX_MARCA : GFX_TEXTO, 0, 0, 0, 0.0f, 1, 1, 1, a * (u - 0.75f) * 4.0f);
    }
  }
}
static const ColFolder *colVizinha(int passo) {
  int c = colCol + passo;
  if (colFil < 0 || colFil >= nFileiras || fileiras[colFil].tipo != FILEIRA_CATALOGOS || colCol < 0 ||
      colCol >= fileiras[colFil].n || fileiras[colFil].folders[colCol] != colSel ||
      c < 0 || c >= fileiras[colFil].n) return NULL;
  { const ColFolder *f = col_folder(fileiras[colFil].folders[c]);
    return f && !f->editorial ? f : NULL; }
}
static void colecaoCartas(GfxRect r, int modoHero, float aArte, float aTxt) {
  const ColFolder *f = col_folder(colSel), *g = colAnt >= 0 ? col_folder(colAnt) : NULL;
  const float d0 = colVert ? 0.0f : (float)colDir * (1.0f - anim_suave(colA)), d = colOff + d0, dg = d - (float)colPasso;
  const float passo = nuvPassoCarta(r) * r.w, x = r.x + ANC(NV_NUV2_CARD_PAD);
  #define COL_BORDA(D) (1.0f - anim_suave(anim_clamp((fabsf(D) - 0.45f) / 0.5f, 0.0f, 1.0f)))
  if (!f) return;
  for (int p = -2; p <= 2; p++) {
    if (!p || (g && p == -colPasso)) continue;
    desenhaCartaCol(colVizinha(p), r, modoHero, d + (float)p, aArte * anim_suave(colVizA), -1);
  }
  if (g) desenhaCartaCol(g, r, modoHero, dg, aArte * (colSalto || colA < 1.0f ? COL_BORDA(dg) : 1.0f), 0);
  desenhaCartaCol(f, r, modoHero, d, aArte * (colSalto || colA < 1.0f ? COL_BORDA(d) : 1.0f), colQuer >= 0);
  if (g) {
    float a = nuvTextoA(dg);
    if (a > 0.004f) colecaoTexto(g, x + dg * passo, aTxt * a);
  }
  { float a = nuvTextoA(d);
    if (a > 0.004f) colecaoTexto(f, x + d * passo, aTxt * a); }
  #undef COL_BORDA
}
static void colecaoCamada(GfxRect r, int modoHero, float aArte, float aTxt) {
  if (nuvCartao() && !homeRetratoTelefone()) { colecaoCartas(r, modoHero, aArte, aTxt); return; }
  const ColFolder *f = col_folder(colSel), *g = colT < 1.0f ? col_folder(colAnt) : NULL;
  const float x = nuvCartao() ? r.x + ANC(NV_NUV2_CARD_PAD) : homeConteudoX();
  // On the card the old picture stays whole under the new one; the wide banner has see-through edges and
  // the two have to cross.
  const float t = anim_suave(colT), k = anim_suave(colA), at = anim_suave(anim_clamp(2.0f * colA - 1.0f, 0.0f, 1.0f));
  if (!f) return;
  if (g) colecaoArte(g, r, modoHero, aArte * k * (nuvCartao() ? 1.0f : 1.0f - t), 0);
  colecaoArte(f, r, modoHero, aArte * k * (g ? t : 1.0f), colQuer >= 0);
  if (g && colT < 0.4f) colecaoTexto(g, x, aTxt * at * anim_suave(1.0f - colT / 0.4f));
  colecaoTexto(f, x, aTxt * at * (g ? anim_suave(anim_clamp((colT - 0.4f) / 0.6f, 0.0f, 1.0f)) : 1.0f));
}

// Casa (2026-12-14): the collection's layer, once per frame. The banner was asked for only when its card
// got the focus, with nothing on screen until it was decoded: that was the slowness the owner saw. Now the
// small pictures of the cards around (and of the collection row next to the focused one) are asked for in
// advance, and what is on screen stays until the new one can be shown.
static void colecaoAquecer(int r, int c) {
  const ColFolder *f;
  const char *u;
  if (r < 0 || r >= nFileiras || fileiras[r].tipo != FILEIRA_CATALOGOS || c < 0 || c >= fileiras[r].n) return;
  f = col_folder(fileiras[r].folders[c]);
  if (!f || f->editorial) return;
  u = colecaoArteUrl(f);
  if (u[0]) (void)tex_obter_larg(u, NV_NUV2_PEQ_W);
  // Casa (2026-12-15): item 50, the logo too: the banner came in with the name written in plain text and the
  // logo replaced it half a second later.
  if (f->logo[0] && strcasecmp(f->group, "Directors")) {
    const char *ul = artehero_url_logo_larg(f->logo, NV_COLLECTION_HERO_LOGO_MAX_W + 40.0f);
    if (ul) (void)tex_obter_logo_larg(ul, NV_COLLECTION_HERO_LOGO_MAX_W + 40.0f);
  }
}
static void colecaoPasso(float dt, Uint32 agora) {
  const float k = ajustes_animacoes_reduzidas() ? 1.0f : (dt > 1.0f / 30.0f ? 1.0f / 30.0f : dt) * (1000.0f / NV_NUV2_FADE_MS);
  const int fr = foco.fileira, cartas = nuvCartao() && !homeRetratoTelefone();
  int quer = -1, sai;
  if (!ajustes_home_nuviofy() || layoutHome() != HOME_LAYOUT_MODERNA) {
    colSel = colAnt = colQuer = -1; colA = 0.0f; colT = 1.0f; colOff = colVel = colVizA = 0.0f; return;
  }
  // Hidden behind a page: kept as it is, so coming back does not show the title underneath for a moment.
  if (detail_aberto() || player_aberto() || homeOculta || homePainel) return;
  if (!focoHero && fr >= 0 && fr < nFileiras && fileiras[fr].tipo == FILEIRA_CATALOGOS &&
      foco.coluna >= 0 && foco.coluna < fileiras[fr].n) {
    const ColFolder *f = col_folder(fileiras[fr].folders[foco.coluna]);
    if (f && !f->editorial) quer = fileiras[fr].folders[foco.coluna];
  }
  if (quer != colQuer) { colQuer = quer; colQuerEm = colSaiEm = agora; }
  if (agora - heroUltTecla > 120u) {
    if (quer >= 0) {
      for (int d = 1; d <= 2; d++) { colecaoAquecer(fr, foco.coluna + d); colecaoAquecer(fr, foco.coluna - d); }
    } else for (int d = -1; d <= 2; d++) if (d || focoHero) {
      int r = (focoHero ? 0 : fr) + d;
      if (r >= 0 && r < nFileiras) colecaoAquecer(r, foco.colunaLembrada[r]);
    }
  }
  if (quer >= 0 && quer == colSel && colOff == 0.0f && (colFil != fr || colCol != foco.coluna)) {
    colFil = fr; colCol = foco.coluna; colVizA = 0.0f;   // the same folder in another row
  }
  if (quer >= 0 && quer != colSel && colT >= 1.0f && (!cartas || fabsf(colOff) < 0.50f)) {
    const ColFolder *f = col_folder(quer);
    const char *u = colecaoArteUrl(f);
    int pronta = !u[0] || tex_obter_larg(u, NV_NUV2_PEQ_W) || tex_obter_hero(u);
    if (pronta || agora - colQuerEm >= NV_HERO_ESPERA_MS) {
      // Casa (2026-12-14): the card carousel slides here too, with the same spring as the titles.
      if (cartas) {
        const int dir = fr != colFil ? (fr > colFil ? 1 : -1) : foco.coluna >= colCol ? 1 : -1;
        const int perto = colSel >= 0 && fr == colFil && abs(foco.coluna - colCol) == 1;
        if (colSel >= 0 && !ajustes_animacoes_reduzidas()) {
          colAnt = colSel; colOff += (float)dir; colPasso = dir;
          if (!perto) { colSalto = 1; colVizA = 0.0f; }
        } else if (colA <= 0.0f) {
          colDir = nuvDirecao(fr, foco.coluna);
          colVert = colUltFil != fr ? (fr > colUltFil ? 1 : -1) : 0;
        }
        colSel = quer;
      } else { colAnt = colSel; colSel = quer; colT = colAnt >= 0 ? 0.0f : 1.0f; }
      colFil = fr; colCol = foco.coluna;
    }
  }
  if (cartas && colOff != 0.0f) {
    float d = dt > 1.0f / 30.0f ? 1.0f / 30.0f : dt, c = colVel + NV_NUV2_MOLA_TECLA * colOff, e = expf(-NV_NUV2_MOLA_TECLA * d);
    colOff = (colOff + c * d) * e;
    colVel = (colVel - NV_NUV2_MOLA_TECLA * c * d) * e;
    if (fabsf(colOff) < 0.0005f && fabsf(colVel) < 0.01f) { colOff = colVel = 0.0f; colAnt = -1; colSalto = 0; }
  } else if (!cartas) { colOff = colVel = 0.0f; colSalto = 0; }
  if (colT < 1.0f) colT = fminf(1.0f, colT + k);
  // Leaving: only when the hero under it already shows the right title, so the old one never flashes by.
  sai = quer < 0 && ((heroDesejado < 0 && heroPendente == heroAtual && heroDesliza >= 1.0f && heroSai <= 0.0f) ||
                     agora - colSaiEm >= NV_HERO_REPOUSO_MS + NV_HERO_ESPERA_MS + 300u);
  // Leaving: towards the rows below the cards go left, towards the hero or the rows above they go right.
  if (sai && colA >= 1.0f) {
    colDir = focoHero || fr < colFil ? 1 : -1;
    // Going up it leaves downwards, going down upwards; the title under it comes back out of the shade.
    colVert = cartas ? (focoHero || fr < colFil ? 1 : fr > colFil ? -1 : 0) : 0;
  }
  if (quer >= 0 && colSel >= 0) colA = fminf(1.0f, colA + (cartas ? k * (NV_NUV2_FADE_MS / NV_NUV2_COL_MS) : k));
  else if (sai) colA = fmaxf(0.0f, colA - (cartas ? k * (NV_NUV2_FADE_MS / NV_NUV2_COL_MS) : k));
  colVizA = anim_clamp(colVizA + (quer >= 0 && colA >= 1.0f && !colSalto ? k : -2.0f * k), 0.0f, 1.0f);
  if (colA <= 0.0f && quer < 0) { colSel = colAnt = -1; colT = 1.0f; colOff = colVel = 0.0f; colSalto = 0; colVert = 0; }
  if (quer < 0) colUltFil = focoHero ? -1 : fr;
}
static float heroBaseCopia(int lay, GfxRect r, float empurra, float descida) {
  if (lay == HOME_LAYOUT_PADRAO) return r.y + r.h - ANC(NV_PAD_TEXTO_BASE) + descida;
  if (lay == HOME_LAYOUT_DINAMICA) return r.y + alturaTextoHeroDin() - ANC(NV_DIN_TEXTO_BASE) + descida;
  // Casa (2026-12-18): the carousel's copy rides the card's bottom edge, 28 px inside it (514 on the old 430 card).
  // Casa (2026-12-18): Opera keeps Debrid Stream's 55 px under the "Details" button (button bottom at 878 on the 813 card).
  if (nuvAltaAtiva()) return ANC(NV_NUV2_CARD_Y + nuvCardH() - (ajustes_home_opera() ? 55.0f : 28.0f)) + descida;
  if (nuvCompacto()) return ANC(nuvEstilo() == AJ_HERO_ESTILO_GRADE ? NV_NUV2_GRADE_BASE : NV_NUV2_COPY_BASE) + descida;   // Casa (2026-12-14): compact styles
  if (ajustes_home_nuviofy()) return ANC(NV_NUV_COPY_BASE) + descida;   // Casa (07/12/2026): fixed, mockup D
  return ANC(shelfTopRaw() - NV_HERO_COPY_GAP - 24.0f) + empurra + descida;
}
static GfxRect heroEditorialRect(int editorial, float aspect) {
  float largura = NV_TELA_W;
  GfxRect r = {0, 0, largura, homeRetratoTelefone() ? largura * (500.0f / 1920.0f) : 500.0f};
  if (editorial == 2 && aspect > 0.0f) {
    r.w = fminf(largura, 500.0f * aspect);
    r.h = r.w / aspect; r.x = largura - r.w;
  }
  return r;
}
#ifdef NV_TOUCH_UI
static void heroTrailerAtualizaRect(GfxRect r, float saida) {
  if (telefoneui_ativo() && !heroTrailerNoCartao && saida <= 0.001f && heroTrailerItem >= 0 && heroTrailerItem == heroAtual &&
      trailer_aberto() && !trailer_cheia() && trailer_dono() == TRAILER_DONO_HOME)
    trailer_rect(r);
}
static void alvoAcaoHero(GfxRect r, float saida, float cin, float alpha) {
  if (!telefoneui_ativo()) return;
  float primeira = topoFileiras() - scrollY;
  if (homeRetratoTelefone() && (r.x < homeConteudoX() || r.x + r.w > homeConteudoDireita())) return;
  if (saida <= 0.001f && cin <= 0.005f && alpha > 0.25f &&
      r.y >= 132.0f && r.y + r.h <= fminf(NV_TELA_H, primeira - 24.0f))
    ponteiro_alvo(r.x, r.y, r.w, r.h, ponteiroHero, NULL, 0, 0);
}
#endif
// The veil of the highlight in the new layouts (GFX_VITRINE), `h` = height of the art. On Dinamica the bottom veil starts at the SAME absolute y it had
// with the art at 780 (0.38 x 780): the text reads the same, and the art keeps darkening down to the base.
static void heroVeuLayout(int lay, float h) {
  vitVeu = 0.92f; vitDissolve = 1.0f; vitRaio = 0.0f;
  vitAncora = lay == HOME_LAYOUT_PADRAO ? 0.30f : 0.28f;
  vitVeuIni = lay == HOME_LAYOUT_DINAMICA ? 0.38f * alturaTextoHeroDin() / h : 0.0f;
}
static const char *palcoArte(const CatItem *item) {
  if (!item) return NULL;
  const char *poster = arte_por_formato(item, 0);
  // Resolve the selected source before detail has enriched the catalog.
  const char *art = artehero_url_destaque(item, ajustes_hero_fonte(),
                                         ajustes_hero_arte_diferente());
  if (!art || !art[0] || artehero_mesma_foto(art, item->poster) ||
      artehero_mesma_foto(art, poster) || tex_falhou(art)) return NULL;
  return art;
}
// Triptych side panels: another backdrop variant of the same title, never the
// poster nor the centre art; NULL = reuse the centre art with another crop.
static const char *palcoArteOutra(const CatItem *item, const char *centro, const char *evita) {
  const char *v[3] = { item->backdropTmdb, item->backdropTrakt, item->backdropCatalogo };
  for (int i = 0; i < 3; i++) {
    if (!v[i][0] || artehero_mesma_foto(v[i], centro) || (evita && artehero_mesma_foto(v[i], evita)) ||
        artehero_mesma_foto(v[i], item->poster) || artehero_mesma_foto(v[i], arte_por_formato(item, 0)) ||
        tex_falhou(v[i])) continue;
    return v[i];
  }
  return NULL;
}
// Stage art concepts (owner 18/10): backdrops only, then the title logo.
static void desenhaPalcoItem(const CatItem *item, float a) {
  // Snapshots keep the resolved URL, including outgoing art after a setting change.
  const char *art = item->backdrop;
  GLuint tex = art[0] ? tex_obter_palco(art) : 0;
  if (!tex || a <= 0.004f) return;
  const float W = NV_TELA_W, H = NV_TELA_H;
  const int m = palcoFundoModo;
  gfx_tex_aspect_atual = tex_aspecto(art);
  if (m == PALCO_ARTE) {
    gfx_rect((GfxRect){0, 0, W, H}, tex, GFX_VITRINE, 0.20f, 0.5f, 0, 0, 0, 0, 0, a);
    gfx_tex_aspect_atual = 0;
    return;
  }
  // Logo box (x, y, w, h) and alignment, from the approved concept CSS.
  float lx = W * 0.054f, ly = H * 0.116f, lw = W * 0.30f, lh = H * 0.196f;
  int centro = 1, meio = 0;
  if (m == PALCO_CORTINA) {
    centro = 0;
    gfx_rect((GfxRect){W * 0.22f, 0, W * 0.78f, H * 0.62f}, tex, GFX_PALCO_ARTE, 0, 0, 0.5f, 0, 0, 0, 0, a);
  } else if (m == PALCO_AURA) {
    GLuint b = gfx_desfocado(tex, art);
    if (b) gfx_rect((GfxRect){0, 0, W, H}, b, GFX_PALCO_ARTE, 0, 1, 0.5f, 0, 0, 0, 0, a);
    lw = W * 0.36f; ly = H * 0.142f;
  } else if (m == PALCO_MONUMENTO) {
    gfx_rect((GfxRect){0, 0, W, H}, tex, GFX_PALCO_ARTE, 0, 4, 0.5f, 0, 0, 0, 0, a);
    lw = W * 0.58f; ly = H * 0.053f; lh = H * 0.338f; meio = 1;
  } else {
    // skewX(-8deg) strips, flex 1 / 1.6 / 1 with a 0.6% gap, 4% bleed per side.
    const char *lado[2];
    lado[0] = palcoArteOutra(item, art, NULL);
    lado[1] = palcoArteOutra(item, art, lado[0]);
    float h = H * 0.533f, s = h * 0.1405f, gap = W * 0.006f;
    float u = (W * 1.08f - gap * 2.0f) / 3.6f, x = -W * 0.04f;
    for (int i = 0; i < 3; i++) {
      float w = i == 1 ? u * 1.6f : u;
      const char *url = i == 1 ? art : lado[i / 2];
      GLuint t = url ? tex_obter_palco(url) : 0;
      if (!t) { url = art; t = tex; }
      gfx_tex_aspect_atual = tex_aspecto(url);
      gfx_rect((GfxRect){x - s * 0.5f, 0, w + s, h}, t, GFX_PALCO_ARTE, s / (w + s),
               i == 1 ? 2 : 3, url == art && i != 1 ? (i ? 0.85f : 0.15f) : 0.5f,
               0, 0, 0, 0, a);
      x += w + gap;
    }
    lw = W * 0.26f; ly = H * 0.284f; lh = H * 0.142f;
  }
  gfx_tex_aspect_atual = 0;
  if (centro) lx = (W - lw) * 0.5f;
  const char *uL = logotitulo_url(item, lw);
  GLuint tl = uL ? tex_obter_logo_larg_qualquer(uL, lw) : 0;
  float asp = tl ? tex_aspecto(uL) : 0.0f;
  if (tl && asp > 0.01f) {
    float wL = lw, hL = wL / asp;
    if (hL > lh) { hL = lh; wL = hL * asp; }
    gfx_rect((GfxRect){ centro ? lx + (lw - wL) * 0.5f : lx, meio ? ly + (lh - hL) * 0.5f : ly + lh - hL, wL, hL },
             tl, tex_marca_escura(uL) ? GFX_MARCA : GFX_TEXTO, 0, 0, 0, 0, 1, 1, 1, a);
  } else if (item->titulo[0]) {
    TxtLinha t = txt_linha_corta(TXT_ILHA_TITULO, item->titulo, 255, 255, 255, 255, lw);
    txt_desenhar_alpha(t, centro ? lx + (lw - t.w) * 0.5f : lx, ly + lh - t.h, a);
  }
  if (m == PALCO_CORTINA && item->sinopse[0]) {
    char frase[sizeof item->sinopse];
    snprintf(frase, sizeof frase, "%s", item->sinopse);
    char *fim = strstr(frase, ". ");
    if (fim) fim[1] = 0;
    txt_bloco_corta(heroSinEstilo(), frase, 255, 255, 255, lx, H * 0.33f, lw,
                    heroSinEntrelinha(), a * 0.8f, 2);
  }
}
static void desenhaPalcoArte(void) {
  const CatItem *item = cat_item_exato(palcoFundoItem);
  const char *art = palcoArte(item);
  GLuint tex = art ? tex_obter_palco(art) : 0;
  int mudou = palcoMostra != palcoFundoItem ||
    strcmp(palcoItens[0].backdrop, art ? art : "") ||
    (item && (strcmp(palcoItens[0].backdropTmdb, item->backdropTmdb) ||
              strcmp(palcoItens[0].backdropTrakt, item->backdropTrakt) ||
              strcmp(palcoItens[0].backdropCatalogo, item->backdropCatalogo) ||
              strcmp(palcoItens[0].logo, item->logo)));
  if (mudou && palcoItemA >= 1.0f && (tex || !art)) {
    palcoAnterior = palcoMostra;
    palcoItens[1] = palcoItens[0];
    palcoMostra = palcoFundoItem;
    if (item) palcoItens[0] = *item;
    else memset(&palcoItens[0], 0, sizeof palcoItens[0]);
    snprintf(palcoItens[0].backdrop, sizeof palcoItens[0].backdrop, "%s", art ? art : "");
    palcoItemA = palcoAnterior < 0 || ajustes_animacoes_reduzidas() ? 1.0f : 0.0f;
  }
  if (palcoItemA < 1.0f)
    desenhaPalcoItem(&palcoItens[1], palcoFundoAlpha * (1.0f - palcoItemA));
  desenhaPalcoItem(&palcoItens[0], palcoFundoAlpha * palcoItemA);
}
static void desenhaHero(Uint32 agora, float saida) {
  (void)agora;
  const int motionReduzido = ajustes_animacoes_reduzidas();
  float aArte = 1.0f;
  if (ajustes_home_layout() == HOME_LAYOUT_DINAMICA && palcoFundoModo == PALCO_ARTE) {
    const CatItem *item = cat_item_exato(palcoFundoItem);
    const char *art = palcoArte(item);
    GLuint tex = art ? tex_obter_hero(art) : 0;
    if (tex && palcoFundoAlpha > 0.004f) {
      gfx_tex_aspect_atual = tex_aspecto(art);
      int split = dinPalcoSplit() && fileiras[foco.fileira].tipo == FILEIRA_HEROI_DIVIDIDO;
      gfx_rect((GfxRect){0, 0, NV_TELA_W, NV_TELA_H}, tex,
               split ? GFX_HERO_CHEIO : GFX_VITRINE,
               split ? 0.0f : 0.20f, split ? 0.0f : 0.5f, 0, 0, 0, 0, 0, palcoFundoAlpha);
      gfx_tex_aspect_atual = 0;
    }
    return;
  }
  if (palcoFundoModo != PALCO_ATUAL) { desenhaPalcoArte(); return; }
  // MEASURED in the web app: .home-modern-hero-media stays at x=555, y=0, 1421x670. The calculation that was here (0.28*W - 56 = 481.6 of width 1438) came from an
  // estimated proportion and put the art 73px to the left of where it belongs.
  // Strip or full screen, according to `modernHeroFullScreenBackdropEnabled`. They are the two states of the SAME screen, not two layouts, and each has its own
  // gradient ramp, measured separately (see GFX_HERO and GFX_HERO_CHEIO in gfx.c).
  const int lay = layoutHome();
  // THE MODERN LAYOUT'S MAIN HIGHLIGHT IS ALWAYS FULL SCREEN (owner, 04/10): with the focus on the highlight itself, it is something other than the rest of home.
  // The setting "Fundo em tela cheia" only decides the art when the focus is on the rows.
  // The FRIENDS row too: its highlight is another screen (social background, authorship, sheet) drawn for the whole art; on the strip the art stopped in the middle
  // and the social background was left showing at the sides (owner, 05/10).
  int cheio = homeRetratoTelefone() || ajustes_hero_cheio() ||
              (lay == HOME_LAYOUT_MODERNA &&
               (focoHero || (foco.fileira >= 0 && foco.fileira < nFileiras &&
                             fileiras[foco.fileira].tipo == FILEIRA_SOCIAL)));
  // Em tela cheia o bloco sobe 70px (ver layout.h).
  GfxModo modoHero = cheio ? GFX_HERO_CHEIO : GFX_HERO;
  GfxRect r = heroArtworkRect(lay, cheio);
  // NEW LAYOUTS. Their highlight is always "of the title" (the art of the focused title) and never the collection/social one of Moderna, which are full screens
  // of another subject. Measures of the text block: Moderna reads them from the usual constants, and the two new ones from layout.h.
  float dinY = 0.0f, aVis = 1.0f;
  float logoH = ajustes_home_nuviofy() ? NV_NUV_LOGO_H : NV_LOGO_HERO_H, sinW = NV_HERO_SIN_W;
  float btnH = NV_HERO_BOTAO_COMPACTO_H, btnGap = NV_HOME_HERO_BOTAO_GAP;
  int sinLinhas = 3;
  if (lay == HOME_LAYOUT_PADRAO) {
    // FULL SCREEN ACROSS THE WIDTH (owner, 30/09): no card, no corner. The art goes edge to edge from the top of the screen and DISSOLVES at the base into the
    // background, where the rows start (the text stays in the part that is still opaque, with the veil).
    cheio = 0; modoHero = GFX_VITRINE;
    heroVeuLayout(lay, r.h);
    logoH = NV_PAD_LOGO_H; sinW = NV_PAD_SIN_W; sinLinhas = 3;
    btnH = NV_HERO_BOTAO_COMPACTO_H; btnGap = 22.0f;
  } else if (lay == HOME_LAYOUT_DINAMICA) {
    cheio = 0; modoHero = GFX_VITRINE;
    dinY = r.y;
    // THE ART IS THE WHOLE SCREEN (owner, 30/09: "like Apple TV"); the text stays in the NV_DIN_HERO_H zone, above the row peeking from below. The art fades out
    // as it rises (from NV_DIN_ARTE_FADE_A to _B of scroll): it is a whole screen, and without this its tip would be left behind the first row anchored at the top.
    { float t = anim_clamp((-dinY - NV_DIN_ARTE_FADE_A) /
                           (NV_DIN_ARTE_FADE_B - NV_DIN_ARTE_FADE_A), 0.0f, 1.0f);
      aArte *= 1.0f - t * t * (3.0f - 2.0f * t); }
    // The text leaves BEFORE the highlight finishes rising: scrolling with the whole text on screen reads as dragging, and it is no longer the subject of the screen.
    aVis = anim_clamp(1.0f + dinY / 320.0f, 0.0f, 1.0f);
    heroVeuLayout(lay, r.h);
    logoH = NV_DIN_LOGO_H; sinW = 760.0f;
    btnH = NV_HERO_BOTAO_COMPACTO_H; btnGap = 22.0f;
  }

  // Casa (2026-12-14): the compact styles. Horizon and lineup are the full-width banner cut at half the
  // screen; the carousel is a rounded card (GFX_VITRINE: cover, corners, reading veil in one pass).
  const int nuvCard = nuvCartao() && !homeRetratoTelefone();
  if (nuvCompacto() && !homeRetratoTelefone()) {
    cheio = 1; logoH = NV_NUV2_LOGO_H; sinLinhas = 3;
    modoHero = nuvCard ? GFX_VITRINE : GFX_HERO_CHEIO;
    if (nuvCard) {
      vitVeu = 0.94f; vitAncora = 0.30f; vitDissolve = 0.0f; vitVeuIni = 0.0f;
      vitRaio = ANC(NV_NUV2_CARD_RAIO) / r.h;
      sinW = NV_NUV2_SIN_W;
    }
    // Casa (2026-12-18): Opera's "Details" pill is now the same size as the Nuviofy home's buttons, as wide as its label:
    // Debrid Stream's 280x80 pill left the label stuck on the left of a half-empty pill (owner, on the TV).
  }
  sinW = homeTextoLargura(sinW);
  if(!focoHero && lay==HOME_LAYOUT_MODERNA && foco.fileira>=0 && foco.fileira<nFileiras && fileiras[foco.fileira].tipo==FILEIRA_SOCIAL) {
    float x=homeConteudoX(),a=(1-saida)*heroVisivelToque();
    const Fileira *s=&fileiras[foco.fileira];
    const CatItem *p=(fileiraItemIndice(s, foco.coluna) >= 0)
                    ?cat_item_exato(fileiraItemIndice(s, foco.coluna)):NULL;
    const char *arte=p?arte_hero_do_item(p):NULL;   // tela cheia: arte grande
    GLuint ta=arte?tex_obter_hero(arte):0;
    // The social background only where the art does NOT cover. With the title's art opaque on top (full screen), it was a whole screen painted and hidden: the C9
    // stopped on the "Entre amigos" row ran at 34 fps (29/09). (Composing background and art in a single pass, gfx_hero_camadas, was MEASURED on the C9 on 30/09
    // and came out WORSE: 30 fps against 38-45 of this path.)
    if (!ta || aArte < 0.999f || r.w < NV_TELA_W || r.h < NV_TELA_H ||
        nv_ambiente_forca > 0.001f)   // imersivo: o hero deixa o fundo vazar (uVaza)
      gfx_rect((GfxRect){0,0,NV_TELA_W,NV_TELA_H},0,GFX_SOCIAL,0,0,0,0,1,1,1,1);
    if(p) {
      if(arte)corviva_definir(arte,CORVIVA_HOME);
      // The activity continues with a discreet setting, but when Trakt brought real art it becomes the subject of the hero. The person stays only on the social sheet, where the avatar has context and does not compete with the title.
      if(ta){gfx_tex_aspect_atual=tex_aspecto(arte);
        gfx_rect(r,ta,modoHero,0,0,0,0,0,0,0,aArte);gfx_tex_aspect_atual=0;}
      else if (!arte) desenhaArteAusente(r, 0.0f, p, aArte);

      const char *nome=p->socialNome[0]&&strcmp(p->socialNome,"Amigo")?p->socialNome:NULL;
      char autoria[240];
      // THE ACTION COMES IN PORTUGUESE FROM trakt.c ("assistiu", "assistindo agora") and is assembled here as a single phrase: without i18n() in the piece,
      // txt_linha translated the whole phrase, which is not a key, and "Pedro · assistiu" came out in Portuguese on an English home (C9, 22/09). The same
      // defect that social.c had already fixed on the card.
      const char *acaoTr=p->socialAcao[0]?i18n(p->socialAcao):"";
      if(nome&&acaoTr[0])snprintf(autoria,sizeof autoria,"%s  ·  %s",nome,acaoTr);
      else if(nome)snprintf(autoria,sizeof autoria,"%s",nome);
      else snprintf(autoria,sizeof autoria,"%s",acaoTr);
      txt_desenhar_alpha(txt_linha_corta(TXT_HERO_META,autoria,210,210,221,255,homeTextoLargura(680)),x,146,a);

      const char *urlPl=p->logo[0]?artehero_url_logo_larg(p->logo,520):NULL;
      GLuint tl=urlPl?tex_obter_larg(urlPl,520):0;
      if(tl&&tex_aspecto(urlPl)>0){
        float ap=tex_aspecto(urlPl),w=520,h=w/ap;
        if(h>104){h=104;w=h*ap;}
        gfx_rect((GfxRect){x,208,w,h},tl,tex_marca_escura(urlPl)?GFX_MARCA:GFX_TEXTO,
                 0,0,0,0,1,1,1,a);
      } else if(p->titulo[0]) {
        txt_desenhar_alpha(txt_linha_corta(TXT_TITULO1,p->titulo,244,243,247,255,homeTextoLargura(680)),x,208,a);
      }
      // The same settings as the highlight (synopsis, year and duration, each in its place), WITHOUT A GAP: whatever disappears closes the space and the one below rises.
      { float yS = 326.0f; char mSoc[96];
        char ano[28], dur[64];
        mSoc[0] = 0;
        if (p->meta[0]) {
          partirMeta(p->meta, ano, sizeof ano, dur, sizeof dur);
          if (ajustes_hero_ano() && ano[0]) snprintf(mSoc, sizeof mSoc, "%s", ano);
          if (ajustes_hero_duracao() && dur[0])
            snprintf(mSoc + strlen(mSoc), sizeof mSoc - strlen(mSoc), "%s%s",
                     mSoc[0] ? "  \xe2\x80\xa2  " : "", dur);
        }
        if(p->direcao[0]) {
          txt_desenhar_alpha(txt_linha_corta(TXT_CALLOUT,p->direcao,230,231,238,255,homeTextoLargura(680)),x,yS,a);
          yS += 38.0f;
        }
        if(mSoc[0]) {
          txt_desenhar_alpha(txt_linha_corta(TXT_HERO_META,mSoc,190,194,205,255,homeTextoLargura(680)),x,yS,a);
          yS += 38.0f;
        }
        if(p->sinopse[0] && ajustes_hero_sinopse())
          sinopse_bloco(TXT_HERO_SIN,p->sinopse,229,231,237,x,yS,homeTextoLargura(700),31,a,2);
      }
    } else {
      // Without the Trakt mark: the source does not appear on home (amigosfil.h).
      txt_desenhar_alpha(txt_linha(TXT_HERO_META,"SUA COMUNIDADE",210,191,199,255),x,154,a);
      txt_desenhar_alpha(homeRetratoTelefone()
        ? txt_linha_corta(TXT_TITULO1,"Boas histórias conectam.",244,243,247,255,homeTextoLargura(900))
        : txt_linha(TXT_TITULO1,"Boas histórias conectam.",244,243,247,255),x,226,a);
      txt_bloco(TXT_HERO_SIN,"Descubra o que seus amigos estão vendo.\nUma nova recomendação pode começar aqui.",187,190,202,x,330,homeTextoLargura(740),36,a,2);
    }
    heroArteRect=r;
    return;
  }

  // COLLECTION IN FOCUS: the highlight becomes the folder's banner. Moderna and Padrao. Dinamica has no fixed highlight at the top, and shows the same banner
  // behind the row's header (dinArteColecao).
  if(!focoHero&&lay!=HOME_LAYOUT_DINAMICA&&foco.fileira>=0&&foco.fileira<nFileiras&&fileiras[foco.fileira].tipo==FILEIRA_CATALOGOS) {
    const ColFolder *folder=col_folder(fileiras[foco.fileira].folders[foco.coluna]);
    // Casa (2026-12-14): in the Nuviofy home the banner is a layer that comes in over the hero and leaves
    // it when the next title is ready (colecaoPasso); once it covers everything, only it is drawn.
    if(folder && !folder->editorial && ajustes_home_nuviofy() && lay==HOME_LAYOUT_MODERNA) {
      if(colA>=1.0f && colSel>=0) {
        colecaoCamada(r,modoHero,aArte*(1-saida),(1-saida)*heroVisivelToque());
        heroArteRect=r;
        return;
      }
    } else if(folder) {
      int details=ajustes_hero_pasta_detalhes();
      if(folder->editorial) {
        /* Art is authored for this rectangle, not cropped as a movie backdrop.
           The neutral canvas continues below it; no art behind the shelves. */
        float x=homeConteudoX(),a=(1-saida)*heroVisivelToque();
        GLuint art=tex_obter_hero(folder->hero);
        GfxRect header=heroArtworkOverlayRect(heroEditorialRect(folder->editorial,
                      folder->editorial==2 ? tex_aspecto(folder->hero) : 0.0f), r);
        if(art && header.w>0 && header.h>0)
          gfx_rect(header,art,folder->editorial==2?GFX_EDITORIAL:GFX_TEXTO,0,0,0,0,1,1,1,a);
        heroArteRect=header;
        int director=!strcasecmp(folder->group,"Directors");
        const char *section=director?"DIRETORES":!strcmp(folder->group,"Streaming")?"STREAMING":!strcmp(folder->group,"Themes")?"TEMAS":!strcmp(folder->group,"Genres")?"GÊNEROS":"COLEÇÕES";
        if(details) txt_desenhar_alpha(txt_linha(TXT_HERO_META,section,190,193,200,255),x,122,a);
        txt_bloco(TXT_TITULO1,folder->title,244,243,247,x,183,homeTextoLargura(860),72,a,2);
        if(details) {
          char caption[160];
          snprintf(caption,sizeof caption,"%s  ·  %d %s",i18n(director?"Filmografia":"Seleção de cinema e séries"),folder->nSources,i18n(folder->nSources==1?"lista":"listas"));
          txt_desenhar_alpha(txt_linha_corta(TXT_HERO_META,caption,190,193,200,255,homeTextoLargura(860)),x,358,a);
          txt_desenhar_alpha(txt_linha(TXT_HERO_META,"OK para explorar",224,225,230,255),x,406,a);
        }
        return;
      }
      colecaoArte(folder,r,modoHero,aArte,1);
      heroArteRect=r;
      colecaoTexto(folder,homeConteudoX(),(1-saida)*heroVisivelToque());
      return;
    }
  }

  // SWAPS ONLY WITH THE NEW ART ALREADY DECODED.
  //
  // The request is made here, in the drawing, because this is where one knows which file the art is (the path comes from the catalog, with the folder as
  // reserve). While the cache does not return a texture, heroAtual does not change and the screen keeps the art it already had, which is exactly what the
  // owner asked for when walking fast.
  // With a slide in progress the next swap waits for it to settle: starting another in the middle would make the title that is entering jump back to its
  // place. A held arrow does not accumulate: the last wish counts.
  // The wished item's logo joins the queue ALONG WITH the art (see heroPedirLogo).
  if (heroDesejado >= 0 && heroDesejado != heroAtual)
    heroPedirLogo(cat_item_exato(heroDesejado), lay, cheio);
  // The carousel's next item, in the last NV_HERO_PRE_MS (see heroPreItem).
  if (heroPreItem >= 0 && heroPreItem != heroAtual && heroDesejado < 0) {
    const char *arteP = arte_por_identidade(heroPreItem, 2);
    if (arteP) (void)tex_obter_hero(arteP);
    heroPedirLogo(cat_item_exato(heroPreItem), lay, cheio);
    if (heroPreLogado != heroPreItem) {
      heroPreLogado = heroPreItem;
      printf("[hero] pre-busca do proximo hash=%08lx (%d ms antes da troca)\n",
             tex_hash_public(arteP), NV_HERO_PRE_MS);
      fflush(stdout);
    }
  }
  // Casa (2026-12-14): the carousel takes the next title while it is still settling (it keeps its speed);
  // a fade instead waits for it to be still.
  if (heroDesejado >= 0 && heroDesejado != heroAtual && heroSai <= (nuvCard ? 0.0f : 1.0f) &&
      (heroDesliza >= 1.0f || (nuvCard && heroVertDir == 0 && fabsf(nuvOff) < (heroDirDesejado ? 0.50f : 0.02f)))) {
    const char *arteD = arte_por_identidade(heroDesejado, 2);
    // An absence of art is also a ready state: the placeholder belongs to the item and can come in without erasing the previous hero first.
    int artePronta = !arteD || tex_obter_hero(arteD);
    // Casa (2026-12-14): on the card the small picture is enough to start, the big one replaces it in place.
    if (!artePronta && nuvCard && tex_obter_larg(arteD, NV_NUV2_PEQ_W)) artePronta = 1;
    // Did the pre-fetch pay off? One line per swap that was pre-fetched.
    if (heroPreLogado == heroDesejado && (artePronta ||
        SDL_GetTicks() - heroDesejadoEm >= NV_HERO_ESPERA_MS)) {
      const CatItem *cD = cat_item_exato(heroDesejado);
      const char *uL = cD ? artehero_logo_sessao(cD) : NULL;
      printf("[hero] pre-busca %s hash=%08lx logo=%s\n",
             artePronta ? "acertou" : "nao chegou a tempo", tex_hash_public(arteD),
             !uL ? "sem" : tex_obter_logo_larg_qualquer(uL, heroLogoMaxW(lay, cheio)) ? "pronto" : "a caminho");
      fflush(stdout);
      heroPreLogado = -1;
    }
    // ...OR THE WAIT OVERRAN. See NV_HERO_ESPERA_MS in layout.h: passing the deadline swaps even without a texture, and the hero shows the marker of the new title
    // instead of the previous art. The request above has already queued the decode, so the art comes in on its own as soon as it arrives.
    if (!artePronta && SDL_GetTicks() - heroDesejadoEm >= NV_HERO_ESPERA_MS) {
      artePronta = 1;
      heroEstourou = 1;
    }
    if (artePronta) {
      // THE REAL WAIT, measured and not assumed. It is the interval between the focus stopping (heroDesejadoEm) and the hero matching. That is exactly what the
      // reporter of #21 describes as "don't match for a moment". Without this number, pre-fetching the neighbours would be guesswork, and a pre-fetch costs a 1920
      // texture (~8 MB) that may evict the posters on screen.
      unsigned esperou = (unsigned)(SDL_GetTicks() - heroDesejadoEm);
      // AN ABSURD SAMPLE DOES NOT ENTER THE COUNT, and the first one is almost always one. `heroDesejadoEm` is marked when the hero BECOMES wanted, and at startup that
      // happens before anyone is pressing a key. Measured on the LG it came out "espera 122713 ms" in sample 1: two minutes of the app sitting idle. The average went
      // from 125 real ms to 40989. A number like that is not an art wait, and it drowns out exactly the data the measurement exists to produce. The discard ceiling is
      // generous on purpose: a real wait of 10 s would already be a glaring defect, and it still gets counted.
      if (esperou > 10000u) {
        printf("[hero] amostra de %u ms descartada (app parado, nao espera)\n",
               esperou);
        fflush(stdout);
      } else {
        heroEsperaN++;
        heroEsperaSoma += esperou;
        if (esperou > heroEsperaPior) heroEsperaPior = esperou;
        if (heroEstourou) heroEsperaEstouros++;
        printf("[hero] espera %u ms%s hash=%08lx | n=%d media=%u pior=%u estouros=%d\n",
               esperou, heroEstourou ? " (ESTOUROU, sem arte)" : "",
               tex_hash_public(arteD),
               heroEsperaN, (unsigned)(heroEsperaSoma / (unsigned)heroEsperaN),
               heroEsperaPior, heroEsperaEstouros);
      }
      fflush(stdout);
      // THE NUMBER ABOVE DOES NOT MEASURE THE DELAY, IT MEASURES OUR DEADLINE. The wait is cut at NV_HERO_ESPERA_MS (400), so it NEVER goes much past 400. The reporter of #21
      // sent "media=412 pior=426 estouros=5" with n=6, which read from outside looks like "410 ms of delay", and actually means "overran every time, and I don't know by how
      // much". With that number there is no way to know whether the art arrives at 450 ms or at 4 s, and the two call for different fixes.
      // So the item that overran keeps being timed AFTER the swap, until its texture really exists (see heroTardeItem below).
      if (heroEstourou) { heroTardeItem = heroDesejado; heroTardeEm = heroDesejadoEm; }
      // SLIDES only with the new art ALREADY ready (or with no art at all, the marker). Once the deadline has overrun, the side that enters would be an empty screen passing
      // across, and then the usual fade applies. Minimal effects (weak GPU) also fade: the slide paints two screen textures per frame during the swap. Reduced animations:
      // hard cut, as before.
      int desliza = heroDirDesejado != 0 && (!heroEstourou || nuvCard) && !motionReduzido &&
                    (ajustes_hero_deslizar() || nuvCard) && !gfx_efeitos_minimos();
      // Casa (2026-12-15): a row change on the card slides vertically (heroVertDir), timed and not on the spring.
      const int vert = desliza && nuvCard && heroDirVDesejado != 0;
      heroEstourou = 0;
      if (nuvCompacto()) {
        if (!nuvContiguo(nuvDesFil, nuvDesCol)) {
          nuvSaltoA = 1.0f; nuvVizA = 0.0f;
          heroAntesAnt = heroDesliza < 1.0f ? heroAnterior : -1;
        } else if (nuvSaltoA > 0.0f) heroAntesAnt = heroDesliza < 1.0f ? heroAnterior : -1;
        nuvAntesD = (float)(heroDeslizaDir + heroDirDesejado);
        nuvCtxFil = nuvDesFil; nuvCtxCol = nuvDesCol;
        if (vert) { nuvSaltoA = 1.0f; nuvVizA = 0.0f; heroAntesAnt = -1; nuvAntesD = 0.0f; }
      }
      heroAnterior = heroAtual;
      heroAtual = heroDesejado;
      heroDesejado = -1;
      heroVertDir = 0;
      if (vert) {
        heroSai = 0.0f;
        heroEntra = 1.0f;
        heroDesliza = 0.0f;
        heroDeslizaDir = 0;
        heroVertDir = heroDirVDesejado;
        nuvOff = nuvVel = 0.0f;
      } else if (desliza) {
        heroSai = 0.0f;
        heroEntra = 1.0f;
        heroDesliza = 0.0f;
        heroDeslizaDir = heroDirDesejado;
        if (nuvCard) {
          nuvOff += (float)heroDirDesejado;
          nuvW = SDL_GetTicks() - heroUltTecla < 1500u ? NV_NUV2_MOLA_TECLA : NV_NUV2_MOLA_AUTO;
        }
      } else {
        heroDesliza = 1.0f;
        nuvOff = nuvVel = 0.0f;
        heroSai = (motionReduzido || !arteD) ? 0.0f : 1.0f;
        heroEntra = (motionReduzido || !arteD) ? 1.0f : 0.0f;
      }
      heroDirDesejado = heroDirVDesejado = 0;
      heroTrocaEm = SDL_GetTicks() + heroIntervaloMs();
    }
  }

  const float aArteCol = aArte;
  aArte *= 1.0f - 0.45f * anim_suave(nuvEscuro);   // Casa (2026-12-14): "Continue watching" has the light
  if (colA > 0.0f && !nuvCard) aArte *= 1.0f - anim_suave(colA);
  int indiceAtual = heroAtual, indiceAnterior = heroAnterior;
#ifdef NV_TOUCH_UI
  if (toqueHero.estado) {
    indiceAnterior = toqueHero.origem;
    indiceAtual = toqueHero.alvo >= 0 ? toqueHero.alvo : toqueHero.origem;
  }
#endif
  const CatItem *ci = cat_item_exato(indiceAtual);
  const char *arteA = arte_por_identidade(indiceAtual, 2);
  // LIVE COLOUR: the highlight's title is the one that sets the home colour. heroAtual only changes when the new art has decoded (above), so the colour arrives along
  // with the art, and corviva still waits 150 ms idle before changing.
  if (arteA && colQuer < 0) corviva_definir(arteA, CORVIVA_HOME);
  const CatItem *cAnt = cat_item_exato(indiceAnterior);
  const char *arteB = arte_por_identidade(indiceAnterior, 2);
  // 1920 ceiling: the hero fills the screen, and at 960 it was stretched to double. The PREVIOUS one is only requested WHILE the blend happens. It was being requested in
  // EVERY frame, even with the swap already finished, when it is not drawn: if the cache had already evicted it, the request brought it back. A 1920 texture (~8 MB)
  // was decoded again in order NOT to be drawn, pushing the visible posters out of the budget.
  // On a slide the previous one is also drawn (it leaves through the side), and only for as long as that lasts. At rest, nothing extra.
  int deslizando = heroDesliza < 1.0f;
  // Casa (2026-12-14): compact styles: slow start and slow end. The exit curve starts at full speed and
  // the first frames of a 1500 px move read as a jerk.
  float pDesl = !deslizando ? 1.0f : nuvCompacto() ? anim_suave(heroDesliza) : anim_saida(heroDesliza);
  // As a fraction of the art's width. The two edges move TOGETHER: what leaves ends where what enters begins, with no gap and no overlap.
  float dAnt = deslizando ? -(float)heroDeslizaDir * pDesl : 0.0f;
  float dAtu = deslizando ? (float)heroDeslizaDir * (1.0f - pDesl) : 0.0f;
  if (deslizando && nuvCard) { dAtu = nuvOff; dAnt = nuvOff - (float)heroDeslizaDir; }
  // Casa (2026-12-14): a collection comes in as the next card, so the title's card leaves to the other side.
  const float dCol = nuvCard && colSel >= 0 && colA > 0.0f && !colVert ? -(float)colDir * anim_suave(colA) : 0.0f;
  // Casa (2026-12-15): the vertical collection (colVert): it slides over the title card, which stays in place
  // a little behind, sinking 28% the other way and darkening, like a card dealt on a pile.
  // Casa (2026-12-15, later): same card motion as the row change below (heroCurvaCarta, scale, shadow).
  const int colV = nuvCard && colSel >= 0 && colA > 0.0f && colVert != 0;
  const float eColV = colV ? heroCurvaCarta(colA) : 0.0f;
  int temAnterior = deslizando;
  // Casa (2026-12-15): the vertical row change (heroVertDir). Each card, with its text, moves a full card height
  // plus the gap, clipped to the card's place: going down the old one leaves upwards and the new one comes from
  // below, both at the same speed, so they never overlap and nothing fades.
  // Casa (2026-12-15, later): the owner wanted it nicer. Now the new card is dealt over the old one, slowing
  // down as it lands, while the old one sinks 28% the other way and darkens; the old one and its text are
  // only drawn in the strip the new card has not covered yet.
  // Casa (2026-12-15, third pass): still "too sharp" for the owner, it has to feel like a card. Both cards now
  // stay cards while they move: the new one travels a full step on the soft curve (heroCurvaCarta, 600 ms)
  // with a soft shadow under it; the old one is drawn whole beneath it and recedes, scaling to
  // NV_NUV2_VERT_ESCALA and darkening. Its far edge stays pinned to the card's place (scale around its centre
  // plus a shift of the same half inset), so its rounded corners never meet the clip: the parallax is that small
  // drift against the full step of the new card. At rest scale 1, no offset, no shadow: the card is as before.
  // The old text cannot be scaled (desenhaCopiaHero uses gfx_transformar inside, which does not nest), so it
  // follows the point of its card where it sits (yAntTxt, xAntTxt) and fades with the veil.
  const int vertOn = deslizando && nuvCard && heroVertDir != 0 && dCol == 0.0f && !colV;
  const float passoV = r.h + ANC(NV_NUV2_CARD_GAP);
  const int dirV = vertOn ? heroVertDir : colV ? colVert : 0;
  const float pV = vertOn ? heroCurvaCarta(heroDesliza) : eColV;
  const float sAntV = 1.0f - (1.0f - NV_NUV2_VERT_ESCALA) * pV;
  const float yAntV = -(float)dirV * r.h * (1.0f - sAntV) * 0.5f;
  const float yAtuV = vertOn ? (float)heroVertDir * passoV * (1.0f - pV) : 0.0f;
  const float yColV = colV ? (float)colVert * passoV * (1.0f - eColV) : 0.0f;
  const float veuV = NV_NUV2_VERT_VEU * pV;
  // The text block sits around 3/4 of the card's height, NV_NUV2_CARD_PAD from its left edge.
  const float yAntTxt = yAntV + r.h * 0.25f * (sAntV - 1.0f);
  const float xAntTxt = (ANC(NV_NUV2_CARD_PAD) - r.w * 0.5f) * (sAntV - 1.0f);
  // The shadow comes in during the first frames (the card is still outside) and is gone when it lands.
  const float aSombraV = (vertOn || colV) ? NV_NUV2_VERT_SOMBRA_A * (1.0f - pV) * anim_clamp(pV / 0.12f, 0.0f, 1.0f) : 0.0f;
  if (vertOn) heroFaixa(r, heroVertDir, yAtuV);
  else if (colV) heroFaixa(r, colVert, yColV);
  if (colV) { dAtu = dAnt = 0.0f; temAnterior = 0; deslizando = 0; }
  // Casa (2026-12-15): item 50. While the collection covers the title card, a title swap underneath (the hero
  // following the row below) used to slide too: its offset added to dCol brought the hidden card, and its text,
  // back to the centre over the collection, so the next title and then the previous one flashed through it.
  // The collection only leaves once that swap is over (colecaoPasso, `sai`), so here the hidden card just
  // stays where the collection pushed it. The title's own slide fades out with the same weight as dCol, so a
  // collection that comes in while the hero is still sliding does not jump.
  const float colW = dCol != 0.0f ? anim_suave(colA) : 0.0f;
  if (dCol != 0.0f) {
    deslizando = 1;
    dAtu = dAtu * (1.0f - colW) + dCol; dAnt = dAnt * (1.0f - colW) + dCol;
    if (colW > 0.98f) { dAtu = dAnt = dCol; temAnterior = 0; }
    // While the collection leaves, the outgoing title is a stale one (seen on the TV: the title before the
    // collection flashed by on a quick move); only the incoming title comes out from under it.
    if (colQuer < 0) temAnterior = 0;
  }
#ifdef NV_TOUCH_UI
  if (toqueHero.estado) {
    deslizando = temAnterior = 1;
    toqueHeroDeslocamentos(r.w, &dAnt, &dAtu);
  }
#endif
  GLuint tAnt = ((heroSai > 0.0f || deslizando) && arteB) ? tex_obter_hero(arteB) : 0;
  // Request the new one NOW, during the fade: it is this request that queues the decode, and that is why the void lasts the loading time and no longer.
  GLuint tAtu = arteA ? tex_obter_hero(arteA) : 0;
  if (arteA && !tAtu && !tex_falhou(arteA)) heroEsperaQuadro = 1;   // Casa (2026-12-18): home_aquecer
  // THE LATE ART ARRIVED. Only now can one say how long it took.
  if (heroTardeItem >= 0) {
    if (heroTardeItem != heroAtual) {
      // The focus moved again before the art arrived. Timing up to here would measure the patience of whoever has the controller, not the decode.
      heroTardeItem = -1;
    } else if (tAtu) {
      printf("[hero] arte atrasada chegou em %u ms (prazo e %d) hash=%08lx\n",
             (unsigned)(SDL_GetTicks() - heroTardeEm), NV_HERO_ESPERA_MS,
             tex_hash_public(arteA));
      fflush(stdout);
      heroTardeItem = -1;
    }
  }
  // TRAILER PLAYING BEHIND THE CANVAS in place of the art: a hole in the hero's rectangle, and the art fades out over it (heroTrailerFade); the hero's ramps return on top
  // of the video (#290, see the end of the block). Only on the title hero (collection and social do not reach here with a trailer: see home_trailer_passo).
  float aTrailer = (heroTrailerFade > 0.005f && heroTrailerItem == heroAtual &&
                    !heroTrailerNoCartao) ? heroTrailerFade : 0.0f;
  GfxRect furo = nuvCard ? r : heroTrailerJanela(r);   // Casa (2026-12-14): the card opens only itself
  if (furo.y + furo.h > NV_TELA_H) furo.h = NV_TELA_H - furo.y;
  if (furo.y < 0.0f) { furo.h += furo.y; furo.y = 0.0f; }
  // Full video: the hole comes before, and the art does not leave. In the middle of the fade the art leaves whole, and the partial hole comes after it (gfx_furo_alfa).
  // Casa (2026-12-14): not on the carousel card, where the art stays on the left of the video.
  if (aTrailer >= 0.995f && !nuvCard) {
    gfx_furo(furo);
    aArte *= (1.0f - aTrailer);
  }
  const float raioV = ANC(NV_NUV2_CARD_RAIO) / r.h;
  if (colV || vertOn) {
    // Casa (2026-12-15): the title under a vertical collection: only its strip in sight, sunk and shaded.
    // Casa (2026-12-15, third pass): the card underneath (the old title, or the title under a collection) is drawn
    // whole, scaled around its centre and shaded; the one dealt on top (vertOn) follows with its shadow. Both are
    // clipped to the card's place, set before the transforms because gfx_recorte applies them too. Two drawings of
    // the art at most, the same textures as at rest.
    const int idxFundo = colV ? indiceAtual : indiceAnterior;
    gfx_recorte(r.x, r.y, r.w, r.h);
    if (colV || indiceAnterior != indiceAtual) {
      gfx_transformar(r.x + r.w * 0.5f, r.y + r.h * 0.5f, sAntV, 0.0f, yAntV);
      desenhaCartaNuv(r, idxFundo, 0.0f, aArte, 1);
      gfx_cor(r, raioV, 0.0f, 0.0f, 0.0f, veuV * aArte);
      gfx_sem_transformar();
    }
    if (vertOn) {
      gfx_deslocar_tela_y(yAtuV);
      heroSombraCarta(r, aSombraV * aArte, aArte);
      desenhaCartaNuv(r, indiceAtual, 0.0f, aArte, 1);
      gfx_deslocar_tela_y(0.0f);
    }
    gfx_sem_recorte();
  } else if (deslizando && nuvCard) {
    // Casa (2026-12-14): the cards themselves travel, all together, like a real carousel.
    if (heroAntesAnt >= 0 && nuvSaltoA > 0.0f && nuvAntesD != 0.0f && colW < 0.5f)   // Casa (2026-12-15): not under a collection
      desenhaCartaNuv(r, heroAntesAnt, dAtu - nuvAntesD, aArte * nuvBordaA(dAtu - nuvAntesD), 0);
    const float bordaCol = dCol == 0.0f ? 1.0f
                         : 1.0f - anim_suave(anim_clamp((fabsf(dAtu) - 0.45f) / 0.5f, 0.0f, 1.0f));
    if (temAnterior) desenhaCartaNuv(r, indiceAnterior, dAnt, aArte * nuvBordaA(dAnt) * bordaCol, 1);
    if (!temAnterior || indiceAtual != indiceAnterior)
      desenhaCartaNuv(r, indiceAtual, dAtu, aArte * nuvBordaA(dAtu) * bordaCol, 1);
  } else if (nuvCard) {
    // In place: the old card stays whole under the new one that comes in, so the page never shows through.
    if (heroSai > 0.004f && indiceAnterior != indiceAtual) desenhaCartaNuv(r, indiceAnterior, 0.0f, aArte, 1);
    desenhaCartaNuv(r, indiceAtual, 0.0f, aArte * (heroSai > 0.004f ? anim_suave(heroEntra) : 1.0f), 1);
  } else if (deslizando) {
    // What leaves the art's rectangle does not paint: the shader cuts the screen art, and the cut here cuts the poster and the marker, which move the whole rect.
    float y0 = r.y < 0.0f ? 0.0f : r.y;
    float y1 = r.y + r.h > NV_TELA_H ? NV_TELA_H : r.y + r.h;
    GfxRect rAnt = r, rAtu = r;
    rAnt.x += dAnt * r.w;
    rAtu.x += dAtu * r.w;
    // PER-SIDE CLIPPING. The art that leaves only exists in [r.x + dAnt*w, r.x + w + dAnt*w], and the one that enters in [r.x + dAtu*w, ...]. Outside that, the shader already
    // returned alpha 0 (`dentro`), but each fragment was still run and blended: two full screens per frame during the slide, on a GPU stuck on fill. With the scissor on each
    // side, the sum of the two is ONE screen, and the pixel is the same (what the scissor cuts was transparent).
    { float ax0 = r.x + (dAnt < 0.0f ? 0.0f : dAnt) * r.w;
      float ax1 = r.x + (1.0f + (dAnt > 0.0f ? 0.0f : dAnt)) * r.w;
      float bx0 = r.x + (dAtu < 0.0f ? 0.0f : dAtu) * r.w;
      float bx1 = r.x + (1.0f + (dAtu > 0.0f ? 0.0f : dAtu)) * r.w;
      if (ax1 > ax0) {
        gfx_recorte(ax0, y0, ax1 - ax0, y1 - y0);
        if (tAnt) (void)desenhaArteHero(r, modoHero, cAnt, arteB, aArte, dAnt);
        else if (!arteB
#ifdef NV_TOUCH_UI
                 || toqueHero.estado
#endif
                 ) desenhaPlaceholderHero(rAnt, cAnt, aArte, arteB != NULL && arteB[0] != 0);
      }
      if (bx1 > bx0
#ifdef NV_TOUCH_UI
          && !(toqueHero.estado && toqueHero.alvo < 0)
#endif
          ) {
        gfx_recorte(bx0, y0, bx1 - bx0, y1 - y0);
        if (tAtu) (void)desenhaArteHero(r, modoHero, ci, arteA, aArte, dAtu);
        else desenhaPlaceholderHero(rAtu, ci, aArte, arteA != NULL && arteA[0] != 0);
      } }
    gfx_sem_recorte();
  } else {
  // ONE-PASS CROSSFADE: the art that leaves and the one that enters are composed in the fragment over the light (gfx_hero_camadas). There were three full screens per frame,
  // two blended, and the C9 fell to 42 ms on every highlight change. It falls back to the usual path when one of the arts is a poster or the mode is not the highlight's.
  int camadas = 0;
  if (tAnt && tAtu && heroSai > 0.004f && heroEntra > 0.0f && aArte > 0.004f) {
    float aspA = 0.0f, aspB = 0.0f;
    if (heroArtePlana(ci, arteA, &aspA) && heroArtePlana(cAnt, arteB, &aspB))
      camadas = gfx_hero_camadas(r, modoHero, tAtu, aspA, anim_suave(heroEntra) * aArte,
                                 tAnt, aspB, anim_suave(heroSai) * aArte);
  }
  if (camadas) {
  } else if (tAnt) {
    // Fade with acceleration and deceleration: the measured one stays at about 25% of the path almost still at the start, so a straight ramp reads as a cut on exit.
    (void)desenhaArteHero(r, modoHero, cAnt, arteB,
                          anim_suave(heroSai) * aArte, 0.0f);
  }
  // Casa (2026-12-12): an outgoing title whose art left the cache draws nothing. It used to show
  // "Arte indisponível" over the new art every time a trailer ended.
  if (camadas) {
  } else if (tAtu && heroEntra > 0.0f) {
    (void)desenhaArteHero(r, modoHero, ci, arteA,
                          anim_suave(heroEntra) * aArte, 0.0f);
  } else if (!tAtu && aTrailer <= 0.0f) {
    // WAITING when there is an art path and it has not decoded yet; absent when the title has no art at all to request.
    desenhaPlaceholderHero(r, ci,
                           aArte * (heroEntra > 0.0f ? 1.0f : heroEntra),
                           arteA != NULL && arteA[0] != 0);
  }
  }
  // RAMPS OVER THE TRAILER (#290, owner 06/10: "vamos colocar o gradiente mesmo, vamos fazer ficar bonito", "let's just put the gradient, let's make it look nice"). Without them
  // the video was a hard-edged rectangle beside the text panel. Here only the hero's OWN RAMPS (uPar.x > 0.5: on the left, 45% of the width, and the foot, 18% of the height),
  // the same ones that dissolve the still art. The trailer and the art end up with the same framing, and the middle of the video stays clean (the veil of 20/09 that the
  // owner removed darkened the trailer; this one does not touch the middle). One quad, no texture.
  // Alpha = heroTrailerFade: it comes in while the art leaves, so the sum of the two ramps stays constant in the crossfade. Drawn AFTER the hole, with alpha: on the
  // .tpk/LG/Android the video plane appears with 1 - alpha under the ramp.
  if (nuvCard && aTrailer > 0.0f) {
    // Casa (2026-12-14): the whole card becomes the video, through a ROUNDED hole. First half of the fade:
    // the card darkens; second half: the hole opens and the dark cover leaves. The ramp on the left keeps
    // the text readable: it has the page's colour, so nothing shows outside the rounded corners.
    float raio = ANC(NV_NUV2_CARD_RAIO) / furo.h;
    float cobre = aTrailer < 0.5f ? aTrailer * 2.0f : (1.0f - aTrailer) * 2.0f;
    if (aTrailer >= 0.5f) gfx_furo_raio(furo, raio);
    if (cobre > 0.004f) gfx_cor(furo, raio, 0.0f, 0.0f, 0.0f, cobre);
    // Casa (2026-12-18): Italian trailers carry the AGCOM pictograms (10+, Violence...) burned into the frame's
    // lower left, right under the synopsis; through the 0.86 veil they showed behind the text. The text column
    // now sits on a near-opaque band of the page colour (left 30% of the card), and the old ramp starts from
    // there at the same alpha and fades by 62%: no hard edge, and the video keeps the right side whole. The
    // card's own age badge stays in the metadata line; it is drawn after this.
    const float velaA = 0.97f * aTrailer, velaW = r.w * 0.30f;
    gfx_cor((GfxRect){ r.x, r.y, velaW, r.h }, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, velaA);
    gfx_rect((GfxRect){ r.x + velaW, r.y, r.w * 0.32f, r.h }, 0, GFX_VEU_CSS, 0.0f, 2.0f, 1.0f, 0.0f,
             NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, velaA);
  } else {
  if (aTrailer > 0.0f && aTrailer < 0.995f) gfx_furo_alfa(furo, aTrailer);
  if (aTrailer > 0.0f && (modoHero == GFX_HERO || modoHero == GFX_HERO_CHEIO))
    gfx_rect(heroTrailerJanela(r), 0, modoHero, 0, 1.0f, 0, 0.0f, 0, 0, 0, aTrailer);
  if (aTrailer > 0.0f) trailer_base_desenhar(heroTrailerJanela(r), aTrailer);
  }
  if (nuvCard) desenhaVizinhasNuv(r, dAtu, temAnterior ? heroDeslizaDir : 0, aArte * (1.0f - saida) * aVis * (1.0f - eColV));
  // Casa (2026-12-18): Opera, as Debrid Stream: a thin white rim lights the card while it has the focus. It rides
  // nuvAltaVal (the 150 ms ease-out of the card height), so rim and height change together.
  if (nuvCard && ajustes_home_opera() && nuvAltaVal * operaAro.val > 0.004f)
    gfx_anel(r, raioV, ANC(NV_OPERA_ARO), 1.0f, 1.0f, 1.0f, 0.90f * nuvAltaVal * operaAro.val * aArte * aVis);
  gfx_tex_aspect_atual = 0.0f;
  heroArteRect = r;
  // Casa (07/12/2026): rows risen over the backdrop: dim it a little so their titles stay readable.
  float nuvK = nuvSubida > 0.5f ? anim_clamp(nuvSubida / ANC(NV_NUV_SHELF_SOBE), 0.0f, 1.0f) : 0.0f;
  if (nuvK > 0.0f) gfx_cor((GfxRect){ 0.0f, 0.0f, NV_TELA_W, NV_TELA_H }, 0.0f, 0.03f, 0.03f, 0.04f, 0.30f * nuvK);
#ifdef NV_TOUCH_UI
  heroTrailerAtualizaRect(r, saida);
#endif

  // Casa (2026-12-14): the collection's layer: its art over the title's, its text once the other is gone.
  float aTitulo = 1.0f;
  if (colA > 0.004f && colSel >= 0) {
    // Casa (2026-12-15, third pass): the collection card is dealt like a row change, with the same soft shadow.
    if (colV) {
      gfx_recorte(r.x, r.y, r.w, r.h); gfx_deslocar_tela_y(yColV);
      heroSombraCarta(r, aSombraV * aArteCol * (1.0f - saida), aArteCol * (1.0f - saida));
    }
    colecaoCamada(r, modoHero, aArteCol * (1.0f - saida), (1.0f - saida) * heroVisivelToque());
    if (colV) { gfx_deslocar_tela_y(0.0f); gfx_sem_recorte(); aTitulo = 1.0f - veuV; }
    else if (dCol == 0.0f) aTitulo = anim_suave(anim_clamp(1.0f - 2.0f * colA, 0.0f, 1.0f));
  }
  float aTexto = (1.0f - saida) * aVis * heroVisivelToque() * aTitulo * (1.0f - 0.40f * anim_suave(nuvEscuro));
  // Divided hero in focus: the row's panel already shows logo/meta/synopsis; only the background remains, so the sheet appears once.
  if (!focoHero && foco.fileira >= 0 && foco.fileira < nFileiras &&
      fileiras[foco.fileira].tipo == FILEIRA_HEROI_DIVIDIDO) aTexto = 0.0f;
  // CINEMA MODE: the block goes down NV_CINEMA_DESCE while it fades (the details' one), and only the logo stays. `aCopy` is the opacity of what DISAPPEARS; the logo follows `aTexto`.
  float cin = trailercinema_t(&heroCinema);
  if (aTexto <= 0.004f) return;
  // Casa (2026-12-18): the carousel copy (text and buttons, not the bars under the card) fades out and in across
  // the switch between its tall and short layout. Applied after the early return, which also guards the bars.
  const float fadeAlta = nuvCopiaFade();
  aTexto *= fadeAlta;
  float aCopy = aTexto * (1.0f - cin);
  float descidaCopy = saida * NV_TELA_H * 0.06f + cin * NV_CINEMA_DESCE;

  // Logo, actions, then the real information and compact synopsis. Keep
  // each layout's bottom boundary; use the measured copy for the action Y.
  float empurra = scrollY < 0.0f ? -scrollY : 0.0f;
  float empurraMax = lay == HOME_LAYOUT_MODERNA ? empurraHero() : ANC(NV_HOME_HERO_EMPURRA);
  // Casa (07/12/2026): in Nuviofy the rows never move, so the button is always there and
  // only lights up with the focus on the hero (mockup D).
  float aBotao = ajustes_home_nuviofy() ? 1.0f : anim_clamp(empurra / empurraMax, 0.0f, 1.0f);
  float base = heroBaseCopia(lay, r, empurra, descidaCopy);
  // Padrao and Dinamica anchor the block at the BASE OF THE HIGHLIGHT ITSELF (and the button always exists, with focus or without it): the text moves with the art, not with the
  // rows as in Moderna.
  if (lay == HOME_LAYOUT_PADRAO) {
    aBotao = 1.0f;
  } else if (lay == HOME_LAYOUT_DINAMICA) {
    aBotao = aVis;
  }
  base += bordaPag.x;   // edge return of Up on the highlight
  // Moderna: without the button the logo hugs the text (owner 03/10).
  float slotBtn = (lay == HOME_LAYOUT_MODERNA) ? aBotao : 1.0f;
  float x = nuvCard ? r.x + ANC(NV_NUV2_CARD_PAD) : homeConteudoX();
  // Casa (2026-12-14): compact styles: text and buttons travel with their own card (or art) and fade with
  // the distance, so two texts are never readable at the same time.
  float passoDesl = nuvCard ? nuvPassoCarta(r) * r.w : r.w;
  float xAnterior = x + dAnt * passoDesl;
  float xAtual = x + dAtu * passoDesl;
  float aDesl = 1.0f, aSaiTxt = 1.0f;
  float aDeslCopia = 1.0f, aDeslBtn = 1.0f;
  const int trocaParada = nuvCompacto() && !deslizando && heroSai > 0.0f;
  // Casa (2026-12-15): the owner preferred the text that looked detached from its card (it moves a third of the
  // card's way, with the title, plot and buttons fading one after the other). Its only defect was a few frames
  // standing outside the card, over the next one: now each copy is clipped to the horizontal span of its own card
  // (recorteCopia), so the parallax stays and nothing ever shows past the card's edge.
  int recorteCopia = 0;
  // Casa (2026-12-15): on the vertical change the text rides its card whole (no parallax, no fade), clipped to it.
  // Casa (2026-12-15, third pass): the text of the card underneath follows the point of its receding card.
  if (vertOn) { recorteCopia = 1; aSaiTxt = 1.0f - veuV; xAnterior += xAntTxt; }
  else if (colV) { recorteCopia = 2; xAtual += xAntTxt; }
  else if (nuvCard && deslizando) {
    xAnterior = x + dAnt * passoDesl * 0.34f;
    xAtual = x + dAtu * passoDesl * 0.34f;
    // Casa (2026-12-15): a card on the right of the middle (entering while going right, leaving while going left)
    // would pass its left edge over a text that lags at a third of its speed, so the clip cut the title and plot
    // from the left. There the text rides the card's edge plus a lead that shrinks to zero in the middle: it has
    // its own short right-to-left slide over the card and is never cut.
    if (dAtu > 0.0f) xAtual = x + dAtu * (passoDesl + ANC(140.0f));
    if (dAnt > 0.0f) xAnterior = x + dAnt * (passoDesl + ANC(140.0f));
    aDesl = anim_suave(anim_clamp((0.50f - fabsf(dAtu)) / 0.36f, 0.0f, 1.0f));
    aDeslCopia = anim_suave(anim_clamp((0.32f - fabsf(dAtu)) / 0.26f, 0.0f, 1.0f));
    aDeslBtn = anim_suave(anim_clamp((0.18f - fabsf(dAtu)) / 0.15f, 0.0f, 1.0f));
    aSaiTxt = anim_suave(anim_clamp(1.0f - fabsf(dAnt) / 0.30f, 0.0f, 1.0f));
    recorteCopia = 1;
  } else if (nuvCompacto() && deslizando) {
    aDesl = aDeslCopia = aDeslBtn = anim_suave(anim_clamp(1.0f - fabsf(dAtu) / 0.55f, 0.0f, 1.0f));
    aSaiTxt = anim_suave(anim_clamp(1.0f - fabsf(dAnt) / 0.45f, 0.0f, 1.0f));
  } else if (trocaParada) {
    aDesl = aDeslCopia = aDeslBtn = anim_suave(anim_clamp((heroEntra - 0.40f) / 0.60f, 0.0f, 1.0f));
    aSaiTxt = anim_suave(anim_clamp(1.0f - heroEntra / 0.40f, 0.0f, 1.0f));
  }
  // SLID SWAP: the block of the title leaving moves together with its art, and the one entering comes stuck behind it, at the same distance (the width of the art).
  if ((temAnterior || trocaParada) && aSaiTxt > 0.004f && cAnt && (cAnt != ci
#ifdef NV_TOUCH_UI
                           || toqueHero.estado
#endif
                           )) {
    // Casa (2026-12-15): also 2 while a collection slides in (colV), so the outgoing text stays inside its strip.
    if (recorteCopia) heroRecorteCopia(r, dAnt * passoDesl, (vertOn || colV) ? 2 : 0, yAntTxt);
    float yAnt = desenhaCopiaHero(cAnt, 0, xAnterior, base, lay, cheio, logoH, sinW,
                     sinLinhas, aTexto * aSaiTxt, aCopy * aSaiTxt, cin, btnH, btnGap, slotBtn);
    if (nuvCompacto()) {
      const float ab = aCopy * aSaiTxt * (1.0f - nuvK), dica = anim_suave(nuvDicaA);
      desenhaBotoesNuviofy(cAnt, xAnterior, yAnt, ANC(btnH), ab * (1.0f - dica));
      desenhaDicaNuv(cAnt, xAnterior, yAnt, ANC(btnH), ab * dica);
    }
    if (recorteCopia) heroRecorteCopiaFim();
  }
  if (recorteCopia) heroRecorteCopia(r, dAtu * passoDesl, vertOn ? 1 : colV ? 2 : 0, colV ? yAntTxt : yAtuV);
  float actionY = 0;
#ifdef NV_TOUCH_UI
  if (!(toqueHero.estado && toqueHero.alvo < 0))
#endif
    actionY = desenhaCopiaHero(ci,
#ifdef NV_TOUCH_UI
                    toqueHero.estado ? 0 : 1,
#else
                    1,
#endif
                    xAtual, base, lay, cheio, logoH, sinW,
                    sinLinhas, aTexto * aDesl, aCopy * aDeslCopia, cin, btnH, btnGap, slotBtn);
  // The buttons of the current card are drawn further down: the clip is reopened for them alone.
  if (recorteCopia) heroRecorteCopiaFim();
#ifdef NV_TOUCH_UI
  // During a drag/snap the copy moves but its stationary buttons cannot be
  // used. The original FINGERUP belongs to the gesture, never to a title.
  if (toqueHero.estado) return;
  // A horizontal swipe can retain the row-focus Y, where Moderna hides its
  // button. Opening the visible hero still needs that hero's current identity.
  heroPublicarFoco(ci, aTexto);
#endif

  // THE BUTTON AND ITS POSITION, which only exist while the highlight has the focus.
  //
  // The opacity comes from the SCROLL, not from a spring of its own: `scrollY` is already negative by exactly the amount the rows are pushed, so the button appears and disappears
  // EXACTLY together with the movement that brought it. Two springs for the same gesture would fall out of step, and the eye reads the mismatch as a defect.
  { int n = heroNLista();
    if (aBotao > 0.004f && n > 0) {
      // OK OPENS THE TITLE'S PAGE, and the label says so. "Reproduzir" (Play) would promise to start the film, and whoever presses it ends up on a page. The label has to describe
      // what the key DOES, not what would be nice to write.
      const char *rot = i18n("Ver título");
      // In cinema mode the button and the counter are not drawn. The itemFoco further down still holds: the key that gives the UI back must not open the wrong title.
      float aBtn = aBotao * (1.0f - cin) * heroVisivelToque() * (1.0f - nuvK) * aTitulo;
      if (aBtn > 0.004f && ajustes_home_nuviofy()) {
        const float dica = nuvCompacto() ? anim_suave(nuvDicaA) : 0.0f;
        if (recorteCopia) heroRecorteCopia(r, dAtu * passoDesl, vertOn ? 1 : colV ? 2 : 0, colV ? yAntTxt : yAtuV);
        // Casa (2026-12-15): in a vertical collection the buttons ride with the text (xAntTxt), in every style.
        desenhaBotoesNuviofy(ci, (nuvCompacto() || colV) ? xAtual : x, actionY, ANC(btnH), aBtn * aDeslBtn * fadeAlta * (1.0f - dica));
        desenhaDicaNuv(ci, xAtual, actionY, ANC(btnH), aBtn * aDeslBtn * fadeAlta * dica);
        if (recorteCopia) heroRecorteCopiaFim();
        // Casa (2026-12-14): the bars: under the card, or on the right at the buttons' height (horizon).
        if (nuvEstilo() == AJ_HERO_ESTILO_GRADE) desenhaGradeNuv(aBtn);
        else if (nuvCard) desenhaBarrasHero(r.x + r.w * 0.5f, r.y + r.h + ANC(24.0f), n, aBtn);
        else if (nuvCompacto())
          desenhaBarrasHero(NV_TELA_W - homeConteudoX() - nuvBarrasLargura(n) * 0.5f, actionY + ANC(btnH) * 0.5f, n, aBtn);
      } else if (aBtn > 0.004f) {
        // On the new layouts the button ALWAYS exists; it is only lit (in the highlight colour) with the focus on the highlight. On Moderna it only appears with the focus there.
        int btnFoco = (lay == HOME_LAYOUT_MODERNA && !ajustes_home_nuviofy()) || focoHero;
        // COMPACT PILL (owner, 06/10, Apple TV reference): with focus, white with dark text; without it, the usual translucent pill with light text. ~46 px, and the body is 24/600 instead
        // of the callout. With focus, the fill and the ink come from the ACCENT (botao_superficie, the same primary pill as the rest of the app, including "Cor da logo" and glass),
        // never a fixed white (owner, 06/10: it did not change with the accent).
        // The label uses the SAME body (TXT_DET_BOTAO, botoes.h) and the SAME ink that botao_superficie returns for this focus. Before, it was TXT_ILHA_NOME 24/600 with
        // ajustes_tinta_foco, heavier and outside the app's pill.
        TxtLinha lb = txt_linha(TXT_DET_BOTAO, rot, 245, 245, 245, 255);
        float bh = (heroCompactoTelefone() || homeRetratoTelefone()) ? btnH : ANC(btnH);
        float bw = lb.w + 38.0f * 2;   // NV_DETW2_BTN_PADX, igual ao detalhe
        float by = actionY;
        GfxRect bt = { x, by, bw, bh };
#ifdef NV_TOUCH_UI
        // The button can sit below the highlight's wide target. Its own rectangle keeps the touch correct, without covering the first row.
        alvoAcaoHero(bt, saida, cin, aBtn);
#endif

        // Radius = half the HEIGHT: the gfx_cor radius is a fraction of the rectangle's height, so 0.5 is the exact pill at any width.
        if (btnFoco) {
          int tb = botao_superficie(bt, 1.0f, aBtn);
          lb = txt_linha(TXT_DET_BOTAO, rot, tb, tb, tb, 255);
        }
        // Resting actions share the cached frost sheet, including glass off.
        else { gfx_vidro_sombra(bt, 0.5f, aBtn); gfx_vidro_folha(bt, 0.5f, aBtn); }   // Casa (2026-12-19): Liquid Glass UI drop shadow under the button (gfx_vidro_sombra).
        // THE PLAY TRIANGLE DOES NOT GO HERE. It is the universal mark of "starts now", and this button starts nothing. Drawing it would be the same lie as the label, only in shape.
        txt_desenhar_alpha(lb, x + (bw - lb.w) * 0.5f, by + (bh - lb.h) * 0.5f,
                           aBtn);

        // PAGE DOTS in place of the "1 / 10" (owner, 06/10): in the right corner, at the button's height. The control's left/right keep swapping the highlight; the arrows here are only a hint.
        if (btnFoco) {
          int p = heroPosDe(heroIntencao());
          desenhaPontosHero(homeRetratoTelefone() ? homeConteudoDireita() : NV_TELA_W - homeConteudoX(), by + bh * 0.5f,
                            n, p < 0 ? 0 : p, aBtn);
        }
      }

      // OPENING CONTINUITY: the title's page grows from the rectangle that the item occupied. With the focus on the highlight, that rectangle is the highlight's own art. Without this, OK
      // would open the LAST card that received focus: the wrong title, with the animation coming from off the screen.
      if (!telefoneui_ativo() && focoHero && ci) {
        itemFoco.indice = heroAtual;
        itemFoco.rect   = heroArteRect;
        itemFoco.arte   = arteDoItem(ci, NULL);
        itemFoco.titulo = ci->titulo;
        itemFoco.genero = ci->genero;
        itemFoco.meta   = ci->meta;
        publicarItemFoco();
      }
    } }
}

// Casa (2026-12-14): THE BACKGROUND TAKES THE COLOUR OF THE ART IN THE HERO, very dark (owner's request, as
// an option). It moves the one colour the whole page is made of, the clear and the ramps of the hero both
// read it, so the art still melts into it. Called by main.c once per frame, before the clear; away from
// the home, or with the option off, it goes back to the near black every other screen expects.
#define FUNDO_NUV_BASE 0.051f
static float fundoNuvK;
static Uint32 homePintadaEm;
void home_fundo_quadro(float dt) {
  // Casa (2026-12-16): "Preto AMOLED" makes the base pure black on every screen, with no tint.
  const float base = ajustes_amoled() ? 0.0f : FUNDO_NUV_BASE;
  float alvo[3] = { base, base, base }, e, longe = 0.0f;
  const int naHome = homePintadaEm && SDL_GetTicks() - homePintadaEm < 200u && detail_progresso() < 0.5f;
  int lig = naHome && ajustes_fundo_nuv() && base > 0.0f, k;
  CorvivaPaleta p;
  // Casa (2026-12-16): AMOLED snaps every frame. corviva_quadro (called just before) still eases its own
  // background towards #0D0D0D during a palette change; easing back from here would leave a grey shimmer.
  if (base <= 0.0f) {
    for (k = 0; k < 3; k++) nv_cor_fundo_viva[k] = 0.0f;
    fundoNuvK = 0.0f;
    return;
  }
  // Casa (2026-12-15): DISCREET (owner's item 17: on by default, and he wants it subtle). Lightness 0.17-0.19
  // instead of 0.20-0.25 (the base #0D0D0D is ~0.16) and chroma capped at 0.028 instead of 0.05: a saturated
  // red art gives about #1D0D0B instead of #30120F, a blue one #0B121E. The hue is just felt behind the rows,
  // the page never turns brighter, and white text keeps its contrast.
  if (lig && corviva_cena_paleta(&p) && p.ok) dinTinge(p.acento, 0.17f, 0.19f, 0.30f, 0.028f, alvo);
  else lig = 0;
  for (k = 0; k < 3; k++) longe = fmaxf(longe, fabsf(nv_cor_fundo_viva[k] - alvo[k]));
  if (!lig && longe < 0.0015f && fundoNuvK < 0.01f) {
    fundoNuvK = 0.0f;
    for (k = 0; k < 3; k++) nv_cor_fundo_viva[k] = base;
    return;
  }
  if (dt > 0.1f) dt = 0.1f;
  // The other screens must never be seen in the home's colour: leaving is quicker than changing.
  e = ajustes_animacoes_reduzidas() ? 1.0f : 1.0f - expf(-dt / (naHome ? 0.35f : 0.10f));
  for (k = 0; k < 3; k++) nv_cor_fundo_viva[k] += (alvo[k] - nv_cor_fundo_viva[k]) * e;
  fundoNuvK += ((float)lig - fundoNuvK) * e;
}

// GREY background, and only that. I had put the blurred art of the highlighted title here, thinking that was the "Apple TV grey", but the effect was the opposite of what was asked:
// the hero's art went up and left normally, and its blurred copy stayed in the background, giving the impression that the image had never gone up. A neutral background competes with nothing.
static void desenhaFundo(Uint32 agora) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  // Only Dinamica paints the background (the frosted glass); Moderna and Padrao keep the clear, as always.
  if (layoutHome() == HOME_LAYOUT_DINAMICA) { desenhaFundoDin(agora); return; }
  // Casa (2026-12-14): the coloured background (home_fundo_quadro) is in the clear itself, so it costs
  // nothing; this one layer, on the lower half only, lets it sink into black towards the bottom.
  if (fundoNuvK > 0.01f)
    gfx_veu_css((GfxRect){ 0, NV_TELA_H * 0.5f, NV_TELA_W, NV_TELA_H * 0.5f }, 0, 0, 1, 0.55f * fundoNuvK);
  // The screen has already been cleared with THIS SAME COLOUR by glClearColor/glClear in main.c before app_desenhar. Painting over it was a full-screen layer thrown away each frame,
  // and the dominant cost on this GPU is fill rate (gfx.c records that TWO full-screen layers dropped the Mali-G71 to ~40 fps). Do not restore it without first changing the clear colour.
  (void)tela;
}

// POINTER (#99). Sets the focus through the SAME variables that the arrows change in home_evento (row, column and the row's column memory), with the same side effects as a key
// (the highlight's clock, the unarmed exit question). The OK of the click arrives later, through the usual path.
static void ponteiroCard(int r, int c) {
  if (r < 0 || r >= nFileiras || c < 0 || c >= foco.nColunas[r]) return;
#ifdef NV_TOUCH_UI
  toqueHomeLimpar();
#endif
  focoHero = 0;
  foco.fileira = r; foco.coluna = c; foco.colunaLembrada[r] = c;
  heroUltTecla = SDL_GetTicks();
  sairPerguntadoEm = 0;
}
static void ponteiroHero(int a, int b) {
  (void)a; (void)b;
#ifdef NV_TOUCH_UI
  toqueHomeLimpar();
#endif
  focoHero = 1;
  heroUltTecla = SDL_GetTicks();
  sairPerguntadoEm = 0;
}
#ifdef NV_TOUCH_UI
static int ponteiroSocialFileira;
static void ponteiroSocial(int coluna, int cartao) {
  ponteiroCard(ponteiroSocialFileira, coluna);
  amigosfil_focar(coluna, cartao);
}
#endif
// Only the VISIBLE part of the card: above the rows' viewport (the gfx_recorte of home_desenhar) the card is cut off, and underneath lives the highlight.
static void alvoCard(float x, float y, float w, float h, int r, int c) {
  float topo = corteFileiras();
  // Every card goes through here (stack, folder, "Ver tudo"): the focused one is the anchor of the style menu, beside it.
  if (!focoHero && focus_indice(&foco, r, c)) {
    ancoraFoco = (GfxRect){ x, y, w, h };
    temAncoraFoco = 1;
  }
  if (!ponteiro_ativo()) return;
  if (y < topo) { h -= topo - y; y = topo; }
  if (homeRetratoTelefone()) {
    float dir = fminf(x + w, homeConteudoDireita());
    x = fmaxf(x, homeConteudoX()); w = dir - x;
    if (w <= 0.0f || h <= 0.0f) return;
  }
  ponteiro_alvo(x, y, w, h, ponteiroCard, NULL, r, c);
}

static void desenhaRedonda(const CatItem *ci, GLuint t, const char *caminho,
                           float px, float py, float d, float f, float dRep);

static void desenhaAtalhos(int r, float y) {
  float w = larguraFil(r), h = alturaFil(r);
  const int redonda = fileiras[r].estiloCol == FILEIRA_REDONDA;
  static int ultimo=-1;static Uint32 desde;
  // State of the GIF branch (#29), SEPARATE from the JPEG sequence branch since #141: the GIF can now come out of the COVER, and a source change on the same card also resets the
  // question to the file. See gifcolecao.h.
  static GcFoco gcFoco; static int gcIniciado;
  // Frame of the JPEG sequence that is already resolved, so as not to query the cache again in the ~4 screen frames that fit between two steps of 67 ms.
  static int seqIndice=-1;static GLuint seqTex;
  static uint64_t sessaoColecao;
  uint64_t sessao = perfis_sessao_geracao();
  if (!gcIniciado || sessaoColecao != sessao) {
    gifcol_foco_iniciar(&gcFoco); gcIniciado = 1;
    sessaoColecao = sessao; ultimo = -1; desde = 0;
    seqIndice = -1; seqTex = 0;
    gif_parar();
  }
  for (int c = 0; c < fileiras[r].n; c++) {
    float x0 = homeFileiraX(r, c);
    if (x0 + w < 0 || x0 > NV_TELA_W) continue;
    // The SAME FOCUS GROWTH as the other rows (escalaDe), from the centre of the card. Without it, with the ring off, the focused collection did not change at all.
    float f = animFoco[r][c], esc = 1.0f + escalaDe(FILEIRA_CATALOGOS) * f;
    float cw = w * esc, ch = h * esc, x = x0 - (cw - w) * 0.5f, cy = y - (ch - h) * 0.5f;
    float raio = raioDe(cw, ch);
    GfxRect card = {x, cy, cw, ch};
    alvoCard(x, cy, cw, ch, r, c);
    // The RING IS OPTIONAL (Settings > Focus on the poster). Without it the focus is still told by the card's size and animation. What goes away is only the border.
    if (!redonda && f > .01f && (ajustes_borda_foco() || ajustes_home_nuviofy())) {
      float menor = cw < ch ? cw : ch;
      float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
      if (ajustes_home_nuviofy()) ar = ag = ab = 1.0f;   // Casa (07/12/2026): white ring as on the posters (proposal D)
      if (ajustes_vidro() && !ajustes_home_nuviofy()) gfx_vidro_cartao(card, raio, f, 1.0f);
      else
      gfx_cor((GfxRect){x - NV_ANEL_FOCO, cy - NV_ANEL_FOCO,
        cw + 2*NV_ANEL_FOCO, ch + 2*NV_ANEL_FOCO},
        (raio * menor + NV_ANEL_FOCO) / (menor + 2*NV_ANEL_FOCO), ar, ag, ab, f);
    }
    if (!redonda) gfx_cor(card, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G, NV_COR_ESQUELETO_B, 1);
    const ColFolder *folder=col_folder(fileiras[r].folders[c]);if(!folder)continue;
    const char *arte = col_capa(folder);
    // PER POSTER, not static: says whether THIS frame is drawing the GIF, and the answer changes from poster to poster within the same loop.
    int gifDesenhando = 0;
    GLuint tex = arte && arte[0] ? tex_obter_larg(arte, w) : 0;
    // THE ACCOUNT'S GIF, when there is no JPEG sequence (#29).
    //
    // The importer converts `focusGifUrl` into 001.jpg...090.jpg with ffmpeg, and the lower branch plays that. But 117 of the 169 folders in the package
    // come out with frames==0 (the importer only generates the sequence when the profile carried the URL AT THE TIME of the import), and a folder that
    // comes from the account never has any sequence at all. For all of those, the only possible animation is the GIF itself.
    //
    // THE SOURCE (#141): focusGifUrl, or the COVER itself when the bytes that arrived for it are a GIF and the account did not send focusGifUrl. And, when it
    // does not animate, ONE line per poster saying why (gifcol_registrar).
    //
    // Only Tizen animates: there gif.c decodes the GIF on its own thread and counts the time. On webOS gif_pode_animar is 0 and the poster stays on the still
    // cover, as it does today. The file is not even requested; only the reason goes to the log. See gif.h.
    if(foco.fileira==r&&foco.coluna==c&&folder->frames<1) {
      int id=fileiras[r].folders[c];Uint32 now=SDL_GetTicks();
      unsigned char magCapa[4], mag[4];
      int temMagCapa=0, daCapa=0, temMag=0;
      GcMotivo motivo=GC_ANIMA;
      const char *fonte;
      char chave[200];
      // The cover's magic only matters without focusGif: it is a cache lookup.
      if(!folder->focusGif[0]&&arte&&arte[0]) temMagCapa=tex_magica(arte,magCapa);
      fonte=gifcol_fonte(folder->focusGif,arte,temMagCapa?magCapa:NULL,&daCapa);
      if(gifcol_focar(&gcFoco,id,fonte,now)) {
        // gif_parar RELEASES THE DECODE THREAD of the previous poster, and gif_textura returns 0 until the first frame of THIS one arrives (the texture is a single one,
        // and it still holds the last frame of the other).
        gif_parar();
      }
      if(!fonte) motivo=gifcol_sem_fonte(arte,temMagCapa?magCapa:NULL);
      else if(NV_SEM_GIF||ajustes_animacoes_reduzidas()) motivo=GC_REDUZIDAS;
      else if(!gif_pode_animar()) motivo=GC_APARELHO;
      else {
        // THE FILE IS REQUESTED OUTSIDE THE 350 ms DELAY. Inside it, the download would only start after the delay and the first frame would arrive late; asking early
        // costs one cache lookup, which returns NULL until it has arrived.
        const char *arq = tex_arquivo(fonte);
        if(!arq) {
          // No file: either it has not arrived yet, or it arrived and is not a GIF (on Tizen only a GIF becomes a file), or it was a GIF and the pruning took it
          // (tex_arquivo has already asked again, once).
          temMag=tex_magica(fonte,mag);
          motivo=!temMag?GC_ARQ_AINDA:(gifcol_eh_gif(mag)?GC_SUMIU:GC_FORMATO);
        } else {
          // gif_animado READS THE WHOLE FILE. Once per poster, not per frame.
          if(gcFoco.anima<0) {
            gcFoco.anima=gif_animado(arq);
            gcFoco.motivoArq=gifcol_motivo_arquivo(arq,gcFoco.anima,gcFoco.magicaArq);
          }
          if(gcFoco.anima<=0) { motivo=gcFoco.motivoArq; memcpy(mag,gcFoco.magicaArq,4); temMag=1; }
          else if(now-gcFoco.desde>350) {
            // EVERY DRAW, with no 67 ms step (1.4.7): the clock is gif.c's, which only raises the lines that changed when the GIF frame is due. The 67 ms step held the GIF
            // at 15 fps, below the file's rhythm.
            GLuint motion=gif_textura(arq,480);
            if(motion){
              tex=motion;
              // THE COVER'S PROPORTION DOES NOT APPLY HERE. Below, the drawing uses tex_aspecto(arte), which is the cover's; the GIF from the CDN can come in any proportion.
              // Zero lets the drawing use the frame.
              gifDesenhando=1;
            } else if(gif_recusou(arq)) motivo=GC_ORCAMENTO;
          }
        }
      }
      // THE PROVISIONAL ONES WAIT FOR THE DEADLINE: "ainda nao chegou" (not arrived yet) at 200 ms is only a download in progress. The definitive ones come out at once.
      if(motivo!=GC_ANIMA&&
         ((motivo!=GC_ARQ_AINDA&&motivo!=GC_CAPA_AINDA)||now-gcFoco.desde>GIFCOL_PRAZO_MS)) {
        snprintf(chave,sizeof chave,"%s|%s",folder->groupId,folder->id);
        gifcol_registrar(chave,folder->title,motivo,fonte?fonte:arte,fonte?daCapa:1,
                         temMag?mag:NULL);
      }
    }
    if(foco.fileira==r&&foco.coluna==c&&folder->frames>0 && !NV_SEM_GIF &&
       !ajustes_animacoes_reduzidas()) {
      int id=fileiras[r].folders[c];Uint32 now=SDL_GetTicks();
      if(ultimo!=id){ultimo=id;desde=now;seqIndice=-1;seqTex=0;}
      if(now-desde>350) {
        char frame[700];int index=(int)((now-desde-350)/67)%folder->frames+1;
        // ONLY WHEN THE SEQUENCE FRAME CHANGES, and not at 60 per second.
        //
        // This block asked the cache for THREE textures in EVERY frame, the current one and two prefetches, while the index only advances every 67 ms. On a TV at 60 fps
        // that is 180 lookups per second of the same three files, each one taking the mutex that the two decode threads also fight over, and each one re-marking
        // `ultimoQuadro` of the three entries, which skews the LRU in favour of the sequence and against the visible posters.
        // The GIF branch just above already walked at the right step (`>=67`); this one was left out.
        //
        // The resolved texture is kept between the steps, otherwise the poster would go back to the still cover on the frames in which nothing is looked up.
        if(index!=seqIndice){
          seqIndice=index;
          snprintf(frame,sizeof frame,"%s/%03d.jpg",folder->frameDir,index);
          // TRANSIENT, not tex_obter_larg: the frame lasts 67 ms, and requested as a poster it evicted from the cache, one per frame, the posters of the rows above
          // (measured: 15 evictions/s with the screen still).
          seqTex=tex_obter_passageira(frame,480);
          // ONE prefetch, not two: the second only existed to cover the case of the first not having arrived, and at a 67 ms step it arrives. Each frame of the sequence is
          // 480x270 RGBA = 518 KB in the cache; a folder of 90 frames is 46 MB out of a budget of 96.
          snprintf(frame,sizeof frame,"%s/%03d.jpg",folder->frameDir,index%folder->frames+1);
          tex_obter_passageira(frame,480);
        }
        if(seqTex)tex=seqTex;
      }
    }
    if (redonda) {
      desenhaRedonda(NULL, tex, gifDesenhando ? NULL : arte, x, cy, cw, f, cw);
      continue;
    }
    if (tex) {
      gfx_tex_aspect_atual = gifDesenhando ? 0.0f : tex_aspecto(arte);
      // IT PASSES THE FOCUS, as the poster row does. Before, it went with a fixed 0: the COLLECTION card was the only format that did not light up, did not gain the
      // specular and did not respond to the focus at all. This was the owner's complaint that "some cards don't have the focus animations". The shape stays different;
      // the response to the focus does not.
      gfx_rect(card, tex, GFX_CARD, f, 0, 0, raio, 0, 0, 0, 1);
      gfx_tex_aspect_atual = 0;
    }
    // The cover itself is the catalog's identity. The name/logo used to be drawn again over it, creating exactly the duplication the user pointed out on Netflix,
    // Prime Video, Disney+ and the IMDb lists. The row title stays in the header; inside the card there is only the art, with no veil, badge or auxiliary logo.
  }
}

static const char *heroTrailerYoutube(const char *imdb) {
#ifdef __EMSCRIPTEN__
  size_t j, tam;
  if (!extras_hero_trailer_obter(imdb, heroTrailerYoutubeId,
                                 sizeof heroTrailerYoutubeId)) return NULL;
  tam = strlen(heroTrailerYoutubeId);
  if (tam < 6 || tam > 15) return NULL;
  for (j = 0; j < tam; j++)
    if (!((heroTrailerYoutubeId[j] >= 'A' && heroTrailerYoutubeId[j] <= 'Z') ||
          (heroTrailerYoutubeId[j] >= 'a' && heroTrailerYoutubeId[j] <= 'z') ||
          (heroTrailerYoutubeId[j] >= '0' && heroTrailerYoutubeId[j] <= '9') ||
          heroTrailerYoutubeId[j] == '_' || heroTrailerYoutubeId[j] == '-')) return NULL;
  return heroTrailerYoutubeId;
#else
  (void)imdb;
#endif
  return NULL;
}

// The carousel shares the same contract as the trailer request: it waits while the source can still arrive, holds while the element is preparing, and never
// holds when the preference has been turned off. `home_atualizar` calls this function before home_trailer_passo, so the deadline is also what releases the
// rotation in the frame where the trailer failed.
// Is the highlight's trailer on air, playing? (Different from holding, which also applies during the search and the preparation.)
static int heroTrailerTocando(void) {
  const CatItem *ci;
  // Casa (2026-12-14): a trailer started with the hero's button also holds the rotation, setting off or not.
  if ((!ajustes_trailer_hero() && !(nuvCompacto() && heroTrailerNoAr())) || heroTrailerItem != heroAtual) return 0;
  ci = cat_item_exato(heroAtual);
  if (!ci || strcmp(heroTrailerImdb, ci->imdb) != 0) return 0;
  return trailer_aberto() && trailer_tocando();
}

static int heroTrailerSegurando(Uint32 agora) {
  const CatItem *ci;
  // Casa (2026-12-14): a trailer started with the hero's button also holds the rotation, setting off or not.
  if ((!ajustes_trailer_hero() && !(nuvCompacto() && heroTrailerNoAr())) || heroTrailerItem != heroAtual) return 0;
  ci = cat_item_exato(heroAtual);
  if (!ci || strcmp(heroTrailerImdb, ci->imdb) != 0) return 0;
  if (trailer_aberto()) {
    if (trailer_tocando()) return 1;
    if (heroTrailerPreparandoAte &&
        (Sint32)(heroTrailerPreparandoAte - agora) >= 0) return 1;
  }
  // A title that has already played will not open again: there is nothing to wait for.
  if (heroTrailerJaTocou(heroTrailerImdb)) return 0;
  return !heroTrailerTentado && heroTrailerDesde &&
         agora - heroTrailerDesde <= heroTrailerMaxEspera();
}

// Casa (2026-12-18): compact styles, focus on the hero, the total wait about to run out (NV_HERO_PRE_MS before) and the
// current title still able to play a trailer: the carousel holds. It lets go when the title has no trailer (tried, no
// source), already played one, or after NV_NUV2_SEGURA_MAX_MS on the same title, so it can never stop for good.
static int heroNuvEsperaTrailer(Uint32 agora) {
  static int titulo = -1;
  static Uint32 desde;
  const CatItem *ci;
  int pode = nuvCompacto() && focoHero && trailer_suportado() && ajustes_trailer_hero() && heroTrailerLiberado &&
             heroFocoDesde && agora - heroFocoDesde + (Uint32)NV_HERO_PRE_MS >= heroNuvEspera();
  if (pode) {
    ci = cat_item_exato(heroAtual);
    pode = ci && ci->imdb[0] && !heroTrailerMemoriaFalhou && !heroTrailerJaTocou(ci->imdb) &&
           !(heroTrailerItem == heroAtual && !strcmp(heroTrailerImdb, ci->imdb) && heroTrailerTentado && !trailer_aberto());
  }
  if (!pode) { titulo = -1; return 0; }   // every release forgets the title, so a later hold starts its own clock
  if (titulo != heroAtual) { titulo = heroAtual; desde = agora; }
  return agora - desde < (Uint32)NV_NUV2_SEGURA_MAX_MS;
}

enum { HERO_GATE_READY, HERO_GATE_UNSUPPORTED, HERO_GATE_OVERLAY,
       HERO_GATE_DISABLED, HERO_GATE_SETTING, HERO_GATE_DYNAMIC,
       HERO_GATE_POSTER_WAIT, HERO_GATE_TRANSITION, HERO_GATE_NONCONTENT,
       HERO_GATE_NO_ID };
static int heroTrailerGateAnterior = -1;
static const char *heroTrailerTopoMotivo, *heroTrailerTopoAnterior;
void home_trailer_topo_motivo(const char *motivo) { heroTrailerTopoMotivo = motivo; }
static void heroTrailerGateLog(int motivo, int enabled) {
  static const char *const nomes[] = { "ready", "unsupported", "top-overlay",
    "hero-disabled", "focused-setting-disabled", "dynamic-poster-hidden",
    "poster-wait", "art-transition", "non-content-row", "missing-content-id" };
  const char *porque = motivo == HERO_GATE_OVERLAY ? heroTrailerTopoMotivo : NULL;
  if (!enabled) { heroTrailerGateAnterior = -1; heroTrailerTopoAnterior = NULL; return; }
  // The overlay names a string literal from app.c: pointer compare is enough.
  if (motivo != heroTrailerGateAnterior || porque != heroTrailerTopoAnterior) {
    heroTrailerGateAnterior = motivo;
    heroTrailerTopoAnterior = porque;
    if (porque) printf("[home-trailer] autoplay gate=%s (%s)\n", nomes[motivo], porque);
    else printf("[home-trailer] autoplay gate=%s\n", nomes[motivo]);
    fflush(stdout);
  }
}
// Raw on, effective off: the log above prints nothing (enabled=0) and the screen does not say why. One line per session, with the name of the veto.
static void heroTrailerVetoLog(void) {
  static int vetoLogado;
  int v = ajustes_trailer_hero_vetado();
  if (!v || vetoLogado == v) return;
  vetoLogado = v;
  printf("[home-trailer] autoplay off: setting on but vetoed (%s)\n",
         v == 2 ? "low-gpu" : "safe-mode");
  fflush(stdout);
}

// Next hero source after `qual` fails. Samsung: the hero only opens YouTube
// for the dubbed trailer (Trailer audio), ranked first, so a failed embed
// falls back to Apple -> IMDb instead of keeping the art.
static int heroTrailerDepois(int qual) {
#ifdef __EMSCRIPTEN__
  if (qual == TRF_YOUTUBE || (heroTrailerFalhas & (1u << TRF_YOUTUBE)))
    return trailerfonte_depois_dublado(trailerfonte_ajuste(), trailerfonte_tizen(), qual);
#endif
  return trailerfonte_depois_destaque(trailerfonte_ajuste(), trailerfonte_tizen(), qual);
}

static void heroTrailerFonteFalhou(void) {
  if(heroTrailerQual>0&&heroTrailerQual<=TRF_YOUTUBE)
    heroTrailerFalhas|=1u<<heroTrailerQual;
  if(heroTrailerQual==TRF_APPLE)heroTrailerAppleFalhou=1;
  heroTrailerTentado=heroTrailerDepois(heroTrailerQual)==0;
  heroTrailerFonte=heroTrailerTentado?3:0;
  heroTrailerPreparandoAte=0;heroTrailerFade=0.0f;
}

#ifdef NV_SHOT_HOOKS
// CAPTURES WITHOUT A REAL TRAILER (on the Mac trailer_suportado() is 0): the step fakes a trailer that is ALREADY PLAYING, with the same destination gates as the
// real step (focus, mode, a poster that can and is open), and the capture composes a "video" under the hole. Only what the drawing reads: item, destination, fade and cinema mode.
static int shotTrailer;
void home_shot_trailer(int sim) { shotTrailer = sim; }
static void shotTrailerPasso(int topo, float dt, Uint32 agora, int heroSetting, int posterSetting) {
  int dest = -1;   // -1 nenhum, 0 destaque, 1 cartaz
  float alvo;
  if (topo && heroAtual >= 0 && heroPendente == heroAtual && heroDesejado < 0) {
    if (focoHero) { if (heroSetting) dest = 0; }
    else if (agora - heroPendenteEm >= (Uint32)(fmaxf(ajustes_expandir_poster_atraso(), NV_EXP_TRAILER_S) * 1000.0f)) {
      if (posterSetting == AJ_TRAILER_CARTAZ_CHEIA) dest = 0;
      else if (posterSetting == AJ_TRAILER_CARTAZ_CARD && cartaoTrailerItem == heroAtual &&
               cartaoTrailerServe) dest = 1;
    }
  }
  if (dest < 0 || heroTrailerItem != heroAtual || heroTrailerNoCartao != (dest == 1)) heroTrailerFade = 0.0f;
  heroTrailerItem = dest >= 0 ? heroAtual : -1;
  heroTrailerNoCartao = dest == 1;
  alvo = dest >= 0 ? 1.0f : 0.0f;
  heroTrailerFade = anim_mola(heroTrailerFade, alvo, dt, NV_MOLA_SCROLL);
  { int toca = topo && dest == 0 && focoHero && layoutHome() != HOME_LAYOUT_PADRAO && !ajustes_home_nuviofy();   // Casa (2026-12-11): see heroTrailerJanela
    trailercinema_passo(&heroCinema, toca, dt, ajustes_animacoes_reduzidas()); }
}
#endif

static void home_trailer_passo_(int topo, float dt, Uint32 agora) {
  const CatItem *ci = NULL;
  int pronto;
  Uint32 decorrido;
  // Casa (2026-12-14): the Trailer button of the compact styles works even with "Trailer no destaque" off.
  int heroSetting = ajustes_trailer_hero() || (nuvCompacto() && (heroTrailerPedido || heroTrailerNoAr())), posterSetting = ajustes_trailer_cartaz();
  int enabled = heroSetting || posterSetting, motivo = HERO_GATE_READY;
  if (!enabled) heroTrailerVetoLog();   // only prints when the line is Ligada
  // Destination of this focus: the poster (No card mode) or the highlight's rectangle.
  const int destCartao = !focoHero && posterSetting == AJ_TRAILER_CARTAZ_CARD;
  // The card owns its identity and readiness; a hidden hero may never draw
  // the pending title, and Dynamic layout scrolls only the hero offscreen.
  const int itemAtual = destCartao ? cartaoTrailerItem : heroAtual;
  // Casa (2026-12-18): the compact hero's wait counts from when the focus came onto the hero (see heroFocoDesde).
  if (focoHero && topo && nuvCompacto()) { if (!heroFocoDesde) heroFocoDesde = agora ? agora : 1u; }
  else heroFocoDesde = 0, heroNuvTocou = 0;
#ifdef NV_SHOT_HOOKS
  if (shotTrailer) { shotTrailerPasso(topo, dt, agora, heroSetting, posterSetting); return; }
#endif
  if (!trailer_suportado()) {
    heroTrailerGateLog(HERO_GATE_UNSUPPORTED, enabled);
    // ONE line, once: why this device has no trailer plane. The Settings line stays Ligada; without this the record only says unsupported.
    { static int suporteLogado;
#if defined(__APPLE__) || defined(NV_LINUX_DESKTOP)
      const char *porque = "desktop-stub";
#elif defined(NV_TPK)
      const char *porque =
        video_conflito_recurso() ? "video-taken-by-other-app" :
                                   "host-player-unavailable";
#elif defined(NV_ANDROID)
      const char *porque = "player-pipeline-unavailable";
#else
      const char *porque =
        video_registro_negado() ? "ls2-registration-denied" :
                                  "ls2-pipeline-unavailable";
#endif
      if (!suporteLogado && enabled) {
        suporteLogado = 1;
        printf("[home-trailer] unsupported: %s\n", porque);
        fflush(stdout);
      } }
    return;
  }
  // TWO DOORS TO THE SAME TRAILER. With the focus on the highlight, "Trailer no destaque". With the focus on a POSTER of the rows (#124: "stopped on a catalog title,
  // nothing plays"), "Trailer do cartaz em foco", the web's focusedPosterBackdropTrailerEnabled, target hero_media. The highlight already follows the resting card
  // (heroAtual, see "THE HERO FOLLOWS THE FOCUS"), so the trailer plays where its art already is. It waits the same time as the poster's expansion, counted from
  // when the focus stopped on it.
  { int noHero = focoHero && ajustes_hero_ligado() && heroSetting;
    // Use the saved layout: Dinamica keeps hero trailers disabled even when
    // Stage/Split borrow Moderna geometry.
    int noCartaz = !focoHero && posterSetting &&
                   (destCartao || (ajustes_hero_ligado() && ajustes_home_layout() != HOME_LAYOUT_DINAMICA)) &&
                   (destCartao || heroPendente == heroAtual) &&
                   agora - heroPendenteEm >= (Uint32)(fmaxf(ajustes_expandir_poster_atraso(), NV_EXP_TRAILER_S) * 1000.0f);
    // No card: the focused card drawn last frame must accept the video.
    if (destCartao) noCartaz = noCartaz && cartaoTrailerPode && itemAtual >= 0;
    if (destCartao && !cartaoAssentado(agora)) cartaoTrailerServe = 0;
    pronto = topo && (noHero || noCartaz);
    if (!topo) motivo = HERO_GATE_OVERLAY;
    else if (!destCartao && !ajustes_hero_ligado()) motivo = HERO_GATE_DISABLED;
    else if (focoHero ? !heroSetting : !posterSetting) motivo = HERO_GATE_SETTING;
    else if (!destCartao && !focoHero && ajustes_home_layout() == HOME_LAYOUT_DINAMICA) motivo = HERO_GATE_DYNAMIC;
    else if (!noHero && !noCartaz) motivo = HERO_GATE_POSTER_WAIT;
  }
  pronto = pronto && itemAtual >= 0 &&
           (destCartao || (heroDesejado < 0 && heroEntra >= 0.999f && heroSai <= 0.001f &&
                          heroDesliza >= 1.0f)) &&   // hero artwork must settle
#ifdef NV_TOUCH_UI
           !toqueHero.estado &&
#endif
           !(!focoHero && foco.fileira >= 0 && foco.fileira < nFileiras &&
             (fileiras[foco.fileira].tipo == FILEIRA_CATALOGOS ||
              fileiras[foco.fileira].tipo == FILEIRA_SOCIAL));
  if (motivo == HERO_GATE_READY && !pronto) {
    if (!focoHero && foco.fileira >= 0 && foco.fileira < nFileiras &&
        (fileiras[foco.fileira].tipo == FILEIRA_CATALOGOS || fileiras[foco.fileira].tipo == FILEIRA_SOCIAL))
      motivo = HERO_GATE_NONCONTENT;
    else motivo = HERO_GATE_TRANSITION;
  }
  if (pronto) ci = cat_item_exato(itemAtual);
  if (pronto && (!ci || !ci->imdb[0])) motivo = HERO_GATE_NO_ID;
  // Casa (2026-12-14): the Trailer button (heroBotaoTrailer). 1 = just asked: the title is forgotten from the
  // "already played" list and its sources are asked again (heroTrailerItem = -1 forces the branch below);
  // 2 = being served for heroTrailerPedidoItem, without the idle wait. It dies with the focus or the title.
  if (!focoHero || !nuvCompacto()) heroTrailerPedido = 0;
  if (heroTrailerPedido == 2 && (!pronto || heroTrailerPedidoItem != itemAtual)) heroTrailerPedido = 0;
  if (heroTrailerPedido == 1 && pronto && ci && ci->imdb[0] && !destCartao) {
    heroTrailerEsquecer(ci->imdb);
    heroTrailerItem = -1;
    heroTrailerPedido = 2;
    heroTrailerPedidoItem = itemAtual;
  }
  heroTrailerGateLog(motivo, enabled);
  if (!pronto || !ci || !ci->imdb[0]) {
    // The hero is no longer ready (focus left, art transition, details on top): it closes. This is the other closing path that the deadline does not see. The emulator
    // showed "estado -1 -> -2 +8613ms" with nothing more. Adopted by the title page (trailer.h, TRAILER_DONO_DETALHE): the trailer carries on there, and it is no
    // longer this screen's job to close it.
    if (heroTrailerItem >= 0 && trailer_aberto() && !trailer_cheia() &&
        trailer_dono() != TRAILER_DONO_DETALHE) {
      printf("[trailer] hero: saiu de cena, fecha o trailer %s (estado %d, +%u ms)\n",
             trailer_tocando() ? "tocando" : "sem playing", trailer_estado(),
             heroTrailerDesde ? (unsigned)(agora - heroTrailerDesde) : 0u);
      fflush(stdout);
      trailer_fechar();
    }
    heroTrailerItem = -1; heroTrailerDesde = 0; heroTrailerTentado = 0;
    heroTrailerImdb[0] = 0;
    heroTrailerPreparandoAte = 0; heroTrailerFonte = 0; heroTrailerAppleFalhou = 0;
    heroTrailerFalhas = 0;heroTrailerQual = 0;
    heroTrailerFade = 0.0f; heroTrailerNoCartao = 0;
  } else if (heroTrailerItem != itemAtual || strcmp(heroTrailerImdb, ci->imdb) != 0 ||
             (trailer_aberto() && !trailer_cheia() && trailer_dono() == TRAILER_DONO_HOME &&
              heroTrailerNoCartao != destCartao)) {
    // THE DESTINATION CHANGED with the same title (poster -> highlight): the trailer in the poster's rectangle cannot follow to the hero without closing. The rotation of
    // the carousel runs BEFORE this step (home_atualizar): when the preparation deadline expires, heroTrailerSegurando releases and the hero changes title in the same
    // frame, so the closing happens HERE, not in the deadline branch below. Without this line the record only showed the element vanishing (emulator, 22/09/2026:
    // "estado -1 -> -2 +5157ms" and nothing more).
    if (trailer_aberto() && !trailer_cheia() && trailer_dono() != TRAILER_DONO_DETALHE) {
      printf("[trailer] hero: troca de titulo fecha o trailer %s (estado %d, +%u ms)\n",
             trailer_tocando() ? "tocando" : "sem playing", trailer_estado(),
             heroTrailerDesde ? (unsigned)(agora - heroTrailerDesde) : 0u);
      fflush(stdout);
      trailer_fechar();
    }
    heroTrailerItem = itemAtual; heroTrailerDesde = agora; heroTrailerTentado = 0;
    heroSomManual = 0;   // Casa (2026-12-14): every title starts muted in the compact styles
    snprintf(heroTrailerImdb, sizeof heroTrailerImdb, "%s", ci->imdb);
    heroTrailerPreparandoAte = 0; heroTrailerFonte = 0; heroTrailerAppleFalhou = 0;
    heroTrailerFalhas = 0;heroTrailerQual = 0;
    heroTrailerFade = 0.0f; heroTrailerNoCartao = 0;
    // Already played in this session: it does not even query or re-query the source for an autoplay that will not happen. It also releases the rotation if the set has run out of memory.
    heroTrailerTentado = heroTrailerMemoriaFalhou || heroTrailerJaTocou(ci->imdb);
    if (heroTrailerTentado) goto trailer_hero_fim;
    trailerapple_pedir(ci->imdb, ci->titulo, ci->meta, ci->tipo[0] ? !strcmp(ci->tipo, "series") : 0);
    // The hero's query is only /videos; extras_pedir (sheet, credits, related and images) stays reserved for the details page. Home: also on Android, for YouTube inside the app (trailerytb.c).
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
    extras_hero_trailer_pedir(ci->imdb,
                              ci->tipo[0] ? !strcmp(ci->tipo, "series") : 0,
                              ci->tmdb);
#endif
    // IMDb requires a Referer, which no browser leaves out (and its CORS only accepts imdb.com). On Samsung, only through the recommendations service (#136).
    if (!trailerfonte_tizen() || trailerfonte_imdb_tizen()) trailerimdb_pedir(ci->imdb);
  } else {
    decorrido = agora - heroTrailerDesde;
#ifdef __ANDROID__
    // Home: the TMDB key arrived, and YouTube already starts resolving (~2-4 s).
    if (!heroTrailerTentado) {
      char k[16];
      int i;
      for (i = 0; i < 4 && extras_hero_trailer_obter_i(ci->imdb, i, k, sizeof k); i++) {
        trailerytb_pedir(k);
        if (!trailerytb_removido(k)) break;   // only continues if YouTube removed this one
      }
    }
#endif
#ifdef __EMSCRIPTEN__
    // The worker has its own retry window. Calling here is cheap and idempotent while the same source can still arrive. After a transient failure, the cooldown lets the same
    // work try again without depending on a highlight change.
    if (!heroTrailerTentado)
      extras_hero_trailer_pedir(ci->imdb,
                                ci->tipo[0] ? !strcmp(ci->tipo, "series") : 0,
                                ci->tmdb);
#endif
    // An element that got stuck in buffering must not freeze home. Closing here also invalidates the old source before the next art comes in.
    if (trailer_aberto() && !trailer_tocando() && heroTrailerPreparandoAte &&
        (Sint32)(agora - heroTrailerPreparandoAte) >= 0) {
      printf("[trailer] hero: sem playing em %d ms (%s, estado %d), %s\n",
             NV_TRAILER_HERO_PREPARA_MS, trailerfonte_nome(heroTrailerQual),
             trailer_estado(),
             heroTrailerDepois(heroTrailerQual)
               ? "tenta a proxima fonte" : "desiste");
      fflush(stdout);
      trailer_fechar();
      heroTrailerFonteFalhou();
    }
  }
  // trailer_atualizar closes the source that received an error after this step. The failure goes in the REAL order of the highlight, different on the TPK; ended/Voltar (Back)
  // stays without fallback. The mask prevents reopening a refused source.
  if (heroTrailerQual>0 && heroTrailerFonte>0 && heroTrailerFonte<3 &&
      !trailer_aberto() && trailer_falhou() && !(heroTrailerFalhas&(1u<<heroTrailerQual))) {
    printf("[home-trailer] source failed source=%s action=%s\n",trailerfonte_nome(heroTrailerQual),
           heroTrailerDepois(heroTrailerQual)
             ? "try_next_source" : "keep_art");
    fflush(stdout);
    heroTrailerFonteFalhou();
  }
  // Casa (2026-12-18): DIAGNOSIS for the compact hero (Mi Box, Opera: no trailer and no line saying why). Once per
  // title, after 8 s of focus on the hero with nothing open, the state of every condition of the start below.
  if (nuvCompacto() && focoHero && !trailer_aberto() && heroFocoDesde && agora - heroFocoDesde >= 8000u) {
    static char diagIm[24];
    const CatItem *dci = cat_item_exato(heroAtual);
    if (dci && dci->imdb[0] && strcmp(diagIm, dci->imdb)) {
      snprintf(diagIm, sizeof diagIm, "%s", dci->imdb);
      printf("[home-trailer] nuv: nada aberto %s foco=%u titulo=%u ocio=%u liberado=%d gate=%d item=%d/%d "
             "tentado=%d fonte=%d jaTocou=%d memoria=%d\n", dci->imdb, (unsigned)(agora - heroFocoDesde),
             heroTrailerDesde ? (unsigned)(agora - heroTrailerDesde) : 0u, (unsigned)(agora - heroUltTecla),
             heroTrailerLiberado, motivo, heroTrailerItem, heroAtual, heroTrailerTentado, heroTrailerFonte,
             heroTrailerJaTocou(dci->imdb), heroTrailerMemoriaFalhou);
      fflush(stdout);
    }
  }
  decorrido = agora - heroTrailerDesde;
  if (pronto && ci && ci->imdb[0] && heroTrailerItem == itemAtual &&
      !trailer_aberto() && !heroTrailerTentado && !heroTrailerMemoriaFalhou &&
      !heroTrailerJaTocou(ci->imdb) &&
      (!destCartao || cartaoTrailerServe) &&   // On the card: standing, only fully open
      // Casa (2026-12-14): compact styles: asked with the button, at once; on its own only after a key was
      // pressed since the profile was entered (no trailer on arrival) and 3 s without touching the remote.
      // The rule lives ONLY here, in the start: in `pronto` a key press would close a playing trailer.
      ((heroTrailerPedido == 2 && !destCartao) ? 1 :
       (nuvCompacto() && !destCartao)
         ? (heroTrailerLiberado && agora - heroUltTecla >= (Uint32)NV_NUV2_TRAILER_MS &&
            // Casa (2026-12-18): the total time on the hero, not the time on this title (the carousel used to
            // turn first); the title only needs a moment on screen.
            heroFocoDesde && agora - heroFocoDesde >= heroNuvEspera() &&
            agora - heroTrailerDesde >= (Uint32)NV_NUV2_TRAILER_TITULO_MS)
         : agora - heroTrailerDesde >= heroTrailerEspera())) {
    // THE ORDER is that of the "Fonte do trailer" setting (trailerfonte.h). Automatic: Apple (HLS matted) before IMDb (MP4 with a band, LG) or YouTube (ID of the lean TMDB search,
    // Samsung). A fixed source is the only one tried.
    //
    // APPLE GETS THE WHOLE WINDOW (up to heroTrailerMaxEspera) before the next one, on Samsung too. Before, with a YouTube id in hand, the hero opened it already at 1.2 s if Apple
    // had not answered yet. Apple's answer now includes downloading the master to choose the variant (trailerapple.c, varianteMidia), about 0.3 s more. On the emulator this gave
    // YouTube at 90.1 s and Apple ready at 90.4 s; the YouTube embed did not produce `playing` in 3.5 s (on the TV it falls into "Video player configuration error", #82/#86), and the
    // good trailer was left out.
    // Once the window expires, whoever did not answer counts as "no trailer" and the queue moves on (trailerfonte_escolher yields the turn to whoever answered empty).
    TrailerCandidatos c;
    TrailerDecisao d;
    const char *u = NULL;
    int qual = 0, venceu = decorrido >= heroTrailerMaxEspera();
    memset(&c, 0, sizeof c);
    c.apple = trailerapple_url(ci->imdb);
    c.appleRespondeu = trailerapple_respondeu(ci->imdb) || venceu;
    c.appleFalhou = heroTrailerAppleFalhou;
    if (!trailerfonte_tizen() || trailerfonte_imdb_tizen()) {
      c.imdb = trailerimdb_url(ci->imdb, NULL);
      c.imdbRespondeu = trailerimdb_respondeu(ci->imdb) || venceu;
    } else c.imdbRespondeu = 1;
    if(heroTrailerFalhas&(1u<<TRF_APPLE)){c.apple=NULL;c.appleRespondeu=1;c.appleFalhou=1;}
    if(heroTrailerFalhas&(1u<<TRF_IMDB)){c.imdb=NULL;c.imdbRespondeu=1;}
#ifdef __EMSCRIPTEN__
    // NO YOUTUBE IN THE HIGHLIGHT ON SAMSUNG (#136). The embed's iframe costs seconds of the main thread on this TV (AU7000 record: raf-max=1034 ms, longtask-max=934 ms attributed
    // to the iframe, FPS=6.7). Then it falls into error 153 ("Video player configuration error") and the hero closes without `playing` at 6.5 s. The highlight swaps at every arrow:
    // it is the worst place for it. Here only <video> (Apple, IMDb); YouTube stays on the title page.
    // The TMDB list is still requested (heroTrailerYoutube), but it only opens the trailer in the language chosen in "Audio do trailer". Until TMDB answers (or the window expires),
    // the English from Apple/IMDb waits.
    c.youtubeIdiomaPreferido = extras_hero_trailer_idioma_preferido(ci->imdb);
    if (c.youtubeIdiomaPreferido < 0 && venceu) c.youtubeIdiomaPreferido = 0;
    c.youtube = c.youtubeIdiomaPreferido > 0 ? heroTrailerYoutube(ci->imdb) : NULL;
    if (heroTrailerFalhas & (1u << TRF_YOUTUBE)) { c.youtube = NULL; c.youtubeIdiomaPreferido = 0; }
    c.youtubeRespondeu = 1;
#elif defined(__ANDROID__)
    // Home: YouTube inside the app. The trailer in the language of "Audio do trailer" (Italian on Automatic) goes ahead of the English Apple one. While it resolves, the queue waits
    // (until the window expires).
    { char k[16];
      // TMDB off (no key, or "trailers do TMDB" off): there is no list to wait for, otherwise each highlight would hold Apple for the whole window.
      int tmdbOk = desc_chave_tmdb()[0] && ajustes_tmdb_trailers();
      int pref = tmdbOk ? extras_hero_trailer_idioma_preferido(ci->imdb) : 0;
      int i = 0;
      // The first of the list that YouTube still has (removed videos stay on TMDB).
      while (tmdbOk && i < 3 && extras_hero_trailer_obter_i(ci->imdb, i, k, sizeof k) &&
             trailerytb_removido(k) &&
             extras_hero_trailer_obter_i(ci->imdb, i + 1, k, sizeof k)) i++;
      if (tmdbOk && i > 0 && pref >= 0) pref = extras_hero_trailer_idioma_preferido_i(ci->imdb, i);
      if (tmdbOk && extras_hero_trailer_obter_i(ci->imdb, i, k, sizeof k)) {
        trailerytb_pedir(k);
        c.youtube = trailerytb_url(k);
        c.youtubeRespondeu = trailerytb_respondeu(k) || venceu;
        if (pref > 0 && !c.youtube) pref = c.youtubeRespondeu ? 0 : -1;
      } else c.youtubeRespondeu = !tmdbOk || pref >= 0 || venceu;
      if (pref < 0 && venceu) pref = 0;
      c.youtubeIdiomaPreferido = pref;
      if (heroTrailerFalhas & (1u << TRF_YOUTUBE)) { c.youtube = NULL; c.youtubeRespondeu = 1; c.youtubeIdiomaPreferido = 0; } }
#else
    c.youtubeRespondeu = venceu;
#endif
    // _destaque: same as trailerfonte_escolher, except in the .tpk with NV_TRAILER_CONTINUA_DETALHE (IMDb before Apple, so the trailer can carry on WITH SOUND on the title
    // page; see trailerfonte.h).
    trailerfonte_definir_so_idioma(extras_trailer_so_idioma());   // Casa (05/12/2026)
    d = trailerfonte_escolher_destaque(trailerfonte_ajuste(), trailerfonte_tizen(), &c, &u, &qual);
    if (d == TRF_ESPERA && !venceu) goto trailer_hero_fim;
    if (d == TRF_ABRE && u) {
      // The source kind is diagnostic state, not proof it is the last source:
      // native TPK prefers IMDb, so its Apple fallback may still remain.
      heroTrailerTentado = 1;
      heroTrailerFonte = qual==TRF_APPLE?1:2;
      heroTrailerQual = qual;
      heroTrailerPreparandoAte = heroTrailerPrazoPreparacao(agora);
      // SOUND (#509): ONE setting ("Som do trailer") applies wherever the trailer plays on home: highlight, Full screen or No card. On Samsung (.wgt), trailer_abrir forces mute
      // in any case.
      heroTrailerNoCartao = destCartao;
      trailer_no_cartao(destCartao);
      trailer_abrir(u, destCartao ? cartaoVideoRect(cartaoTrailerRect) : heroTrailerJanela(heroArteRect),
                    // Casa (2026-12-14): compact styles: muted, the sound comes from the button.
                    (nuvCompacto() && !destCartao) ? heroSomManual : ajustes_trailer_som(), 0);
      trailer_marcar_dono(TRAILER_DONO_HOME, ci->imdb);
      heroTrailerPedido = 0;
      if (nuvCompacto() && !destCartao) heroNuvTocou = 1;   // Casa (2026-12-18): see heroNuvTocou
      // trailer_abrir is void, for compatibility with the native player. In the browser it can still refuse the creation (missing canvas). Treating that as a source error avoids
      // leaving the attempt marked forever.
      if (!trailer_aberto()) {
        heroTrailerFonteFalhou();
      }
    } else {
      // No source after the budget: leaves the art and the carousel going on.
      printf("[trailer] hero: sem fonte em %u ms (ajuste %d, apple %s), fica a arte\n", decorrido,
             trailerfonte_ajuste(),
             heroTrailerAppleFalhou ? "falhou" : trailerapple_respondeu(ci->imdb) ? "sem trailer" : "sem resposta");
      fflush(stdout);
      heroTrailerTentado = 1;
      heroTrailerFonte = 3;
      heroTrailerFade = 0.0f;
      heroTrailerPedido = 0;
    }
  }
trailer_hero_fim:
  // Follow artwork geometry too: focusing the hero can expand last frame's
  // banner after the trailer opened (#500). Only update on a real move;
  // trailer_rect rebuilds the native video window and crop.
  if (heroTrailerItem >= 0 && heroTrailerItem == itemAtual &&
      trailer_aberto() && !trailer_cheia() && trailer_dono() == TRAILER_DONO_HOME &&
      (!heroTrailerNoCartao || cartaoTrailerItem == heroTrailerItem)) {
    GfxRect alvoR = heroTrailerNoCartao ? cartaoVideoRect(cartaoTrailerRect) : heroTrailerJanela(heroArteRect);
    GfxRect atual = trailer_retangulo();
    if ((fabsf(alvoR.x - atual.x) > 1.0f || fabsf(alvoR.y - atual.y) > 1.0f ||
         fabsf(alvoR.w - atual.w) > 1.0f || fabsf(alvoR.h - atual.h) > 1.0f) &&
        (!heroTrailerNoCartao || cartaoAssentado(agora)))
      trailer_rect(alvoR);
  }
  { float alvo = (heroTrailerItem >= 0 && heroTrailerItem == itemAtual &&
                  trailer_aberto() && !trailer_cheia() && trailer_tocando() &&
                  trailer_mostra_video() &&
                  (!heroTrailerNoCartao || cartaoAssentado(agora))) ? 1.0f : 0.0f;   // .tpk: ate o recorte assentar (#178)
    heroTrailerFade = anim_mola(heroTrailerFade, alvo, dt, NV_MOLA_SCROLL);
    // Android fraco: card moving = no hole at all (a fade would leave the video plane still while the card moves).
    if (alvo == 0.0f && heroTrailerNoCartao && !cartaoAssentado(agora)) heroTrailerFade = 0.0f;
    // The `playing` arrived: this title has already had its trailer (see heroTrailerTocou).
#ifdef __ANDROID__
    // Casa (05/12/2026): one trailer per title per session. Trailers used
    // to restart from zero when coming back to a title, so a trailer
    // counts as played after 4 s on screen (was 20 s, 01/12/2026). Only a
    // trailer cut in its first seconds plays again.
    { static char tocandoImdb[24];
      static Uint32 tocandoDesde;
      if (alvo > 0.5f) {
        if (strcmp(tocandoImdb, heroTrailerImdb)) {
          snprintf(tocandoImdb, sizeof tocandoImdb, "%s", heroTrailerImdb);
          tocandoDesde = agora;
        } else if ((Uint32)(agora - tocandoDesde) >= 4000u) heroTrailerMarcarTocou(heroTrailerImdb);
      } else tocandoImdb[0] = 0;
    }
#else
    if (alvo > 0.5f) heroTrailerMarcarTocou(heroTrailerImdb);
#endif
    // CINEMA MODE: only with the HIGHLIGHT's trailer playing (focus on the hero). For the focused poster's, the rows are the subject: Full screen (and No card) play with Home in
    // place, as in 2.0.4 (#509: the poster's cinema mode, which made the home disappear, went back to being just the trailer on the highlight's art). Off the top it resets for good,
    // otherwise returning from another screen would show a frame of the old state.
    // Cinema mode removes the rows from the screen so the trailer stays whole. On Padrao the trailer plays in a BANNER and the rows are the subject of the screen: without cinema,
    // the text and the art stay as they are.
    { int toca = topo && alvo > 0.5f && !heroTrailerNoCartao &&
                 focoHero && ajustes_trailer_hero() &&
                 layoutHome() != HOME_LAYOUT_PADRAO &&
                 // Casa (2026-12-11): in Nuviofy the trailer plays in a window at the top right
                 // (heroTrailerJanela), Netflix style: the text and the rows stay, so no cinema mode.
                 !ajustes_home_nuviofy();
      trailercinema_passo(&heroCinema, toca, dt, ajustes_animacoes_reduzidas());
      // Casa (2026-12-11): the side menu opens OVER the home, which stays visible. Zeroing here made the
      // text block jump back in one frame (cinema mode -> normal) right as the panel faded in: the
      // "glitch" the owner saw when opening the left menu (screen recording, frames 39-42). With the
      // menu the spring brings the block back (toca = 0 above); other screens still reset at once.
      if (!topo && !(heroTrailerTopoMotivo && !strcmp(heroTrailerTopoMotivo, "menu")))
        trailercinema_zerar(&heroCinema); } }
}

// TOP 10 NUMERALS OF DINAMICA: the whole block or nothing (the same principle as textogate.h). A 260 px numeral is costly enough to rasterise that the text.c budget would release
// one per frame, and the row "counted" 1, 2, 3 in front of the person. It requests all ten every frame (ten cache lookups once they are ready) and only reveals them, in a single fade,
// when all of them exist; from then on it no longer hides. The wait ceiling is the same as the text gate's.
// Home: the colour only keys the cache; the drawing is the glass cipher (gfx_texto_vidro).
#define NUM_COR 232, 234, 240, 255
static Uint32 numPedidoEm[MAX_FIL], numProntoEm[MAX_FIL];
static float numeraisAlfa(int r, Uint32 agora) {
  if (r < 0 || r >= MAX_FIL) return 0.0f;
  if (!numProntoEm[r]) {
    int c, falta = 0;
    char rank[8];
    if (!numPedidoEm[r]) numPedidoEm[r] = agora ? agora : 1u;
    for (c = 0; c < fileiras[r].n; c++) {
      snprintf(rank, sizeof rank, "%d", fileiraRanking(&fileiras[r], c));
      if (!txt_linha(TXT_RANK_GRANDE, rank, NUM_COR).tex) falta = 1;
    }
    if (falta && (Uint32)(agora - numPedidoEm[r]) < 400u) return 0.0f;
    numProntoEm[r] = agora ? agora : 1u;
  }
  if (ajustes_animacoes_reduzidas()) return 1.0f;
  return revela_saida((float)(Uint32)(agora - numProntoEm[r]) / 180.0f);
}

// --- ONE CARD'S DRAWING, IN PIECES ------------------------------------------
//
// Taken out of the home_desenhar loop: the card, in pieces, so that the loop and the showcases draw with the SAME code: the same art, the same shader, the same caption.

// The large ranking numeral, in the `vao` gap to the left of the poster.
static void desenhaNumeral(int pos, float px, float py, float h, float vao, float alfa) {
  char rank[8];
  snprintf(rank, sizeof rank, "%d", pos);
  TxtLinha nu = txt_linha(TXT_RANK_GRANDE, rank, NUM_COR);
  if (nu.tex) {
    float e = vao / ((1.0f - NV_TOP10_NUM_SOB) * (float)nu.w);
    if (e > 1.0f) e = 1.0f;
    { float nw = (float)nu.w * e, nh = (float)nu.h * e;
      float nx = px + nw * NV_TOP10_NUM_SOB - nw;
      float ny = py + h - nh * NV_TOP10_NUM_BASE;
      // Casa (dono, 01/12/2026): cifra de vidro em todos os estilos.
      gfx_texto_vidro((GfxRect){ nx, ny, nw, nh }, nu.tex, 1.6f, alfa); }
  }
}

// --- THE ROWS OF 06/10: Timeline, Poster with sheet, Palco ----------------------
//
// Owner's request: "3 new gorgeous rows, like a timeline one too, that passes the line with the years animated". Everything here is a rectangle, text in cache and the art the card has
// already requested: no blur, no new texture.
static float  palcoPos[MAX_FIL];
static Uint32 palcoUlt[MAX_FIL];
static struct {
  float de, scrollDe, scrollAlvo, texto;
  int alvo, anterior;
} palcoMov[MAX_FIL];
static float  tempoCol[MAX_FIL], tempoAno[MAX_FIL];
static Uint32 tempoEntraEm[MAX_FIL], tempoUlt[MAX_FIL];
static float dtFil(Uint32 *ult, Uint32 agora) {
  float dt = *ult ? (float)(Uint32)(agora - *ult) / 1000.0f : 0.0f;
  *ult = agora;
  return dt > 0.1f ? 0.1f : dt;
}
// The column the row shows: the focused one, or the remembered one when it does not have focus.
static int colunaDaFileira(int r) {
  int c = foco.fileira == r ? foco.coluna
        : (r < FOCUS_MAX_FILEIRAS ? foco.colunaLembrada[r] : 0);
  if (c >= fileiras[r].n) c = fileiras[r].n - 1;
  return c < 0 ? 0 : c;
}
// PALCO (#205): each card lives in a FIXED slot (passoFil: a neighbour + gap), and the focus grows OVER it, pushing only the two immediate neighbours. The others stay still in their
// slot, only shifted by the same amount to the left or right (clamp of d in -1..1): moving the focus does not drag the whole row (owner, 14/10: "the rows moving together instead of staying still").
// Poster and scroll share the same timed ease-out in palcoPasso.
// The ones on the right also open the sheet's gap (palcoFicha), as on Split.
static float palcoDesloca(float lw, float d) {
  float k = d < -1.0f ? -1.0f : d > 1.0f ? 1.0f : d;
  return k * (lw - lw * NV_PALCO_VIZ) * 0.5f
       + (k > 0.0f ? k * (NV_PALCO_INFO_W + NV_PALCO_INFO_VAO) : 0.0f);
}
static void palcoGeo(int r, int c, float lw, float *cx, float *s) {
  float d = (float)c - palcoPos[r], ad = fabsf(d);
  *s = 1.0f - (1.0f - NV_PALCO_VIZ) * (ad < 1.0f ? ad : 1.0f);
  *cx = homeFileiraX(r, c) + lw * 0.5f + palcoDesloca(lw, d);
}
// The Palco touch only exists under NV_TOUCH_UI. Elsewhere the pair below is compiled only for the layout test (home_layout.c defines NV_TESTE_HOME).
#if defined(NV_TOUCH_UI) || defined(NV_TESTE_HOME)
// RIGHT extension of the compressed Palco row (origin at zero scroll): the last card stops at palcoGeo, not at its slot. The touch reach measured the row in STEPS OF SLOTS and left
// a dead gap at the end of the scroll (review #205). Pure, with no window, so the test can check the touch maths.
static float palcoExtent(int r, int n) {
  float lw = larguraFil(r);
  float d = (float)(n - 1) - palcoPos[r], ad = fabsf(d);
  float sc = 1.0f - (1.0f - NV_PALCO_VIZ) * (ad < 1.0f ? ad : 1.0f);
  return (float)(n - 1) * passoFil(r) + lw * 0.5f + palcoDesloca(lw, d) + lw * sc * 0.5f;
}
// The Palco column whose card falls at position `u` of the row (origin at zero scroll): it inverts palcoGeo. The touch resumed focus by COUNTING SLOTS, and the ring fell on a card beside
// the one the person had centred (review #205). The centres grow with the column, so the nearest one to `u` is the one that counts.
static int palcoColunaEm(int r, float u) {
  float lw = larguraFil(r), melhor = 1e30f;
  int col = 0;
  for (int c = 0; c < fileiras[r].n; c++) {
    float cx = (float)c * passoFil(r) + lw * 0.5f + palcoDesloca(lw, (float)c - palcoPos[r]);
    float dist = fabsf(cx - u);
    if (dist < melhor) { melhor = dist; col = c; }
  }
  return col;
}
#endif // NV_TOUCH_UI || NV_TESTE_HOME
static float palcoProgresso(Uint32 ms) {
  if (anim_politica_reduzida) return 1.0f;
  float t = anim_clamp(((float)ms - NV_PALCO_START_MS) / NV_PALCO_MOVE_MS, 0, 1);
  float u = 1.0f - t;
  return 1.0f - u * u * u * u * u;
}
// Frame-time driven: retargets from the current position, never queues.
static void palcoPasso(int r, Uint32 agora) {
  int alvo = colunaDaFileira(r);
  if (!palcoUlt[r]) {
    palcoMov[r].alvo = palcoMov[r].anterior = alvo;
    palcoMov[r].de = palcoPos[r] = (float)alvo;
    palcoMov[r].scrollDe = palcoMov[r].scrollAlvo = scrollX[r];
    palcoMov[r].texto = 1;
    palcoUlt[r] = agora ? agora : 1;
  } else if (alvo != palcoMov[r].alvo) {
    palcoMov[r].anterior = palcoMov[r].texto >= .5f ? palcoMov[r].alvo : palcoMov[r].anterior;
    palcoMov[r].alvo = alvo;
    palcoMov[r].scrollAlvo = alvoScrollFil(r, alvo, scrollX[r], 0);
    palcoMov[r].de = palcoPos[r];
    palcoMov[r].scrollDe = scrollX[r];
    palcoUlt[r] = agora;
    palcoMov[r].texto = 0;
  }
  Uint32 ms = agora - palcoUlt[r];
  float k = palcoProgresso(ms);
  palcoPos[r] = k >= 1 ? (float)alvo : anim_mistura(palcoMov[r].de, (float)alvo, k);
#ifdef NV_TOUCH_UI
  if (!toqueLivreX[r])
#endif
  {
    // Recheck viewport geometry even when focus stays on the same column.
    palcoMov[r].scrollAlvo = alvoScrollFil(r, alvo, palcoMov[r].scrollAlvo, 0);
    scrollX[r] = k >= 1 ? palcoMov[r].scrollAlvo : anim_mistura(palcoMov[r].scrollDe, palcoMov[r].scrollAlvo, k);
  }
  if (palcoMov[r].alvo == palcoMov[r].anterior || anim_politica_reduzida) palcoMov[r].texto = 1;
  else palcoMov[r].texto = anim_clamp(((float)ms - NV_PALCO_TEXT_DELAY_MS) / NV_PALCO_TEXT_MS, 0, 1);
  if (palcoMov[r].texto >= 1) palcoMov[r].anterior = alvo;
}
// Stage B: panel and light share one continuous, poster-top anchor.
static GfxRect holoPoster;
static int holoTem;
static GfxRect palcoInfoRect(int r, float cardY, float lw, float artH) {
  float cx = homeFileiraX(r, 0) + palcoPos[r] * passoFil(r) + lw * .5f;
  return (GfxRect){cx + lw * .5f + NV_PALCO_INFO_VAO, cardY, NV_PALCO_INFO_W, artH};
}
static void palcoTexto(int r, int c, GfxRect p, float a) {
  const CatItem *it = cat_item_exato(fileiraItemIndice(&fileiras[r], c));
  float x = p.x, y = p.y, ar, ag, ab;
  if (!it || a < .004f) return;
  ajustes_acento(&ar, &ag, &ab);
  if (it->genero[0]) {
    char up[sizeof it->genero * 2];
    idioma_maiusc_em(ajustes_idioma(), up, sizeof up, it->genero);
    TxtLinha g = txt_linha_corta(TXT_CW_META, up, ar * 255, ag * 255, ab * 255, 255, p.w);
    txt_desenhar_alpha(g, x, y, a); y += g.h + 12;
  }
  y += txt_bloco_corta(TXT_TITULO3, it->titulo, 243, 242, 239,
                       x, y, p.w, 52, a, 3) + 16;
  {
    int nota = imdbnota_obter(it->imdb, it->nota, !strcmp(it->tipo, "series"));
    float bw = badge_imdb_largura(nota), gap = it->meta[0] && nota > 0 ? 30 : 0;
    char metaTexto[sizeof it->meta + 4];
    snprintf(metaTexto, sizeof metaTexto, "%s%s", it->meta, gap ? " |" : "");
    TxtLinha meta = txt_linha_corta(TXT_CW_META, metaTexto, 184, 186, 193, 255, p.w - bw - gap);
    txt_desenhar_alpha(meta, x, y, a);
    if (nota > 0) badge_imdb(x + meta.w + gap, y, nota, 0, a);
    y += fmaxf(meta.h, BADGE_H) + 24;
  }
  if (it->sinopse[0]) {
    int lines = (int)((p.y + p.h - y) / 38);
    if (lines > 3) lines = 3;
    if (lines > 0) sinopse_bloco_corta(TXT_DET_SIN, it->sinopse, 214, 218, 228,
                                     x, y, p.w, 38, .95f * a, lines);
  }
}
static void palcoFicha(int r, float cardY, float lw, float artH) {
  GfxRect p = palcoInfoRect(r, cardY, lw, artH);
  if (r == foco.fileira && !focoHero) {
    holoPoster = (GfxRect){p.x - NV_PALCO_INFO_VAO - lw, cardY, lw, artH};
    holoTem = 1;
  }
  int c = colunaDaFileira(r);
  float t = palcoUlt[r] ? palcoMov[r].texto : 1;
  if (palcoMov[r].anterior != c && t < 1)
    palcoTexto(r, palcoMov[r].anterior, p, 1 - t);
  palcoTexto(r, c, p, palcoMov[r].anterior == c ? 1 : t);
}
// The spotlight only lights with the focus ON the Palco row (neither on the highlight nor on another row): outside it the veil goes out and nothing is drawn.
static int holofoteAlvo(void) {
  return !focoHero && foco.fileira >= 0 && foco.fileira < nFileiras &&
         fileiras[foco.fileira].tipo == FILEIRA_PALCO;
}
// SPOTLIGHT (owner, 17/10: "the whole screen dims when it is on stage, as if the light focus were on the film"): ONE full-screen quad (GFX_HOLOFOTE) above the home and the bar, after everything. The ellipse covers poster + sheet and follows palcoPos with the poster's timed curve. Cone and floor pool work with glass off. Light effects disable the decoration; the whole quad drops out in the minimal effects. Cost: one full-screen fill per frame.
static float  holoA;
static Uint32 holoUlt;
static void holofote(Uint32 agora) {
  float alvo = holofoteAlvo() && holoTem ? 1.0f : 0.0f, H = NV_TELA_H, W = NV_TELA_W;
  holoA = anim_mola(holoA, alvo, dtFil(&holoUlt, agora), 12.0f);
  if (alvo == 0.0f && holoA < 0.01f) { holoA = 0.0f; holoTem = 0; return; }
  { GfxRect p = holoPoster;
    float abre = 1.6f;
    float bw = p.w + NV_PALCO_INFO_VAO + NV_PALCO_INFO_W;
    // Clean modes draw only the floor pool, keeping the legacy shader intact.
    int clean = palcoFundoDestino() != PALCO_ATUAL;
    if (clean) gfx_recorte(0, p.y + p.h - H * 0.017f, W, H * 0.07f);
    gfx_rect((GfxRect){ 0, 0, W, H }, 0, clean ? GFX_PALCO_CHAO : GFX_HOLOFOTE,
             p.h * 0.5f * abre / H, (p.x + bw * 0.5f) / W, (p.y + p.h * 0.5f) / H,
             bw * 0.5f * abre / H,
             (p.y + p.h) / H, (p.x + p.w * 0.5f) / W, p.w * 0.55f / H,
             NV_HOLOFOTE_VEU * holoA);
    if (clean) gfx_sem_recorte(); }
  holoTem = 0;
}
void home_holofote_desenhar(Uint32 agora) { TXT_INI(); holofote(agora); TXT_FIM(); }
// POSTER WITH SHEET: the whole plate behind, the text to the right of the poster. The poster is drawn afterwards, by the common path (pintarCartao), at 2:3 width.
static void desenhaFicha(const CatItem *it, float px, float py, float w, float h, float f) {
  float pw = h * 2.0f / 3.0f;
  float y;
  // THE ISLAND BESIDE THE POSTER, in the colour and style of the context menu (owner, 14/10: "make it look like the context menu in colour and style"): the same background, corner and glass as the menu card (ctx_menu_ilha/ilhaCtx), detached from the poster by a gap, and smaller than it, inside the row. Out of focus it stays at the level of the earlier veil (the `a` is low); in focus it lights up fully, like the information extension of the poster's menu.
  GfxRect ilha = { px + pw + NV_FICHA_VAO, py + NV_FICHA_ILHA_DY,
                   w - pw - NV_FICHA_VAO, h - 2.0f * NV_FICHA_ILHA_DY };
  float tx = ilha.x + 34.0f, tw = ilha.w - 68.0f;   // PAD+INSET do ctxinfo
  float a = 0.06f + 0.94f * f;
  ctx_menu_ilha(ilha, NV_FICHA_RAIO, a);
  y = ilha.y + 22.0f;
  if (!it) return;
  { TxtLinha t = txt_linha_corta(TXT_ILHA_NOME, it->titulo, 243, 242, 239, 255, tw);
    txt_desenhar_alpha(t, tx, y, a); y += t.h + 8.0f; }
  if (it->meta[0]) { TxtLinha m = txt_linha_corta(TXT_ILHA_META, it->meta, 243, 242, 239, 255, tw);
                     txt_desenhar_alpha(m, tx, y, 0.78f * a); y += m.h + 4.0f; }
  if (it->genero[0]) { TxtLinha g = txt_linha_corta(TXT_ILHA_GENERO, it->genero, 243, 242, 239, 255, tw);
                       txt_desenhar_alpha(g, tx, y, 0.52f * a); y += g.h + 10.0f; }
  { int nota = imdbnota_obter(it->imdb, it->nota, !strcmp(it->tipo, "series"));
    if (nota > 0) { badge_imdb(tx, y, nota, 0, a); y += BADGE_H + 12.0f; } }
  if (it->sinopse[0]) {
    int linhas = (int)((ilha.y + ilha.h - 20.0f - y) / 28.0f);
    if (linhas > 4) linhas = 4;
    if (linhas > 0) sinopse_bloco(TXT_ILHA_TEXTO, it->sinopse, 243, 242, 239, tx, y, tw, 28.0f, 0.66f * a, linhas);
  }
}
// Casa (2026-12-15): owner, "in the rows of big cards the title cannot be read". The name on the
// big cards (large poster, wide highlight, 4:3, band with title) was ONE line cut with an
// ellipsis, and the logo/name sat in the top part of the base veil, where its ramp is already
// fading: over bright art the white name or logo had almost nothing under it. These helpers
// give the name up to TWO whole lines, bottom-anchored in a box the caller reserves, and
// decide whether a logo can be drawn over a given veil at all.
//
// The height the name takes in up to two lines (`lead` per line). txt_bloco_corta with alpha 0
// only measures, but it measures word by word: the result is kept per (name, style, width),
// the same small hash cache buTituloDuasLinhas uses in Search, so a still row measures nothing.
static float nomeDuasLinhasAltura(TxtEstilo est, const char *s, float larg, float lead) {
  static struct { unsigned h; float larg, lead; int est; float alt; } cache[128];
  unsigned h = 2166136261u;
  int i;
  if (!s || !s[0]) return 0.0f;
  for (const char *q = s; *q; q++) h = (h ^ (unsigned char)*q) * 16777619u;
  i = (int)(h % 128u);
  if (cache[i].h != h || cache[i].larg != larg || cache[i].lead != lead || cache[i].est != (int)est) {
    cache[i].h = h; cache[i].larg = larg; cache[i].lead = lead; cache[i].est = (int)est;
    cache[i].alt = txt_bloco_corta(est, s, 255, 255, 255, 0.0f, 0.0f, larg, lead, 0.0f, 2);
  }
  return cache[i].alt;
}
// Draws the name in up to two lines whose LAST line ends at `base` (each line's texture comes
// from the text cache, nothing is rasterised again while the row is still). Returns the height.
static float nomeDuasLinhas(TxtEstilo est, const char *s, int r, int g, int b,
                            float x, float base, float larg, float lead, float a) {
  float alt = nomeDuasLinhasAltura(est, s, larg, lead);
  if (alt > 0.0f) txt_bloco_corta(est, s, r, g, b, x, base - alt, larg, lead, a, 2);
  return alt;
}
// Casa (2026-12-15): the name UNDER a card (poster label, round avatar, "episode" Continue card): up to two
// whole lines in a block the caller reserves with a FIXED height. The break point is computed once per
// (name, style, width) and kept (same idea as buTituloDuasLinhas in Search); each line is a cached text
// texture, and a second line that still does not fit ends with an ellipsis. `centro` centres each line.
static void nomeQuebra(TxtEstilo est, const char *t, float w, char *l1, size_t n1, char *l2, size_t n2) {
  static struct { unsigned h; float w; int est; size_t corte; } cache[256];
  unsigned h = 2166136261u;
  size_t corte = 0;
  int i;
  for (const char *q = t; *q; q++) h = (h ^ (unsigned char)*q) * 16777619u;
  i = (int)(h % 256u);
  if (cache[i].h == h && cache[i].w == w && cache[i].est == (int)est) corte = cache[i].corte;
  else {
    if ((float)txt_largura(est, t) > w) {
      char tent[256];
      for (size_t k = 0; t[k] && k < sizeof tent - 1; k++) {
        if (t[k] != ' ') continue;
        snprintf(tent, sizeof tent, "%.*s", (int)k, t);
        if ((float)txt_largura(est, tent) <= w) corte = k; else break;
      }
    }
    cache[i].h = h; cache[i].w = w; cache[i].est = (int)est; cache[i].corte = corte;
  }
  if (!corte) { snprintf(l1, n1, "%s", t); l2[0] = 0; return; }
  snprintf(l1, n1, "%.*s", (int)corte, t);
  while (t[corte] == ' ') corte++;
  snprintf(l2, n2, "%s", t + corte);
}
static float nomeAbaixo(TxtEstilo est, float lead, const char *s, int r, int g, int b,
                        float x, float y, float w, int centro, float a) {
  char l1[256], l2[256];
  TxtLinha t1, t2;
  if (!s || !s[0]) return 0.0f;
  nomeQuebra(est, s, w, l1, sizeof l1, l2, sizeof l2);
  t1 = txt_linha_corta(est, l1, r, g, b, 255, w);
  txt_desenhar_alpha(t1, centro ? x + (w - t1.w) * 0.5f : x, y, a);
  if (!l2[0]) return lead;
  t2 = txt_linha_corta(est, l2, r, g, b, 255, w);
  txt_desenhar_alpha(t2, centro ? x + (w - t2.w) * 0.5f : x, y + lead, a);
  return 2.0f * lead;
}
// Can this title logo be drawn over a veil, and how? 0 = no (the caller writes the name in the
// same reserved box instead), 1 = yes, with `*modo` and the tint in `cor` (used by GFX_MARCA).
// `veuClaro` = the veil under it is light (dark ink). Rules, from the measures tex_cache already
// takes on the decode thread (no work per frame beyond a lookup):
//  - dark veil: a dark achromatic mark turns white (the existing rule); a dark COLOURED logo
//    (average luminance < 80) would vanish: single-tone ones turn white too, others give way
//    to the name; anything lighter passes in its own colours.
//  - light veil (light palette, e.g. the yellow posters): a single-tone logo is tinted with the
//    dark ink; a multi-tone one passes only if it is dark enough (<= 110), otherwise the white
//    logo on the light veil is exactly the unreadable case, and the name is written instead.
#define NV_LOGO_VEU_ESCURO_LUM 80
#define NV_LOGO_VEU_CLARO_LUM  110
static int logoSobreVeu(const char *u, int veuClaro, const float tinta[3],
                        GfxModo *modo, float cor[3]) {
  int lum = tex_luminancia(u), mono = tex_logo_tom_unico(u);
  if (!veuClaro) {
    cor[0] = cor[1] = cor[2] = 1.0f;
    if (tex_marca_escura(u)) { *modo = GFX_MARCA; return 1; }
    if (lum >= 0 && lum < NV_LOGO_VEU_ESCURO_LUM) {
      if (mono == 1) { *modo = GFX_MARCA; return 1; }
      return 0;
    }
    *modo = GFX_TEXTO; return 1;
  }
  cor[0] = tinta[0]; cor[1] = tinta[1]; cor[2] = tinta[2];
  if (mono == 1) { *modo = GFX_MARCA; return 1; }
  if (lum >= 0 && lum <= NV_LOGO_VEU_CLARO_LUM) { *modo = GFX_TEXTO; return 1; }
  return 0;
}

// LARGE POSTER (14/10, owner: "the poster just like the large one, the large 3:4. It would have more information. With the overlay instead of black, the predominant colour. The letter would follow the contrast"): the text sheet at the BOTTOM of the 3:4 poster, so "Filme · Gênero · Gênero" with the rating badge and two lines of synopsis, over a veil in the PREDOMINANT COLOUR of the poster instead of black. The colour comes from the palette that the decode thread ALREADY extracts from each artwork (tex_cache; tex_publicar_paleta publishes the portrait's on demand, without decoding again), and the text ink follows the rule that already existed for Cor viva: white when white contrasts more with the fill than the dark ink (corviva_tokens). Without a palette (artwork missing, grey or still on its way) the veil falls back to the black of the open card and the text stays white, the Apple TV overlay.
//
// THREE SIZES (owner: "this row style could have 3 sizes too"): `fator` is the row's own (fil_tipo_fator). Smaller: 1 synopsis line and a smaller indent; the usual one (factor 1, untouched): 2; larger: 3. The veil grows with the lines below the title box (see below).
// Casa (2026-12-15): the title box is FIXED (two lines of the name, or the logo in the same box) and
// the veil is now sized from it: full colour from the base up to just above the box, and only
// above that the ramp to the clear art. Before, the box sat in the upper part of the 58% band,
// where the squared ramp is already at 0.6..0 of its alpha: the logo and the name stood on
// almost raw art (owner, "the title cannot be read"). The box does not depend on the item, the
// logo or its loading, so nothing moves when the logo arrives.
#define NV_POSTER_G_TIT_LEAD  32.0f                       // leading of the two-line name (TXT_CW_TITULO, 28)
#define NV_POSTER_G_TIT_H     (NV_POSTER_G_TIT_LEAD * 2.0f + 4.0f)   // reserved box at factor <= 1
#define NV_POSTER_G_TIT_FOLGA 8.0f                        // full veil this far above the box
#define NV_POSTER_G_RAMPA     0.20f                       // fade above it, fraction of the card height
static void desenhaPosterGrande(const CatItem *ci, const char *caminho,
                                float px, float py, float w, float h,
                                float raio, float a, float fator) {
  CorvivaPaleta p;
  CorvivaTokens tk;
  int tem, tr, tg, tb, sr, sg, sb, linhas = fator < 0.9f ? 1 : fator > 1.1f ? 3 : 2;
  float cr, cg, cb, pad = fator < 0.9f ? 26.0f : 34.0f, veuTopo, veuF, y, yLogo, boxH, cheio, faixa, cheioF;
  // "Mostrar genero no destaque" off: only art and logo, no synopsis and no genre/rating line (owner: Samsung TV, clean interface).
  const int semMeta = !ajustes_hero_genero();
  if (!ci) return;
  if (caminho && caminho[0]) tex_publicar_paleta(caminho);
  tem = caminho && caminho[0] && corviva_paleta(caminho, &p) && p.ok;
  if (tem) { cr = p.acento[0]; cg = p.acento[1]; cb = p.acento[2];
             corviva_tokens(p.acento, &tk); }
  else     { cr = 0.02f; cg = 0.02f; cb = 0.03f; tk.tintaBranca = 1; }
  if (tk.tintaBranca) { tr = 245; tg = 246; tb = 250; sr = 218; sg = 222; sb = 232; }
  else                { tr = 18;  tg = 19;  tb = 22;  sr = 70;  sg = 74;  sb = 84; }
  // Fixed geometry, from the base up: synopsis (1, 2 or 3 lines), meta line, title box.
  y = py + h - pad - 30.0f * (float)linhas;               // top of the synopsis
  yLogo = semMeta ? py + h - pad : y - 46.0f - 18.0f;     // base of the title box
  boxH = NV_POSTER_G_TIT_H * (fator > 1.0f ? fator : 1.0f);
  // Casa (2026-12-15): the veil, from the box. `cheio` = how far up from the base the colour is
  // full; `faixa` = the whole band (full part + ramp), at most the card.
  cheio = (py + h) - (yLogo - boxH - NV_POSTER_G_TIT_FOLGA);
  faixa = cheio + NV_POSTER_G_RAMPA * h;
  if (faixa > h) faixa = h;
  if (cheio > faixa) cheio = faixa;
  veuF = faixa / h;
  cheioF = cheio / faixa;
  if (cheioF > 0.98f) cheioF = 0.98f;
  // The veil: the SAME squared ramp as gfx_veu_base, with the card's corners, in the predominant colour: GFX_BRILHO_TOPO with uPar.y > 0 (full from the base up to uPar.y of the band, zero at its top) in uCor.rgb.
  veuTopo = py + h * (1.0f - veuF);
  { GfxRect v = { px, veuTopo, w, h * veuF };
    gfx_rect(v, 0, GFX_BRILHO_TOPO, 0, 1.0f, cheioF,
             raio / veuF, cr, cg, cb, NV_POSTER_G_VEU_A * a); }
  // Synopsis: 1, 2 or 3 lines anchored to the base of the card.
  if (!semMeta && ci->sinopse[0])
    txt_bloco_corta(TXT_HERO_SIN, ci->sinopse, sr, sg, sb,
                    px + pad, y, w - pad * 2.0f, 30.0f, 0.95f * a, linhas);
  // Meta line: the genre ("Filme · Terror · Suspense") and, beside it, the rating badge, the same chip as on the open card (desenhaFaixaAberta), in the ink.
  y -= 46.0f;
  if (!semMeta && ci->genero[0]) {
    // The badge sits to the right of the genre, INSIDE the card: the genre yields its width to it (and gets ellipsis), instead of pushing the badge outside.
    TxtLinha cl = { 0 };
    float gmMax = w - pad * 2.0f;
    const int comSelo = ajustes_selo_idade() && ci->classificacao[0];   // Casa (2026-12-17)
    if (comSelo) {
      cl = txt_linha(TXT_MINI, ci->classificacao, tr, tg, tb, 255);
      gmMax -= cl.w + 22.0f + 12.0f;
    }
    TxtLinha gm = txt_linha_corta(TXT_CW_META, ci->genero, tr, tg, tb, 255, gmMax);
    txt_desenhar_alpha(gm, px + pad, y, a);
    if (comSelo) {
      float bw = cl.w + 22.0f, ch = 34.0f, cx = px + pad + gm.w + 12.0f;
      float cy = y + (gm.h - ch) * 0.5f;
      float fr = tk.tintaBranca ? 1.0f : 0.0f;
      gfx_cor((GfxRect){ cx, cy, bw, ch }, 0.24f, fr, fr, fr, 0.18f * a);
      gfx_rect((GfxRect){ cx, cy, bw, ch }, 0, GFX_ANEL, 0, 0.006f, 0,
               0.28f, 1, 1, 1, 0.35f * a);
      txt_desenhar_alpha(cl, cx + 11.0f, cy + (ch - cl.h) * 0.5f, a);
    }
  }
  // Logo: the title's logo art (logotitulo), flush with the meta line, inside the reserved box. Without a logo, the name in text IN THE SAME BOX and in the veil's ink.
  // Casa (2026-12-15): the name in up to two whole lines instead of one cut line, and the logo only
  // when it reads over this veil (logoSobreVeu): a white logo on a light palette veil vanished,
  // and a dark logo was turned WHITE even on a light veil. Then the logo takes the dark ink, or
  // gives way to the name.
  {
    const float largT = w - pad * 2.0f;
    const char *uL = logotitulo_url(ci, largT);
    GLuint tl = uL ? tex_obter_logo_larg_qualquer(uL, largT) : 0;
    float asp = tl ? tex_aspecto(uL) : 0.0f;
    GfxModo m = GFX_TEXTO; float cor[3];
    const float tinta[3] = { tr / 255.0f, tg / 255.0f, tb / 255.0f };
    if (tl && asp > 0.01f && logoSobreVeu(uL, !tk.tintaBranca, tinta, &m, cor)) {
      float wL = largT, hL = wL / asp;
      if (hL > boxH) { hL = boxH; wL = hL * asp; }
      gfx_tex_aspect_atual = 0.0f;
      gfx_rect((GfxRect){ px + pad, yLogo - hL, wL, hL }, tl, m,
               0, 0, 0, 0.0f, cor[0], cor[1], cor[2], a);
      gfx_tex_aspect_atual = 0.0f;
    } else if (ci->titulo[0]) {
      nomeDuasLinhas(TXT_CW_TITULO, ci->titulo, tr, tg, tb, px + pad, yLogo - 3.0f,   // Casa (2026-12-15): same texture-edge offset as the other two calls
                     largT, NV_POSTER_G_TIT_LEAD, a);
    }
  }
}

// TIMELINE: the band of years under the posters.
//  - the line DRAWS itself from left to right when the row enters;
//  - the stretch up to the focused card lights in the accent and moves with the focus;
//  - one node per poster, the year below only when it changes, a tick at the decade change; the focused year grows into a pill;
//  - in the header, beside the counter, the focus year COUNTS up to the new one ("the years passing"), in the accent.
static void desenhaLinhaTempo(int r, float topoFil, float top, float passo, float lw, Uint32 agora) {
  const Fileira *fl = &fileiras[r];
  float dt = dtFil(&tempoUlt[r], agora), ar, ag, ab, x0, xN, yl = top + 26.0f, prog, xCab;
  int c, alvo = colunaDaFileira(r), focada = foco.fileira == r && !focoHero, anoAnt = -1;
  if (fl->n < 1) return;
  if (!tempoEntraEm[r]) { tempoEntraEm[r] = agora ? agora : 1; tempoCol[r] = 0.0f; }
  prog = anim_clamp((float)(Uint32)(agora - tempoEntraEm[r]) / 900.0f, 0.0f, 1.0f);
  prog = 1.0f - (1.0f - prog) * (1.0f - prog) * (1.0f - prog);
  tempoCol[r] = anim_mola(tempoCol[r], (float)alvo, dt, NV_MOLA_FOCO);
  ajustes_acento(&ar, &ag, &ab);
#define XCOL(k) (homeConteudoX() + (k) * passo - scrollX[r] + lw * 0.5f + bordaX(r))
  x0 = XCOL(0.0f); xN = XCOL((float)(fl->n - 1));
  if (fl->n == 1) xN = x0 + lw;
  { float xf = x0 + (xN - x0) * prog;
    gfx_cor((GfxRect){ x0, yl - 1.0f, xf - x0, 2.0f }, 0.5f, 1, 1, 1, 0.22f);
    xCab = XCOL(tempoCol[r]);
    if (xCab > xf) xCab = xf;
    gfx_cor((GfxRect){ x0, yl - 2.0f, xCab - x0, 4.0f }, 0.5f, ar, ag, ab, focada ? 0.95f : 0.55f);
    for (c = 0; c < fl->n; c++) {
      const CatItem *it = cat_item_exato(fileiraItemIndice(fl, c));
      float x = XCOL((float)c), d;
      int ano = it ? nv_ano_meta(it->meta) : 0, esta = c == alvo && focada;
      if (x > xf + 1.0f || x < -60.0f || x > NV_TELA_W + 60.0f) { anoAnt = ano; continue; }
      if (c && ano && anoAnt > 0 && ano / 10 != anoAnt / 10)
        gfx_cor((GfxRect){ x - passo * 0.5f - 1.0f, yl - 12.0f, 2.0f, 24.0f }, 0, 1, 1, 1, 0.30f);
      d = esta ? 18.0f : 10.0f;
      if ((float)c <= tempoCol[r] + 0.01f) gfx_cor((GfxRect){ x - d * 0.5f, yl - d * 0.5f, d, d }, 0.5f, ar, ag, ab, 1.0f);
      else gfx_cor((GfxRect){ x - d * 0.5f, yl - d * 0.5f, d, d }, 0.5f, 0.55f, 0.57f, 0.62f, 1.0f);
      if (esta) gfx_rect((GfxRect){ x - 18.0f, yl - 18.0f, 36.0f, 36.0f }, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f);
      if (ano && (ano != anoAnt || esta)) {
        char s[8]; snprintf(s, sizeof s, "%d", ano);
        if (esta) {
          int tf = ajustes_tinta_foco();
          TxtLinha t = txt_linha(TXT_HERO_META, s, tf, tf, tf, 255);
          GfxRect p = { x - t.w * 0.5f - 14.0f, yl + 16.0f, t.w + 28.0f, t.h + 8.0f };
          gfx_cor(p, 0.5f, ar, ag, ab, 1.0f);
          txt_desenhar(t, p.x + 14.0f, p.y + 4.0f);
        } else {
          TxtLinha t = txt_linha(TXT_CAPTION, s, 170, 176, 188, 255);
          txt_desenhar(t, x - t.w * 0.5f, yl + 18.0f);
        }
      }
      anoAnt = ano;
    } }
#undef XCOL
  // THE COUNTER: the focus year, counting from one year to the other on the spring.
  { const CatItem *it = cat_item_exato(fileiraItemIndice(fl, alvo));
    int ano = it ? nv_ano_meta(it->meta) : 0;
    if (ano) {
      char s[8]; TxtLinha t;
      if (tempoAno[r] < 1000.0f) tempoAno[r] = (float)ano;
      tempoAno[r] = anim_mola(tempoAno[r], (float)ano, dt, NV_MOLA_FOCO * 0.6f);
      snprintf(s, sizeof s, "%d", (int)(tempoAno[r] + 0.5f));
      t = txt_linha(TXT_ROW_TITULO, s, (int)(ar * 255), (int)(ag * 255), (int)(ab * 255), 255);
      if (focada) txt_desenhar(t, NV_TELA_W - ANC(NV_HOME_SAFE_RIGHT) - 150.0f - t.w, topoFil);
    } }
}

// The stack of the stacked ranking: up to six posters in one card. `s` is the preview scale (1 in the row).
static void desenhaPilha(const Fileira *f, int coluna, int stackN, float px, float py, float h, float s) {
  // Compact phone rows reduce the artwork offsets along with the target.
  // The preview already supplies its scale; default/large rows retain it.
  if (telefoneui_ativo()) s = fminf(s, h / alturaDe(FILEIRA_TOP10));
  // No background plate: the stacked posters already form the card.
  s *= gfx_poster_k();   // a pilha e arte: mantem o tamanho real na escala de texto
  int count=stackN<6?stackN:6;
  for(int k=0;k<count;k++) {
    const CatItem *it=cat_item_exato(fileiraItemIndice(f, coluna + k));if(!it)continue;
    GfxRect pr={px+(20+k*78)*s,py+18*s,178*s,h-72*s};
    const char *pa=arte_por_formato(it,0);
    GLuint tx=pa?tex_obter_larg(pa,178*s):0;
    if(tx){gfx_tex_aspect_atual=tex_aspecto(pa);gfx_rect(pr,tx,GFX_CARD,0,0,0,.055f,1,1,1,1);gfx_tex_aspect_atual=0;}
    // Casa (2026-12-18): still loading is not unavailable: the waiting colour, no "unavailable" and no name.
    else if(pa&&!tex_falhou(pa))desenhaCarregando(pr,.055f,it,pa);
    else desenhaArteAusente(pr,.055f,it,1);
  }
  // The number is the row's (issue #201): "primeiros 10" lied when Itens por fileira was 12, 18 or 24.
  { char rot[96];
    snprintf(rot,sizeof rot,i18n("Ranking   ·   Explorar os %d primeiros"),stackN);
    txt_desenhar(txt_linha(TXT_CAPTION,rot,242,235,248,255),px+24*s,py+h-42*s); }
}

// The card's art (or the skeleton / "Arte indisponivel" without it). `varre` is the focus light sweep; 0 outside the focused card.
// 1 while pintarCartao draws the art OVER the trailer (No card): the opaque skeleton below would cover the hole.
static int arteSobreTrailer;
static int arteCobrir;   // see CartaoFoco.cobrir
// Casa (2026-12-12): 1 while the landscape fades in OVER the portrait already painted: the opaque
// skeleton below the fading art hid it, and the card flashed grey on opening and closing.
static int arteSobreBase;
static void desenhaArteCard(GfxRect card, TipoFileira tipo, const char *caminho, GLuint t,
                            const CatItem *cItem, float f, float raio, float aArte,
                            float varre) {
  if (t && home_proximo_desfocar(cItem, caminho)) t = gfx_desfocado(t, caminho);
  if (t) {
    // NO OSCILLATING PARALLAX on the focused card.
    //
    // There was a sin/cos of the clock shifting the art of the focused card in focus forever, a "breathing" tvOS style. The REFERENCE does NOT have that, and the proof is direct: the device's screenrecord only writes a frame when something changes on the screen, and after the navigation settled it stayed 1.8 s and 2.4 s WITHOUT EMITTING A SINGLE FRAME, in two different recordings. Truly still screen, not "almost".
    //
    // Besides not existing there, it was the worst kind of animation for this GPU: it forced the whole row to be redrawn in every frame, forever, and the dominant cost here is fill rate.
    // The 4:3 variant must fill the whole frame. GFX_CARD has a contain fallback for posters served by landscape catalogues; here the shape was already chosen as editorial, so the cover crop is intentional and is limited to this option.
    // "RETOMAR AGORA" (680x178, ~3.8:1) TOO: the contain fallback of GFX_CARD triggered with the frame 25% outside the art, and any art (16:9 background or poster) stayed in the middle of the card with grey bands at the sides (owner, 03/10: "need a cropped image that fills everything").
    gfx_card_forcar_cover_atual = (tipo == FILEIRA_DESTAQUE_QUADRADO ||
                                   tipo == FILEIRA_RETORNO ||
                                   tipo == FILEIRA_HEROI ||
                                   tipo == FILEIRA_POSTER_GRANDE || arteCobrir) ? 1.0f : 0.0f;
    if (arteCobrir) gfx_card_forcar_cover_atual = 1.6f;   // Casa (2026-12-12): the faces, not the middle
    gfx_tex_aspect_atual = tex_aspecto(caminho);
    // The skeleton stays underneath only while the art fades: a drawing the size of the card for ~220 ms, and then none.
    if (aArte < 0.999f && !arteSobreTrailer && !arteSobreBase) {
      float rgb[3];
      corDeEspera(caminho, rgb);
      gfx_cor(card, raio, rgb[0], rgb[1], rgb[2], 1.0f);
    }
    // Casa (2026-12-18): first sight keeps the colour for the next wait. Only once the art has settled: read
    // mid-fade it would turn the base under the fading art from grey to the tint for the rest of that fade.
    if (aArte >= 0.999f) cartazcor_ver(caminho);
    gfx_varre_atual = varre;
    gfx_rect(card, t, GFX_CARD, f, 0.0f, 0.0f,
             raio, 0, 0, 0, aArte);
    // A settled, opaque poster: the deferred background does not need to be painted under it (gfx_mascara_opaca; no-op outside the regime).
    if (aArte >= 0.999f) gfx_mascara_opaca(card, raio * card.h);
    gfx_varre_atual = 0.0f;
    gfx_tex_aspect_atual = 0.0f;
    gfx_card_forcar_cover_atual = 0.0f;
  } else {
    // CARD WITHOUT ART: a SOLID, visible surface, not the void.
    //
    // Here it was #242429 (0.14,0.14,0.16), MEASURED against the background there was then, #252629: a difference of (1,2,0), contrast 1.0:1. The card existed and was literally invisible, and that was the origin of the complaint "not all the posters appear". They did appear, in the exact tone of the background, and the only sign was the focus ring around an empty rectangle, which reads as BROKEN, not as loading.
    //
    // The reference uses #2C2C2C over #0D0D0D: luminance ~22x that of the background, impossible not to see.
    //
    // LOADING IS NOT UNAVAILABLE. While the cache has not said the art failed, the card shows the skeleton with the light passing and the name; "Arte indisponivel" is for when it really does not come.
    if (caminho && !tex_falhou(caminho)) desenhaCarregando(card, raio, cItem, caminho);
    else desenhaArteAusente(card, raio, cItem, 1.0f);
  }
}

// The veil of the landscape poster's caption: 1 is the fraction in `fVeu` if this card takes it (the same conditions as desenhaRotuloCard, which draws it). Separated so that the row loop knows the veil BEFORE the art (veusDoCard).
static int veuRotulo(const CatItem *cItem, TipoFileira tipo, int deitado, float *fVeu) {
  if (tipo == FILEIRA_CONTINUE || tipo == FILEIRA_RETORNO || editorial(tipo) ||
      !(ajustes_rotulos_poster() || tipo == FILEIRA_LARGA) || !cItem ||
      !deitado || !cItem->titulo[0]) return 0;
  *fVeu = tipo == FILEIRA_LARGA ? NV_DIN_LARGA_VEU : NV_LAND_VEU;
  return 1;
}
#define NV_ROTULO_VEU_A 0.86f

// THE BASE VEILS GO INSIDE THE ART (gfx.h, gfx_veu_card_atual). Photos from the owner (01/10/2026): "the row card has the overlay hanging over the bottom edge a little". MEASURED in homelayouts_shot: the art and the veil, each with its own edge coverage, at the edge pixel left the art with less than half of the veil. The last line of the card came out LIGHTER than the one above (45 against 37 on an open card over background 6), a thread of the art beneath the veil, which on the TV (720p stretched to the panel) becomes a line. With the veil in the same fragment the art is darkened as a whole, and only then is the edge cut. The conditions are those of whoever draws each caption; gfx_veu_base skips only the veil that is here.
// `comCw`: the card carries the content of continuar_desenhar (only the home loop).
static void veusDoCard(const CatItem *cItem, TipoFileira tipo, int deitado, float abre,
                       int comCw) {
  float fVeu;
  if (veuRotulo(cItem, tipo, deitado, &fVeu)) gfx_veu_card_por(fVeu, NV_ROTULO_VEU_A);
  // Casa (2026-12-18): Opera writes nothing on the card (continuar_desenhar), so the tall veil for the
  // name and episode would only darken the poster; a short one keeps the glass strip readable.
  if (comCw && tipo == FILEIRA_CONTINUE && ajustes_home_opera() && cItem)
    gfx_veu_card_por(0.16f, 0.45f);
  else if (comCw && (tipo == FILEIRA_CONTINUE || tipo == FILEIRA_RETORNO) && cItem)
    gfx_veu_card_por(NV_CW_VEU_F, NV_CW_VEU_A);
  if (abre > 0.01f && cItem) gfx_veu_card_por(NV_ABERTA_VEU_F, NV_ABERTA_VEU_A * abre);
  if (editorial(tipo)) gfx_veu_card_por(veuEditorialF(tipo), NV_EDITORIAL_VEU_A);
}

// The poster's caption (inside the landscape card, below the upright poster).
// Casa (2026-12-15): `grande` = the row's posters are big (rotuloGrande): larger body for the name below.
// Casa (2026-12-18): the one-line name of "Titles under the posters" (Nuviofy home), centred under the card,
// cut with an ellipsis on the width `wCorte`; `alfa` lets the Focused value fade it in and out with the focus.
// `pe` is the foot of the card AT REST, so the name never slides down while the focused card swells.
// The callers pass a width that does not move with the animation (the card at rest, or the card's FINAL width),
// so the cut never changes while the card grows: only the centre follows the card.
// `wLongo`/`mistura`: the name dissolves from the cut at rest to the long one as the card opens (`abre`); the long
// one stands centred under the OPEN card from its first frame (the left edge never moves while the card opens), so
// it never slides and never hangs out of a card still narrow. A name that fits in both is drawn once, following
// the card's centre, so it does not dim halfway through the dissolve.
static void desenhaNomeMisto(const CatItem *cItem, float px, float pe, float w, float wCorte, float wLongo,
                             float mistura, float alfa) {
  TxtLinha tn, tl;
  alfa = anim_clamp(alfa, 0.0f, 1.0f);
  mistura = anim_clamp(mistura, 0.0f, 1.0f);
  if (!cItem || !cItem->titulo[0] || alfa <= 0.004f) return;
  tn = txt_linha_corta(TXT_BODY, cItem->titulo, 245, 246, 250, 255, wCorte - NV_POSTER_COPY_PADX * 2.0f);
  if (mistura > 0.004f) {
    tl = txt_linha_corta(TXT_BODY, cItem->titulo, 245, 246, 250, 255, wLongo - NV_POSTER_COPY_PADX * 2.0f);
    if (tl.w != tn.w) {
      txt_desenhar_alpha(tl, px + (wLongo - tl.w) * 0.5f, pe + NV_POSTER_COPY_PADT, 0.98f * alfa * mistura);
      alfa *= 1.0f - mistura;
      if (alfa <= 0.004f) return;
    }
  }
  txt_desenhar_alpha(tn, px + (w - tn.w) * 0.5f, pe + NV_POSTER_COPY_PADT, 0.98f * alfa);
}
static void desenhaNomeUmaLinha(const CatItem *cItem, float px, float pe, float w, float wCorte, float alfa) {
  desenhaNomeMisto(cItem, px, pe, w, wCorte, wCorte, 0.0f, alfa);
}
// Casa (2026-12-18): the width the card in row `r` reaches when open: 16:9 where the row opens its focused poster
// (never on the phone held upright, home_atualizar), else the poster with the focus growth. On the TV the Focused
// value cut the name at the width at rest ("Le nuove…" under a card more than 600 px wide).
static float larguraFocoFinal(int r, TipoFileira tipo) {
  const float esc = 1.0f + escalaDe(tipo);
  if (ajustes_expandir_poster() && podeExpandir(r) && !homeRetratoTelefone())
    return alturaFil(r) * esc * NV_EXP_ASPECTO;
  return larguraFil(r) * esc;
}
static void desenhaRotuloCard(const CatItem *cItem, TipoFileira tipo, int deitado,
                              int rotuloFora, float px, float py, float w, float h,
                              float raio, int grande, float wRep) {
  if (nuvTitulosPosteres(tipo) && !deitado) return;   // Casa (2026-12-18): desenhaNomeUmaLinha, from the callers
  if (tipo != FILEIRA_CONTINUE && tipo != FILEIRA_RETORNO && !editorial(tipo) &&
      (ajustes_rotulos_poster() || tipo == FILEIRA_LARGA || tipo == FILEIRA_HEROI_DIVIDIDO) && cItem) {
    const char *nome = cItem->titulo[0] ? cItem->titulo : NULL;
    const char *sub  = cItem->genero[0] ? cItem->genero : NULL;
    if (deitado && nome) {
      // VERTICAL-ONLY VEIL, which reaches ZERO at the top of the rectangle. It was GFX_VEU (base + LEFT): the left ramp already worth 0.78 at the top of the rectangle, and what showed was a dark plate with a rounded corner in the middle of the art, a hard step with a corner. The radius is converted to the height of THIS rectangle (the shader measures the radius by the height), otherwise the bottom corner of the veil closes tighter than the poster's and the dark leaks through the curve. Same rectangle, same fill as before.
      // gfx_veu_base is the same rectangle, the same radius and the same fill; with the art on screen it already came out inside it (veusDoCard), and here it does not repeat.
      const int larga = tipo == FILEIRA_LARGA;
      const float fVeu = larga ? NV_DIN_LARGA_VEU : NV_LAND_VEU;
      gfx_veu_base((GfxRect){ px, py, w, h }, raio, fVeu, NV_ROTULO_VEU_A);
      float maxW = w * NV_LAND_COPY_MAXW;
      float bx = px + (larga ? NV_DIN_LARGA_PAD : NV_LAND_COPY_PAD);
      float base = larga ? NV_DIN_LARGA_PAD - 4.0f : NV_LAND_COPY_BASE;
      // The Dinamica band is a sofa-READING card: the name in the button body (25) and the bottom line in caption (21), not the 22/15 of the Moderna's landscape poster, which comes from the web.
      // Casa (2026-12-15): on the band ("Band with title", the one row whose cards exist to carry the
      // name) a long name was cut after two words. Up to two whole lines across the card's width,
      // standing on the genre line; the band's veil is taller for them (NV_DIN_LARGA_VEU).
      if (larga) {
        const float maxL = w - NV_DIN_LARGA_PAD * 2.0f, lead = 28.0f;
        float pe = py + h - base;
        if (sub) {
          TxtLinha ts = txt_linha_corta(TXT_CAPTION2, sub, 200, 202, 210, 255, maxL);
          txt_desenhar_alpha(ts, bx, pe - ts.h, 0.85f);
          pe -= ts.h + 2.0f;
        }
        // The line box is ~3 px taller than the leading: the foot of the last line lands on `pe`.
        nomeDuasLinhas(TXT_BODY, nome, 245, 246, 250, bx, pe - 3.0f, maxL, lead, 0.98f);
        return;
      }
      TxtLinha tn = txt_linha_corta(TXT_CAPTION, nome, 245, 246, 250, 255, maxW);
      if (sub) {
        TxtLinha ts = txt_linha_corta(TXT_MINI, sub, 200, 202, 210, 255, maxW);
        txt_desenhar_alpha(ts, bx, py + h - base - ts.h, 0.85f);
        txt_desenhar_alpha(tn, bx, py + h - base - ts.h - 4.0f - tn.h, 0.98f);
      } else {
        txt_desenhar_alpha(tn, bx, py + h - base - tn.h, 0.98f);
      }
    } else if (tipo == FILEIRA_HEROI_DIVIDIDO) {
      char l[64]; const char *e = strstr(cItem->meta, " \xc2\xb7 ");
      int nota = imdbnota_obter(cItem->imdb, cItem->nota, !strcmp(cItem->tipo, "series"));
      size_t n = e ? (size_t)(e - cItem->meta) : strlen(cItem->meta);
      if (n > 12) n = 12;
      snprintf(l, sizeof l, "%.*s%s", (int)n, cItem->meta, n && nota > 0 ? " · " : "");
      float bw = badge_imdb_largura(nota), by = py + h + 18.0f;
      TxtLinha year = txt_linha_corta(TXT_CAPTION2, l, 218,222,232,255, fmaxf(0, w - bw - 8));
      float bh = fmaxf(34.0f, year.h);
      if (l[0]) txt_desenhar(year, px, by + (bh - year.h) * 0.5f);
      if (nota > 0 && bw <= w)
        badge_imdb(px + (l[0] ? year.w + 8 : 0), by + (bh - BADGE_H) * 0.5f, nota, 0, 1);
    } else if (rotuloFora && nome) {
      // Casa (2026-12-15): break and width are computed on the width AT REST (wRep), so the name keeps
      // the same lines while the focused card swells or opens; the block stays centred under the card.
      float bx = px + (w - wRep) * 0.5f + NV_POSTER_COPY_PADX;
      float by = py + h + NV_POSTER_COPY_PADT;
      float maxW = wRep - NV_POSTER_COPY_PADX * 2.0f;
      // 16/500 e 13/400 rgba(255,255,255,.7) — os corpos de
      // .home-poster-title e .home-poster-subtitle.
      // Casa (2026-12-15): the name in up to two whole lines, medium weight (it was one line of 21/400 cut
      // with an ellipsis, "a normal font under the card"), 25 on big posters. The genre follows the name,
      // always inside the block alturaTotalFil reserves for two lines (NV_POSTER_COPY_H / _H_G).
      const TxtEstilo est = grande ? TXT_BODY : TXT_HERO_META;
      const float lead = grande ? NV_POSTER_COPY_LEAD_G : NV_POSTER_COPY_LEAD;
      nomeAbaixo(est, lead, nome, 245, 246, 250, bx, by, maxW, 0, 0.98f);
      if (sub) {
        // Casa (2026-12-15): the type/genre line in 18/500 (was 15 bold, too small from the sofa).
        TxtLinha ts = txt_linha_corta(TXT_G18M, sub, 255, 255, 255, 255, maxW);
        // Casa (2026-12-15): anchored at the foot of the two-line block, so the baselines of neighbouring
        // cards line up whether the name takes one line or two.
        txt_desenhar_alpha(ts, bx, by + 2.0f * lead + 2.0f, 0.72f);
      }
    }
  }
}

// The small number of the open stacked ranking, over the corner of the poster.
static void desenhaRankPequeno(int pos, float px, float py, float h) {
  char rank[8];snprintf(rank,sizeof rank,"%d",pos);
  TxtLinha number=txt_linha(TXT_RANK,rank,240,241,245,255);
  TxtLinha ink=txt_linha(TXT_RANK,rank,16,17,20,255);
  float nx=px-12,ny=py+h-number.h-8;
  for(int dx=-2;dx<=2;dx+=2)for(int dy=-2;dy<=2;dy+=2)
    txt_desenhar(number,nx+dx,ny+dy);
  txt_desenhar(ink,nx,ny);
}

// What the editorial card (highlight, collection, service, 4:3) carries INSIDE the art: veil at the base, logo or name, genre, rating.
static void desenhaEditorialCard(const CatItem *cItem, TipoFileira tipo, float px, float py,
                                 float w, float h, float raio) {
  // Base and not the whole card: logo, name and genre live in the bottom third. The whole GFX_VEU was 1.18 screen on "AI for you", and the C9 standing on it ran at 48 fps; without it, 60 (29/09).
  gfx_veu_base((GfxRect){ px, py, w, h }, raio, veuEditorialF(tipo), NV_EDITORIAL_VEU_A);


  // Title logo, as on the device: each production has its own typography, and writing the name with the interface font erases that.
  const CatItem *ci = cItem;
  const char *urlCl = ci ? artehero_logo_sessao_larg(ci, w * .65f) : NULL;
  GLuint tlogo = urlCl ? tex_obter_logo_larg(urlCl, w * .65f) : 0;
  // No data, no text: not the demonstration list that used to be here, which stamped the name and genre of another title on the card.
  const char *nome   = (ci && ci->titulo[0]) ? ci->titulo : NULL;
  // "Mostrar genero no destaque" off: only art and logo on the HIGHLIGHT. The whole bottom line (genre, IMDb, rating) goes. The COLLECTION/SERVICE/SOCIAL rows are not highlights and stay as they are.
  const int semMeta = (tipo == FILEIRA_DESTAQUE || tipo == FILEIRA_DESTAQUE_QUADRADO)
                    && !ajustes_hero_genero();
  const char *genero = semMeta ? NULL
                      : (ci && ci->genero[0]) ? ci->genero
                      : ci ? i18n(!strcmp(ci->tipo, "series") ? "Série" : "Filme") : NULL;
  TxtLinha tg = genero
              ? txt_linha_corta(TXT_HERO_META, genero, 226, 228, 233, 255, w - 64)
              : (TxtLinha){ 0, 0, 0 };

  float pad = (tipo == FILEIRA_DESTAQUE || tipo == FILEIRA_DESTAQUE_QUADRADO)
            ? 28.0f : 22.0f;
  float base = py + h - pad;
  float yMeta = base - tg.h;
  float hTit;
  // PADRAO AND DINAMICA FOLLOW THE ORIGINAL NUVIO HOME (owner's capture, 29/09): the title logo BIG in the bottom corner (~28% of the card's height, against the Moderna's 22%) and, without a logo, the name in title Bold, not in the body of the Continue card. The Moderna stays as it was (byte-by-byte baseline of homelayouts_shot).
  const int orig = layoutHome() != HOME_LAYOUT_MODERNA && tipo == FILEIRA_DESTAQUE;
  // Casa (2026-12-15): the logo only when it reads over the dark veil (logoSobreVeu: a dark
  // coloured logo vanished on it); otherwise the name, in the same place.
  GfxModo mLogo = GFX_TEXTO; float corLogo[3];
  { static const float branco[3] = { 1.0f, 1.0f, 1.0f };
    if (tlogo && !logoSobreVeu(urlCl, 0, branco, &mLogo, corLogo)) tlogo = 0; }
  if (tlogo) {
    float ap = tex_aspecto(urlCl);
    if (ap <= 0.0f) ap = 4.0f;
    hTit = h * (orig ? .28f : .22f);
    float wTit = hTit * ap, maxW = w * (orig ? .55f : .65f);
    if (wTit > maxW) { wTit = maxW; hTit = wTit / ap; }
    GfxRect rl = { px + pad, yMeta - hTit - 10.0f, wTit, hTit };
    gfx_tex_aspect_atual = 0.0f;
    gfx_rect(rl, tlogo, mLogo, 0, 0, 0, 0.0f, corLogo[0], corLogo[1], corLogo[2], 1.0f);
  } else if (nome) {
    const TxtEstilo est = orig ? TXT_TITULO3 : TXT_CW_TITULO;
    const float gap = orig ? 6.0f : 10.0f;
    if (!editorialGrande(tipo) || (float)txt_largura(est, nome) <= w - pad * 2) {
      TxtLinha tn = txt_linha_corta(est, nome, 245, 246, 249, 255, w - pad*2);
      hTit = (float)tn.h;
      txt_desenhar(tn, px + pad, yMeta - hTit - gap);
    } else {
      // Casa (2026-12-15): on the big cards a name that does not fit is no longer cut after a few
      // words: two whole lines, standing on the same base, inside the logo's box (28% / 22% of
      // the card). The 48 px title would not fit two lines there: the long name goes to 36 Bold.
      const TxtEstilo est2 = orig ? TXT_V2_36B : TXT_CW_TITULO;
      const float lead = orig ? 40.0f : 32.0f;
      // The line box is a few px taller than the leading: -3 puts its foot where the single line's is.
      hTit = nomeDuasLinhas(est2, nome, 245, 246, 249, px + pad, yMeta - gap - 3.0f,
                            w - pad * 2, lead, 1.0f);
    }
  } else {
    hTit = 0.0f;
  }
  if (genero) txt_desenhar(tg, px + pad, yMeta);

  // THE BOTTOM LINE OF THE ORIGINAL HOME is "type · genre · rating": the rating comes with the IMDb badge that the app uses on every screen (hero, Continue card, open card band), and not with a loose star, one vocabulary for rating. With the badge, the age rating leaves the line (the reference does not have it); without a rating attributable to IMDb (no ID, or `tmdb:` without a verified IMDb link), the age rating comes back as before.
  int notaFeita = 0;
  int imdbRating = orig && ci && !semMeta ? imdbnota_obter(ci->imdb, ci->nota, !strcmp(ci->tipo,"series")) : 0;
  if (imdbRating > 0) {
    float bx = px + pad + tg.w + (genero ? 14.0f : 0.0f);
    if (bx + badge_imdb_largura(imdbRating) < px + w - pad) {
      badge_imdb(bx, yMeta + (tg.h - BADGE_H) * 0.5f, imdbRating, 0, 1.0f);
      notaFeita = 1;
    }
  }

  // Red age badge, to the right of the genre line. ONLY WITH A VALUE: the "16" fallback that was here stamped an age rating on every card without a classification, and the red badge looks like an official warning. It is the same defect as the "14" hard-coded in descoberta.c, but on the home.
  if (!notaFeita && !semMeta && ci && ci->classificacao[0] && ajustes_selo_idade() && tg.w + BADGE_H + 24.0f < w - pad*2) {
    char clas[8];
    snprintf(clas, sizeof clas, "%s%s", (ci->classificacao[0] >= '0' && ci->classificacao[0] <= '9') ? "A" : "", ci->classificacao);
    { float bx = px + pad + tg.w + (genero ? 14.0f : 0.0f);
      badge_desenhar(bx, yMeta + (tg.h - BADGE_H) * 0.5f, clas,
                     BADGE_NEUTRO, 0.95f); }
  }
}

// --- FORWARDS OF THE HERO AND ROUND CARD ----------------------------------

static void desenhaHeroiCard(const CatItem *ci, int completo, const char *texto,
                             const char *caminho, GLuint t, float aArte,
                             float px, float py, float w, float h, float raio,
                             float f, float varre);   // the card of the Hero row (#205)
static void desenhaRedonda(const CatItem *ci, GLuint t, const char *caminho,
                           float px, float py, float d, float f, float dRep);

// --- COLLECTION SHOWCASE (vertudo.c) -------------------------------------------
//
// The "Vitrine" display of a collection is the Home in miniature: highlight at the top and rows below. Its items are NOT in the global catalogue (they came from the page that only the collection read), so the Home pieces that depended on a catalogue index gain here a door that receives the CatItem directly. Nothing new is drawn: it is the same highlight art (arte_hero_do_item), the same text block (desenhaCopiaHero) and the same row poster (desenhaArteCard, veusDoCard, desenhaRotuloCard).
// The highlight follows the Home's layout (Moderna, Padrao, Dinamica), still: the Showcase does not scroll the highlight, the rows are what rise beneath it. On the phone the Moderna stays (the compact form of the others depends on scrolling).
int home_vitrine_layout(void) {
  return homeRetratoTelefone() || heroCompactoTelefone() ? HOME_LAYOUT_MODERNA : layoutHome();
}
// Top of the first row's title; `filH` = height of a whole row. Padrao: flush with the banner, as on Home. Dinamica: the focused row at the foot of the screen, under the whole art (Home's with the focus on the highlight).
float home_vitrine_topo(float filH) {
  switch (home_vitrine_layout()) {
    case HOME_LAYOUT_PADRAO:   return NV_PAD_TOPO_FIL;
    case HOME_LAYOUT_DINAMICA: return NV_TELA_H - filH;
    default:                   return ANC(NV_SHELF_TOP);
  }
}
void home_vitrine_medida(float *w, float *h, float *passo, float *rotH, int redonda) {
  TipoFileira tipo = redonda ? FILEIRA_REDONDA : FILEIRA_NORMAL;
  *w = larguraDe(tipo); *h = alturaDe(tipo);
  *passo = *w + gapDe(tipo);
  *rotH = !temRotulo(tipo) ? 0.0f : nuvTitulosPosteres(tipo) ? NV_NUV_TIT_H : NV_POSTER_COPY_H;   // Casa (2026-12-18)
}
// 1 when the item's highlight art is already decoded (and it asks for the decode).
int home_vitrine_arte_pronta(const CatItem *ci) {
  const char *a = ci ? arte_hero_do_item(ci) : NULL;
  return !a || !a[0] || tex_obter_hero(a) != 0 || tex_falhou(a);
}
// The highlight's art at full screen (the same layer as the Home Moderna with the full background). 1 if it drew.
int home_vitrine_arte(const CatItem *ci, float alfa) {
  const char *a = ci ? arte_hero_do_item(ci) : NULL;
  int lay = home_vitrine_layout();
  GfxRect r = { 0, 0, NV_TELA_W, ANC(NV_HERO_CHEIO_H) };
  if (!a || !a[0] || alfa <= 0.004f) return 0;
  if (lay == HOME_LAYOUT_MODERNA) return desenhaArteHero(r, GFX_HERO_CHEIO, ci, a, alfa, 0.0f);
  if (lay == HOME_LAYOUT_PADRAO) r = (GfxRect){ 0, ANC(NV_PAD_BANNER_Y), NV_TELA_W, ANC(NV_PAD_BANNER_H) };
  else r.h = ANC(NV_DIN_ARTE_H);
  heroVeuLayout(lay, r.h);
  return desenhaArteHero(r, GFX_VITRINE, ci, a, alfa, 0.0f);
}
// Logo, meta, badges and synopsis of the title, anchored above the rows. `topo` = home_vitrine_topo; the block uses the logo and the layout width and never rises beyond `teto` (the end of the collection header). Returns the top of the block.
// No button on the Showcase: the logo does not reserve its slot.
float home_vitrine_texto(const CatItem *ci, float topo, float teto, float alfa) {
  int lay = home_vitrine_layout();
  float base = topo - NV_HERO_COPY_GAP - 24.0f;
  float logoH = lay == HOME_LAYOUT_PADRAO ? NV_PAD_LOGO_H : lay == HOME_LAYOUT_DINAMICA ? NV_DIN_LOGO_H : 150.0f;
  float sinW = lay == HOME_LAYOUT_PADRAO ? NV_PAD_SIN_W : lay == HOME_LAYOUT_DINAMICA ? 760.0f : NV_HERO_SIN_W;
  if (!ci || alfa <= 0.004f) return teto;
  vitTeto = teto; vitTopoBloco = teto;
  (void)desenhaCopiaHero(ci, 0, ajustes_conteudo_x(), base, lay, lay == HOME_LAYOUT_MODERNA,
                         logoH, homeTextoLargura(sinW), 3, alfa, alfa, 0.0f,
                         0.0f, NV_HOME_HERO_BOTAO_GAP, 0.0f);
  vitTeto = 0.0f;
  return vitTopoBloco;
}
// A normal row poster. `base` is the box at rest (the label sits on it) and `card` the box with the focus already applied.
void home_vitrine_cartao(const CatItem *ci, GfxRect base, GfxRect card, float alfa, int redonda, float foco) {
  int deitado = ajustes_posteres_deitados();
  const char *cam = arte_por_formato(ci, deitado);
  float raio = raioDe(card.w, card.h), og = gfx_opacidade_grupo;
  GLuint t = cam ? tex_obter_larg(cam, card.w) : 0;
  gfx_opacidade_grupo = alfa;
  if (redonda) {
    desenhaRedonda(ci, t, cam, card.x, card.y, card.w, foco, base.w);
    gfx_opacidade_grupo = og;
    return;
  }
  gfx_veu_card_limpar();
  if (t) veusDoCard(ci, FILEIRA_NORMAL, deitado, 0.0f, 0);
  desenhaArteCard(card, FILEIRA_NORMAL, cam, t, ci, 0.0f, raio, 1.0f, 0.0f);
  if (t) gfx_veu_na_arte = 1; else gfx_veu_card_limpar();
  desenhaRotuloCard(ci, FILEIRA_NORMAL, deitado, temRotulo(FILEIRA_NORMAL),
                    base.x, base.y, base.w, base.h, raio, 0, base.w);
  if (!deitado && nuvTitulosPosteres(FILEIRA_NORMAL) && temRotulo(FILEIRA_NORMAL))   // Casa (2026-12-18)
    desenhaNomeUmaLinha(ci, base.x, base.y + base.h, base.w, base.w, ajustes_titulos_cartaz() == 1 ? foco : 1.0f);
  gfx_veu_card_limpar();
  gfx_opacidade_grupo = og;
}

// THE FOCUSED CARD, PAINTED IN ONE PLACE. The home paints it in the row, and the poster menu (ctxmenu.c) paints it AGAIN over the veil: the same function, with the same parameters, so that the card does not change art, crop, label or logo when the menu opens (home_cartao_foco_por_cima).
typedef struct {
  int r, c; TipoFileira tipo; const CatItem *cItem; const char *caminho; GLuint t;
  float aArte; int deitado, rotuloFora; float abre, esc, f, px, py, w, h, varre;
  float trailer;   // 0..1: the No card mode trailer enters beneath the art
  // Home: the PORTRAIT art beneath while the landscape one enters above (mix 0..1). tBase 0 = no dissolve (only `t`).
  const char *caminhoBase; GLuint tBase; float mistura;
  int cobrir;      // Casa (2026-12-12): the frame is between 2:3 and 16:9, crop instead of grey bands
  float zoom;      // Casa (2026-12-13): group scale around the centre (cwEscala), 1 = none
} CartaoFoco;
static CartaoFoco cartaoFoco; static float cartaoFocoRaio; static int temCartaoFoco;
// The art's path lives in a buffer that the next card overwrites: its own copy.
static char cartaoFocoArte[NV_TEX_URL_MAX];
// FRIENDS CHIP in the top-LEFT corner of the poster (amigostitulo.h): up to 2 faces + "+N". It stays away from the title (below) and from the "Assistido" badge (right): `limiteX` is the left edge of that badge, and the chip shrinks so as not to pass it.
static void desenhaChipAmigos(const CatItem *ci, float px, float py, float w, float limiteX, float a) {
  AmigosTitulo at;
  float h = w * 0.17f, m = w * 0.045f;
  if (!ci || !ci->imdb[0] || w < 110.0f) return;
  if (!amigostitulo_obter(ci->imdb, &at)) return;
  if (h < 28.0f) h = 28.0f;
  if (h > 38.0f) h = 38.0f;
  if (m < 8.0f) m = 8.0f;
  if (m > 14.0f) m = 14.0f;
  svd_amigos_chip(px + m, py + m, h, limiteX - 6.0f - (px + m), &at, a);
}

// Round row: disc with a focus ring that follows the curve, the photo cut at the top (the Xperience package bakes the name into the bottom ~20%, outside the disc), and the name centred below.
static void desenhaRedonda(const CatItem *ci, GLuint t, const char *caminho,
                           float px, float py, float d, float f, float dRep) {
  float pad = 5.0f * f, ar, ag, ab;
  GfxRect disco = { px, py, d, d }, miolo = { px + pad, py + pad, d - pad * 2, d - pad * 2 };
  ajustes_acento(&ar, &ag, &ab);
  if (f > 0.01f && ajustes_borda_foco())
    gfx_rect(disco, 0, GFX_DISCO, 0, 0, 0, 0, ar, ag, ab, f);
  gfx_rect(miolo, 0, GFX_DISCO, 0, 0, 0, 0, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
           NV_COR_ESQUELETO_B, 1);
  if (t) {
    gfx_tex_aspect_atual = caminho ? tex_aspecto(caminho) : 0.0f;
    // Collection covers stay centered; catalog portraits keep their face crop.
    gfx_rect(miolo, t, GFX_AVATAR, 0, 0.0f, ci ? 0.10f : 0.0f, 0, 1, 1, 1, 1);
    gfx_tex_aspect_atual = 0.0f;
  }
  if (ci && ajustes_selo_visto() && cat_visto(ci)) badges_check_cartao(disco, 1, 1.0f);
  // Casa (2026-12-15): the person's name in up to two whole centred lines, medium weight, inside the
  // fixed NV_POSTER_COPY_H block (it was one line of 21/400 cut with an ellipsis).
  if (ci && ci->titulo[0])
    // Casa (2026-12-15): the line break and the text width come from the width AT REST (dRep), not from the
    // focus-grown disc, so the name never re-wraps while the card swells; it stays centred under the disc.
    nomeAbaixo(TXT_HERO_META, NV_POSTER_COPY_LEAD, ci->titulo, 245, 246, 250,
               px + (d - dRep) * 0.5f, py + d + NV_POSTER_COPY_PADT, dRep, 1, 0.98f);
}

// One metadata baseline for both Hero A rows; reserve the measured badge first.
static float heroiMeta(const CatItem *ci, float x, float y, float w) {
  char linha[256];
  if (!ci) return BADGE_H;
  int nota = imdbnota_obter(ci->imdb, ci->nota, !strcmp(ci->tipo, "series"));
  float bw = badge_imdb_largura(nota);
  snprintf(linha, sizeof linha, "%s%s%s%s", ci->meta,
           ci->meta[0] && ci->genero[0] ? " · " : "", ci->genero,
           nota > 0 && (ci->meta[0] || ci->genero[0]) ? " · " : "");
  TxtLinha m = txt_linha_corta(TXT_CW_META, linha, 218, 222, 232, 255,
                               fmaxf(0.0f, w - bw - 8.0f));
  float h = fmaxf(34.0f, fmaxf(m.h, BADGE_H));
  if (linha[0]) txt_desenhar(m, x, y + (h - m.h) * 0.5f);
  if (nota > 0 && bw <= w)
    badge_imdb(x + (linha[0] ? m.w + 8.0f : 0.0f), y + (h - BADGE_H) * 0.5f, nota, 0, 1);
  return h;
}

// Hero A: ring only, tinted reading veil, logo, metadata and two synopsis lines.
static void desenhaHeroiCard(const CatItem *ci, int completo, const char *texto,
                             const char *caminho, GLuint t, float aArte,
                             float px, float py, float w, float h, float raio,
                             float f, float varre) {
  const float pad = completo ? NV_HEROI_PAD : 32.0f;
  GfxRect card = { px, py, w, h };
  if (f > 0.01f && ajustes_borda_foco()) {
    float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    gfx_cor((GfxRect){px - NV_ANEL_FOCO, py - NV_ANEL_FOCO,
                     w + 2 * NV_ANEL_FOCO, h + 2 * NV_ANEL_FOCO},
            (raio * h + NV_ANEL_FOCO) / (h + 2 * NV_ANEL_FOCO), ar, ag, ab, f);
  }
  if (completo) {
    CorvivaPaleta p;
    float cr = 0.02f, cg = 0.07f, cb = 0.09f;
    if (caminho) tex_publicar_paleta(caminho);
    if (caminho && corviva_paleta(caminho, &p) && p.ok) {
      cr = p.base[0] * 0.45f; cg = p.base[1] * 0.45f; cb = p.base[2] * 0.45f;
    }
    gfx_card_heroi_veu_atual[0] = cr;
    gfx_card_heroi_veu_atual[1] = cg;
    gfx_card_heroi_veu_atual[2] = cb;
    gfx_card_heroi_veu_atual[3] = 0.95f;
  }
  if (t) gfx_veu_card_por(completo ? NV_HEROI_VEU_F : 0.52f,
                           completo ? NV_HEROI_VEU_A : 0.80f);
  desenhaArteCard(card, FILEIRA_HEROI, caminho, t, ci, f, raio, aArte, varre);
  gfx_card_heroi_veu_atual[3] = 0;
  if (t) gfx_veu_na_arte = 1;
  if (completo && !t)
    gfx_rect(card, 0, GFX_VEU, 0, 1, 0, raio,
             gfx_card_heroi_veu_atual[0], gfx_card_heroi_veu_atual[1],
             gfx_card_heroi_veu_atual[2], 0.95f);
  gfx_veu_base(card, raio, completo ? NV_HEROI_VEU_F : 0.52f,
               completo ? NV_HEROI_VEU_A : 0.80f);
  gfx_veu_card_limpar();
  float tw = fminf(760.0f, w - pad * 2.0f);
  float base = py + h - (completo ? 44.0f : 30.0f);
  if (completo) {
    float bloco = texto && texto[0]
      ? sinopse_bloco_corta(TXT_DET_SIN, texto, 243, 242, 239,
                            px + pad, 0, tw, 36.0f, 0, 2) : 0;
    if (bloco > 0) {
      base -= bloco;
      sinopse_bloco_corta(TXT_DET_SIN, texto, 243, 242, 239,
                          px + pad, base, tw, 36.0f, 1, 2);
      base -= 12.0f;
    }
    float mh = fmaxf(34.0f, txt_linha(TXT_CW_META, "2025", 218,222,232,255).h);
    base -= mh;
    heroiMeta(ci, px + pad, base, tw);
    base -= 20.0f;
  }
  const char *urlL = ci ? artehero_logo_sessao_larg(ci, w * NV_HEROI_LOGO_W) : NULL;
  GLuint tl = urlL ? tex_obter_logo_larg(urlL, w * NV_HEROI_LOGO_W) : 0;
  if (tl && tex_aspecto(urlL) > 0) {
    float ap = tex_aspecto(urlL), hL = fminf(96.0f, h * 0.24f), wL = hL * ap;
    float maxW = completo ? tw : w - pad * 2;
    if (wL > maxW) { wL = maxW; hL = wL / ap; }
    gfx_tex_aspect_atual = 0;
    gfx_rect((GfxRect){px + pad, base - hL, wL, hL}, tl,
             tex_marca_escura(urlL) ? GFX_MARCA : GFX_TEXTO, 0,0,0,0,1,1,1,1);
  } else if (ci && ci->titulo[0]) {
    TxtLinha tn = txt_linha_corta(TXT_TITULO3, ci->titulo, 245,246,249,255,tw);
    txt_desenhar(tn, px + pad, base - tn.h);
  }
}

// Split Hero A: logo on art; metadata and two synopsis lines share the caption band.
// The row runs to the screen edge: the last poster is clipped there, not at the margin.
static float divididoDireita(void) {
  return homeRetratoTelefone() ? homeConteudoDireita() : NV_TELA_W;
}
static int divididoItem(int r) { return fileiraItemIndice(&fileiras[r], colunaDaFileira(r)); }
// Is the poster `c` (centre cx, width w) entering the queue to the right of the panel? What has already passed stays behind the panel (painted later).
static int divididoCartazVisivel(int r, float cx, float w) {
  return cx + w * 0.5f > homeConteudoX() + bordaX(r) + divPainelW() + NV_DIV_VAO + 0.5f &&
         cx - w * 0.5f < divididoDireita() - 0.5f;
}
static GfxRect divididoPainel(int r, float cardY) {
  return (GfxRect){ homeConteudoX() + bordaX(r), cardY, divPainelW(), divArteH() };
}
static float divididoRotuloAlfa(float k) { return 1.0f - anim_clamp(k, 0.0f, 1.0f); }
// Focused: no card; the logo block ends on the text line of the side posters.
static float divididoFimY(float cardY, float yh) {
  return cardY + divArteH() + 18.0f + (fmaxf(34.0f, yh) + yh) * 0.5f;
}
typedef struct { float logoB, meta, ov; } DivBloco;
// ovH is the block advance (lines x leading); the last line ends textH below its top.
static DivBloco divididoBloco(float fim, float ovH, float lead, float textH, float metaH) {
  DivBloco b = { 0, 0, fim - (ovH > 0 ? ovH - lead + textH : 0) };
  b.meta = b.ov - 14.0f - metaH;
  b.logoB = b.meta - 20.0f;
  return b;
}
static GfxRect divididoLogoRect(float x, float bottom, float ap) {
  float w = NV_DIV_LOGO_W, h = w / ap;
  if (h > NV_DIV_LOGO_H) { h = NV_DIV_LOGO_H; w = h * ap; }
  return (GfxRect){ x, bottom - h, w, h };
}
static void desenhaDividido(int r, float cardY) {
  GfxRect p = divididoPainel(r, cardY);
  int idx = divididoItem(r), d;
  const CatItem *ci = cat_item_exato(idx);
  const char *caminho = arte_por_identidade(idx, 1);
  const int em = foco.fileira == r && !focoHero;
  GLuint t = caminho && !em ? tex_obter_larg(caminho, p.w) : 0;
  float x = p.x, y = p.y + p.h + 18.0f;
  for (d = -1; d <= 1 && !em; d += 2) {
    int c = colunaDaFileira(r) + d;
    if (c >= 0 && c < fileiras[r].n) {
      const char *v = arte_por_identidade(fileiraItemIndice(&fileiras[r], c), 1);
      if (v) (void)tex_lookahead_pedir(v, p.w);
    }
  }
  if (!em)
    desenhaHeroiCard(ci, 0, NULL, caminho, t, 1.0f, p.x, p.y, p.w, p.h,
                     raioDe(p.w, p.h), 0.0f, 0.0f);
  // The focus lives on the panel: its poster is no longer drawn in the row.
  if (em) {
    itemFoco = (HomeItem){ .indice = idx, .rect = p, .arte = caminho,
      .titulo = ci ? ci->titulo : NULL, .genero = ci ? ci->genero : NULL,
      .meta = ci ? ci->meta : NULL };
    publicarItemFoco();
    ancoraFoco = p; temAncoraFoco = 1;
  }
  if (!ci) return;
  if (!em) {
    y += heroiMeta(ci, x, y, p.w) + 14.0f;
    if (ci->sinopse[0])
      sinopse_bloco_corta(TXT_DET_SIN, ci->sinopse, 243, 242, 239,
                          x, y, p.w, 36.0f, 0.95f, 2);
    return;
  }
  const float tw = fminf(NV_DIV_LOGO_W, p.w);
  float ovH = ci->sinopse[0]
    ? sinopse_bloco_corta(TXT_DET_SIN, ci->sinopse, 243, 242, 239, x, 0, tw, 36.0f, 0, 2) : 0;
  const float lead = sinopse_entrelinha(TXT_DET_SIN, 36.0f);
  DivBloco b = divididoBloco(divididoFimY(cardY, txt_linha(TXT_CAPTION2, "2025", 218,222,232,255).h),
                             ovH, lead, txt_linha(sinopse_estilo(TXT_DET_SIN), "Ag", 255,255,255,255).h,
                             fmaxf(34.0f, BADGE_H));
  if (ovH > 0)
    sinopse_bloco_corta(TXT_DET_SIN, ci->sinopse, 243, 242, 239, x, b.ov, tw, 36.0f, 0.95f, 2);
  heroiMeta(ci, x, b.meta, tw);
  const char *urlL = artehero_logo_sessao_larg(ci, NV_DIV_LOGO_W);
  GLuint tl = urlL ? tex_obter_logo_larg(urlL, NV_DIV_LOGO_W) : 0;
  if (tl && tex_aspecto(urlL) > 0) {
    GfxRect lr = divididoLogoRect(x, b.logoB, tex_aspecto(urlL));
    gfx_tex_aspect_atual = 0;
    gfx_rect(lr, tl, tex_marca_escura(urlL) ? GFX_MARCA : GFX_TEXTO, 0,0,0,0,1,1,1,1);
  } else if (ci->titulo[0]) {
    TxtLinha tn = txt_linha_corta(TXT_TITULO1, ci->titulo, 245,246,249,255, tw);
    txt_desenhar(tn, x, b.logoB - tn.h);
  }
}

// Home: minutes from "1h 52min", "112 min" or "2 h"; 0 when it is not a duration ("3 temporadas", only the year).
static int cinemaMinutos(const char *s) {
  int tot = 0, n = 0, tem = 0;
  for (const char *p = s; p && *p; p++) {
    if (*p >= '0' && *p <= '9') { n = n * 10 + (*p - '0'); continue; }
    if (*p == 'h' && n) { tot += n * 60; n = 0; tem = 1; }
    else if (*p == 'm' && n) { tot += n; n = 0; tem = 1; }
    else if (*p != ' ') n = 0;
  }
  return tem ? tot : 0;
}
// Home: CINEMA. The open poster gains, below the logo, two lines of synopsis and a line with the genres and the time it ends ("Termina as 22:41"). The rating/year/age-rating band stays on the right, on the same line. Returns how much the logo rises. Only cached text and a veil: the cost is that of the Moderna.
static float cinemaInfoCard(const CatItem *ci, float px, float py, float w, float h,
                            float esc, float abre, float xFaixa) {
  const float pad = 34.0f * esc, ch = 34.0f * esc, gap = 10.0f * esc;
  const float lead = 28.0f, larg = w - pad * 2.0f;
  float base = py + h - pad, hs = 0.0f;
  char linha[288], fim[64];
  int min = ci->restanteMin > 0 ? ci->restanteMin : 0;
  fim[0] = 0;
  if (!min && ci->meta[0]) {
    char ano[28], dur[64];
    partirMeta(ci->meta, ano, sizeof ano, dur, sizeof dur);
    min = cinemaMinutos(dur[0] ? dur : ano);
  }
  if (min > 0) {
    time_t t = time(NULL) + (time_t)min * 60;
    struct tm lt;
    char hh[8];
    localtime_r(&t, &lt);
    snprintf(hh, sizeof hh, "%02d:%02d", lt.tm_hour, lt.tm_min);
    snprintf(fim, sizeof fim, i18n("Termina às %s"), hh);
  }
  snprintf(linha, sizeof linha, "%s%s%s", ci->genero,
           ci->genero[0] && fim[0] ? "  \xe2\x80\xa2  " : "", fim);
  // Veil taller than the band's: the text rises up to the middle of the poster.
  gfx_veu_base((GfxRect){ px, py, w, h }, raioDe(w, h), 0.85f, 0.55f * abre);
  if (linha[0]) {
    // Up to the band on the right (rating, year, age rating). Without room for everything, only the time it ends stays, which is the datum only Cinema shows.
    float cabe = xFaixa - gap * 2.0f - (px + pad);
    TxtLinha l = txt_linha(TXT_CAPTION, linha, 214, 216, 222, 255);
    if (l.w > cabe && fim[0]) l = txt_linha(TXT_CAPTION, fim, 214, 216, 222, 255);
    if (l.w <= cabe) txt_desenhar_alpha(l, px + pad, base - ch + (ch - l.h) * 0.5f, abre);
  }
  if (ci->sinopse[0]) {
    hs = txt_bloco_corta(TXT_CAPTION, ci->sinopse, 236, 237, 240, -1, 0, larg, lead, 0.0f, 2);
    txt_bloco_corta(TXT_CAPTION, ci->sinopse, 236, 237, 240,
                    px + pad, base - ch - gap - hs, larg, lead, abre, 2);
  }
  return ch + gap + (hs > 0.0f ? hs + gap : 0.0f);
}

static void pintarCartaoCorpo(const CartaoFoco *k, float raio) {
  const int r = k->r, c = k->c; const TipoFileira tipo = k->tipo; const CatItem *cItem = k->cItem;
  const char *caminho = k->caminho; const GLuint t = k->t; const float aArte = k->aArte;
  const int deitado = k->deitado, rotuloFora = k->rotuloFora;
  const float abre = k->abre, esc = k->esc, f = k->f, px = k->px, py = k->py, w = k->w, h = k->h;
  const float varreFoco = k->varre;
  if (tipo == FILEIRA_REDONDA) { desenhaRedonda(cItem, t, caminho, px, py, w, f, larguraFil(r)); return; }
  // Hero A keeps the curated copy or synopsis; the row heading names its source.
  if (tipo == FILEIRA_HEROI) {
    const char *texto = NULL;
    if (curadoria_ativa() && cItem && heroiCuradoriaIndice() >= 0 &&
        fileiraItemIndice(&fileiras[r], c) == heroiCuradoriaIndice())
      texto = curadoria_texto();
    if (!texto || !texto[0]) texto = cItem ? cItem->sinopse : NULL;
    desenhaHeroiCard(cItem, 1, texto, caminho, t, aArte, px, py, w, h, raio,
                     f, varreFoco);
    return;
  }
          // Casa (07/12/2026): Nuviofy (proposal D) always marks the focused poster with a white 4 px ring on top of the 1.06 growth.
          if (f > 0.01f && (ajustes_borda_foco() || ajustes_home_nuviofy())) {
            GfxRect borda = { px - NV_ANEL_FOCO, py - NV_ANEL_FOCO,
                              w + NV_ANEL_FOCO * 2, h + NV_ANEL_FOCO * 2 };
            float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
            if (ajustes_home_nuviofy()) ar = ag = ab = 1.0f;
            // OUTER RADIUS = radius of the poster + thickness of the ring, in pixels, normalised by the smaller side of the BORDER. Passing the poster's `raio` directly gave an outer corner tighter than the inner one, the "ugly points" in the owner's photo (21/09/2026); it is the calculation the collections row already did.
            { float menor = w < h ? w : h;
              if (ajustes_vidro() && !ajustes_home_nuviofy()) gfx_vidro_cartao((GfxRect){px, py, w, h}, raio, f, 1.0f);
              else
              gfx_cor(borda, (raio * menor + NV_ANEL_FOCO) / (menor + 2 * NV_ANEL_FOCO),
                      ar, ag, ab, f); }
          }
          GfxRect card = { px, py, w, h };
          // TRAILER ON THE POSTER (No card mode): the rounded hole AFTER the ring (which stays whole, on the outside) and BEFORE the art, which leaves with 1 - fade on top. The video enters beneath it, as on the highlight. On the .tpk the frame is fitted, with black bars outside the hole.
          float aArteCard = aArte;
          if (k->trailer > 0.004f) {
            GfxRect v = cartaoVideoRect(card);
#if defined(NV_TPK) && !defined(__EMSCRIPTEN__)
            // The native plane is in screen px; intersect there, then draw in layer px.
            float s = gfx_escala_tela_txt();
            video_tpk_cartao_furo(card.x * s, card.y * s, card.w * s, card.h * s,
                                 &v.x, &v.y, &v.w, &v.h);
            v = (GfxRect){ v.x / s, v.y / s, v.w / s, v.h / s };
#endif
            if (v.x != card.x || v.y != card.y || v.w != card.w || v.h != card.h) {
              gfx_cor(card, raio, 0.0f, 0.0f, 0.0f, 1.0f);
              gfx_furo(v);
            } else gfx_furo_raio(card, raio);
            aArteCard = aArte * (1.0f - k->trailer);
          }
          // CARD WITHOUT ART: a solid surface, not the void. Without this the card was the colour of the background. MEASURED: #242429 over #252629, a difference of (1,2,0), contrast 1.0:1. It was literally invisible, and it was the origin of the complaint "not all the posters appear": they did appear, in the exact tone of the background. The reference draws #2C2C2C in the exact box.
          gfx_veu_card_limpar();
          if (t) veusDoCard(cItem, tipo, deitado, abre, 1);
          // Without art and with a trailer, the "card without art" (solid surface) must not cover the video: the same drawing, with the alpha that is left over.
          arteSobreTrailer = k->trailer > 0.004f;
          arteCobrir = k->cobrir;
          if (!arteSobreTrailer || (t && aArteCard > 0.004f))
          { // Home: dissolve from portrait to landscape on the card that opens. The portrait
            // whole beneath and the landscape on top with `mistura`: without the hole of two halves at 50% and without the hard cut of before.
            if (k->tBase && k->mistura < 0.999f && k->trailer <= 0.004f) {
              desenhaArteCard(card, tipo, k->caminhoBase, k->tBase, cItem, f, raio, aArteCard, 0.0f);
              arteSobreBase = 1;
              if (t && k->mistura > 0.004f)
                desenhaArteCard(card, tipo, caminho, t, cItem, f, raio, aArteCard * k->mistura,
                                varreFoco);
              arteSobreBase = 0;
            } else
            desenhaArteCard(card, tipo, caminho, t, cItem, f, raio, aArteCard,
                            varreFoco); }
          arteSobreTrailer = 0; arteCobrir = 0;
          if (t) gfx_veu_na_arte = 1; else gfx_veu_card_limpar();
          // OVER THE TRAILER only the ring and the logo of the open card stay (the same principle as the cinema mode): badges, label, band and the rest fade away together with the art. gfx_opacidade_grupo is the multiplier of everything.
          const float ogCartao = gfx_opacidade_grupo;
          gfx_opacidade_grupo = ogCartao * (1.0f - k->trailer);
          // WATCHED BADGE: a white disc with a dark "v", in the top-right corner of the poster. The reference has it, and we had no indicator at all on the home. Without it you cannot sweep a row and see what has already been watched, which is the screen's main use.
          //
          // >= 90% is "watched", not 100%: almost nobody watches the credits, and the player itself already rounds to the end when less than a minute is left (player_encerrar). Marking only at 100% would leave out exactly what has just been watched.
          //
          // MEASURED on the web (.title-watched-badge, components.css:4744): a disc of 34 px at 14 px from the corner, background in the HIGHLIGHT COLOUR (--secondary-color), an icon of 28 px in on-secondary. FIXED size, not proportional to the card: it was `w * 0.16`, and on the open card (w ~730) it became a disc of 117 px, the "badge" the owner photographed and asked what it was.
          //
          // The "v" is the check.png icon (art/icones, with the .svg beside it), not two rectangles: gfx_rect does not rotate, and the two horizontal strokes read as a "—" dash, not as a check. It is not visto.png: that one is an EYE, the one of the "mark as watched" button on the details page, and on the 34 px disc it became an eye over the poster.
          //
          // THE STATE IS cat_visto (#212), no longer `progresso >= 90`: the progress exists only for what is paused, so a film watched on Trakt (or marked from the menu, which zeroes the progress) never got the badge. O(1) read per poster (hash in catalogo.c), with no network request: the map already came in the discovery cycle.
          float limiteSelo = px + w;
          if (cItem && tipo != FILEIRA_CONTINUE && tipo != FILEIRA_RETORNO &&
              ajustes_selo_visto() && cat_visto(cItem)) {
            limiteSelo = badges_selo_visto(px, py, w, 1.0f);
          }
          // Casa (2026-12-15): "Upcoming movies" row: the release date ("12 Feb") as a
          // fixed-size pill in the top-left corner. It takes the place of the friends chip
          // (same corner; nobody has watched an unreleased film anyway). The date comes
          // from memory (desc_em_breve_data, no network, no disk).
          int dataEmBreve = 0;
          if (cItem && !strcmp(fileiras[r].chave, DESC_EM_BREVE_CHAVE)) {
            char quando[32];
            if (desc_em_breve_data(cItem->imdb, 0, quando, sizeof quando)) {
              badges_data_cartao((GfxRect){px, py, w, h}, quando, 1.0f);
              dataEmBreve = 1;
            }
          }
          if (cItem && tipo != FILEIRA_CONTINUE && tipo != FILEIRA_RETORNO && !dataEmBreve)
            desenhaChipAmigos(cItem, px, py, w, limiteSelo, aArte);

          // --- posterLabelsEnabled ---------------------------------------
          // LANDSCAPE card: the caption goes INSIDE the frame, over a gradient that covers 54% of the height, with 14 of side inset and 12 from the base (.home-poster-landscape-copy). UPRIGHT card: it goes BELOW the poster, in a block 74 high with 8 of top padding (.home-poster-copy). The landscape band of the Dinamica ALWAYS carries the title inside the card (Apple TV does not leave a card without a name), with the label on or off.
          desenhaRotuloCard(cItem, tipo, deitado, rotuloFora, px, py, w, h, raio, rotuloGrande(r), larguraFil(r));
          // Casa (2026-12-18): "Titles under the posters", one line; Focused shows it with the card's focus.
          // Casa (2026-12-18): cut on the width at rest while the card is a poster, and on the OPEN card's width
          // once it opens, dissolving with `abre` (desenhaNomeMisto). Focused fades the whole name with the focus.
          // The name sits UNDER the card, outside the video: it keeps the card's opacity, not the one that fades the
          // badges away while the card trailer plays (on the TV the name vanished as soon as the trailer started).
          if (rotuloFora && !deitado && nuvTitulosPosteres(tipo)) {
            gfx_opacidade_grupo = ogCartao;
            // The focus grows the card around its centre: the foot at rest is that centre plus half the row's height.
            desenhaNomeMisto(cItem, px, py + (h + alturaFil(r)) * 0.5f, w, larguraFil(r),
                             larguraFocoFinal(r, tipo), abre, ajustes_titulos_cartaz() == 1 ? f : 1.0f);
            gfx_opacidade_grupo = ogCartao * (1.0f - k->trailer);
          }

          // LARGE POSTER: the sheet at the base, over the veil of the predominant colour.
          if (tipo == FILEIRA_POSTER_GRANDE && cItem)
            desenhaPosterGrande(cItem, caminho, px, py, w, h, raio, 1.0f, fileiras[r].fator);

          if(tipo==FILEIRA_TOP10) desenhaRankPequeno(c+1, px, py, h);

          if (tipo == FILEIRA_CONTINUE)
            continuar_desenhar(cItem, (GfxRect){px, py, w, h}, raio);
          if (tipo == FILEIRA_RETORNO)
            continuar_desenhar(cItem, (GfxRect){px, py, w, h}, raio);

          // 4. HIGHLIGHT: title and metadata INSIDE the art, over a dark veil at the base, as Apple TV does. The title takes the role of the logo built into the key art, which we do not have (TMDB does not always have a logo; when it does, it goes here in place of the text).
          // OPEN CARD: a veil at the base and the title's LOGO, as on TCL.
          //
          // The logo, and not the name written in the interface font: each production has its own typography, and writing "The Pitt" in Inter erases exactly what makes the title recognisable from afar. With no logo in the catalogue the card keeps only the art, which is better than a generic name over it.
          // DECISION BAND on the open card (owner's request, 20/09/2026: "when I open the card, more information: rating, whether it went up or down in trending, useful things for making a decision"). The BOTTOM RIGHT corner, opposite the logo, over the same veil: IMDb badge + rating, year/seasons, age rating and the VARIATION in the row since the last visit (tendencia.h): ↑n green, ↓n red, "Novo" in the highlight colour. With no history yet, no chip: nothing invented.
          // Progress in progress becomes a thread at the base of the card.
          float xFaixa = (abre > 0.01f && cItem) ? desenhaFaixaAberta(cItem, r, px, py, w, h, esc, abre) : 0.0f;
          // Casa: no Cinema a ficha sobe o logo (cinemaInfoCard).
          float cinSobe = (abre > 0.01f && cItem && ajustes_home_cinema())
                        ? cinemaInfoCard(cItem, px, py, w, h, esc, abre, xFaixa) : 0.0f;
          gfx_opacidade_grupo = ogCartao;
          if (abre > 0.01f && cItem && cItem->logo[0]) {
            // The width is asked of the screen, not the generic ceiling of 640: the logo never goes beyond ~65% of the card, and decoding the whole file only to shrink it afterwards was cache and time thrown away.
            // Casa (2026-12-12): the width of the OPEN card, the same the home warms it at, not the growing one.
            const float wLogo = fmaxf(w, h * NV_EXP_ASPECTO) * 0.65f;
            const char *urlL = artehero_logo_sessao_larg(cItem, wLogo);
            GLuint tl = tex_obter_logo_larg_qualquer(urlL, wLogo);
            // Casa (2026-12-18): a logo that lands after the opening stopped waiting for it (EXP_LOGO_MS) fades in
            // instead of appearing in one frame. One record per logo url in a small ring (opening + closing card).
            float aLogoAb = 1.0f;
            if (urlL && urlL[0]) {
              static struct { unsigned h; RevelaArte rv; } revL[8];
              static int revLProx;
              unsigned hh = 2166136261u;
              for (const char *q = urlL; *q; q++) hh = (hh ^ (unsigned char)*q) * 16777619u;
              if (!hh) hh = 1u;
              int ri = -1;
              for (int i = 0; i < 8; i++) if (revL[i].h == hh) { ri = i; break; }
              if (ri < 0) { ri = revLProx; revLProx = (revLProx + 1) % 8; revL[ri].h = hh; memset(&revL[ri].rv, 0, sizeof revL[ri].rv); }
              aLogoAb = revela_arte(&revL[ri].rv, tl != 0, SDL_GetTicks());
            }
            if (tl) {
              float pad = 34.0f * esc;
              float ap = tex_aspecto(urlL);
              float hL, wL, maxW;
              // The veil has already come out in desenhaFaixaAberta, the same for the logo and for the band.
              // NO GUESSING OF THE ASPECT. The 4.0 fallback that was here drew a rectangle wider than the image, and the card mode CROPS what is left over: "REACHER" came out with both ends cut off. Without the file's measurement, it draws nothing.
              if (ap <= 0.0f) { tl = 0; }
              // The WIDTH commands, the height follows from it: this way the rectangle always has the image's aspect and the crop never happens.
              //
              // MEASURED on the TCL, open card: logo of 163 px on a card of 565 (29% of the width) and 66 high on a card of 320 (21%). The height ceiling exists so that a square logo does not become a block.
              maxW = w * 0.30f;
              wL = maxW; hL = wL / ap;
              if (hL > h * 0.22f) { hL = h * 0.22f; wL = hL * ap; }
              // GFX_MARCA/GFX_TEXTO, NOT GFX_CARD. The card mode is for ART: it does a cover with 3% of over-scan on purpose (the parallax margin) and discards the texture's alpha. On a logo that cuts off both ends, "REACHER" came out as "EACHE", and it also paints black where it should be transparent.
              //
              // The right pair already existed in the project, on the highlight row: tex_marca_escura decides whether the shape comes from the alpha (light logo) or from the drawing (dark logo). It is reused here instead of reinvented.
              if (tl) { GfxRect rl = { px + pad, py + h - pad - hL - cinSobe, wL, hL };
                GfxModo m = tex_marca_escura(urlL) ? GFX_MARCA : GFX_TEXTO;
                gfx_tex_aspect_atual = 0.0f;
                gfx_rect(rl, tl, m, 0, 0, 0, 0.0f, 1, 1, 1, abre * aLogoAb);
                }
            }
          }
  gfx_opacidade_grupo = ogCartao * (1.0f - k->trailer);
  if (editorial(tipo)) desenhaEditorialCard(cItem, tipo, px, py, w, h, raio);
  gfx_opacidade_grupo = ogCartao;
  gfx_veu_card_limpar();
}

// Casa (2026-12-17): THE ROWS WITHOUT THE FOCUS SHOW AT 70% (Nuviofy home only). A black veil over each card,
// not a lower opacity: the rows also run over the hero's art, and a see-through poster would show the art
// behind it. The veil follows animFocoFil (the row's focus spring), so the change of row fades instead of
// cutting, and it is multiplied by the row's group opacity like everything else in it.
static void veuFileira(int r, GfxRect q, float raioRel) {
  float a;
  if (!ajustes_home_nuviofy() || r < 0 || r >= MAX_FIL) return;
  a = NV_NUV_FIL_VEU * (1.0f - anim_clamp(animFocoFil[r], 0.0f, 1.0f));
  if (a > 0.004f) gfx_cor(q, raioRel, 0.0f, 0.0f, 0.0f, a);
}
static void pintarCartao(const CartaoFoco *k, float raio) {
  const int z = k->zoom != 1.0f;
  if (z) gfx_transformar(k->px + k->w * 0.5f, k->py + k->h * 0.5f, k->zoom, 0.0f, 0.0f);
  pintarCartaoCorpo(k, raio);
  veuFileira(k->r, (GfxRect){ k->px, k->py, k->w, k->h }, raio);   // Casa (2026-12-17): row without the focus at 70%
  if (z) gfx_sem_transformar();
}

// Called by the poster menu, AFTER the veil: it repaints the whole focused card (ring, art, veils, label, logo) where the home painted it in this frame. 0 if the focused card was not painted (highlight, folder, stack).
static int home_cartao_foco_por_cima_(int indice) {
  float og;
  if (!temCartaoFoco || !temItemFoco || itemFoco.indice != indice) return 0;
  og = gfx_opacidade_grupo;
  gfx_opacidade_grupo = 1.0f;
  pintarCartao(&cartaoFoco, cartaoFocoRaio);
  gfx_opacidade_grupo = og;
  return 1;
}

// The Saved panel, when still, shows the copy of the home without drawing it: the rows stay on the screen, they just do not pass through home_desenhar. Without this, the copy rebuilt after a long interval (the 4 s repaint) read the absence as the return from another screen, and started the entry cascade again over the frozen frame.
void home_fileiras_vistas(Uint32 agora) {
  if (fileirasVistasEm) fileirasVistasEm = agora ? agora : 1u;
}

// TITLE OF THE ROW (Ajustes > Titulo das fileiras): 0 Classico (the usual one, plain text), 1 Ilha (glass pill with icon and count), 2 Editorial (kicker in capitals in the highlight colour + spaced title), 3 Acento (a dot that becomes a stroke on the focused row, with "Ver tudo >"). All of them draw from `y` and from the same tl.h as the Classico: the height of the header does not change.
static void tfAcento(float *r, float *g, float *b) {
  ajustes_acento(r, g, b);
  // A dark accent (or one the colour of the background) disappears without a box: it rises up to luminance 0.5.
  float l = 0.2126f * *r + 0.7152f * *g + 0.0722f * *b;
  if (l < 0.5f) { float t = (0.5f - l) / (1.0f - l); *r += (1 - *r) * t; *g += (1 - *g) * t; *b += (1 - *b) * t; }
}
static const char *tfIcone(const Fileira *f) {
  switch (f->tipo) {
    case FILEIRA_CONTINUE: case FILEIRA_RETORNO: return "aj_circle-play";
    case FILEIRA_TOP10: case FILEIRA_TOP10_NUM: return "aj_star";
    case FILEIRA_SOCIAL: return "aj_users";
    case FILEIRA_COLECAO: case FILEIRA_CATALOGOS: return "aj_layout-list";
    case FILEIRA_SERVICO: return "aj_tv-minimal-play";
    default: break;
  }
  return !strcmp(f->catTipo, "series") ? "aj_tv-minimal-play" : !strcmp(f->catTipo, "movie") ? "aj_film" : "aj_sparkles";
}
static const char *tfKicker(const Fileira *f) {
  if (strstr(f->chave, "watchlist") || strstr(f->catId, "watchlist")) return "Sua lista";
  if (strstr(f->chave, "trakt") || strstr(f->catId, "trakt")) return "Trakt";
  if (strstr(f->chave, "simkl") || strstr(f->catId, "simkl")) return "Simkl";
  switch (f->tipo) {
    case FILEIRA_CONTINUE: case FILEIRA_RETORNO: return "Retomar";
    case FILEIRA_TOP10: case FILEIRA_TOP10_NUM: return "Ranking";
    case FILEIRA_SOCIAL: return "Amigos";
    case FILEIRA_COLECAO: return "Coleção";
    case FILEIRA_CATALOGOS: return "Catálogos";
    case FILEIRA_DESTAQUE: case FILEIRA_DESTAQUE_QUADRADO: return "Destaque";
    default: break;
  }
  return !strcmp(f->catTipo, "series") ? "Séries" : !strcmp(f->catTipo, "movie") ? "Filmes" : "Catálogo";
}
// Returns the x where the title (and what comes with it) ends; `tl` comes out with the title's text (w/h) for whoever measures the rest of the header.
static float desenhaTituloFil(int r, float y, const char *rot, int cr, int cg, int cb,
                              float k, float maxW, int desenhar, TxtLinha *tl) {
  const Fileira *f = &fileiras[r];
  const float x0 = homeConteudoX();
  int est = desenhar ? ajustes_titulo_fil() : 0;
  // Home: in Cinema the simple title gains the red bar with "Ver tudo" (Acento style) and body 40/700 instead of 33/700.
  const int cine = ajustes_home_cinema();
  const TxtEstilo estTit = cine ? TXT_ILHA_TITULO : ajustes_home_nuviofy() ? TXT_NUV_ROW_TITULO : TXT_ROW_TITULO;
  if (cine && desenhar && est == 0) est = 3;
  float ar, ag, ab;
  tfAcento(&ar, &ag, &ab);
  if (est == 1) {   // ILHA
    char nb[16] = "";
    if (f->n > 0) snprintf(nb, sizeof nb, "%d", f->n);
    TxtLinha tn = txt_linha(TXT_HERO_META, nb[0] ? nb : " ", 168, 173, 181, 255);
    *tl = txt_linha_corta(TXT_ROW_TITULO, rot, cr, cg, cb, 255, maxW - 120.0f);
    const float isz = tl->h * 0.56f, ph = tl->h + 4.0f;
    const float w = 22.0f + isz + 12.0f + tl->w + (nb[0] ? 18.0f + tn.w : 0.0f) + 22.0f;
    GfxRect p = { x0, y - 2.0f, w, ph };
    if (ajustes_vidro()) gfx_vidro_chip(p, 0.5f, 0.8f, 1.0f);
    else gfx_cor(p, 0.5f, 0.09f, 0.10f, 0.12f, 0.84f);
    if (k > 0.01f) gfx_cor(p, 0.5f, ar, ag, ab, 0.16f * k);
    gfx_anel(p, 0.5f, 1.5f, 1, 1, 1, 0.10f);
    if (k > 0.01f) gfx_anel(p, 0.5f, 1.5f, ar, ag, ab, 0.60f * k);
    gfx_icone((GfxRect){ x0 + 22.0f, y - 2.0f + (ph - isz) * 0.5f, isz, isz }, tfIcone(f),
              0.66f + (ar - 0.66f) * k, 0.68f + (ag - 0.68f) * k, 0.71f + (ab - 0.71f) * k, 1.0f);
    float tx = x0 + 22.0f + isz + 12.0f;
    txt_desenhar(*tl, tx, y);
    if (nb[0]) {
      float dx = tx + tl->w + 9.0f;
      gfx_cor((GfxRect){ dx, y - 2.0f + ph * 0.3f, 1.5f, ph * 0.4f }, 0.0f, 1, 1, 1, 0.20f);
      txt_desenhar(tn, dx + 9.0f, y + (tl->h - tn.h) * 0.5f);
    }
    return x0 + w;
  }
  if (est == 2) {   // EDITORIAL
    char up[96];
    idioma_maiusc_em(ajustes_idioma(), up, sizeof up, i18n(tfKicker(f)));
    const float trk = 1.0f;
    float tw = txt_tracking(TXT_ROW_TITULO, rot, cr, cg, cb, -1, 0, 1, trk);
    *tl = txt_linha_corta(TXT_ROW_TITULO, rot, cr, cg, cb, 255, maxW);
    if (tw > 0 && tw <= maxW) {
      const float ky = y - 12.0f, ty = y + 14.0f;
      txt_tracking(TXT_HERO_META, up, (int)(ar * 255), (int)(ag * 255), (int)(ab * 255),
                   x0, ky, 0.78f + 0.22f * k, 3.0f);
      txt_tracking(TXT_ROW_TITULO, rot, cr, cg, cb, x0, ty, 1, trk);
      tl->w = (int)tw;
      return x0 + tw;
    }
    txt_desenhar(*tl, x0, y);
    return x0 + tl->w;
  }
  // Casa (2026-12-18): Acento keeps room for the stroke and "Ver tudo >" at full width (k = 1): a long title used to
  // push them past the right edge. Reserved also off focus, so the cut of the title never changes with the focus.
  // The tail ends before the "n / n" counter pill drawn at the right edge of the content (its widest form).
  float maxT = maxW;
  if (est == 3) {
    char ref[32];
    snprintf(ref, sizeof ref, "%d / %d", f->n, f->n);
    // Only rows that draw something at the right edge reserve it (Palco's own counter included; not the Nuviofy
    // Continue row, friends or the heroes).
    const int temPilula = f->tipo != FILEIRA_SOCIAL && f->tipo != FILEIRA_HEROI &&
                          f->tipo != FILEIRA_HEROI_DIVIDIDO && !(f->tipo == FILEIRA_CONTINUE && ajustes_home_nuviofy());
    const float wP = !temPilula ? -36.0f
                   : fmaxf(txt_largura_fixa(TXT_HERO_META, ref), (float)txt_largura(TXT_HERO_META, "Ver tudo"));
    float cauda = 16.0f + 54.0f;
    if (f->verTudo) cauda += 16.0f + (float)txt_largura(TXT_HERO_META, "Ver tudo") + 4.0f + 22.0f;
    maxT = fminf(maxW, homeConteudoDireita() - wP - 16.0f - 20.0f - x0 - cauda);
    if (maxT < 120.0f) maxT = 120.0f;
  }
  *tl = txt_linha_corta(estTit, rot, cr, cg, cb, 255, maxT);
  if (desenhar) txt_desenhar(*tl, x0, y - (cine ? 6.0f : 0.0f));
  if (est == 3) {   // ACENTO
    const float bw = 10.0f + 44.0f * k, bh = 10.0f - 3.0f * k;
    const float bx = x0 + tl->w + 16.0f, cy = y + tl->h * 0.52f;
    GfxRect b = { bx, cy - bh * 0.5f, bw, bh };
    gfx_cor((GfxRect){ b.x - 2, b.y - 2, b.w + 4, b.h + 4 }, 0.5f, 0, 0, 0, 0.45f);
    gfx_cor(b, 0.5f, ar, ag, ab, 1.0f);
    if (k > 0.02f && f->verTudo) {
      TxtLinha lv = txt_linha(TXT_HERO_META, "Ver tudo", (int)(ar * 255), (int)(ag * 255), (int)(ab * 255), 255);
      float vx = bx + bw + 16.0f - (1.0f - k) * 10.0f, vy = cy - lv.h * 0.5f;
      txt_desenhar_alpha(lv, vx, vy, k);
      gfx_icone((GfxRect){ vx + lv.w + 4.0f, cy - 11.0f, 22, 22 }, "aj_chevron-right", ar, ag, ab, k);
    }
    return bx + 54.0f;
  }
  return x0 + tl->w;
}

// Casa (2026-12-18): Opera, under the focused "Continue watching" card, as Debrid Stream: "Resume S1E6" in white
// and the time left in grey on one 28 px line, then two lines of the episode's plot (the series' while it has
// not arrived). The width is the OPEN card's, fixed, so the plot never re-wraps while the card opens.
static void operaCwInfo(const CatItem *ci, float x, float y, float wMax, float a) {
  CatItem copia;
  char rot[96], resta[64];
  const char *sin;
  static char sinEp[900];
  if (!ci || a <= 0.01f || wMax < 120.0f) return;
  // Casa (2026-12-18): a finished episode whose season list is not in yet would read "Resume S1E5" and flip to
  // "Watch S1E6" once the list lands (Mi Box). Until the next episode is known the line stays empty, then fades in.
  { static char deIm[sizeof ci->imdb];
    static Uint32 pronto;   // when the line became ready after waiting; 0 = it never waited (no fade)
    static int esperou;
    const Uint32 agora = SDL_GetTicks();
    if (strcmp(deIm, ci->imdb)) { snprintf(deIm, sizeof deIm, "%s", ci->imdb); pronto = 0; esperou = 0; }
    if (continuar_pendente(ci)) { esperou = 1; pronto = 0; return; }
    if (esperou) { pronto = agora ? agora : 1u; esperou = 0; }
    if (pronto && agora - pronto < 160u) a *= (agora - pronto) / 160.0f;
    else pronto = 0; }
  ci = continuar_efetivo(ci, &copia);
  int serie = !strcmp(ci->tipo, "series") && ci->temporada > 0 && ci->episodio > 0;
  if (serie && ci->progresso > 0)
    snprintf(rot, sizeof rot, i18n("%s T%dE%d"), i18n("Retomar"), ci->temporada, ci->episodio);
  else if (serie) snprintf(rot, sizeof rot, i18n("Assistir T%dE%d"), ci->temporada, ci->episodio);
  else snprintf(rot, sizeof rot, "%s", i18n(ci->progresso > 0 ? "Retomar" : "Assistir"));
  resta[0] = 0;
  if (ci->progresso > 0 && ci->restanteMin > 0) {
    int h = ci->restanteMin / 60, m = ci->restanteMin % 60;
    char q[48];
    if (h && m) snprintf(q, sizeof q, i18n("%dh %dmin Restantes"), h, m);
    else if (h) snprintf(q, sizeof q, i18n("%dh Restantes"), h);
    else snprintf(q, sizeof q, i18n("%dmin Restantes"), m);
    // Casa (2026-12-19): the leading spaces were dropped by the rasteriser ("Riprendi S1E1· 3h" on the Mi Box): the gap is drawn as an offset.
    snprintf(resta, sizeof resta, "\xc2\xb7  %s", q);
  }
  TxtLinha l = txt_linha_corta(TXT_G28B, rot, 245, 246, 249, 255, wMax);
  txt_desenhar_alpha(l, x, y, a);
  if (resta[0] && wMax - l.w > 72.0f) {
    TxtLinha d = txt_linha_corta(TXT_SINOPSE_28, resta, 168, 172, 180, 255, wMax - l.w - 12.0f);
    txt_desenhar_alpha(d, x + l.w + 12.0f, y + (l.h - d.h) * 0.5f, a);
  }
  sin = ci->sinopse;
  if (serie && desc_sinopse_episodio &&
      desc_sinopse_episodio(ci->imdb, ci->temporada, ci->episodio, sinEp, sizeof sinEp) && sinEp[0])
    sin = sinEp;
  if (sin && sin[0])
    txt_bloco_corta(TXT_SINOPSE_24, sin, 196, 199, 206, x, y + l.h + 8.0f, wMax, 32.0f, a, 2);
}

// Register cached horizontal slices before draw can admit new requests.
static void homeResidencia(void) {
  tex_residencia_inicio(foco.fileira);
  for (int r = 0; r < nFileiras; r++) {
    TipoFileira tipo = fileiras[r].tipo;
    if (tipo == FILEIRA_SOCIAL || tipo == FILEIRA_CATALOGOS || fileiraEhCanal(&fileiras[r])) continue;
    float lw = larguraFil(r);
    int deitado = editorial(tipo) || tipo == FILEIRA_LARGA || tipo == FILEIRA_HEROI ||
      (tipo != FILEIRA_TOP10_NUM && tipo != FILEIRA_TOP10 && tipo != FILEIRA_CONTINUE &&
       tipo != FILEIRA_POSTER_GRANDE && tipo != FILEIRA_HEROI_DIVIDIDO && ajustes_posteres_deitados());
    // Casa (2026-12-18): the focused short row is resident whole (its cards come from tex_precarga_fila), so fast
    // scrolling does not evict what was loaded ahead. Only the card art: the expanded variant stays near the screen.
    const int inteira = r == foco.fileira && !focoHero && fileiras[r].n <= NV_PRECARGA_FILA_MAX;
    for (int c = 0; c < fileiras[r].n; c++) {
      float x = homeFileiraX(r, c);
      const int perto = x >= -lw * 1.5f && x <= NV_TELA_W + lw;
      if (!perto && !inteira) continue;
      int idx = fileiraItemIndice(&fileiras[r], c);
      tex_residencia_marcar(arte_por_identidade(idx,
        operaCw(tipo) ? 0 : (tipo == FILEIRA_CONTINUE || tipo == FILEIRA_RETORNO) ? 3 : deitado), r);
      // Expanded cards may have a second cached landscape variant.
      // Casa (2026-12-18): Opera's Continue opens into the episode's still (operaCw), not the backdrop.
      if (!deitado && perto) tex_residencia_marcar(arte_por_identidade(idx, operaCw(tipo) ? 3 : 1), r);
    }
  }
}

// Casa (2026-12-15): HOLDING OK. A light leaves the middle of the bottom edge, climbs both sides and closes at
// the top: when it closes, the menu opens. It is one ring drawn through up to five clips that never overlap
// (bottom, two sides, two halves of the top), so it costs a few thin strips and no texture.
static int cliqueNoCard(int r, int c) {
  return okClique > 0.0f && !focoHero && okCliqueFil == r && okCliqueCol == c && foco.fileira == r && foco.coluna == c;
}
// The focused card's scale: the dip under the pressed OK, then a small rebound after a short click.
static float okEscala(void) {
  float e = okDip;
  if (okClique > 0.0f && okCliqueFil == foco.fileira && okCliqueCol == foco.coluna && !focoHero)
    e *= 1.0f + 0.028f * sinf((1.0f - okClique) * 3.14159265f);
  return e;
}
// The wave: a white ring that leaves the card's edge, widens and fades, with a short light on the card itself.
static void desenhaClique(GfxRect q, float raioPx, float corte) {
  const float t = 1.0f - okClique, og = gfx_opacidade_grupo;
  const float a = (1.0f - t) * (1.0f - t), folga = 4.0f + 26.0f * anim_suave(t);
  gfx_opacidade_grupo = 1.0f;
  gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
  if (t < 0.45f) gfx_cor_painel(q, raioPx / q.h, 1, 1, 1, 0.16f * (1.0f - t / 0.45f));
  gfx_anel_fora(q, raioPx / q.h, folga, 3.0f + 3.0f * (1.0f - t), 1, 1, 1, 0.85f * a);
  gfx_opacidade_grupo = og;
}
static int pressaoNoCard(int r, int c) {
  return okAnelA > 0.0f && !focoHero && okAnelFil == r && okAnelCol == c && foco.fileira == r && foco.coluna == c;
}
static void anelPressaoFaixa(GfxRect q, float raio, const float cor[3], float a, float x, float y, float w, float h,
                             float corte) {
  if (y < corte) { h -= corte - y; y = corte; }
  if (x < 0.0f) { w += x; x = 0.0f; }
  if (w < 1.0f || h < 1.0f) return;
  gfx_recorte(x, y, w, h);
  gfx_anel_fora(q, raio, 11.0f, 5.0f, cor[0], cor[1], cor[2], 0.28f * a);
  gfx_anel_fora(q, raio, 4.0f, 7.0f, cor[0], cor[1], cor[2], a);
}
static void desenhaAnelPressao(GfxRect q, float raioPx, float corte) {
  const float f = 18.0f;   // the ring and its halo, outside the card
  const GfxRect o = { q.x - f, q.y - f, q.w + 2.0f * f, q.h + 2.0f * f };
  const float raio = raioPx / q.h, meio = o.w * 0.5f, cx = o.x + meio;
  const float faixa = fminf(raioPx + f + 4.0f, o.h * 0.5f), lado = o.h - 2.0f * faixa;
  const float og = gfx_opacidade_grupo, a = okAnelA;
  float s = okAnel * (2.0f * meio + lado), cor[3], l;
  tfAcento(&cor[0], &cor[1], &cor[2]);
  // A white accent would be lost on the white focus ring: the red of the progress bar then.
  if (fminf(cor[0], fminf(cor[1], cor[2])) > 0.70f) { cor[0] = 0.90f; cor[1] = 0.09f; cor[2] = 0.13f; }
  gfx_opacidade_grupo = 1.0f;
  l = fminf(s, meio);
  anelPressaoFaixa(q, raio, cor, a, cx - l, o.y + o.h - faixa, 2.0f * l, faixa, corte);
  if ((s -= meio) > 0.0f) {
    l = fminf(s, lado);
    anelPressaoFaixa(q, raio, cor, a, o.x, o.y + o.h - faixa - l, faixa, l, corte);
    anelPressaoFaixa(q, raio, cor, a, o.x + o.w - faixa, o.y + o.h - faixa - l, faixa, l, corte);
    if ((s -= lado) > 0.0f) {
      l = fminf(s, meio);
      anelPressaoFaixa(q, raio, cor, a, o.x, o.y, l, faixa, corte);
      anelPressaoFaixa(q, raio, cor, a, o.x + o.w - l, o.y, l, faixa, corte);
    }
  }
  gfx_opacidade_grupo = og;
  gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
}
#include "home_continua.inc"

static void home_desenhar_(Uint32 agora) {
  homeResidencia();
  // Do not keep pointers to the catalogue of another frame/profile when no title screen publishes an item (folder, social or empty state).
  temItemFoco = 0;
#ifdef NV_TOUCH_UI
  if (!telefoneui_ativo()) { toqueHomeLimpar(); toqueHeroCancelar(); }
#endif
  // The poster capable of the No card trailer is rewritten by whoever paints it in this frame.
  cartaoTrailerItem = -1; cartaoTrailerPode = cartaoTrailerServe = 0;
  amigostitulo_atualizar();   // cheap: only rebuilds when the social feed has changed
  // THE BORDER OF THE FOCUSED POSTER is a personal adjustment, and it lives in the GFX_CARD shader (it is not a rectangle drawn on top): that is why it goes through a module variable, once per frame, and not in each call.
  gfx_borda_foco_atual = ajustes_borda_foco() ? 1.0f : 0.0f;
  homePintadaEm = agora ? agora : 1u;
  desenhaFundo(agora);
  float pd = detail_progresso();
  const int vazioQr = homevazio_ativo(nFileiras);   // without add-ons: the card with the QR in place of the Home
  if ((ajustes_hero_ligado() || dinPalcoSplit() || palcoFundoModo != PALCO_ATUAL) &&
      !vazioQr && palcoFundoAlpha > 0.004f) {
    gfx_opacidade_grupo = palcoFundoModo == PALCO_ATUAL ? palcoFundoAlpha : 1.0f;
    desenhaHero(agora, pd);
    gfx_opacidade_grupo = 1.0f;
  }
  if (ajustes_hero_ligado() && !vazioQr && heroVisivelToque() > 0.25f) {
    float heroBaixo = layoutHome() == HOME_LAYOUT_DINAMICA
                    ? dinHeroY() + alturaTextoHeroDin() : corteFileiras();
    if (heroBaixo > 0.0f)
      ponteiro_alvo(0, 0, NV_TELA_W, heroBaixo,
#ifdef NV_TOUCH_UI
                    toqueHero.estado ? NULL : ponteiroHero,
#else
                    ponteiroHero,
#endif
                    NULL, 0, 0);
  }

  // OPENING THE DETAILS: the rows GO DOWN and fade out; the background art stays.
  //
  // This is the movement the owner described: "only the posters go down and keep the background". The details page no longer flies out from the card: its art comes in full screen gaining opacity, so what the eye follows is the rows' exit. Going down 8% of the screen height is enough to read as an exit without the last row vanishing before its time.
  //
  // The `pd` comes from the SAME spring that the details page uses to draw (detail_progresso), and not from a clock of its own: two clocks would fall out of step and the home would leave early or late relative to the art coming in.
  float descida = pd * NV_TELA_H * 0.08f;
  if (pd >= 0.996f) return;
  // CINEMA MODE: the rows go down NV_CINEMA_DESCE and fade out (the same as the hero block does), so that the trailer stays whole. Settled, they are NOT DRAWN: neither rows, nor posters, nor the notice of "more rows fit".
  const float cinema = trailercinema_t(&heroCinema);
  const int fileirasOcultas = cinema >= 0.996f;
#ifdef NV_TOUCH_UI
  if (!fileirasOcultas) ponteiro_rolagem(toqueHomeRolar);
#endif
  descida += cinema * NV_CINEMA_DESCE;   // details settled: nothing of the home shows

  // VIEWPORT OF THE ROWS. `.home-modern-rows-viewport` (components.css:6929) is an absolute block with bottom:0, height 52% and overflow-y:auto. That is, the rows scroll INSIDE the lower 52%, and whatever rises beyond that is CLIPPED. The port drew the rows loose over the whole screen, and that is why the row that went up over the hero block appeared cut across the block instead of vanishing. The hero does not scroll: only its content changes with the focus.
  const float corte = corteFileiras() - nuvSubida;
  // No shelf or outline on the Dinamica (owner, 30/09): the rows sit directly on the background and the card scrolls to the edge of the screen, as on the others.
  gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
  const float topoFil = topoFileiras();
  float y = topoFil - scrollY + descida + bordaPag.x;
  // NO ROWS AT ALL. Not the start-up (there the home shows the package's catalogue or the cache's): it is the case of the person having turned them all off in Ajustes. With no text, the hero alone with the rest of the screen empty reads as a freeze, and she would have no way of guessing that it was she who turned the home off.
  if (vazioQr && !fileirasOcultas) {
    gfx_sem_recorte();
    homevazio_desenhar(1.0f - pd);
    gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
  } else if (nFileiras < 1 && !fileirasOcultas) {
    float tx = homeConteudoX();
    // Casa (2026-12-17): on the Movies or Series tab the empty screen says which kind is missing, instead of
    // the tab silently showing the whole mixed Home.
    const int tab = homeFiltroTipo();
    TxtLinha t = txt_linha(TXT_ROW_TITULO,
                           tab == 1 ? "Nenhuma fileira de filmes" : tab == 2 ? "Nenhuma fileira de séries"
                                    : "Nenhuma fileira ativa", 240, 241, 245, 255);
    txt_desenhar(t, tx, topoFil);
    txt_bloco(TXT_CAPTION,
              tab ? "Ative catálogos deste tipo em Ajustes, na categoria Fileiras da Home."
                  : "Ative fileiras em Ajustes, na categoria Fileiras da Home.",
              183, 186, 194, tx, topoFil + t.h + 14.0f,
              homeConteudoDireita() - tx, 34, 1, 2);
  }
  // CASCADE ENTRY. It re-enters when the rows have been off screen for a while, BUT NOT when returning from the details: there they already rise back up by the details page's own spring (`descida`), and two animations in the same gesture would fall out of step.
  int reentra = (!fileirasVistasEm || agora - fileirasVistasEm > 1500u) && pd <= 0.001f;
  if (reentra) heroAutoDesligado = 0;   // outra visita a home: o carrossel volta
  int ordemFil = 0;
  fileirasVistasEm = agora ? agora : 1u;
  temCartaoFoco = 0;
  temAncoraFoco = 0;
  // THE LIGHT OF THE FOCUS: one sweep per new focus, none with the key held down.
  float varreFoco = revela_varre(&revVarre,
                                 focoHero ? -1 : foco.fileira * 64 + foco.coluna, agora);
  for (int r = 0; r < (fileirasOcultas || vazioQr ? 0 : nFileiras); r++) {
    TipoFileira tipo = fileiras[r].tipo;
    // In portrait the visibility follows the real cut, including before the first gesture; the memory of the focus does not hide rows that are accessible.
    float fade=alfaFileiraHome(r, y, topoFil - nuvSubida, corte);
    gfx_opacidade_grupo=fade*fade*(3-2*fade)*(1.0f-cinema);
    // Casa (2026-12-18): Opera, as Debrid Stream: every row but the focused one is dimmed to 70%.
    // Casa (2026-12-18): through operaFil, so the change of row fades in 150 ms instead of snapping.
    if (ajustes_home_opera() && r < MAX_FIL) gfx_opacidade_grupo *= operaFilPronto ? operaFil[r].val : NV_OPERA_FIL_ALFA;
    const float grupoFil = gfx_opacidade_grupo;
    { int n = fileiras[r].n;
      int visivel = y < NV_TELA_H && y + NV_LEGACY_ROW_HEAD_H + alturaFil(r) > corte;
      // A row that has just gained items (the catalogue arrived) or the return after an absence. Only the VISIBLE ones: the ones below will already be settled when the focus comes down to them.
      if (n > 0 && visivel && (reentra || filNAntes[r] == 0))
        filEntraEm[r] = agora + (Uint32)(ordemFil * NV_ENTRA_FIL_MS);
      else if (!visivel)
        filEntraEm[r] = 0;
      if (visivel && n > 0) ordemFil++;
      filNAntes[r] = n;
      // Assentou de vez: zera para o card perguntar de graca.
      if (filEntraEm[r] && (Sint32)(agora - filEntraEm[r]) >
          (Sint32)(NV_ENTRA_MS + NV_ENTRA_PASSO_MS * NV_ENTRA_MAX_COL + 40))
        filEntraEm[r] = 0;
      gfx_opacidade_grupo = grupoFil * revela_entra(filEntraEm[r], 0.0f, agora); }
    float lw = larguraFil(r);
    float lh = alturaFil(r), passo = passoFil(r);
    float artH = lh;
    // `y` is the top of the row's header; the cards start after the title. Separating the two stops the title of the next row from being drawn over the art of the previous one when the row has tall cards.
    float cardY = y + (tipo == FILEIRA_HEROI ? 62.0f :
                       tipo == FILEIRA_HEROI_DIVIDIDO ? 59.0f : NV_LEGACY_ROW_HEAD_H);

    int deitado = editorial(tipo) || tipo == FILEIRA_LARGA || tipo == FILEIRA_HEROI ||
                  ((tipo != FILEIRA_POSTER && tipo != FILEIRA_TOP10_NUM && tipo != FILEIRA_TOP10 && tipo != FILEIRA_CONTINUE && tipo != FILEIRA_POSTER_GRANDE && tipo != FILEIRA_HEROI_DIVIDIDO && tipo != FILEIRA_PALCO) &&
                   ajustes_posteres_deitados());
    // Casa (2026-12-15): the names under the focused row's posters were hidden here because they fell off the
    // bottom of the screen (owner, "Upcoming movies"). The row's poster now fits with its name block counted
    // (limitaRotulo) and the name takes two lines, so the focused row shows them too, as every other row.
    int rotuloFora = temRotulo(tipo);
    if (y < NV_TELA_H + 200 && y + NV_LEGACY_ROW_HEAD_H + lh > -200) {
      // `catalogTypeSuffixEnabled`. formatCatalogRowTitle (homeUtils.js:62) does `if (!showTypeSuffix) return base;`: it returns the capitalised name and that is all. Here the suffix is removed in the DRAWING and not in the discovery, otherwise the preference would only count after the network brought the catalogues again, that is, only at the next start-up.
      const char *rotFil = fileiras[r].titulo;
      char semSufixo[96];
      if (!ajustes_sufixo_tipo() && rotFil) {
        const char *corte = strstr(rotFil, " - ");
        const char *ultimo = NULL;
        while (corte) { ultimo = corte; corte = strstr(corte + 3, " - "); }
        if (ultimo && (!strcmp(ultimo + 3, "Filme") || !strcmp(ultimo + 3, "S\xc3\xa9rie")
                       || !strcmp(ultimo + 3, i18n("Filme")) || !strcmp(ultimo + 3, i18n("S\xc3\xa9rie")))) {
          size_t n = (size_t)(ultimo - rotFil);
          if (n >= sizeof semSufixo) n = sizeof semSufixo - 1;
          memcpy(semSufixo, rotFil, n);
          semSufixo[n] = 0;
          rotFil = semSufixo;
        }
      }
      // TITLE OF THE ROW: WHITE on the focused row, secondary grey on the others (the #A8ADB5 of the title in the Centro de Controle), fading by the animFocoFil spring when the focus changes row.
      TxtLinha tl;
      float fimTit;
      { float k = animFocoFil[r];
        int cr = 168 + (int)((245 - 168) * k + 0.5f);
        int cg = 173 + (int)((246 - 173) * k + 0.5f);
        int cb = 181 + (int)((249 - 181) * k + 0.5f);
        const float maxW = homeRetratoTelefone() ? homeLarguraUtil() - 76.0f : NV_TELA_W - homeConteudoX() - 180.0f;
        const int mudo = tipo == FILEIRA_SOCIAL && ajustes_amigos_estilo() == 3 && !amigosfil_convite();
        const float og = gfx_opacidade_grupo;
        if (tipo == FILEIRA_HEROI_DIVIDIDO) gfx_opacidade_grupo = og * divididoRotuloAlfa(k);
        fimTit = desenhaTituloFil(r, y, rotFil, cr, cg, cb, k, maxW, !mudo, &tl);
        gfx_opacidade_grupo = og; }
      // THE SOURCE (Trakt, Simkl...) DOES NOT APPEAR ON THE FRIENDS ROW: the person wants to know who watched and what they thought, not where the data came from. It stays only on the friend's profile (amigoperfil.c). It was the Trakt brand here.
      if(!strncmp(fileiras[r].catId,"ai_",3)) {
        TxtLinha ai=txt_linha(TXT_HERO_META,"AI-powered",183,192,219,255);
        txt_desenhar(ai,fimTit+22,y+(tl.h-ai.h)*.5f);
      }
      if (foco.fileira == r && !focoHero && tipo == FILEIRA_PALCO) {
        char current[32], total[32];
        snprintf(current, sizeof current, "%d", colunaDaFileira(r) + 1);
        snprintf(total, sizeof total, " / %d", fileiras[r].n);
        TxtLinha n = txt_linha(TXT_ROW_TITULO, current, 243, 242, 239, 255);
        TxtLinha t = txt_linha(TXT_CW_META, total, 137, 140, 147, 255);
        float x = homeConteudoDireita() - n.w - t.w;
        txt_desenhar(n, x, y + (tl.h - n.h) * .5f);
        txt_desenhar(t, x + n.w, y + (tl.h - t.h) * .5f);
      } else if (tipo == FILEIRA_CONTINUE && ajustes_home_nuviofy()) {
        // Casa (2026-12-14): "1 of 12" beside the title, as in the mockups.
        if (animFocoFil[r] > 0.01f && foco.colunaLembrada[r] < fileiras[r].n) {
          char pos[48];
          snprintf(pos, sizeof pos, i18n("%d de %d"), (foco.fileira == r ? foco.coluna : foco.colunaLembrada[r]) + 1,
                   fileiras[r].n);
          TxtLinha lp = txt_linha(TXT_G22M, pos, 255, 255, 255, 255);
          txt_desenhar_alpha(lp, fimTit + 18.0f, y + (tl.h - lp.h) * .5f, 0.60f * animFocoFil[r]);
        }
      } else if (animFocoFil[r] > 0.01f &&
                 tipo != FILEIRA_SOCIAL && tipo != FILEIRA_HEROI && tipo != FILEIRA_HEROI_DIVIDIDO) {
        // Casa (2026-12-18): the pill fades with the row's focus (animFocoFil) instead of jumping from one row to the
        // next in one frame, and keeps one width per row (the widest "n / n"), so "9 / 20" -> "10 / 20" does not
        // move its left edge.
        const int colP = (foco.fileira == r ? foco.coluna : foco.colunaLembrada[r]) < 0 ? 0 : foco.fileira == r ? foco.coluna : foco.colunaLembrada[r];
        const float aP = anim_clamp(animFocoFil[r], 0.0f, 1.0f);
        char pos[32];
        if (colP < fileiras[r].n)
          snprintf(pos, sizeof pos, "%d / %d", colP + 1, fileiras[r].n);
        else snprintf(pos, sizeof pos, "Ver tudo");
        // DARK PILL BEHIND THE COUNTER. The bottom row runs over the highlight's art, and grey 186 directly on a light background vanished: the "See all" at the end of the row became a loose "all" on the C9 (22/09, the light art of One Night Only). The veil darkens only the left, where the title lives; on the right the art arrives almost raw.
        char posTr[32];
        snprintf(posTr, sizeof posTr, "%s", colP < fileiras[r].n ? pos : i18n(pos));
        TxtLinha lp = txt_linha(TXT_HERO_META, posTr, 238, 240, 245, 255);
        char ref[32];
        snprintf(ref, sizeof ref, "%d / %d", fileiras[r].n, fileiras[r].n);
        const float wP = fmaxf(lp.w, txt_largura_fixa(TXT_HERO_META, ref));
        float px = homeConteudoDireita() - wP, py = y + (tl.h - lp.h)*.5f;
        gfx_cor((GfxRect){ px - 16.0f, py - 6.0f, wP + 32.0f, lp.h + 12.0f }, 0.5f,
                0.04f, 0.045f, 0.055f, 0.62f * aP);
        txt_desenhar_alpha(lp, px + (wP - lp.w) * 0.5f, py, aP);
      }
      if (tipo == FILEIRA_SOCIAL) {
#ifdef NV_TOUCH_UI
        ponteiroSocialFileira = r;
        amigosfil_ponteiro(ponteiroSocial);
#endif
        amigosfil_desenhar(homeConteudoX() + bordaX(r), cardY, alturaFil(r), corte,
                           foco.fileira == r && !focoHero, foco.coluna, agora);
        if (foco.fileira == r && !focoHero) temItemFoco = 0;
        y += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r) + fileiraGap();
        continue;
      }
      if (tipo == FILEIRA_CATALOGOS) {
        desenhaAtalhos(r, cardY);
        y += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r) + fileiraGap();
        continue;
      }
      if (cwNuv(tipo)) {   // Casa (2026-12-18): Opera draws it in the poster loop below (operaCw)
        desenhaContinuaNuv(r, cardY, corte, grupoFil, agora);
        y += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r) + fileiraGap();
        continue;
      }

      if (tipo == FILEIRA_PALCO) palcoPasso(r, agora);
      // "VER TUDO" CARD at the end of the row. Drawn before the poster loop so that it does not inherit its variables; it is not a title and does not use art.
      //
      // MEASURED on the web (.home-seeall-card-inner): a 2 px frame in rgba(255,255,255,0.12) over rgba(255,255,255,0.06), arrow and label stacked and centred. Focused, the frame lights up.
      if (fileiras[r].verTudo) {
        int c = fileiras[r].n;
        float f = animFoco[r][c];
        float esc = 1.0f + escalaDe(tipo) * f;
        float w = lw * esc, h = artH * esc;
        float cx = homeFileiraX(r, c) + lw * 0.5f + xOffTipo(tipo);
        float cy = cardY + artH * 0.5f;
        if (tipo == FILEIRA_PALCO) { float s; palcoGeo(r, c, lw, &cx, &s); w = lw * s; h = artH * s; }
        if (cx > -lw * 1.5f && cx < NV_TELA_W + lw) {
          float px = cx - w * 0.5f, py = cy - h * 0.5f;
          // The focus can enlarge the card. In 4:3 it cannot rise over the row title: the expansion goes downward, preserving the visual separation of the reference.
          if (tipo == FILEIRA_DESTAQUE_QUADRADO && py < cardY) py = cardY;
          float raio = raioDe(w, h);
          GfxRect r0 = { px, py, w, h };
          alvoCard(px, py, w, h, r, c);
          float lum = (tipo == FILEIRA_PALCO ? 0.035f : 0.06f) + 0.10f * f;
          gfx_cor(r0, raio, 1, 1, 1, lum);
          if (tipo != FILEIRA_PALCO)
            gfx_rect(r0, 0, GFX_ANEL, 0, 2.0f / h, 0, raio,
                     1, 1, 1, (0.12f + 0.70f * f));
          if (tipo == FILEIRA_PALCO) {
            float d = 68, x = cx - d * .5f, y0 = cy - 52;
            gfx_anel((GfxRect){x, y0, d, d}, .5f, 2.5f, 1, 1, 1, .8f);
            TxtLinha arrow = txt_linha(TXT_TITULO2, "\xe2\x86\x92", 243, 242, 239, 255);
            TxtLinha label = txt_linha(TXT_CALLOUT, "Ver tudo", 243, 242, 239, 255);
            txt_desenhar(arrow, cx - arrow.w * .5f, y0 + (d - arrow.h) * .5f);
            txt_desenhar(label, cx - label.w * .5f, y0 + d + 20);
          } else { TxtLinha ls = txt_linha(TXT_TITULO2, "\xe2\x86\x92",
                                    236, 237, 242, 255);
            // Casa (2026-12-18): one white texture whose alpha follows the focus (~190 at rest), instead of the
            // colour flipping at f = 0.5 mid-animation and rasterising a second texture.
            TxtLinha lr = txt_linha(TXT_ROW_TITULO, "Ver tudo", 255, 255, 255, 255);
            float bloco = ls.h + 14.0f + lr.h;
            float by = py + (h - bloco) * 0.5f;
            txt_desenhar_alpha(ls, px + (w - ls.w) * 0.5f, by, 0.95f);
            txt_desenhar_alpha(lr, px + (w - lr.w) * 0.5f,
                               by + ls.h + 14.0f, 0.76f + 0.24f * anim_clamp(f, 0.0f, 1.0f)); }
          veuFileira(r, r0, raio);   // Casa (2026-12-17): row without the focus at 70%
        }
      }

      const float numA = tipo == FILEIRA_TOP10_NUM ? numeraisAlfa(r, agora) : 0.0f;
      // ITEM 4 (plx): refusal at the point of the request. The row says whether it is in motion (threshold MOVING_SPEED = 120 px/s, the same as the grid) and marks the cards off screen; the cache refuses only a NEW request for that art while the row runs, before queuing network/decode. When still, nothing is refused.
      tex_grade_movendo(fabsf(velX[r]) > 120.0f);
      // The direction, in cards per frame, feeds level 3 (the side that comes in) and the row's tex_lookahead_mover.
      tex_grade_velocidade(velX[r] / passo);
      // Keep partial posters moving inside the strip, with the row's vertical clip.
      if (tipo == FILEIRA_HEROI_DIVIDIDO) {
        float left = homeConteudoX() + bordaX(r) + divPainelW() + NV_DIV_VAO;
        gfx_recorte(left, corte, divididoDireita() - left, NV_TELA_H - corte);
      }
      // Casa (2026-12-18): where the focused (or remembered) Continue card sits, for operaCwInfo below.
      float cwInfoX = 0.0f; const CatItem *cwInfoItem = NULL;
      const int cwInfoCol = !operaCw(tipo) ? -1 : foco.fileira == r ? foco.coluna : foco.colunaLembrada[r];
      for (int passe = 1; passe < 2; passe++) {
        for (int c = 0; c < fileiras[r].n; c++) {
          float f = animFoco[r][c];
          if (passe == 0 && f < 0.01f) continue;
          float esc = 1.0f + escalaDe(tipo) * f;
          // Casa (2026-12-13): Continue watching on the Nuviofy home keeps its box and swells as a block.
          const int emBloco = cwNuv(tipo);   // Casa (2026-12-18): not Opera's posters
          float zoom = cwEscala(r, c);
          if (emBloco) {
            esc = 1.0f;
            if (r == foco.fileira && c == foco.coluna) zoom *= okEscala();
          } else
          if (r == foco.fileira && c == foco.coluna) esc *= okEscala();
          float w = lw * esc, h = artH * esc;
          // RESTING EXPANSION. `abre` is only non-zero on the focused card of this row; the ones AFTER it are pushed by the same measure.
          //
          // The height does not enter the calculation: on the reference it does not change, and the card grows only to the right from a fixed left edge.
          float *expMixP = NULL;
          float abre = expAbreDe(r, c, &expMixP);
          float larguraAberta = artH * esc * NV_EXP_ASPECTO;
          // Cascade: delay by the VISIBLE column, not the absolute one. A row scrolled until column 20 enters through the first card on the screen.
          float entra = 1.0f;
          if (filEntraEm[r]) {
            int c0 = passo > 0.0f ? (int)(scrollX[r] / passo) : 0;
            int ordem = c - c0;
            if (ordem < 0) ordem = 0;
            if (ordem > NV_ENTRA_MAX_COL) ordem = NV_ENTRA_MAX_COL;
            entra = revela_entra(filEntraEm[r], ordem * NV_ENTRA_PASSO_MS, agora);
          }
          gfx_opacidade_grupo = grupoFil * entra;
          float empurra = 0.0f;
          // The push is measured on the open card WITH its focus scale, not on the scale-1 one: the open one measures artH*escF*16/9 and the push counted artH*16/9. (escF-1)*artH*16/9 ≈ 40 px was missing, and the neighbour on the right stayed under the open one ("some cards, when they open, sit over the other", 20/09/2026). With the neighbour pushed by the right measure, only the normal margin of a focused card is left over.
          // Casa (2026-12-12): the cards still closing push as well, each by what is left of its opening.
          for (int i = -1; i < nExpFecha; i++) {
            int er = i < 0 ? expFileira : expFecha[i].r, ec = i < 0 ? expColuna : expFecha[i].c;
            float ea = i < 0 ? expAbre : expFecha[i].abre, escF;
            if (er != r || ec < 0 || ec >= c || ea <= 0.0f) continue;
            escF = 1.0f + escalaDe(tipo) * animFoco[r][ec];
            empurra += (artH * escF * NV_EXP_ASPECTO - lw * escF) * ea;
          }
          if (abre > 0.0f) w = lw * esc + (larguraAberta - lw * esc) * abre;
          float cx = homeFileiraX(r, c) + lw * 0.5f
                   + empurra + (w - lw * esc) * 0.5f + xOffTipo(tipo);
          if (tipo == FILEIRA_PALCO) { palcoGeo(r, c, lw, &cx, &esc); if (r == foco.fileira && c == foco.coluna) esc *= okEscala(); w = lw * esc; h = artH * esc; }
          // No lifting: on the web the focused card does not leave its place. What shifts here is only the entry cascade, and only while it lasts.
          float cy = cardY + artH * 0.5f + (1.0f - entra) * NV_ENTRA_DY;
          if (cx + w * 0.5f < -lw || cx - w * 0.5f > NV_TELA_W + lw * 0.5f) continue;
          // SPLIT HERO: what has already passed stays behind the panel (painted afterwards).
          if (tipo == FILEIRA_HEROI_DIVIDIDO && !divididoCartazVisivel(r, cx, w)) continue;
          // Card COMPLETELY off screen (but inside the cull band that is still drawn): LEVEL 2, always refused, EXCEPT on the side the scroll comes in from (LEVEL 3): that card becomes visible within the next frames, and refusing it is the "poster that loads late in front". The focused one never counts as off screen.
          tex_pedido_fora(
            (cx + w * 0.5f < 0.0f || cx - w * 0.5f > NV_TELA_W) &&
            !(r == foco.fileira && c == foco.coluna)
              ? ((velX[r] > 0.0f && cx > NV_TELA_W) ||
                 (velX[r] < 0.0f && cx < 0.0f) ? 3 : 2)
              : 0);
          float px = cx - w * 0.5f, py = cy - h * 0.5f;
          // The focus can enlarge the card. In 4:3 it cannot rise over the row title: the expansion goes downward, preserving the visual separation of the reference.
          if (tipo == FILEIRA_DESTAQUE_QUADRADO && py < cardY) py = cardY;

          if (passe == 0) {
            // No shadow. It existed to separate the card from the background, but over coloured art it becomes a dark halo around the focused item, and the device does not have that: there the focus is marked by scale and brightness.
            (void)f;
            continue;
          }
          // Where the card really is on the screen (the menu and the opening start from here).
          const GfxRect naTv = { cx - w * zoom * 0.5f, cy - h * zoom * 0.5f, w * zoom, h * zoom };
          if (emBloco) alvoCard(naTv.x, naTv.y, naTv.w, naTv.h, r, c);
          else
          alvoCard(px, py, w, h, r, c);

          const int idxCat = fileiraItemIndice(&fileiras[r], c);
          // Dinamica TOP 10: the numeral lives in the gap to the left of the poster, and the poster, drawn afterwards, covers its right tip, as on Apple TV. Large (~60% of the poster's height, TXT_RANK_GRANDE), with no shadow: over the dark background it needs no separation, and an offset shadow read as a sticker. The base of the figure sits on the base of the poster. The "10" shrinks to fit the gap instead of invading the previous poster. It only appears when all ten already exist as textures (numeraisAlfa): they come in together, never one by one.
          if (tipo == FILEIRA_TOP10_NUM && numA > 0.003f)
            desenhaNumeral(fileiraRanking(&fileiras[r], c), px, py, h, passo - lw - NV_TOP10_NUM_FOLGA, numA);
          if(tipo==FILEIRA_TOP10 && fileiras[r].stackN) {
            desenhaPilha(&fileiras[r], c, fileiras[r].stackN, px, py, h, 1.0f);
            if(foco.fileira==r)temItemFoco=0;
            continue;
          }
          if(tipo==FILEIRA_SOCIAL && fileiras[r].ini<0) {
            // EMPTY STATE IN THE HIGHLIGHT COLOUR (not in a fixed purple), with the ink that contrasts with it; without repeating "Entre amigos", which is already the row's title just above (home review, 29/09/2026).
            GfxRect b={px,py,w,h};
            float ar,ag,ab; ajustes_acento(&ar,&ag,&ab);
            int t1=ajustes_tinta_foco(), t2=ajustes_tinta_foco2();
            gfx_cor(b,.055f,ar,ag,ab,1);
            if(f>.01f)gfx_rect(b,0,GFX_ANEL,0,.008f,0,.055f,t1/255.0f,t1/255.0f,t1/255.0f,f);
            txt_desenhar(txt_linha_corta(TXT_CALLOUT,"Nenhuma atividade disponível agora.",t1,t1,t1,255,w-48),px+24,py+24);
            txt_bloco(TXT_CAPTION,i18n("Siga pessoas no Trakt ou adicione amigos do Nuvio."),t2,t2,t2,px+24,py+91,w-48,30.0f,1.0f,2);
            txt_desenhar(txt_linha_corta(TXT_CAPTION,"OK · Conferir conexão",t1,t1,t1,255,w-48),px+24,py+h-50);
            if(foco.fileira==r)temItemFoco=0;
            continue;
          }
          const CatItem *cItem = cat_item_exato(idxCat);
          // LOGO OF THE OPEN CARD ALREADY ON FOCUS. It used to be requested only when the card opened (abre > 0), after the expansion delay: the download only started there, and the logo appeared behind the card. Requesting it now, at the width of the OPEN card (the same as the drawing below), uses that delay to download and decode, and does not promote later on a different width.
          if (cItem && cItem->logo[0] && abre <= 0.01f && r == expFileira &&
              c == expColuna && ajustes_expandir_poster() && podeExpandir(r)) {
            float wFim = artH * (1.0f + escalaDe(tipo)) * NV_EXP_ASPECTO;
            const char *uP = artehero_logo_sessao_larg(cItem, wFim * 0.65f);
            if (uP) (void)tex_obter_logo_larg(uP, wFim * 0.65f);
          }
          if(tipo==FILEIRA_SOCIAL && cItem) {
            if(foco.fileira==r)temItemFoco=0;
            // Social activity needs context, not a second hero. No panel and no outline: the neutral stage of the home does the background's work. The image has a smaller editorial role, a thumbnail of the work, while authorship and action breathe directly on the screen.
            const float conteudoTopo=py+24.0f;
            const float conteudoBase=py+h-24.0f;
            const float arteW=134.0f;
            const float arteX=px+w-24.0f-arteW;
            const char *thumbPath=arte_por_formato(cItem,0);
            if(thumbPath){GLuint thumb=tex_obter_larg(thumbPath,arteW);
              if(thumb){GfxRect tr={arteX,conteudoTopo,arteW,conteudoBase-conteudoTopo};
                gfx_tex_aspect_atual=tex_aspecto(thumbPath);
                gfx_rect(tr,thumb,GFX_CARD,0,0,0,.055f,0,0,0,1);gfx_tex_aspect_atual=0;
              }
            }
            // Larger avatar, centred on the same vertical band as the art. The common axis gives the composition the look of an editorial sheet, instead of a loose avatar at the top and a separate thumbnail below.
            float d=120.0f, ax=px+24.0f, ay=py+(h-d)*.5f;
            GfxRect avatar={ax,ay,d,d};
            GLuint foto=cItem->socialAvatar[0]?tex_obter_larg(cItem->socialAvatar,220):0;
            // The focus is a disc behind the image, never a stroke on top. This way the two circumferences share the same centre and the ring stays uniform, including at the upper limit of the row.
            float pad=5.0f*f;
            if(f>.01f)gfx_rect(avatar,0,GFX_DISCO,0,0,0,0,.96f,.96f,.98f,f);
            GfxRect miolo={ax+pad,ay+pad,d-pad*2,d-pad*2};
            gfx_rect(miolo,0,GFX_DISCO,0,0,0,0,.15f,.16f,.18f,1);
            if(foto){gfx_tex_aspect_atual=tex_aspecto(cItem->socialAvatar);
              gfx_rect(miolo,foto,GFX_AVATAR,0,0,0,0,1,1,1,1);gfx_tex_aspect_atual=0;}
            else {char inicial[8]="?";const char *nome=cItem->socialNome[0]?cItem->socialNome:cItem->pais;
              if(nome[0]){size_t z=1;while(z<4 && (nome[z]&0xc0)==0x80)z++;memcpy(inicial,nome,z);inicial[z]=0;}
              TxtLinha l=txt_linha(TXT_TITULO2,inicial,235,236,240,255);txt_desenhar(l,ax+(d-l.w)*.5f,ay+(d-l.h)*.5f);}
            float tx=ax+d+24.0f,tw=thumbPath?arteX-tx-24.0f:w-192.0f;
            TxtLinha nome=txt_linha_corta(TXT_CW_TITULO,cItem->socialNome[0]?cItem->socialNome:cItem->pais,245,245,247,255,tw);
            txt_desenhar(nome,tx,conteudoTopo);
            TxtLinha acao=txt_linha_corta(TXT_MINI,cItem->socialAcao[0]?i18n(cItem->socialAcao):cItem->provNome,181,185,196,255,tw);
            txt_desenhar(acao,tx,conteudoTopo+38.0f);
            TxtLinha titulo=txt_linha_corta(TXT_CW_META,cItem->titulo,228,231,239,255,tw);
            txt_desenhar(titulo,tx,conteudoTopo+92.0f);
            TxtLinha ep=txt_linha_corta(TXT_MINI,(cItem->temporada||!strcmp(cItem->tipo,"series"))?cItem->direcao:i18n("Filme"),181,185,196,255,tw);
            txt_desenhar(ep,tx,conteudoTopo+130.0f);
            TxtLinha fonte=txt_linha_corta(TXT_MINI,cItem->provNome[0]?cItem->provNome:"Trakt",155,161,174,255,tw);
            txt_desenhar(fonte,tx,conteudoBase-14.0f);
            if(f>.1f){TxtLinha ver=txt_linha(TXT_MINI,"Ver perfil",235,237,244,255);txt_desenhar_alpha(ver,tx,conteudoBase-40.0f,f);}
            continue;
          }
          if (tipo == FILEIRA_FICHA) {
            desenhaFicha(cItem, px, py, w, h, f);
            w = h * 2.0f / 3.0f;   // daqui em diante, o cartaz
          }
          const char *caminho = NULL;
          // A LANDSCAPE card asks for landscape art. On the web the poster of the landscape card comes from `landscapePoster` -> `background` -> `backdrop` -> `poster` (homeScreen.js:3155), not from the 2:3 poster: using the portrait here would make the shader crop everyone's head to fit 16:9.
          // When open, the card shows the LANDSCAPE art: that is what it opens for. The switch happens halfway, when the frame already has a 16:9 width and the portrait would start being cropped badly.
          // Casa (2026-12-18): Opera's Continue is a standing poster that opens into the episode's still (operaCw).
          caminho = arte_por_identidade(idxCat,
                                        operaCw(tipo) ? (abre > 0.5f ? 3 : 0)
                                        : (tipo == FILEIRA_CONTINUE || tipo == FILEIRA_RETORNO) ? 3
                                        : (abre > 0.5f || deitado));
          // Home (01/12): the card that opens DISSOLVES from the portrait art to the landscape one, instead of switching abruptly halfway (the "scattino" the owner saw, worse when the landscape one had not yet arrived and the card blinked empty). The landscape one is requested already on focus, during the delay.
          // Casa (2026-12-12): both arts are always requested at a FIXED width. The portrait asked at
          // the growing one passed the 25% margin and was decoded and uploaded again in the middle of
          // the movement: that upload was the stutter.
          const char *caminhoBase = NULL; GLuint tBase = 0, tExp = 0; float mistura = 1.0f;
          int expCartao = 0;
          if (!deitado && expMixP && tipo != FILEIRA_PALCO && ajustes_expandir_poster() && podeExpandir(r) &&
              (abre > 0.0f || (!focoHero && focus_indice(&foco, r, c)))) {
            const char *cv = arte_por_identidade(idxCat, 0), *ch = arte_por_identidade(idxCat, operaCw(tipo) ? 3 : 1);
            float escF = 1.0f + escalaDe(tipo);
            GLuint tv = cv ? tex_obter_larg_qualquer(cv, lw * escF) : 0;
            GLuint th = ch && (!cv || strcmp(cv, ch)) ? tex_obter_larg_qualquer(ch, artH * escF * NV_EXP_ASPECTO) : 0;
            if (r == expFileira && c == expColuna) {
              int logoOk = 1;
              if (th && cItem && cItem->logo[0] && agora - expDesde < EXP_LOGO_MS) {
                const char *uP = artehero_logo_sessao_larg(cItem, artH * escF * NV_EXP_ASPECTO * 0.65f);
                logoOk = !uP || tex_obter_logo_larg_qualquer(uP, artH * escF * NV_EXP_ASPECTO * 0.65f) != 0;
              }
              expPronta = th && logoOk;
            }
            // Casa (2026-12-14): the dissolve follows the opening both ways, and is over a little before
            // it. The landscape keeps its scale while the frame widens over it, so nothing in it moves.
            float alvo = th ? anim_clamp(abre / NV_EXP_MISTURA, 0.0f, 1.0f) : 0.0f;
            if (!th || ajustes_animacoes_reduzidas()) *expMixP = alvo;
            else if (*expMixP < alvo) *expMixP = fminf(alvo, *expMixP + expDt * 5.0f);
            else *expMixP = fmaxf(alvo, *expMixP - expDt * 5.0f);
            mistura = *expMixP * *expMixP * (3.0f - 2.0f * *expMixP);
            expCartao = 1;
            if (th && (mistura > 0.004f || !tv)) {
              caminho = ch; tExp = th;
              if (tv && mistura < 0.999f) { caminhoBase = cv; tBase = tv; }
            } else { caminho = cv ? cv : ch; tExp = tv; }
          }

          // `!focoHero` IS THE CONDITION THAT WAS MISSING HERE, and it is the same defect that the focus ring had already solved ten lines above (line 1747).
          //
          // With the highlight focused, `foco` keeps pointing at row 0, column 0: it is not zeroed, so that going down brings the person back to where they left from. This block runs AFTER the highlight in the same frame (cards are drawn below it), so it overwrote the itemFoco that the highlight had just filled.
          //
          // Effect reported by the owner: "the hero always selects the first film, no matter which one shows". It was literal: OK always opened the first card of the first row, because it was the last to write itemFoco before app.c read it.
          if (!focoHero && focus_indice(&foco, r, c)) {
            GfxRect aqui = emBloco ? naTv : (GfxRect){ px, py, w, h };
            itemFoco.indice = idxCat;
            itemFoco.rect   = aqui;
            itemFoco.arte   = caminho;
            itemFoco.titulo = cItem ? cItem->titulo : NULL;
            itemFoco.genero = cItem ? cItem->genero : NULL;
            itemFoco.meta   = cItem ? cItem->meta : NULL;
            publicarItemFoco();
          }
          // Requests at the card's REAL width: this row is the one that multiplies. With the single 640 ceiling each poster cost 2.4 MB and the cache overflowed with ~40 textures, evicting what was still on the screen.
          GLuint t = expCartao ? tExp : caminho ? tex_obter_larg(caminho, tipo == FILEIRA_PALCO ? lw : w) : 0;
          // ART ARRIVING: only fades whoever was seen waiting (revela.h).
          float aArte = revela_arte(&revArte[r][c], t != 0, agora);
          // FOCUS RING: 4 px of #FFFFFF, OUTSIDE the art.
          //
          // It was 2 px of #f5f5f5, taken from the `box-shadow` of the WEB app. MEASURED on the reference device (TCL, same card, same row): 4 solid px of #FFFFFF, x 102->105 without a ramp. Ours measured 2 px with antialiasing (#A1A1A2 -> #C6C6C7 -> #E3E3E4 -> #F3F3F3), and the ramp was already getting into the art.
          //
          // At 3 m of distance, 2 soft grey px against 4 solid white px is the difference between seeing where you are and hunting for the focus on the screen. The same value appears on the episode card and the details button in the reference: it is ONE number for the whole app (NV_DETW_ANEL already was 4 and was only used on the details page).
          const float raio = raioDe(w, h);
          // No card mode: the focused poster tells the step whether it receives the trailer (see cartaoTrailerPode/Serve) and, with it playing, opens the hole.
          float trailerCard = 0.0f;
          if (!focoHero && focus_indice(&foco, r, c) && cItem &&
              tipo != FILEIRA_CONTINUE && tipo != FILEIRA_RETORNO &&
              tipo != FILEIRA_SOCIAL && tipo != FILEIRA_CATALOGOS &&
              tipo != FILEIRA_HEROI) {
            int expande = ajustes_expandir_poster() && podeExpandir(r) &&
                          r == expFileira && c == expColuna;
            int deitadoJa = h > 1.0f && w / h >= NV_CARTAO_TRAILER_ASP;
            // WHOLE ON SCREEN: the plane never receives a rectangle outside it (on the .tpk, #188/#195, it would show what is behind the app). A poster that leaves the screen while playing stops being served, and the step closes the trailer.
            int naTela = px >= 0.0f && py >= 0.0f && px + w <= NV_TELA_W && py + h <= NV_TELA_H;
            cartaoTrailerItem = idxCat;
            cartaoTrailerRect = (GfxRect){ px, py, w, h };
            cartaoTrailerPode = naTela && (deitadoJa || expande);
            cartaoTrailerServe = naTela && deitadoJa && (!expande || abre >= 0.999f);
            trailerCard = cartaoTrailerAlpha(idxCat, agora);
          }
          CartaoFoco ck = { r, c, tipo, cItem, caminho, t, aArte, deitado, rotuloFora, abre, esc, f,
                            px, py, w, h, (!focoHero && focus_indice(&foco, r, c)) ? varreFoco : 0.0f,
                            trailerCard, caminhoBase, tBase, mistura, abre > 0.0f, zoom };
          pintarCartao(&ck, raio);
          if (operaCw(tipo) && c == cwInfoCol) { cwInfoX = px; cwInfoItem = cItem; }
          // "FIRST ROW PAINTED" MARKER (#7 of the performance handoff, 05/10). "first row of the network ready" and "network catalogue published" (descoberta.c) measure when the DATA is ready; nothing measured when it reached the PIXELS. Without this milestone the window the person feels at start-up cannot be measured between publishing and painting ("hero without art on time" is the biggest field pain measured in D1). Here, on the first NORMAL card of a real row that was PAINTED (pintarCartao above): once per session, on the first card. Painting a whole row just to mark it would delay the number the marker exists to measure. Hero/social/top10 do not count: they do not represent the home's common row.
          if (tPrimeiraFileiraPintada < 0 && tipo != FILEIRA_SOCIAL &&
              tipo != FILEIRA_TOP10 && !focoHero) {
            tPrimeiraFileiraPintada = (int)agora;
            marco("primeira fileira pintada");
          }
          if (!focoHero && focus_indice(&foco, r, c)) { cartaoFoco = ck; cartaoFocoRaio = raio; temCartaoFoco = 1;
            cartaoFoco.caminhoBase = NULL; cartaoFoco.tBase = 0; cartaoFoco.mistura = 1.0f;
            snprintf(cartaoFocoArte, sizeof cartaoFocoArte, "%s", caminho ? caminho : "");
            cartaoFoco.caminho = caminho ? cartaoFocoArte : NULL; }


          // Casa (2026-12-15): the held OK: a light that runs along the edge of the card (it was a thin bar with a text on it).
          if (cliqueNoCard(r, c)) {
            const float zw = w * zoom, zh = h * zoom;
            desenhaClique((GfxRect){ cx - zw * 0.5f, cy - zh * 0.5f, zw, zh }, raio * zh, corte);
            if (tipo == FILEIRA_HEROI_DIVIDIDO) {   // this row has its own clip
              float left = homeConteudoX() + bordaX(r) + divPainelW() + NV_DIV_VAO;
              gfx_recorte(left, corte, divididoDireita() - left, NV_TELA_H - corte);
            }
          }
          if (pressaoNoCard(r, c)) {
            const float zw = w * zoom, zh = h * zoom;
            desenhaAnelPressao((GfxRect){ cx - zw * 0.5f, cy - zh * 0.5f, zw, zh }, raio * zh, corte);
            if (tipo == FILEIRA_HEROI_DIVIDIDO) {   // this row has its own clip
              float left = homeConteudoX() + bordaX(r) + divPainelW() + NV_DIV_VAO;
              gfx_recorte(left, corte, divididoDireita() - left, NV_TELA_H - corte);
            }
          }
        }
      }
      if (tipo == FILEIRA_HEROI_DIVIDIDO)
        gfx_recorte(0.0f, corte, NV_TELA_W, NV_TELA_H - corte);
      tex_pedido_fora(0);
      if (cwInfoItem && animFocoFil[r] > 0.01f) {
        const float wAberta = artH * (1.0f + escalaDe(tipo)) * NV_EXP_ASPECTO;
        gfx_opacidade_grupo = grupoFil;
        operaCwInfo(cwInfoItem, cwInfoX, cardY + artH * (1.0f + escalaDe(tipo) * 0.5f) + 16.0f,
                    // Casa (2026-12-18): a fixed width while the row scrolls to open the card, or the plot reflows.
                    ajustes_expandir_poster() ? wAberta : fminf(wAberta, NV_TELA_W - NV_OPERA_X - cwInfoX),
                    animFocoFil[r]);
      }
      // IN MOTION: requests the art of the next card that is going to enter the edge, before the scroll reaches it. Still, the rest lookahead covers it.
      { static TexLookahead lado[MAX_FIL];
        int d = tex_lookahead_mover(&lado[r]);
        if (d) {
          // One step beyond the card that ALREADY enters the edge from the front: that one has already been requested as level 3 (or is on screen); the prefetch anticipates the next one.
          int c2 = (int)(scrollX[r] / passo) +
                   (d > 0 ? (int)(NV_TELA_W / passo) + 2 : -2);
          // Casa (2026-12-18): AHEAD OF THE MOVEMENT. One fixed card was not enough on the Mi Box: scrolling fast, the
          // cards came in grey for ~3 s. The reach grows with the speed (the cards the row covers in NV_PRECARGA_S, up
          // to NV_PRECARGA_MAX), nearest first: each call asks for the first one not yet in the cache.
          int alcance = 1 + (int)(fabsf(velX[r]) * NV_PRECARGA_S / passo);
          if (alcance > NV_PRECARGA_MAX) alcance = NV_PRECARGA_MAX;
          for (int j = 0; j < alcance; j++, c2 += d > 0 ? 1 : -1) {
            if (c2 < 0 || c2 >= fileiras[r].n) break;
            int idx2 = fileiraItemIndice(&fileiras[r], c2);
            if (tex_lookahead_pedir_mov(arte_por_identidade(idx2,
                  operaCw(tipo) ? 0 : (tipo == FILEIRA_CONTINUE || tipo == FILEIRA_RETORNO) ? 3 : deitado),
                  lw)) break;
          }
        }
      }
      // Casa (2026-12-18): a short focused row is loaded whole, from the focused card outwards (see tex_precarga_fila),
      // so a fast scroll finds every card ready. One request per frame at most; cards already in the cache are skipped.
      // A row found complete is checked again only every half second (or when the row, its size or the focus change),
      // so a full row does not cost n cache lookups every frame.
      if (r == foco.fileira && !focoHero && fileiras[r].n <= NV_PRECARGA_FILA_MAX) {
        static int cheiaFil = -1, cheiaN, cheiaCol; static Uint32 cheiaEm;
        const int base = foco.coluna, n = fileiras[r].n;
        if (cheiaFil != r || cheiaN != n || cheiaCol != base || agora - cheiaEm >= 500u) {
          int k;
          for (k = 0; k < 2 * n; k++) {   // base, base+1, base-1, base+2, base-2, ...
            const int c3 = base + ((k & 1) ? (k + 1) / 2 : -(k / 2));
            if (c3 < 0 || c3 >= n) continue;
            const int idx3 = fileiraItemIndice(&fileiras[r], c3);
            if (tex_precarga_fila(arte_por_identidade(idx3,
                  operaCw(tipo) ? 0 : (tipo == FILEIRA_CONTINUE || tipo == FILEIRA_RETORNO) ? 3 : deitado), lw) >= 0)
              break;
          }
          if (k >= 2 * n) {
            if (cheiaFil != r || cheiaN != n) printf("[precarga-fila] fila=%d n=%d completa\n", r, n);
            cheiaFil = r; cheiaN = n; cheiaCol = base; cheiaEm = agora;
          } else cheiaFil = -1;
        }
      }
      // Casa (2026-12-12): the landscape art of the cards one key away is warmed while nothing else
      // is loading (tex_lookahead_pedir refuses otherwise), so the next one opens with it in hand.
      if (ajustes_expandir_poster() && podeExpandir(r) && fabsf(velX[r]) < 240.0f &&
          r >= foco.fileira - 1 && r <= foco.fileira + 1) {
        static const int VIZ[4] = { 1, -1, 2, 0 };
        const float wA = artH * (1.0f + escalaDe(tipo)) * NV_EXP_ASPECTO;
        const int aqui = r == foco.fileira, base = aqui ? foco.coluna : foco.colunaLembrada[r];
        for (int i = aqui ? 0 : 3; i < 4; i++) {
          int cV = base + VIZ[i];
          const char *chV;
          if (cV < 0 || cV >= fileiras[r].n) continue;
          chV = arte_por_identidade(fileiraItemIndice(&fileiras[r], cV), operaCw(tipo) ? 3 : 1);
          if (chV && tex_lookahead_pedir(chV, wA)) break;
        }
      }
      gfx_opacidade_grupo = grupoFil;
      if (tipo == FILEIRA_LINHA_TEMPO) desenhaLinhaTempo(r, y, cardY + artH, passo, lw, agora);
      // The single neighbour gradient is fused into the spotlight quad.
      if (tipo == FILEIRA_PALCO) palcoFicha(r, cardY, lw, artH);
      if (tipo == FILEIRA_HEROI_DIVIDIDO) desenhaDividido(r, cardY);
    } else if (tipo == FILEIRA_LINHA_TEMPO) tempoEntraEm[r] = 0;   // off-screen: redraws on return
    y += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r) + fileiraGap();
  }

  // AFTER THE LAST ROW: the notice that there is more catalogue than would fit.
  //
  // The row limit cuts what is REQUESTED from the network, and that is deliberate (seven rows must cost seven GETs). What must NOT happen is the person losing a row they had and having no way of knowing why: that was the report in issue #11, "recommended no longer showing up like before".
  //
  // HERE and not at the top: this is where whoever is looking for the missing row will end up. The scroll is aimed at the focused row, so this line appears precisely when the focus reaches the last one, with ~160 px to spare below it.
  //
  // The text says THE WAY and not just the fact. "There are more catalogues" without saying where to change it would inform and not resolve.
  { int fora = desc_catalogos_fora() + cortadasPeloLimite;
    if (fora > 0 && nFileiras > 0 && !fileirasOcultas && !vazioQr) {
      char aviso[160];
      snprintf(aviso, sizeof aviso,
               fora == 1 ? i18n("Cabe %d fileira a mais aqui")
                         : i18n("Cabem %d fileiras a mais aqui"), fora);
      TxtLinha l = txt_linha(TXT_CAPTION, aviso, 196, 199, 208, 255);
      txt_desenhar_alpha(l, homeConteudoX(), y, 0.92f * (1.0f - cinema));
      { TxtLinha c = txt_linha(TXT_CAPTION2,
                               "Ajustes  ·  Fileiras da Home  ·  Limite de fileiras",
                               150, 152, 160, 255);
        txt_desenhar_alpha(c, homeConteudoX(), y + l.h + 6.0f, 0.92f * (1.0f - cinema)); }
    } }

  // EXIT QUESTION. It stays on top of everything and disappears by itself in 3 s; the second Back within the window is what closes it (see home_evento).
  if (sairPerguntadoEm && SDL_GetTicks() - sairPerguntadoEm <= HOME_SAIR_MS) {
    TxtLinha t = txt_linha(TXT_CAPTION,
                           "Aperte Voltar de novo para sair do aplicativo",
                           232, 234, 240, 255);
    GfxRect caixa = { (NV_TELA_W - t.w - 56.0f) * 0.5f, NV_TELA_H - 118.0f,
                      t.w + 56.0f, t.h + 28.0f };
    gfx_vidro_ou_solido(caixa, 14.0f / caixa.h, GFX_VIDRO_DENS, 1.0f, 0.10f, 0.10f, 0.12f, 0.96f);
    txt_desenhar_alpha(t, caixa.x + 28.0f, caixa.y + 14.0f, 0.98f);
  }

  gfx_opacidade_grupo=1;
  // The top mask belongs to the row viewport and follows its transitions.
  if (!fileirasOcultas && !vazioQr && corte < 96.0f &&
      !focoHero && foco.fileira >= 0 && foco.fileira < nFileiras &&
      (fileiras[foco.fileira].tipo == FILEIRA_HEROI ||
       fileiras[foco.fileira].tipo == FILEIRA_HEROI_DIVIDIDO)) {
    float alpha = (1.0f - pd) * (1.0f - cinema);
    float cor[3] = { NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B };
    int dinamica = layoutHome() == HOME_LAYOUT_DINAMICA;
    if (dinamica) memcpy(cor, dinCor, sizeof cor);
    gfx_recorte(0, corte, NV_TELA_W, 96.0f - corte);
    if (dinamica && dinQueda != 1.0f) {
      // Preserve the full-screen background gradient inside the mask viewport.
      gfx_rect((GfxRect){0, 0, NV_TELA_W, NV_TELA_H}, 0, GFX_FUNDO_DIN,
               dinQueda, 43.2f / NV_TELA_H, 96.0f / NV_TELA_H, 0,
               cor[0], cor[1], cor[2], alpha);
    } else {
      if (alpha == 1.0f) {
        gfx_recorte(0, corte, NV_TELA_W, fmaxf(0, 43.2f - corte));
        glClearColor(cor[0], cor[1], cor[2], 1);
        glClear(GL_COLOR_BUFFER_BIT);
        gfx_recorte(0, corte, NV_TELA_W, 96.0f - corte);
      } else {
        gfx_cor((GfxRect){0, 0, NV_TELA_W, 43.2f}, 0,
                cor[0], cor[1], cor[2], alpha);
      }
      gfx_rect((GfxRect){0, 43.2f, NV_TELA_W, 52.8f}, 0, GFX_VEU_CSS, 0, 1, 1, 0,
               cor[0], cor[1], cor[2], alpha);
    }
  }
  // GIVES THE EDGE BACK on leaving: the variable is global, and the details page, the search and the library also draw GFX_CARD. The adjustment is "on the Home", so it must not leak into the other screens: the same discipline as gfx_opacidade_grupo just above.
  gfx_borda_foco_atual = 1.0f;
  gfx_sem_recorte();

  static TexLookahead adiante;
  int parado = tex_lookahead_parado(&adiante, scrollY);
  for (int r = 0; r < nFileiras; r++)
    if (fabsf(velX[r]) > 0.25f) parado = 0;
  cartazcor_passo(parado);   // Casa (2026-12-18): saves the poster colours, only with the home still
  // Casa (2026-12-18): THE GREY METER (owner, 18/12: "never the grey"). Every 30 s, if any card waited for its
  // art, one line with how many card-frames and frames waited and the cache's memory, to measure on the TV
  // whether the preloading keeps up instead of guessing.
  {
    static Uint32 desde; static long cartoes, quadros, total;
    Uint32 agora = SDL_GetTicks();
    total++;
    if (cinzaQuadro) { cartoes += cinzaQuadro; quadros++; }
    cinzaUltimo = cinzaQuadro;
    cinzaQuadro = 0;
    if (!desde) desde = agora;
    if (agora - desde >= 30000u) {
      if (quadros) {
        int nIt = 0, nPend = 0, nQ = 0; long bytes = 0, bQ = 0;
        tex_estatisticas(&nIt, &nPend, &bytes, &nQ, &bQ);
        printf("[tex] espera: %ld cartao(oes)-quadro em %ld de %ld quadros; cache %ld/%ld MB, %d itens, %d em voo\n",
               cartoes, quadros, total, bytes >> 20, tex_orcamento_bytes() >> 20, nIt, nPend);
        fflush(stdout);
      }
      desde = agora; cartoes = quadros = total = 0;
    }
  }
  if (parado && pd <= 0.001f && cinema <= 0.001f) {
    int primeira = -1, ultima = -1;
    float fy = topoFil - scrollY + bordaPag.x;
    for (int r = 0; r < nFileiras; r++) {
      if (fy < NV_TELA_H + 200 && fy + NV_LEGACY_ROW_HEAD_H + alturaFil(r) > -200) {
        if (primeira < 0) primeira = r;
        ultima = r;
      }
      fy += NV_LEGACY_ROW_HEAD_H + alturaTotalFil(r) + fileiraGap();
    }
    int dir = adiante.direcao < 0 ? -1 : 1, pediu = 0;
    // Casa (2026-12-18): after the rows ahead, ONE row behind too (owner, 18/12: "like Debrid Stream, never the
    // grey"): going back up after a long scroll down found the row just above evicted and grey.
    const int nRes = tex_residencia_fileiras();
    for (int passo = 1; primeira >= 0 && passo <= nRes + 1 && !pediu; passo++) {
      int r = passo <= nRes ? (dir > 0 ? ultima : primeira) + passo * dir
                            : (dir > 0 ? primeira : ultima) - dir;
      if (r < 0 || r >= nFileiras) continue;
      // Casa (2026-12-18): the row behind only while it is still inside the cache's residency window around the
      // focus (tex_cache protects distance <= fileiras): further away it would be evicted and asked again forever.
      if (passo > nRes && abs(r - foco.fileira) > nRes) continue;
      TipoFileira tipo = fileiras[r].tipo;
      if (tipo == FILEIRA_SOCIAL || tipo == FILEIRA_CATALOGOS ||
          fileiraEhCanal(&fileiras[r])) continue;
      float lw = larguraFil(r);
      int deitado = editorial(tipo) || tipo == FILEIRA_LARGA || tipo == FILEIRA_HEROI ||
                    (tipo != FILEIRA_TOP10_NUM && tipo != FILEIRA_TOP10 &&
                     tipo != FILEIRA_CONTINUE && tipo != FILEIRA_POSTER_GRANDE && tipo != FILEIRA_HEROI_DIVIDIDO &&
                     ajustes_posteres_deitados());
      for (int c = 0; c < fileiras[r].n && !pediu; c++) {
        float x = homeFileiraX(r, c);
        if (x < -lw * 1.5f || x > NV_TELA_W + lw) continue;
        int idx = fileiraItemIndice(&fileiras[r], c);
        const char *cam = arte_por_identidade(idx,
          operaCw(tipo) ? 0 : (tipo == FILEIRA_CONTINUE || tipo == FILEIRA_RETORNO) ? 3 : deitado);
        pediu = tex_lookahead_pedir(cam, lw);
      }
    }
  }
}

// Safety net, not the main trigger. On a TV the app rarely leaves by this path: the Home key of the remote kills the process, and this path does not run. That is why the real save is the one at rest, in home_atualizar; this one only catches the case where the person moved the focus and left before completing the rest.
// Nothing to save (#95): the position on the home lives only while the app is open.
void home_encerrar(void) {
}
const char *home_perf_tag(void) {
  if (!focoHero && foco.fileira >= 0 && foco.fileira < nFileiras) {
    if (fileiras[foco.fileira].tipo == FILEIRA_PALCO) return "home-stage";
    if (fileiras[foco.fileira].tipo == FILEIRA_REDONDA) return "home-round";
  }
  return "home";
}
void home_perf_style_menu(void) {
  if (!perftv_enabled || focoHero || foco.fileira < 0 || foco.fileira >= nFileiras) return;
  const Fileira *f = &fileiras[foco.fileira];
  ctx_abrir_fileira(f->chave, f->titulo);
}
// Performance trace (main.c, [qd]): where the focus is in this frame.
const char *home_rastro_foco(void) {
  static char b[160];
  if (focoHero) snprintf(b, sizeof b, "hero");
  else if (foco.fileira >= 0 && foco.fileira < nFileiras)
    snprintf(b, sizeof b, "f%d/%d tipo=%d col=%d \"%.40s\"", foco.fileira, nFileiras,
             (int)fileiras[foco.fileira].tipo, foco.coluna, fileiras[foco.fileira].titulo);
  else snprintf(b, sizeof b, "f%d", foco.fileira);
  return b;
}
int home_retorno_vale(int indice, double posSeg, double durSeg) {
  double p;
  if (indice < 0 || durSeg <= 1.0) return 0;
  p = posSeg / durSeg;
  return p * 100.0 >= (double)ajustes_cw_minimo() && p * 100.0 < ajustes_cw_concluido();
}
void home_registrar_retorno(int indice, double posSeg, double durSeg) {
  int novo = home_retorno_vale(indice, posSeg, durSeg) ? indice : -1;
  if (novo != retomarIndice) { retomarIndice = novo; retomarRev++; }
  else if (novo >= 0) retomarRev++; // atualiza barra/tempo da mesma sessao
  const CatItem *c = novo >= 0 ? cat_item_exato(novo) : NULL;
  snprintf(retomarId, sizeof retomarId, "%s", c ? c->imdb : "");
}
const char *home_retomar_imdb(void) { return retomarId; }
// DISMISS the "Retomar agora" card (card menu). It forgets the title: the band disappears and does NOT come back on a republication (retomarId empty), only when a NEW exit from the player puts it back (home_registrar_retorno). Progress and sync are not touched. Whoever holds the title outside "Continuar assistindo" (cwretido) releases it on the app's next step (cwRetidoSincronizar) and puts it at the FRONT of the row, without redoing the rest.
void home_retomar_dispensar(void) {
  if (!retomarId[0] && retomarIndice < 0) return;
  retomarId[0] = 0;
  retomarIndice = -1;
  retomarRev++;
  printf("[home] cartao Retomar agora dispensado\n");
  fflush(stdout);
}
// Account/profile switch: the card belonged to the previous person. It releases the hold silently (without putting the title in front of the new person's Continue row).
void home_retomar_esquecer(void) {
  if (!retomarId[0] && retomarIndice < 0) return;
  retomarId[0] = 0;
  retomarIndice = -1;
  retomarRev++;
  cw_retido_definir("");
}
int home_quer_sair(void) { return sair; }

static int home_ancora_foco_(GfxRect *out) {
  if (!temAncoraFoco || !out) return 0;
  *out = ancoraFoco;
  return 1;
}

static int home_item_focado_(HomeItem *out) {
  if (!out || !temItemFoco || !perfis_sessao_atual(itemFocoSessao) ||
      itemFocoCatalogo != cat_revisao()) return 0;
  *out = itemFoco;
  return 1;
}

int home_n_artes(void) { return nBd; }
// When there is a catalogue, the art comes from it (in the right order, matched with the title); without a catalogue, it falls back to the folder scan.
const char *home_backdrop(int i) {
  const CatItem *c = cat_item_exato(i);
  return c && c->backdrop[0] ? c->backdrop : NULL;
}
const char *home_arte(int i) { return (nBd && i >= 0 && i < nBd) ? bd[i] : NULL; }

// Consumes the open request: whoever reads it resets it. This way OK is valid only once, even if the frame takes time.
// Casa (2026-12-15): opening a title closes the card's trailer video at once, but the hole stayed open for a few
// frames and the card went black under the page that grows out of it (Mi Box): the art comes back now.
int home_pediu_abrir(void) { int v = pedidoAbrir; pedidoAbrir = 0; if (v && heroTrailerNoCartao) heroTrailerFade = 0.0f; return v; }
float home_clique_onda(void) { return okCliqueFil >= 0 ? okClique : 0.0f; }   // Casa (2026-12-15): see home.h
// "Ver detalhes" from the menu of the resume card (#350): OK there plays, and the title page was left without a door. The focus did not change, so it is the same request that OK would make with "OK on the card = opens the page": app.c serves it through abrirTitulo.
void home_pedir_abrir(void) { pedidoAbrir = 1; }
// O card focado e de retomada e o OK nele TOCA (Ajustes > Continuar)?
int home_foco_retomada(void) {
  const Fileira *s;
  if (focoHero || foco.fileira < 0 || foco.fileira >= nFileiras) return 0;
  s = &fileiras[foco.fileira];
  return strcmp(s->chave, "upcoming_section") &&
         (s->tipo == FILEIRA_CONTINUE || s->tipo == FILEIRA_RETORNO ||
          !strcmp(s->chave, "continue_watching"));
}
int home_pediu_tocar(void) { int v = pedidoTocar; pedidoTocar = 0; return v; }

// Consome o pedido de abrir o menu lateral: quem le, zera.
int home_pediu_menu(void) { int v = pedidoMenu; pedidoMenu = 0; return v; }

// DINAMICA CAROUSEL (detail.c): the titles of the focused row, in the row's order, and the position of the focused card among them. Only on TITLE rows: the highlight, the Top 10 stack, collections (folder shortcuts) and channels return 0, and the page opens as in the other layouts. "Ver tudo" is not a title and does not enter.
int home_fileira_titulos(int *out, int max, int *pos) {
  const Fileira *fl;
  int c, n = 0;
  if (pos) *pos = -1;
  if (layoutHome() != HOME_LAYOUT_DINAMICA || focoHero) return 0;
  if (foco.fileira < 0 || foco.fileira >= nFileiras) return 0;
  fl = &fileiras[foco.fileira];
  if (fl->tipo == FILEIRA_CATALOGOS || fileiraEhCanal(fl)) return 0;
  if (fl->tipo == FILEIRA_TOP10 && fl->stackN) return 0;
  // CONTINUAR ASSISTINDO DOES NOT OPEN THE CAROUSEL (owner's request, 01/10): OK on the CW does what it did before it: it plays directly or opens the details directly, according to Ajustes > Continuar. This applies to "Retomar agora" and to the CW in poster style (FILEIRA_NORMAL, identified by the key), and to "Proximos episodios", which are not catalogue rows either.
  if (fl->tipo == FILEIRA_CONTINUE || fl->tipo == FILEIRA_RETORNO ||
      !strcmp(fl->chave, "continue_watching") || !strcmp(fl->chave, "upcoming_section"))
    return 0;
  if (foco.coluna < 0 || foco.coluna >= fl->n) return 0;
  for (c = 0; c < fl->n && n < max; c++) {
    int i = fileiraItemIndice(fl, c);
    if (i < 0 || !cat_item(i)) continue;
    if (c == foco.coluna && pos) *pos = n;
    out[n++] = i;
  }
  if (pos && *pos < 0) return 0;
  return n;
}

// Takes the row's focus to the catalogue title `indice` (what the carousel left on stage), so that Back lands on it. The horizontal scroll follows the focus on its own at the next home_atualizar.
void home_focar_titulo(int indice) {
  const Fileira *fl;
  int c;
  if (focoHero || foco.fileira < 0 || foco.fileira >= nFileiras) return;
  fl = &fileiras[foco.fileira];
  for (c = 0; c < fl->n; c++)
    if (fileiraItemIndice(fl, c) == indice) {
      foco.coluna = c;
      foco.colunaLembrada[foco.fileira] = c;
      // THE ROW ALREADY STAYS IN ITS FINAL PLACE: the carousel's card shrinks to the poster, and the details page reads where it is in a single frame (see detail.c, carEsperaRect); with the scroll still moving, the target would run away.
      scrollX[foco.fileira] = alvoScrollFil(foco.fileira, c, scrollX[foco.fileira], 0.0f);
      velX[foco.fileira] = 0.0f;
      return;
    }
}

void home_abrir_sessao(void) {
  Uint32 agora = SDL_GetTicks();
  home_ir_topo();
  // Only derived/transient state. The cached art can be reused; choices and persisted data still belong to the profile that loaded them.
  temItemFoco = temCartaoFoco = 0;
  memset(&itemFoco, 0, sizeof itemFoco);
  memset(&cartaoFoco, 0, sizeof cartaoFoco);
  itemFocoSessao = 0; itemFocoCatalogo = 0;
  sair = pedidoAbrir = pedidoTocar = pedidoMenu = 0;
  pedidoSocial = pedidoPessoaSocial = pedidoGuia = pedidoBiblioteca = 0;
  memset(&pessoaSocial, 0, sizeof pessoaSocial); guiaId[0] = 0;
  okDesde = 0; okPressionando = okLongDisparado = okConsumirSoltura = 0;
  okHold = 0.0f;
  home_retomar_esquecer();
  nFileiras = nStreamBarra = nProxHome = 0;
  memset(fileiras, 0, sizeof fileiras);
  filsAplicadas = prefsAplicadas = -1;
  memset(animFoco, 0, sizeof animFoco);
  memset(cwZoom, 0, sizeof cwZoom); memset(cwZoomV, 0, sizeof cwZoomV);
  memset(revArte, 0, sizeof revArte); revVarre = (RevelaVarre){ -1, 0, 0 };
  memset(filEntraEm, 0, sizeof filEntraEm); memset(filNAntes, 0, sizeof filNAntes);
  memset(bordaFil, 0, sizeof bordaFil); memset(&bordaPag, 0, sizeof bordaPag);
  memset(numPedidoEm, 0, sizeof numPedidoEm); memset(numProntoEm, 0, sizeof numProntoEm);
  memset(palcoPos, 0, sizeof palcoPos); memset(palcoUlt, 0, sizeof palcoUlt);
  memset(palcoMov, 0, sizeof palcoMov);
  memset(tempoCol, 0, sizeof tempoCol); memset(tempoAno, 0, sizeof tempoAno);
  memset(tempoEntraEm, 0, sizeof tempoEntraEm); memset(tempoUlt, 0, sizeof tempoUlt);
  fileirasVistasEm = 0;
  expZerar(); expDesde = 0;
  heroAtual = heroAnterior = heroPendente = 0;
  heroDesejado = heroTardeItem = heroPreItem = heroPreLogado = heroInfoItem = -1;
  heroPendenteEm = heroUltTecla = agora;
  heroDesejadoEm = heroTardeEm = heroPreDiagEm = 0;
  heroSai = 0.0f; heroEntra = heroDesliza = 1.0f;
  nuvOff = nuvVel = 0.0f; nuvListaA = nuvVizA = 1.0f; heroUltLista = heroAntesAnt = -1;
  nuvCtxFil = nuvDesFil = -1; nuvSaltoA = nuvEscuro = 0.0f; colOff = colVel = colVizA = 0.0f;
  colSel = colAnt = colQuer = -1; colT = 1.0f; colA = 0.0f;
  heroDeslizaDir = heroDirDesejado = heroAutoDesligado = heroOcultoAntes = 0;
  heroVertDir = heroDirVDesejado = 0;
  heroTrocaEm = agora + heroIntervaloMs();
  heroSetN = heroSetCat = heroSetNFil = 0;
  heroSetRev = heroSetFilRev = heroSemente = 0;
  heroVizBase = -1; heroVizFeito = 0; heroVizTentaEm = 0;
  heroPontosPos = -1.0f; heroPontosT = 0;
  heroLenteFrente = heroLenteTras = -1.0f;   // Casa (2026-12-18): the glass lens of the dots restarts with them
  // Casa (2026-12-14): compact styles: nothing lit by memory, no sound, and no trailer until a key is pressed.
  heroAcao = -1; heroSomManual = heroTrailerPedido = heroTrailerLiberado = 0;
  memset(&heroTempo, 0, sizeof heroTempo);
  if (trailer_aberto() && trailer_dono() == TRAILER_DONO_HOME) trailer_fechar();
  heroTrailerItem = cartaoTrailerItem = -1;
  heroTrailerImdb[0] = heroTrailerYoutubeId[0] = 0;
  heroTrailerDesde = heroTrailerPreparandoAte = 0;
  heroTrailerTentado = heroTrailerFonte = heroTrailerAppleFalhou = heroTrailerQual = 0;
  heroTrailerFalhas = 0; heroTrailerFade = 0.0f;
  heroTrailerNoCartao = cartaoTrailerPode = cartaoTrailerServe = 0;
  free(heroTrailerTocou); heroTrailerTocou = NULL;
  heroTrailerTocouN = heroTrailerTocouCap = 0; heroTrailerMemoriaFalhou = 0;
  trailercinema_zerar(&heroCinema);
  dinColArte[0] = 0; dinColAlfa = 0.0f; dinUlt = 0;
  dinArteVista[0] = dinArteAssentada[0] = 0; dinVistaDesde = 0;
  for (int i = 0; i < 3; i++) dinCor[i] = dinAlvo[i] = DIN_CINZA[i];
  dinQueda = dinQuedaAlvo = 1.0f;
}


// TEXT AND COMPONENT SCALE (escala.h): the home measures and draws in the real virtual screen / text; only the posters return to real size (gfx_poster_k). The public entries turn the layer on. The focus rectangles are always in pixels of the real screen (home.h), including while another layer is being drawn.
static float homeUnidade(void) { return gfx_escala_txt(); }
// Casa (2026-12-17): A HELD ARROW MOVES ONE STEP EVERY 200 MS, ALWAYS. The remote repeats a held key every
// ~50 ms on the Mi Box, faster than the row's spring and the hero can follow: the focus ran several cards
// ahead of what was on screen and stopped somewhere unexpected. With a steady 200 ms step the eye can track
// each card. Only repeats are paced (the same arrow again with no key-up in between, or SDL's repeat flag):
// separate presses go through at any speed. "Fast navigation" (AJ_NAV_RAPIDA) is a choice made for remotes
// that repeat slowly, so with it on nothing is paced. Behaviour learned from Debrid Stream (studied with the
// author's permission), code our own.
#define HOME_REPETE_MS 200u
static int homeRepeticaoCedo(const SDL_Event *e) {
  static SDL_Keycode tecla;
  static Uint32 ultima;
  static int solta = 1;
  SDL_Keycode k;
  if (e->type != SDL_KEYDOWN && e->type != SDL_KEYUP) return 0;
  k = e->key.keysym.sym;
  if (k != SDLK_LEFT && k != SDLK_RIGHT && k != SDLK_UP && k != SDLK_DOWN) return 0;
  if (e->type == SDL_KEYUP) { if (k == tecla) solta = 1; return 0; }
  if (ajustes_navegacao_horizontal_rapida()) return 0;
  {
    Uint32 agora = SDL_GetTicks();
    int segurada = e->key.repeat || (k == tecla && !solta);
    // A key-up lost by the firmware costs at most one press inside the 200 ms window, never more.
    if (segurada && agora - ultima < HOME_REPETE_MS) return 1;
    // The next step is counted from the planned instant, not from the event that let it through: the remote's
    // ~50 ms grid would otherwise stretch each step to 200-250 ms and the pace would wobble.
    ultima = segurada && agora - ultima < 2u * HOME_REPETE_MS ? ultima + HOME_REPETE_MS : agora;
    tecla = k; solta = 0;
  }
  return 0;
}
void home_evento(const SDL_Event *e) {
  if (homeRepeticaoCedo(e)) return;
  TXT_INI(); home_evento_(e); TXT_FIM();
}
void home_atualizar(float dt, Uint32 agora) { TXT_INI(); home_atualizar_(dt, agora); TXT_FIM(); }
// heroArteRect is layer px: the trailer step runs in the same layer (#205).
void home_trailer_passo(int topo, float dt, Uint32 agora) { TXT_INI(); home_trailer_passo_(topo, dt, agora); TXT_FIM(); }
void home_desenhar(Uint32 agora) { TXT_INI(); home_desenhar_(agora); TXT_FIM(); }
int home_cartao_foco_por_cima(int indice) {
  int r;
  TXT_INI(); r = home_cartao_foco_por_cima_(indice); TXT_FIM();
  return r;
}
int home_ancora_foco(GfxRect *out) {
  float u = homeUnidade();
  if (!home_ancora_foco_(out)) return 0;
  out->x *= u; out->y *= u; out->w *= u; out->h *= u;
  return 1;
}
int home_item_focado(HomeItem *out) {
  float u = homeUnidade();
  if (!home_item_focado_(out)) return 0;
  out->rect.x *= u; out->rect.y *= u; out->rect.w *= u; out->rect.h *= u;
  return 1;
}
